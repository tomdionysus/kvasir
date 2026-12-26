//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A range's agreed value (TODO/2026-11-20-commit-protocol.md, "A commit on one
// range"; TODO/2026-12-23-cross-range-notes.md, "The range value, format 2"):
// each operation of a batch is checked against its rows' expected versions
// inside the agreed change, applied whole or refused whole; a commit applied
// at most once by its id; a lay never laid twice; committed versions kept
// with their stamps for snapshots.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "dannan/net/codec.h"
#include "kvasir/txn/range_commit.h"

namespace kvasir::txn {
namespace {

using dannan::agree::OperationId;
using dannan::agree::TxnId;

constexpr uint64_t now_ms = 1'000'000;

OperationId op(uint64_t counter) {
  OperationId id;
  id.bytes[0] = 1;
  for (int i = 0; i < 8; ++i) id.bytes[39 - i] = static_cast<uint8_t>(counter >> (8 * i));
  return id;
}

TxnId tx(uint64_t begin_stamp, uint8_t node = 1) {
  TxnId id;
  for (int i = 0; i < 8; ++i) id.bytes[7 - i] = static_cast<uint8_t>(begin_stamp >> (8 * i));
  id.bytes[8] = node;
  return id;
}

Commit txn(uint64_t counter, std::vector<RowWrite> writes) { return {op(counter), now_ms, std::move(writes)}; }

Batch at(uint64_t stamp, std::vector<Operation> operations) {
  Batch batch;
  batch.operations = std::move(operations);
  batch.stamp = stamp;
  batch.now_unix_ms = now_ms;
  return batch;
}

std::vector<Verdict> v(std::initializer_list<Verdict> verdicts) { return verdicts; }

std::vector<Verdict> verdicts_of(const std::vector<Applied>& applied) {
  std::vector<Verdict> out;
  for (const auto& each : applied) out.push_back(each.verdict);
  return out;
}

std::vector<Verdict> apply(RangeState& state, const Batch& batch, const RangeBounds& bounds = {}) { return verdicts_of(apply_batch(state, batch, bounds)); }

RowWrite raise(std::string counter, uint64_t at_least) { return {std::move(counter), 0, std::nullopt, at_least}; }

RowWrite head(RowWrite::Header header) {
  RowWrite write;
  write.header = header;
  return write;
}
RowWrite made() { return head(RowWrite::Header::made); }
RowWrite make() { return head(RowWrite::Header::make); }
RowWrite end() { return head(RowWrite::Header::end); }

TEST(TxnRangeCommit, AWriteFromTheCurrentVersionCommits) {
  RangeState state;
  EXPECT_EQ(apply(state, at(10, {txn(1, {{"a", 0, "x"}, {"b", 0, "y"}})})), v({Verdict::committed}));
  EXPECT_EQ(state.rows.at("a").version(), 10u);
  EXPECT_EQ(state.rows.at("a").versions, (std::vector<RangeState::Version>{{10, "x"}}));
  EXPECT_EQ(state.rows.at("b").version(), 10u);
  EXPECT_EQ(apply(state, at(20, {txn(2, {{"a", 10, "x2"}})})), v({Verdict::committed}));
  EXPECT_EQ(state.rows.at("a").version(), 20u);
  EXPECT_EQ(state.rows.at("a").versions.front(), (RangeState::Version{20, "x2"}));
  EXPECT_EQ(state.rows.at("b").version(), 10u);
}

// The one rule: of two writers of one row from one version, the second is
// refused, whole: none of its other writes is applied.
TEST(TxnRangeCommit, AStaleWriteIsRefusedWhole) {
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "x"}})}));
  EXPECT_EQ(apply(state, at(20, {txn(2, {{"a", 10, "first"}}), txn(3, {{"b", 0, "y"}, {"a", 10, "second"}})})), v({Verdict::committed, Verdict::refused}));
  EXPECT_EQ(read_at(state, "a", 20).value, "first");
  EXPECT_FALSE(state.rows.contains("b"));
  EXPECT_EQ(state.rows.at("a").versions.size(), 2u);
}

// A row expected absent (version 0) is refused once it exists, and a deleted
// row's later reinsertion takes a new version, so an expectation of the old
// one is refused (no ABA).
TEST(TxnRangeCommit, AbsenceAndDeletionAreVersioned) {
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "x"}})}));
  EXPECT_EQ(apply(state, at(20, {txn(2, {{"a", 0, "again"}})})), v({Verdict::refused}));
  EXPECT_EQ(apply(state, at(30, {txn(3, {{"a", 10, std::nullopt}})})), v({Verdict::committed}));
  EXPECT_EQ(state.rows.at("a").version(), 0u);
  EXPECT_EQ(read_at(state, "a", 30).value, std::nullopt);
  EXPECT_EQ(apply(state, at(40, {txn(4, {{"a", 0, "back"}})})), v({Verdict::committed}));
  EXPECT_EQ(state.rows.at("a").version(), 40u);
  EXPECT_EQ(apply(state, at(50, {txn(5, {{"a", 10, "stale"}})})), v({Verdict::refused}));
}

// A batch applied again (a retried change) applies nothing twice and answers
// each commit as it was answered, through the applied window.
TEST(TxnRangeCommit, ABatchAppliedTwiceAppliesOnce) {
  RangeState state;
  const auto batch = at(10, {txn(1, {{"a", 0, "x"}}), txn(2, {{"a", 0, "y"}})});
  EXPECT_EQ(apply(state, batch), v({Verdict::committed, Verdict::refused}));
  const auto after = state;
  EXPECT_EQ(apply(state, batch), v({Verdict::committed, Verdict::refused}));
  EXPECT_EQ(state, after);
}

// A commit met again by a change at a later stamp (an attempt retried over
// its own first one) is told the stamp its rows were written at, not the later.
TEST(TxnRangeCommit, ACommitMetAgainIsToldTheStampItWasAppliedAt) {
  RangeState state;
  const auto commit = txn(1, {{"a", 0, "x"}});
  EXPECT_EQ(apply_batch(state, at(10, {commit})), (std::vector<Applied>{{Verdict::committed, 10}}));
  EXPECT_EQ(apply_batch(state, at(50, {commit})), (std::vector<Applied>{{Verdict::committed, 10}}));
  EXPECT_EQ(state.rows.at("a").version(), 10u);
}

TEST(TxnRangeCommit, StateAndVerdictsRoundTrip) {
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "x"}, {"b", 0, std::string("\0y", 2)}}), txn(2, {{"a", 10, std::nullopt}})}));
  apply(state, at(0, {Lay{tx(15), 7, {{"c", 0, "z"}, raise("n", 1ull << 63)}}, Resolve{tx(12), false, 0}}));
  ASSERT_EQ(state.counters.size(), 1u);
  EXPECT_EQ(decode_range(encode_range(state)), state);
  EXPECT_EQ(decode_range({}), RangeState{});
  const std::vector<Applied> applied{{Verdict::committed, 70}, {Verdict::refused}, {Verdict::laid},  {Verdict::resolved},
                                     {Verdict::not_applied},   {Verdict::unknown}, {Verdict::absent}};
  EXPECT_EQ(decode_applied(encode_applied(applied)), applied);
  // Bytes cut short, a verdict that is not one, or another format are
  // refused, never guessed.
  auto bytes = encode_range(state);
  auto cut = bytes;
  cut.pop_back();
  EXPECT_THROW(decode_range(cut), dannan::net::DecodeError);
  EXPECT_THROW(decode_applied(dannan::net::Bytes{0, 0, 0, 1, 8, 0, 0, 0, 0, 0, 0, 0, 0}), dannan::net::DecodeError);
  bytes[0] = 2;
  EXPECT_THROW(decode_range(bytes), dannan::net::DecodeError);
}

// The agreed change: given the range's current value (none, before its first
// change), the new value and the batch's verdicts. Not repeatable: a stamped
// change never is.
TEST(TxnRangeCommit, TheChangeAppliesTheBatch) {
  const auto change = commit_change(at(10, {txn(1, {{"a", 0, "x"}}), txn(2, {{"a", 0, "y"}})}));
  const std::vector<std::optional<dannan::agree::Bytes>> none{std::nullopt};
  const auto changed = change(none);
  ASSERT_EQ(changed.values.size(), 1u);
  ASSERT_TRUE(changed.values[0]);
  EXPECT_FALSE(changed.repeatable);
  const auto state = decode_range(*changed.values[0]);
  EXPECT_EQ(read_at(state, "a", 10).value, "x");
  EXPECT_EQ(verdicts_of(decode_applied(changed.result)), v({Verdict::committed, Verdict::refused}));
  // Run again on its own output (a retry that finds it applied): the same.
  const std::vector<std::optional<dannan::agree::Bytes>> current{changed.values[0]};
  const auto again = change(current);
  EXPECT_EQ(again.values, changed.values);
  EXPECT_EQ(again.result, changed.result);
}

// A commit needs the stamp Dannan chose; a batch holding one without it is a
// caller's error, refused before anything is proposed.
TEST(TxnRangeCommit, ACommitWithoutAStampIsRefusedAtOnce) {
  EXPECT_THROW(commit_change(at(0, {txn(1, {{"a", 0, "x"}})})), std::invalid_argument);
  EXPECT_NO_THROW(commit_change(at(0, {Lay{tx(5), 1, {{"a", 0, "x"}}}})));
}

// A snapshot at S reads the newest version at or below S; the versions it
// needs are kept until the horizon passes them, and then only the newest at
// or below the horizon stays.
TEST(TxnRangeCommit, SnapshotsReadByStampAndTheHorizonTrims) {
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "one"}})}));
  apply(state, at(20, {txn(2, {{"a", 10, "two"}})}));
  apply(state, at(30, {txn(3, {{"a", 20, std::nullopt}})}));
  EXPECT_EQ(read_at(state, "a", 5).value, std::nullopt);
  EXPECT_EQ(read_at(state, "a", 10).value, "one");
  EXPECT_EQ(read_at(state, "a", 25).value, "two");
  EXPECT_EQ(read_at(state, "a", 30).value, std::nullopt);
  auto trim = at(0, {});
  trim.horizon = 25;
  apply(state, trim);
  EXPECT_EQ(state.rows.at("a").versions.size(), 2u);
  EXPECT_EQ(read_at(state, "a", 25).value, "two");
  // Past the delete, nothing reads the row: it goes.
  trim.horizon = 35;
  apply(state, trim);
  EXPECT_FALSE(state.rows.contains("a"));
}

// A lay holds each row with an intent, whole or not at all; a commit or
// another lay that meets an intent is refused (1213); a lay retried is laid.
TEST(TxnRangeCommit, ALayHoldsItsRowsWhole) {
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "x"}})}));
  EXPECT_EQ(apply(state, at(0, {Lay{tx(15), 3, {{"a", 9, "stale"}, {"b", 0, "y"}}}})), v({Verdict::refused}));
  EXPECT_FALSE(state.rows.contains("b"));
  EXPECT_FALSE(state.rows.at("a").intent);
  const Lay lay{tx(16), 3, {{"a", 10, "x2"}, {"b", 0, "y"}}};
  EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
  EXPECT_EQ(state.rows.at("a").intent, (RangeState::Intent{tx(16), 3, "x2"}));
  EXPECT_EQ(state.rows.at("b").intent, (RangeState::Intent{tx(16), 3, "y"}));
  EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
  EXPECT_EQ(apply(state, at(20, {txn(2, {{"a", 10, "mine"}})})), v({Verdict::refused}));
  EXPECT_EQ(apply(state, at(0, {Lay{tx(17), 3, {{"b", 0, "z"}}}})), v({Verdict::refused}));
  // A reader sees the committed version and the intent, to settle itself.
  EXPECT_EQ(read_at(state, "a", 50), (Seen{"x", RangeState::Intent{tx(16), 3, "x2"}}));
  EXPECT_EQ(read_at(state, "b", 50), (Seen{std::nullopt, RangeState::Intent{tx(16), 3, "y"}}));
}

// A committed resolve turns each intent into a version at the commit stamp;
// an aborted one leaves the rows as they were. Either way the id is resolved,
// and resolving again changes nothing.
TEST(TxnRangeCommit, AResolveFinishesTheIntents) {
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "x"}})}));
  apply(state, at(0, {Lay{tx(16), 3, {{"a", 10, "x2"}, {"b", 0, "y"}}}}));
  EXPECT_EQ(apply(state, at(0, {Resolve{tx(16), true, 40}})), v({Verdict::resolved}));
  EXPECT_FALSE(state.rows.at("a").intent);
  EXPECT_EQ(state.rows.at("a").version(), 40u);
  EXPECT_EQ(state.rows.at("b").version(), 40u);
  EXPECT_EQ(read_at(state, "a", 39).value, "x");
  EXPECT_EQ(read_at(state, "a", 40).value, "x2");
  EXPECT_EQ(read_at(state, "b", 40).value, "y");
  const auto after = state;
  EXPECT_EQ(apply(state, at(0, {Resolve{tx(16), true, 40}})), v({Verdict::resolved}));
  EXPECT_EQ(state, after);

  apply(state, at(0, {Lay{tx(50), 4, {{"a", 40, std::nullopt}, {"c", 0, "z"}}}}));
  EXPECT_EQ(apply(state, at(0, {Resolve{tx(50), false, 0}})), v({Verdict::resolved}));
  EXPECT_EQ(read_at(state, "a", 100).value, "x2");
  EXPECT_FALSE(state.rows.contains("c"));
  EXPECT_EQ(state.rows.at("a").version(), 40u);
}

// Two inserts into one table at once each write a row of their own and raise
// its counter: neither refuses the other, in either order, and the counter
// keeps the greater value. It is no row, though one may bear its name.
TEST(TxnRangeCommit, ACounterRisesAndRefusesNobody) {
  RangeState state;
  EXPECT_EQ(apply(state, at(10, {txn(1, {{"b", 0, "y"}, raise("n", 3)}), txn(2, {raise("n", 2), {"a", 0, "x"}})})),
            v({Verdict::committed, Verdict::committed}));
  EXPECT_EQ(state.counters, (std::map<std::string, uint64_t>{{"n", 3}}));
  EXPECT_FALSE(state.rows.contains("n"));
  EXPECT_EQ(apply(state, at(20, {txn(3, {{"n", 0, "row"}, raise("n", 4)})})), v({Verdict::committed}));
  EXPECT_EQ(state.counters.at("n"), 4u);
  // A commit refused for a row of its raises nothing.
  EXPECT_EQ(apply(state, at(30, {txn(4, {raise("n", 9), {"a", 5, "stale"}})})), v({Verdict::refused}));
  EXPECT_EQ(state.counters.at("n"), 4u);
  // The row of its name has a version, which a counter is not judged by.
  EXPECT_EQ(apply(state, at(40, {txn(5, {raise("n", 5)})})), v({Verdict::committed}));
  EXPECT_EQ(state.counters.at("n"), 5u);
}

// A part of a transaction raises as it is laid: while it is undecided another
// commit raises further, and its abort takes nothing back.
TEST(TxnRangeCommit, ALaysCounterOutlivesItsAbort) {
  RangeState state;
  const Lay lay{tx(16), 3, {raise("n", 5), {"a", 0, "x"}}};
  EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
  EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
  EXPECT_EQ(state.counters.at("n"), 5u);
  EXPECT_EQ(apply(state, at(0, {Lay{tx(17), 3, {raise("n", 9), {"a", 0, "z"}}}})), v({Verdict::refused}));
  EXPECT_EQ(state.counters.at("n"), 5u);
  EXPECT_EQ(apply(state, at(20, {txn(1, {{"b", 0, "y"}, raise("n", 6)})})), v({Verdict::committed}));
  EXPECT_EQ(apply(state, at(0, {Resolve{tx(16), false, 0}})), v({Verdict::resolved}));
  EXPECT_EQ(state.counters.at("n"), 6u);
  EXPECT_FALSE(state.rows.contains("a"));
}

// The lay-twice rule (TODO/2026-11-20-commit-protocol.md): a lay that arrives
// after its transaction resolved here, laid or not, lays nothing, even where
// every row is at its expected version again.
TEST(TxnRangeCommit, ALayIsNeverLaidTwice) {
  RangeState state;
  const Lay lay{tx(16), 3, {{"a", 0, "x"}}};
  apply(state, at(0, {lay}));
  apply(state, at(0, {Resolve{tx(16), true, 20}}));
  apply(state, at(30, {txn(1, {{"a", 20, std::nullopt}})}));
  EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::refused}));
  // Resolved before its lay arrived: remembered, and the lay refused.
  EXPECT_EQ(apply(state, at(0, {Resolve{tx(60), false, 0}})), v({Verdict::resolved}));
  EXPECT_EQ(apply(state, at(0, {Lay{tx(60), 3, {{"q", 0, "late"}}}})), v({Verdict::refused}));
  EXPECT_FALSE(state.rows.contains("q"));
}

// Resolved ids begun before `forget_before` go, and the floor rises to the
// highest begin stamp forgotten, so a late lay of one is still refused; the
// floor never passes an intent still laid.
TEST(TxnRangeCommit, ForgottenIdsRaiseTheFloor) {
  RangeState state;
  apply(state, at(0, {Resolve{tx(10), false, 0}, Resolve{tx(20), false, 0}, Lay{tx(25), 1, {{"held", 0, "h"}}}, Resolve{tx(30), false, 0}}));
  auto forget = at(0, {});
  forget.forget_before = 40;
  apply(state, forget);
  EXPECT_EQ(state.resolved, (std::set<TxnId>{tx(30)}));
  EXPECT_EQ(state.resolved_floor, 20u);
  EXPECT_EQ(apply(state, at(0, {Lay{tx(10), 1, {{"late", 0, "l"}}}})), v({Verdict::refused}));
  apply(state, at(0, {Resolve{tx(25), false, 0}}));
  apply(state, forget);
  EXPECT_TRUE(state.resolved.empty());
  EXPECT_EQ(state.resolved_floor, 30u);
}

// The applied window's refusals are told, never taken as new: an id issued
// too far ahead is not applied, and one older than the window can judge is
// unknown.
TEST(TxnRangeCommit, TheWindowsRefusalsAreTold) {
  RangeState state;
  Commit ahead = txn(1, {{"a", 0, "x"}});
  ahead.issued_unix_ms = now_ms + 60'000;
  EXPECT_EQ(apply(state, at(10, {ahead})), v({Verdict::not_applied}));
  EXPECT_FALSE(state.rows.contains("a"));
  RangeBounds bounds;
  bounds.window.count = 1;
  apply(state, at(10, {txn(2, {{"a", 0, "x"}})}), bounds);
  EXPECT_EQ(apply(state, at(20, {txn(3, {{"b", 0, "y"}})}), bounds), v({Verdict::not_applied}));
  EXPECT_FALSE(state.rows.contains("b"));
}

// Dannan's stamped change hands the stamp in, and that one is committed at,
// not the batch's own, on every attempt.
TEST(TxnRangeCommit, AStampedChangeCommitsAtTheStampItIsHanded) {
  const auto change = stamped_commit_change(at(5, {txn(1, {{"a", 0, "x"}})}));
  const std::vector<std::optional<dannan::agree::Bytes>> absent(1);
  for (const uint64_t stamp : {70u, 90u}) {
    const auto changed = change(absent, stamp);
    ASSERT_EQ(changed.values.size(), 1u);
    ASSERT_TRUE(changed.values[0]);
    EXPECT_EQ(decode_range(*changed.values[0]).rows.at("a").versions, (std::vector<RangeState::Version>{{stamp, "x"}}));
    EXPECT_FALSE(changed.repeatable);
  }
}

// A full applied window takes no commit until its issuer releases the ids it
// is done with; the ones still open keep their verdicts, and a released id
// sent again is told unknown and writes nothing.
TEST(TxnRangeCommit, AReleaseMakesRoomAndKeepsWhatIsOpen) {
  RangeBounds bounds;
  bounds.window.count = 2;
  RangeState state;
  apply(state, at(10, {txn(1, {{"a", 0, "x"}}), txn(2, {{"b", 0, "y"}, {"a", 9, "stale"}})}), bounds);
  EXPECT_EQ(find_applied(state, op(1), bounds), (Applied{Verdict::committed, 10}));
  EXPECT_EQ(find_applied(state, op(2), bounds), (Applied{Verdict::refused}));
  EXPECT_EQ(find_applied(state, op(3), bounds), std::nullopt);
  EXPECT_EQ(apply(state, at(20, {txn(3, {{"c", 0, "z"}})}), bounds), v({Verdict::not_applied}));
  auto batch = at(30, {txn(3, {{"c", 0, "z"}})});
  batch.release = Batch::Release{op(1).issuer(), 2};
  EXPECT_EQ(apply(state, batch, bounds), v({Verdict::committed}));
  EXPECT_EQ(find_applied(state, op(2), bounds), (Applied{Verdict::refused}));
  EXPECT_EQ(find_applied(state, op(1), bounds), std::nullopt);
  EXPECT_EQ(apply(state, at(40, {txn(1, {{"a", 10, "twice"}})}), bounds), v({Verdict::unknown}));
  EXPECT_EQ(read_at(state, "a", 40).value, "x");
}

// A range nobody made is absent and never empty: what is written to it on the
// word that it is there changes nothing, its counters included.
TEST(TxnRangeCommit, ARangeNeverMadeIsAbsent) {
  RangeState state;
  EXPECT_EQ(apply(state, at(10, {txn(1, {made(), {"a", 0, "x"}, raise("n", 3)})})), v({Verdict::absent}));
  EXPECT_EQ(apply(state, at(0, {Lay{tx(15), 3, {made(), {"a", 0, "x"}, raise("n", 3)}}})), v({Verdict::absent}));
  EXPECT_EQ(apply(state, at(20, {txn(2, {end()})})), v({Verdict::absent}));
  EXPECT_EQ(apply(state, at(0, {Lay{tx(25), 3, {end()}}})), v({Verdict::absent}));
  EXPECT_TRUE(state.rows.empty());
  EXPECT_TRUE(state.counters.empty());
  // Absent, whatever else would refuse it, and wherever the condition stands.
  EXPECT_EQ(apply(state, at(30, {txn(3, {{"a", 7, "stale"}, made()})})), v({Verdict::absent}));
}

// A commit told absent is told so again, though the range was made since.
TEST(TxnRangeCommit, AnAbsentCommitMetAgainIsToldTheSame) {
  RangeState state;
  const auto commit = txn(1, {made(), {"a", 0, "x"}});
  ASSERT_EQ(apply(state, at(10, {commit})), v({Verdict::absent}));
  ASSERT_EQ(apply(state, at(20, {txn(2, {make()})})), v({Verdict::committed}));
  EXPECT_EQ(apply(state, at(30, {commit})), v({Verdict::absent}));
  EXPECT_EQ(find_applied(state, op(1)), (Applied{Verdict::absent}));
  EXPECT_FALSE(state.rows.contains("a"));
}

// What a draw answers, and the range it leaves.
std::optional<std::vector<uint64_t>> draw(RangeState& state, std::vector<CounterDraw> draws) {
  const std::vector<std::optional<dannan::agree::Bytes>> current{encode_range(state)};
  const auto changed = draw_change(std::move(draws))(current);
  state = decode_range(changed.values.at(0).value());
  return decode_drawn(changed.result);
}

// Values are taken off a counter whole and in order, from no less than is asked, and
// nothing else of the range is touched.
TEST(TxnRangeCommit, ADrawTakesItsValuesOffTheCounters) {
  using Firsts = std::vector<uint64_t>;
  RangeState state;
  apply(state, at(10, {txn(1, {make(), {"a", 0, "x"}, raise("n", 7)})}));
  const auto before = state;
  EXPECT_EQ(draw(state, {{"n", 1, 9}, {"m", 1, 0}}), (Firsts{7, 1}));
  EXPECT_EQ(draw(state, {{"n", 1, 4}, {"m", 1, 9}}), (Firsts{16, 1}));
  EXPECT_EQ(draw(state, {{"n", 100, 1}, {"m", 1, 1}}), (Firsts{100, 10}));
  EXPECT_EQ(state.counters.at("n"), 101u);
  EXPECT_EQ(state.counters.at("m"), 11u);
  EXPECT_EQ(state.rows, before.rows);
  EXPECT_EQ(state.applied, before.applied);
  constexpr uint64_t last = std::numeric_limits<uint64_t>::max();
  EXPECT_EQ(draw(state, {{"n", last - 2, 9}}), Firsts{last - 2});
  EXPECT_EQ(state.counters.at("n"), last);
}

// Never made, or ended: nothing is drawn and nothing is made.
TEST(TxnRangeCommit, ADrawFromARangeNotThereIsAbsent) {
  const auto never = draw_change({{"n", 1, 9}})(std::vector<std::optional<dannan::agree::Bytes>>{std::nullopt});
  EXPECT_FALSE(never.values.at(0));
  EXPECT_FALSE(decode_drawn(never.result));
  RangeState state;
  apply(state, at(10, {txn(1, {make()})}));
  ASSERT_TRUE(draw(state, {{"n", 1, 9}}));
  ASSERT_EQ(apply(state, at(20, {txn(2, {end()})})), v({Verdict::committed}));
  const auto ended = state;
  EXPECT_FALSE(draw(state, {{"n", 1, 9}}));
  EXPECT_EQ(state, ended);
}

TEST(TxnRangeCommit, ARangeIsMadeOnceAndThenWritten) {
  RangeState state;
  EXPECT_EQ(apply(state, at(10, {txn(1, {make(), {"a", 0, "x"}, raise("n", 2)})})), v({Verdict::committed}));
  EXPECT_EQ(state.rows.at(header_key).version(), 10u);
  EXPECT_EQ(state.counters.at("n"), 2u);
  EXPECT_EQ(apply(state, at(20, {txn(2, {make(), {"b", 0, "y"}})})), v({Verdict::refused}));
  EXPECT_FALSE(state.rows.contains("b"));
  const auto header = state.rows.at(header_key);
  // Two writers at once: looking takes nothing from the other.
  EXPECT_EQ(apply(state, at(30, {txn(3, {made(), {"b", 0, "y"}}), txn(4, {made(), {"c", 0, "z"}})})), v({Verdict::committed, Verdict::committed}));
  EXPECT_EQ(state.rows.at(header_key), header);
}

// Made by a transaction over several ranges: until it is decided the range is
// neither there nor absent, and an abort leaves none.
TEST(TxnRangeCommit, ARangeOnlyLaidIsNobodyElsesYet) {
  for (const bool committed : {true, false}) {
    SCOPED_TRACE(committed);
    RangeState state;
    const Lay lay{tx(16), 3, {make(), {"a", 0, "x"}}};
    EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
    EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
    EXPECT_EQ(apply(state, at(20, {txn(1, {made(), {"b", 0, "y"}})})), v({Verdict::refused}));
    EXPECT_EQ(apply(state, at(0, {Lay{tx(17), 3, {make()}}})), v({Verdict::refused}));
    EXPECT_EQ(apply(state, at(0, {Resolve{tx(16), committed, committed ? 40u : 0u}})), v({Verdict::resolved}));
    EXPECT_EQ(state.rows.contains("a"), committed);
    EXPECT_EQ(apply(state, at(50, {txn(2, {made(), {"b", 0, "y"}})})), v({committed ? Verdict::committed : Verdict::absent}));
  }
}

// Ended, in one change or by a transaction, its rows and counters go with it,
// those the ending commit never read among them; it is absent from then on.
TEST(TxnRangeCommit, AnEndedRangeHoldsNothing) {
  for (const bool laid : {false, true}) {
    SCOPED_TRACE(laid);
    RangeState state;
    apply(state, at(10, {txn(1, {make(), {"a", 0, "x"}, {"b", 0, "y"}, raise("n", 2)})}));
    apply(state, at(20, {txn(2, {made(), {"a", 10, "x2"}})}));
    if (laid) {
      const Lay lay{tx(25), 3, {end()}};
      EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
      EXPECT_EQ(apply(state, at(0, {lay})), v({Verdict::laid}));
      // All of it is there until the end is decided, and nobody adds to it.
      EXPECT_EQ(read_at(state, "a", 25).value, "x2");
      EXPECT_EQ(state.counters.at("n"), 2u);
      EXPECT_EQ(apply(state, at(26, {txn(3, {made(), {"c", 0, "z"}})})), v({Verdict::refused}));
      EXPECT_EQ(apply(state, at(0, {Lay{tx(27), 3, {made(), {"c", 0, "z"}}}})), v({Verdict::refused}));
      EXPECT_EQ(apply(state, at(0, {Resolve{tx(25), true, 30}})), v({Verdict::resolved}));
    } else {
      EXPECT_EQ(apply(state, at(30, {txn(3, {end()})})), v({Verdict::committed}));
    }
    EXPECT_FALSE(state.rows.contains("a"));
    EXPECT_FALSE(state.rows.contains("b"));
    EXPECT_TRUE(state.counters.empty());
    EXPECT_EQ(apply(state, at(40, {txn(4, {made(), {"a", 20, "late"}, raise("n", 9)})})), v({Verdict::absent}));
    EXPECT_TRUE(state.counters.empty());
    // Past every snapshot the header goes too, and it is absent still.
    auto trim = at(0, {});
    trim.horizon = 50;
    apply(state, trim);
    EXPECT_TRUE(state.rows.empty());
    EXPECT_EQ(apply(state, at(60, {txn(5, {made(), {"a", 0, "x"}})})), v({Verdict::absent}));
  }
}

TEST(TxnRangeCommit, AnAbortedEndLeavesAllAsItWas) {
  RangeState state;
  apply(state, at(10, {txn(1, {make(), {"a", 0, "x"}, raise("n", 2)})}));
  auto expected = state;
  apply(state, at(0, {Lay{tx(25), 3, {end()}}}));
  apply(state, at(0, {Resolve{tx(25), false, 0}}));
  EXPECT_EQ(state.rows, expected.rows);
  EXPECT_EQ(state.counters, expected.counters);
  EXPECT_EQ(apply(state, at(30, {txn(2, {made(), {"a", 10, "x2"}})})), v({Verdict::committed}));
}

// A transaction laid here may commit yet: its range is not ended under it.
TEST(TxnRangeCommit, ARangeIsNotEndedUnderALaidCommit) {
  RangeState state;
  apply(state, at(10, {txn(1, {make(), {"a", 0, "x"}})}));
  ASSERT_EQ(apply(state, at(0, {Lay{tx(15), 3, {made(), {"b", 0, "y"}}}})), v({Verdict::laid}));
  EXPECT_EQ(apply(state, at(20, {txn(2, {end()})})), v({Verdict::refused}));
  EXPECT_EQ(apply(state, at(0, {Lay{tx(25), 3, {end()}}})), v({Verdict::refused}));
  EXPECT_FALSE(state.rows.at(header_key).intent);
  apply(state, at(0, {Resolve{tx(15), true, 30}}));
  EXPECT_EQ(read_at(state, "b", 30).value, "y");
  EXPECT_EQ(apply(state, at(40, {txn(3, {end()})})), v({Verdict::committed}));
}

}  // namespace
}  // namespace kvasir::txn
