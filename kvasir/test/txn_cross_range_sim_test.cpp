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
#include "kvasir/txn/range_committer.h"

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
          [this, at] { return stamp(at); });
    }
    return *slot;
  }
  // Node `at`'s committer of the range in slot 1 alone.
  RangeCommitter& range_one(size_t at) {
    auto& one = _range_one[at];
    if (!one) {
      StampedCommitter::Settings settings;
      settings.space = sim::Cluster::space;
      settings.slot = 1;
      settings.name = range_name;
      settings.replicas = _cluster.ids();
      settings.version = sim::Cluster::genesis_version;
      one = std::make_unique<StampedCommitter>(
          _cluster.agreement(at), _world.io.get_executor(), settings, [this, at] { return stamp(at); }, [this] { return _world.now_ms(); });
    }
    return *one;
  }
  // Node `at`'s hybrid clock, off the world's by its skew.
  uint64_t stamp(size_t at) { return 1'000'000 + _world.now_ms() + _skew[at]; }
  void skew(size_t at, int64_t by) { _skew[at] = static_cast<uint64_t>(by); }

  // Node 0 commits row `key` of ranges 1 and 2, and `ms` later node 1 commits
  // the same row of range 1 alone, from the same version. Both answers.
  struct Race {
    std::optional<Answer> across;
    std::optional<RangeCommitter::Answer> alone;
  };
  Race race(const std::string& key, uint64_t ms) {
    Race race;
    committer(0).commit({{1, {{key, 0, "across"}}}, {2, {{key, 0, "across"}}}}, [&](Answer a) { race.across = a; });
    _world.after(ms, [&] { range_one(1).commit({{{key, 0, "alone"}}}, [&](std::vector<RangeCommitter::Answer> a) { race.alone = a.at(0); }); });
    _world.run_until([&] { return race.across && race.alone; }, 1'000'000);
    return race;
  }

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

  // `transaction`'s lay of "new" over row "k" of a range, sent by node `at`.
  std::optional<Verdict> lay(size_t at, dannan::agree::Slot slot, const dannan::agree::Agreement::Transaction& transaction, uint64_t* after = nullptr) {
    const auto state = read(at, slot);
    if (!state || !state->rows.contains("k")) return std::nullopt;
    Batch batch;
    batch.operations.push_back(Lay{transaction.id(), transaction.record_slot(), {{"k", state->rows.at("k").version, "new"}}});
    bool ended = false;
    std::optional<Verdict> verdict;
    _cluster.agreement(at).change(
        sim::Cluster::space, slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, commit_change(std::move(batch)), {}, 2000ms,
        _world.io.get_executor(),
        [&](dannan::agree::Outcome outcome) {
          ended = true;
          if (outcome.committed) verdict = decode_verdicts(outcome.result).at(0);
          if (after) *after = std::max(*after, outcome.stamp_floor.value_or(0));
        },
        0);
    _world.run_until([&] { return ended; }, 100'000);
    return verdict;
  }
  // The dead coordinator's lay of range 1, delivered once more, by node `at`.
  std::optional<Verdict> late_lay(size_t at) { return lay(at, 1, *_dead); }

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
    options.now = [this] { return stamp(0); };
    options.lifetime = lifetime;
    std::shared_ptr<dannan::agree::Agreement::Transaction> transaction;
    agreement.txn_begin(sim::Cluster::space, 1, _cluster.ids(), sim::Cluster::genesis_version, options, 2000ms, executor,
                        [&](std::shared_ptr<dannan::agree::Agreement::Transaction> begun, dannan::agree::Outcome) { transaction = std::move(begun); });
    _world.run_until([&] { return transaction != nullptr; }, 100'000);
    if (!transaction) return false;
    uint64_t after = 0;
    for (const dannan::agree::Slot slot : {1u, 2u}) {
      if (lay(0, slot, *transaction, &after) != Verdict::laid) return false;
      if (death == Death::after_the_first_lay) break;
    }
    if (death == Death::after_the_commit) {
      bool committed = false;
      transaction->commit({1, 2}, after, [](auto&&...) {}, 2000ms, executor, [&](dannan::agree::TxnOutcome outcome) { committed = outcome.committed; });
      _world.run_until([&] { return committed; }, 100'000);
      if (!committed) return false;
    }
    _dead = transaction;
    _committers[0].reset();
    _cluster.crash(0);
    return true;
  }

  void restart(size_t at) { _cluster.restart(at); }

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
        sim::Cluster::space, {}, stamp(at), 5000ms, _world.io.get_executor(), [&](dannan::agree::Agreement::Swept s) { swept = std::move(s); },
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
  std::array<uint64_t, 3> _skew{};
  std::array<std::unique_ptr<CrossRangeCommitter>, 3> _committers;
  std::array<std::unique_ptr<StampedCommitter>, 3> _range_one;
  std::shared_ptr<dannan::agree::Agreement::Transaction> _dead;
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
// Those sweeps are not whole: forgetting a cleared record's name takes every
// replica, and one is dead. Once it is back, a sweep is.
TEST(TxnCrossRangeSim, ASweepFinishesADeadCoordinatorsCommit) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_commit));
  size_t finished = 0;
  for (const size_t at : {1u, 2u}) {
    const auto swept = world.sweep(at);
    ASSERT_TRUE(swept);
    finished += swept->finished;
  }
  EXPECT_GE(finished, 1u);
  for (const dannan::agree::Slot slot : {1u, 2u}) {
    const auto state = world.read(1, slot);
    ASSERT_TRUE(state);
    EXPECT_FALSE(state->rows.at("k").intent) << "slot " << slot;
    EXPECT_EQ(value_of(state, "k"), "new") << "slot " << slot;
  }
  world.restart(0);
  const auto after = world.sweep(1);
  ASSERT_TRUE(after);
  EXPECT_TRUE(after->whole) << after->why;
  EXPECT_EQ(after->left, 0u) << after->why;
}

// A lay is never laid twice: delivered again once its transaction was put back,
// over a row that has not moved on since, it lays nothing.
TEST(TxnCrossRangeSim, ALayDeliveredAfterItsTransactionWasPutBackLaysNothing) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_first_lay));
  world.outlive();
  ASSERT_EQ(world.current(1, 1, "k"), (World::Current{false, "old"}));
  EXPECT_EQ(world.late_lay(1), Verdict::refused);
  const auto state = world.read(2, 1);
  ASSERT_TRUE(state);
  EXPECT_FALSE(state->rows.at("k").intent);
  EXPECT_EQ(value_of(state, "k"), "old");
}

// The one rule between a commit across ranges and one on a single range: of the
// two, writing one row from one version, at most one commits, at whichever step
// of the first the second arrives, and the row holds the winner's value.
TEST(TxnCrossRangeSim, OneRowTakesACommitAcrossRangesOrOneOnItsOwnRange) {
  World world;
  size_t across = 0;
  size_t alone = 0;
  for (uint64_t ms = 0; ms < 16; ++ms) {
    const auto key = "k" + std::to_string(ms);
    const auto race = world.race(key, ms);
    world.settle();
    ASSERT_TRUE(race.across && race.alone) << key;
    const bool first = race.across == Answer::committed;
    const bool second = race.alone == RangeCommitter::Answer::committed;
    EXPECT_FALSE(first && second) << key;
    const auto one = value_of(world.read(2, 1), key);
    const auto two = value_of(world.read(2, 2), key);
    if (first) {
      EXPECT_EQ(one, "across") << key;
      EXPECT_EQ(two, "across") << key;
    }
    if (second) {
      EXPECT_EQ(one, "alone") << key;
      EXPECT_EQ(two, std::nullopt) << key;
    }
    across += first;
    alone += second;
  }
  // Each side won somewhere, or the race never happened.
  EXPECT_GT(across, 0u);
  EXPECT_GT(alone, 0u);
}

// Stamp order, the clocks of the nodes skewed either way: a transaction that
// overwrites another's row is stamped above it, so a snapshot that holds its
// write in one range holds the row it read over in the other. The row lies in
// range 2, so the record, in range 1, knows nothing of the first one's stamp.
TEST(TxnCrossRangeSim, ACommitOverAnothersRowIsStampedAboveItWhateverTheClocks) {
  for (const int64_t ahead : {3000, -3000}) {
    World world;
    world.skew(0, ahead);
    world.skew(1, -ahead);
    ASSERT_EQ(world.commit(0, {{2, {{"a", 0, "one"}}}}), Answer::committed);
    world.settle();
    const auto before = world.read(1, 2);
    ASSERT_TRUE(before);
    ASSERT_EQ(world.commit(1, {{1, {{"b", 0, "two"}}}, {2, {{"a", before->rows.at("a").version, "two"}}}}), Answer::committed);
    world.settle();
    const auto one = world.read(2, 1);
    const auto two = world.read(2, 2);
    ASSERT_TRUE(one && two);
    const auto& versions = two->rows.at("a").versions;
    ASSERT_EQ(versions.size(), 2u) << ahead;
    EXPECT_GT(versions[0].stamp, versions[1].stamp) << ahead;
    EXPECT_EQ(one->rows.at("b").versions.at(0).stamp, versions[0].stamp) << ahead;
    // The snapshots at each commit's stamp: the later has both writes, the
    // earlier neither.
    EXPECT_EQ(read_at(*one, "b", versions[0].stamp).value, "two") << ahead;
    EXPECT_EQ(read_at(*two, "a", versions[0].stamp).value, "two") << ahead;
    EXPECT_EQ(read_at(*one, "b", versions[1].stamp).value, std::nullopt) << ahead;
    EXPECT_EQ(read_at(*two, "a", versions[1].stamp).value, "one") << ahead;
  }
}

}  // namespace
}  // namespace kvasir::txn
