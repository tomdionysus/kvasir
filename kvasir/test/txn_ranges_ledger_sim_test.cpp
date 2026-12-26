//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/test/ranges_ledger_world.h"
#include "kvasir/txn/ledger_commits.h"
#include "kvasir/txn/row_codec.h"

namespace kvasir::txn {
namespace {

using namespace cross_range;
using Bed = LedgerBed;

// A row of one column, holding the unique name `name`, over what is at `expected`.
void put(Store::Prepared& writes, uint64_t table, const std::string& key, const std::string& value, const std::string& name, uint64_t expected = 0) {
  writes.rows.push_back(Store::Write{table, key, expected, Row{value}, {name}});
  writes.names.push_back(Store::NameWrite{table, name, expected, key});
}

// In one range: another node reads the row and its name at the commit's stamp,
// and what is not there as not there. Then they are deleted.
TEST(TxnRangesLedgerSim, ACommitInOneTableIsReadBackAtItsStamp) {
  Bed b;
  ASSERT_TRUE(b.make({1}));
  Store::Prepared writes;
  put(writes, 1, "a", "x", "n");
  const auto [answer, stamp] = b.commit(0, writes);
  ASSERT_EQ(answer, Ledger::Answer::committed);
  EXPECT_GT(stamp, 0u);
  const Ledger::Keys keys{{{1, "a"}, {1, "none"}}, {{1, "n"}, {1, "none"}}};
  auto agreed = b.read(1, keys);
  ASSERT_TRUE(agreed);
  ASSERT_EQ(agreed->rows.size(), 2u);
  EXPECT_EQ(agreed->rows[0].key, "a");
  EXPECT_EQ(agreed->rows[0].stamp, stamp);
  EXPECT_EQ(agreed->rows[0].row, Row{"x"});
  EXPECT_EQ(agreed->rows[0].unique, std::vector<std::string>{"n"});
  EXPECT_EQ(agreed->rows[1].stamp, 0u);
  EXPECT_FALSE(agreed->rows[1].row);
  ASSERT_EQ(agreed->names.size(), 2u);
  EXPECT_EQ(agreed->names[0].stamp, stamp);
  EXPECT_EQ(agreed->names[0].key, "a");
  EXPECT_EQ(agreed->names[1].stamp, 0u);
  EXPECT_FALSE(agreed->names[1].key);

  Store::Prepared gone;
  gone.rows.push_back(Store::Write{1, "a", stamp, std::nullopt, {}});
  gone.names.push_back(Store::NameWrite{1, "n", stamp, std::nullopt});
  ASSERT_EQ(b.commit(1, gone).first, Ledger::Answer::committed);
  agreed = b.read(0, keys);
  ASSERT_TRUE(agreed);
  EXPECT_FALSE(agreed->rows.at(0).row);
  EXPECT_EQ(agreed->rows.at(0).stamp, 0u);
  EXPECT_FALSE(agreed->names.at(0).key);
}

// Over two tables: both at one stamp, or, one row having moved on, neither.
TEST(TxnRangesLedgerSim, ACommitOverTwoTablesIsWholeOrNotAtAll) {
  Bed b;
  ASSERT_TRUE(b.make({1, 2}));
  Store::Prepared both;
  put(both, 1, "a", "x", "n");
  put(both, 2, "a", "y", "n");
  const auto [answer, stamp] = b.commit(0, both);
  ASSERT_EQ(answer, Ledger::Answer::committed);
  Store::Prepared stale;
  put(stale, 1, "b", "z", "m");
  put(stale, 2, "a", "z", "n");
  EXPECT_EQ(b.commit(1, stale).first, Ledger::Answer::refused);
  const auto agreed = b.read(2, {{{1, "a"}, {1, "b"}, {2, "a"}}, {}});
  ASSERT_TRUE(agreed);
  ASSERT_EQ(agreed->rows.size(), 3u);
  EXPECT_EQ(agreed->rows[0].row, Row{"x"});
  EXPECT_EQ(agreed->rows[0].stamp, stamp);
  EXPECT_FALSE(agreed->rows[1].row);
  EXPECT_EQ(agreed->rows[2].row, Row{"y"});
  EXPECT_EQ(agreed->rows[2].stamp, stamp);
}

// All of one table and nothing of another; its counters too, though it holds no
// row; a table made and never written is empty, and one never made is absent.
TEST(TxnRangesLedgerSim, AWholeTableIsRead) {
  Bed b;
  b.world.with_slots(8);
  ASSERT_TRUE(b.make({1, 2, 3, 4}));
  Store::Prepared writes;
  put(writes, 1, "a", "x", "n");
  put(writes, 1, "b", "y", "m");
  put(writes, 2, "c", "z", "n");
  writes.counters.push_back({1, 5, 1});
  const auto [answer, stamp] = b.commit(0, writes);
  ASSERT_EQ(answer, Ledger::Answer::committed);
  auto agreed = b.read_table(1, 1);
  ASSERT_TRUE(agreed);
  ASSERT_EQ(agreed->rows.size(), 2u);
  EXPECT_EQ(agreed->rows[0].key, "a");
  EXPECT_EQ(agreed->rows[0].row, Row{"x"});
  EXPECT_EQ(agreed->rows[1].key, "b");
  EXPECT_EQ(agreed->rows[1].stamp, stamp);
  ASSERT_EQ(agreed->names.size(), 2u);
  EXPECT_EQ(agreed->names[0].name, "m");
  EXPECT_EQ(agreed->names[0].key, "b");
  ASSERT_EQ(agreed->counters.size(), 1u);
  EXPECT_EQ(agreed->counters[0].next_auto, 5u);

  Store::Prepared only;
  only.counters.push_back({3, 7, 1});
  ASSERT_EQ(b.commit(0, only).first, Ledger::Answer::committed);
  agreed = b.read_table(1, 3);
  ASSERT_TRUE(agreed);
  EXPECT_TRUE(agreed->rows.empty());
  ASSERT_EQ(agreed->counters.size(), 1u);
  EXPECT_EQ(agreed->counters[0].next_auto, 7u);

  agreed = b.read_table(1, 4);
  ASSERT_TRUE(agreed);
  EXPECT_TRUE(agreed->rows.empty() && agreed->names.empty() && agreed->counters.empty());
  EXPECT_TRUE(agreed->absent.empty());

  agreed = b.read_table(1, 5);
  ASSERT_TRUE(agreed);
  EXPECT_EQ(agreed->absent, std::vector<TableId>{5});
}

// A table is there from the commit that makes it to the one that drops it, and a
// write to it before or after is told so, whole: nothing goes to the table beside
// it. Read, it is named absent, and no row of it is told as missing.
TEST(TxnRangesLedgerSim, ATableIsThereFromItsMakingToItsDropping) {
  Bed b;
  ASSERT_TRUE(b.make({1}));
  Store::Prepared one, both;
  put(one, 2, "a", "x", "n");
  put(both, 1, "a", "x", "n");
  put(both, 2, "a", "x", "n");
  const Ledger::Keys keys{{{1, "a"}, {2, "a"}}, {{2, "n"}}};
  const auto refused = [&] {
    EXPECT_EQ(b.commit(1, one), Told(Ledger::Answer::absent, 0));
    EXPECT_EQ(b.commit(1, both), Told(Ledger::Answer::absent, 0));
    const auto agreed = b.read(2, keys);
    ASSERT_TRUE(agreed);
    EXPECT_EQ(agreed->absent, std::vector<TableId>{2});
    ASSERT_EQ(agreed->rows.size(), 1u);
    EXPECT_EQ(agreed->rows[0].table, 1u);
    EXPECT_FALSE(agreed->rows[0].row);
    EXPECT_TRUE(agreed->names.empty());
  };
  refused();

  // Made, and dropped, in one commit with a row of the table that names it, as the
  // catalog's does.
  Store::Prepared made;
  put(made, 1, "t", "2", "i2");
  made.tables = {{2, true}};
  const auto [answer, stamp] = b.commit(0, made);
  ASSERT_EQ(answer, Ledger::Answer::committed);
  Store::Prepared again;
  again.tables = {{2, true}};
  EXPECT_EQ(b.commit(1, again).first, Ledger::Answer::refused);
  ASSERT_EQ(b.commit(1, one).first, Ledger::Answer::committed);
  Store::Prepared dropped;
  dropped.rows.push_back(Store::Write{1, "t", stamp, std::nullopt, {}});
  dropped.names.push_back(Store::NameWrite{1, "i2", stamp, std::nullopt});
  dropped.tables = {{2, false}};
  ASSERT_EQ(b.commit(0, dropped).first, Ledger::Answer::committed);
  b.world.settle();
  refused();
}

// Whether a table is there is told of one with no rows as of any other.
TEST(TxnRangesLedgerSim, ATableIsAskedAfterByItselfAlone) {
  Bed b;
  ASSERT_TRUE(b.make({1}));
  Ledger::Keys keys;
  keys.tables = {1, 2};
  const auto agreed = b.read(1, keys);
  ASSERT_TRUE(agreed);
  EXPECT_EQ(agreed->absent, std::vector<TableId>{2});
  EXPECT_TRUE(agreed->rows.empty() && agreed->names.empty());
}

// A row written while another node drops its table: either it was committed before
// the drop, or its client is told that it was not. None is taken after it.
TEST(TxnRangesLedgerSim, ARowIsNotTakenByATableBeingDropped) {
  size_t before = 0, late = 0;
  for (uint64_t ms = 0; ms < 16; ++ms) {
    SCOPED_TRACE(ms);
    Bed b;
    ASSERT_TRUE(b.make({1, 2}));
    Store::Prepared dropped, row;
    put(dropped, 1, "gone", "2", "i2");
    dropped.tables = {{2, false}};
    put(row, 2, "a", "x", "n");
    std::optional<Told> drop, insert;
    b.world.sim().after(8,
                        [&] { b.ledger(0).commit(dropped, [&](Ledger::Answer answer, uint64_t stamp, const std::string&) { drop = Told(answer, stamp); }); });
    b.world.sim().after(ms, [&] { b.ledger(1).commit(row, [&](Ledger::Answer answer, uint64_t stamp, const std::string&) { insert = Told(answer, stamp); }); });
    b.world.sim().run_until([&] { return drop && insert; }, 1'000'000);
    ASSERT_TRUE(drop && insert);
    b.world.settle();
    ASSERT_EQ(drop->first, Ledger::Answer::committed);
    if (insert->first == Ledger::Answer::committed) {
      ++before;
      EXPECT_LT(insert->second, drop->second);
    } else {
      ++late;
      EXPECT_TRUE(insert->first == Ledger::Answer::absent || insert->first == Ledger::Answer::refused);
    }
    const auto agreed = b.read_table(2, 2);
    ASSERT_TRUE(agreed);
    EXPECT_EQ(agreed->absent, std::vector<TableId>{2});
  }
  // Both happened, or the test showed nothing.
  EXPECT_GT(before, 0u);
  EXPECT_GT(late, 0u);
}

// A dead node's commit is finished before the table is given.
TEST(TxnRangesLedgerSim, AWholeTableIsReadPastADeadNodesCommit) {
  Bed b;
  b.world.dead_key = name_key("n");
  ASSERT_TRUE(b.world.coordinator_dies(World::Death::after_the_commit));
  const auto agreed = b.read_table(1, 1);
  ASSERT_TRUE(agreed);
  ASSERT_EQ(agreed->names.size(), 1u);
  EXPECT_EQ(agreed->names[0].name, "n");
  EXPECT_EQ(agreed->names[0].key, "new");
}

// Two nodes insert at once into one table, each with its own counters: both
// commit, and the greater of each counter is kept. A table with none has none.
TEST(TxnRangesLedgerSim, CountersRiseAndRefuseNobody) {
  Bed b;
  ASSERT_TRUE(b.make({1, 2}));
  Store::Prepared first, second;
  put(first, 1, "a", "x", "n");
  first.counters.push_back({1, 9, 3});
  put(second, 1, "b", "y", "m");
  second.counters.push_back({1, 5, 7});
  std::vector<Ledger::Answer> told;
  const auto tell = [&](Ledger::Answer answer, uint64_t, const std::string&) { told.push_back(answer); };
  b.ledger(0).commit(first, tell);
  b.ledger(1).commit(second, tell);
  b.world.sim().run_until([&] { return told.size() == 2; }, 1'000'000);
  EXPECT_EQ(told, (std::vector<Ledger::Answer>{Ledger::Answer::committed, Ledger::Answer::committed}));
  const auto agreed = b.read(2, {{{1, "a"}, {2, "a"}}, {}});
  ASSERT_TRUE(agreed);
  ASSERT_EQ(agreed->counters.size(), 1u);
  EXPECT_EQ(agreed->counters[0].table, 1u);
  EXPECT_EQ(agreed->counters[0].next_auto, 9u);
  EXPECT_EQ(agreed->counters[0].next_row_id, 7u);
}

TEST(TxnRangesLedgerSim, NothingToWriteIsCommitted) {
  Bed b;
  EXPECT_EQ(b.commit(0, {}), Told(Ledger::Answer::committed, 0));
}

// A dead coordinator's intents, its commit decided: the read finishes it.
TEST(TxnRangesLedgerSim, AReadFinishesTheCommitOfADeadNode) {
  Bed b;
  b.world.dead_key = name_key("n");
  ASSERT_TRUE(b.world.coordinator_dies(World::Death::after_the_commit));
  const auto agreed = b.read(1, {{}, {{1, "n"}, {2, "n"}}});
  ASSERT_TRUE(agreed);
  ASSERT_EQ(agreed->names.size(), 2u);
  EXPECT_EQ(agreed->names[0].key, "new");
  EXPECT_EQ(agreed->names[1].key, "new");
  EXPECT_EQ(agreed->names[0].stamp, agreed->names[1].stamp);
}

// The same undecided: not to be had while its lifetime runs, and put back after.
// A row it does not hold is to be had all along.
TEST(TxnRangesLedgerSim, ALiveTransactionsRowIsNotToBeHadUntilItEnds) {
  Bed b;
  b.world.dead_key = name_key("n");
  ASSERT_TRUE(b.world.coordinator_dies(World::Death::after_every_lay));
  const Ledger::Keys keys{{}, {{1, "n"}, {2, "n"}}};
  EXPECT_FALSE(b.read(1, keys));
  EXPECT_TRUE(b.read(1, {{}, {{1, "other"}}}));
  b.world.outlive();
  const auto agreed = b.read(1, keys);
  ASSERT_TRUE(agreed);
  EXPECT_EQ(agreed->names.at(0).key, "old");
  EXPECT_EQ(agreed->names.at(1).key, "old");
}

TEST(TxnRangesLedgerSim, ARowThatIsNotOneIsToldAndNotGiven) {
  Bed b;
  b.world.dead_key = row_key("k");
  ASSERT_TRUE(b.world.coordinator_dies(World::Death::after_the_commit));
  EXPECT_FALSE(b.read(1, {{{1, "k"}}, {}}));
  EXPECT_EQ(b.damaged, std::vector<dannan::agree::Slot>{1});
}

// The node cut off from every answer at each step of a commit: what it is told
// is what the ranges hold, and where it is told unknown its own read settles it
// for every node.
TEST(TxnRangesLedgerSim, WhatACommitIsToldIsWhatIsRead) {
  Bed b;
  ASSERT_TRUE(b.make({1, 2}));
  size_t unknown = 0;
  for (const bool wide : {false, true}) {
    for (uint64_t ms = 0; ms < 16; ++ms) {
      const auto key = (wide ? "w" : "n") + std::to_string(ms);
      SCOPED_TRACE(key);
      Store::Prepared writes;
      put(writes, 1, key, "x", key);
      if (wide) put(writes, 2, key, "x", key);
      b.world.sim().after(ms, [&] {
        b.world.cluster().block(1, 0);
        b.world.cluster().block(2, 0);
      });
      const auto [answer, stamp] = b.commit(0, writes);
      // Past the cut, had the commit ended before it.
      b.world.settle();
      b.world.cluster().unblock_all();
      Ledger::Keys keys{{{1, key}}, {{1, key}}};
      if (wide) keys.rows.emplace(2, key);
      auto mine = b.read(0, keys);
      if (!mine) {
        b.world.outlive();
        mine = b.read(0, keys);
      }
      const auto theirs = b.read(2, keys);
      ASSERT_TRUE(mine && theirs);
      const auto there = mine->rows.at(0).row.has_value();
      if (answer == Ledger::Answer::committed) {
        EXPECT_TRUE(there);
        EXPECT_EQ(mine->rows[0].stamp, stamp);
      }
      EXPECT_NE(answer, Ledger::Answer::refused) << "no rival wrote it";
      if (answer == Ledger::Answer::unavailable) {
        EXPECT_FALSE(there);
      }
      unknown += answer == Ledger::Answer::unknown;
      for (size_t i = 0; i < mine->rows.size(); ++i) {
        EXPECT_EQ(mine->rows[i].row.has_value(), there) << i;
        EXPECT_EQ(theirs->rows.at(i).row, mine->rows[i].row) << i;
        EXPECT_EQ(theirs->rows.at(i).stamp, mine->rows[i].stamp) << i;
      }
      EXPECT_EQ(mine->names.at(0).key.has_value(), there);
    }
  }
  // The cut fell where nobody could tell, or the test showed nothing.
  EXPECT_GT(unknown, 0u);
}

// Cut off before it began: no rival won, in one range or over two.
TEST(TxnRangesLedgerSim, ACommitWithNoMajorityIsUnavailable) {
  Bed b;
  b.world.cluster().block(1, 0);
  b.world.cluster().block(2, 0);
  for (const bool wide : {false, true}) {
    SCOPED_TRACE(wide);
    Store::Prepared writes;
    put(writes, 1, "a", "x", "n");
    if (wide) put(writes, 2, "a", "x", "n");
    EXPECT_EQ(b.commit(0, writes).first, Ledger::Answer::unavailable);
  }
}

// A node whose store is behind: its commit is refused, and then its store holds
// the other node's row.
TEST(TxnRangesLedgerSim, ARefusedCommitLeavesTheStoreWithWhatTheRangesHold) {
  Bed b;
  ASSERT_TRUE(b.make({1}));
  Store::Prepared theirs;
  put(theirs, 1, "a", "theirs", "n");
  theirs.counters.push_back({1, 8, 1});
  ASSERT_EQ(b.commit(1, theirs).first, Ledger::Answer::committed);
  Store store;
  LedgerCommits commits(store, b.ledger(0), b.executor(), {}, b.schedule());
  auto t = std::make_unique<Transaction>(store.begin());
  ASSERT_EQ(store.insert(*t, 1, "a", {"m"}, Row{"mine"}, nullptr), Store::Inserted::inserted);
  std::optional<Commits::Answer> told;
  commits.commit(std::move(t), b.executor(), [&](Commits::Answer answer, const std::string&) { told = answer; });
  b.world.sim().run_until([&] { return told && commits.unsettled() == 0; }, 1'000'000);
  EXPECT_EQ(told, Commits::Answer::refused);
  ASSERT_EQ(commits.unsettled(), 0u);
  auto after = store.begin();
  EXPECT_EQ(store.rows(after, 1), std::vector<Row>{Row{"theirs"}});
  // Nor is a value given that a row of theirs may hold.
  EXPECT_EQ(store.next_auto(1, 1), 8u);
  // Its name came with it, and the refused one is free.
  std::string duplicate;
  EXPECT_EQ(store.insert(after, 1, "b", {"n"}, Row{"x"}, &duplicate), Store::Inserted::duplicate);
  EXPECT_EQ(duplicate, "n");
  EXPECT_EQ(store.insert(after, 1, "b", {"m"}, Row{"x"}, nullptr), Store::Inserted::inserted);
  store.rollback(after);
}

// Two nodes that draw at once are never given one value; a table not there says so.
TEST(TxnRangesLedgerSim, NoValueIsDrawnTwice) {
  Bed b;
  ASSERT_TRUE(b.make({1}));
  Store::Draw draw;
  draw.at_least = {1, 5, 1};
  draw.autos = 9;
  draw.row_ids = 3;
  std::vector<std::optional<Ledger::Drawn>> told;
  const auto keep = [&told](std::optional<Ledger::Drawn> drawn) { told.push_back(std::move(drawn)); };
  b.ledger(0).draw(1, draw, keep);
  b.ledger(1).draw(1, draw, keep);
  b.world.sim().run_until([&] { return told.size() == 2; }, 1'000'000);
  ASSERT_EQ(told.size(), 2u);
  std::set<uint64_t> autos, row_ids;
  for (const auto& one : told) {
    ASSERT_TRUE(one && one->first);
    autos.insert(one->first->next_auto);
    row_ids.insert(one->first->next_row_id);
  }
  EXPECT_EQ(autos, (std::set<uint64_t>{5, 14}));
  EXPECT_EQ(row_ids, (std::set<uint64_t>{1, 4}));
  told.clear();
  b.ledger(0).draw(2, draw, keep);
  b.world.sim().run_until([&] { return told.size() == 1; }, 1'000'000);
  ASSERT_EQ(told.size(), 1u);
  ASSERT_TRUE(told[0]);
  EXPECT_FALSE(told[0]->first);
  EXPECT_TRUE(b.damaged.empty());
}

}  // namespace
}  // namespace kvasir::txn
