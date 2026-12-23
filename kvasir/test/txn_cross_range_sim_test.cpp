//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A commit across ranges (TODO/2026-12-23-cross-range-notes.md, "What the
// simulator proves") under Dannan's simulator: three nodes run Dannan's real
// Agreement and transactions, each range in a slot of its own, and Kvasir's
// CrossRangeCommitter on top. Each test is one schedule, run once.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dannan/agree/transaction.h"
#include "dannan/test/fixtures/sim/agreement.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/range_commit.h"

namespace kvasir::txn {
namespace {

namespace sim = dannan::test::sim;
using namespace std::chrono_literals;
using Answer = CrossRangeCommitter::Answer;

const dannan::agree::Name range_name{'r'};

class World {
 public:
  World() : _world(1), _cluster(_world, 3, faults(), true) {}
  // Every node started again, before any work, with a slot table of `count`:
  // the simulator's is small, so founding it is cheap.
  void with_slots(uint32_t count) {
    for (size_t i = 0; i < _cluster.size(); ++i) _cluster.restart_with_slots(i, count);
  }

  // Node `at`'s committer; every slot holds a range of the three nodes.
  CrossRangeCommitter& committer(size_t at) {
    auto& slot = _committers[at];
    if (!slot) {
      CrossRangeCommitter::Settings settings;
      settings.space = sim::Cluster::space;
      slot = std::make_unique<CrossRangeCommitter>(
          _cluster.agreement(at), _world.io.get_executor(), settings,
          [this](dannan::agree::Slot) { return std::optional<CrossRangeCommitter::Range>({range_name, _cluster.ids(), sim::Cluster::genesis_version}); },
          [this] { return stamp(); });
    }
    return *slot;
  }
  uint64_t stamp() { return 1'000'000 + _world.now_ms(); }

  // The commit's answer, once the world has run to it.
  std::optional<Answer> commit(size_t at, std::map<dannan::agree::Slot, std::vector<RowWrite>> writes) {
    std::optional<Answer> answer;
    committer(at).commit(std::move(writes), [&](Answer a) { answer = a; });
    _world.run_until([&] { return answer.has_value(); }, 1'000'000);
    return answer;
  }

  // A range read strictly from a node; none if the read is not answered.
  std::optional<RangeState> read(size_t at, dannan::agree::Slot slot) {
    bool answered = false;
    std::optional<RangeState> state;
    _cluster.agreement(at).read(sim::Cluster::space, slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, {}, 1000ms, _world.io.get_executor(),
                                [&](dannan::agree::Outcome outcome) {
                                  answered = true;
                                  if (outcome.committed) state = outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]);
                                });
    _world.run_until([&] { return answered; }, 100'000);
    return state;
  }

  // Whether any node's acceptor holds anything in `slot`.
  bool touched(dannan::agree::Slot slot) {
    for (size_t i = 0; i < _cluster.size(); ++i)
      if (_cluster.store(i).state(slot, range_name)) return true;
    return false;
  }

  // A row as a current read from node `at` finds it: an intent met is finished
  // and the range read again. `live` when the intent's transaction still is.
  struct Current {
    bool live = false;
    std::optional<std::string> value;
    friend bool operator==(const Current&, const Current&) = default;
  };
  std::optional<Current> current(size_t at, dannan::agree::Slot slot, const std::string& key) {
    for (int tries = 0; tries < 3; ++tries) {
      const auto state = read(at, slot);
      if (!state) return std::nullopt;
      const auto seen = read_at(*state, key, UINT64_MAX);
      if (!seen.intent) return Current{false, seen.value};
      std::optional<CrossRangeCommitter::Met> met;
      committer(at).finish(slot, *seen.intent, [&](CrossRangeCommitter::Met m) { met = m; });
      _world.run_until([&] { return met.has_value(); }, 1'000'000);
      if (met == CrossRangeCommitter::Met::live) return Current{true, std::nullopt};
    }
    return std::nullopt;
  }

  // Where a coordinator dies.
  enum class Death { after_the_first_lay, after_every_lay, after_the_commit };
  // Node 0 writes "new" to row "k" of ranges 1 and 2, over what node 1 committed
  // there ("old"), step by step as CrossRangeCommitter does, and stops for good
  // at `death`. A resolver that does nothing stands for the resolves it never
  // reaches, so the point of its death is exact. Whether it got that far.
  bool coordinator_dies(Death death) {
    if (commit(1, {{1, {{"k", 0, "old"}}}, {2, {{"k", 0, "old"}}}}) != Answer::committed) return false;
    settle();
    auto& agreement = _cluster.agreement(0);
    const auto executor = _world.io.get_executor();
    dannan::agree::Agreement::TxnOptions options;
    options.now = [this] { return stamp(); };
    options.lifetime = lifetime;
    std::shared_ptr<dannan::agree::Agreement::Transaction> transaction;
    agreement.txn_begin(sim::Cluster::space, 1, _cluster.ids(), sim::Cluster::genesis_version, options, 2000ms, executor,
                        [&](std::shared_ptr<dannan::agree::Agreement::Transaction> begun, dannan::agree::Outcome) { transaction = std::move(begun); });
    _world.run_until([&] { return transaction != nullptr; }, 100'000);
    if (!transaction) return false;
    uint64_t after = 0;
    for (const dannan::agree::Slot slot : {1u, 2u}) {
      const auto state = read(0, slot);
      if (!state || !state->rows.contains("k")) return false;
      Batch batch;
      batch.operations.push_back(Lay{transaction->id(), transaction->record_slot(), {{"k", state->rows.at("k").version, "new"}}});
      bool laid = false;
      agreement.change(
          sim::Cluster::space, slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, commit_change(std::move(batch)), {}, 2000ms, executor,
          [&](dannan::agree::Outcome outcome) {
            laid = outcome.committed && decode_verdicts(outcome.result) == std::vector<Verdict>{Verdict::laid};
            after = std::max(after, outcome.stamp_floor.value_or(0));
          },
          0);
      _world.run_until([&] { return laid; }, 100'000);
      if (!laid) return false;
      if (death == Death::after_the_first_lay) break;
    }
    if (death == Death::after_the_commit) {
      bool committed = false;
      transaction->commit({1, 2}, after, [](auto&&...) {}, 2000ms, executor, [&](dannan::agree::TxnOutcome outcome) { committed = outcome.committed; });
      _world.run_until([&] { return committed; }, 100'000);
      if (!committed) return false;
    }
    _committers[0].reset();
    _cluster.crash(0);
    return true;
  }

  // The world run on until the dead coordinator's lifetime has passed.
  void outlive() {
    bool passed = false;
    _world.after(lifetime + 1, [&] { passed = true; });
    _world.run_until([&] { return passed; }, 1'000'000);
  }

  // Node `at`'s sweep, with its resolver.
  std::optional<dannan::agree::Agreement::Swept> sweep(size_t at) {
    std::optional<dannan::agree::Agreement::Swept> swept;
    _cluster.agreement(at).txn_sweep(
        sim::Cluster::space, {}, stamp(), 5000ms, _world.io.get_executor(), [&](dannan::agree::Agreement::Swept s) { swept = std::move(s); },
        committer(at).resolver());
    _world.run_until([&] { return swept.has_value(); }, 1'000'000);
    return swept;
  }

  // Lets every resolve the commits handed Dannan finish.
  void settle() {
    _world.run_until([] { return false; }, 10'000);
  }

 private:
  static constexpr uint64_t lifetime = 10'000;
  static sim::NetworkFaults faults() {
    sim::NetworkFaults faults;
    faults.max_delay_ms = 1;
    return faults;
  }

  sim::World _world;
  sim::Cluster _cluster;
  std::array<std::unique_ptr<CrossRangeCommitter>, 3> _committers;
};

std::optional<std::string> value_of(const std::optional<RangeState>& state, const std::string& key) {
  if (!state) return std::nullopt;
  return read_at(*state, key, UINT64_MAX).value;
}

// Two ranges written by one transaction: after its commit and resolve, each
// range holds its row as a version and no intent.
TEST(TxnCrossRangeSim, ACommitOverTwoRangesLandsInBoth) {
  World world;
  EXPECT_EQ(world.commit(0, {{1, {{"a", 0, "x"}}}, {2, {{"b", 0, "y"}}}}), Answer::committed);
  world.settle();
  const auto one = world.read(1, 1);
  const auto two = world.read(2, 2);
  EXPECT_EQ(value_of(one, "a"), "x");
  EXPECT_EQ(value_of(two, "b"), "y");
  ASSERT_TRUE(one && two);
  EXPECT_FALSE(one->rows.at("a").intent);
  EXPECT_FALSE(two->rows.at("b").intent);
}

// The one rule across ranges: a lay refused in one range (its row moved on)
// refuses the whole transaction, and the range that laid is put back.
TEST(TxnCrossRangeSim, ALayRefusedInOneRangeRefusesTheWhole) {
  World world;
  EXPECT_EQ(world.commit(1, {{2, {{"b", 0, "first"}}}}), Answer::committed);
  world.settle();
  EXPECT_EQ(world.commit(0, {{1, {{"a", 0, "x"}}}, {2, {{"b", 0, "stale"}}}}), Answer::refused);
  world.settle();
  const auto one = world.read(0, 1);
  ASSERT_TRUE(one);
  EXPECT_FALSE(one->rows.contains("a"));
  EXPECT_EQ(value_of(world.read(0, 2), "b"), "first");
}

// Dannan's bound on one transaction's parts: Kvasir counts its ranges first and
// refuses past the bound before it begins anything, so no range is laid; at the
// bound it commits. A temporary difference from MySQL until Dannan 0.17.0.
TEST(TxnCrossRangeSim, MoreRangesThanOneTransactionHoldsAreRefusedBeforeAnything) {
  World world;
  world.with_slots(dannan::agree::max_txn_parts + 2);
  std::map<dannan::agree::Slot, std::vector<RowWrite>> writes;
  for (dannan::agree::Slot slot = 1; slot <= dannan::agree::max_txn_parts + 1; ++slot) writes[slot] = {{"k", 0, "v"}};
  EXPECT_EQ(world.commit(0, writes), Answer::too_many_ranges);
  world.settle();
  for (const auto& [slot, rows] : writes) EXPECT_FALSE(world.touched(slot)) << "slot " << slot;
  writes.erase(std::prev(writes.end()));
  EXPECT_EQ(world.commit(0, writes), Answer::committed);
  world.settle();
  EXPECT_EQ(value_of(world.read(0, dannan::agree::max_txn_parts), "k"), "v");
}

// Atomicity, the coordinator killed before its record committed: its intent
// holds the row while its lifetime runs, and after it a reader on another node
// aborts it. Neither range keeps the write.
TEST(TxnCrossRangeSim, ACoordinatorDeadAfterItsFirstLayLeavesNeitherWrite) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_first_lay));
  EXPECT_EQ(world.current(1, 1, "k"), (World::Current{true, std::nullopt}));
  world.outlive();
  EXPECT_EQ(world.current(1, 1, "k"), (World::Current{false, "old"}));
  EXPECT_EQ(world.current(2, 2, "k"), (World::Current{false, "old"}));
}

// The same with every range laid. The record never named its ranges, so each
// is put back as it is met, the second one after the record has gone.
TEST(TxnCrossRangeSim, ACoordinatorDeadAfterEveryLayLeavesNeitherWrite) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_every_lay));
  EXPECT_EQ(world.current(1, 1, "k"), (World::Current{true, std::nullopt}));
  EXPECT_EQ(world.current(2, 2, "k"), (World::Current{true, std::nullopt}));
  world.outlive();
  EXPECT_EQ(world.current(1, 1, "k"), (World::Current{false, "old"}));
  EXPECT_EQ(world.current(2, 2, "k"), (World::Current{false, "old"}));
}

// The same killed after its commit and before any resolve: whoever meets the
// intent in one range finishes both, at once, whatever the lifetime.
TEST(TxnCrossRangeSim, ACoordinatorDeadAfterItsCommitLeavesBothWrites) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_commit));
  EXPECT_EQ(world.current(1, 1, "k"), (World::Current{false, "new"}));
  const auto other = world.read(2, 2);
  ASSERT_TRUE(other);
  EXPECT_FALSE(other->rows.at("k").intent);
  EXPECT_EQ(value_of(other, "k"), "new");
}

// The same with nobody to meet the intents: the other nodes' sweeps finish it.
TEST(TxnCrossRangeSim, ASweepFinishesADeadCoordinatorsCommit) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_commit));
  size_t finished = 0;
  for (const size_t at : {1u, 2u}) {
    const auto swept = world.sweep(at);
    ASSERT_TRUE(swept);
    EXPECT_TRUE(swept->whole) << swept->why;
    finished += swept->finished;
  }
  EXPECT_GE(finished, 1u);
  for (const dannan::agree::Slot slot : {1u, 2u}) {
    const auto state = world.read(1, slot);
    ASSERT_TRUE(state);
    EXPECT_FALSE(state->rows.at("k").intent) << "slot " << slot;
    EXPECT_EQ(value_of(state, "k"), "new") << "slot " << slot;
  }
}

}  // namespace
}  // namespace kvasir::txn
