//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/node.h"

#include <array>
#include <boost/asio/executor_work_guard.hpp>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "dannan/agree/memory_store.h"
#include "dannan/contract/time_wait.h"
#include "kvasir/server/stream_transport.h"

namespace kvasir::server {

namespace {

txn::TableId drawn_from(dannan::crypto::Entropy& entropy) {
  std::array<uint8_t, 16> drawn{};
  entropy.fill(drawn);
  txn::TableId id;
  for (size_t i = 0; i < 8; ++i) {
    id.high = id.high << 8 | drawn[i];
    id.low = id.low << 8 | drawn[8 + i];
  }
  return id;
}

dannan::sched::WorkerPoolConfig pool_config(const char* name, size_t threads) {
  dannan::sched::WorkerPoolConfig config;
  config.threads = threads;
  config.name = name;
  config.reserve = {0, 0, 0, 0};
  return config;
}

// Waits on `time`, whose ends run on `io`.
dannan::contract::Schedule schedule_on(boost::asio::io_context& io, const dannan::contract::TimeSource& time) {
  return [&io, &time](std::chrono::milliseconds after, std::function<void()> then) {
    // A wait keeps itself until it is over.
    const std::weak_ptr<dannan::contract::TimeWait> wait = dannan::contract::TimeWait::start(io.get_executor(), time, time.now() + after, std::move(then));
    return dannan::contract::Cancel([wait] {
      if (const auto held = wait.lock()) held->cancel();
    });
  };
}

// A node of one, its ranges in memory: what it keeps goes with it, so it is a new
// node at every start.
Alone::Parts alone_parts(boost::asio::io_context& io, const dannan::contract::TimeSource& time, const dannan::contract::WallClock& clock,
                         dannan::crypto::Entropy& entropy) {
  return {dannan::identity::NodeId::random(entropy),
          dannan::identity::NodeId::random(entropy),
          std::make_shared<dannan::agree::MemoryStore>(io.get_executor(), true),
          io.get_executor(),
          time,
          clock,
          schedule_on(io, time)};
}

// What MySQL's clients offer today, after the Suite's: classical key exchange,
// and ECDSA or Ed25519 certificates. Never RSA. Each is listed only while its
// Relaxation admits it: Dannan refuses to build a context that lists what a
// Relaxation refuses, and without them the node serves post-quantum TLS only.
// A classical certificate under a refused Relaxation still stops the node at
// start, saying so.
inline constexpr const char* classical_groups = "X25519:secp256r1:secp384r1";
inline constexpr const char* classical_signatures = "ecdsa_secp256r1_sha256:ecdsa_secp384r1_sha384:ecdsa_secp521r1_sha512:ed25519";

dannan::listen::ListenerConfig listener_config(const NodeSettings& settings, const dannan::crypto::TlsAlgorithms& tls,
                                               const dannan::status::ScopedLogger& log) {
  dannan::listen::ListenerConfig config;
  config.name = "mysql";
  config.host = settings.host;
  config.port = settings.port;
  config.certificates = std::make_shared<dannan::listen::Certificates>(dannan::listen::CertificatePaths{settings.certificate, settings.key, {}});
  // MySQL's TLS begins after the client's SSLRequest, in place.
  config.start_tls = true;
  config.tls.tuning.groups = tls.groups;
  // '/' keeps the Suite's hybrid in a tuple of its own. Joined by ':' OpenSSL
  // 3.5 takes whichever of the tuple's key shares the client sent first, and a
  // client able to do the hybrid may agree a classical group.
  if (!settings.classical_groups.refuse) config.tls.tuning.groups += std::string("/") + classical_groups;
  config.tls.tuning.signature_algorithms = tls.signature_algorithms;
  if (!settings.classical_certificate.refuse) config.tls.tuning.signature_algorithms += std::string(":") + classical_signatures;
  config.tls.tuning.classical.logger = log;
  config.tls.tuning.classical.groups = settings.classical_groups;
  config.tls.tuning.classical.certificate = settings.classical_certificate;
  return config;
}

}  // namespace

// Lugh's rules: five free failures per account, twenty per address, then a
// wait from a second, doubling, to fifteen minutes; forgotten after an hour
// without a failure.
Node::Node(const NodeSettings& settings, const dannan::contract::TimeSource& time, const dannan::contract::WallClock& clock, dannan::crypto::Entropy& entropy,
           const dannan::crypto::TlsAlgorithms& tls, dannan::status::ScopedLogger log, NodeIdentity identity)
    : _identity(std::move(identity)),
      _registry(settings.ack_level, _identity.server_version, _identity.version_comment, settings.max_allowed_packet),
      _alone(alone_parts(_ranges_io, time, clock, entropy)),
      _storage({_alone.registers(), _ranges_io.get_executor(), clock, schedule_on(_ranges_io, time), _alone, [&entropy] { return drawn_from(entropy); }, log}),
      _ranges_gates(&time),
      _ranges_pool(pool_config("kvasir-ranges", 1), _ranges_gates, &time),
      _accounts(settings.users),
      _gates(&time),
      _pool(pool_config("kvasir-sign-in", 2), _gates, &time),
      _checker(_accounts, _pool, time),
      _principals({5, std::chrono::seconds(1), std::chrono::minutes(15), std::chrono::hours(1)}),
      _sources({20, std::chrono::seconds(1), std::chrono::minutes(15), std::chrono::hours(1)}),
      _backoff{_principals, _sources, time},
      _statistics(time),
      _services{_registry, _storage.catalog(), _storage.rows(), _storage.commits(), _storage.tables(), _verifiers, _checker, _backoff, _statistics, time, clock,
                entropy},
      _listener(_io, listener_config(settings, tls, log), &time) {
  open_storage();
  _pool.start();
  _listener.start(_io.get_executor(), [this](std::shared_ptr<dannan::listen::Stream> stream) {
    ConnectionSettings connection;
    connection.server_version = _identity.server_version;
    connection.connection_id = _next_id++;
    const auto executor = stream->get_executor();
    std::make_shared<Connection>(std::make_shared<StreamTransport>(std::move(stream)), executor, connection, _services)->start();
  });
  // Last: its thread ends only when ~Node tells it, so nothing may throw after.
  serve_ranges();
}

Node::~Node() {
  _listener.stop();
  _io.stop();
  _pool.stop();
  _ranges_io.stop();
  _ranges_pool.stop();
  // Nothing runs now. Commits still on their way to the ranges hold their
  // clients' executors, which are _io's: each is run, and refused.
  _storage.stop();
  _ranges_io.restart();
  _ranges_io.poll();
}

// On the calling thread, the ranges' only one until serve_ranges().
void Node::open_storage() {
  if (const auto why = _alone.refused()) throw std::runtime_error("the node's storage: " + *why);
  bool told = false;
  std::optional<std::string> refused;
  _storage.open([&](std::optional<std::string> why) {
    told = true;
    refused = std::move(why);
  });
  while (!told && _ranges_io.run_one() > 0) {
  }
  if (!told) throw std::runtime_error("the node's storage was not opened");
  if (refused) throw std::runtime_error("the node's storage: " + *refused);
  // An io context the opening left nothing to do has stopped, and serves no
  // commit until it is started again.
  _ranges_io.restart();
}

// Until ~Node. What a commit throws ends run(), as what a connection throws does.
void Node::serve_ranges() {
  using dannan::sched::WorkerPool;
  const dannan::sched::WorkContext context(dannan::sched::FrameType::foreground, {}, nullptr, "kvasir.ranges");
  _ranges_pool.submit(
      context,
      [this](WorkerPool::Turn&) {
        const auto work = boost::asio::make_work_guard(_ranges_io);
        _ranges_io.run();
      },
      _io.get_executor(),
      [](WorkerPool::Ended ended) {
        if (ended.how == WorkerPool::End::faulted) throw std::runtime_error("the ranges: " + ended.fault);
      });
  _ranges_pool.start();
}

void Node::run() { _io.run(); }

void Node::stop() {
  _listener.stop();
  _io.stop();
}

}  // namespace kvasir::server
