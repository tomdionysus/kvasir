//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <atomic>
#include <boost/asio/io_context.hpp>
#include <cstdint>
#include <memory>
#include <string>

#include "dannan/contract/time_source.h"
#include "dannan/crypto/ports.h"
#include "dannan/crypto/suite.h"
#include "dannan/listen/backoff.h"
#include "dannan/listen/listener.h"
#include "dannan/sched/worker_pool.h"
#include "dannan/status/log.h"
#include "kvasir/catalog/catalog.h"
#include "kvasir/exec/variables.h"
#include "kvasir/server/accounts.h"
#include "kvasir/server/connection.h"
#include "kvasir/server/node_settings.h"
#include "kvasir/server/pool_checker.h"
#include "kvasir/server/sign_in.h"
#include "kvasir/server/statistics.h"
#include "kvasir/txn/commits.h"
#include "kvasir/txn/store.h"

// One node, in memory: what every connection refers to, the pool that checks
// passwords away from the connections, and the listener serving the MySQL
// protocol on settings.host:settings.port, clients signing in only after TLS.
// kvasir-node is this, the clocks, entropy and threads it is handed, and a
// signal handler; the tests start one on a loopback port and drive it with a
// real MySQL client library.
namespace kvasir::server {

// What a client is told the server is.
struct NodeIdentity {
  // 8.4.<n>-kvasir, n the MySQL 8.4 release the differential gate was
  // recorded against (the design).
  std::string server_version = "8.4.13-kvasir";
  std::string version_comment = "Kvasir - The Distributed Relational Database (in memory, not durable)";
};

class Node {
 public:
  // Binds and starts accepting; nothing is served until run(). Throws
  // std::system_error when it cannot bind, std::runtime_error for TLS it
  // cannot set up or settings it cannot work with. `time`, `clock` and
  // `entropy` are the caller's and outlive the node. `tls` is the Suite's
  // groups and signature algorithms, which the MySQL listener offers first;
  // the classical ones MySQL's clients need follow them, each under its
  // Relaxation in `settings`, WARNed through `log`.
  Node(const NodeSettings& settings, const dannan::contract::TimeSource& time, const dannan::contract::WallClock& clock, dannan::crypto::Entropy& entropy,
       const dannan::crypto::TlsAlgorithms& tls, dannan::status::ScopedLogger log, NodeIdentity identity = {});
  // Stops the pool while the io context still lives (its answers are posted
  // there), then the listener and the io context go before what connections
  // refer to.
  ~Node();
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  // Serves on the calling thread until stop(). Blocks. The caller starts as
  // many threads as it wants to serve on, each calling this, and joins them
  // before the node goes.
  void run();
  // Stops accepting, closes the connections, and stops the io context; every
  // run() returns. From any thread, the io context's own included.
  void stop();

  // The bound port: settings.port, or the one the system chose for 0.
  uint16_t port() const noexcept { return _listener.port(); }
  size_t accounts() const noexcept { return _accounts.size(); }
  boost::asio::io_context& io() noexcept { return _io; }

 private:
  const NodeIdentity _identity;
  const exec::VariableRegistry _registry;
  txn::Store _rows;
  catalog::Catalog _catalog{_rows};
  txn::StoreCommits _commits{_rows};
  const Accounts _accounts;
  VerifierCache _verifiers;
  dannan::sched::ClassGates _gates;
  dannan::sched::WorkerPool _pool;
  PoolPasswordChecker _checker;
  dannan::listen::Backoff _principals;
  dannan::listen::Backoff _sources;
  const SignInBackoff _backoff;
  NodeStatistics _statistics;
  // What each connection is handed: all of the above, and the caller's.
  const NodeServices _services;
  std::atomic<uint32_t> _next_id{1};
  // After everything above: connections the io context still holds refer to
  // it, so it goes first.
  boost::asio::io_context _io;
  dannan::listen::StreamListener _listener;
};

}  // namespace kvasir::server
