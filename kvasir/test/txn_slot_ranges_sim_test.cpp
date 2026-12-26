//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/catalog/catalog_codec.h"
#include "kvasir/test/cross_range_world.h"
#include "kvasir/txn/row_codec.h"
#include "kvasir/txn/slot_ranges.h"

namespace kvasir::txn {
namespace {

using namespace cross_range;
using Names = std::vector<dannan::agree::Name>;

const dannan::agree::Name catalog_name{'c'};
const Range catalog_range{1, catalog_name};

// Table `id`'s range: in slot 1 when it is odd and slot 2 when it is even.
Range home(TableId id) { return {static_cast<dannan::agree::Slot>(id.low % 2 ? 1 : 2), {'r', static_cast<uint8_t>(id.low)}}; }

struct Bed {
  World::Over<SlotRanges> ranges(size_t at) {
    SlotRanges::Settings settings;
    settings.catalog = catalog_range;
    World::Over<SlotRanges> out;
    out.registers = world.registers(at);
    out.one = std::make_unique<SlotRanges>(*out.registers, world.sim().io.get_executor(), settings, home,
                                           [this](const Range& range, const std::string&) { damaged.push_back(range); });
    return out;
  }
  std::optional<Names> in(size_t at, dannan::agree::Slot slot) {
    const auto asked = ranges(at);
    bool answered = false;
    std::optional<Names> names;
    asked.one->in(slot, [&](std::optional<Names> told) {
      answered = true;
      names = std::move(told);
      if (names) std::sort(names->begin(), names->end());
    });
    EXPECT_FALSE(answered) << "answered inline";
    world.sim().run_until([&] { return answered; }, 100'000);
    EXPECT_TRUE(answered);
    return names;
  }
  static std::string stored(const std::string& name, uint64_t id) {
    catalog::Table table;
    table.name = name;
    table.id = id;
    return encode_row({{catalog::encode_table(table)}, {catalog::id_name(id)}});
  }
  // A transaction of node 0's, its record in slot 1.
  std::shared_ptr<dannan::agree::Agreement::Transaction> begin() {
    dannan::agree::Agreement::TxnOptions options;
    options.now = [this] { return world.stamp(0); };
    options.lifetime = 10'000;
    std::shared_ptr<dannan::agree::Agreement::Transaction> transaction;
    world.cluster().agreement(0).txn_begin(
        sim::Cluster::space, 1, world.cluster().ids(), sim::Cluster::genesis_version, options, 2000ms, world.sim().io.get_executor(),
        [&](std::shared_ptr<dannan::agree::Agreement::Transaction> begun, dannan::agree::Outcome) { transaction = std::move(begun); });
    world.sim().run_until([&] { return transaction != nullptr; }, 100'000);
    return transaction;
  }
  // Makes table `id`, or with no `id` drops it, over the definition at `expected`.
  uint64_t define(size_t at, const std::string& name, std::optional<uint64_t> id, uint64_t expected = 0) {
    std::optional<std::string> value;
    if (id) value = stored(name, *id);
    EXPECT_EQ(world.commit_ranges(at, {{catalog_range, {{row_key(catalog::table_key({"d", name})), expected, value}}}}), Answer::committed);
    return world.told();
  }

  World world;
  std::vector<Range> damaged;
};

// What another node has just defined is found. What it dropped is listed for as long
// as the catalog keeps the row's older version: a drop finished in the catalog first
// has its intent in the table's range still, which only the list leads to. The
// catalog's own range is in its slot from the first.
TEST(TxnSlotRangesSim, ASlotsRangesAreWhatTheCatalogHoldsNow) {
  Bed b;
  EXPECT_EQ(b.in(1, 1), Names{catalog_name});
  EXPECT_EQ(b.in(1, 2), Names{});
  ASSERT_EQ(
      b.world.commit_ranges(0, {{catalog_range, {{row_key(catalog::database_key("d")), 0, encode_row({{catalog::encode_database({"d", "", ""})}, {}})}}}}),
      Answer::committed);
  const auto one = b.define(0, "a", 1);
  b.define(0, "b", 2);
  b.define(0, "c", 3);
  EXPECT_EQ(b.in(1, 1), (Names{catalog_name, home(1).name, home(3).name}));
  EXPECT_EQ(b.in(1, 2), Names{home(2).name});
  b.define(0, "a", std::nullopt, one);
  EXPECT_EQ(b.in(1, 1), (Names{catalog_name, home(1).name, home(3).name}));
}

// A table's definition laid and not yet decided: its range may hold what the
// same transaction laid there, so it is listed.
TEST(TxnSlotRangesSim, ATableOnlyLaidHasItsRangeListed) {
  Bed b;
  const auto transaction = b.begin();
  ASSERT_TRUE(transaction);
  Batch batch;
  batch.operations.push_back(Lay{transaction->id(), transaction->record_slot(), {{row_key(catalog::table_key({"d", "a"})), 0, Bed::stored("a", 1)}}});
  bool laid = false;
  b.world.cluster().agreement(0).change(
      sim::Cluster::space, catalog_range.slot, {catalog_range.name}, b.world.cluster().ids(), sim::Cluster::genesis_version, commit_change(std::move(batch)),
      {}, 2000ms, b.world.sim().io.get_executor(), [&](dannan::agree::Outcome outcome) { laid = outcome.committed; }, 0);
  b.world.sim().run_until([&] { return laid; }, 100'000);
  ASSERT_TRUE(laid);
  EXPECT_EQ(b.in(1, 1), (Names{catalog_name, home(1).name}));
}

// Cut off, it is told of nothing, and never of a short list.
TEST(TxnSlotRangesSim, ACatalogNotToBeHadIsNoList) {
  Bed b;
  b.define(0, "a", 1);
  b.world.cluster().block(1, 0);
  b.world.cluster().block(2, 0);
  EXPECT_FALSE(b.in(0, 1));
  EXPECT_TRUE(b.damaged.empty());
}

TEST(TxnSlotRangesSim, ADamagedDefinitionIsToldAndIsNoList) {
  Bed b;
  b.define(0, "a", 1);
  ASSERT_EQ(b.world.commit_ranges(0, {{catalog_range, {{row_key(catalog::table_key({"d", "b"})), 0, "nonsense"}}}}), Answer::committed);
  EXPECT_FALSE(b.in(1, 1));
  EXPECT_EQ(b.damaged, std::vector<Range>{catalog_range});
}

// A table made just before the commit that writes it, whose coordinator died
// before it resolved anything: the node that finishes it learns of the table
// from the catalog, and neither range keeps an intent.
TEST(TxnSlotRangesSim, ATableMadeJustBeforeTheCommitIsResolved) {
  Bed b;
  b.define(0, "a", 1);
  b.define(0, "b", 2);
  const auto ranges = b.ranges(1);
  auto& world = b.world;
  CrossRangeCommitter finisher(*ranges.registers, world.sim().io.get_executor(), CrossRangeCommitter::Settings{},
                               [&](dannan::agree::Slot slot, SlotRanges::Done done) { ranges.one->in(slot, std::move(done)); });

  const auto executor = world.sim().io.get_executor();
  auto& agreement = world.cluster().agreement(0);
  const auto transaction = b.begin();
  ASSERT_TRUE(transaction);
  uint64_t after = 0;
  size_t laid = 0;
  for (const auto id : {1, 2}) {
    Batch batch;
    batch.operations.push_back(Lay{transaction->id(), transaction->record_slot(), {{"k", 0, "new"}}});
    agreement.change(
        sim::Cluster::space, home(id).slot, {home(id).name}, world.cluster().ids(), sim::Cluster::genesis_version, commit_change(std::move(batch)), {}, 2000ms,
        executor,
        [&](dannan::agree::Outcome outcome) {
          laid += outcome.committed;
          after = std::max(after, outcome.stamp_floor.value_or(0));
        },
        0);
  }
  world.sim().run_until([&] { return laid == 2; }, 100'000);
  ASSERT_EQ(laid, 2u);
  bool committed = false;
  // A resolver that does nothing: the coordinator dies before its resolves.
  transaction->commit({1, 2}, after, [](auto&&...) {}, 2000ms, executor, [&](dannan::agree::TxnOutcome outcome) { committed = outcome.committed; });
  world.sim().run_until([&] { return committed; }, 100'000);
  ASSERT_TRUE(committed);

  const auto met = world.read(1, 1, home(1).name);
  ASSERT_TRUE(met && met->rows.at("k").intent);
  std::optional<CrossRangeCommitter::Met> what;
  finisher.finish(1, *met->rows.at("k").intent, [&](CrossRangeCommitter::Met m) { what = m; });
  world.sim().run_until([&] { return what.has_value(); }, 100'000);
  EXPECT_EQ(what, CrossRangeCommitter::Met::finished);
  for (const auto id : {1, 2}) {
    const auto state = world.read(2, home(id).slot, home(id).name);
    ASSERT_TRUE(state);
    EXPECT_FALSE(state->rows.at("k").intent) << id;
    EXPECT_EQ(value_of(state, "k"), "new") << id;
  }
}

}  // namespace
}  // namespace kvasir::txn
