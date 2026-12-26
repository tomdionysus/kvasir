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

TEST(CatalogOpening, EveryTableIsOpenedWithItsRowsAndCounters) {
  Bed b;
  b.define("d", "t", 3);
  b.define("e", "u", 9);
  b.row(3, "k", "v");
  b.tables[3].counters.push_back({3, 41, 5});
  EXPECT_EQ(b.open(), std::nullopt);
  EXPECT_EQ(b.catalog.table({"d", "t"})->id, 3U);
  EXPECT_EQ(b.catalog.table({"e", "u"})->id, 9U);
  ASSERT_TRUE(b.store.latest(3, "k"));
  EXPECT_EQ(b.store.latest(3, "k")->row, txn::Row{std::string("v")});
  EXPECT_EQ(b.store.next_auto(3, 1), 41U);
  EXPECT_EQ(b.asked, (std::vector<txn::TableId>{catalog_table, 3, 9}));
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

// A table the catalog names and nothing holds has lost its rows. It is not opened
// empty, nor made again, nor waited for.
TEST(CatalogOpening, ATableTheCatalogNamesThatIsNotThereRefusesTheOpening) {
  Bed b;
  b.define("d", "t", 3);
  b.tables.erase(3);
  EXPECT_EQ(b.open(), "cannot read table 'd.t': the catalog names it, but its rows are lost");
  EXPECT_EQ(b.births, 0U);
  EXPECT_EQ(b.asked, (std::vector<txn::TableId>{catalog_table, 3}));
}

TEST(CatalogOpening, ATableNotToBeHadYetIsAskedForAgain) {
  Bed b;
  b.define("d", "t", 3);
  b.row(3, "k", "v");
  b.fails = {{catalog_table, 1}, {3, 2}};
  EXPECT_EQ(b.open({.tries = 3}), std::nullopt);
  EXPECT_EQ(b.pauses.ever(), 3U);
  EXPECT_TRUE(b.store.latest(3, "k"));
}

// Stopped with one table's pause booked and another's read still out: neither
// leaves a wait, and nobody is told.
TEST(CatalogOpening, StoppingLeavesNoPauseAndReadsNothingMore) {
  Bed b;
  b.define("d", "t", 3);
  b.define("d", "u", 4);
  b.fails = {{3, 1}, {4, 1}};
  Opening opening(b, b.store, b.catalog, {.tries = 3}, b.pauses.schedule());
  size_t told = 0;
  opening.open([&](Refused) { ++told; });
  while (b.pauses.live() == 0) {
    ASSERT_FALSE(b.posted.empty());
    const auto next = std::move(b.posted.front());
    b.posted.pop_front();
    next();
  }
  ASSERT_EQ(b.under_way, 1U);
  const auto asked = b.asked.size();
  opening.stop();
  EXPECT_EQ(b.pauses.live(), 0U);
  b.run();
  EXPECT_EQ(b.pauses.live(), 0U);
  EXPECT_EQ(b.asked.size(), asked);
  EXPECT_EQ(told, 0U);
}

// Never served as though it were empty.
TEST(CatalogOpening, OneThatCannotBeReadRefusesTheOpeningByName) {
  Bed b;
  b.define("d", "t", 3);
  b.fails[3] = 3;
  EXPECT_EQ(b.open({.tries = 3}), "cannot read table 'd.t': tried 3 times");
  Bed none;
  none.fails[catalog_table] = 3;
  EXPECT_EQ(none.open({.tries = 3}), "cannot read the catalog: tried 3 times");
}

// The bed checks that nothing is under way when it is told.
TEST(CatalogOpening, ARefusalWaitsForTheReadsStillOut) {
  Bed b;
  b.define("d", "t", 3);
  b.define("d", "u", 4);
  b.fails[3] = 1;
  EXPECT_EQ(b.open({.tries = 1}), "cannot read table 'd.t': tried 1 times");
  EXPECT_EQ(b.asked.size(), 3U);
}

TEST(CatalogOpening, ADamagedDefinitionRefusesTheOpening) {
  Bed b;
  b.define("d", "t", 3);
  b.row(catalog_table, table_key({"d", "t"}), "not a table");
  const auto refused = b.open();
  ASSERT_TRUE(refused);
  EXPECT_TRUE(refused->starts_with("cannot read the catalog: ")) << *refused;
}

TEST(CatalogOpening, SoManyAreReadAtOnceAndNoMore) {
  Bed b;
  for (uint64_t id = 1; id <= 10; ++id) b.define("d", "t" + std::to_string(id), id);
  EXPECT_EQ(b.open({.at_once = 4}), std::nullopt);
  EXPECT_EQ(b.most, 4U);
  EXPECT_EQ(b.asked.size(), 11U);
}

}  // namespace
}  // namespace kvasir::catalog
