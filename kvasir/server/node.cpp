//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/node.h"

#include <chrono>
#include <string>
#include <utility>

#include "kvasir/server/stream_transport.h"

namespace kvasir::server {

namespace {

dannan::sched::WorkerPoolConfig pool_config() {
  dannan::sched::WorkerPoolConfig config;
  config.threads = 2;
  config.name = "kvasir-sign-in";
  config.reserve = {0, 0, 0, 0};
  return config;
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
      _accounts(settings.users),
      _gates(&time),
      _pool(pool_config(), _gates, &time),
      _checker(_accounts, _pool, time),
      _principals({5, std::chrono::seconds(1), std::chrono::minutes(15), std::chrono::hours(1)}),
      _sources({20, std::chrono::seconds(1), std::chrono::minutes(15), std::chrono::hours(1)}),
      _backoff{_principals, _sources, time},
      _statistics(time),
      _services{_registry, _catalog, _rows, _commits, _verifiers, _checker, _backoff, _statistics, time, clock, entropy},
      _listener(_io, listener_config(settings, tls, log), &time) {
  _pool.start();
  _listener.start(_io.get_executor(), [this](std::shared_ptr<dannan::listen::Stream> stream) {
    ConnectionSettings connection;
    connection.server_version = _identity.server_version;
    connection.connection_id = _next_id++;
    const auto executor = stream->get_executor();
    std::make_shared<Connection>(std::make_shared<StreamTransport>(std::move(stream)), executor, connection, _services)->start();
  });
}

Node::~Node() {
  _listener.stop();
  _io.stop();
  _pool.stop();
}

void Node::run() { _io.run(); }

void Node::stop() {
  _listener.stop();
  _io.stop();
}

}  // namespace kvasir::server
