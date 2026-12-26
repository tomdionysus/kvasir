//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dannan/test/fixtures/hand_schedule.h"
#include "kvasir/txn/ledger_tables.h"

namespace kvasir::txn {
namespace {

using namespace std::chrono_literals;
using Told = std::vector<std::pair<Tables::Answer, std::string>>;

// Answers when the test says, with what the test says.
struct FakeLedger final : Ledger {
  void commit(Store::Prepared, Committed) override { ADD_FAILURE() << "reading a table committed"; }
  void read(Keys, Read) override { ADD_FAILURE() << "a table is read whole"; }
  void read_table(TableId table, Read done) override {
    asked.push_back(table);
    answers.push_back(std::move(done));
  }
  void read_table_held(TableId, Read) override { ADD_FAILURE() << "a table's rows were read without a majority"; }

  void draw(TableId table, const Store::Draw& draw, std::function<void(std::optional<Drawn>)> done) override {
    draws.emplace_back(table, draw);
    drawn.push_back(std::move(done));
  }

  std::vector<TableId> asked;
  std::vector<Read> answers;
  std::vector<std::pair<TableId, Store::Draw>> draws;
  std::vector<std::function<void(std::optional<Drawn>)>> drawn;
};

Ledger::Agreed holding(TableId table, const std::string& key) {
  Ledger::Agreed agreed;
  agreed.rows.push_back({table, key, 7, Row{"v"}, {}});
  agreed.counters.push_back({table, 41, 5});
  return agreed;
}

Ledger::Agreed absent(TableId table) {
  Ledger::Agreed agreed;
  agreed.absent.push_back(table);
  return agreed;
}

struct Bed {
  void run() {
    ledger_io.restart();
    ledger_io.run();
    client_io.restart();
    client_io.run();
  }
  void ask(TableId table) {
    tables.read(table, client_io.get_executor(), [this](Tables::Answer answer, const std::string& why) { told.emplace_back(answer, why); });
    run();
  }
  void answer(size_t which, std::optional<Ledger::Agreed> agreed) {
    ledger.answers.at(which)(std::move(agreed));
    run();
  }

  // Table 3 is held and one of its values is wanted, which nobody has drawn.
  void want() {
    store.draw_values();
    EXPECT_THROW(store.reserve_auto(3, 1, 1), TableUnread);
  }
  void answer_draw(size_t which, std::optional<Ledger::Drawn> drawn) {
    ledger.drawn.at(which)(std::move(drawn));
    run();
  }

  // Waits left on the clock.
  size_t live() const { return deadlines.live() + pauses.live(); }

  Store store;
  FakeLedger ledger;
  boost::asio::io_context ledger_io;
  boost::asio::io_context client_io;
  dannan::test::HandSchedule deadlines, pauses;
  LedgerTables tables{store,
                      ledger,
                      [this](TableId table, uint64_t marking, Ledger::Agreed agreed) {
                        opened.emplace_back(table, marking);
                        if (damaged) return Opened{Opened::How::damaged, "not a table"};
                        const bool done = store.open_table(table, marking, std::move(agreed.rows), std::move(agreed.names), agreed.counters);
                        return Opened{done ? Opened::How::opened : Opened::How::not_so_marked, {}};
                      },
                      ledger_io.get_executor(),
                      {.at_once = 2, .deadline = 10s, .pause = 500ms},
                      [this](std::chrono::milliseconds after, std::function<void()> task) {
                        EXPECT_TRUE(after == 10s || after == 500ms);
                        return (after == 10s ? deadlines : pauses).schedule()(after, std::move(task));
                      }};
  Told told;
  // What was opened, and under which marking.
  std::vector<std::pair<TableId, uint64_t>> opened;
  bool damaged = false;
};

TEST(LedgerTables, ATableIsReadWithItsRowsAndCounters) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  ASSERT_EQ(b.ledger.asked, std::vector<TableId>{3});
  EXPECT_TRUE(b.told.empty());
  b.ledger.answers[0](holding(3, "k"));
  // In the store before the client hears of it, which is never inline.
  EXPECT_TRUE(b.told.empty());
  ASSERT_TRUE(b.store.latest(3, "k"));
  EXPECT_EQ(b.store.latest(3, "k")->row, Row{std::string("v")});
  EXPECT_EQ(b.store.next_auto(3, 1), 41u);
  EXPECT_EQ(b.store.next_row_id(3), 5u);
  b.run();
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
  EXPECT_EQ(b.live(), 0u);
}

// Read meanwhile, or dropped: the statement runs again and finds out which.
TEST(LedgerTables, ATableNotMarkedIsAnsweredWithoutARead) {
  Bed b;
  b.ask(3);
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
  EXPECT_TRUE(b.ledger.asked.empty());
  EXPECT_EQ(b.live(), 0u);
}

TEST(LedgerTables, WhoeverAsksForOneTableSharesOneRead) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  b.ask(3);
  EXPECT_EQ(b.ledger.asked, std::vector<TableId>{3});
  b.answer(0, holding(3, "k"));
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}, {Tables::Answer::read, ""}}));
  EXPECT_EQ(b.live(), 0u);
}

TEST(LedgerTables, ATableNotToBeHadYetIsAskedForAgain) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  b.answer(0, std::nullopt);
  EXPECT_EQ(b.pauses.live(), 1u);
  EXPECT_EQ(b.ledger.asked.size(), 1u);
  EXPECT_TRUE(b.told.empty());
  EXPECT_TRUE(b.pauses.run_one());
  b.run();
  ASSERT_EQ(b.ledger.asked.size(), 2u);
  b.answer(1, holding(3, "k"));
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
  EXPECT_EQ(b.live(), 0u);
}

// The catalog names it and nothing holds it. It stays unread: never an empty
// table, and asked after anew by the next who needs it.
TEST(LedgerTables, ATableThatIsNotThereIsLost) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  b.answer(0, absent(3));
  EXPECT_EQ(b.told, (Told{{Tables::Answer::lost, ""}}));
  EXPECT_TRUE(b.store.is_unread(3));
  EXPECT_EQ(b.live(), 0u);
  b.ask(3);
  EXPECT_EQ(b.ledger.asked.size(), 2u);
}

// Under the marking it was asked for, not the one it stands under when the answer
// comes; and one that is not there is not opened.
TEST(LedgerTables, ATableIsOpenedUnderTheMarkingItWasAskedFor) {
  Bed b;
  b.store.mark_unread(3);
  const auto before = b.store.marking(3).value_or(0);
  b.ask(3);
  b.store.forget_table(3);
  const auto after = b.store.marking(3).value_or(0);
  b.answer(0, holding(3, "before"));
  b.answer(1, holding(3, "after"));
  EXPECT_EQ(b.opened, (std::vector<std::pair<TableId, uint64_t>>{{3, before}, {3, after}}));
  b.store.mark_unread(4);
  b.ask(4);
  b.answer(2, absent(4));
  EXPECT_EQ(b.opened.size(), 2u);
}

// Asking again would bring the same. Whoever asks next has it read anew.
TEST(LedgerTables, ATableThatIsDamagedIsLostAndSaysWhy) {
  Bed b;
  b.store.mark_unread(3);
  b.damaged = true;
  b.ask(3);
  b.answer(0, holding(3, "k"));
  EXPECT_EQ(b.told, (Told{{Tables::Answer::lost, "not a table"}}));
  EXPECT_EQ(b.ledger.asked.size(), 1u);
  EXPECT_TRUE(b.store.is_unread(3));
  b.damaged = false;
  b.ask(3);
  ASSERT_EQ(b.ledger.asked.size(), 2u);
  b.answer(1, holding(3, "k"));
  EXPECT_FALSE(b.store.is_unread(3));
}

// Dropped while its read was out, it is gone and not lost.
TEST(LedgerTables, ATableDroppedWhileItIsReadDoesNotComeBack) {
  for (const bool found : {true, false}) {
    SCOPED_TRACE(found);
    Bed b;
    b.store.mark_unread(3);
    b.ask(3);
    b.store.drop_table(3);
    b.answer(0, found ? holding(3, "k") : absent(3));
    EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
    EXPECT_EQ(b.store.keys(3), 0u);
  }
}

// Its set was re-formed while its read was out: what comes back is from before,
// be it rows or their absence, and says nothing of what the cluster holds now.
TEST(LedgerTables, ATableForgottenWhileItIsReadIsReadAgain) {
  for (const bool found : {true, false}) {
    SCOPED_TRACE(found);
    Bed b;
    b.store.mark_unread(3);
    b.ask(3);
    b.store.forget_table(3);
    b.answer(0, found ? holding(3, "before") : absent(3));
    EXPECT_TRUE(b.told.empty());
    EXPECT_TRUE(b.store.is_unread(3));
    // At once: nothing failed.
    EXPECT_EQ(b.pauses.live(), 0u);
    ASSERT_EQ(b.ledger.asked, (std::vector<TableId>{3, 3}));
    b.answer(1, holding(3, "after"));
    EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
    EXPECT_EQ(b.store.latest_keys(3, ""), std::vector<std::string>{"after"});
    EXPECT_EQ(b.live(), 0u);
  }
}

TEST(LedgerTables, ATableForgottenWithNobodyWaitingIsNotReadAgain) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  EXPECT_TRUE(b.deadlines.run_one());
  b.run();
  b.store.forget_table(3);
  b.answer(0, holding(3, "before"));
  EXPECT_TRUE(b.store.is_unread(3));
  EXPECT_EQ(b.ledger.asked.size(), 1u);
  EXPECT_EQ(b.live(), 0u);
}

// Each is kept as long as it has itself waited, and no longer.
TEST(LedgerTables, OneWhoWaitedTooLongIsToldAndTheOthersWaitOn) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  b.ask(3);
  EXPECT_TRUE(b.deadlines.run_one());
  b.run();
  ASSERT_EQ(b.told.size(), 1u);
  EXPECT_EQ(b.told[0].first, Tables::Answer::unavailable);
  EXPECT_FALSE(b.told[0].second.empty());
  b.answer(0, holding(3, "k"));
  ASSERT_EQ(b.told.size(), 2u);
  EXPECT_EQ(b.told[1].first, Tables::Answer::read);
  EXPECT_EQ(b.live(), 0u);
}

// Nobody waits for it now: it is not asked for again, and what a read still out
// brings is kept.
TEST(LedgerTables, WithNobodyWaitingNothingIsAskedAgain) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  EXPECT_TRUE(b.deadlines.run_one());
  b.run();
  b.answer(0, std::nullopt);
  EXPECT_EQ(b.live(), 0u);
  EXPECT_EQ(b.ledger.asked.size(), 1u);
  b.ask(3);
  ASSERT_EQ(b.ledger.asked.size(), 2u);
  EXPECT_TRUE(b.deadlines.run_one());
  b.run();
  b.answer(1, holding(3, "k"));
  EXPECT_FALSE(b.store.is_unread(3));
}

// The last to wait gave up in the pause: the pause goes too.
TEST(LedgerTables, APauseNobodyWaitsForIsTakenBack) {
  Bed b;
  b.store.mark_unread(3);
  b.ask(3);
  b.answer(0, std::nullopt);
  EXPECT_EQ(b.live(), 2u);
  EXPECT_TRUE(b.deadlines.run_one());
  b.run();
  EXPECT_EQ(b.told.size(), 1u);
  EXPECT_EQ(b.live(), 0u);
}

// One that is slow or lost holds up only its own.
TEST(LedgerTables, SoManyAreReadAtOnceAndNoMore) {
  Bed b;
  for (uint64_t table = 1; table <= 4; ++table) b.store.mark_unread(table);
  for (uint64_t table = 1; table <= 4; ++table) b.ask(table);
  EXPECT_EQ(b.ledger.asked, (std::vector<TableId>{1, 2}));
  b.answer(1, holding(2, "k"));
  EXPECT_EQ(b.ledger.asked, (std::vector<TableId>{1, 2, 3}));
  // A pause holds no place.
  b.answer(0, std::nullopt);
  EXPECT_EQ(b.ledger.asked, (std::vector<TableId>{1, 2, 3, 4}));
  b.answer(2, absent(3));
  b.answer(3, holding(4, "k"));
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}, {Tables::Answer::lost, ""}, {Tables::Answer::read, ""}}));
}

// Those who are short of one table's values at once share what one change draws.
TEST(LedgerTables, ValuesWantedAreDrawnOnceForAllWhoAsk) {
  Bed b;
  b.want();
  b.ask(3);
  b.ask(3);
  ASSERT_EQ(b.ledger.draws.size(), 1u);
  EXPECT_TRUE(b.ledger.asked.empty());
  EXPECT_EQ(b.ledger.draws[0].first, TableId(3));
  EXPECT_EQ(b.ledger.draws[0].second.at_least.next_auto, 1u);
  EXPECT_EQ(b.ledger.draws[0].second.autos, 9u);
  EXPECT_TRUE(b.told.empty());
  b.answer_draw(0, Ledger::Drawn{Store::Counters{3, 100, 1}});
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}, {Tables::Answer::read, ""}}));
  EXPECT_EQ(b.store.reserve_auto(3, 1, 1), 100u);
  EXPECT_EQ(b.live(), 0u);
}

TEST(LedgerTables, ValuesNotToBeHadYetAreAskedForAgain) {
  Bed b;
  b.want();
  b.ask(3);
  ASSERT_EQ(b.ledger.draws.size(), 1u);
  b.answer_draw(0, std::nullopt);
  EXPECT_TRUE(b.told.empty());
  EXPECT_TRUE(b.pauses.run_one());
  b.run();
  ASSERT_EQ(b.ledger.draws.size(), 2u);
  b.answer_draw(1, Ledger::Drawn{Store::Counters{3, 1, 1}});
  EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
  EXPECT_EQ(b.live(), 0u);
}

TEST(LedgerTables, ATableWhoseValuesAreNotThereIsLost) {
  Bed b;
  b.want();
  b.ask(3);
  ASSERT_EQ(b.ledger.draws.size(), 1u);
  b.answer_draw(0, Ledger::Drawn{});
  EXPECT_EQ(b.told, (Told{{Tables::Answer::lost, ""}}));
  EXPECT_EQ(b.live(), 0u);
}

// Forgotten or dropped meanwhile: the statement runs again and finds out which, and what
// was drawn is nobody's.
TEST(LedgerTables, ValuesDrawnOfATableGoneMeanwhileAreGivenToNobody) {
  for (const bool dropped : {true, false}) {
    SCOPED_TRACE(dropped);
    Bed b;
    b.want();
    b.ask(3);
    ASSERT_EQ(b.ledger.draws.size(), 1u);
    dropped ? b.store.drop_table(3) : b.store.forget_table(3);
    b.answer_draw(0, Ledger::Drawn{Store::Counters{3, 100, 1}});
    EXPECT_EQ(b.told, (Told{{Tables::Answer::read, ""}}));
    EXPECT_EQ(b.store.is_unread(3), !dropped);
    EXPECT_EQ(b.live(), 0u);
  }
}

// Stopped with a read out, a pause booked and one waiting its turn: all are
// told, nothing is left on the clock, and an answer that comes later is dropped.
TEST(LedgerTables, StoppingTellsAllWhoWaitAndLeavesNothingBehind) {
  Bed b;
  for (uint64_t table = 1; table <= 4; ++table) b.store.mark_unread(table);
  b.ask(1);
  b.answer(0, std::nullopt);
  for (uint64_t table = 2; table <= 4; ++table) b.ask(table);
  EXPECT_EQ(b.ledger.asked, (std::vector<TableId>{1, 2, 3}));
  b.tables.stop();
  b.run();
  ASSERT_EQ(b.told.size(), 4u);
  for (const auto& [answer, why] : b.told) {
    EXPECT_EQ(answer, Tables::Answer::unavailable);
    EXPECT_FALSE(why.empty());
  }
  EXPECT_EQ(b.live(), 0u);
  b.answer(1, holding(2, "k"));
  EXPECT_TRUE(b.store.is_unread(2));
  EXPECT_EQ(b.ledger.asked.size(), 3u);
  b.ask(4);
  ASSERT_EQ(b.told.size(), 5u);
  EXPECT_EQ(b.told[4].first, Tables::Answer::unavailable);
  EXPECT_EQ(b.live(), 0u);
}

}  // namespace
}  // namespace kvasir::txn
