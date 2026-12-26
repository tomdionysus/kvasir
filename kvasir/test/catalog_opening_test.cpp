//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dannan/test/fixtures/hand_schedule.h"
#include "kvasir/catalog/catalog_codec.h"
#include "kvasir/catalog/opening.h"
#include "kvasir/test/counting_ids.h"

// Opening over a ledger that holds what each test gives it.
namespace kvasir::catalog {
namespace {

using Refused = std::optional<std::string>;

struct Bed : txn::Ledger {
  // Opening makes the catalog where there is none, and writes nothing else.
  void commit(txn::Store::Prepared writes, Committed done) override {
    EXPECT_EQ(writes.tables, (std::vector<txn::Store::TableWrite>{{catalog_table, true}}));
    EXPECT_TRUE(writes.rows.empty() && writes.names.empty() && writes.counters.empty());
    EXPECT_FALSE(tables.contains(catalog_table));
    ++births;
    posted.push_back([this, done = std::move(done)] {
      if (birth) birth();
      done(born, born == Answer::committed ? 7 : 0, {});
    });
  }
  void read(Keys, Read) override { FAIL() << "opening reads whole tables"; }
  void read_table(txn::TableId table, Read done) override {
    asked.push_back(table);
    most = std::max(most, ++under_way);
    posted.push_back([this, table, done = std::move(done)] {
      --under_way;
      auto& failing = fails[table];
      if (failing > 0) {
        --failing;
        return done(std::nullopt);
      }
      const auto held = tables.find(table);
      if (held == tables.end()) {
        Agreed none;
        none.absent.push_back(table);
        return done(std::move(none));
      }
      done(held->second);
    });
  }

  void draw(txn::TableId, const txn::Store::Draw&, std::function<void(std::optional<Drawn>)>) override { ADD_FAILURE() << "values were drawn"; }

  void read_table_held(txn::TableId table, Read done) override {
    EXPECT_EQ(table, txn::TableId(catalog_table));
    ++asked_held;
    ++under_way;
    posted.push_back([this, done = std::move(done)] {
      --under_way;
      if (while_held) while_held();
      done(here);
    });
  }

  void define(const std::string& database, const std::string& name, uint64_t id) {
    Table table;
    table.id = id;
    table.name = name;
    table.columns.push_back({});
    table.columns[0].name = "a";
    row(catalog_table, database_key(database), encode_database({database, "utf8mb4", "utf8mb4_bin"}));
    row(catalog_table, table_key({database, name}), encode_table(table));
    tables[id];
  }
  void row(txn::TableId table, const std::string& key, const std::string& value) {
    auto& rows = tables[table].rows;
    std::erase_if(rows, [&](const auto& held) { return held.key == key; });
    rows.push_back({table, key, 7, txn::Row{value}, {}});
  }

  // Every read asked for is answered.
  void run() {
    while (!posted.empty()) {
      const auto next = std::move(posted.front());
      posted.pop_front();
      next();
    }
  }
  Opening::Cluster cluster() {
    return {[this] { return waiting; },
            [this] { return lost; },
            [this](const std::string& why) { waits.push_back(why); },
            [this] { return cut_off; },
            [this](const std::string& why) { old.push_back(why); },
            [this](std::function<void(Refused)> held) {
              ++holds;
              posted.push_back([this, held = std::move(held)] {
                if (while_holding) while_holding();
                held(unheld);
              });
            }};
  }
  Refused open(Opening::Settings settings = {}) {
    Opening opening(*this, store, settings, pauses.schedule(), cluster());
    size_t told = 0;
    Refused refused;
    opening.open([&](Refused why) {
      ++told;
      refused = std::move(why);
      EXPECT_EQ(under_way, 0U);
    });
    EXPECT_EQ(told, 0U) << "told inline";
    do run();
    while (pauses.run() > 0);
    EXPECT_EQ(told, 1U);
    return refused;
  }

  txn::Store store;
  Catalog catalog{store, test::counting_ids()};
  // Those that are there, and what each holds.
  std::map<txn::TableId, Agreed> tables;
  // What making the catalog does, and is answered.
  std::function<void()> birth = [this] { tables[catalog_table]; };
  Answer born = Answer::committed;
  size_t births = 0;
  std::map<txn::TableId, size_t> fails;
  std::vector<txn::TableId> asked;
  std::deque<std::function<void()>> posted;
  size_t under_way = 0, most = 0;
  // What the cluster answers, and what was told of it.
  std::optional<std::string> waiting, lost;
  std::vector<std::string> waits;
  std::optional<std::string> cut_off;
  // The catalog as this node holds it, or none when that is not to be had; and what
  // happens while it is read.
  std::optional<Agreed> here;
  std::function<void()> while_held;
  size_t asked_held = 0;
  // Each time it was opened on that one.
  std::vector<std::string> old;
  // Why the members' seats are not held, or nothing; and what happens meanwhile.
  Refused unheld;
  std::function<void()> while_holding;
  size_t holds = 0;
  dannan::test::HandSchedule pauses;
};

// The rest is read when a statement first needs it.
TEST(CatalogOpening, TheCatalogAloneIsReadAndWhatItNamesIsMarkedUnread) {
  Bed b;
  b.define("d", "t", 3);
  b.define("e", "u", 9);
  b.row(3, "k", "v");
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.catalog.table({"d", "t"})->id, 3U);
  EXPECT_EQ(b.catalog.table({"e", "u"})->id, 9U);
  EXPECT_TRUE(b.store.is_unread(3));
  EXPECT_TRUE(b.store.is_unread(9));
  EXPECT_FALSE(b.store.is_unread(catalog_table));
  EXPECT_EQ(b.asked, (std::vector<txn::TableId>{catalog_table}));
}

TEST(CatalogOpening, AnEmptyCatalogOpensWithNothing) {
  Bed b;
  b.tables[catalog_table];
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_TRUE(b.catalog.database_names().empty());
  EXPECT_EQ(b.births, 0U);
}

// The first node of a cluster finds no catalog, makes it, and opens with what is
// then there: nothing, or what a node that made it first has put in it.
TEST(CatalogOpening, ACatalogNotThereIsMade) {
  Bed b;
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.births, 1U);
  EXPECT_EQ(b.asked, (std::vector<txn::TableId>{catalog_table, catalog_table}));

  Bed second;
  second.birth = [&second] { second.define("d", "t", 3); };
  second.born = txn::Ledger::Answer::refused;
  EXPECT_EQ(second.open(), std::nullopt);
  EXPECT_TRUE(second.catalog.table({"d", "t"}));

  // Made, and the answer lost.
  Bed unheard;
  unheard.born = txn::Ledger::Answer::unknown;
  EXPECT_EQ(unheard.open(), std::nullopt);
  EXPECT_EQ(unheard.births, 1U);
}

TEST(CatalogOpening, ACatalogThatCannotBeMadeRefusesTheOpening) {
  Bed b;
  b.birth = nullptr;
  b.born = txn::Ledger::Answer::unavailable;
  EXPECT_EQ(b.open({.tries = 3}), "cannot read the catalog: tried 3 times");
}

// Until there is a catalog there is no table, so none was ever without the hold: not
// even where the founding node went between the two.
TEST(CatalogOpening, TheSeatsAreHeldBeforeTheCatalogIsMade) {
  Bed b;
  b.while_holding = [&b] { EXPECT_EQ(b.births, 0U); };
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.holds, 1U);
  EXPECT_EQ(b.births, 1U);
}

// An operator may have ended it.
TEST(CatalogOpening, ACatalogThatIsThereHasNoHoldPlacedAgain) {
  Bed b;
  b.define("d", "t", 3);
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.holds, 0U);
}

TEST(CatalogOpening, WhileTheSeatsAreNotHeldNoCatalogIsMade) {
  Bed b;
  b.unheld = "no answer in time";
  EXPECT_EQ(b.open({.tries = 3}), "cannot read the catalog: tried 3 times");
  EXPECT_EQ(b.births, 0U);
  EXPECT_EQ(b.holds, 2U);
  EXPECT_EQ(b.waits, std::vector<std::string>{"the members' seats are not held: no answer in time"});
}

TEST(CatalogOpening, AHoldRefusedForAClusterNotThereYetIsAskedForWhenItIs) {
  Bed b;
  b.unheld = "not a member";
  b.while_holding = [&b] { b.waiting = "joining"; };
  Opening opening(b, b.store, {.tries = 2}, b.pauses.schedule(), b.cluster());
  size_t told = 0;
  Refused refused;
  opening.open([&](Refused why) {
    ++told;
    refused = std::move(why);
  });
  b.run();
  EXPECT_EQ(told, 0U);
  EXPECT_EQ(b.pauses.ever(), 0U);
  EXPECT_EQ(b.births, 0U);
  EXPECT_EQ(b.waits, std::vector<std::string>{"joining"});
  b.unheld = std::nullopt;
  b.while_holding = nullptr;
  b.waiting = std::nullopt;
  opening.wake();
  b.run();
  EXPECT_EQ(told, 1U);
  EXPECT_EQ(refused, std::nullopt);
  EXPECT_EQ(b.holds, 2U);
  EXPECT_EQ(b.births, 1U);
}

// Its set was formed again after the read that found none: that read is worth nothing.
TEST(CatalogOpening, ACatalogForgottenAsTheSeatsAreHeldIsReadBeforeItIsMade) {
  Bed b;
  b.while_holding = [&b] {
    b.store.forget_table(catalog_table);
    b.lost = "two of three seats lost";
  };
  EXPECT_EQ(b.open(), "the catalog is lost: two of three seats lost");
  EXPECT_EQ(b.births, 0U);
  EXPECT_EQ(b.asked.size(), 2U);
  EXPECT_EQ(b.pauses.ever(), 0U);
}

TEST(CatalogOpening, OneStoppedAsTheSeatsAreHeldMakesNoCatalog) {
  Bed b;
  Opening opening(b, b.store, {}, b.pauses.schedule(), b.cluster());
  size_t told = 0;
  opening.open([&](Refused) { ++told; });
  b.while_holding = [&opening] { opening.stop(); };
  b.run();
  EXPECT_EQ(b.holds, 1U);
  EXPECT_EQ(b.births, 0U);
  EXPECT_EQ(told, 0U);
}

// Made again it would be an empty one, over tables whose commits were answered.
TEST(CatalogOpening, ACatalogThatMayHaveBeenLostIsNotMade) {
  Bed b;
  b.lost = "two of three seats lost";
  EXPECT_EQ(b.open(), "the catalog is lost: two of three seats lost");
  EXPECT_EQ(b.births, 0U);
  EXPECT_EQ(b.asked.size(), 1U);
  EXPECT_TRUE(b.store.is_unread(catalog_table));
}

// Its set lost something, and the catalog is there.
TEST(CatalogOpening, ACatalogFoundInASetThatLostSomethingIsOpened) {
  Bed b;
  b.define("d", "t", 3);
  b.lost = "two of three seats lost";
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_TRUE(b.catalog.table({"d", "t"}));
}

// Neither a failed read, nor one that finds nothing, nor a making that was not
// taken says anything of a cluster that is not there yet. No try is used up and no
// clock runs: it goes on when it is told to.
TEST(CatalogOpening, AClusterNotThereYetIsWaitedFor) {
  for (const std::string how : {"unread", "absent", "unmade"}) {
    SCOPED_TRACE(how);
    Bed b;
    if (how == "unread") b.fails[catalog_table] = 1;
    if (how == "unmade") {
      b.born = txn::Ledger::Answer::unavailable;
      b.birth = [&b] { b.waiting = "not founded"; };
    } else {
      b.waiting = "not founded";
    }
    Opening opening(b, b.store, {.tries = 2}, b.pauses.schedule(), b.cluster());
    size_t told = 0;
    Refused refused;
    opening.open([&](Refused why) {
      ++told;
      refused = std::move(why);
    });
    b.run();
    EXPECT_EQ(told, 0U);
    EXPECT_EQ(b.pauses.ever(), 0U);
    EXPECT_EQ(b.asked.size(), 1U);
    EXPECT_EQ(b.births, how == "unmade" ? 1U : 0U);
    EXPECT_EQ(b.waits, std::vector<std::string>{"not founded"});
    b.birth = nullptr;
    b.waiting = std::nullopt;
    b.define("d", "t", 3);
    opening.wake();
    b.run();
    EXPECT_EQ(told, 1U);
    EXPECT_EQ(refused, std::nullopt);
    EXPECT_EQ(b.asked.size(), 2U);
    EXPECT_TRUE(b.catalog.table({"d", "t"}));
  }
}

// Told of a cluster that is still not there, it waits on, and says so again only
// when the reason is another.
TEST(CatalogOpening, AWaitIsToldOncePerReason) {
  Bed b;
  b.fails[catalog_table] = 100;
  b.waiting = "not founded";
  Opening opening(b, b.store, {.tries = 1}, b.pauses.schedule(), b.cluster());
  size_t told = 0;
  opening.open([&](Refused) { ++told; });
  b.run();
  opening.wake();
  b.run();
  EXPECT_EQ(b.waits, std::vector<std::string>{"not founded"});
  b.waiting = "joining";
  opening.wake();
  b.run();
  EXPECT_EQ(b.waits, (std::vector<std::string>{"not founded", "joining"}));
  EXPECT_EQ(b.asked.size(), 3U);
  EXPECT_EQ(told, 0U);
  opening.stop();
  opening.wake();
  b.run();
  EXPECT_EQ(b.asked.size(), 3U);
}

// The node must serve what it can: people sign in, and see what it last held. No
// try is used and no time passes, since asking again would change nothing.
TEST(CatalogOpening, ANodeCutOffOpensOnTheCatalogItHolds) {
  Bed b;
  b.define("d", "t", 3);
  b.here = b.tables[catalog_table];
  b.define("d", "newer", 4);
  b.fails[catalog_table] = 100;
  b.cut_off = "no majority in reach";
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.catalog.table_names("d"), std::vector<std::string>{"t"});
  EXPECT_TRUE(b.store.is_unread(3));
  EXPECT_EQ(b.asked.size(), 1U);
  EXPECT_EQ(b.pauses.ever(), 0U);
  EXPECT_EQ(b.old, std::vector<std::string>{"no majority in reach"});
  EXPECT_TRUE(b.waits.empty());
}

// Not here says nothing of the cluster: it is neither made nor called lost.
TEST(CatalogOpening, ANodeCutOffThatHoldsNoCatalogWaits) {
  for (const bool answered : {true, false}) {
    SCOPED_TRACE(answered);
    Bed b;
    b.define("d", "t", 3);
    b.fails[catalog_table] = 1;
    b.cut_off = "no majority in reach";
    b.lost = "its seats were lost";
    if (answered) b.here.emplace().absent.push_back(catalog_table);
    Opening opening(b, b.store, {.tries = 1}, b.pauses.schedule(), b.cluster());
    size_t told = 0;
    Refused refused;
    opening.open([&](Refused why) {
      ++told;
      refused = std::move(why);
    });
    b.run();
    EXPECT_EQ(told, 0U);
    EXPECT_EQ(b.births, 0U);
    EXPECT_EQ(b.pauses.ever(), 0U);
    EXPECT_EQ(b.waits, std::vector<std::string>{"the catalog is not held here: no majority in reach"});
    b.cut_off = std::nullopt;
    opening.wake();
    b.run();
    EXPECT_EQ(told, 1U);
    EXPECT_EQ(refused, std::nullopt);
    EXPECT_TRUE(b.old.empty());
    EXPECT_TRUE(b.catalog.table({"d", "t"}));
  }
}

TEST(CatalogOpening, AHeldCatalogThatCannotBeReadRefusesTheOpening) {
  Bed b;
  b.fails[catalog_table] = 1;
  b.cut_off = "no majority in reach";
  b.row(catalog_table, table_key({"d", "t"}), "not a table");
  b.here = b.tables[catalog_table];
  const auto refused = b.open();
  ASSERT_TRUE(refused);
  EXPECT_TRUE(refused->starts_with("cannot read the catalog: ")) << *refused;
  EXPECT_EQ(b.asked.size(), 1U);
  EXPECT_TRUE(b.old.empty());
  EXPECT_TRUE(b.store.is_unread(catalog_table));
}

// The event that would have the old one forgotten is past by then.
TEST(CatalogOpening, ContactThatComesBackAsTheHeldCatalogIsReadHasItReadStrictly) {
  Bed b;
  b.define("d", "t", 3);
  b.here = b.tables[catalog_table];
  b.define("d", "newer", 4);
  b.fails[catalog_table] = 1;
  b.cut_off = "no majority in reach";
  b.while_held = [&b] { b.cut_off = std::nullopt; };
  EXPECT_EQ(b.open({.tries = 1}), std::nullopt);
  EXPECT_EQ(b.asked_held, 1U);
  EXPECT_EQ(b.asked.size(), 2U);
  EXPECT_TRUE(b.old.empty());
  EXPECT_TRUE(b.catalog.table({"d", "newer"}));
}

// Once, and no other table with it; a catalog read strictly stays.
TEST(CatalogOpening, TheOldCatalogIsForgottenWhenContactIsBack) {
  for (const bool cut : {true, false}) {
    SCOPED_TRACE(cut);
    Bed b;
    b.define("d", "t", 3);
    b.here = b.tables[catalog_table];
    if (cut) {
      b.fails[catalog_table] = 1;
      b.cut_off = "no majority in reach";
    }
    Opening opening(b, b.store, {.tries = 1}, b.pauses.schedule(), b.cluster());
    size_t told = 0;
    opening.open([&](Refused) { ++told; });
    b.run();
    ASSERT_EQ(told, 1U);
    const auto marked = b.store.marking(3);
    opening.wake();
    EXPECT_FALSE(b.store.is_unread(catalog_table));
    b.cut_off = std::nullopt;
    opening.wake();
    EXPECT_EQ(b.store.is_unread(catalog_table), cut);
    EXPECT_EQ(b.store.marking(3), marked);
    if (!cut) continue;
    ASSERT_EQ(open_catalog(b.store, b.store.marking(catalog_table).value_or(0), b.tables[catalog_table]).how, txn::Opened::How::opened);
    opening.wake();
    EXPECT_FALSE(b.store.is_unread(catalog_table));
  }
}

// An event while its read is out, or its pause booked, starts no second read.
TEST(CatalogOpening, OneThatWaitsForNoClusterIsNotWoken) {
  Bed b;
  b.define("d", "t", 3);
  b.fails[catalog_table] = 1;
  Opening opening(b, b.store, {.tries = 2}, b.pauses.schedule(), b.cluster());
  size_t told = 0;
  opening.open([&](Refused) { ++told; });
  opening.wake();
  b.run();
  ASSERT_EQ(b.pauses.live(), 1U);
  opening.wake();
  b.run();
  EXPECT_EQ(b.asked.size(), 1U);
  b.pauses.run();
  b.run();
  EXPECT_EQ(told, 1U);
  EXPECT_EQ(b.asked.size(), 2U);
}

// A table whose rows are lost, or not to be had, is refused to whoever asks for
// it, not to the node.
TEST(CatalogOpening, ATableThatIsNotThereStopsNoOpening) {
  Bed b;
  b.define("d", "t", 3);
  b.define("d", "u", 4);
  b.tables.erase(3);
  b.fails[4] = 100;
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.births, 0U);
  EXPECT_TRUE(b.store.is_unread(3));
  EXPECT_TRUE(b.store.is_unread(4));
}

TEST(CatalogOpening, ACatalogNotToBeHadYetIsAskedForAgain) {
  Bed b;
  b.define("d", "t", 3);
  b.fails = {{catalog_table, 2}};
  EXPECT_EQ(b.open({.tries = 3}), std::nullopt);
  EXPECT_EQ(b.pauses.ever(), 2U);
  EXPECT_EQ(b.asked, (std::vector<txn::TableId>(3, catalog_table)));
  EXPECT_TRUE(b.catalog.table({"d", "t"}));
}

// Stopped with the catalog's pause booked, or with its read still out: neither
// leaves a wait, and nobody is told.
TEST(CatalogOpening, StoppingLeavesNoPauseAndReadsNothingMore) {
  for (const bool pausing : {true, false}) {
    Bed b;
    b.fails = {{catalog_table, 1}};
    Opening opening(b, b.store, {.tries = 3}, b.pauses.schedule(), b.cluster());
    size_t told = 0;
    opening.open([&](Refused) { ++told; });
    if (pausing) b.run();
    ASSERT_EQ(b.pauses.live(), pausing ? 1U : 0U);
    ASSERT_EQ(b.under_way, pausing ? 0U : 1U);
    opening.stop();
    EXPECT_EQ(b.pauses.live(), 0U);
    b.run();
    EXPECT_EQ(b.pauses.live(), 0U);
    EXPECT_EQ(b.asked.size(), 1U);
    EXPECT_EQ(told, 0U);
  }
}

TEST(CatalogOpening, ACatalogThatCannotBeReadRefusesTheOpeningByName) {
  Bed b;
  b.fails[catalog_table] = 3;
  EXPECT_EQ(b.open({.tries = 3}), "cannot read the catalog: tried 3 times");
  EXPECT_EQ(b.asked.size(), 3U);
}

// Never served as though it were empty: neither before it is read nor once it
// could not be.
TEST(CatalogOpening, ACatalogNotReadIsNotAnEmptyOne) {
  Bed b;
  b.define("d", "t", 3);
  b.fails[catalog_table] = 1;
  Opening opening(b, b.store, {.tries = 1}, b.pauses.schedule(), b.cluster());
  Refused refused;
  opening.open([&](Refused why) { refused = std::move(why); });
  EXPECT_THROW(b.catalog.database_names(), txn::TableUnread);
  b.run();
  EXPECT_TRUE(refused);
  EXPECT_THROW(b.catalog.database_names(), txn::TableUnread);
}

// What the refused one left stands in nobody's way.
TEST(CatalogOpening, ARefusedOpeningCanBeAskedForAgain) {
  Bed b;
  b.define("d", "t", 3);
  b.fails[catalog_table] = 1;
  EXPECT_TRUE(b.open({.tries = 1}));
  EXPECT_FALSE(b.store.is_unread(3));
  EXPECT_EQ(b.open({.tries = 1}), std::nullopt);
  EXPECT_TRUE(b.catalog.table({"d", "t"}));
  EXPECT_TRUE(b.store.is_unread(3));
}

TEST(CatalogOpening, ADamagedDefinitionRefusesTheOpening) {
  Bed b;
  b.define("d", "t", 3);
  b.row(catalog_table, table_key({"d", "t"}), "not a table");
  const auto refused = b.open();
  ASSERT_TRUE(refused);
  EXPECT_TRUE(refused->starts_with("cannot read the catalog: ")) << *refused;
}

// Forgotten while its read was out: nothing failed, so it is read again at once,
// and none of the tries is used up.
TEST(CatalogOpening, ACatalogForgottenWhileItIsReadIsReadAgain) {
  for (const bool found : {true, false}) {
    SCOPED_TRACE(found);
    Bed b;
    if (found) b.define("d", "before", 3);
    Opening opening(b, b.store, {.tries = 1}, b.pauses.schedule(), b.cluster());
    size_t told = 0;
    Refused refused;
    opening.open([&](Refused why) {
      ++told;
      refused = std::move(why);
    });
    b.store.forget_table(catalog_table);
    const auto answer = std::move(b.posted.front());
    b.posted.pop_front();
    answer();
    EXPECT_EQ(told, 0U);
    EXPECT_EQ(b.asked.size(), 2U);
    EXPECT_EQ(b.births, 0U);
    b.tables.clear();
    b.define("d", "after", 4);
    b.run();
    EXPECT_EQ(told, 1U);
    EXPECT_EQ(refused, std::nullopt);
    EXPECT_EQ(b.pauses.ever(), 0U);
    EXPECT_EQ(b.catalog.table_names("d"), std::vector<std::string>{"after"});
    EXPECT_TRUE(b.store.is_unread(4));
  }
}

// Its set was formed again, and theirs were not: what is held of them stays.
TEST(CatalogOpening, ATableHeldStaysAndOneNotHeldIsMarked) {
  Bed b;
  b.define("d", "t", 3);
  b.define("d", "u", 9);
  b.define("d", "w", 10);
  b.store.mark_unread(3);
  ASSERT_TRUE(b.store.open_table(3, b.store.marking(3).value_or(0), {{3, "k", 7, txn::Row{"v"}, {}}}, {}, {}));
  b.store.mark_unread(10);
  const auto marked = b.store.marking(10);
  b.store.mark_unread(catalog_table);
  EXPECT_EQ(open_catalog(b.store, b.store.marking(catalog_table).value_or(0), b.tables[catalog_table]).how, txn::Opened::How::opened);
  EXPECT_FALSE(b.store.is_unread(3));
  EXPECT_TRUE(b.store.latest(3, "k"));
  EXPECT_TRUE(b.store.is_unread(9));
  // Its read may be out: marked again, that would be thrown away.
  EXPECT_EQ(b.store.marking(10), marked);
}

TEST(CatalogOpening, ATableNoLongerDefinedIsDropped) {
  Bed b;
  b.define("d", "t", 3);
  b.store.mark_unread(catalog_table);
  b.store.create_table(3);
  b.store.create_table(4);
  b.store.mark_unread(5);
  EXPECT_EQ(open_catalog(b.store, b.store.marking(catalog_table).value_or(0), b.tables[catalog_table]).how, txn::Opened::How::opened);
  EXPECT_EQ(b.store.tables(), (std::vector<txn::TableId>{catalog_table, 3}));
}

// What was read may be older than the tables held.
TEST(CatalogOpening, NothingIsDroppedUnderAnOldMarking) {
  Bed b;
  b.define("d", "t", 3);
  b.store.mark_unread(catalog_table);
  const auto old = b.store.marking(catalog_table).value_or(0);
  b.store.forget_table(catalog_table);
  b.store.create_table(4);
  EXPECT_EQ(open_catalog(b.store, old, b.tables[catalog_table]).how, txn::Opened::How::not_so_marked);
  EXPECT_TRUE(b.store.is_unread(catalog_table));
  const auto held = b.store.tables();
  EXPECT_TRUE(std::find(held.begin(), held.end(), txn::TableId(4)) != held.end());
}

TEST(CatalogOpening, ADamagedCatalogChangesNothing) {
  Bed b;
  b.define("d", "a", 3);
  b.define("d", "t", 4);
  b.row(catalog_table, table_key({"d", "t"}), "not a table");
  b.store.mark_unread(catalog_table);
  b.store.create_table(5);
  const auto opened = open_catalog(b.store, b.store.marking(catalog_table).value_or(0), b.tables[catalog_table]);
  EXPECT_EQ(opened.how, txn::Opened::How::damaged);
  EXPECT_FALSE(opened.why.empty());
  EXPECT_TRUE(b.store.is_unread(catalog_table));
  EXPECT_EQ(b.store.tables(), (std::vector<txn::TableId>{catalog_table, 5}));
}

TEST(CatalogOpening, AStartCostsTheSameHoweverManyTablesThereAre) {
  Bed b;
  for (uint64_t id = 1; id <= 10; ++id) b.define("d", "t" + std::to_string(id), id);
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.asked.size(), 1U);
  EXPECT_EQ(b.catalog.table_names("d")->size(), 10U);
}

}  // namespace
}  // namespace kvasir::catalog
