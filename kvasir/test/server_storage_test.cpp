//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/storage.h"

#include <gtest/gtest.h>

#include "dannan/agree/memory_store.h"
#include "dannan/test/fixtures/recording_sink.h"
#include "dannan/test/fixtures/sim/world.h"

namespace kvasir::server {
namespace {

using Answer = txn::Commits::Answer;
using Changed = catalog::Catalog::Changed;
namespace sim = dannan::test::sim;

struct WorldWallClock final : dannan::contract::WallClock {
  explicit WorldWallClock(const sim::World& of) : world(of) {}
  uint64_t unix_ms() const noexcept override { return world.now_ms(); }
  const sim::World& world;
};

catalog::Table table(const std::string& name) {
  catalog::Table t;
  t.name = name;
  t.columns.push_back({});
  t.columns[0].name = "a";
  return t;
}

// One node on the simulator's clock, started any number of times over the
// acceptors it has.
struct Bed {
  explicit Bed(bool may_vote = true) : acceptors(std::make_shared<dannan::agree::MemoryStore>(world.io.get_executor(), may_vote)) {}

  // Why it was refused, or nothing.
  std::optional<std::string> start() {
    // The last start's waits are not run: its node is gone.
    if (storage) storage->stop();
    ++started;
    world.run_until([] { return false; }, 1000);
    storage.reset();
    ++epoch.bytes[0];
    storage = std::make_unique<Storage>(Storage::Parts{self, epoch, acceptors, world.io.get_executor(), time, clock,
                                                       [this](std::chrono::milliseconds after, std::function<void()> then) {
                                                         world.after(static_cast<uint64_t>(after.count()), [this, mine = started, then = std::move(then)] {
                                                           if (mine == started) then();
                                                         });
                                                       },
                                                       dannan::status::ScopedLogger(log, "storage")});
    std::optional<std::string> refused;
    bool told = false;
    storage->open([&](std::optional<std::string> why) {
      told = true;
      refused = std::move(why);
    });
    EXPECT_FALSE(told) << "told inline";
    EXPECT_TRUE(world.run_until([&] { return told; }, 1'000'000));
    return refused;
  }
  std::optional<Answer> commit(const std::function<void(txn::Transaction&)>& write) {
    auto t = std::make_unique<txn::Transaction>(storage->rows().begin());
    write(*t);
    std::optional<Answer> told;
    storage->commits().commit(std::move(t), world.io.get_executor(), [&](Answer answer) { told = answer; });
    world.run_until([&] { return told && storage->commits().unsettled() == 0; }, 1'000'000);
    return told;
  }
  std::optional<Answer> make(const std::string& name) {
    return commit([&](txn::Transaction& t) {
      uint64_t holder = 0;
      ASSERT_EQ(storage->catalog().create_table(t, "d", table(name), holder), Changed::done);
    });
  }

  std::shared_ptr<dannan::test::RecordingSink> log = std::make_shared<dannan::test::RecordingSink>();
  size_t started = 0;
  sim::World world{1};
  sim::Time time{world};
  WorldWallClock clock{world};
  dannan::identity::NodeId self = dannan::identity::NodeId::random(), epoch = dannan::identity::NodeId::random();
  std::shared_ptr<dannan::agree::MemoryStore> acceptors;
  std::unique_ptr<Storage> storage;
};

// What was answered as committed is there for the node started again, on the
// acceptors alone.
TEST(ServerStorage, WhatWasCommittedIsThereWhenItIsStartedAgain) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  ASSERT_EQ(b.commit([&](txn::Transaction& t) {
              uint64_t holder = 0;
              ASSERT_EQ(b.storage->catalog().create_database(t, {"d", "utf8mb4", "utf8mb4_bin"}, holder), Changed::done);
            }),
            Answer::committed);
  ASSERT_EQ(b.make("t"), Answer::committed);
  ASSERT_EQ(b.make("u"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id, u = b.storage->catalog().table({"d", "u"})->id;
  ASSERT_EQ(b.start(), std::nullopt);
  ASSERT_TRUE(b.storage->catalog().table({"d", "t"}) && b.storage->catalog().table({"d", "u"}));
  EXPECT_EQ(b.storage->catalog().table({"d", "t"})->id, t);
  EXPECT_EQ(b.storage->catalog().table({"d", "u"})->id, u);
  // And it goes on: the ballots of the last start refuse nothing.
  EXPECT_EQ(b.make("v"), Answer::committed);
}

// MySQL 8.4, 17.6.1.6: the counter is kept through a restart, so that a value
// is not given again though the row that had it is deleted; TRUNCATE TABLE
// starts it over.
TEST(ServerStorage, NoAutoIncrementValueIsGivenAgainAfterARestart) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  ASSERT_EQ(b.commit([&](txn::Transaction& t) {
              uint64_t holder = 0;
              ASSERT_EQ(b.storage->catalog().create_database(t, {"d", "utf8mb4", "utf8mb4_bin"}, holder), Changed::done);
            }),
            Answer::committed);
  ASSERT_EQ(b.make("t"), Answer::committed);
  const auto id = b.storage->catalog().table({"d", "t"})->id;
  ASSERT_EQ(b.commit([&](txn::Transaction& t) {
              auto& rows = b.storage->rows();
              ASSERT_EQ(rows.reserve_auto(id, 1, 3), 1u);
              ASSERT_EQ(rows.next_row_id(id), 1u);
              ASSERT_EQ(rows.insert(t, id, "a", {}, txn::Row{"1"}, nullptr), txn::Store::Inserted::inserted);
              ASSERT_EQ(rows.insert(t, id, "c", {}, txn::Row{"3"}, nullptr), txn::Store::Inserted::inserted);
            }),
            Answer::committed);
  ASSERT_EQ(b.commit([&](txn::Transaction& t) { ASSERT_TRUE(b.storage->rows().remove(t, id, "c")); }), Answer::committed);
  ASSERT_EQ(b.start(), std::nullopt);
  EXPECT_EQ(b.storage->rows().next_auto(id, 1), 4u);
  EXPECT_EQ(b.storage->rows().next_row_id(id), 2u);
  ASSERT_EQ(b.commit([&](txn::Transaction& t) {
              uint64_t holder = 0;
              ASSERT_EQ(b.storage->catalog().truncate_table(t, {"d", "t"}, holder), Changed::done);
            }),
            Answer::committed);
  ASSERT_EQ(b.start(), std::nullopt);
  const auto after = b.storage->catalog().table({"d", "t"});
  ASSERT_TRUE(after);
  EXPECT_EQ(b.storage->rows().next_auto(after->id, after->auto_increment), 1u);
}

TEST(ServerStorage, AStoreThatMayNotVoteIsRefused) {
  Bed b(false);
  EXPECT_NE(b.start(), std::nullopt);
}

// A cluster's slots are fixed and its tables are not.
TEST(ServerStorage, TwoTablesInOneSlotHaveARangeEach) {
  const auto one = Storage::home(1), other = Storage::home(1 + dannan::agree::default_slots);
  EXPECT_EQ(one.slot, other.slot);
  EXPECT_NE(one.name, other.name);
}

}  // namespace
}  // namespace kvasir::server
