//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <boost/asio/execution/outstanding_work.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/require.hpp>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dannan/test/fixtures/hand_schedule.h"
#include "kvasir/txn/ledger_commits.h"

namespace kvasir::txn {
namespace {

using namespace std::chrono_literals;
using Answers = std::vector<Commits::Answer>;

// Answers when the test says, with what the test says.
struct FakeLedger final : Ledger {
  void commit(Store::Prepared writes, Committed done) override {
    commits.push_back(std::move(writes));
    committed.push_back(std::move(done));
  }
  void read(Keys keys, Read done) override {
    reads.push_back(std::move(keys));
    read_done.push_back(std::move(done));
  }

  void read_table(uint64_t, Read) override { ADD_FAILURE() << "a commit read a whole table"; }
  void read_table_held(TableId, Read) override { ADD_FAILURE() << "a commit read without a majority"; }
  void draw(TableId, const Store::Draw&, std::function<void(std::optional<Drawn>)>) override { ADD_FAILURE() << "values were drawn"; }

  std::vector<Store::Prepared> commits;
  std::vector<Committed> committed;
  std::vector<Keys> reads;
  std::vector<Read> read_done;
};

struct Bed {
  // What is posted is run, on the ledger's executor and then the client's.
  void run() {
    ledger_io.restart();
    ledger_io.run();
    client_io.restart();
    client_io.run();
  }
  void insert(const std::string& key, const std::string& value, std::vector<std::string> unique = {}) {
    auto t = std::make_unique<Transaction>(store.begin());
    ASSERT_EQ(store.insert(*t, 1, key, std::move(unique), Row{value}, nullptr), Store::Inserted::inserted);
    commits.commit(std::move(t), client_io.get_executor(), [this](Commits::Answer a, const std::string&) { told.push_back(a); });
    run();
  }
  void decide(size_t which, Ledger::Answer answer, uint64_t stamp = 0) {
    ledger.committed.at(which)(answer, stamp, {});
    run();
  }
  void tell_read(size_t which, std::optional<Ledger::Agreed> agreed) {
    ledger.read_done.at(which)(std::move(agreed));
    run();
  }
  // What another transaction meets on inserting `key`.
  Store::Inserted met(const std::string& key, std::vector<std::string> unique = {}) {
    auto t = store.begin();
    const auto r = store.insert(t, 1, key, std::move(unique), Row{"x"}, nullptr);
    store.rollback(t);
    return r;
  }

  Store store;
  FakeLedger ledger;
  boost::asio::io_context ledger_io;
  boost::asio::io_context client_io;
  dannan::test::HandSchedule waits;
  LedgerCommits commits{store, ledger, ledger_io.get_executor(), {.deadline = 10s, .retry = 500ms}, waits.schedule()};
  Answers told;
};

TEST(LedgerCommits, ACommitIsAnsweredOnceItsRowsAreSeen) {
  Bed b;
  b.insert("a", "1", {"u"});
  ASSERT_EQ(b.ledger.commits.size(), 1u);
  EXPECT_EQ(b.ledger.commits[0].rows.at(0).key, "a");
  EXPECT_EQ(b.ledger.commits[0].names.at(0).name, "u");
  EXPECT_TRUE(b.told.empty());
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  b.ledger.committed.at(0)(Ledger::Answer::committed, 700, {});
  // Seen before the client hears of it, which is never inline.
  EXPECT_TRUE(b.told.empty());
  EXPECT_EQ(b.met("a"), Store::Inserted::duplicate);
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::committed});
  EXPECT_EQ(b.commits.unsettled(), 0u);
  auto t = b.store.begin();
  EXPECT_TRUE(b.store.remove(t, 1, "a"));
  const auto next = b.store.prepare(t);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->rows.at(0).expected, 700u);
}

TEST(LedgerCommits, AnUnavailableCommitIsToldWhy) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"1"}, nullptr), Store::Inserted::inserted);
  std::vector<std::string> told;
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a, const std::string& why) {
    EXPECT_EQ(a, Commits::Answer::unavailable);
    told.push_back(why);
  });
  b.run();
  ASSERT_EQ(b.ledger.committed.size(), 1u);
  b.ledger.committed[0](Ledger::Answer::unavailable, 0, "no majority");
  b.run();
  EXPECT_EQ(told, std::vector<std::string>{"no majority"});
}

// The wait for a commit's deadline ends with its answer. One left behind stays
// on the clock, and names the ledger's executor, until the deadline passes.
TEST(LedgerCommits, AnAnswerLeavesNoWaitForTheDeadline) {
  for (const auto answer : {Ledger::Answer::committed, Ledger::Answer::too_many_ranges, Ledger::Answer::absent, Ledger::Answer::unavailable,
                            Ledger::Answer::refused, Ledger::Answer::unknown}) {
    SCOPED_TRACE(static_cast<int>(answer));
    Bed b;
    b.insert("a", "v");
    EXPECT_TRUE(b.waits.booked(10s));
    b.decide(0, answer, 700);
    EXPECT_EQ(b.told.size(), 1u);
    EXPECT_EQ(b.waits.live(), 0u);
  }
}

// Nor does stopping, whatever a commit is waiting for: its answer, or to read
// its rows again.
TEST(LedgerCommits, StoppingLeavesNoWaitForAnAnswer) {
  Bed b;
  b.insert("a", "v");
  EXPECT_EQ(b.waits.live(), 1u);
  b.commits.stop();
  EXPECT_EQ(b.waits.live(), 0u);
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::unknown});
}

TEST(LedgerCommits, StoppingLeavesNoWaitToReadAgain) {
  Bed b;
  b.insert("a", "v");
  b.decide(0, Ledger::Answer::unknown);
  b.tell_read(0, std::nullopt);
  EXPECT_TRUE(b.waits.booked(500ms));
  b.commits.stop();
  b.run();
  EXPECT_EQ(b.waits.live(), 0u);
}

// The executor rule: the answer is posted, never given inside a call.
TEST(LedgerCommits, TheAnswerIsPostedOnceAndNeverInline) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"v"}, nullptr), Store::Inserted::inserted);
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a, const std::string&) { b.told.push_back(a); });
  EXPECT_TRUE(b.told.empty());
  b.ledger_io.run();
  b.ledger.committed.at(0)(Ledger::Answer::committed, 700, {});
  EXPECT_TRUE(b.told.empty());
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::committed});
  b.run();
  EXPECT_EQ(b.told.size(), 1u);
}

// Answered committed: another transaction meets the row, and no lock is left.
TEST(LedgerCommits, ACommittedRowIsThereAndItsLockIsGone) {
  Bed b;
  b.insert("a", "v");
  b.decide(0, Ledger::Answer::committed, 700);
  auto next = b.store.begin();
  std::string duplicate = "unset";
  EXPECT_EQ(b.store.insert(next, 1, "a", {}, Row{"w"}, &duplicate), Store::Inserted::duplicate);
  EXPECT_EQ(duplicate, "");
  EXPECT_TRUE(b.store.remove(next, 1, "a"));
  b.store.rollback(next);
}

// A table it wrote was dropped before it committed: refused, and none of its
// other writes are kept.
TEST(LedgerCommits, ACommitThatLostATableIsRefusedWhole) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"v"}, nullptr), Store::Inserted::inserted);
  ASSERT_EQ(b.store.insert(*t, 2, "b", {}, Row{"v"}, nullptr), Store::Inserted::inserted);
  b.store.drop_table(1);
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a, const std::string&) { b.told.push_back(a); });
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::table_gone});
  auto next = b.store.begin();
  EXPECT_EQ(b.store.insert(next, 2, "b", {}, Row{"w"}, nullptr), Store::Inserted::inserted);
  b.store.rollback(next);
}

TEST(LedgerCommits, ATableDroppedBeforeItRefusesItAndNothingIsSent) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"1"}, nullptr), Store::Inserted::inserted);
  b.store.drop_table(1);
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a, const std::string&) { b.told.push_back(a); });
  EXPECT_TRUE(b.told.empty());
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::table_gone});
  EXPECT_TRUE(b.ledger.commits.empty());
}

// Unknown: the client hears at once, and nobody else gets the row until it is
// read. Here it had committed.
TEST(LedgerCommits, AnUnknownCommitHoldsItsLocksUntilItsRowsAreRead) {
  Bed b;
  b.insert("a", "1", {"u"});
  b.decide(0, Ledger::Answer::unknown);
  EXPECT_EQ(b.told, Answers{Commits::Answer::unknown});
  ASSERT_EQ(b.ledger.reads.size(), 1u);
  EXPECT_EQ(b.ledger.reads[0].rows, (std::set<std::pair<TableId, std::string>>{{1, "a"}}));
  EXPECT_EQ(b.ledger.reads[0].names, (std::set<std::pair<TableId, std::string>>{{1, "u"}}));
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);

  // Not to be had: asked again after the wait, still locked.
  b.tell_read(0, std::nullopt);
  EXPECT_EQ(b.ledger.reads.size(), 1u);
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  ASSERT_TRUE(b.waits.booked(500ms));
  b.waits.run();
  ASSERT_EQ(b.ledger.reads.size(), 2u);
  EXPECT_EQ(b.commits.unsettled(), 1u);

  b.tell_read(1, Ledger::Agreed{{{1, "a", 700, Row{"1"}, {"u"}}}, {{1, "u", 700, "a"}}});
  EXPECT_EQ(b.met("a"), Store::Inserted::duplicate);
  EXPECT_EQ(b.met("b", {"u"}), Store::Inserted::duplicate);
  EXPECT_EQ(b.commits.unsettled(), 0u);
  EXPECT_EQ(b.told.size(), 1u);
}

// And here it had not.
TEST(LedgerCommits, AnUnknownCommitThatTookNoEffectIsGoneOnceRead) {
  Bed b;
  b.insert("a", "1", {"u"});
  b.decide(0, Ledger::Answer::unknown);
  b.tell_read(0, Ledger::Agreed{{{1, "a", 0, std::nullopt, {}}}, {{1, "u", 0, std::nullopt}}});
  EXPECT_EQ(b.met("a", {"u"}), Store::Inserted::inserted);
}

// A table made or dropped by a commit whose end is not known: the read asks for its
// range too, which says which, though the table has no row to read.
TEST(LedgerCommits, ATableAnUnknownCommitMadeIsThereIfItsRangeIs) {
  for (const bool made : {true, false}) {
    SCOPED_TRACE(made);
    Bed b;
    auto before = b.store.begin();
    b.store.take_snapshot(before, false);
    auto t = std::make_unique<Transaction>(b.store.begin());
    ASSERT_EQ(b.store.insert(*t, 9, "t", {}, Row{"t"}, nullptr), Store::Inserted::inserted);
    b.store.make_table(*t, 1);
    b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a, const std::string&) { b.told.push_back(a); });
    b.run();
    b.decide(0, Ledger::Answer::unknown);
    ASSERT_EQ(b.ledger.reads.size(), 1u);
    EXPECT_EQ(b.ledger.reads[0].tables, std::set<TableId>{1});
    Ledger::Agreed agreed;
    agreed.rows.push_back({9, "t", made ? 700u : 0u, made ? std::optional(Row{"t"}) : std::nullopt, {}});
    if (!made) agreed.absent = {1};
    b.tell_read(0, agreed);
    EXPECT_EQ(b.commits.unsettled(), 0u);
    // A snapshot from before a table was made may not read it.
    EXPECT_EQ(b.store.readable(before, 1), !made);
  }
}

TEST(LedgerCommits, ATableAnUnknownCommitDroppedIsGoneIfItsRangeIs) {
  for (const bool dropped : {true, false}) {
    SCOPED_TRACE(dropped);
    Bed b;
    auto rows = b.store.begin();
    ASSERT_EQ(b.store.insert(rows, 9, "t", {}, Row{"t"}, nullptr), Store::Inserted::inserted);
    ASSERT_EQ(b.store.insert(rows, 1, "a", {}, Row{"1"}, nullptr), Store::Inserted::inserted);
    ASSERT_TRUE(b.store.commit(rows));
    auto t = std::make_unique<Transaction>(b.store.begin());
    ASSERT_TRUE(b.store.remove(*t, 9, "t"));
    b.store.unmake_table(*t, 1);
    b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a, const std::string&) { b.told.push_back(a); });
    b.run();
    b.decide(0, Ledger::Answer::unknown);
    ASSERT_EQ(b.ledger.reads.size(), 1u);
    EXPECT_EQ(b.ledger.reads[0].tables, std::set<TableId>{1});
    Ledger::Agreed agreed;
    agreed.rows.push_back({9, "t", dropped ? 0u : 700u, dropped ? std::nullopt : std::optional(Row{"t"}), {}});
    if (dropped) agreed.absent = {1};
    b.tell_read(0, agreed);
    EXPECT_EQ(b.commits.unsettled(), 0u);
    EXPECT_EQ(b.store.keys(1), dropped ? 0u : 1u);
  }
}

// Refused because this node was behind: run again without the read, it would be
// refused for ever.
TEST(LedgerCommits, ARefusedCommitBringsTheStoreUpToTheLedger) {
  Bed b;
  b.insert("a", "1");
  b.decide(0, Ledger::Answer::refused);
  EXPECT_EQ(b.told, Answers{Commits::Answer::refused});
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  // Another node's row, with a name nobody here knew of, which is read too.
  const Store::AgreedRow theirs{1, "a", 800, Row{"theirs"}, {"w"}};
  b.tell_read(0, Ledger::Agreed{{theirs}, {}});
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  ASSERT_EQ(b.ledger.reads.size(), 2u);
  EXPECT_EQ(b.ledger.reads[1].names, (std::set<std::pair<TableId, std::string>>{{1, "w"}}));
  b.tell_read(1, Ledger::Agreed{{theirs}, {{1, "w", 800, "a"}}});
  EXPECT_EQ(b.met("a"), Store::Inserted::duplicate);
  EXPECT_EQ(b.met("b", {"w"}), Store::Inserted::duplicate);
}

TEST(LedgerCommits, ACommitOfTooManyRangesIsRolledBackAtOnce) {
  Bed b;
  b.insert("a", "1");
  b.decide(0, Ledger::Answer::too_many_ranges);
  EXPECT_EQ(b.told, Answers{Commits::Answer::too_many_ranges});
  EXPECT_TRUE(b.ledger.reads.empty());
  EXPECT_EQ(b.met("a"), Store::Inserted::inserted);
}

// No majority may be there to read its rows from, and nobody else changed them.
TEST(LedgerCommits, ACommitTheClusterCouldNotTakeIsRolledBackAtOnce) {
  Bed b;
  b.insert("a", "1");
  b.decide(0, Ledger::Answer::unavailable);
  EXPECT_EQ(b.told, Answers{Commits::Answer::unavailable});
  EXPECT_TRUE(b.ledger.reads.empty());
  EXPECT_EQ(b.commits.unsettled(), 0u);
  EXPECT_EQ(b.met("a"), Store::Inserted::inserted);
}

// Dropped on another node: there is nothing of it to read or to bring up to date.
TEST(LedgerCommits, ACommitToATableThatIsGoneIsRolledBackAtOnce) {
  Bed b;
  b.insert("a", "1");
  b.decide(0, Ledger::Answer::absent);
  EXPECT_EQ(b.told, Answers{Commits::Answer::table_gone});
  EXPECT_TRUE(b.ledger.reads.empty());
  EXPECT_EQ(b.commits.unsettled(), 0u);
  EXPECT_EQ(b.met("a"), Store::Inserted::inserted);
}

// The client is answered at the deadline; the commit goes on, and an answer
// that comes later is the store's to know and not the client's.
TEST(LedgerCommits, AClientIsAnsweredByTheDeadlineAndOnlyOnce) {
  Bed b;
  b.insert("a", "1");
  EXPECT_EQ(b.waits.delays(), std::vector<std::chrono::milliseconds>{10s});
  b.waits.run();
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::unknown});
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  b.decide(0, Ledger::Answer::committed, 700);
  EXPECT_EQ(b.told.size(), 1u);
  EXPECT_EQ(b.met("a"), Store::Inserted::duplicate);
}

// A commit may be settled long after its client is answered, whose io context
// may be gone by then.
TEST(LedgerCommits, NothingOfTheClientsIsKeptOnceItIsAnswered) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"1"}, nullptr), Store::Inserted::inserted);
  // Its context has work for as long as anybody holds it.
  b.commits.commit(std::move(t), boost::asio::require(b.client_io.get_executor(), boost::asio::execution::outstanding_work.tracked),
                   [&](Commits::Answer a, const std::string&) { b.told.push_back(a); });
  b.ledger_io.run();
  b.client_io.poll();
  EXPECT_FALSE(b.client_io.stopped());
  b.ledger.committed.at(0)(Ledger::Answer::committed, 700, {});
  b.client_io.poll();
  EXPECT_EQ(b.told, Answers{Commits::Answer::committed});
  EXPECT_TRUE(b.client_io.stopped());
  // What is left of its waits, if any, tells it nothing more.
  b.waits.run();
  EXPECT_EQ(b.told.size(), 1u);
}

TEST(LedgerCommits, StoppingAnswersThoseWaitingAndSendsNothingMore) {
  Bed b;
  b.insert("a", "1");
  b.commits.stop();
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::unknown});
  b.decide(0, Ledger::Answer::unknown);
  EXPECT_TRUE(b.ledger.reads.empty());
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  // Never sent, so it is known not to have happened.
  b.insert("b", "2");
  EXPECT_EQ(b.told.back(), Commits::Answer::refused);
  EXPECT_EQ(b.ledger.commits.size(), 1u);
  EXPECT_EQ(b.met("b"), Store::Inserted::inserted);
}

}  // namespace
}  // namespace kvasir::txn
