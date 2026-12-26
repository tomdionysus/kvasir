//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dannan/agree/caspaxos.h"
#include "dannan/test/fixtures/recording_sink.h"
#include "kvasir/server/storage.h"
#include "kvasir/test/counting_ids.h"
#include "kvasir/test/cross_range_world.h"
#include "kvasir/test/fake_events.h"

// Several nodes' storages over one cluster: each a whole server::Storage, on
// Dannan's own agreement in its simulator.
namespace kvasir::server {
namespace {

using Answer = txn::Commits::Answer;
using Changed = catalog::Catalog::Changed;
using World = txn::cross_range::World;

catalog::Table table(const std::string& name) {
  catalog::Table t;
  t.name = name;
  t.columns.push_back({});
  t.columns[0].name = "a";
  return t;
}

struct Bed {
  struct Clock final : dannan::contract::WallClock {
    explicit Clock(World& of) : world(of) {}
    uint64_t unix_ms() const noexcept override { return world.sim().now_ms(); }
    World& world;
  };
  // Goes in reverse: the storage before what it is over.
  struct Node {
    test::FakeEvents events;
    std::unique_ptr<txn::AgreementRegisters> registers;
    std::unique_ptr<Storage> storage;
    // Why the opening was refused, once it was told.
    std::optional<std::optional<std::string>> opened;
  };
  // A commit under way, or how it ended.
  struct Told {
    std::optional<Answer> answer;
  };
  using Write = std::function<void(Storage&, txn::Transaction&)>;

  explicit Bed(size_t size = 3) : world(1, World::faults(), size) { world.with_slots(dannan::agree::default_slots); }

  // Every node is stopped, and what it was owed run to its end, before any goes.
  ~Bed() {
    for (auto& [at, node] : nodes) node->storage->stop();
    run_for(30'000);
  }

  boost::asio::any_io_executor executor() { return world.sim().io.get_executor(); }
  bool run_until(const std::function<bool()>& done) {
    world.sim().run_until(done, 1'000'000);
    return done();
  }
  void run_for(uint64_t ms) {
    bool passed = false;
    world.sim().after(ms, [&passed] { passed = true; });
    ASSERT_TRUE(run_until([&passed] { return passed; }));
  }

  // Its opening is under way.
  void begin(size_t at) {
    auto& one = nodes[at];
    one = std::make_unique<Node>();
    one->events.several = world.cluster().size() > 1;
    one->registers = world.registers(at);
    one->storage = std::make_unique<Storage>(
        Storage::Parts{*one->registers, executor(), clock,
                       [this](std::chrono::milliseconds after, std::function<void()> then) { return world.sim().schedule_cancel(after, std::move(then)); },
                       one->events, new_id, dannan::status::ScopedLogger(log, "storage")});
    one->storage->open([node = one.get()](std::optional<std::string> refused) { node->opened = std::move(refused); });
  }
  void start(std::initializer_list<size_t> which) {
    for (const auto at : which) begin(at);
    for (const auto at : which) {
      ASSERT_TRUE(run_until([&] { return nodes.at(at)->opened.has_value(); })) << at;
      ASSERT_EQ(*nodes.at(at)->opened, std::nullopt) << at;
    }
  }
  Storage& storage(size_t at) { return *nodes.at(at)->storage; }

  // From now on nothing of the node reaches another, nor of another it.
  void cut(size_t at) {
    for (size_t other = 0; other < world.cluster().size(); ++other)
      if (other != at) {
        world.cluster().block(at, other);
        world.cluster().block(other, at);
      }
  }
  // The node stops, what it was owed run to its end first, and its acceptor keeps
  // what was durable. Cut off before, it is to the others as though its power went.
  void stop(size_t at) {
    storage(at).stop();
    run_for(30'000);
    nodes.erase(at);
    world.cluster().crash(at);
  }
  void start_again(size_t at) {
    world.cluster().restart(at);
    start({at});
  }

  // The table's identity as node `at` knows it, its rows read there.
  txn::TableId id(size_t at, const std::string& name) {
    const auto known = storage(at).catalog().table({"d", name});
    if (!known) {
      ADD_FAILURE() << "node " << at << " knows no table " << name;
      return {};
    }
    if (storage(at).rows().is_unread(known->id)) {
      std::optional<txn::Tables::Answer> told;
      storage(at).tables().read(known->id, executor(), [&told](txn::Tables::Answer answer, const std::string&) { told = answer; });
      EXPECT_TRUE(run_until([&told] { return told.has_value(); }));
      EXPECT_EQ(told, txn::Tables::Answer::read) << "node " << at << ", table " << name;
    }
    return known->id;
  }
  // The value of row `key` as node `at` holds it, or "none".
  std::string value(size_t at, const std::string& name, const std::string& key) {
    const auto table = id(at, name);
    if (storage(at).rows().is_unread(table)) return "unread";
    const auto row = storage(at).rows().latest(table, key);
    return row ? row->row.at(0).value_or("NULL") : "none";
  }

  std::shared_ptr<Told> send(size_t at, const Write& write) {
    auto told = std::make_shared<Told>();
    auto t = std::make_unique<txn::Transaction>(storage(at).rows().begin());
    write(storage(at), *t);
    storage(at).commits().commit(std::move(t), executor(), [told](Answer answer, const std::string&) { told->answer = answer; });
    return told;
  }
  // Told, and every commit of the node settled.
  std::optional<Answer> end(size_t at, const std::shared_ptr<Told>& told) {
    EXPECT_TRUE(run_until([&] { return told->answer && storage(at).commits().unsettled() == 0; })) << "node " << at;
    return told->answer;
  }
  std::optional<Answer> commit(size_t at, const Write& write) { return end(at, send(at, write)); }

  static Write database(const std::string& name) {
    return [name](Storage& s, txn::Transaction& t) {
      uint64_t holder = 0;
      ASSERT_EQ(s.catalog().create_database(t, {name, "utf8mb4", "utf8mb4_bin"}, holder), Changed::done);
    };
  }
  static Write make(const std::string& name) {
    return [name](Storage& s, txn::Transaction& t) {
      uint64_t holder = 0;
      ASSERT_EQ(s.catalog().create_table(t, "d", table(name), holder), Changed::done);
    };
  }
  // A row `key` in each of the tables, which the node has read.
  static Write insert(std::vector<std::string> names, const std::string& key, const std::string& value) {
    return [names = std::move(names), key, value](Storage& s, txn::Transaction& t) {
      for (const auto& name : names)
        ASSERT_EQ(s.rows().insert(t, s.catalog().table({"d", name})->id, key, {}, txn::Row{value}, nullptr), txn::Store::Inserted::inserted);
    };
  }
  // Whether an intent lies in the table's range, as the others agree it with node `at`.
  bool held(size_t at, txn::TableId table) {
    std::optional<txn::Registers::Told> told;
    nodes.at(at)->registers->read(Storage::home(table), std::chrono::seconds(2), [&told](txn::Registers::Told as) { told = std::move(as); });
    EXPECT_TRUE(run_until([&told] { return told.has_value(); }));
    if (!told || !told->committed || !told->value) {
      ADD_FAILURE() << "a range could not be read: " << (told ? told->why : "");
      return false;
    }
    const auto state = txn::decode_range(*told->value);
    return std::any_of(state.rows.begin(), state.rows.end(), [](const auto& row) { return row.second.intent.has_value(); });
  }
  // The next AUTO_INCREMENT value of the table on node `at`, or its next hidden row id,
  // drawn first where the node has none.
  uint64_t next(size_t at, const std::string& name, bool hidden) {
    const auto table = id(at, name);
    auto& rows = storage(at).rows();
    for (int asked = 0; asked < 5; ++asked) {
      try {
        return hidden ? rows.next_row_id(table) : rows.reserve_auto(table, 1, 1);
      } catch (const txn::TableUnread&) {
        std::optional<txn::Tables::Answer> told;
        storage(at).tables().read(table, executor(), [&told](txn::Tables::Answer answer, const std::string&) { told = answer; });
        EXPECT_TRUE(run_until([&told] { return told.has_value(); }));
        EXPECT_EQ(told, txn::Tables::Answer::read);
      }
    }
    ADD_FAILURE() << "node " << at << " has no value to give";
    return 0;
  }
  static Write update(const std::string& name, const std::string& key, const std::string& value) {
    return [name, key, value](Storage& s, txn::Transaction& t) {
      ASSERT_EQ(s.rows().update(t, s.catalog().table({"d", name})->id, key, key, {}, txn::Row{value}, nullptr), txn::Store::Inserted::inserted);
    };
  }
  // Database d with tables t and u, whose ranges are in two slots, made by node 0;
  // then the others, started after, and both tables read on each.
  void set_up(std::initializer_list<size_t> others) {
    start({0});
    ASSERT_EQ(commit(0, database("d")), Answer::committed);
    ASSERT_EQ(commit(0, make("t")), Answer::committed);
    ASSERT_EQ(commit(0, make("u")), Answer::committed);
    ASSERT_NE(Storage::home(id(0, "t")).slot, Storage::home(id(0, "u")).slot);
    start(others);
    for (const auto at : others)
      for (const char* name : {"t", "u"}) id(at, name);
  }

  std::shared_ptr<dannan::test::RecordingSink> log = std::make_shared<dannan::test::RecordingSink>();
  World world;
  Clock clock{world};
  // One for all of them: no two nodes draw one identity.
  const txn::NewId new_id = test::counting_ids();
  std::map<size_t, std::unique_ptr<Node>> nodes;
};

// The same work on a cluster of one and of three: what the first node commits is
// there on the last, and on every one started again.
class ServerStorageOfAnySize : public ::testing::TestWithParam<size_t> {};
INSTANTIATE_TEST_SUITE_P(Nodes, ServerStorageOfAnySize, ::testing::Values(1, 3));

TEST_P(ServerStorageOfAnySize, WhatIsCommittedIsThereOnEveryNode) {
  Bed b(GetParam());
  const size_t last = GetParam() - 1;
  b.set_up({});
  ASSERT_EQ(b.commit(0, Bed::insert({"t", "u"}, "k", "1")), Answer::committed);
  ASSERT_EQ(b.commit(0, Bed::update("t", "k", "2")), Answer::committed);
  if (last != 0) b.start({last});
  EXPECT_EQ(b.value(last, "t", "k"), "2");
  EXPECT_EQ(b.value(last, "u", "k"), "1");
  ASSERT_EQ(b.commit(last, Bed::update("u", "k", "3")), Answer::committed);
  for (size_t at = 0; at <= last; ++at) {
    if (b.nodes.contains(at)) b.stop(at);
    b.start_again(at);
    EXPECT_EQ(b.value(at, "t", "k"), "2") << at;
    EXPECT_EQ(b.value(at, "u", "k"), "3") << at;
  }
}

// Nobody goes first: each finds no catalog, and there is one.
TEST(ServerStorageNodes, NodesThatFirstStartTogetherHaveOneCatalog) {
  Bed b;
  b.start({0, 1, 2});
  ASSERT_EQ(b.commit(0, Bed::database("d")), Answer::committed);
  ASSERT_EQ(b.commit(1, Bed::database("d")), Answer::refused);
  EXPECT_TRUE(b.storage(1).catalog().database("d"));
  // Refused, it holds the other's, and goes on from there.
  ASSERT_EQ(b.commit(1, Bed::make("t")), Answer::committed);
  b.stop(2);
  b.start_again(2);
  EXPECT_TRUE(b.storage(2).catalog().table({"d", "t"}));
}

// Two transactions never both commit writes to one row unseen by each other.
TEST(ServerStorageNodes, TwoNodesThatWriteOneRowNeverBothCommit) {
  Bed b;
  b.set_up({1});
  std::map<std::string, std::string> kept;
  for (uint64_t ms = 0; ms < 12; ++ms) {
    SCOPED_TRACE(ms);
    const auto key = "k" + std::to_string(ms);
    const auto first = b.send(0, Bed::insert({"t"}, key, "of 0"));
    b.run_for(ms);
    const auto second = b.send(1, Bed::insert({"t"}, key, "of 1"));
    const auto one = b.end(0, first), other = b.end(1, second);
    ASSERT_TRUE((one == Answer::committed && other == Answer::refused) || (one == Answer::refused && other == Answer::committed));
    kept[key] = one == Answer::committed ? "of 0" : "of 1";
    // The one refused has the other's row.
    EXPECT_EQ(b.value(0, "t", key), kept[key]);
    EXPECT_EQ(b.value(1, "t", key), kept[key]);
  }
  b.start({2});
  for (const auto& [key, value] : kept) EXPECT_EQ(b.value(2, "t", key), value) << key;
}

// Concurrent inserts into one table are never refused for the values they are given,
// AUTO_INCREMENT's or the hidden row ids of a table with no primary key.
TEST(ServerStorageNodes, TwoNodesThatInsertAtOnceBothCommit) {
  for (const bool hidden : {false, true}) {
    SCOPED_TRACE(hidden);
    Bed b;
    b.set_up({1});
    std::set<uint64_t> given;
    // More than one draw of each node.
    for (int round = 0; round < 12; ++round) {
      const auto one = b.next(0, "t", hidden), other = b.next(1, "t", hidden);
      const auto first = b.send(0, Bed::insert({"t"}, std::to_string(one), "of 0"));
      const auto second = b.send(1, Bed::insert({"t"}, std::to_string(other), "of 1"));
      EXPECT_EQ(b.end(0, first), Answer::committed) << round;
      EXPECT_EQ(b.end(1, second), Answer::committed) << round;
      given.insert({one, other});
    }
    EXPECT_EQ(given.size(), 24u);
    // One started again gives none that was given.
    b.stop(1);
    b.start_again(1);
    EXPECT_TRUE(given.insert(b.next(1, "t", hidden)).second);
  }
}

// A cluster of one is no worse for what several need: no value is skipped, not even
// where it is started again.
TEST(ServerStorageNodes, ANodeAloneSkipsNoValue) {
  Bed b(1);
  b.set_up({});
  for (uint64_t value = 1; value <= 4; ++value) {
    ASSERT_EQ(b.next(0, "t", false), value);
    ASSERT_EQ(b.next(0, "t", true), value);
    ASSERT_EQ(b.commit(0, Bed::insert({"t"}, std::to_string(value), "x")), Answer::committed);
    if (value != 2) continue;
    b.stop(0);
    b.start_again(0);
  }
}

// Three nodes add one to one counter, each from what it read, and again when
// refused: no addition a client was told of is lost.
TEST(ServerStorageNodes, NoNodesAdditionIsLost) {
  Bed b;
  b.set_up({1, 2});
  ASSERT_EQ(b.commit(0, Bed::insert({"t"}, "n", "0")), Answer::committed);
  // The others have not the row until it is read again there.
  for (size_t at : {1, 2}) {
    b.stop(at);
    b.start_again(at);
    ASSERT_EQ(b.value(at, "t", "n"), "0");
  }
  int added = 0;
  for (int round = 0; round < 8; ++round) {
    std::vector<std::shared_ptr<Bed::Told>> told;
    for (size_t at = 0; at < 3; ++at) told.push_back(b.send(at, Bed::update("t", "n", std::to_string(std::stoi(b.value(at, "t", "n")) + 1))));
    for (size_t at = 0; at < 3; ++at) added += b.end(at, told[at]) == Answer::committed;
    // One of them was first each time.
    ASSERT_EQ(added, round + 1);
    for (size_t at = 0; at < 3; ++at) ASSERT_EQ(b.value(at, "t", "n"), std::to_string(added)) << at;
  }
}

// One node drops a table as another writes to it. A write told as made is there or
// went with the table; a table dropped is gone for every node, and takes no write.
TEST(ServerStorageNodes, ATableDroppedOnOneNodeTakesNoWriteFromAnother) {
  Bed b;
  b.set_up({1});
  std::map<std::string, std::string> kept;
  size_t dropped = 0;
  for (uint64_t ms = 0; ms < 16; ++ms) {
    SCOPED_TRACE(ms);
    const auto name = "x" + std::to_string(ms);
    ASSERT_EQ(b.commit(0, Bed::make(name)), Answer::committed);
    b.stop(1);
    b.start_again(1);
    b.id(1, name);
    const auto drop = b.send(0, [&name](Storage& s, txn::Transaction& t) {
      uint64_t holder = 0;
      std::vector<catalog::TableName> missing;
      ASSERT_EQ(s.catalog().drop_tables(t, {{"d", name}}, false, missing, holder), Changed::done);
    });
    b.run_for(ms);
    const auto write = b.send(1, Bed::insert({name}, "k", "of 1"));
    const auto gone = b.end(0, drop), written = b.end(1, write);
    if (gone == Answer::committed) {
      ++dropped;
      EXPECT_FALSE(b.storage(0).catalog().table({"d", name}));
    } else {
      // Only the other's write stood in its way.
      EXPECT_EQ(gone, Answer::refused);
      EXPECT_EQ(written, Answer::committed);
      kept[name] = "of 1";
    }
  }
  EXPECT_GT(dropped, 0u);
  b.start({2});
  for (uint64_t ms = 0; ms < 16; ++ms) {
    const auto name = "x" + std::to_string(ms);
    ASSERT_EQ(b.storage(2).catalog().table({"d", name}).has_value(), kept.contains(name)) << name;
    if (kept.contains(name)) {
      EXPECT_EQ(b.value(2, name, "k"), "of 1") << name;
    }
  }
}

// Two nodes write the same two rows of two tables at once: on every node both are
// one node's, or neither is there.
TEST(ServerStorageNodes, ACommitOverTwoTablesIsWholeOnEveryNode) {
  Bed b;
  b.set_up({1});
  std::map<std::string, std::string> kept;
  for (uint64_t ms = 0; ms < 16; ++ms) {
    SCOPED_TRACE(ms);
    const auto key = "k" + std::to_string(ms);
    const auto first = b.send(0, Bed::insert({"t", "u"}, key, "of 0"));
    b.run_for(ms);
    const auto second = b.send(1, Bed::insert({"t", "u"}, key, "of 1"));
    const auto one = b.end(0, first), other = b.end(1, second);
    ASSERT_FALSE(one == Answer::committed && other == Answer::committed);
    kept[key] = one == Answer::committed ? "of 0" : other == Answer::committed ? "of 1" : "";
  }
  b.start({2});
  for (const auto& [key, value] : kept)
    for (size_t at = 0; at < 3; ++at) {
      EXPECT_EQ(b.value(at, "t", key), b.value(at, "u", key)) << key << " on " << at;
      if (!value.empty()) {
        EXPECT_EQ(b.value(at, "t", key), value) << key << " on " << at;
      }
    }
}

// A node's power goes at each moment of a commit over two tables. The others go on
// at once; what it left is whole or not there, and there if its client was told so;
// and it finds the same when it is back.
TEST(ServerStorageNodes, ANodeThatDiesInItsCommitLeavesItWholeAndTheOthersGoOn) {
  constexpr uint64_t bound = 100;
  bool ended = false;
  size_t whole = 0, none = 0;
  for (uint64_t ms = 0; !ended; ++ms) {
    ASSERT_LT(ms, bound);
    SCOPED_TRACE(ms);
    Bed b;
    b.set_up({1});
    const auto dying = b.send(0, Bed::insert({"t", "u"}, "k", "of 0"));
    b.run_for(ms);
    ended = dying->answer.has_value();
    b.cut(0);
    ASSERT_EQ(b.commit(1, Bed::insert({"t", "u"}, "j", "of 1")), Answer::committed);
    b.stop(0);
    b.start({2});
    const auto left = b.value(2, "t", "k");
    EXPECT_EQ(b.value(2, "u", "k"), left);
    if (dying->answer == Answer::committed) {
      EXPECT_EQ(left, "of 0");
    }
    left == "none" ? ++none : ++whole;
    b.world.cluster().unblock_all();
    b.start_again(0);
    for (const char* name : {"t", "u"}) {
      EXPECT_EQ(b.value(0, name, "k"), left);
      EXPECT_EQ(b.value(0, name, "j"), "of 1");
    }
  }
  // It fell on both sides of the decision, or the test showed nothing.
  EXPECT_GT(whole, 0u);
  EXPECT_GT(none, 0u);
}

// What a node that died left in two ranges is finished by the others' own sweeps, it
// still down and nobody asking for the rows; once it is back nothing of it is left.
TEST(ServerStorageNodes, WhatADeadNodeLeftIsFinishedUnasked) {
  constexpr uint64_t bound = 100;
  const txn::Sweeper::Settings times;
  bool ended = false;
  size_t decided = 0, undecided = 0;
  for (uint64_t ms = 0; !ended; ++ms) {
    ASSERT_LT(ms, bound);
    SCOPED_TRACE(ms);
    Bed b;
    b.set_up({1, 2});
    const auto t = b.id(1, "t"), u = b.id(1, "u");
    const auto dying = b.send(0, Bed::insert({"t", "u"}, "k", "of 0"));
    b.run_for(ms);
    ended = dying->answer.has_value();
    b.cut(0);
    // What was on its way lands.
    b.run_for(100);
    // Of those it died in, the ones that left both rows held.
    if (!b.held(1, t) || !b.held(1, u)) continue;
    // The first sweep, or where it came too soon for an undecided one, the next.
    b.run_for(static_cast<uint64_t>((times.soon + times.again + 2 * times.deadline).count()));
    ASSERT_FALSE(b.held(1, t));
    ASSERT_FALSE(b.held(1, u));
    b.stop(0);
    b.stop(2);
    b.start_again(2);
    const auto left = b.value(2, "t", "k");
    EXPECT_EQ(b.value(2, "u", "k"), left);
    left == "none" ? ++undecided : ++decided;
    b.world.cluster().unblock_all();
    b.start_again(0);
    b.run_for(static_cast<uint64_t>((times.again + 2 * times.deadline).count()));
    for (size_t at = 0; at < 3; ++at) {
      std::optional<txn::Registers::Swept> swept;
      b.nodes.at(at)->registers->sweep([](dannan::agree::Slot, const dannan::agree::TxnId&, dannan::agree::TxnState, uint64_t,
                                          std::function<void(std::string)> done) { done("a transaction was left"); },
                                       times.deadline, [&swept](txn::Registers::Swept as) { swept = std::move(as); });
      ASSERT_TRUE(b.run_until([&swept] { return swept.has_value(); }));
      EXPECT_TRUE(swept->whole) << at << ": " << swept->why;
      EXPECT_EQ(swept->left, 0u) << at << ": " << swept->why;
      EXPECT_EQ(swept->finished, 0u) << at;
    }
  }
  // It died on both sides of the decision, or the test showed nothing.
  EXPECT_GT(decided, 0u);
  EXPECT_GT(undecided, 0u);
}

// The minority's side: with no majority in reach no commit is told as made, and
// what came of it is one thing everywhere once the others are back.
TEST(ServerStorageNodes, ANodeWithNoMajorityInReachTellsNoCommitAsMade) {
  Bed b;
  b.set_up({1});
  b.cut(0);
  const auto alone = b.send(0, Bed::insert({"t"}, "k", "of 0"));
  ASSERT_TRUE(b.run_until([&] { return alone->answer.has_value(); }));
  EXPECT_TRUE(alone->answer == Answer::unavailable || alone->answer == Answer::unknown);
  // The two that reach each other are a majority, and write the same row.
  ASSERT_EQ(b.commit(1, Bed::insert({"t"}, "k", "of 1")), Answer::committed);
  b.world.cluster().unblock_all();
  b.end(0, alone);
  // Its own row went nowhere: a write to it is refused, or it has the other's already.
  if (b.value(0, "t", "k") == "none") {
    ASSERT_EQ(b.commit(0, Bed::insert({"t"}, "k", "of 0")), Answer::refused);
  }
  b.start({2});
  for (size_t at = 0; at < 3; ++at) EXPECT_EQ(b.value(at, "t", "k"), "of 1") << at;
}

}  // namespace
}  // namespace kvasir::server
