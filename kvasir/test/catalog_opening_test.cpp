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
  Refused open(Opening::Settings settings = {}) {
    Opening opening(*this, store, catalog, settings, pauses.schedule());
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
    Opening opening(b, b.store, b.catalog, {.tries = 3}, b.pauses.schedule());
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
  Opening opening(b, b.store, b.catalog, {.tries = 1}, b.pauses.schedule());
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

TEST(CatalogOpening, AStartCostsTheSameHoweverManyTablesThereAre) {
  Bed b;
  for (uint64_t id = 1; id <= 10; ++id) b.define("d", "t" + std::to_string(id), id);
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.asked.size(), 1U);
  EXPECT_EQ(b.catalog.table_names("d")->size(), 10U);
}

}  // namespace
}  // namespace kvasir::catalog
