//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <gtest/gtest.h>

#include <utility>
#include <vector>

#include "kvasir/txn/store.h"

namespace kvasir::test {

// Forgets a table of a store with no ledger under it, whose rows are then what its
// range still holds.
class Forgotten {
 public:
  Forgotten(txn::Store& store, txn::TableId table) : _store(store), _table(table) {
    for (const auto& key : store.latest_keys(table, ""))
      if (auto latest = store.latest(table, key)) _rows.push_back({table, key, latest->stamp, std::move(latest->row), {}});
    store.forget_table(table);
    EXPECT_TRUE(store.is_unread(table));
  }
  // As a node that has read it.
  void read_again() { EXPECT_TRUE(_store.open_table(_table, _store.marking(_table).value_or(0), std::move(_rows), {}, {})); }

 private:
  txn::Store& _store;
  const txn::TableId _table;
  std::vector<txn::Store::AgreedRow> _rows;
};

}  // namespace kvasir::test
