//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dannan/config/config.h"
#include "dannan/crypto/relaxation.h"
#include "dannan/status/log.h"
#include "kvasir/exec/variables.h"

// What a Kvasir node reads at start, through Dannan's settings reader (a YAML
// file, secrets.yaml beside it, KVASIR_* variables, then flags). A setting it
// cannot work with stops it at start, naming the setting (discipline 3: a
// configuration the node cannot work with is refused at startup).
namespace kvasir::server {

struct NodeSettings {
  std::string host = "0.0.0.0";
  uint16_t port = 3306;
  // Clients sign in only over TLS, so a node has both.
  std::string certificate;
  std::string key;
  // The default acknowledgement level; there is no built-in one (ruling 11).
  std::string ack_level;
  // "<name>:<credential>" items (server/accounts.h); at least one.
  std::vector<std::string> users;
  // max_allowed_packet, in bytes: 1024 to 1 GiB, a multiple of 1024.
  uint64_t max_allowed_packet = exec::default_max_allowed_packet;
  // The log's filter and form (the stack's log.level and log.format).
  dannan::status::LogLevel log_level = dannan::status::LogLevel::info;
  dannan::status::LogFormat log_format = dannan::status::LogFormat::text;
  // What the MySQL listener takes that is not post-quantum, for MySQL's
  // clients: a classical key exchange group, and the operator's classical
  // (ECDSA or Ed25519) certificate. Each is admitted and WARNed at every
  // handshake that uses it, unless its setting refuses it.
  dannan::crypto::Relaxation classical_groups;
  dannan::crypto::Relaxation classical_certificate;
};

// Adds the settings to `reader`, for reading and for its usage text: Kvasir's
// own, and the toggles that refuse each Relaxation (Dannan's
// tls.relaxations.<name>.refuse).
void add_node_settings(dannan::config::Reader& reader);

// Reads and checks them. Throws dannan::config::ConfigError naming the
// setting and where it came from.
NodeSettings read_node_settings(const dannan::config::Settings& settings);

}  // namespace kvasir::server
