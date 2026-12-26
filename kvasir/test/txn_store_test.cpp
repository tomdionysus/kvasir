//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The node's rows and transactions. The MySQL 8.4 manual, "Consistent
// Nonlocking Reads": a REPEATABLE READ transaction reads the snapshot its
// first read took, and sees its own changes; READ COMMITTED takes a fresh
// one each statement. "Locks Set by Different SQL Statements in InnoDB": an
// insert locks its row, and a duplicate key is judged against the latest
// committed row. The design: a commit makes all of a transaction's writes
// visible at once; a failed statement undoes only itself.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "kvasir/txn/store.h"

namespace kvasir::txn {
namespace {

Row row(const std::string& v) { return Row{v}; }

std::vector<std::string> values(Store& s, Transaction& t, uint64_t table) {
  std::vector<std::string> out;
  for (const auto& r : s.rows(t, table)) out.push_back(r.at(0).value_or("NULL"));
  return out;
}

TEST(TxnStore, ACommitIsSeenByLaterTransactionsOnly) {
  Store s;
  auto writer = s.begin();
  auto reader = s.begin();
  EXPECT_EQ(s.insert(writer, 1, "b", {}, row("b"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(writer, 1, "a", {}, row("a"), nullptr), Store::Inserted::inserted);
  // Its own writes, in key order; nobody else's.
  EXPECT_EQ(values(s, writer, 1), (std::vector<std::string>{"a", "b"}));
  EXPECT_TRUE(values(s, reader, 1).empty());
  EXPECT_TRUE(s.commit(writer));
  // The reader's snapshot was taken at its first read: still nothing.
  EXPECT_TRUE(values(s, reader, 1).empty());
  // READ COMMITTED: a fresh snapshot each statement.
  s.take_snapshot(reader, true);
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"a", "b"}));
  auto later = s.begin();
  EXPECT_EQ(values(s, later, 1), (std::vector<std::string>{"a", "b"}));
}

TEST(TxnStore, RollbackLeavesNothing) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "a", {}, row("a"), nullptr);
  EXPECT_TRUE(t.has_writes());
  s.rollback(t);
  EXPECT_FALSE(t.has_writes());
  auto u = s.begin();
  EXPECT_TRUE(values(s, u, 1).empty());
  // Its lock is gone too.
  EXPECT_EQ(s.insert(u, 1, "a", {}, row("a"), nullptr), Store::Inserted::inserted);
}

TEST(TxnStore, DuplicatesAndLocks) {
  Store s;
  auto t = s.begin();
  std::string which = "unset";
  EXPECT_EQ(s.insert(t, 1, "k1", {"e:1"}, row("1"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(t, 1, "k1", {}, row("x"), &which), Store::Inserted::duplicate);
  EXPECT_EQ(which, "");
  EXPECT_EQ(s.insert(t, 1, "k2", {"e:1"}, row("2"), &which), Store::Inserted::duplicate);
  EXPECT_EQ(which, "e:1");
  // Another transaction meets the locks of rows not yet committed.
  auto other = s.begin();
  EXPECT_EQ(s.insert(other, 1, "k1", {}, row("y"), nullptr), Store::Inserted::locked);
  EXPECT_EQ(s.insert(other, 1, "k3", {"e:1"}, row("y"), nullptr), Store::Inserted::locked);
  // Another table's keys are its own.
  EXPECT_EQ(s.insert(other, 2, "k1", {"e:1"}, row("z"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.commit(t));
  // Committed: a duplicate whatever the snapshot.
  EXPECT_EQ(s.insert(other, 1, "k1", {}, row("y"), &which), Store::Inserted::duplicate);
  EXPECT_EQ(which, "");
  EXPECT_EQ(s.insert(other, 1, "k3", {"e:1"}, row("y"), &which), Store::Inserted::duplicate);
  EXPECT_EQ(which, "e:1");
  EXPECT_EQ(s.insert(other, 1, "k3", {"e:2"}, row("3"), nullptr), Store::Inserted::inserted);
}

TEST(TxnStore, AFailedStatementUndoesOnlyItself) {
  Store s;
  auto t = s.begin();
  s.begin_statement(t);
  s.insert(t, 1, "a", {}, row("a"), nullptr);
  s.begin_statement(t);
  s.insert(t, 1, "b", {"u:b"}, row("b"), nullptr);
  s.undo_statement(t);
  EXPECT_EQ(values(s, t, 1), (std::vector<std::string>{"a"}));
  // The undone row's locks are free.
  auto other = s.begin();
  EXPECT_EQ(s.insert(other, 1, "b", {"u:b"}, row("b"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(other, 1, "a", {}, row("a"), nullptr), Store::Inserted::locked);
}

// Rolling back to a savepoint undoes the writes after it, over the same keys
// too, and keeps their locks; a failed statement after it, or after the
// savepoints are forgotten, undoes itself alone.
TEST(TxnStore, RollingBackToASavepoint) {
  Store s;
  auto t = s.begin();
  s.begin_statement(t);
  s.insert(t, 1, "a", {"u:a"}, row("a"), nullptr);
  const auto first = s.savepoint(t);
  s.begin_statement(t);
  s.update(t, 1, "a", "a", {"u:b"}, row("b"), nullptr);
  const auto second = s.savepoint(t);
  s.begin_statement(t);
  s.remove(t, 1, "a");
  s.insert(t, 1, "c", {}, row("c"), nullptr);
  s.begin_statement(t);
  s.insert(t, 1, "d", {}, row("d"), nullptr);
  s.undo_statement(t);
  EXPECT_EQ(values(s, t, 1), (std::vector<std::string>{"c"}));
  s.rollback_to(t, second);
  EXPECT_EQ(values(s, t, 1), (std::vector<std::string>{"b"}));
  s.rollback_to(t, first);
  s.rollback_to(t, first);
  EXPECT_EQ(values(s, t, 1), (std::vector<std::string>{"a"}));
  // A statement undone with nothing begun since frees no lock kept.
  s.undo_statement(t);
  auto other = s.begin();
  EXPECT_EQ(s.insert(other, 1, "c", {}, row("x"), nullptr), Store::Inserted::locked);
  EXPECT_EQ(s.insert(other, 1, "d", {}, row("x"), nullptr), Store::Inserted::inserted);
  s.rollback(other);
  s.begin_statement(t);
  s.insert(t, 1, "e", {}, row("e"), nullptr);
  s.forget_savepoints(t);
  s.begin_statement(t);
  s.insert(t, 1, "f", {}, row("f"), nullptr);
  s.undo_statement(t);
  EXPECT_EQ(values(s, t, 1), (std::vector<std::string>{"a", "e"}));
  ASSERT_TRUE(s.commit(t));
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"a", "e"}));
}

// A table dropped under a transaction that wrote it, or locked a row or a
// range of it, refuses that transaction's commit whole; one that only read it
// commits, as does the next.
TEST(TxnStore, ADroppedTableRefusesItsWritersCommits) {
  Store s;
  for (const uint64_t table : {1, 2, 12}) s.create_table(table);
  auto setup = s.begin();
  s.insert(setup, 1, "a", {}, row("a"), nullptr);
  EXPECT_TRUE(s.commit(setup));
  auto writer = s.begin();
  auto locker = s.begin();
  auto ranger = s.begin();
  auto reader = s.begin();
  auto elsewhere = s.begin();
  auto undone = s.begin();
  EXPECT_EQ(s.insert(writer, 1, "b", {}, row("b"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(writer, 2, "b", {}, row("b"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.lock_rows(locker, 1, {"a"}, Store::LockMode::shared));
  EXPECT_TRUE(s.lock_range(ranger, 1, {"c", true, "d", true}));
  s.take_snapshot(reader, false);
  EXPECT_EQ(values(s, reader, 1).size(), 1u);
  // Table 12 is not table 1.
  EXPECT_EQ(s.insert(elsewhere, 12, "e", {}, row("e"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(undone, 1, "f", {}, row("f"), nullptr), Store::Inserted::inserted);
  s.drop_table(1);
  EXPECT_FALSE(s.commit(writer));
  EXPECT_FALSE(s.commit(locker));
  EXPECT_FALSE(s.commit(ranger));
  EXPECT_TRUE(s.commit(reader));
  EXPECT_TRUE(s.commit(elsewhere));
  s.rollback(undone);
  auto after = s.begin();
  EXPECT_TRUE(values(s, after, 2).empty());
  EXPECT_EQ(values(s, after, 12).size(), 1u);
  EXPECT_EQ(s.insert(after, 2, "b", {}, row("b"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.commit(after));
}

TEST(TxnStore, ASnapshotReadsNoNewerTable) {
  Store s;
  s.create_table(1);
  auto t = s.begin();
  EXPECT_TRUE(s.readable(t, 1));
  s.take_snapshot(t, false);
  s.create_table(2);
  EXPECT_TRUE(s.readable(t, 1));
  EXPECT_FALSE(s.readable(t, 2));
  auto later = s.begin();
  EXPECT_TRUE(s.readable(later, 2));
  s.take_snapshot(later, false);
  EXPECT_TRUE(s.readable(later, 2));
  s.take_snapshot(t, true);
  EXPECT_TRUE(s.readable(t, 2));
}

TEST(TxnStore, CountersAndDrops) {
  Store s;
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 1u);
  EXPECT_EQ(s.reserve_auto(1, 1, 2), 2u);
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 4u);
  s.saw_auto(1, 1, 10);
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 11u);
  s.saw_auto(1, 1, 3);
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 12u);
  // AUTO_INCREMENT = 5 as a table option. Reading the next value takes none.
  EXPECT_EQ(s.next_auto(2, 5), 5u);
  EXPECT_EQ(s.next_auto(2, 1), 1u);
  EXPECT_EQ(s.reserve_auto(2, 5, 1), 5u);
  EXPECT_EQ(s.next_auto(2, 5), 6u);
  EXPECT_EQ(s.next_auto(1, 1), 13u);
  EXPECT_EQ(s.next_auto(1, 1), 13u);
  EXPECT_EQ(s.next_row_id(1), 1u);
  EXPECT_EQ(s.next_row_id(1), 2u);
  auto t = s.begin();
  s.insert(t, 1, "a", {}, row("a"), nullptr);
  EXPECT_TRUE(s.commit(t));
  s.drop_table(1);
  auto u = s.begin();
  EXPECT_TRUE(values(s, u, 1).empty());
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 1u);
}

// What table 1 is short of now; nothing wanted is all zeros.
Store::Draw short_of(const Store& s) { return s.wanted(1).value_or(Store::Draw{}); }

// Another node may write: a value is given only once it was drawn, and one refused has
// taken nothing. Hidden row ids are drawn as AUTO_INCREMENT values are.
TEST(TxnStore, ValuesAreGivenOnlyFromWhatWasDrawn) {
  Store s;
  s.draw_values();
  EXPECT_FALSE(s.wanted(1));
  // From the table option's start on.
  EXPECT_THROW(s.reserve_auto(1, 5, 1), TableUnread);
  EXPECT_EQ(short_of(s).at_least.next_auto, 5u);
  EXPECT_EQ(short_of(s).autos, 9u);
  EXPECT_EQ(short_of(s).row_ids, 0u);
  EXPECT_THROW(s.next_row_id(1), TableUnread);
  EXPECT_EQ(short_of(s).row_ids, 9u);
  s.drawn(1, short_of(s), {1, 20, 40});
  EXPECT_FALSE(s.wanted(1));
  EXPECT_EQ(s.next_auto(1, 5), 20u);
  EXPECT_EQ(s.reserve_auto(1, 5, 1), 20u);
  EXPECT_EQ(s.reserve_auto(1, 5, 8), 21u);
  EXPECT_THROW(s.reserve_auto(1, 5, 1), TableUnread);
  EXPECT_EQ(s.next_row_id(1), 40u);
  EXPECT_EQ(s.next_row_id(1), 41u);
}

// Another node's commits raise the counter past the block, which is this node's still.
// What is drawn next goes on from what is left, or leaves it as a gap.
TEST(TxnStore, WhatIsLeftOfADrawIsKept) {
  Store s;
  s.draw_values();
  EXPECT_THROW(s.reserve_auto(1, 1, 1), TableUnread);
  s.drawn(1, short_of(s), {1, 1, 0});
  EXPECT_EQ(s.reserve_auto(1, 1, 7), 1u);
  auto t = s.begin();
  s.insert(t, 1, "a", {}, row("a"), nullptr);
  ASSERT_TRUE(s.prepare(t));
  s.settle(t, {}, {}, {{1, 500, 0}});
  EXPECT_EQ(s.next_auto(1, 1), 8u);
  EXPECT_THROW(s.reserve_auto(1, 1, 3), TableUnread);
  s.drawn(1, short_of(s), {1, 10, 0});
  EXPECT_EQ(s.reserve_auto(1, 1, 3), 8u);
  // 11 to 28 are left.
  EXPECT_THROW(s.reserve_auto(1, 1, 30), TableUnread);
  s.drawn(1, short_of(s), {1, 600, 0});
  EXPECT_EQ(s.reserve_auto(1, 1, 30), 600u);
}

TEST(TxnStore, NoValueIsGivenBelowOneGivenExplicitly) {
  Store s;
  s.draw_values();
  EXPECT_THROW(s.reserve_auto(1, 1, 1), TableUnread);
  s.drawn(1, short_of(s), {1, 10, 0});
  s.saw_auto(1, 1, 12);
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 13u);
  s.saw_auto(1, 1, 5);
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 14u);
  s.saw_auto(1, 1, 100);
  EXPECT_THROW(s.reserve_auto(1, 1, 1), TableUnread);
  EXPECT_EQ(short_of(s).at_least.next_auto, 101u);
  // One that comes while they are drawn counts too.
  const auto draw = short_of(s);
  s.saw_auto(1, 1, 103);
  s.drawn(1, draw, {1, 101, 0});
  EXPECT_EQ(s.reserve_auto(1, 1, 1), 104u);
}

// All a statement may need is drawn at once, and more beyond it each time, to a bound.
TEST(TxnStore, WhatIsDrawnGrowsWithUseToABound) {
  Store s;
  s.draw_values();
  EXPECT_THROW(s.reserve_auto(1, 1, 1, 50), TableUnread);
  EXPECT_EQ(short_of(s).autos, 58u);
  uint64_t next = 1;
  for (const uint64_t ahead : {8, 16, 32, 64, 128, 256, 512, 1024, 1024, 1024}) {
    SCOPED_TRACE(next);
    const uint64_t whole = next == 1 ? 50 : 1;
    EXPECT_EQ(short_of(s).autos, whole + ahead);
    const auto draw = short_of(s);
    s.drawn(1, draw, {1, next, 0});
    ASSERT_EQ(s.reserve_auto(1, 1, whole + ahead), next);
    next += whole + ahead;
    ASSERT_THROW(s.reserve_auto(1, 1, 1), TableUnread);
  }
}

// Drawing would give nothing there: the key alone says whether the last is free.
TEST(TxnStore, NothingIsDrawnWhereTheNumbersEnd) {
  constexpr uint64_t last = std::numeric_limits<uint64_t>::max();
  Store s;
  s.draw_values();
  EXPECT_THROW(s.reserve_auto(1, last - 3, 1), TableUnread);
  s.drawn(1, short_of(s), {1, last - 3, 0});
  EXPECT_EQ(s.reserve_auto(1, 1, 3), last - 3);
  EXPECT_EQ(s.reserve_auto(1, 1, 1), last);
}

// Its set was formed again: its counter may have gone back, and the block with it.
TEST(TxnStore, WhatWasDrawnOfATableForgottenIsNotGiven) {
  Store s;
  s.draw_values();
  EXPECT_THROW(s.reserve_auto(1, 1, 1), TableUnread);
  const auto draw = short_of(s);
  s.drawn(1, draw, {1, 1, 0});
  s.forget_table(1);
  EXPECT_FALSE(s.wanted(1));
  s.drawn(1, draw, {1, 1, 0});
  ASSERT_TRUE(s.open_table(1, s.marking(1).value_or(0), {}, {}, {{1, 7, 1}}));
  EXPECT_THROW(s.reserve_auto(1, 1, 1), TableUnread);
  EXPECT_EQ(short_of(s).at_least.next_auto, 7u);
}

// A commit carries the counters of the tables it writes, and settling raises
// them to those agreed, never lowers them.
TEST(TxnStore, ACommitCarriesItsTablesCounters) {
  Store s;
  s.reserve_auto(1, 1, 3);
  s.next_row_id(2);
  s.reserve_auto(3, 1, 1);
  auto t = s.begin();
  s.insert(t, 1, "a", {}, row("a"), nullptr);
  s.insert(t, 2, "a", {}, row("a"), nullptr);
  s.insert(t, 4, "a", {}, row("a"), nullptr);
  const auto writes = s.prepare(t);
  ASSERT_TRUE(writes);
  // Neither the table it does not write nor the one that gave no value.
  ASSERT_EQ(writes->counters.size(), 2u);
  EXPECT_EQ(writes->counters[0].table, 1u);
  EXPECT_EQ(writes->counters[0].next_auto, 4u);
  EXPECT_EQ(writes->counters[1].table, 2u);
  EXPECT_EQ(writes->counters[1].next_auto, 0u);
  EXPECT_EQ(writes->counters[1].next_row_id, 2u);
  s.settle(t, {}, {}, {{1, 10, 8}, {2, 0, 1}, {3, 50, 50}});
  EXPECT_EQ(s.next_auto(1, 1), 10u);
  EXPECT_EQ(s.next_row_id(1), 8u);
  EXPECT_EQ(s.next_row_id(2), 2u);
  EXPECT_EQ(s.next_auto(3, 1), 2u);
}

TEST(TxnStore, AnOpenedTableIsAsTheAgreementHeldIt) {
  Store s;
  s.mark_unread(1);
  EXPECT_TRUE(s.open_table(1, s.marking(1).value_or(0), {{1, "a", 700, row("a"), {"n"}}, {1, "gone", 0, std::nullopt, {}}},
                           {{1, "n", 600, "a"}, {1, "free", 0, std::nullopt}}, {{1, 9, 4}}));
  // Of a deleted row nothing is kept.
  EXPECT_EQ(s.keys(1), 1u);
  auto t = s.begin();
  EXPECT_EQ(values(s, t, 1), std::vector<std::string>{"a"});
  EXPECT_EQ(s.insert(t, 1, "b", {"n"}, row("b"), nullptr), Store::Inserted::duplicate);
  EXPECT_EQ(s.insert(t, 1, "gone", {"free"}, row("c"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.remove(t, 1, "a"));
  // The next commit expects each at the stamp it was read at.
  const auto writes = s.prepare(t);
  ASSERT_TRUE(writes);
  ASSERT_EQ(writes->rows.size(), 2u);
  EXPECT_EQ(writes->rows[0].expected, 700u);
  EXPECT_EQ(writes->rows[1].expected, 0u);
  ASSERT_EQ(writes->names.size(), 2u);
  EXPECT_EQ(writes->names[0].name, "free");
  EXPECT_EQ(writes->names[0].expected, 0u);
  EXPECT_EQ(writes->names[1].name, "n");
  EXPECT_EQ(writes->names[1].expected, 600u);
  EXPECT_EQ(s.next_auto(1, 1), 9u);
  EXPECT_EQ(s.next_row_id(1), 4u);
}

// Each of these would take the table for an empty one.
TEST(TxnStore, WhateverTouchesAnUnreadTableIsRefusedByItsNumber) {
  Store s;
  s.mark_unread(7);
  EXPECT_TRUE(s.is_unread(7));
  EXPECT_FALSE(s.is_unread(8));
  auto t = s.begin();
  const std::vector<std::pair<std::string, std::function<void()>>> touches{
      {"insert", [&] { s.insert(t, 7, "a", {}, row("a"), nullptr); }},
      {"update", [&] { s.update(t, 7, "a", "a", {}, row("a"), nullptr); }},
      {"remove", [&] { s.remove(t, 7, "a"); }},
      {"lock_rows", [&] { s.lock_rows(t, 7, {"a"}, Store::LockMode::shared); }},
      {"held_by_other", [&] { s.held_by_other(t, 7, "a", Store::LockMode::shared); }},
      {"lock_range", [&] { s.lock_range(t, 7, {}); }},
      {"rows", [&] { s.rows(t, 7); }},
      {"current", [&] { s.current(t, 7); }},
      {"latest", [&] { s.latest(7, "a"); }},
      {"latest_keys", [&] { s.latest_keys(7, ""); }},
      {"reserve_auto", [&] { s.reserve_auto(7, 1, 1); }},
      {"saw_auto", [&] { s.saw_auto(7, 1, 5); }},
      {"next_auto", [&] { s.next_auto(7, 1); }},
      {"next_row_id", [&] { s.next_row_id(7); }},
  };
  for (const auto& [name, touch] : touches) {
    SCOPED_TRACE(name);
    try {
      touch();
      ADD_FAILURE() << "not refused";
    } catch (const TableUnread& e) {
      EXPECT_EQ(e.table(), 7u);
    }
  }
  // None of it left a row, a lock or a counter behind.
  EXPECT_FALSE(t.has_writes());
  EXPECT_TRUE(s.open_table(7, s.marking(7).value_or(0), {}, {}, {}));
  auto other = s.begin();
  EXPECT_EQ(s.insert(other, 7, "a", {}, row("a"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.next_auto(7, 1), 1u);
  EXPECT_EQ(s.next_row_id(7), 1u);
}

// It was there all along: only its reading is late.
TEST(TxnStore, ATableReadLateIsSeenByAnEarlierSnapshot) {
  Store s;
  s.create_table(1);
  s.mark_unread(2);
  auto t = s.begin();
  s.take_snapshot(t, false);
  EXPECT_TRUE(s.open_table(2, s.marking(2).value_or(0), {{2, "a", 700, row("a"), {}}}, {}, {}));
  EXPECT_FALSE(s.is_unread(2));
  EXPECT_TRUE(s.readable(t, 2));
  EXPECT_EQ(values(s, t, 2), std::vector<std::string>{"a"});
}

// A read that comes back late neither undoes what was committed since, nor
// brings back a table dropped while it was out.
TEST(TxnStore, OnlyATableStillUnreadIsOpened) {
  Store s;
  EXPECT_FALSE(s.open_table(1, s.marking(1).value_or(0), {{1, "a", 700, row("a"), {}}}, {}, {}));
  EXPECT_EQ(s.keys(1), 0u);
  s.mark_unread(2);
  EXPECT_TRUE(s.open_table(2, s.marking(2).value_or(0), {{2, "a", 700, row("a"), {}}}, {}, {}));
  auto t = s.begin();
  EXPECT_TRUE(s.remove(t, 2, "a"));
  EXPECT_TRUE(s.commit(t));
  EXPECT_FALSE(s.open_table(2, s.marking(2).value_or(0), {{2, "a", 700, row("a"), {}}}, {}, {}));
  EXPECT_FALSE(s.latest(2, "a"));
  s.mark_unread(3);
  s.drop_table(3);
  EXPECT_FALSE(s.is_unread(3));
  EXPECT_FALSE(s.open_table(3, s.marking(3).value_or(0), {{3, "a", 700, row("a"), {}}}, {}, {}));
  EXPECT_EQ(s.keys(3), 0u);
}

// DROP TABLE needs none of the rows.
TEST(TxnStore, AnUnreadTableIsDroppedByACommit) {
  Store s;
  s.mark_unread(2);
  auto t = s.begin();
  s.unmake_table(t, 2);
  EXPECT_TRUE(s.commit(t));
  EXPECT_FALSE(s.is_unread(2));
}

// A set re-formed may have lost what was held of it: nothing of it is served
// again until it is read again.
TEST(TxnStore, AForgottenTableIsUnreadAndHoldsNothing) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "a", {"n"}, row("a"), nullptr);
  s.insert(t, 2, "b", {}, row("b"), nullptr);
  s.reserve_auto(1, 5, 3);
  ASSERT_TRUE(s.commit(t));
  s.forget_table(1);
  EXPECT_TRUE(s.is_unread(1));
  EXPECT_THROW(s.latest(1, "a"), TableUnread);
  EXPECT_TRUE(s.latest(2, "b"));
  EXPECT_TRUE(s.open_table(1, s.marking(1).value_or(0), {}, {}, {}));
  EXPECT_EQ(s.keys(1), 0u);
  EXPECT_EQ(s.next_auto(1, 1), 1u);
  // Its unique name went with it.
  auto later = s.begin();
  EXPECT_EQ(s.insert(later, 1, "c", {"n"}, row("c"), nullptr), Store::Inserted::inserted);
}

TEST(TxnStore, ATableNeverHeardOfIsNotForgotten) {
  Store s;
  s.create_table(1);
  s.mark_unread(2);
  s.forget_table(3);
  EXPECT_FALSE(s.is_unread(3));
  EXPECT_EQ(s.tables(), (std::vector<TableId>{1, 2}));
}

// What it saw may be gone, though it took no lock on it.
TEST(TxnStore, ATransactionThatReadAForgottenTableIsRefused) {
  Store s;
  s.create_table(1);
  s.create_table(2);
  auto reader = s.begin();
  auto current = s.begin();
  auto other = s.begin();
  s.rows(reader, 1);
  s.current(current, 1);
  s.rows(other, 2);
  s.insert(reader, 2, "r", {}, row("r"), nullptr);
  s.insert(other, 2, "o", {}, row("o"), nullptr);
  s.forget_table(1);
  EXPECT_FALSE(s.commit(reader));
  EXPECT_FALSE(s.prepare(current));
  EXPECT_TRUE(s.commit(other));
  EXPECT_FALSE(s.latest(2, "r"));
  EXPECT_TRUE(s.latest(2, "o"));
}

// Else it would be shown two states of one table.
TEST(TxnStore, ARefusedTransactionIsToldAtItsNextUseOfTheTable) {
  Store s;
  s.create_table(1);
  auto t = s.begin();
  s.rows(t, 1);
  s.forget_table(1);
  EXPECT_THROW(s.rows(t, 1), TransactionRefused);
  ASSERT_TRUE(s.open_table(1, s.marking(1).value_or(0), {}, {}, {}));
  EXPECT_THROW(s.rows(t, 1), TransactionRefused);
  EXPECT_THROW(s.current(t, 1), TransactionRefused);
  EXPECT_THROW(s.insert(t, 1, "a", {}, row("a"), nullptr), TransactionRefused);
  EXPECT_THROW(s.update(t, 1, "a", "a", {}, row("a"), nullptr), TransactionRefused);
  EXPECT_THROW(s.remove(t, 1, "a"), TransactionRefused);
  EXPECT_THROW(s.lock_rows(t, 1, {"a"}, Store::LockMode::shared), TransactionRefused);
  EXPECT_THROW(s.lock_range(t, 1, {}), TransactionRefused);
  s.rollback(t);
  // The next one reads the table as it is now.
  auto next = s.begin();
  EXPECT_TRUE(values(s, next, 1).empty());
  EXPECT_TRUE(s.commit(next));
}

// A read begun before the set was re-formed could put the lost rows back.
TEST(TxnStore, AReadFromBeforeATableWasForgottenFillsNothing) {
  Store s;
  s.mark_unread(1);
  const auto before = s.marking(1);
  ASSERT_TRUE(before);
  s.forget_table(1);
  EXPECT_FALSE(s.open_table(1, *before, {{1, "lost", 700, row("lost"), {}}}, {}, {}));
  EXPECT_TRUE(s.is_unread(1));
  ASSERT_TRUE(s.marking(1));
  EXPECT_NE(s.marking(1), before);
  EXPECT_TRUE(s.open_table(1, *s.marking(1), {{1, "kept", 700, row("kept"), {}}}, {}, {}));
  EXPECT_EQ(s.latest_keys(1, ""), std::vector<std::string>{"kept"});
}

// The register decides it. The table was read again without it meanwhile, so it
// is read once more: an acknowledged row must not be missing.
TEST(TxnStore, ACommitDecidedAfterItsTableWasForgottenHasItReadAgain) {
  for (const bool settled : {false, true}) {
    SCOPED_TRACE(settled ? "settled" : "finished");
    Store s;
    s.create_table(1);
    s.create_table(2);
    auto t = s.begin();
    s.insert(t, 1, "a", {}, row("a"), nullptr);
    s.insert(t, 2, "b", {}, row("b"), nullptr);
    ASSERT_TRUE(s.prepare(t));
    s.forget_table(1);
    ASSERT_TRUE(s.open_table(1, s.marking(1).value_or(0), {}, {}, {}));
    if (settled) {
      s.settle(t, {{1, "a", 900, row("a"), {}}, {2, "b", 900, row("b"), {}}}, {});
    } else {
      s.finish(t, 900);
    }
    EXPECT_TRUE(s.is_unread(1));
    ASSERT_TRUE(s.latest(2, "b"));
    EXPECT_EQ(s.latest(2, "b")->stamp, 900u);
  }
}

// Dropped is not forgotten: nothing is left to be read again.
TEST(TxnStore, ACommitDecidedAfterItsTableWasDroppedLeavesItGone) {
  Store s;
  s.create_table(1);
  auto t = s.begin();
  s.insert(t, 1, "a", {}, row("a"), nullptr);
  ASSERT_TRUE(s.prepare(t));
  s.forget_table(1);
  s.drop_table(1);
  s.finish(t, 900);
  EXPECT_FALSE(s.is_unread(1));
}

// The range says what a table holds: another node may have written to it since.
TEST(TxnStore, ATableMarkedWhileItsMakerCommitsIsReadFromItsRange) {
  for (const bool settled : {false, true}) {
    SCOPED_TRACE(settled ? "settled" : "finished");
    Store s;
    auto t = s.begin();
    s.make_table(t, 5);
    s.insert(t, 5, "a", {"n"}, row("a"), nullptr);
    ASSERT_TRUE(s.prepare(t));
    s.mark_unread(5);
    if (settled) {
      s.settle(t, {{5, "a", 900, row("a"), {"n"}}}, {{5, "n", 900, "a"}});
    } else {
      s.finish(t, 900);
    }
    ASSERT_TRUE(s.is_unread(5));
    EXPECT_TRUE(s.open_table(5, s.marking(5).value_or(0), {{5, "b", 950, row("b"), {}}}, {}, {}));
    EXPECT_EQ(s.latest_keys(5, ""), std::vector<std::string>{"b"});
    auto later = s.begin();
    EXPECT_EQ(s.insert(later, 5, "c", {"n"}, row("c"), nullptr), Store::Inserted::inserted);
  }
}

// Dropped by a catalog read from before the commit, while a counter held it here.
// Its rows are in its range, and it must not be served without them.
TEST(TxnStore, ATableDroppedWhileItsMakerCommitsIsReadFromItsRange) {
  for (const bool settled : {false, true}) {
    SCOPED_TRACE(settled ? "settled" : "finished");
    Store s;
    auto t = s.begin();
    s.make_table(t, 5);
    s.next_row_id(5);
    s.insert(t, 5, "a", {}, row("a"), nullptr);
    ASSERT_TRUE(s.prepare(t));
    s.drop_table(5);
    if (settled) {
      s.settle(t, {{5, "a", 900, row("a"), {}}}, {});
    } else {
      s.finish(t, 900);
    }
    EXPECT_TRUE(s.is_unread(5));
    EXPECT_THROW(s.keys(5), TableUnread);
  }
}

std::vector<std::string> current_values(Store& s, Transaction& t, uint64_t table) {
  std::vector<std::string> out;
  for (const auto& k : s.current(t, table)) out.push_back(k.key + "=" + k.row.at(0).value_or("NULL"));
  return out;
}

// UPDATE and DELETE: a row changed or gone, under its key or a new one; its
// unique values move with it; the transaction's own changes are its own until
// it commits, then everyone's.
TEST(TxnStore, UpdatesAndDeletes) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "k1", {"u:1"}, row("x1"), nullptr);
  s.insert(t, 1, "k2", {"u:2"}, row("x2"), nullptr);
  EXPECT_TRUE(s.commit(t));
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"x1", "x2"}));

  auto w = s.begin();
  std::string which;
  EXPECT_EQ(s.update(w, 1, "k1", "k1", {"u:1"}, row("y1"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(current_values(s, w, 1), (std::vector<std::string>{"k1=y1", "k2=x2"}));
  EXPECT_EQ(values(s, w, 1), (std::vector<std::string>{"y1", "x2"}));
  // A unique value another row holds.
  EXPECT_EQ(s.update(w, 1, "k1", "k1", {"u:2"}, row("z"), &which), Store::Inserted::duplicate);
  EXPECT_EQ(which, "u:2");
  // Once that row goes, its value is free.
  EXPECT_TRUE(s.remove(w, 1, "k2"));
  EXPECT_EQ(s.update(w, 1, "k1", "k1", {"u:2"}, row("y1b"), nullptr), Store::Inserted::inserted);
  // A new primary key: the row moves.
  EXPECT_EQ(s.update(w, 1, "k1", "k3", {"u:2"}, row("y3"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(current_values(s, w, 1), (std::vector<std::string>{"k3=y3"}));

  // Another transaction meets the locks of rows changed, gone or moved.
  auto o = s.begin();
  uint64_t holder = 0;
  EXPECT_FALSE(s.remove(o, 1, "k1", &holder));
  EXPECT_EQ(holder, w.id());
  EXPECT_EQ(s.insert(o, 1, "k2", {}, row("o"), nullptr), Store::Inserted::locked);
  EXPECT_EQ(s.update(o, 1, "k3", "k3", {}, row("o"), nullptr), Store::Inserted::locked);
  s.rollback(o);

  // The reader keeps its snapshot through the commit.
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"x1", "x2"}));
  EXPECT_TRUE(s.commit(w));
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"x1", "x2"}));
  auto later = s.begin();
  EXPECT_EQ(values(s, later, 1), (std::vector<std::string>{"y3"}));
  // The unique values moved with the row: 1 is free, 2 is taken.
  EXPECT_EQ(s.insert(later, 1, "k5", {"u:1"}, row("v5"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(later, 1, "k6", {"u:2"}, row("v6"), &which), Store::Inserted::duplicate);
  EXPECT_EQ(which, "u:2");
  // A key whose row went may be used again.
  EXPECT_EQ(s.insert(later, 1, "k1", {}, row("again"), nullptr), Store::Inserted::inserted);
}

// An UPDATE builds on the latest commit, not on the transaction's snapshot
// (InnoDB's current read), so a concurrent change is not lost.
TEST(TxnStore, CurrentReadsTheLatestCommit) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "k", {}, row("1"), nullptr);
  EXPECT_TRUE(s.commit(t));
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"1"}));
  auto other = s.begin();
  s.update(other, 1, "k", "k", {}, row("2"), nullptr);
  EXPECT_TRUE(s.commit(other));
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"1"}));
  EXPECT_EQ(current_values(s, reader, 1), (std::vector<std::string>{"k=2"}));
  // Rows deleted and committed are not current.
  auto d = s.begin();
  EXPECT_TRUE(s.remove(d, 1, "k"));
  EXPECT_TRUE(s.commit(d));
  EXPECT_TRUE(current_values(s, reader, 1).empty());
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"1"}));
}

TEST(TxnStore, AFailedStatementRestoresWhatItChanged) {
  Store s;
  auto t = s.begin();
  s.begin_statement(t);
  s.insert(t, 1, "k1", {"u:a"}, row("a"), nullptr);
  s.begin_statement(t);
  s.update(t, 1, "k1", "k1", {"u:b"}, row("b"), nullptr);
  s.update(t, 1, "k1", "k2", {"u:c"}, row("c"), nullptr);
  s.undo_statement(t);
  EXPECT_EQ(current_values(s, t, 1), (std::vector<std::string>{"k1=a"}));
  s.begin_statement(t);
  EXPECT_TRUE(s.remove(t, 1, "k1"));
  s.undo_statement(t);
  EXPECT_EQ(current_values(s, t, 1), (std::vector<std::string>{"k1=a"}));
  // The undone statement's locks are free; the first one's are kept.
  auto other = s.begin();
  EXPECT_EQ(s.insert(other, 1, "k2", {"u:c"}, row("o"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(other, 1, "k9", {"u:a"}, row("o"), nullptr), Store::Inserted::locked);
}

// InnoDB's lock waits ("InnoDB Locking", "Deadlocks in InnoDB"): a writer
// meeting another's lock waits until that transaction ends; a wait that
// would close a cycle is a deadlock.
TEST(TxnStore, WaitsAndDeadlocks) {
  Store s;
  auto first = s.begin();
  auto second = s.begin();
  ASSERT_EQ(s.insert(first, 1, "a", {}, row("a"), nullptr), Store::Inserted::inserted);
  uint64_t holder = 0;
  EXPECT_EQ(s.insert(second, 1, "a", {}, row("a"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(holder, first.id());
  int woken = 0;
  EXPECT_EQ(s.wait(second.id(), holder, [&] { ++woken; }), Store::Wait::waiting);
  EXPECT_EQ(woken, 0);
  EXPECT_TRUE(s.commit(first));
  EXPECT_EQ(woken, 1);
  // Woken once only.
  auto third = s.begin();
  s.insert(third, 1, "b", {}, row("b"), nullptr);
  EXPECT_TRUE(s.commit(third));
  EXPECT_EQ(woken, 1);
  EXPECT_EQ(s.insert(second, 1, "a", {}, row("a"), nullptr), Store::Inserted::duplicate);

  // A rollback wakes too, and so does a statement undone.
  auto x = s.begin();
  auto y = s.begin();
  s.begin_statement(x);
  s.insert(x, 1, "c", {}, row("c"), nullptr);
  EXPECT_EQ(s.insert(y, 1, "c", {}, row("c"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(s.wait(y.id(), holder, [&] { ++woken; }), Store::Wait::waiting);
  s.undo_statement(x);
  EXPECT_EQ(woken, 2);
  EXPECT_EQ(s.insert(y, 1, "c", {}, row("c"), nullptr), Store::Inserted::inserted);

  // Each holds what the other wants: the second wait is a deadlock.
  auto p = s.begin();
  auto q = s.begin();
  s.insert(p, 2, "1", {}, row("1"), nullptr);
  s.insert(q, 2, "2", {}, row("2"), nullptr);
  EXPECT_EQ(s.insert(p, 2, "2", {}, row("2"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(s.wait(p.id(), holder, [&] { ++woken; }), Store::Wait::waiting);
  EXPECT_EQ(s.insert(q, 2, "1", {}, row("1"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(s.wait(q.id(), holder, [] {}), Store::Wait::deadlock);
  // The victim rolls back, and the other goes on.
  s.rollback(q);
  EXPECT_EQ(woken, 3);
  EXPECT_EQ(s.insert(p, 2, "2", {}, row("2"), nullptr), Store::Inserted::inserted);

  // A waiter that gives up is not woken; a holder that holds nothing now is
  // free.
  auto r = s.begin();
  auto w = s.begin();
  s.insert(r, 3, "k", {}, row("k"), nullptr);
  EXPECT_EQ(s.wait(w.id(), r.id(), [&] { ++woken; }), Store::Wait::waiting);
  s.stop_waiting(w.id());
  EXPECT_TRUE(s.commit(r));
  EXPECT_EQ(woken, 3);
  EXPECT_EQ(s.wait(w.id(), r.id(), [&] { ++woken; }), Store::Wait::free);
  EXPECT_EQ(woken, 3);

  // A transaction's end wakes only those waiting on it.
  auto h1 = s.begin();
  auto h2 = s.begin();
  auto w1 = s.begin();
  auto w2 = s.begin();
  s.insert(h1, 4, "m", {}, row("m"), nullptr);
  s.insert(h2, 4, "n", {}, row("n"), nullptr);
  int woken1 = 0, woken2 = 0;
  EXPECT_EQ(s.wait(w1.id(), h1.id(), [&] { ++woken1; }), Store::Wait::waiting);
  EXPECT_EQ(s.wait(w2.id(), h2.id(), [&] { ++woken2; }), Store::Wait::waiting);
  EXPECT_TRUE(s.commit(h1));
  EXPECT_EQ(woken1, 1);
  EXPECT_EQ(woken2, 0);
  EXPECT_TRUE(s.commit(h2));
  EXPECT_EQ(woken2, 1);
}

// Locking reads ("Shared and Exclusive Locks" in "InnoDB Locking"; observed
// on MySQL 8.4.13 with two sessions): shared locks share and block a writer;
// an exclusive lock blocks both; a holder alone in shared mode may take its
// lock exclusively.
TEST(TxnStore, SharedAndExclusiveRowLocks) {
  Store s;
  auto seed = s.begin();
  s.insert(seed, 1, "k1", {}, row("1"), nullptr);
  s.insert(seed, 1, "k2", {}, row("2"), nullptr);
  EXPECT_TRUE(s.commit(seed));
  auto a = s.begin(), b = s.begin(), c = s.begin();
  uint64_t holder = 0;
  EXPECT_TRUE(s.lock_rows(a, 1, {"k1"}, Store::LockMode::shared));
  EXPECT_TRUE(s.lock_rows(b, 1, {"k1"}, Store::LockMode::shared));
  EXPECT_FALSE(s.lock_rows(c, 1, {"k1"}, Store::LockMode::exclusive, &holder));
  EXPECT_TRUE(holder == a.id() || holder == b.id());
  EXPECT_EQ(s.update(c, 1, "k1", "k1", {}, row("x"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(s.remove(c, 1, "k1", &holder), false);
  EXPECT_TRUE(s.held_by_other(c, 1, "k1", Store::LockMode::exclusive));
  EXPECT_FALSE(s.held_by_other(c, 1, "k1", Store::LockMode::shared));
  // A cannot take k1 alone while b shares it.
  EXPECT_FALSE(s.lock_rows(a, 1, {"k1"}, Store::LockMode::exclusive, &holder));
  EXPECT_EQ(holder, b.id());
  // A wait on a shared holder is a wait, woken at its end.
  int woken = 0;
  EXPECT_EQ(s.wait(a.id(), b.id(), [&] { ++woken; }), Store::Wait::waiting);
  EXPECT_TRUE(s.commit(b));
  EXPECT_EQ(woken, 1);
  EXPECT_TRUE(s.lock_rows(a, 1, {"k1"}, Store::LockMode::exclusive));
  EXPECT_FALSE(s.lock_rows(c, 1, {"k1"}, Store::LockMode::shared, &holder));
  EXPECT_EQ(holder, a.id());
  EXPECT_TRUE(s.held_by_other(c, 1, "k1", Store::LockMode::shared));
  // All or none: c gets neither k2 nor k1.
  EXPECT_FALSE(s.lock_rows(c, 1, {"k2", "k1"}, Store::LockMode::exclusive, &holder));
  EXPECT_FALSE(s.held_by_other(a, 1, "k2", Store::LockMode::exclusive));
  // Its own writes need nothing more; a row it has written it holds.
  EXPECT_EQ(s.update(a, 1, "k1", "k1", {}, row("a"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.lock_rows(a, 1, {"k1"}, Store::LockMode::shared));
  EXPECT_TRUE(s.commit(a));
  EXPECT_TRUE(s.lock_rows(c, 1, {"k1", "k2"}, Store::LockMode::exclusive));
  s.rollback(c);
  auto d = s.begin();
  EXPECT_TRUE(s.lock_rows(d, 1, {"k1"}, Store::LockMode::exclusive));
}

// Range locks: a locking read's key range keeps another transaction's
// inserts, and keys moved, out of it until the reader ends (InnoDB's
// next-key locks, "Phantom Rows"); readers share a range; a range cannot be
// taken over another's uncommitted write in it.
TEST(TxnStore, RangeLocks) {
  Store s;
  auto seed = s.begin();
  s.insert(seed, 1, "k2", {}, row("2"), nullptr);
  s.insert(seed, 1, "k5", {}, row("5"), nullptr);
  s.insert(seed, 1, "k9", {}, row("9"), nullptr);
  EXPECT_TRUE(s.commit(seed));
  auto a = s.begin(), b = s.begin(), c = s.begin();
  uint64_t holder = 0;
  Store::KeyRange r;
  r.low = "k2";
  r.high = "k5";
  r.high_inclusive = false;
  EXPECT_TRUE(r.contains("k2"));
  EXPECT_TRUE(r.contains("k3"));
  EXPECT_FALSE(r.contains("k5"));
  EXPECT_FALSE(r.contains("k1"));
  EXPECT_TRUE(s.lock_range(a, 1, r));
  // The reader's own insert is not held; another table's keys are their own.
  EXPECT_EQ(s.insert(a, 1, "k4", {}, row("4"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.insert(b, 2, "k3", {}, row("3"), nullptr), Store::Inserted::inserted);
  // Another's insert into the range, or a key moved into it, waits.
  EXPECT_EQ(s.insert(b, 1, "k3", {}, row("3"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(holder, a.id());
  EXPECT_EQ(s.insert(b, 1, "k6", {}, row("6"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(s.update(b, 1, "k6", "k35", {}, row("4"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(holder, a.id());
  // A range over another's uncommitted key is refused, naming it.
  EXPECT_FALSE(s.lock_range(c, 1, r, &holder));
  EXPECT_EQ(holder, a.id());
  Store::KeyRange beyond;
  beyond.low = "k6";
  EXPECT_FALSE(s.lock_range(c, 1, beyond, &holder));
  EXPECT_EQ(holder, b.id());
  EXPECT_TRUE(s.commit(a));
  EXPECT_EQ(s.insert(b, 1, "k3", {}, row("3"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.commit(b));

  // Readers share a range; each one's insert into it waits for the other.
  auto d = s.begin(), e = s.begin();
  Store::KeyRange high;
  high.low = "k7";
  high.high = "k8";
  EXPECT_TRUE(s.lock_range(d, 1, high));
  EXPECT_TRUE(s.lock_range(e, 1, high));
  EXPECT_EQ(s.insert(d, 1, "k75", {}, row("75"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(holder, e.id());
  EXPECT_TRUE(s.commit(e));
  EXPECT_EQ(s.insert(d, 1, "k75", {}, row("75"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.commit(d));
}

// Old versions fold away, so memory does not grow with every change: a row
// keeps its newest version and the one each live snapshot reads; a deleted
// row goes once no snapshot sees it; what a snapshot held folds when it ends.
TEST(TxnStore, OldVersionsFoldAway) {
  Store s;
  const auto update = [&](const std::string& key, const std::string& value) {
    auto u = s.begin();
    ASSERT_EQ(s.update(u, 1, key, key, {}, row(value), nullptr), Store::Inserted::inserted);
    EXPECT_TRUE(s.commit(u));
  };
  auto w = s.begin();
  s.insert(w, 1, "a", {}, row("1"), nullptr);
  EXPECT_TRUE(s.commit(w));
  for (int i = 2; i <= 5; ++i) update("a", std::to_string(i));
  // No snapshot is live: only the newest is kept.
  EXPECT_EQ(s.versions(1), 1u);

  auto early = s.begin();
  EXPECT_EQ(values(s, early, 1), (std::vector<std::string>{"5"}));
  update("a", "6");
  auto middle = s.begin();
  EXPECT_EQ(values(s, middle, 1), (std::vector<std::string>{"6"}));
  for (int i = 7; i <= 9; ++i) update("a", std::to_string(i));
  // 5 for early, 6 for middle, 9 the newest; 7 and 8 nobody reads.
  EXPECT_EQ(s.versions(1), 3u);
  EXPECT_EQ(values(s, early, 1), (std::vector<std::string>{"5"}));
  EXPECT_EQ(values(s, middle, 1), (std::vector<std::string>{"6"}));
  EXPECT_TRUE(s.commit(early));
  EXPECT_EQ(s.versions(1), 2u);
  s.rollback(middle);
  EXPECT_EQ(s.versions(1), 1u);

  // A delete nobody needs the row for goes whole.
  auto d = s.begin();
  EXPECT_TRUE(s.remove(d, 1, "a"));
  EXPECT_TRUE(s.commit(d));
  EXPECT_EQ(s.keys(1), 0u);

  // A reader that saw the row keeps it, and the delete, until it ends.
  auto b = s.begin();
  s.insert(b, 1, "b", {}, row("b"), nullptr);
  EXPECT_TRUE(s.commit(b));
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"b"}));
  auto e = s.begin();
  EXPECT_TRUE(s.remove(e, 1, "b"));
  EXPECT_TRUE(s.commit(e));
  EXPECT_EQ(s.keys(1), 1u);
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"b"}));
  auto later = s.begin();
  EXPECT_TRUE(values(s, later, 1).empty());
  EXPECT_TRUE(s.commit(reader));
  EXPECT_EQ(s.keys(1), 0u);
  EXPECT_TRUE(s.commit(later));

  // READ COMMITTED's fresh snapshot each statement lets go of the old one.
  auto c = s.begin();
  s.insert(c, 1, "c", {}, row("1"), nullptr);
  EXPECT_TRUE(s.commit(c));
  auto rc = s.begin();
  EXPECT_EQ(values(s, rc, 1), (std::vector<std::string>{"1"}));
  update("c", "2");
  EXPECT_EQ(s.versions(1), 2u);
  s.take_snapshot(rc, true);
  update("c", "3");
  EXPECT_EQ(s.versions(1), 2u);
  EXPECT_EQ(values(s, rc, 1), (std::vector<std::string>{"2"}));
  s.rollback(rc);
  EXPECT_EQ(s.versions(1), 1u);
  // A dropped table's waiting rows go with it.
  s.drop_table(1);
  EXPECT_EQ(s.versions(1), 0u);
}

// A statement undone gives back the locks it took, and a lock it took
// exclusively that the transaction held shared goes back to shared.
TEST(TxnStore, AnUndoneStatementGivesBackItsReadLocks) {
  Store s;
  auto seed = s.begin();
  s.insert(seed, 1, "k1", {}, row("1"), nullptr);
  EXPECT_TRUE(s.commit(seed));
  auto a = s.begin(), b = s.begin();
  uint64_t holder = 0;
  EXPECT_TRUE(s.lock_rows(a, 1, {"k1"}, Store::LockMode::shared));
  s.begin_statement(a);
  EXPECT_TRUE(s.lock_rows(a, 1, {"k1"}, Store::LockMode::exclusive));
  EXPECT_TRUE(s.lock_range(a, 1, Store::KeyRange{}));
  s.undo_statement(a);
  EXPECT_TRUE(s.lock_rows(b, 1, {"k1"}, Store::LockMode::shared));
  EXPECT_FALSE(s.lock_rows(b, 1, {"k1"}, Store::LockMode::exclusive, &holder));
  EXPECT_EQ(holder, a.id());
  EXPECT_EQ(s.insert(b, 1, "k0", {}, row("0"), nullptr), Store::Inserted::inserted);
}

// A commit decided elsewhere (TODO/2026-12-24-storage-design.md): prepared,
// its writes leave with the version each row was read at; nobody sees them,
// and its locks hold, until it is finished at the stamp it was decided at.
TEST(TxnStore, APreparedCommitIsSeenOnlyWhenFinished) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "a", {"u:1"}, row("1"), nullptr);
  const auto writes = s.prepare(t);
  ASSERT_TRUE(writes);
  ASSERT_EQ(writes->rows.size(), 1u);
  EXPECT_EQ(writes->rows.front().table, 1u);
  EXPECT_EQ(writes->rows.front().key, "a");
  EXPECT_EQ(writes->rows.front().expected, 0u);
  EXPECT_EQ(writes->rows.front().row, row("1"));
  EXPECT_EQ(writes->rows.front().unique, (std::vector<std::string>{"u:1"}));
  auto other = s.begin();
  uint64_t holder = 0;
  EXPECT_TRUE(values(s, other, 1).empty());
  EXPECT_EQ(s.insert(other, 1, "a", {}, row("x"), nullptr, &holder), Store::Inserted::locked);
  EXPECT_EQ(holder, t.id());
  bool woken = false;
  EXPECT_EQ(s.wait(other.id(), t.id(), [&] { woken = true; }), Store::Wait::waiting);
  s.finish(t, 700);
  EXPECT_TRUE(woken);
  s.take_snapshot(other, true);
  EXPECT_EQ(values(s, other, 1), (std::vector<std::string>{"1"}));
}

// The version a row is next written against is the stamp it was committed at,
// and none for a row deleted, as the range has it.
TEST(TxnStore, ARowIsPreparedAgainstTheStampItWasCommittedAt) {
  Store s;
  auto a = s.begin();
  s.insert(a, 1, "k", {}, row("1"), nullptr);
  ASSERT_TRUE(s.prepare(a));
  s.finish(a, 700);
  auto b = s.begin();
  s.update(b, 1, "k", "k", {}, row("2"), nullptr);
  const auto update = s.prepare(b);
  ASSERT_TRUE(update);
  EXPECT_EQ(update->rows.at(0).expected, 700u);
  s.finish(b, 900);
  // A snapshot keeps the deleted row's versions in the store.
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"2"}));
  auto c = s.begin();
  EXPECT_TRUE(s.remove(c, 1, "k"));
  const auto removal = s.prepare(c);
  ASSERT_TRUE(removal);
  EXPECT_EQ(removal->rows.at(0).expected, 900u);
  EXPECT_FALSE(removal->rows.at(0).row);
  s.finish(c, 950);
  auto d = s.begin();
  EXPECT_EQ(s.insert(d, 1, "k", {}, row("3"), nullptr), Store::Inserted::inserted);
  const auto again = s.prepare(d);
  ASSERT_TRUE(again);
  EXPECT_EQ(again->rows.at(0).expected, 0u);
}

// Commits of different rows may finish out of their stamps' order. A snapshot
// taken between them does not gain the later finisher's row.
TEST(TxnStore, ASnapshotGainsNothingFromACommitThatFinishesLate) {
  Store s;
  auto early = s.begin(), late = s.begin();
  s.insert(early, 1, "a", {}, row("a"), nullptr);
  s.insert(late, 1, "b", {}, row("b"), nullptr);
  ASSERT_TRUE(s.prepare(early));
  ASSERT_TRUE(s.prepare(late));
  s.finish(late, 800);
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"b"}));
  s.finish(early, 700);
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"b"}));
  s.take_snapshot(reader, true);
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"a", "b"}));
}

// Refused where it was decided: rolled back, and nothing of it is left.
TEST(TxnStore, APreparedCommitRefusedLeavesNothing) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "a", {"u:1"}, row("1"), nullptr);
  ASSERT_TRUE(s.prepare(t));
  s.rollback(t);
  auto u = s.begin();
  EXPECT_TRUE(values(s, u, 1).empty());
  EXPECT_EQ(s.insert(u, 1, "b", {"u:1"}, row("2"), nullptr), Store::Inserted::inserted);
}

// A table dropped before the commit is prepared refuses it whole. Dropped
// while it is being decided, the commit stands if it was decided so: the
// other tables' rows are kept, and the dropped table does not come back.
TEST(TxnStore, ATableDroppedAroundAPreparedCommit) {
  Store s;
  auto refused = s.begin();
  s.insert(refused, 1, "a", {}, row("a"), nullptr);
  s.insert(refused, 2, "a", {}, row("a"), nullptr);
  s.drop_table(1);
  EXPECT_FALSE(s.prepare(refused));
  auto reader = s.begin();
  EXPECT_TRUE(values(s, reader, 2).empty());
  auto t = s.begin();
  EXPECT_EQ(s.insert(t, 2, "a", {}, row("kept"), nullptr), Store::Inserted::inserted);
  s.insert(t, 3, "a", {}, row("gone"), nullptr);
  ASSERT_TRUE(s.prepare(t));
  s.drop_table(3);
  s.finish(t, 700);
  s.take_snapshot(reader, true);
  EXPECT_EQ(values(s, reader, 2), (std::vector<std::string>{"kept"}));
  EXPECT_EQ(s.keys(3), 0u);
}

// A unique name written, as "name expected>key", none for nobody.
std::vector<std::string> names(const std::optional<Store::Prepared>& prepared) {
  std::vector<std::string> out;
  if (prepared)
    for (const auto& n : prepared->names) out.push_back(n.name + " " + std::to_string(n.expected) + ">" + n.key.value_or("-"));
  return out;
}

// The range checks a unique name as it checks a row, so a commit says which it
// takes, moves and gives up, each against the stamp it was last written at. A
// name that stays with its row was not written by that row's later commits.
TEST(TxnStore, APreparedCommitTellsTheUniqueNamesItChanges) {
  Store s;
  auto a = s.begin();
  s.insert(a, 1, "k1", {"u"}, row("1"), nullptr);
  EXPECT_EQ(names(s.prepare(a)), (std::vector<std::string>{"u 0>k1"}));
  s.finish(a, 700);
  auto b = s.begin();
  s.update(b, 1, "k1", "k1", {"u", "v"}, row("2"), nullptr);
  EXPECT_EQ(names(s.prepare(b)), (std::vector<std::string>{"v 0>k1"}));
  s.finish(b, 800);
  // Moved to a row that sorts before the one that had it, and to one after.
  auto c = s.begin();
  EXPECT_TRUE(s.remove(c, 1, "k1"));
  s.insert(c, 1, "k0", {"u"}, row("3"), nullptr);
  s.insert(c, 1, "k2", {"v"}, row("4"), nullptr);
  EXPECT_EQ(names(s.prepare(c)), (std::vector<std::string>{"u 700>k0", "v 800>k2"}));
  s.finish(c, 900);
  auto d = s.begin();
  EXPECT_TRUE(s.remove(d, 1, "k0"));
  EXPECT_EQ(names(s.prepare(d)), (std::vector<std::string>{"u 900>-"}));
  s.finish(d, 950);
  auto e = s.begin();
  EXPECT_EQ(s.insert(e, 1, "k3", {"u"}, row("5"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(names(s.prepare(e)), (std::vector<std::string>{"u 0>k3"}));
}

// Settled: the store holds what the agreement does and not what the
// transaction wrote, all of it seen at once, and its locks go last.
TEST(TxnStore, ASettledCommitLeavesWhatTheAgreementHolds) {
  Store s;
  auto seed = s.begin();
  s.insert(seed, 1, "a", {"u"}, row("old"), nullptr);
  s.insert(seed, 1, "b", {}, row("stays"), nullptr);
  ASSERT_TRUE(s.prepare(seed));
  s.finish(seed, 700);
  auto t = s.begin();
  s.update(t, 1, "a", "a", {"u"}, row("mine"), nullptr);
  EXPECT_TRUE(s.remove(t, 1, "b"));
  s.insert(t, 1, "c", {"v"}, row("mine"), nullptr);
  ASSERT_TRUE(s.prepare(t));
  auto before = s.begin();
  EXPECT_EQ(values(s, before, 1), (std::vector<std::string>{"old", "stays"}));
  bool woken = false;
  auto other = s.begin();
  EXPECT_EQ(s.wait(other.id(), t.id(), [&] { woken = true; }), Store::Wait::waiting);
  // Another node's commit won row a; b was never deleted, c never written.
  s.settle(t, {{1, "a", 800, row("theirs"), {"w"}}, {1, "b", 700, row("stays"), {}}, {1, "c", 0, std::nullopt, {}}},
           {{1, "u", 0, std::nullopt}, {1, "v", 0, std::nullopt}, {1, "w", 800, "a"}});
  EXPECT_TRUE(woken);
  EXPECT_EQ(values(s, before, 1), (std::vector<std::string>{"old", "stays"}));
  EXPECT_EQ(values(s, other, 1), (std::vector<std::string>{"theirs", "stays"}));
  // The next writer writes against what was read, and u is free.
  std::string duplicate;
  EXPECT_EQ(s.insert(other, 1, "d", {"w"}, row("x"), &duplicate), Store::Inserted::duplicate);
  EXPECT_EQ(duplicate, "w");
  EXPECT_EQ(s.insert(other, 1, "d", {"u"}, row("x"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.remove(other, 1, "a"));
  const auto next = s.prepare(other);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->rows.at(0).expected, 800u);
  EXPECT_EQ(names(next), (std::vector<std::string>{"u 0>d", "w 800>-"}));
}

// A name its row was to keep is not among those it wrote, yet another node's
// commit may have given it up: read with the rest, it is free here too.
TEST(TxnStore, ASettledCommitFreesANameItsRowKept) {
  Store s;
  auto seed = s.begin();
  s.insert(seed, 1, "a", {"u"}, row("old"), nullptr);
  ASSERT_TRUE(s.prepare(seed));
  s.finish(seed, 700);
  auto t = s.begin();
  s.update(t, 1, "a", "a", {"u"}, row("mine"), nullptr);
  const auto prepared = s.prepare(t);
  ASSERT_TRUE(prepared);
  EXPECT_TRUE(prepared->names.empty());
  EXPECT_EQ(prepared->rows.at(0).unique, (std::vector<std::string>{"u"}));
  s.settle(t, {{1, "a", 800, row("theirs"), {}}}, {{1, "u", 0, std::nullopt}});
  auto next = s.begin();
  EXPECT_EQ(s.insert(next, 1, "b", {"u"}, row("x"), nullptr), Store::Inserted::inserted);
  EXPECT_EQ(names(s.prepare(next)), (std::vector<std::string>{"u 0>b"}));
}

// A table dropped while the outcome was not known does not come back.
TEST(TxnStore, ASettledCommitDoesNotBringBackADroppedTable) {
  Store s;
  auto t = s.begin();
  s.insert(t, 1, "a", {"u"}, row("1"), nullptr);
  s.insert(t, 2, "a", {}, row("2"), nullptr);
  ASSERT_TRUE(s.prepare(t));
  s.drop_table(1);
  s.settle(t, {{1, "a", 700, row("1"), {"u"}}, {2, "a", 700, row("2"), {}}}, {{1, "u", 700, "a"}});
  EXPECT_EQ(s.keys(1), 0u);
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 2), (std::vector<std::string>{"2"}));
}

// A statement that makes or drops a table is a transaction on the catalog's
// table (here 9). The table's rows in memory come and go with that commit.
void makes(Store& s, Transaction& t, uint64_t table, const std::string& key) {
  EXPECT_EQ(s.insert(t, 9, key, {}, row(key), nullptr), Store::Inserted::inserted);
  s.make_table(t, table);
}

void drops(Store& s, Transaction& t, uint64_t table, const std::string& key) {
  EXPECT_TRUE(s.remove(t, 9, key));
  s.unmake_table(t, table);
}

// Table 1, made as "t", with one row in it.
void one_table(Store& s) {
  auto t = s.begin();
  makes(s, t, 1, "t");
  EXPECT_TRUE(s.commit(t));
  auto u = s.begin();
  EXPECT_EQ(s.insert(u, 1, "a", {}, row("a"), nullptr), Store::Inserted::inserted);
  EXPECT_TRUE(s.commit(u));
}

TEST(TxnStore, ATableIsMadeWithTheCommitThatMakesIt) {
  Store s;
  auto before = s.begin();
  s.take_snapshot(before, false);
  auto t = s.begin();
  makes(s, t, 1, "t");
  ASSERT_TRUE(s.prepare(t));
  s.finish(t, 700);
  EXPECT_FALSE(s.readable(before, 1));
  // One commit: whoever sees the catalog's row may read the table.
  auto after = s.begin();
  EXPECT_EQ(values(s, after, 9), (std::vector<std::string>{"t"}));
  EXPECT_TRUE(s.readable(after, 1));
}

// The table's range is made and ended by the commit that makes and drops the
// table, so the commit says which. One that only writes rows names none.
TEST(TxnStore, APreparedCommitTellsTheTablesItMakesAndDrops) {
  Store s;
  one_table(s);
  auto rows = s.begin();
  EXPECT_EQ(s.insert(rows, 1, "b", {}, row("b"), nullptr), Store::Inserted::inserted);
  const auto plain = s.prepare(rows);
  ASSERT_TRUE(plain);
  EXPECT_TRUE(plain->tables.empty());
  s.finish(rows, 700);

  // As TRUNCATE TABLE: the old one goes and another comes, in one commit.
  auto t = s.begin();
  drops(s, t, 1, "t");
  makes(s, t, 2, "t2");
  const auto both = s.prepare(t);
  ASSERT_TRUE(both);
  EXPECT_EQ(both->tables, (std::vector<Store::TableWrite>{{1, false}, {2, true}}));
}

TEST(TxnStore, ATableIsDroppedOnlyWithTheCommitThatDropsIt) {
  Store s;
  one_table(s);
  auto writer = s.begin();
  EXPECT_EQ(s.insert(writer, 1, "b", {}, row("b"), nullptr), Store::Inserted::inserted);
  auto t = s.begin();
  drops(s, t, 1, "t");
  ASSERT_TRUE(s.prepare(t));
  EXPECT_EQ(s.keys(1), 1u);
  s.finish(t, 700);
  EXPECT_EQ(s.keys(1), 0u);
  // As drop_table(): who held a lock in it cannot commit.
  EXPECT_FALSE(s.commit(writer));
}

TEST(TxnStore, ADropRefusedKeepsTheTablesRows) {
  Store s;
  one_table(s);
  auto t = s.begin();
  drops(s, t, 1, "t");
  ASSERT_TRUE(s.prepare(t));
  s.rollback(t);
  // Nothing of it is left to happen at the transaction's next commit either.
  s.insert(t, 2, "x", {}, row("x"), nullptr);
  EXPECT_TRUE(s.commit(t));
  auto reader = s.begin();
  EXPECT_EQ(values(s, reader, 1), (std::vector<std::string>{"a"}));
}

// Its commit refused because another table it wrote was dropped: the table it
// was to drop stays.
TEST(TxnStore, ACommitRefusedDropsNoTable) {
  Store s;
  one_table(s);
  auto t = s.begin();
  drops(s, t, 1, "t");
  s.insert(t, 2, "x", {}, row("x"), nullptr);
  s.drop_table(2);
  EXPECT_FALSE(s.commit(t));
  EXPECT_EQ(s.keys(1), 1u);
}

// The outcome not known, the ledger is read again: the table was made if its range
// is there, whatever another node has made of the catalog's row since. Nothing but
// that commit makes a range of its identity.
TEST(TxnStore, ASettledCommitMakesATableTheLedgerHolds) {
  Store s;
  auto before = s.begin();
  s.take_snapshot(before, false);
  auto t = s.begin();
  makes(s, t, 1, "t");
  ASSERT_TRUE(s.prepare(t));
  s.settle(t, {{9, "t", 800, row("altered since"), {}}}, {});
  EXPECT_FALSE(s.readable(before, 1));
  auto after = s.begin();
  EXPECT_EQ(values(s, after, 9), (std::vector<std::string>{"altered since"}));
  EXPECT_TRUE(s.readable(after, 1));
}

TEST(TxnStore, ASettledCommitMakesNoTableTheLedgerLacks) {
  Store s;
  auto before = s.begin();
  s.take_snapshot(before, false);
  auto t = s.begin();
  makes(s, t, 1, "t");
  ASSERT_TRUE(s.prepare(t));
  s.settle(t, {{9, "t", 0, std::nullopt, {}}}, {}, {}, {1});
  // Never made: no snapshot is too old for it.
  EXPECT_TRUE(s.readable(before, 1));
}

TEST(TxnStore, ASettledCommitDropsATableOnlyIfTheLedgerDid) {
  Store s;
  one_table(s);
  auto t = s.begin();
  drops(s, t, 1, "t");
  ASSERT_TRUE(s.prepare(t));
  s.settle(t, {{9, "t", 700, row("t"), {}}}, {});
  EXPECT_EQ(s.keys(1), 1u);
  auto again = s.begin();
  drops(s, again, 1, "t");
  ASSERT_TRUE(s.prepare(again));
  s.settle(again, {{9, "t", 0, std::nullopt, {}}}, {}, {}, {1});
  EXPECT_EQ(s.keys(1), 0u);
}

// The catalog's reads: the latest committed rows, in no transaction.
TEST(TxnStore, TheLatestCommittedRowIsReadWithItsStamp) {
  Store s;
  EXPECT_FALSE(s.latest(7, "a"));
  EXPECT_TRUE(s.latest_keys(7, "").empty());
  std::string duplicate;
  auto t = s.begin();
  for (const char* key : {"a1", "a2", "b"}) ASSERT_EQ(s.insert(t, 7, key, {}, {"one"}, &duplicate), Store::Inserted::inserted);
  EXPECT_FALSE(s.latest(7, "a1"));
  ASSERT_TRUE(s.commit(t));
  const auto first = s.latest(7, "a1");
  ASSERT_TRUE(first);
  EXPECT_EQ(first->row, Row{"one"});
  // Known already: the stamp alone.
  const auto known = s.latest(7, "a1", first->stamp);
  ASSERT_TRUE(known);
  EXPECT_EQ(known->stamp, first->stamp);
  EXPECT_TRUE(known->row.empty());

  // An older snapshot does not hold it back.
  auto reader = s.begin();
  s.take_snapshot(reader, false);
  auto u = s.begin();
  ASSERT_EQ(s.update(u, 7, "a1", "a1", {}, {"two"}, &duplicate), Store::Inserted::inserted);
  ASSERT_TRUE(s.remove(u, 7, "a2"));
  EXPECT_EQ(s.latest_keys(7, "a"), (std::vector<std::string>{"a1", "a2"}));
  ASSERT_TRUE(s.commit(u));
  const auto second = s.latest(7, "a1", first->stamp);
  ASSERT_TRUE(second);
  EXPECT_NE(second->stamp, first->stamp);
  EXPECT_EQ(second->row, Row{"two"});
  EXPECT_FALSE(s.latest(7, "a2"));
  EXPECT_EQ(s.latest_keys(7, "a"), std::vector<std::string>{"a1"});
  s.rollback(reader);
}

}  // namespace
}  // namespace kvasir::txn
