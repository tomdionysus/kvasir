//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <array>
#include <boost/asio/any_io_executor.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "dannan/contract/time_source.h"
#include "dannan/contract/time_wait.h"
#include "dannan/crypto/ports.h"
#include "dannan/identity/secure_memory.h"
#include "kvasir/exec/session.h"
#include "kvasir/protocol/packet.h"
#include "kvasir/server/commands.h"
#include "kvasir/server/sign_in.h"
#include "kvasir/server/statistics.h"
#include "kvasir/txn/commits.h"
#include "kvasir/txn/tables.h"

// One client connection: the sign-in and then the command phase, over a
// transport. The transport is Dannan's stream in the node and a fake in
// tests; the TLS upgrade is its start_tls(), MySQL's in-place upgrade with no
// plaintext answer.
//
// Every packet is read exactly: its four-byte header, then the length the
// header names, so nothing past the SSLRequest is consumed before TLS begins
// (the client's ClientHello follows it at once) and a header that names more
// than the connection allows is refused before its bytes are read. Before
// sign-in a payload may be at most PacketLimits::restricted_payload.
//
// A full-path password is checked by a PasswordChecker away from the
// connection (Argon2id spends tens of milliseconds and megabytes, never on a
// connection's strand); its answer comes back on the connection's executor.
// A statement that meets another transaction's lock waits without reading:
// woken (posted here) when the lock is let go, or answered 1205 at
// innodb_lock_wait_timeout. A sign-in that names a database is answered once the
// catalog has been read. Everything else runs on that executor; not
// thread-safe otherwise.
namespace kvasir::server {

class Transport {
 public:
  virtual ~Transport() = default;
  // Reads at most `buffer.size()` bytes into `buffer`; `done` on the
  // connection's executor with the bytes read, or nothing when the
  // transport failed or closed. The buffer stays alive until then.
  virtual void read_some(std::span<uint8_t> buffer, std::function<void(std::optional<size_t> bytes)> done) = 0;
  // Queues bytes to be written, in order, without waiting.
  virtual void send(std::string bytes) = 0;
  // Takes the server side of a TLS handshake now: no plaintext answer is
  // written first. `done` on the connection's executor, empty on success, else
  // why.
  virtual void start_tls(std::function<void(std::string)> done) = 0;
  // Closes once what was queued is written.
  virtual void close() = 0;
  // Closes at once.
  virtual void abort() = 0;
  // The client's address as an access-denied message names it.
  virtual std::string peer_host() const = 0;
  virtual bool tls_available() const = 0;
};

class PasswordChecker {
 public:
  virtual ~PasswordChecker() = default;
  // Whether `password` is `user`'s, decided away from the caller; `done` is
  // posted to `executor`, never called inline.
  virtual void check(std::string user, dannan::identity::Secret password, boost::asio::any_io_executor executor, std::function<void(bool)> done) = 0;
};

struct ConnectionSettings {
  std::string server_version;
  uint32_t connection_id = 0;
};

// What the node shares with every connection. Each is the node's, or what the
// node was handed, and outlives the connections.
struct NodeServices {
  const exec::VariableRegistry& registry;
  catalog::Catalog& catalog;
  txn::Store& rows;
  txn::Commits& commits;
  txn::Tables& tables;
  VerifierCache& verifiers;
  PasswordChecker& checker;
  const SignInBackoff& backoff;
  NodeStatistics& statistics;
  // What innodb_lock_wait_timeout is measured by.
  const dannan::contract::TimeSource& time;
  // What the sessions' NOW() reads.
  const dannan::contract::WallClock& clock;
  // What each greeting's nonce is drawn from.
  dannan::crypto::Entropy& entropy;
};

class Connection : public std::enable_shared_from_this<Connection> {
 public:
  Connection(std::shared_ptr<Transport> transport, boost::asio::any_io_executor executor, ConnectionSettings settings, const NodeServices& node);

  // Sends the greeting and serves the client until either side ends. On the
  // connection's executor; returns at once.
  void start();

  // Told so: not while the database it named waits to be looked for.
  bool signed_in() const noexcept { return _commands != nullptr; }
  bool finished() const noexcept { return _finished; }

 private:
  void read_header();
  void read_payload(size_t length);
  // Reads exactly `count` bytes into _buffer, then `then`.
  void read_exactly(size_t count, std::function<void()> then);
  void continue_read();
  // _packet has arrived whole.
  void packet_arrived();
  void sign_in_step(SignInStep step);
  void use_database(SignInStep step);
  // Puts the refusal in the place of the step's OK.
  void refuse_sign_in(SignInStep& step, const exec::SqlError& why);
  void answer_sign_in(SignInStep step);
  void command_step(CommandStep step);
  void wait_for_lock();
  void wait_for_commit();
  void wait_for_table();
  void lock_released(uint64_t wait);
  void lock_timed_out(uint64_t wait);
  void cancel_lock_timeout();
  void finish(bool clean);

  std::shared_ptr<Transport> _transport;
  boost::asio::any_io_executor _executor;
  ConnectionSettings _settings;
  const NodeServices _node;
  SignIn _sign_in;
  protocol::PacketReader _reader;
  std::unique_ptr<exec::Session> _session;
  std::unique_ptr<CommandPhase> _commands;
  std::string _buffer;
  size_t _filled = 0;
  std::function<void()> _then;
  protocol::Packet _packet;
  bool _finished = false;
  // A statement waits for a lock, until its timeout
  // (innodb_lock_wait_timeout) or a wake. Each wait has its number: a wake or
  // a timeout already posted when its wait ended is none of a later one's.
  bool _waiting = false;
  uint64_t _wait_number = 0;
  // The timeout holds the connection while it is pending, so the connection
  // does not hold it: the two would keep each other past the io context.
  std::weak_ptr<dannan::contract::TimeWait> _lock_timeout;
};

}  // namespace kvasir::server
