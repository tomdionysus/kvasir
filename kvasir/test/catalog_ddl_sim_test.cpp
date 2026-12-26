//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <boost/asio/post.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/catalog/catalog.h"
#include "kvasir/catalog/opening.h"
#include "kvasir/test/counting_ids.h"
#include "kvasir/test/ranges_ledger_world.h"
#include "kvasir/txn/ledger_commits.h"
#include "kvasir/txn/ledger_tables.h"

// DDL over the ranges (TODO/2026-12-24-storage-design.md, "DDL as commits"):
// each node's catalog over its own store, their commits decided by the
// catalog's one range.
namespace kvasir::catalog {
namespace {

using Answer = txn::Commits::Answer;
using Changed = Catalog::Changed;

Table table(const std::string& name) {
  Table t;
  t.name = name;
  t.columns.push_back({});
  t.columns[0].name = "a";
  return t;
}

struct Bed {
  struct Node {
    Node(txn::cross_range::LedgerBed& ranges, size_t at, const txn::NewId& new_id)
        : commits(store, ranges.ledger(at), ranges.executor(), {}, ranges.schedule()),
          tables(
              store, ranges.ledger(at),
              [this](txn::TableId table, uint64_t marking, txn::Ledger::Agreed agreed) {
                const bool opened = store.open_table(table, marking, std::move(agreed.rows), std::move(agreed.names), agreed.counters);
                return txn::Opened{opened ? txn::Opened::How::opened : txn::Opened::How::not_so_marked, {}};
              },
              ranges.executor(), {}, ranges.schedule()),
          catalog(store, new_id) {}
    txn::Store store;
    txn::LedgerCommits commits;
    txn::LedgerTables tables;
    Catalog catalog;
  };
  using Change = std::function<Changed(Catalog&, txn::Transaction&, uint64_t&)>;

  // A slot for each table made: a table's home is the slot of its id.
  Bed() { ranges.world.with_slots(32); }

  // Its catalog read from the ranges when it is first asked for, as a node's is
  // when it opens.
  Node& node(size_t at) {
    auto& one = nodes[at];
    if (!one) {
      one = std::make_unique<Node>(ranges, at, new_id);
      Opening opening(
          ranges.ledger(at), one->store, {}, ranges.schedule(),
          {[] { return std::nullopt; }, [] { return std::nullopt; }, [](const std::string&) {}, [] { return std::nullopt; }, [](const std::string&) {},
           [this](txn::ClusterEvents::Held held) { boost::asio::post(ranges.executor(), [held = std::move(held)] { held(std::nullopt); }); }});
      bool told = false;
      opening.open([&told](std::optional<std::string> refused) {
        told = true;
        EXPECT_EQ(refused, std::nullopt);
      });
      EXPECT_TRUE(run_until([&told] { return told; }));
    }
    return *one;
  }
  // A table's rows read, as they are when a statement first needs them.
  std::optional<txn::Tables::Answer> read(size_t at, txn::TableId id) {
    std::optional<txn::Tables::Answer> told;
    node(at).tables.read(id, ranges.executor(), [&told](txn::Tables::Answer answer, const std::string&) { told = answer; });
    EXPECT_TRUE(run_until([&told] { return told.has_value(); }));
    return told;
  }
  // Written, and its commit under way.
  void start(size_t at, const Change& change, std::optional<Answer>& told) {
    auto& n = node(at);
    auto t = std::make_unique<txn::Transaction>(n.store.begin());
    uint64_t holder = 0;
    ASSERT_EQ(change(n.catalog, *t, holder), Changed::done);
    n.commits.commit(std::move(t), ranges.executor(), [&told](Answer answer, const std::string&) { told = answer; });
  }
  bool run_until(const std::function<bool()>& done) {
    ranges.world.sim().run_until(done, 1'000'000);
    return done();
  }
  std::optional<Answer> commit(size_t at, const Change& change) {
    std::optional<Answer> told;
    start(at, change, told);
    EXPECT_TRUE(run_until([&] { return told && node(at).commits.unsettled() == 0; }));
    return told;
  }
  // The two at the same moment, on nodes 0 and 1, and what each was told.
  std::pair<std::optional<Answer>, std::optional<Answer>> race(const Change& first, const Change& second) {
    std::optional<Answer> one, two;
    node(0);
    node(1);
    start(0, first, one);
    start(1, second, two);
    EXPECT_TRUE(run_until([&] { return one && two && node(0).commits.unsettled() == 0 && node(1).commits.unsettled() == 0; }));
    return {one, two};
  }

  static Change create_database(const std::string& name) {
    return [name](Catalog& c, txn::Transaction& t, uint64_t& holder) { return c.create_database(t, {name, "utf8mb4", "utf8mb4_bin"}, holder); };
  }
  static Change create_table(const std::string& database, Table made) {
    return [database, made](Catalog& c, txn::Transaction& t, uint64_t& holder) { return c.create_table(t, database, made, holder); };
  }
  static Change drop_database(const std::string& name) {
    return [name](Catalog& c, txn::Transaction& t, uint64_t& holder) {
      size_t tables = 0;
      return c.drop_database(t, name, tables, holder);
    };
  }

  txn::cross_range::LedgerBed ranges;
  const txn::NewId new_id = test::counting_ids();
  std::map<size_t, std::unique_ptr<Node>> nodes;
};

// One was made and the other refused, whichever it was.
bool one_of(const std::pair<std::optional<Answer>, std::optional<Answer>>& told) {
  return (told.first == Answer::committed && told.second == Answer::refused) || (told.first == Answer::refused && told.second == Answer::committed);
}

TEST(CatalogDdlSim, ANodeOpensWithWhatAnotherDefined) {
  Bed b;
  ASSERT_EQ(b.commit(0, Bed::create_database("d")), Answer::committed);
  ASSERT_EQ(b.commit(0, Bed::create_table("d", table("t"))), Answer::committed);
  const auto& there = b.node(1).catalog;
  EXPECT_EQ(there.table_names("d"), std::vector<std::string>{"t"});
  ASSERT_TRUE(there.table({"d", "t"}));
  EXPECT_EQ(there.table({"d", "t"})->id, b.node(0).catalog.table({"d", "t"})->id);
}

// A node that still has the table its peer dropped: its client's row is refused,
// for good, and goes nowhere.
TEST(CatalogDdlSim, ARowForATableAnotherNodeDroppedIsRefused) {
  Bed b;
  ASSERT_EQ(b.commit(0, Bed::create_database("d")), Answer::committed);
  ASSERT_EQ(b.commit(0, Bed::create_table("d", table("t"))), Answer::committed);
  auto& behind = b.node(1);
  const auto held = behind.catalog.table({"d", "t"});
  ASSERT_TRUE(held);
  ASSERT_EQ(b.read(1, held->id), txn::Tables::Answer::read);
  const auto insert = [&](std::optional<Answer>& told) {
    auto t = std::make_unique<txn::Transaction>(behind.store.begin());
    ASSERT_EQ(behind.store.insert(*t, held->id, "k", {}, txn::Row{std::string("v")}, nullptr), txn::Store::Inserted::inserted);
    behind.commits.commit(std::move(t), b.ranges.executor(), [&told](Answer answer, const std::string&) { told = answer; });
    EXPECT_TRUE(b.run_until([&] { return told && behind.commits.unsettled() == 0; }));
  };
  ASSERT_EQ(b.commit(0, Bed::drop_database("d")), Answer::committed);
  b.ranges.world.settle();
  std::optional<Answer> told;
  insert(told);
  EXPECT_EQ(told, Answer::table_gone);
  const auto range = b.ranges.read_table(2, held->id);
  ASSERT_TRUE(range);
  EXPECT_EQ(range->absent, std::vector<txn::TableId>{held->id});
}

// Two nodes, one name: one table, and the node refused is left with the other's.
TEST(CatalogDdlSim, ANameMadeOnTwoNodesAtOnceIsMadeOnce) {
  Bed b;
  ASSERT_EQ(b.commit(0, Bed::create_database("d")), Answer::committed);
  auto first = table("t"), second = table("t");
  first.comment = "first";
  second.comment = "second";
  const auto told = b.race(Bed::create_table("d", first), Bed::create_table("d", second));
  ASSERT_TRUE(one_of(told));
  const auto comment = told.first == Answer::committed ? "first" : "second";
  for (size_t at = 0; at < 3; ++at) {
    const auto held = b.node(at).catalog.table({"d", "t"});
    ASSERT_TRUE(held) << at;
    EXPECT_EQ(held->comment, comment) << at;
  }
}

// Two nodes, two names in two databases, at once: nothing is between them, so both
// are made, and are two tables.
TEST(CatalogDdlSim, TablesMadeOnTwoNodesAtOnceAreBothMade) {
  Bed b;
  ASSERT_EQ(b.commit(0, Bed::create_database("d")), Answer::committed);
  ASSERT_EQ(b.commit(0, Bed::create_database("e")), Answer::committed);
  const auto told = b.race(Bed::create_table("d", table("t")), Bed::create_table("e", table("u")));
  EXPECT_EQ(told.first, Answer::committed);
  EXPECT_EQ(told.second, Answer::committed);
  const auto& all = b.node(2).catalog;
  ASSERT_TRUE(all.table({"d", "t"}) && all.table({"e", "u"}));
  EXPECT_NE(all.table({"d", "t"})->id, all.table({"e", "u"})->id);
}

// Never a table in a database that is gone, whichever is sent first.
TEST(CatalogDdlSim, ATableIsNotMadeInADatabaseDroppedAtThatMoment) {
  for (const bool create_first : {true, false}) {
    SCOPED_TRACE(create_first);
    Bed b;
    ASSERT_EQ(b.commit(0, Bed::create_database("d")), Answer::committed);
    const auto create = Bed::create_table("d", table("t")), drop = Bed::drop_database("d");
    ASSERT_TRUE(one_of(create_first ? b.race(create, drop) : b.race(drop, create)));
    const auto& after = b.node(2).catalog;
    EXPECT_EQ(after.database("d").has_value(), after.table({"d", "t"}).has_value());
  }
}

// The node cut off at each step of a CREATE TABLE: what its client is told is
// so, and once settled, with that client long answered, its catalog holds what
// the range does.
TEST(CatalogDdlSim, AnUnknownCreateIsSettledToWhatTheRangeHolds) {
  Bed b;
  ASSERT_EQ(b.commit(0, Bed::create_database("d")), Answer::committed);
  size_t unknown = 0;
  for (uint64_t ms = 0; ms < 16; ++ms) {
    SCOPED_TRACE(ms);
    const TableName name{"d", "t" + std::to_string(ms)};
    auto& world = b.ranges.world;
    world.sim().after(ms, [&] {
      world.cluster().block(1, 0);
      world.cluster().block(2, 0);
    });
    std::optional<Answer> told;
    b.start(0, Bed::create_table("d", table(name.name)), told);
    ASSERT_TRUE(b.run_until([&] { return told.has_value(); }));
    // Past the cut, had the commit ended before it.
    world.settle();
    world.cluster().unblock_all();
    ASSERT_TRUE(b.run_until([&] { return b.node(0).commits.unsettled() == 0; }));
    b.nodes.erase(2);
    const auto mine = b.node(0).catalog.table(name), theirs = b.node(2).catalog.table(name);
    ASSERT_EQ(mine.has_value(), theirs.has_value());
    if (mine) {
      EXPECT_EQ(mine->id, theirs->id);
    }
    if (told == Answer::committed) {
      EXPECT_TRUE(mine);
    }
    EXPECT_NE(told, Answer::refused) << "no rival made it";
    if (told == Answer::unavailable) {
      EXPECT_FALSE(mine);
    }
    unknown += told == Answer::unknown;
  }
  // The cut fell where nobody could tell, or the test showed nothing.
  EXPECT_GT(unknown, 0u);
}

}  // namespace
}  // namespace kvasir::catalog
