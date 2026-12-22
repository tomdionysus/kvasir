//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// kvasir-node: one Kvasir node, in memory. It reads and checks its settings,
// then serves the MySQL protocol on listen.host:listen.port over Dannan's
// listener, clients signing in only after TLS. SIGINT or SIGTERM stops it.
//
// Every setting is also a key in a YAML file (--config PATH, $KVASIR_CONFIG, or
// /etc/kvasir/config.yaml when it exists), in secrets.yaml beside it, or a
// KVASIR_* variable, the flags winning: a key a.b is --a-b and KVASIR_A_B
// (Dannan's docs/config.md).
//
//   kvasir-node --version
//   kvasir-node hash-password < password     a credential for the users setting
//   kvasir-node --ack-level ephemeral --tls-certificate node.pem --tls-key node.key --users "root:<credential>"

#include <algorithm>
#include <boost/asio/signal_set.hpp>
#include <csignal>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "dannan/config/config.h"
#include "dannan/config/environment.h"
#include "dannan/contract/time_source.h"
#include "dannan/crypto/openssl/standard.h"
#include "dannan/status/log.h"
#include "kvasir/server/accounts.h"
#include "kvasir/server/node.h"
#include "kvasir/server/node_settings.h"
#include "kvasir/version.h"

namespace {

dannan::config::Reader reader(const dannan::config::Environment& environment) {
  dannan::config::Reader r;
  r.config_variable = "KVASIR_CONFIG";
  r.default_path = "/etc/kvasir/config.yaml";
  r.environment = &environment;
  kvasir::server::add_node_settings(r);
  return r;
}

// One line from standard input, without its line end, as the password.
int hash_password() {
  std::string password;
  std::getline(std::cin, password);
  if (!password.empty() && password.back() == '\r') password.pop_back();
  if (password.empty()) {
    std::cerr << "kvasir-node: hash-password reads a password, which may not be empty, from standard input" << std::endl;
    return 2;
  }
  std::cout << kvasir::server::make_credential({reinterpret_cast<const uint8_t*>(password.data()), password.size()}) << std::endl;
  return 0;
}

// Serves until a signal. What the node is handed is main's, and outlives it.
int serve(const kvasir::server::NodeSettings& settings, const dannan::status::ScopedLogger& log, const dannan::contract::TimeSource& time,
          const dannan::contract::WallClock& clock, const dannan::crypto::openssl::StandardSuite& standard) {
  const auto& suite = standard.suite();
  kvasir::server::Node node(settings, time, clock, suite.entropy, suite.tls, log.child("mysql"));
  boost::asio::signal_set signals(node.io(), SIGINT, SIGTERM);
  signals.async_wait([&node](const boost::system::error_code&, int) { node.stop(); });
  log.info(std::string(kvasir::version) + " serving MySQL on " + settings.host + ":" + std::to_string(node.port()) + " (" + std::to_string(node.accounts()) +
           " accounts, ack_level " + settings.ack_level + ")");
  // This thread serves too. Plain threads, joined by hand: should one throw,
  // the process ends rather than going on with fewer.
  std::vector<std::thread> others;
  const unsigned threads = std::max(2u, std::thread::hardware_concurrency());
  for (unsigned i = 1; i < threads; ++i) others.emplace_back([&node] { node.run(); });
  node.run();
  for (auto& other : others) other.join();
  log.info("stopped");
  return 0;
}

}  // namespace

// The composition root: the clocks, the environment, the crypto Suite and the
// log sink are made here, once, and outlive everything handed them.
int main(int argc, char** argv) {
  const dannan::contract::SteadyTimeSource time;
  const dannan::contract::SystemWallClock clock;
  const dannan::config::ProcessEnvironment environment;
  // The process's sink from its first line, text at INFO on stderr; what is
  // behind it may be swapped later without the loggers handed out changing.
  const auto sink = std::make_shared<dannan::status::SwappableSink>(
      dannan::status::console_sink(dannan::status::LogFormat::text, dannan::status::LogLevel::info, clock));
  const dannan::status::ScopedLogger log(sink, "kvasir-node");
  try {
    const auto settings = reader(environment).read(std::vector<std::string>(argv + 1, argv + argc));
    if (settings.toggle("version").value_or(false)) {
      std::cout << "kvasir-node " << kvasir::version << std::endl;
      return 0;
    }
    if (!settings.positional.empty()) {
      if (settings.positional.front() == "hash-password" && settings.positional.size() == 1) return hash_password();
      std::cerr << "kvasir-node: unknown command \"" << settings.positional.front() << "\"" << std::endl;
      return 2;
    }
    const auto node = kvasir::server::read_node_settings(settings);
    // From here, the node's own level and format.
    sink->set(dannan::status::console_sink(node.log_format, node.log_level, clock));
    for (const auto& warning : settings.warnings) log.warn(warning);
    const dannan::crypto::openssl::StandardSuite standard;
    return serve(node, log, time, clock, standard);
  } catch (const dannan::config::ConfigError& e) {
    log.error(e.what());
    return 2;
  } catch (const std::exception& e) {
    log.error(e.what());
    return 1;
  }
}
