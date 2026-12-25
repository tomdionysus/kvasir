//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "kvasir/exec/session.h"

namespace kvasir::exec {

// For the tests that ask nothing of the node's connections.
class NoProcesses : public ProcessList {
 public:
  std::vector<Process> processes() const override { return {}; }
};
inline const NoProcesses no_processes;

// A session whose commits are decided at once on its own store, for the tests
// that are not about the wait for them: a statement runs to its end.
class DrivenSession : public Session {
 public:
  DrivenSession(const VariableRegistry& registry, catalog::Catalog& catalog, txn::Store& rows, const dannan::contract::WallClock& clock,
                const ProcessList& processes, SessionInfo info)
      : Session(registry, catalog, rows, clock, processes, std::move(info)), _store(rows) {}

  Outcome execute(const sql::Statement& statement) {
    return drive([&] { return Session::execute(statement); });
  }
  Outcome execute_prepared(uint32_t id, const std::vector<Parameter>& parameters) {
    return drive([&] { return Session::execute_prepared(id, parameters); });
  }

 private:
  template <class Run>
  Outcome drive(const Run& run) {
    for (;;) {
      try {
        return run();
      } catch (const CommitNeeded&) {
      }
      const auto transaction = take_commit();
      const auto answer = _store.commit(*transaction) ? txn::Commits::Answer::committed : txn::Commits::Answer::table_gone;
      if (auto outcome = commit_answered(answer)) return std::move(*outcome);
    }
  }

  txn::Store& _store;
};

}  // namespace kvasir::exec
