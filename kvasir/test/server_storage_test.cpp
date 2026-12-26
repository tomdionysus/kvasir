//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <algorithm>
#include <boost/asio/post.hpp>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dannan/agree/memory_store.h"
#include "dannan/test/fixtures/recording_sink.h"
#include "dannan/test/fixtures/sim/world.h"
#include "kvasir/catalog/catalog_codec.h"
#include "kvasir/server/alone.h"
#include "kvasir/server/storage.h"
#include "kvasir/test/counting_ids.h"
#include "kvasir/test/fake_events.h"

namespace kvasir::server {
namespace {

using Answer = txn::Commits::Answer;
using Changed = catalog::Catalog::Changed;
using dannan::agree::Bytes, dannan::agree::Held, dannan::agree::Name, dannan::agree::Slot;
namespace sim = dannan::test::sim;
using test::FakeEvents;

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

// A node's hold on its acceptors, which a power cut ends: once `cut_after`
// keeps have landed the next does not, and nothing is answered again.
class PoweredStore final : public dannan::agree::AcceptorStore {
 public:
  explicit PoweredStore(std::shared_ptr<dannan::agree::MemoryStore> of) : _of(std::move(of)) {}

  void cut_after(uint64_t keeps) { _left = keeps; }
  bool off() const { return _off; }

  using AcceptorStore::keep;
  void load(Slot slot, std::span<const Name> names, bool every, bool values, std::function<void(Held)> done) override {
    if (!_off) _of->load(slot, names, every, values, std::move(done));
  }
  void load_prefix(Slot slot, std::span<const uint8_t> prefix, std::function<void(Held)> done) override {
    if (!_off) _of->load_prefix(slot, prefix, std::move(done));
  }
  void load_page(Slot slot, std::span<const uint8_t> prefix, const std::optional<Name>& after, size_t limit, std::function<void(Held)> done) override {
    if (!_off) _of->load_page(slot, prefix, after, limit, std::move(done));
  }
  void keep(Slot slot, const Held& held, std::function<void(Kept)> done) override {
    if (_left && (*_left)-- == 0) _off = true;
    if (!_off) _of->keep(slot, held, std::move(done));
  }
  void value(Slot slot, const Name& name, const dannan::agree::Ballot& ballot, const std::optional<Bytes>& since, uint64_t offset, uint64_t length,
             std::function<void(std::optional<Fetched>)> done) override {
    if (!_off) _of->value(slot, name, ballot, since, offset, length, std::move(done));
  }
  bool ready() const override { return _of->ready(); }
  bool keeps_stamp_floor() const override { return _of->keeps_stamp_floor(); }
  void records(std::function<void(std::vector<std::pair<Slot, dannan::agree::SlotState>>)> done) override {
    if (!_off) _of->records(std::move(done));
  }
  void caught_up() override { _of->caught_up(); }

 private:
  const std::shared_ptr<dannan::agree::MemoryStore> _of;
  std::optional<uint64_t> _left;
  bool _off = false;
};

// One node on the simulator's clock, started any number of times over the
// acceptors it has.
struct Bed {
  explicit Bed(bool may_vote = true) : acceptors(std::make_shared<dannan::agree::MemoryStore>(world.io.get_executor(), may_vote)) {}

  // One on the acceptors, not yet open. The last goes first.
  void build() {
    if (storage) {
      // It goes once its executor runs nothing more, as a node's does: what the
      // agreement is still owed ends at its deadline.
      storage->stop();
      world.run_until([] { return false; }, 1'000'000);
      EXPECT_FALSE(world.step()) << "a stopped storage goes on";
      drop();
    }
    ++epoch.bytes[0];
    power = std::make_shared<PoweredStore>(acceptors);
    const dannan::contract::Schedule schedule = [this](std::chrono::milliseconds after, std::function<void()> then) {
      auto held = std::make_shared<const char>();
      waits.emplace_back(after, held);
      return world.schedule_cancel(after, [held, then = std::move(then)] { then(); });
    };
    alone = std::make_unique<Alone>(Alone::Parts{self, epoch, power, world.io.get_executor(), time, clock, schedule});
    storage = std::make_unique<Storage>(
        Storage::Parts{alone->registers(), world.io.get_executor(), clock, schedule, events, new_id, dannan::status::ScopedLogger(log, "storage")});
  }
  // As a node lets go of them.
  void drop() {
    storage.reset();
    alone.reset();
  }
  // How many waits are on the clock, or of them how many `after` long: neither
  // run nor cancelled, either of which lets go of what they held.
  size_t live(std::optional<std::chrono::milliseconds> after = {}) const {
    return static_cast<size_t>(
        std::count_if(waits.begin(), waits.end(), [&](const auto& one) { return !one.second.expired() && one.first == after.value_or(one.first); }));
  }
  // Why it was refused, or nothing.
  std::optional<std::string> start() {
    build();
    if (auto why = alone->refused()) return why;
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
    storage->commits().commit(std::move(t), world.io.get_executor(), [&](Answer answer, const std::string&) { told = answer; });
    world.run_until([&] { return told && storage->commits().unsettled() == 0; }, 1'000'000);
    return told;
  }
  // The set of `slot` was formed again, or any may have been.
  void formed_again(std::optional<Slot> slot) {
    ASSERT_TRUE(events.told);
    using What = txn::ClusterEvents::Event::What;
    events.told(slot ? txn::ClusterEvents::Event{What::formed_again, *slot} : txn::ClusterEvents::Event{What::any_formed_again});
  }
  void standing_changed() {
    ASSERT_TRUE(events.told);
    events.told({txn::ClusterEvents::Event::What::standing});
  }
  // Has the table's rows read, as the first statement that needs them does.
  std::optional<txn::Tables::Answer> read(txn::TableId id) {
    std::optional<txn::Tables::Answer> told;
    storage->tables().read(id, world.io.get_executor(), [&](txn::Tables::Answer answer, const std::string&) { told = answer; });
    world.run_until([&] { return told.has_value(); }, 1'000'000);
    return told;
  }
  void make_database() {
    ASSERT_EQ(commit([&](txn::Transaction& t) {
                uint64_t holder = 0;
                ASSERT_EQ(storage->catalog().create_database(t, {"d", "utf8mb4", "utf8mb4_bin"}, holder), Changed::done);
              }),
              Answer::committed);
  }
  // A row "k" for `t` in tables t and u, whose ranges are in two slots.
  void write_both(txn::Transaction& t) {
    for (const char* name : {"t", "u"})
      ASSERT_EQ(storage->rows().insert(t, storage->catalog().table({"d", name})->id, "k", {}, txn::Row{"1"}, nullptr), txn::Store::Inserted::inserted);
  }
  std::optional<Answer> make(const std::string& name) {
    return commit([&](txn::Transaction& t) {
      uint64_t holder = 0;
      ASSERT_EQ(storage->catalog().create_table(t, "d", table(name), holder), Changed::done);
    });
  }

  std::shared_ptr<dannan::test::RecordingSink> log = std::make_shared<dannan::test::RecordingSink>();
  std::vector<std::pair<std::chrono::milliseconds, std::weak_ptr<const char>>> waits;
  sim::World world{1};
  sim::Time time{world};
  WorldWallClock clock{world};
  dannan::identity::NodeId self = dannan::identity::NodeId::random(), epoch = dannan::identity::NodeId::random();
  std::shared_ptr<dannan::agree::MemoryStore> acceptors;
  // Of every start: what one gave is not given again.
  const txn::NewId new_id = test::counting_ids();
  FakeEvents events;
  // This start's hold on them.
  std::shared_ptr<PoweredStore> power;
  std::unique_ptr<Alone> alone;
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
  ASSERT_EQ(b.read(id), txn::Tables::Answer::read);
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
  ASSERT_EQ(b.read(after->id), txn::Tables::Answer::read);
  EXPECT_EQ(b.storage->rows().next_auto(after->id, after->auto_increment), 1u);
}

// The power goes after each write a commit of two ranges makes to the
// acceptors. Started again, the node opens with both rows or neither, and with
// both when the client was told so.
TEST(ServerStorage, ACommitOfTwoRangesCutOffIsWholeOrNotAtAll) {
  constexpr uint64_t bound = 100;
  bool cut = true;
  for (uint64_t keeps = 0; cut; ++keeps) {
    ASSERT_LT(keeps, bound);
    Bed b;
    ASSERT_EQ(b.start(), std::nullopt);
    b.make_database();
    ASSERT_EQ(b.make("t"), Answer::committed);
    ASSERT_EQ(b.make("u"), Answer::committed);
    const auto t = b.storage->catalog().table({"d", "t"})->id, u = b.storage->catalog().table({"d", "u"})->id;
    ASSERT_NE(Storage::home(t).slot, Storage::home(u).slot);
    auto writing = std::make_unique<txn::Transaction>(b.storage->rows().begin());
    b.write_both(*writing);
    std::optional<Answer> told;
    const auto power = b.power;
    power->cut_after(keeps);
    b.storage->commits().commit(std::move(writing), b.world.io.get_executor(), [&](Answer answer, const std::string&) { told = answer; });
    b.world.run_until([&] { return power->off() || told; }, 1'000'000);
    const bool committed = told == Answer::committed;
    ASSERT_EQ(b.start(), std::nullopt) << keeps;
    cut = power->off();
    ASSERT_EQ(b.read(t), txn::Tables::Answer::read) << keeps;
    ASSERT_EQ(b.read(u), txn::Tables::Answer::read) << keeps;
    EXPECT_EQ(b.storage->rows().keys(t), b.storage->rows().keys(u)) << keeps;
    if (committed) {
      EXPECT_EQ(b.storage->rows().keys(t), 1u) << keeps;
    }
    if (!cut) {
      EXPECT_TRUE(committed);
    }
  }
}

// The catalog names a table that nothing holds. The node opens, and every other
// table is served.
TEST(ServerStorage, ATableWhoseRowsAreLostLeavesTheOthersServed) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id;
  auto lost = table("lost");
  lost.id = 99;
  ASSERT_EQ(b.commit([&](txn::Transaction& w) {
    auto& rows = b.storage->rows();
    ASSERT_EQ(rows.insert(w, t, "k", {}, txn::Row{"1"}, nullptr), txn::Store::Inserted::inserted);
    ASSERT_EQ(rows.insert(w, catalog::catalog_table, catalog::table_key({"d", "lost"}), {}, txn::Row{catalog::encode_table(lost)}, nullptr),
              txn::Store::Inserted::inserted);
  }),
            Answer::committed);
  ASSERT_EQ(b.start(), std::nullopt);
  EXPECT_EQ(b.read(lost.id), txn::Tables::Answer::lost);
  EXPECT_THROW(b.storage->rows().keys(lost.id), txn::TableUnread);
  ASSERT_EQ(b.read(t), txn::Tables::Answer::read);
  EXPECT_TRUE(b.storage->rows().latest(t, "k"));
}

TEST(ServerStorage, OneStoppedAsATableIsReadLeavesNoWait) {
  const auto deadline = txn::LedgerTables::Settings{}.deadline;
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id;
  ASSERT_EQ(b.start(), std::nullopt);
  b.power->cut_after(0);
  std::optional<txn::Tables::Answer> told;
  b.storage->tables().read(t, b.world.io.get_executor(), [&](txn::Tables::Answer answer, const std::string&) { told = answer; });
  ASSERT_TRUE(b.world.run_until([&] { return b.live(deadline) == 1; }, 1000));
  b.storage->stop();
  EXPECT_EQ(b.live(deadline), 0u);
  b.world.run_until([&] { return told.has_value(); }, 1000);
  EXPECT_EQ(told, txn::Tables::Answer::unavailable);
  b.drop();
  EXPECT_EQ(b.live(), 0u);
}

// A commit on its way when the node stops is told that it may have been made.
TEST(ServerStorage, AStoppedStorageTellsItsCommits) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  ASSERT_EQ(b.make("u"), Answer::committed);
  auto writing = std::make_unique<txn::Transaction>(b.storage->rows().begin());
  b.write_both(*writing);
  std::optional<Answer> told;
  b.storage->commits().commit(std::move(writing), b.world.io.get_executor(), [&](Answer answer, const std::string&) { told = answer; });
  ASSERT_TRUE(b.world.run_until([&] { return b.storage->commits().unsettled() == 1; }, 1000));
  ASSERT_FALSE(told);
  b.storage->stop();
  b.world.run_until([&] { return told.has_value(); }, 1'000'000);
  EXPECT_EQ(told, Answer::unknown);
}

// Its commits' deadlines and its proposers' windows end when it is stopped, and
// the agreement's waits when it goes.
TEST(ServerStorage, AStoppedStorageLeavesNoWait) {
  const auto deadline = txn::LedgerCommits::Settings{}.deadline;
  const auto window = txn::RangeProposer::Settings{}.window;
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  auto writing = std::make_unique<txn::Transaction>(b.storage->rows().begin());
  uint64_t holder = 0;
  ASSERT_EQ(b.storage->catalog().create_database(*writing, {"d", "utf8mb4", "utf8mb4_bin"}, holder), Changed::done);
  b.storage->commits().commit(std::move(writing), b.world.io.get_executor(), [](Answer, const std::string&) {});
  ASSERT_TRUE(b.world.run_until([&] { return b.live(deadline) == 1 && b.live(window) == 1; }, 1000));
  b.storage->stop();
  EXPECT_EQ(b.live(deadline), 0u);
  EXPECT_EQ(b.live(window), 0u);
  b.drop();
  EXPECT_EQ(b.live(), 0u);
}

// What dead owners left is swept for from the opening on, and soon after an event of
// the cluster; not by a node that did not open, nor by one stopped.
TEST(ServerStorage, ItSweepsFromItsOpeningUntilItIsStopped) {
  const txn::Sweeper::Settings times;
  Bed b;
  b.build();
  bool told = false;
  b.storage->open([&](std::optional<std::string> refused) {
    told = true;
    EXPECT_EQ(refused, std::nullopt);
  });
  EXPECT_EQ(b.live(times.soon), 0u);
  ASSERT_TRUE(b.world.run_until([&] { return told; }, 1'000'000));
  EXPECT_EQ(b.live(times.soon), 1u);
  // It ends whole on a node of one, so the next is a long way off.
  ASSERT_TRUE(b.world.run_until([&] { return b.live(times.every) == 1; }, 1'000'000));
  EXPECT_EQ(b.live(times.soon), 0u);
  b.standing_changed();
  EXPECT_EQ(b.live(times.soon), 1u);
  EXPECT_EQ(b.live(times.every), 0u);
  b.storage->stop();
  EXPECT_EQ(b.live(times.soon), 0u);
  b.drop();
  EXPECT_EQ(b.live(), 0u);
}

TEST(ServerStorage, OneRefusedSweepsNothing) {
  Bed b;
  b.events.losses[Storage::home(catalog::catalog_table).slot] = "its disks are gone";
  ASSERT_TRUE(b.start());
  EXPECT_EQ(b.live(txn::Sweeper::Settings{}.soon), 0u);
}

TEST(ServerStorage, OneStoppedAsItOpensLeavesNoWait) {
  const auto pause = catalog::Opening::Settings{}.pause;
  Bed b;
  b.build();
  b.power->cut_after(0);
  bool told = false;
  b.storage->open([&](std::optional<std::string>) { told = true; });
  // Nothing answers: the catalog's read ends at its deadline, to be made again.
  ASSERT_TRUE(b.world.run_until([&] { return b.live(pause) == 1; }, 1'000'000));
  b.storage->stop();
  EXPECT_EQ(b.live(pause), 0u);
  b.drop();
  EXPECT_EQ(b.live(), 0u);
  EXPECT_FALSE(told);
}

// By its own reason, not as a catalog that could not be read.
TEST(ServerStorage, AStoreThatMayNotVoteIsRefused) {
  Bed b(false);
  EXPECT_EQ(b.start(), "the storage may not vote: it was lost, or was never made");
}

// Nor is it one that holds no catalog yet, to a storage opened over it all the same.
TEST(ServerStorage, AStoreThatMayNotVoteIsNotTakenForAnEmptyOne) {
  Bed b(false);
  b.build();
  std::optional<std::string> refused;
  b.storage->open([&](std::optional<std::string> why) { refused = std::move(why); });
  EXPECT_TRUE(b.world.run_until([&] { return refused.has_value(); }, 1'000'000));
  EXPECT_EQ(b.events.holds, 0u);
}

// What was held of the slot's tables may be more than the cluster now holds; the
// other slots' tables are as they were.
TEST(ServerStorage, ASetFormedAgainHasItsTablesReadAgainAndNoOthers) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  ASSERT_EQ(b.make("u"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id, u = b.storage->catalog().table({"d", "u"})->id;
  ASSERT_EQ(b.commit([&](txn::Transaction& w) { b.write_both(w); }), Answer::committed);
  auto& rows = b.storage->rows();
  ASSERT_NE(Storage::home(t).slot, Storage::home(u).slot);
  ASSERT_NE(Storage::home(t).slot, Storage::home(catalog::catalog_table).slot);
  b.formed_again(Storage::home(t).slot);
  EXPECT_TRUE(rows.is_unread(t));
  EXPECT_FALSE(rows.is_unread(u));
  EXPECT_FALSE(rows.is_unread(catalog::catalog_table));
  EXPECT_EQ(b.read(t), txn::Tables::Answer::read);
  EXPECT_TRUE(rows.latest(t, "k"));
}

// Founded over, or events missed: any set may have been formed again.
TEST(ServerStorage, AnEventThatNamesNoSlotHasEverythingReadAgain) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id;
  auto& rows = b.storage->rows();
  b.formed_again(std::nullopt);
  EXPECT_TRUE(rows.is_unread(t));
  EXPECT_THROW(b.storage->catalog().table({"d", "t"}), txn::TableUnread);
  EXPECT_EQ(b.read(catalog::catalog_table), txn::Tables::Answer::read);
  ASSERT_TRUE(b.storage->catalog().table({"d", "t"}));
  EXPECT_TRUE(rows.is_unread(t));
  EXPECT_EQ(b.read(t), txn::Tables::Answer::read);
  EXPECT_EQ(b.make("u"), Answer::committed);
}

// A definition the catalog lost with its old set: its rows are nobody's now.
TEST(ServerStorage, ATableTheCatalogLostIsDropped) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  ASSERT_EQ(b.make("u"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id, u = b.storage->catalog().table({"d", "u"})->id;
  auto& rows = b.storage->rows();
  ASSERT_EQ(b.commit([&](txn::Transaction& w) { ASSERT_TRUE(rows.remove(w, catalog::catalog_table, catalog::table_key({"d", "t"}))); }), Answer::committed);
  b.formed_again(Storage::home(catalog::catalog_table).slot);
  EXPECT_EQ(b.read(catalog::catalog_table), txn::Tables::Answer::read);
  const auto held = rows.tables();
  EXPECT_EQ(std::count(held.begin(), held.end(), t), 0);
  EXPECT_EQ(std::count(held.begin(), held.end(), u), 1);
}

// It is refused to whoever asks, never taken for a catalog with one table less,
// and an operator is told.
TEST(ServerStorage, ADamagedCatalogStaysUnreadAndIsLogged) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  auto& rows = b.storage->rows();
  ASSERT_EQ(b.commit([&](txn::Transaction& w) {
    ASSERT_EQ(rows.insert(w, catalog::catalog_table, catalog::table_key({"d", "t"}), {}, txn::Row{"not a table"}, nullptr), txn::Store::Inserted::inserted);
  }),
            Answer::committed);
  b.formed_again(Storage::home(catalog::catalog_table).slot);
  EXPECT_EQ(b.read(catalog::catalog_table), txn::Tables::Answer::lost);
  EXPECT_TRUE(rows.is_unread(catalog::catalog_table));
  EXPECT_EQ(b.log->count(dannan::status::LogLevel::error, "the catalog is damaged: "), 1u);
}

TEST(ServerStorage, ASetFormedAgainAsTheNodeOpensStopsNoOpening) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  b.build();
  bool told = false;
  std::optional<std::string> refused;
  b.storage->open([&](std::optional<std::string> why) {
    told = true;
    refused = std::move(why);
  });
  b.formed_again(std::nullopt);
  EXPECT_TRUE(b.world.run_until([&] { return told; }, 1'000'000));
  EXPECT_EQ(refused, std::nullopt);
  EXPECT_TRUE(b.storage->catalog().table({"d", "t"}));
}

// Its set was formed again with nothing in it: a node that starts makes no empty
// catalog in the lost one's place.
TEST(ServerStorage, ANodeWhoseCatalogWasLostDoesNotOpen) {
  Bed b;
  b.events.losses[Storage::home(catalog::catalog_table).slot] = "its seats were lost";
  EXPECT_EQ(b.start(), "the catalog is lost: its seats were lost");
  b.events.losses = {{Storage::home(catalog::catalog_table).slot + 1, "another's were"}};
  EXPECT_EQ(b.start(), std::nullopt);
}

TEST(ServerStorage, TheSeatsAreHeldAtTheFirstStartAlone) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  EXPECT_EQ(b.events.holds, 1u);
  ASSERT_EQ(b.start(), std::nullopt);
  EXPECT_EQ(b.events.holds, 1u);
}

TEST(ServerStorage, ANodeNotFoundedWaitsAndOpensOnceItIs) {
  Bed b;
  b.events.waits_for = "not founded";
  b.build();
  bool told = false;
  std::optional<std::string> refused;
  b.storage->open([&](std::optional<std::string> why) {
    told = true;
    refused = std::move(why);
  });
  b.world.run_until([&] { return told; }, 1'000'000);
  EXPECT_FALSE(told);
  EXPECT_EQ(b.log->count(dannan::status::LogLevel::warn, "waiting for the cluster: not founded"), 1u);
  b.events.waits_for = std::nullopt;
  b.standing_changed();
  EXPECT_TRUE(b.world.run_until([&] { return told; }, 1'000'000));
  EXPECT_EQ(refused, std::nullopt);
  EXPECT_EQ(b.live(catalog::Opening::Settings{}.pause), 0u);
}

// Or each short cut would cost every table its rows.
TEST(ServerStorage, AChangeOfStandingForgetsNoTable) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  b.make_database();
  ASSERT_EQ(b.make("t"), Answer::committed);
  const auto t = b.storage->catalog().table({"d", "t"})->id;
  b.standing_changed();
  EXPECT_FALSE(b.storage->rows().is_unread(t));
  EXPECT_FALSE(b.storage->rows().is_unread(catalog::catalog_table));
}

TEST(ServerStorage, AStoppedStorageIsToldOfNoSet) {
  Bed b;
  ASSERT_EQ(b.start(), std::nullopt);
  EXPECT_EQ(b.events.subscriptions, 1u);
  EXPECT_TRUE(b.events.told);
  b.storage->stop();
  EXPECT_FALSE(b.events.told);
}

// A cluster's slots are fixed and its tables are not.
TEST(ServerStorage, TwoTablesInOneSlotHaveARangeEach) {
  const auto one = Storage::home(1), other = Storage::home(1 + dannan::agree::default_slots);
  EXPECT_EQ(one.slot, other.slot);
  EXPECT_NE(one.name, other.name);
}

}  // namespace
}  // namespace kvasir::server
