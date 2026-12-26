//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/connection.h"

#include <boost/asio/post.hpp>
#include <chrono>
#include <utility>

#include "kvasir/protocol/messages.h"

namespace kvasir::server {

namespace {

SignInSettings sign_in_settings(const ConnectionSettings& settings, const Transport& transport, dannan::crypto::Entropy& entropy) {
  SignInSettings s;
  s.server_version = settings.server_version;
  s.connection_id = settings.connection_id;
  s.peer_host = transport.peer_host();
  s.tls_available = transport.tls_available();
  s.nonce = make_nonce(entropy);
  return s;
}

protocol::PacketLimits packet_limits(const exec::VariableRegistry& registry) {
  protocol::PacketLimits limits;
  limits.max_payload = registry.max_allowed_packet();
  return limits;
}

std::string as_string(const protocol::Bytes& bytes) { return std::string(bytes.begin(), bytes.end()); }

}  // namespace

Connection::Connection(std::shared_ptr<Transport> transport, boost::asio::any_io_executor executor, ConnectionSettings settings, const NodeServices& node)
    : _transport(std::move(transport)),
      _executor(std::move(executor)),
      _settings(std::move(settings)),
      _node(node),
      _sign_in(sign_in_settings(_settings, *_transport, _node.entropy), _node.verifiers, _node.backoff),
      _reader(packet_limits(_node.registry)) {
  _reader.restrict(true);
}

void Connection::start() { sign_in_step(_sign_in.greeting()); }

void Connection::read_exactly(size_t count, std::function<void()> then) {
  if (_finished) return;
  _buffer.assign(count, '\0');
  _filled = 0;
  _then = std::move(then);
  continue_read();
}

// One read at a time, each for no more than the bytes still wanted.
void Connection::continue_read() {
  if (_finished) return;
  if (_filled == _buffer.size()) {
    auto then = std::move(_then);
    then();
    return;
  }
  const std::span<uint8_t> rest(reinterpret_cast<uint8_t*>(_buffer.data()) + _filled, _buffer.size() - _filled);
  _transport->read_some(rest, [self = shared_from_this()](std::optional<size_t> bytes) {
    if (self->_finished) return;
    if (!bytes || *bytes == 0) {
      // The client went, or the transport failed: nobody to tell.
      self->_transport->abort();
      self->finish(false);
      return;
    }
    self->_filled += *bytes;
    self->continue_read();
  });
}

// What read_exactly() is given names the connection without holding it: the
// read pending holds it, and a continuation kept in the connection would keep
// it for ever.
void Connection::read_header() {
  read_exactly(4, [this] {
    const auto* header = reinterpret_cast<const uint8_t*>(_buffer.data());
    const size_t length = static_cast<size_t>(header[0]) | (static_cast<size_t>(header[1]) << 8) | (static_cast<size_t>(header[2]) << 16);
    const uint8_t sequence = header[3];
    try {
      _reader.feed({header, 4});
      // The reader judges the header before any payload is read.
      if (auto packet = _reader.next()) {
        _packet = std::move(*packet);
        packet_arrived();
        return;
      }
    } catch (const protocol::ProtocolError& e) {
      protocol::Bytes out;
      uint8_t reply = static_cast<uint8_t>(sequence + 1);
      protocol::frame(protocol::encode(protocol::Err{e.code(), e.code() == protocol::er_malformed_packet ? "HY000" : "08S01", e.what()}), reply, out);
      _transport->send(as_string(out));
      _transport->close();
      finish(false);
      return;
    }
    read_payload(length);
  });
}

void Connection::read_payload(size_t length) {
  read_exactly(length, [this] {
    try {
      _reader.feed({reinterpret_cast<const uint8_t*>(_buffer.data()), _buffer.size()});
      if (auto packet = _reader.next()) {
        _packet = std::move(*packet);
        packet_arrived();
        return;
      }
    } catch (const protocol::ProtocolError&) {
      _transport->abort();
      finish(false);
      return;
    }
    // A fragment of a payload of 16 MiB or more: the next header follows.
    read_header();
  });
}

void Connection::packet_arrived() {
  if (!_session) {
    sign_in_step(_sign_in.received(_packet));
    return;
  }
  command_step(_commands->received(_packet));
}

void Connection::command_step(CommandStep step) {
  if (_finished) return;
  if (step.committing) {
    wait_for_commit();
    return;
  }
  if (step.reading) {
    wait_for_table();
    return;
  }
  if (step.waiting) {
    wait_for_lock();
    return;
  }
  if (!step.out.empty()) _transport->send(as_string(step.out));
  if (step.close) {
    _transport->close();
    finish(true);
    return;
  }
  read_header();
}

// A statement waits for another transaction's lock: until it is let go
// (woken, then run again) or the session's timeout for it passes (1205). Nothing
// is read meanwhile. The wake comes on whatever thread let the lock go, and
// only posts here.
void Connection::wait_for_lock() {
  std::weak_ptr<Connection> weak = shared_from_this();
  _waiting = true;
  const uint64_t wait = ++_wait_number;
  auto step = _commands->wait([weak, wait, executor = _executor] {
    boost::asio::post(executor, [weak, wait] {
      if (auto self = weak.lock()) self->lock_released(wait);
    });
  });
  if (!step.waiting) {
    _waiting = false;
    command_step(std::move(step));
    return;
  }
  // No read is pending while it waits: the timeout holds the connection,
  // until it fires or the wake cancels it.
  const auto until = _node.time.now() + std::chrono::seconds(static_cast<int64_t>(_commands->lock_wait_timeout()));
  _lock_timeout = dannan::contract::TimeWait::start(_executor, _node.time, until, [self = shared_from_this(), wait] { self->lock_timed_out(wait); });
}

// A statement's commit is decided before it is answered. The answer holds the
// connection, by the commits' own deadline at the longest; a connection that
// finished meanwhile has nobody to tell, and the commit goes on without it.
void Connection::wait_for_commit() {
  _node.commits.commit(_commands->take_commit(), _executor, [self = shared_from_this()](txn::Commits::Answer answer, const std::string& why) {
    if (!self->_finished) self->command_step(self->_commands->commit_answered(answer, why));
  });
}

// A statement needs a table this node has not read: it runs once the table is, or
// is refused. The answer holds the connection as a commit's does, by the reader's
// own deadline at the longest.
void Connection::wait_for_table() {
  _node.tables.read(_commands->table_needed(), _executor, [self = shared_from_this()](txn::Tables::Answer answer, const std::string& why) {
    if (!self->_finished) self->command_step(self->_commands->table_answered(answer, why));
  });
}

void Connection::lock_released(uint64_t wait) {
  if (_finished || !_waiting || wait != _wait_number) return;
  _waiting = false;
  cancel_lock_timeout();
  command_step(_commands->resume());
}

void Connection::lock_timed_out(uint64_t wait) {
  if (_finished || !_waiting || wait != _wait_number) return;
  _waiting = false;
  command_step(_commands->give_up());
}

void Connection::cancel_lock_timeout() {
  if (const auto timeout = _lock_timeout.lock()) timeout->cancel();
  _lock_timeout.reset();
}

void Connection::sign_in_step(SignInStep step) {
  if (_finished) return;
  if (_sign_in.signed_in() && !_session) {
    _session =
        std::make_unique<exec::Session>(_node.registry, _node.catalog, _node.rows, _node.clock,
                                        exec::SessionInfo{_sign_in.user(), _transport->peer_host(), _settings.connection_id, _sign_in.client_collation()});
    if (_sign_in.database()) return use_database(std::move(step));
  }
  answer_sign_in(std::move(step));
}

// The database the response named; one that is not there is refused in place of the
// OK (observed), and the connection ends. Nothing of the step is sent while the
// catalog that says so waits to be read.
void Connection::use_database(SignInStep step) {
  try {
    sql::Statement use;
    use.kind = sql::Statement::Kind::use;
    use.database = *_sign_in.database();
    _session->execute(use);
  } catch (const exec::SqlError& e) {
    refuse_sign_in(step, e);
  } catch (const txn::TableUnread& e) {
    _node.tables.read(e.table(), _executor,
                      [self = shared_from_this(), table = e.table(), held = std::make_shared<SignInStep>(std::move(step))](txn::Tables::Answer answer,
                                                                                                                           const std::string& why) {
                        if (self->_finished) return;
                        if (answer == txn::Tables::Answer::read) return self->use_database(std::move(*held));
                        self->refuse_sign_in(*held, self->_session->table_not_read(table, answer, why));
                        self->answer_sign_in(std::move(*held));
                      });
    return;
  }
  answer_sign_in(std::move(step));
}

void Connection::refuse_sign_in(SignInStep& step, const exec::SqlError& why) {
  // The OK is the last packet of this step.
  size_t last = 0;
  for (size_t at = 0; at + 4 <= step.out.size();) {
    last = at;
    at += 4 + (size_t{step.out[at]} | size_t{step.out[at + 1]} << 8 | size_t{step.out[at + 2]} << 16);
  }
  uint8_t sequence = step.out.empty() ? _sign_in.sequence() : step.out[last + 3];
  step.out.resize(last);
  protocol::frame(protocol::encode(protocol::Err{why.code(), why.sqlstate(), why.what()}), sequence, step.out);
  step.close = true;
  _session.reset();
}

void Connection::answer_sign_in(SignInStep step) {
  if (!step.out.empty()) _transport->send(as_string(step.out));
  if (step.close) {
    _transport->close();
    finish(false);
    return;
  }
  if (step.start_tls) {
    _transport->start_tls([self = shared_from_this()](std::string error) {
      if (self->_finished) return;
      if (!error.empty()) {
        self->_transport->abort();
        self->finish(false);
        return;
      }
      self->sign_in_step(self->_sign_in.tls_up());
    });
    return;
  }
  if (step.check_password) {
    auto check = std::move(*step.check_password);
    _node.checker.check(std::move(check.user), std::move(check.password), _executor, [self = shared_from_this()](bool matches) {
      if (self->_finished) return;
      self->sign_in_step(self->_sign_in.checked(matches));
    });
    return;
  }
  if (_session && !_commands) {
    _commands = std::make_unique<CommandPhase>(*_session, _sign_in.client_capabilities() & _sign_in.server_capabilities(), _node.statistics);
    _reader.restrict(false);
  }
  read_header();
}

void Connection::finish(bool) {
  _finished = true;
  cancel_lock_timeout();
}

}  // namespace kvasir::server
