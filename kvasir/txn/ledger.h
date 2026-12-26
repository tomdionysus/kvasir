//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/txn/store.h"

// What a commit needs of the ranges (TODO/2026-12-24-storage-design.md, "The
// ranges adapter"): rows and unique names go in as the store has them, and are
// read back so. Which range a table is in, and how a row lies there, are the
// ledger's own business.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on one executor.
namespace kvasir::txn {

class Ledger {
 public:
  // Committed; refused, a row or a name not being at the stamp expected, or a
  // rival's intent being met; unknown; unavailable, no rival having won but the
  // cluster or this node not able to take it; absent, a table it writes not being
  // there; or too_many_ranges, before anything
  // was begun. All but committed and unknown took no effect.
  enum class Answer : uint8_t { committed, refused, unknown, unavailable, absent, too_many_ranges };
  // `stamp` is a committed one's commit stamp, zero otherwise. `why` says, for a
  // person, why an unavailable one was not taken; empty where nobody said.
  using Committed = std::function<void(Answer, uint64_t stamp, std::string why)>;

  // Rows by table and key, unique names by table and name; and tables asked only
  // whether they are there.
  struct Keys {
    std::set<std::pair<TableId, std::string>> rows;
    std::set<std::pair<TableId, std::string>> names;
    std::set<TableId> tables = {};
  };
  // One entry for every row and name asked for, there or not, and the counters
  // of every table asked about that has any. But of a table that is not there, never
  // made or dropped, only its number in `absent`: a row is not told as missing for
  // want of its table.
  struct Agreed {
    std::vector<Store::AgreedRow> rows;
    std::vector<Store::AgreedName> names;
    std::vector<Store::Counters> counters = {};
    std::vector<TableId> absent = {};
  };
  // None: not to be had now, so try again.
  using Read = std::function<void(std::optional<Agreed>)>;

  virtual ~Ledger() = default;

  // Commits all of `writes` or none of it, but for the counters: they rise to
  // at least those given, refuse nothing, and may have risen for a commit that
  // took no effect. `done` is posted once, by the
  // ledger's own deadline.
  virtual void commit(Store::Prepared writes, Committed done) = 0;

  // Reads strictly, after everything this ledger answered before: a commit it
  // answered unknown is in what is read or takes no effect after it, and a
  // transaction met in the rows is finished first. `done` is posted once, by
  // the ledger's own deadline.
  virtual void read(Keys keys, Read done) = 0;

  // The same of all a table holds: every row and name in it, deleted ones it
  // still keeps among them, and its counters if it has any. A table there with
  // nothing in it is empty; one not there is absent.
  virtual void read_table(TableId table, Read done) = 0;

  // The table as this node holds it, which may be old: for a node cut off, that
  // read_table() cannot answer. Of a transaction met in it nothing is waited for
  // or finished; what stood before it is answered. Absent here says nothing of
  // whether the cluster has the table.
  virtual void read_table_held(TableId table, Read done) = 0;

  // Where a draw's values begin; none: the table is not there, and nothing was drawn.
  struct Drawn {
    std::optional<Store::Counters> first;
  };
  // Moves the table's counters past values that are then the caller's alone. None: not
  // to be had now, or not known, and then they may be drawn and are nobody's: try
  // again. `done` is posted once, by the ledger's own deadline.
  virtual void draw(TableId table, const Store::Draw& draw, std::function<void(std::optional<Drawn>)> done) = 0;
};

}  // namespace kvasir::txn
