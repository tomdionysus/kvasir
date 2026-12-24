//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "kvasir/catalog/catalog.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/store.h"

// A node's store filled from the ranges before it serves anyone
// (TODO/2026-12-24-storage-design.md, "Opening"): the catalog's table first,
// then every table it defines. All of it or a reason why not: a node never
// serves a store that lacks a table or a row it could not read.
//
// Thread safety: none of its own. Its calls and completions run on the ledger's
// one executor. It outlives the opening it was asked for.
namespace kvasir::catalog {

class Opening {
 public:
  struct Settings {
    // Tables read at the same time.
    size_t at_once = 16;
    // How often one table is asked for, and the time between: a range may not
    // answer yet, or hold a transaction that is still being decided.
    size_t tries = 30;
    std::chrono::milliseconds pause{1000};
  };
  using Schedule = std::function<void(std::chrono::milliseconds after, std::function<void()> then)>;
  // Nothing when the store is open, otherwise why it is not.
  using Done = std::function<void(std::optional<std::string> refused)>;

  // `catalog` is over `store`, which is empty.
  Opening(txn::Ledger& ledger, txn::Store& store, const Catalog& catalog, Settings settings, Schedule schedule);

  // Once. `done` is told once, never inline, with nothing still being read.
  void open(Done done);

 private:
  struct Wanted {
    uint64_t table = 0;
    std::string name;
  };
  void read(const Wanted& wanted, size_t tried);
  void took(const Wanted& wanted);
  void more();

  txn::Ledger& _ledger;
  txn::Store& _store;
  const Catalog& _catalog;
  const Settings _settings;
  const Schedule _schedule;
  Done _done;
  std::vector<Wanted> _wanted;
  size_t _next = 0;
  size_t _under_way = 0;
  std::optional<std::string> _refused;
};

}  // namespace kvasir::catalog
