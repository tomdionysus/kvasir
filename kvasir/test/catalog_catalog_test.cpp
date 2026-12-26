//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/catalog.h"

#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "kvasir/catalog/catalog_codec.h"
#include "kvasir/test/counting_ids.h"

namespace kvasir::catalog {
namespace {

using Changed = Catalog::Changed;

// A catalog whose every change is committed as it is made.
struct Bed {
  template <class Change>
  Changed commit(const Change& change) {
    auto t = store.begin();
    const auto changed = change(t);
    if (changed != Changed::done) {
      store.rollback(t);
      return changed;
    }
    EXPECT_TRUE(store.commit(t));
    return changed;
  }
  Changed create_database(const Database& database) {
    return commit([&](auto& t) { return c.create_database(t, database, holder); });
  }
  Changed alter_database(const Database& database) {
    return commit([&](auto& t) { return c.alter_database(t, database, holder); });
  }
  Changed drop_database(const std::string& name) {
    return commit([&](auto& t) { return c.drop_database(t, name, dropped, holder); });
  }
  Changed create_table(const std::string& database, const Table& table) {
    return commit([&](auto& t) { return c.create_table(t, database, table, holder); });
  }
  Changed drop_tables(const std::vector<TableName>& names, bool if_exists) {
    return commit([&](auto& t) { return c.drop_tables(t, names, if_exists, missing, holder); });
  }
  Changed truncate_table(const TableName& name) {
    return commit([&](auto& t) { return c.truncate_table(t, name, holder); });
  }

  txn::Store store;
  Catalog c{store, test::counting_ids()};
  uint64_t holder = 0;
  size_t dropped = 0;
  std::vector<TableName> missing;
};

const Database d{"d", "utf8mb4", "utf8mb4_0900_ai_ci"};
const Database e{"e", "utf8mb4", "utf8mb4_0900_ai_ci"};

Table table(const std::string& name) {
  Table t;
  t.name = name;
  t.columns.push_back({});
  t.columns[0].name = "a";
  return t;
}

TEST(CatalogCatalog, DatabasesAreCreatedOnceAndDropped) {
  Bed b;
  EXPECT_TRUE(b.c.database_names().empty());
  EXPECT_FALSE(b.c.database("d"));
  EXPECT_EQ(b.create_database({"d", "utf8mb4", "utf8mb4_bin"}), Changed::done);
  EXPECT_EQ(b.create_database(d), Changed::exists);
  ASSERT_TRUE(b.c.database("d"));
  // The second create changed nothing.
  EXPECT_EQ(b.c.database("d")->collation, "utf8mb4_bin");
  EXPECT_EQ(b.drop_database("d"), Changed::done);
  EXPECT_EQ(b.drop_database("d"), Changed::missing);
  EXPECT_FALSE(b.c.database("d"));
}

// ALTER DATABASE gives a database other defaults; its tables keep theirs.
TEST(CatalogCatalog, AlteringADatabaseChangesItsDefaultsOnly) {
  Bed b;
  EXPECT_EQ(b.alter_database({"d", "latin1", "latin1_bin"}), Changed::missing);
  EXPECT_FALSE(b.c.database("d"));
  ASSERT_EQ(b.create_database({"d", "utf8mb4", "utf8mb4_bin"}), Changed::done);
  Table t;
  t.name = "t";
  t.collation = "utf8mb4_bin";
  ASSERT_EQ(b.create_table("d", t), Changed::done);
  EXPECT_EQ(b.alter_database({"d", "latin1", "latin1_bin"}), Changed::done);
  EXPECT_EQ(b.c.database("d")->charset, "latin1");
  EXPECT_EQ(b.c.database("d")->collation, "latin1_bin");
  ASSERT_TRUE(b.c.table({"d", "t"}));
  EXPECT_EQ(b.c.table({"d", "t"})->collation, "utf8mb4_bin");
}

// lower_case_table_names = 0: names are bytes, case and all (observed).
TEST(CatalogCatalog, NamesAreComparedAsBytesInByteOrder) {
  Bed b;
  for (const char* name : {"kv_probe", "kv_Probe", "kv.probe"}) EXPECT_EQ(b.create_database({name, "utf8mb4", "utf8mb4_0900_ai_ci"}), Changed::done);
  EXPECT_FALSE(b.c.database("KV_PROBE"));
  EXPECT_EQ(b.c.database_names(), (std::vector<std::string>{"kv.probe", "kv_Probe", "kv_probe"}));
}

TEST(CatalogCatalog, ConcurrentCreatesOfOneNameMakeOne) {
  Bed b;
  std::atomic<int> made = 0;
  std::vector<std::thread> threads;
  for (int i = 0; i < 8; ++i)
    threads.emplace_back([&] {
      auto t = b.store.begin();
      uint64_t holder = 0;
      if (b.c.create_database(t, d, holder) != Changed::done)
        b.store.rollback(t);
      else if (b.store.commit(t))
        ++made;
    });
  for (auto& t : threads) t.join();
  EXPECT_EQ(made, 1);
  EXPECT_EQ(b.c.database_names().size(), 1u);
}

TEST(CatalogCatalog, TablesLiveInTheirDatabase) {
  Bed b;
  EXPECT_EQ(b.create_table("d", table("t")), Changed::no_database);
  EXPECT_FALSE(b.c.table_names("d"));
  ASSERT_EQ(b.create_database(d), Changed::done);
  EXPECT_EQ(b.c.table_names("d"), std::vector<std::string>{});
  EXPECT_EQ(b.create_table("d", table("t")), Changed::done);
  auto again = table("t");
  again.comment = "second";
  EXPECT_EQ(b.create_table("d", again), Changed::exists);
  EXPECT_EQ(b.c.table({"d", "t"})->comment, "");
  // Bytes, case and all, in byte order.
  EXPECT_EQ(b.create_table("d", table("T")), Changed::done);
  EXPECT_EQ(b.create_table("d", table("t1")), Changed::done);
  EXPECT_EQ(b.c.table_names("d"), (std::vector<std::string>{"T", "t", "t1"}));
  EXPECT_FALSE(b.c.table({"d", "T1"}));
  // Every table has its own id.
  EXPECT_NE(b.c.table({"d", "t"})->id, catalog_table);
  EXPECT_NE(b.c.table({"d", "t"})->id, b.c.table({"d", "T"})->id);
}

// DROP TABLE drops all or none (observed: DROP TABLE t2, nothere, t3 leaves
// t2 and t3); with IF EXISTS the ones there go.
TEST(CatalogCatalog, DropTablesIsAllOrNone) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  for (const char* name : {"t2", "t3", "t4"}) ASSERT_EQ(b.create_table("d", table(name)), Changed::done);
  const auto first = b.c.table({"d", "t2"})->id;
  EXPECT_EQ(b.drop_tables({{"d", "t2"}, {"d", "nothere"}, {"d", "t3"}}, false), Changed::missing);
  EXPECT_EQ(b.missing, (std::vector<TableName>{{"d", "nothere"}}));
  EXPECT_EQ(b.c.table_names("d"), (std::vector<std::string>{"t2", "t3", "t4"}));
  EXPECT_EQ(b.drop_tables({{"d", "t4"}, {"d", "nothere2"}}, true), Changed::done);
  EXPECT_EQ(b.missing, (std::vector<TableName>{{"d", "nothere2"}}));
  EXPECT_EQ(b.c.table_names("d"), (std::vector<std::string>{"t2", "t3"}));
  EXPECT_EQ(b.drop_tables({{"d", "t2"}}, false), Changed::done);
  EXPECT_TRUE(b.missing.empty());
  EXPECT_EQ(b.create_table("d", table("t2")), Changed::done);
  EXPECT_NE(b.c.table({"d", "t2"})->id, first);
  EXPECT_EQ(b.drop_tables({{"nodb", "t"}}, false), Changed::missing);
  EXPECT_EQ(b.missing, (std::vector<TableName>{{"nodb", "t"}}));
}

TEST(CatalogCatalog, TruncateMakesTheTableAnew) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  auto made = table("t");
  made.comment = "kept";
  made.auto_increment = 50;
  ASSERT_EQ(b.create_table("d", made), Changed::done);
  const auto first = b.c.table({"d", "t"})->id;
  EXPECT_EQ(b.truncate_table({"d", "t"}), Changed::done);
  const auto now = b.c.table({"d", "t"});
  ASSERT_TRUE(now);
  EXPECT_NE(now->id, first);
  EXPECT_EQ(now->auto_increment, 1u);
  EXPECT_EQ(now->comment, "kept");
  EXPECT_EQ(b.truncate_table({"d", "u"}), Changed::missing);
  EXPECT_EQ(b.truncate_table({"nodb", "t"}), Changed::missing);
}

TEST(CatalogCatalog, ADatabaseTakesItsTablesWithIt) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  ASSERT_EQ(b.create_database(e), Changed::done);
  ASSERT_EQ(b.create_table("d", table("t")), Changed::done);
  ASSERT_EQ(b.create_table("d", table("u")), Changed::done);
  ASSERT_EQ(b.create_table("e", table("t")), Changed::done);
  EXPECT_EQ(b.drop_database("d"), Changed::done);
  EXPECT_EQ(b.dropped, 2u);
  EXPECT_FALSE(b.c.table({"d", "t"}));
  EXPECT_TRUE(b.c.table({"e", "t"}));
  ASSERT_EQ(b.create_database(d), Changed::done);
  EXPECT_EQ(b.c.table_names("d"), std::vector<std::string>{});
}

// A definition is a row: seen by nobody until its commit, and by nobody at all
// when that is not made.
TEST(CatalogCatalog, AChangeIsSeenOnlyOnceCommitted) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  ASSERT_EQ(b.create_table("d", table("old")), Changed::done);
  const auto old = b.c.table({"d", "old"})->id;
  auto t = b.store.begin();
  ASSERT_EQ(b.c.create_table(t, "d", table("t"), b.holder), Changed::done);
  ASSERT_EQ(b.c.drop_tables(t, {{"d", "old"}}, false, b.missing, b.holder), Changed::done);
  EXPECT_EQ(b.c.table_names("d"), std::vector<std::string>{"old"});
  EXPECT_FALSE(b.c.table({"d", "t"}));
  b.store.rollback(t);
  EXPECT_EQ(b.c.table_names("d"), std::vector<std::string>{"old"});
  EXPECT_EQ(b.c.table({"d", "old"})->id, old);
}

// Two changes at once that touch one another: the second is told whom to wait
// for, whichever comes first.
TEST(CatalogCatalog, AChangeWaitsForOneItMeets) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  ASSERT_EQ(b.create_table("d", table("t")), Changed::done);
  auto creating = b.store.begin();
  ASSERT_EQ(b.c.create_table(creating, "d", table("u"), b.holder), Changed::done);
  EXPECT_EQ(b.drop_database("d"), Changed::locked);
  EXPECT_EQ(b.holder, creating.id());
  b.holder = 0;
  // A name being made is not yet missing, nor free.
  EXPECT_EQ(b.drop_tables({{"d", "u"}}, false), Changed::locked);
  EXPECT_EQ(b.holder, creating.id());
  EXPECT_EQ(b.create_table("d", table("u")), Changed::locked);
  // One it does not touch goes on.
  EXPECT_EQ(b.truncate_table({"d", "t"}), Changed::done);
  ASSERT_TRUE(b.store.commit(creating));
  auto dropping = b.store.begin();
  ASSERT_EQ(b.c.drop_database(dropping, "d", b.dropped, b.holder), Changed::done);
  EXPECT_EQ(b.dropped, 2u);
  EXPECT_EQ(b.create_table("d", table("v")), Changed::locked);
  EXPECT_EQ(b.holder, dropping.id());
  ASSERT_TRUE(b.store.commit(dropping));
  EXPECT_EQ(b.create_table("d", table("v")), Changed::no_database);
}

// A database another transaction is making is not yet missing.
TEST(CatalogCatalog, DroppingADatabaseBeingMadeWaits) {
  Bed b;
  auto making = b.store.begin();
  ASSERT_EQ(b.c.create_database(making, d, b.holder), Changed::done);
  EXPECT_EQ(b.drop_database("d"), Changed::locked);
  EXPECT_EQ(b.holder, making.id());
}

// The rows go with their table, dropped or truncated.
TEST(CatalogCatalog, ATableGoneKeepsNoRows) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  ASSERT_EQ(b.create_table("d", table("t")), Changed::done);
  const auto fill = [&] {
    const auto id = b.c.table({"d", "t"})->id;
    auto t = b.store.begin();
    EXPECT_EQ(b.store.insert(t, id, "a", {}, txn::Row{"1"}, nullptr), txn::Store::Inserted::inserted);
    EXPECT_TRUE(b.store.commit(t));
    EXPECT_EQ(b.store.keys(id), 1u);
    return id;
  };
  const auto first = fill();
  ASSERT_EQ(b.truncate_table({"d", "t"}), Changed::done);
  EXPECT_EQ(b.store.keys(first), 0u);
  const auto second = fill();
  ASSERT_EQ(b.drop_tables({{"d", "t"}}, false), Changed::done);
  EXPECT_EQ(b.store.keys(second), 0u);
}

// MySQL 8.4, 15.1.20 and 17.7.2.3: a consistent read does not see a table made
// after its snapshot.
TEST(CatalogCatalog, ATableIsNotReadableToASnapshotOlderThanIt) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  auto before = b.store.begin();
  b.store.take_snapshot(before, true);
  ASSERT_EQ(b.create_table("d", table("t")), Changed::done);
  const auto id = b.c.table({"d", "t"})->id;
  EXPECT_FALSE(b.store.readable(before, id));
  auto after = b.store.begin();
  b.store.take_snapshot(after, true);
  EXPECT_TRUE(b.store.readable(after, id));
}

// What is made has the identity drawn for it: it hangs on nothing held here, so
// nodes that have not heard of one another's tables make theirs apart.
TEST(CatalogCatalog, WhatIsMadeHasTheIdentityDrawnForIt) {
  const std::vector<txn::TableId> drawn{{7, 1}, {3, 9}, {5, 2}};
  size_t next = 0;
  txn::Store store;
  Catalog c(store, [&] { return drawn.at(next++); });
  uint64_t holder = 0;
  auto t = store.begin();
  ASSERT_EQ(c.create_database(t, d, holder), Changed::done);
  ASSERT_TRUE(store.commit(t));
  ASSERT_EQ(c.create_table(t, "d", table("t"), holder), Changed::done);
  ASSERT_TRUE(store.commit(t));
  EXPECT_EQ(c.database("d")->id, drawn[0]);
  EXPECT_EQ(c.table({"d", "t"})->id, drawn[1]);
  // TRUNCATE TABLE makes the table anew.
  ASSERT_EQ(c.truncate_table(t, {"d", "t"}, holder), Changed::done);
  const auto prepared = store.prepare(t);
  ASSERT_TRUE(prepared);
  EXPECT_EQ(prepared->tables, (std::vector<txn::Store::TableWrite>{{drawn[1], false}, {drawn[2], true}}));
  // No number is counted and no name taken, which two nodes could both want.
  EXPECT_TRUE(prepared->names.empty());
  EXPECT_TRUE(prepared->counters.empty());
  store.finish(t, 700);
  EXPECT_EQ(c.table({"d", "t"})->id, drawn[2]);
}

// ALTER DATABASE is given the defaults alone; another made under the name of one
// dropped is another.
TEST(CatalogCatalog, ADatabaseKeepsItsIdentityUntilItIsDropped) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  ASSERT_EQ(b.create_database(e), Changed::done);
  const auto id = b.c.database("d")->id;
  EXPECT_NE(id, txn::TableId());
  EXPECT_NE(id, b.c.database("e")->id);
  ASSERT_EQ(b.alter_database({"d", "latin1", "latin1_bin"}), Changed::done);
  EXPECT_EQ(b.c.database("d")->id, id);
  ASSERT_EQ(b.create_table("d", table("t")), Changed::done);
  EXPECT_EQ(b.c.database("d")->id, id);
  ASSERT_EQ(b.drop_database("d"), Changed::done);
  ASSERT_EQ(b.create_database(d), Changed::done);
  EXPECT_NE(b.c.database("d")->id, id);
}

// The kept definition goes by its row: one changed behind the catalog's back,
// as a settled commit does, is read anew.
TEST(CatalogCatalog, ADefinitionChangedByAnotherCommitIsReadAnew) {
  Bed b;
  ASSERT_EQ(b.create_database(d), Changed::done);
  ASSERT_EQ(b.create_table("d", table("t")), Changed::done);
  auto changed = *b.c.table({"d", "t"});
  changed.comment = "changed";
  auto t = b.store.begin();
  const auto key = table_key({"d", "t"});
  std::string duplicate;
  ASSERT_EQ(b.store.update(t, catalog_table, key, key, {id_name(changed.id)}, {encode_table(changed)}, &duplicate), txn::Store::Inserted::inserted);
  EXPECT_EQ(b.c.table({"d", "t"})->comment, "");
  ASSERT_TRUE(b.store.commit(t));
  EXPECT_EQ(b.c.table({"d", "t"})->comment, "changed");
}

}  // namespace
}  // namespace kvasir::catalog
