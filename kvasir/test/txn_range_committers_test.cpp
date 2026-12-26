//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// What a commit is told that did not happen. Refused: a rival came first, so it
// is worth running again. Unavailable: the cluster or this node could not take
// it, and no rival won. What the committers write is in the simulated tests.

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "dannan/test/fixtures/hand_schedule.h"
#include "kvasir/test/fake_registers.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/range_committer.h"
#include "kvasir/txn/range_proposer.h"
#include "kvasir/txn/ranges_ledger.h"
#include "kvasir/txn/row_codec.h"

namespace kvasir::txn {
namespace {

using dannan::agree::TxnEnded;
using Answer = RangeCommitter::Answer;
using Answers = std::vector<Answer>;
using Whys = std::vector<std::string>;
using Wide = CrossRangeCommitter::Answer;

const Range one{1, {'r'}};
const Range two{2, {'r'}};

dannan::agree::TxnOutcome ended(TxnEnded how) {
  dannan::agree::TxnOutcome outcome;
  outcome.ended = how;
  outcome.unknown = how == TxnEnded::unknown;
  outcome.why = "the decide's reason";
  return outcome;
}

struct Bed {
  void run() {
    io.restart();
    io.run();
  }
  // A commit of one row to each key, one of them at a version it never had.
  void send(RangeCommitter& committer, const std::vector<std::pair<std::string, uint64_t>>& rows) {
    std::vector<std::vector<RowWrite>> commits;
    for (const auto& [key, expected] : rows) commits.push_back({{key, expected, "v"}});
    committer.commit(std::move(commits), [this](std::vector<RangeCommitter::Told> all) {
      ++answered;
      for (const auto& each : all) {
        told.push_back(each.answer);
        why.push_back(each.why);
      }
    });
    run();
  }
  void send_wide(uint64_t expected_in_two = 0) {
    wide.commit({{one, {{"a", 0, "v"}}}, {two, {{"b", expected_in_two, "v"}}}}, [this](Wide answer, uint64_t, const std::string& reason) {
      wide_told.push_back(answer);
      why.push_back(reason);
    });
    run();
  }

  boost::asio::io_context io;
  FakeRegisters registers{io.get_executor()};
  StampedCommitter stamped{registers, io.get_executor(), {.range = one}, [] { return uint64_t{1'000'000}; }};
  StepwiseCommitter stepwise{registers, io.get_executor(), {.range = one}};
  CrossRangeCommitter wide{registers, io.get_executor(), {}, [](dannan::agree::Slot, auto done) { done(std::nullopt); }};
  size_t answered = 0;
  Answers told;
  std::vector<Wide> wide_told;
  // Beside each answer, of either kind.
  Whys why;
};

TEST(RangeCommitters, AStampedChangeNotTakenIsUnavailable) {
  Bed b;
  b.send(b.stamped, {{"a", 0}, {"b", 0}});
  b.registers.lose(0);
  b.run();
  EXPECT_EQ(b.told, (Answers{Answer::unavailable, Answer::unavailable}));
  // Nothing to settle: it is known.
  EXPECT_EQ(b.registers.calls.size(), 1u);
}

TEST(RangeCommitters, ARivalsRowIsRefusedByAStampedChange) {
  Bed b;
  b.send(b.stamped, {{"a", 0}, {"b", 7}});
  b.registers.take(0);
  b.run();
  EXPECT_EQ(b.told, (Answers{Answer::committed, Answer::refused}));
}

// The read is ordered after the change, so one not there never will be.
TEST(RangeCommitters, AnUnknownStampedChangeNotThereWhenReadIsUnavailable) {
  Bed b;
  b.send(b.stamped, {{"a", 0}});
  b.registers.lose(0, true);
  b.run();
  EXPECT_TRUE(b.told.empty());
  b.registers.take(1);
  b.run();
  EXPECT_EQ(b.told, Answers{Answer::unavailable});
}

TEST(RangeCommitters, AnUnknownStampedChangeThatCannotBeReadStaysUnknown) {
  Bed b;
  b.send(b.stamped, {{"a", 0}});
  b.registers.lose(0, true);
  b.run();
  b.registers.lose(1);
  b.run();
  EXPECT_EQ(b.told, Answers{Answer::unknown});

  // Damaged, nobody can say either.
  b.told.clear();
  b.registers.values[one] = {0xff, 0xff, 0xff};
  b.send(b.stamped, {{"a", 0}});
  b.registers.lose(2, true);
  b.run();
  b.registers.take(3);
  b.run();
  EXPECT_EQ(b.told, Answers{Answer::unknown});
}

TEST(RangeCommitters, AStepwiseBatchWithNoRecordOrNoLayIsUnavailable) {
  Bed b;
  b.send(b.stepwise, {{"a", 0}});
  b.registers.began(0, false);
  b.run();
  EXPECT_EQ(b.told, Answers{Answer::unavailable});
  EXPECT_TRUE(b.registers.calls.empty());

  // A lay of unknown end is aborted: this node's resolve is ordered after it.
  for (const bool unknown : {false, true}) {
    SCOPED_TRACE(unknown);
    Bed c;
    c.send(c.stepwise, {{"a", 0}});
    c.registers.began(0, true);
    c.run();
    c.registers.lose(0, unknown);
    c.run();
    EXPECT_EQ(c.told, Answers{Answer::unavailable});
    EXPECT_EQ(c.registers.aborted.size(), 1u);
  }
}

// The second commit's row was a rival's whatever becomes of the record.
TEST(RangeCommitters, AStepwiseDecideIsToldByHowItEnded) {
  for (const auto& [how, first] : {std::pair{TxnEnded::aborted, Answer::refused}, std::pair{TxnEnded::unreached, Answer::unavailable},
                                   std::pair{TxnEnded::refused, Answer::unavailable}, std::pair{TxnEnded::unknown, Answer::unknown}}) {
    SCOPED_TRACE(static_cast<int>(how));
    Bed b;
    b.send(b.stepwise, {{"a", 0}, {"b", 7}});
    b.registers.began(0, true);
    b.run();
    b.registers.take(0);
    b.run();
    ASSERT_EQ(b.registers.decides.size(), 1u);
    b.registers.decided(0, ended(how));
    b.run();
    EXPECT_EQ(b.told, (Answers{first, Answer::refused}));
    EXPECT_EQ(b.answered, 1u);
  }
}

// The range of a table nobody made, or that was dropped: no rival won, and run
// again it would be told the same.
RowWrite made() {
  RowWrite write;
  write.key = header_key;
  write.header = RowWrite::Header::made;
  return write;
}

TEST(RangeCommitters, ACommitToARangeNotThereIsToldSo) {
  const std::vector<std::vector<RowWrite>> commits{{made(), {"a", 0, "v"}}, {{"b", 0, "v"}}};
  const auto send = [&commits](Bed& b, RangeCommitter& committer) {
    committer.commit(commits, [&b](std::vector<RangeCommitter::Told> all) {
      for (const auto& each : all) b.told.push_back(each.answer);
    });
    b.run();
  };
  Bed b;
  send(b, b.stamped);
  b.registers.take(0);
  b.run();
  EXPECT_EQ(b.told, (Answers{Answer::absent, Answer::committed}));

  // Its answer lost, the range is read, and says so.
  Bed c;
  send(c, c.stamped);
  c.registers.take(0, false);
  c.run();
  EXPECT_TRUE(c.told.empty());
  c.registers.take(1);
  c.run();
  EXPECT_EQ(c.told, (Answers{Answer::absent, Answer::committed}));

  // By steps, the other commit of the batch is decided without it.
  Bed d;
  send(d, d.stepwise);
  d.registers.began(0, true);
  d.run();
  d.registers.take(0);
  d.run();
  ASSERT_EQ(d.registers.decides.size(), 1u);
  dannan::agree::TxnOutcome committed;
  committed.committed = true;
  committed.commit_stamp = 200;
  d.registers.decided(0, committed);
  d.run();
  EXPECT_EQ(d.told, (Answers{Answer::absent, Answer::committed}));
}

TEST(RangeCommitters, ACommitOverRangesOneNotThereIsToldSo) {
  // The other part is laid, met a rival's row, or was lost.
  for (const char* other : {"laid", "rival", "lost"}) {
    SCOPED_TRACE(other);
    Bed b;
    b.wide.commit({{one, {made(), {"a", 0, "v"}}}, {two, {{"b", other == std::string("rival") ? 7u : 0u, "v"}}}},
                  [&b](Wide answer, uint64_t, const std::string&) { b.wide_told.push_back(answer); });
    b.registers.began(0, true);
    b.run();
    ASSERT_EQ(b.registers.calls.size(), 2u);
    b.registers.take(0);
    if (other == std::string("lost"))
      b.registers.lose(1);
    else
      b.registers.take(1);
    b.run();
    EXPECT_EQ(b.wide_told, std::vector{Wide::absent});
    EXPECT_EQ(b.registers.aborted.size(), 1u);
    EXPECT_TRUE(b.registers.decides.empty());
  }
}

TEST(RangeCommitters, ASlotNobodyHoldsIsUnavailableAndNothingIsBegun) {
  Bed b;
  b.registers.not_held = {2};
  b.send_wide();
  EXPECT_EQ(b.wide_told, std::vector{Wide::unavailable});
  EXPECT_TRUE(b.registers.begun.empty());
}

TEST(RangeCommitters, ACommitOverRangesWithNoRecordIsUnavailable) {
  Bed b;
  b.send_wide();
  b.registers.began(0, false);
  b.run();
  EXPECT_EQ(b.wide_told, std::vector{Wide::unavailable});
  EXPECT_TRUE(b.registers.calls.empty());
}

// One lay lost, whichever way: unavailable, unless the other met a rival's row.
TEST(RangeCommitters, ALayLostOverRangesIsUnavailableUnlessARivalWon) {
  for (const bool unknown : {false, true}) {
    for (const bool rival : {false, true}) {
      SCOPED_TRACE(testing::Message() << unknown << rival);
      Bed b;
      b.send_wide(rival ? 7 : 0);
      b.registers.began(0, true);
      b.run();
      ASSERT_EQ(b.registers.calls.size(), 2u);
      b.registers.lose(0, unknown);
      b.registers.take(1);
      b.run();
      EXPECT_EQ(b.wide_told, std::vector{rival ? Wide::refused : Wide::unavailable});
      EXPECT_EQ(b.registers.aborted, (std::vector<std::vector<dannan::agree::Slot>>{{1, 2}}));
      EXPECT_TRUE(b.registers.decides.empty());
    }
  }
}

TEST(RangeCommitters, ADecideOverRangesIsToldByHowItEnded) {
  for (const auto& [how, answer] : {std::pair{TxnEnded::aborted, Wide::refused}, std::pair{TxnEnded::unreached, Wide::unavailable},
                                    std::pair{TxnEnded::refused, Wide::unavailable}, std::pair{TxnEnded::unknown, Wide::unknown}}) {
    SCOPED_TRACE(static_cast<int>(how));
    Bed b;
    b.send_wide();
    b.registers.began(0, true);
    b.run();
    b.registers.take(0);
    b.registers.take(1);
    b.run();
    ASSERT_EQ(b.registers.decides.size(), 1u);
    b.registers.decided(0, ended(how));
    b.run();
    EXPECT_EQ(b.wide_told, std::vector{answer});
  }
}

// Why a commit was not taken: what the cluster gave for the call that ended it,
// to every commit it was unavailable to and to no other.
TEST(RangeCommitters, AStampedChangeNotTakenSaysWhy) {
  Bed b;
  b.send(b.stamped, {{"a", 0}, {"b", 0}});
  b.registers.lose(0);
  b.run();
  EXPECT_EQ(b.why, (Whys{"no majority", "no majority"}));

  Bed c;
  c.send(c.stamped, {{"a", 0}, {"b", 7}});
  c.registers.take(0);
  c.run();
  EXPECT_EQ(c.told, (Answers{Answer::committed, Answer::refused}));
  EXPECT_EQ(c.why, (Whys{"", ""}));
}

// The read that finds it is not there succeeded: the reason is the change's.
TEST(RangeCommitters, AnUnknownStampedChangeNotThereSaysWhyItsChangeWasLost) {
  Bed b;
  b.send(b.stamped, {{"a", 0}});
  b.registers.lose(0, true);
  b.run();
  b.registers.take(1);
  b.run();
  EXPECT_EQ(b.told, Answers{Answer::unavailable});
  EXPECT_EQ(b.why, Whys{"no majority"});
}

TEST(RangeCommitters, AStepwiseBatchWithNoRecordOrNoLaySaysWhy) {
  Bed b;
  b.send(b.stepwise, {{"a", 0}, {"b", 0}});
  b.registers.began(0, false);
  b.run();
  EXPECT_EQ(b.why, (Whys{"no majority", "no majority"}));

  Bed c;
  c.send(c.stepwise, {{"a", 0}, {"b", 0}});
  c.registers.began(0, true);
  c.run();
  c.registers.lose(0);
  c.run();
  EXPECT_EQ(c.why, (Whys{"no majority", "no majority"}));
}

// The second commit's row was a rival's: that has no reason but itself.
TEST(RangeCommitters, ADecideSaysWhyOnlyWhereItIsUnavailable) {
  for (const auto& [how, why] : {std::pair{TxnEnded::aborted, ""}, std::pair{TxnEnded::unreached, "the decide's reason"},
                                 std::pair{TxnEnded::refused, "the decide's reason"}, std::pair{TxnEnded::unknown, ""}}) {
    SCOPED_TRACE(static_cast<int>(how));
    Bed b;
    b.send(b.stepwise, {{"a", 0}, {"b", 7}});
    b.registers.began(0, true);
    b.run();
    b.registers.take(0);
    b.run();
    b.registers.decided(0, ended(how));
    b.run();
    EXPECT_EQ(b.why, (Whys{why, ""}));

    Bed c;
    c.send_wide();
    c.registers.began(0, true);
    c.run();
    c.registers.take(0);
    c.registers.take(1);
    c.run();
    c.registers.decided(0, ended(how));
    c.run();
    EXPECT_EQ(c.why, Whys{why});
  }
}

TEST(RangeCommitters, ACommitOverRangesNeverBegunSaysWhy) {
  Bed b;
  b.registers.not_held = {2};
  b.send_wide();
  EXPECT_EQ(b.why, Whys{"nobody is known to serve slot 2"});

  Bed c;
  c.send_wide();
  c.registers.began(0, false);
  c.run();
  EXPECT_EQ(c.why, Whys{"no majority"});
}

// Whichever ended first: the ranges' order, not the answers'.
TEST(RangeCommitters, ACommitOverRangesSaysWhyOfTheFirstRangeLost) {
  const auto lost = [](const std::string& why) {
    Registers::Told told;
    told.why = why;
    return told;
  };
  Bed b;
  b.send_wide();
  b.registers.began(0, true);
  b.run();
  ASSERT_EQ(b.registers.calls.size(), 2u);
  b.registers.end(1, lost("the second's reason"));
  b.run();
  b.registers.end(0, lost("the first's reason"));
  b.run();
  EXPECT_EQ(b.wide_told, std::vector{Wide::unavailable});
  EXPECT_EQ(b.why, Whys{"the first's reason"});

  // The first was laid.
  Bed c;
  c.send_wide();
  c.registers.began(0, true);
  c.run();
  c.registers.take(0);
  c.registers.lose(1);
  c.run();
  EXPECT_EQ(c.why, Whys{"no majority"});

  // A rival's row says it all.
  Bed d;
  d.send_wide(7);
  d.registers.began(0, true);
  d.run();
  d.registers.lose(0);
  d.registers.take(1);
  d.run();
  EXPECT_EQ(d.wide_told, std::vector{Wide::refused});
  EXPECT_EQ(d.why, Whys{""});
}

// A commit to one table goes by its proposer, to two by the wide committer.
TEST(RangeCommitters, TheLedgerSaysWhyHoweverACommitWent) {
  for (const uint64_t tables : {1u, 2u}) {
    SCOPED_TRACE(tables);
    Bed b;
    dannan::test::HandSchedule waits;
    RangeProposer proposer(b.stamped, b.io.get_executor(), {}, waits.schedule());
    RangesLedger ledger(
        b.registers, b.io.get_executor(), {}, [](TableId table) { return table.low == 1 ? one : two; },
        [&](const Range&) -> RangeProposer& { return proposer; }, b.wide, [](const Range&, const std::string&) {});
    Store::Prepared writes;
    for (uint64_t table = 1; table <= tables; ++table) writes.rows.push_back({table, "a", 0, Row{"v"}, {}});
    ledger.commit(std::move(writes), [&](Ledger::Answer answer, uint64_t, const std::string& why) {
      EXPECT_EQ(answer, Ledger::Answer::unavailable);
      b.why.push_back(why);
    });
    b.run();
    if (tables == 1) {
      waits.run();
      b.run();
      ASSERT_EQ(b.registers.calls.size(), 1u);
      b.registers.lose(0);
    } else {
      ASSERT_EQ(b.registers.begun.size(), 1u);
      b.registers.began(0, false);
    }
    b.run();
    EXPECT_EQ(b.why, Whys{"no majority"});
  }
}

// Whether what lies there was decided cannot be learnt without a majority: it is
// left as it is, and what stood before it is answered.
TEST(RangeCommitters, ATableIsReadAsHeldHereAndNothingIsFinished) {
  RangeState::Intent laid;
  laid.id.bytes[7] = 1;
  laid.record_slot = 2;
  laid.value = encode_row({Row{"new"}, {}});
  for (const bool made : {true, false}) {
    SCOPED_TRACE(made);
    Bed b;
    dannan::test::HandSchedule waits;
    RangeProposer proposer(b.stamped, b.io.get_executor(), {}, waits.schedule());
    RangesLedger ledger(
        b.registers, b.io.get_executor(), {}, [](TableId) { return one; }, [&](const Range&) -> RangeProposer& { return proposer; }, b.wide,
        [](const Range&, const std::string&) {});
    RangeState state;
    if (made)
      state.rows[header_key] = {{{3, ""}}, std::nullopt};
    else
      state.rows[header_key] = {{}, laid};
    state.rows[row_key("a")] = {{{5, encode_row({Row{"old"}, {}})}}, laid};
    state.rows[row_key("b")] = {{}, laid};
    b.registers.values[one] = encode_range(state);
    size_t told = 0;
    std::optional<Ledger::Agreed> read;
    ledger.read_table_held(1, [&](std::optional<Ledger::Agreed> agreed) {
      ++told;
      read = std::move(agreed);
    });
    EXPECT_EQ(told, 0u);
    ASSERT_EQ(b.registers.calls.size(), 1u);
    EXPECT_TRUE(b.registers.calls[0].held);
    b.registers.take(0);
    b.run();
    EXPECT_EQ(b.registers.calls.size(), 1u);
    ASSERT_EQ(told, 1u);
    ASSERT_TRUE(read);
    EXPECT_EQ(read->absent, made ? std::vector<TableId>{} : std::vector<TableId>{1});
    if (!made) continue;
    ASSERT_EQ(read->rows.size(), 2u);
    EXPECT_EQ(read->rows[0].row, Row{"old"});
    EXPECT_EQ(read->rows[0].stamp, 5u);
    EXPECT_FALSE(read->rows[1].row);
    EXPECT_EQ(read->rows[1].stamp, 0u);
  }
}

}  // namespace
}  // namespace kvasir::txn
