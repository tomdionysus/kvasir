//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The node's connections as MySQL's process list shows them, which is what a
// statement that names it reads (SHOW PROCESSLIST,
// information_schema.PROCESSLIST).
namespace kvasir::exec {

struct Process {
  uint64_t id = 0;
  std::string user;
  // address:port.
  std::string host;
  std::optional<std::string> database;
  // "Sleep", "Query", "Execute", "Connect" and MySQL's other names.
  std::string command;
  // Whole seconds since the last command began, whether or not it has ended.
  int64_t seconds = 0;
  // Empty for a connection that waits for its client's next command.
  std::string state;
  // The statement that runs, whole.
  std::optional<std::string> info;
};

class ProcessList {
 public:
  virtual ~ProcessList() = default;
  // Every connection now, by id. Safe from any thread; waits only on locks held
  // for no I/O. Each connection's fields are of one moment, the list's are not.
  virtual std::vector<Process> processes() const = 0;
};

}  // namespace kvasir::exec
