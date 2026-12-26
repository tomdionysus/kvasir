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
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "dannan/contract/completion.h"
#include "kvasir/catalog/catalog.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/store.h"

// A node's store filled from the ranges before it serves anyone
// (TODO/2026-12-24-storage-design.md, "Opening"): the catalog's table first,
// then every table it defines. All of it or a reason why not: a node never
// serves a store that lacks a table or a row it could not read. Where there is no
// catalog yet it is made, by whichever node comes first. A table the catalog names
// that is not there has lost its rows: that refuses the opening, by name.
//
// Thread safety: none of its own. Its calls and completions run on the ledger's
// one executor. It outlives the opening it was asked for,
// or is stopped, and then the reads still out.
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
  // Nothing when the store is open, otherwise why it is not.
  using Done = std::function<void(std::optional<std::string> refused)>;

  // `catalog` is over `store`, which is empty.
  Opening(txn::Ledger& ledger, txn::Store& store, const Catalog& catalog, Settings settings, dannan::contract::Schedule schedule);

  // Once. `done` is told once, never inline, with nothing still being read;
  // after stop(), never.
  void open(Done done);

  // Before the ledger goes: nothing more is read, and no pause is left on the
  // clock. Whoever stops it is going, and waits for no answer.
  void stop();

 private:
  struct Wanted {
    txn::TableId table;
    std::string name;
  };
  void read(const Wanted& wanted, size_t tried);
  // After a pause, or at once when `now`.
  void again(const Wanted& wanted, size_t tried, bool now);
  void make_catalog(const Wanted& wanted, size_t tried);
  void took(const Wanted& wanted);
  void more();

  txn::Ledger& _ledger;
  txn::Store& _store;
  const Catalog& _catalog;
  const Settings _settings;
  const dannan::contract::Schedule _schedule;
  Done _done;
  std::vector<Wanted> _wanted;
  size_t _next = 0;
  size_t _under_way = 0;
  // Takes back a table's pause, by its id, until it has passed.
  std::map<txn::TableId, dannan::contract::Cancel> _pauses;
  bool _stopped = false;
  std::optional<std::string> _refused;
};

}  // namespace kvasir::catalog
