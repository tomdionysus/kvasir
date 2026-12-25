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

#include "dannan/contract/time_wait.h"
#include "dannan/test/fixtures/stepped_time.h"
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
    commits.commit(std::move(t), client_io.get_executor(), [this](Commits::Answer a) { told.push_back(a); });
    run();
  }
  void decide(size_t which, Ledger::Answer answer, uint64_t stamp = 0) {
    ledger.committed.at(which)(answer, stamp);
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
  std::vector<std::pair<std::chrono::milliseconds, std::function<void()>>> waits;
  LedgerCommits commits{
      store, ledger, ledger_io.get_executor(), {.deadline = 10s, .retry = 500ms}, [this](std::chrono::milliseconds after, std::function<void()> then) {
        waits.emplace_back(after, std::move(then));
      }};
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
  b.ledger.committed.at(0)(Ledger::Answer::committed, 700);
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

// The wait for a commit's deadline ends with its answer. One left behind stays
// on the clock, and names the ledger's executor, until the deadline passes.
TEST(LedgerCommits, AnAnswerLeavesNoWaitForTheDeadline) {
  for (const auto answer : {Ledger::Answer::committed, Ledger::Answer::too_many_ranges, Ledger::Answer::refused, Ledger::Answer::unknown}) {
    SCOPED_TRACE(static_cast<int>(answer));
    Bed b;
    dannan::test::SteppedTime time;
    LedgerCommits commits(b.store, b.ledger, b.ledger_io.get_executor(), {.deadline = 10s, .retry = 500ms},
                          [&](std::chrono::milliseconds after, std::function<void()> then) {
                            dannan::contract::TimeWait::start(b.ledger_io.get_executor(), time, time.now() + after, std::move(then));
                          });
    auto t = std::make_unique<Transaction>(b.store.begin());
    ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"v"}, nullptr), Store::Inserted::inserted);
    commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a) { b.told.push_back(a); });
    b.run();
    EXPECT_EQ(time.watchers(), 1u);
    b.decide(0, answer, 700);
    EXPECT_EQ(b.told.size(), 1u);
    EXPECT_EQ(time.watchers(), 0u);
    // One that is left passes while its io context is there.
    time.advance(10s);
    b.run();
  }
}

// Nor does stopping: a commit waiting to read its rows again lets that wait go.
TEST(LedgerCommits, StoppingLeavesNoWaitToReadAgain) {
  Bed b;
  dannan::test::SteppedTime time;
  LedgerCommits commits(b.store, b.ledger, b.ledger_io.get_executor(), {.deadline = 10s, .retry = 500ms},
                        [&](std::chrono::milliseconds after, std::function<void()> then) {
                          dannan::contract::TimeWait::start(b.ledger_io.get_executor(), time, time.now() + after, std::move(then));
                        });
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"v"}, nullptr), Store::Inserted::inserted);
  commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a) { b.told.push_back(a); });
  b.run();
  b.decide(0, Ledger::Answer::unknown);
  b.tell_read(0, std::nullopt);
  EXPECT_GE(time.watchers(), 1u);
  commits.stop();
  b.run();
  EXPECT_EQ(time.watchers(), 0u);
  // One that is left passes while its io context is there.
  time.advance(10s);
  b.run();
}

// The executor rule: the answer is posted, never given inside a call.
TEST(LedgerCommits, TheAnswerIsPostedOnceAndNeverInline) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"v"}, nullptr), Store::Inserted::inserted);
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a) { b.told.push_back(a); });
  EXPECT_TRUE(b.told.empty());
  b.ledger_io.run();
  b.ledger.committed.at(0)(Ledger::Answer::committed, 700);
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
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a) { b.told.push_back(a); });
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
  b.commits.commit(std::move(t), b.client_io.get_executor(), [&](Commits::Answer a) { b.told.push_back(a); });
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
  EXPECT_EQ(b.ledger.reads[0].rows, (std::set<std::pair<uint64_t, std::string>>{{1, "a"}}));
  EXPECT_EQ(b.ledger.reads[0].names, (std::set<std::pair<uint64_t, std::string>>{{1, "u"}}));
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);

  // Not to be had: asked again after the wait, still locked.
  b.tell_read(0, std::nullopt);
  EXPECT_EQ(b.ledger.reads.size(), 1u);
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  ASSERT_EQ(b.waits.back().first, 500ms);
  b.waits.back().second();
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
  EXPECT_EQ(b.ledger.reads[1].names, (std::set<std::pair<uint64_t, std::string>>{{1, "w"}}));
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

// The client is answered at the deadline; the commit goes on, and an answer
// that comes later is the store's to know and not the client's.
TEST(LedgerCommits, AClientIsAnsweredByTheDeadlineAndOnlyOnce) {
  Bed b;
  b.insert("a", "1");
  ASSERT_EQ(b.waits.size(), 1u);
  EXPECT_EQ(b.waits[0].first, 10s);
  b.waits[0].second();
  b.run();
  EXPECT_EQ(b.told, Answers{Commits::Answer::unknown});
  EXPECT_EQ(b.met("a"), Store::Inserted::locked);
  b.decide(0, Ledger::Answer::committed, 700);
  EXPECT_EQ(b.told.size(), 1u);
  EXPECT_EQ(b.met("a"), Store::Inserted::duplicate);
}

// The deadline's wait goes on for its ten seconds; the client's io context may be
// gone by then.
TEST(LedgerCommits, NothingOfTheClientsIsKeptOnceItIsAnswered) {
  Bed b;
  auto t = std::make_unique<Transaction>(b.store.begin());
  ASSERT_EQ(b.store.insert(*t, 1, "a", {}, Row{"1"}, nullptr), Store::Inserted::inserted);
  // Its context has work for as long as anybody holds it.
  b.commits.commit(std::move(t), boost::asio::require(b.client_io.get_executor(), boost::asio::execution::outstanding_work.tracked),
                   [&](Commits::Answer a) { b.told.push_back(a); });
  b.ledger_io.run();
  b.client_io.poll();
  EXPECT_FALSE(b.client_io.stopped());
  b.ledger.committed.at(0)(Ledger::Answer::committed, 700);
  b.client_io.poll();
  EXPECT_EQ(b.told, Answers{Commits::Answer::committed});
  EXPECT_TRUE(b.client_io.stopped());
  ASSERT_EQ(b.waits.size(), 1u);
  b.waits[0].second();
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
