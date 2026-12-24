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
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dannan/agree/transaction.h"
#include "dannan/test/fixtures/sim/agreement.h"
#include "dannan/test/fixtures/sim/clients.h"
#include "dannan/test/fixtures/sim/history.h"
#include "dannan/test/fixtures/sim/serializable.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/range_committer.h"
#include "kvasir/txn/snapshot_reader.h"

namespace kvasir::txn {
namespace {

namespace sim = dannan::test::sim;
using namespace std::chrono_literals;
using Answer = CrossRangeCommitter::Answer;

const dannan::agree::Name range_name{'r'};
// A second range in a slot.
const dannan::agree::Name beside_name{'s'};
using Range = CrossRangeCommitter::Range;

// Writes to the range named `range_name` in each slot.
std::map<Range, std::vector<RowWrite>> in_slots(std::map<dannan::agree::Slot, std::vector<RowWrite>> writes) {
  std::map<Range, std::vector<RowWrite>> out;
  for (auto& [slot, rows] : writes) out[{slot, range_name}] = std::move(rows);
  return out;
}

class World {
 public:
  explicit World(uint64_t seed = 1, sim::NetworkFaults misbehaving = faults()) : _world(seed), _cluster(_world, 3, misbehaving, true) {}
  // Every node started again, before any work, with a slot table of `count`:
  // the simulator's is small, so founding it is cheap.
  void with_slots(uint32_t count) {
    for (size_t i = 0; i < _cluster.size(); ++i) _cluster.restart_with_slots(i, count);
  }

  std::optional<dannan::agree::ReplicaSet> served() { return dannan::agree::ReplicaSet::of(_cluster.ids(), sim::Cluster::genesis_version); }

  // Node `at`'s committer; every slot is of the three nodes and holds a range,
  // and slot 1 a second.
  CrossRangeCommitter& committer(size_t at) {
    auto& slot = _committers[at];
    if (!slot) {
      CrossRangeCommitter::Settings settings;
      settings.space = sim::Cluster::space;
      slot = std::make_unique<CrossRangeCommitter>(
          _cluster.agreement(at), _world.io.get_executor(), settings,
          [this](dannan::agree::Slot) { return served(); },
          [this, at](dannan::agree::Slot slot, std::function<void(std::optional<std::vector<dannan::agree::Name>>)> done) {
            if (!_lists[at]) return done(std::nullopt);
            done(slot == 1 ? std::vector{range_name, beside_name} : std::vector{range_name});
          },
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
    committer(0).commit(in_slots({{1, {{key, 0, "across"}}}, {2, {{key, 0, "across"}}}}), [&](Answer a, uint64_t) { race.across = a; });
    _world.after(ms, [&] { range_one(1).commit({{{key, 0, "alone"}}}, [&](std::vector<RangeCommitter::Told> told) { race.alone = told.at(0).answer; }); });
    _world.run_until([&] { return race.across && race.alone; }, 1'000'000);
    return race;
  }

  SnapshotReader& reader(size_t at) {
    auto& slot = _readers[at];
    if (!slot) {
      SnapshotReader::Settings settings;
      settings.space = sim::Cluster::space;
      slot = std::make_unique<SnapshotReader>(_cluster.agreement(at), _world.io.get_executor(), settings, [this](dannan::agree::Slot) { return served(); });
    }
    return *slot;
  }
  // A range's rows at a snapshot, read from node `at`; none if not answered.
  std::optional<SnapshotReader::Rows> snapshot(size_t at, dannan::agree::Slot slot, uint64_t stamp) {
    bool answered = false;
    std::optional<SnapshotReader::Rows> rows;
    reader(at).read({slot, range_name}, {}, stamp, [&](std::optional<SnapshotReader::Rows> r) {
      answered = true;
      rows = std::move(r);
    });
    _world.run_until([&] { return answered; }, 1'000'000);
    return rows;
  }

  // The commit's answer, once the world has run to it; its stamp is `told()`.
  std::optional<Answer> commit(size_t at, std::map<dannan::agree::Slot, std::vector<RowWrite>> writes) { return commit_ranges(at, in_slots(std::move(writes))); }
  std::optional<Answer> commit_ranges(size_t at, std::map<Range, std::vector<RowWrite>> writes) {
    std::optional<Answer> answer;
    committer(at).commit(std::move(writes), [&](Answer a, uint64_t stamp) {
      answer = a;
      _told = stamp;
    });
    _world.run_until([&] { return answer.has_value(); }, 1'000'000);
    return answer;
  }

  uint64_t told() const { return _told; }

  // A range read strictly from a node; none if the read is not answered.
  void fetch(size_t at, dannan::agree::Slot slot, std::function<void(std::optional<RangeState>)> done, const dannan::agree::Name& name = range_name) {
    _cluster.agreement(at).read(sim::Cluster::space, slot, {name}, _cluster.ids(), sim::Cluster::genesis_version, {}, 1000ms, _world.io.get_executor(),
                                [done = std::move(done)](dannan::agree::Outcome outcome) {
                                  if (!outcome.committed) return done(std::nullopt);
                                  done(outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]));
                                });
  }
  std::optional<RangeState> read(size_t at, dannan::agree::Slot slot, const dannan::agree::Name& name = range_name) {
    bool answered = false;
    std::optional<RangeState> state;
    fetch(at, slot, [&](std::optional<RangeState> told) {
      answered = true;
      state = std::move(told);
    }, name);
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
  std::optional<Verdict> lay(size_t at, dannan::agree::Slot slot, const dannan::agree::Agreement::Transaction& transaction, uint64_t* after = nullptr,
                             const dannan::agree::Name& name = range_name) {
    const auto state = read(at, slot, name);
    if (!state || !state->rows.contains("k")) return std::nullopt;
    Batch batch;
    batch.operations.push_back(Lay{transaction.id(), transaction.record_slot(), {{"k", state->rows.at("k").version(), "new"}}});
    bool ended = false;
    std::optional<Verdict> verdict;
    _cluster.agreement(at).change(
        sim::Cluster::space, slot, {name}, _cluster.ids(), sim::Cluster::genesis_version, commit_change(std::move(batch)), {}, 2000ms,
        _world.io.get_executor(),
        [&](dannan::agree::Outcome outcome) {
          ended = true;
          if (outcome.committed) verdict = decode_applied(outcome.result).at(0).verdict;
          if (after) *after = std::max(*after, outcome.stamp_floor.value_or(0));
        },
        0);
    _world.run_until([&] { return ended; }, 100'000);
    return verdict;
  }
  // The dead coordinator's lay of range 1, delivered once more, by node `at`.
  std::optional<Verdict> late_lay(size_t at) { return lay(at, 1, *_dead); }

  // Where a coordinator dies; `not_yet` stops it after every lay, alive, for
  // finish_pending().
  enum class Death { after_the_first_lay, after_every_lay, after_the_commit, not_yet };
  // Node 0 writes "new" to row "k" of ranges 1 and 2, over what node 1 committed
  // there ("old"), step by step as CrossRangeCommitter does, and stops for good
  // at `death`. A resolver that does nothing stands for the resolves it never
  // reaches, so the point of its death is exact. Whether it got that far.
  // Whose ranges it writes, `beside` adds the second range of slot 1.
  bool coordinator_dies(Death death, bool beside = false) {
    std::vector<Range> ranges{{1, range_name}, {2, range_name}};
    if (beside) ranges.push_back({1, beside_name});
    std::map<Range, std::vector<RowWrite>> old;
    for (const auto& range : ranges) old[range] = {{"k", 0, "old"}};
    if (commit_ranges(1, std::move(old)) != Answer::committed) return false;
    settle();
    _between = stamp(0);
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
    for (const auto& range : ranges) {
      if (lay(0, range.slot, *transaction, &after, range.name) != Verdict::laid) return false;
      if (death == Death::after_the_first_lay) break;
    }
    if (death == Death::after_the_commit) {
      bool committed = false;
      transaction->commit({1, 2}, after, [](auto&&...) {}, 2000ms, executor, [&](dannan::agree::TxnOutcome outcome) { committed = outcome.committed; });
      _world.run_until([&] { return committed; }, 100'000);
      if (!committed) return false;
    }
    _dead = transaction;
    _after = after;
    if (death == Death::not_yet) return true;
    _committers[0].reset();
    _cluster.crash(0);
    return true;
  }

  // The coordinator stopped at `not_yet` goes on: its commit's stamp, or none.
  std::optional<uint64_t> finish_pending() {
    std::optional<dannan::agree::TxnOutcome> outcome;
    _dead->commit({1, 2}, _after, committer(0).resolver(), 2000ms, _world.io.get_executor(), [&](dannan::agree::TxnOutcome o) { outcome = std::move(o); });
    _world.run_until([&] { return outcome.has_value(); }, 100'000);
    if (!outcome || !outcome->committed) return std::nullopt;
    return outcome->commit_stamp;
  }

  // A stamp above the commit of "old" and below the dead coordinator's.
  uint64_t between() const { return _between; }

  void restart(size_t at) { _cluster.restart(at); }
  // Whether node `at` can tell which ranges a slot holds.
  void lists(size_t at, bool can) { _lists[at] = can; }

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

  sim::World& sim() { return _world; }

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
  std::array<bool, 3> _lists{true, true, true};
  std::array<std::unique_ptr<CrossRangeCommitter>, 3> _committers;
  std::array<std::unique_ptr<StampedCommitter>, 3> _range_one;
  std::array<std::unique_ptr<SnapshotReader>, 3> _readers;
  std::shared_ptr<dannan::agree::Agreement::Transaction> _dead;
  uint64_t _between = 0;
  uint64_t _after = 0;
  uint64_t _told = 0;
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

// Ranges of one slot in one transaction: it names the slot once and lands in
// each of them, and a lay refused in one of them refuses the whole.
TEST(TxnCrossRangeSim, ACommitOverTwoRangesOfOneSlotIsWholeOrNotAtAll) {
  World world;
  EXPECT_EQ(world.commit_ranges(0, {{{1, range_name}, {{"a", 0, "x"}}}, {{1, beside_name}, {{"a", 0, "y"}}}, {{2, range_name}, {{"a", 0, "z"}}}}),
            Answer::committed);
  world.settle();
  const auto one = world.read(1, 1);
  const auto beside = world.read(1, 1, beside_name);
  ASSERT_TRUE(one && beside);
  EXPECT_EQ(value_of(one, "a"), "x");
  EXPECT_EQ(value_of(beside, "a"), "y");
  EXPECT_EQ(value_of(world.read(1, 2), "a"), "z");
  EXPECT_FALSE(one->rows.at("a").intent);
  EXPECT_FALSE(beside->rows.at("a").intent);
  EXPECT_EQ(world.commit_ranges(0, {{{1, range_name}, {{"b", 0, "x"}}}, {{1, beside_name}, {{"a", 0, "stale"}}}}), Answer::refused);
  world.settle();
  const auto after = world.read(1, 1);
  ASSERT_TRUE(after);
  EXPECT_FALSE(after->rows.contains("b"));
  EXPECT_EQ(value_of(world.read(1, 1, beside_name), "a"), "y");
}

// A dead coordinator's commit over two ranges of a slot, met in one of them: the
// finisher resolves the other too, though the record names only the slot.
TEST(TxnCrossRangeSim, AFinisherResolvesEveryRangeOfASlot) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_commit, true));
  EXPECT_EQ(world.current(1, 2, "k"), (World::Current{false, "new"}));
  for (const auto& name : {range_name, beside_name}) {
    const auto state = world.read(2, 1, name);
    ASSERT_TRUE(state);
    EXPECT_FALSE(state->rows.at("k").intent);
    EXPECT_EQ(value_of(state, "k"), "new");
  }
}

// A finisher that cannot tell which ranges a slot holds clears no record, so the
// committed writes are still there for one that can.
TEST(TxnCrossRangeSim, AFinisherThatCannotListASlotsRangesLosesNoCommit) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_commit, true));
  world.lists(1, false);
  EXPECT_EQ(world.current(1, 2, "k"), std::nullopt);
  EXPECT_EQ(world.current(2, 2, "k"), (World::Current{false, "new"}));
  EXPECT_EQ(value_of(world.read(2, 1), "k"), "new");
  EXPECT_EQ(value_of(world.read(2, 1, beside_name), "k"), "new");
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
  for (const int64_t ahead : {500'000, -500'000}) {
    World world;
    world.skew(0, ahead);
    world.skew(1, -ahead);
    ASSERT_EQ(world.commit(0, {{2, {{"a", 0, "one"}}}}), Answer::committed);
    world.settle();
    const auto before = world.read(1, 2);
    ASSERT_TRUE(before);
    // The clocks are still that far apart: settling runs the world's on.
    const auto first = before->rows.at("a").versions.at(0).stamp;
    ASSERT_EQ(world.stamp(1) < first, ahead > 0);
    ASSERT_EQ(world.commit(1, {{1, {{"b", 0, "two"}}}, {2, {{"a", before->rows.at("a").version(), "two"}}}}), Answer::committed);
    const auto told = world.told();
    world.settle();
    const auto one = world.read(2, 1);
    const auto two = world.read(2, 2);
    ASSERT_TRUE(one && two);
    const auto& versions = two->rows.at("a").versions;
    ASSERT_EQ(versions.size(), 2u) << ahead;
    EXPECT_GT(versions[0].stamp, versions[1].stamp) << ahead;
    EXPECT_EQ(told, versions[0].stamp) << ahead;
    EXPECT_EQ(one->rows.at("b").versions.at(0).stamp, versions[0].stamp) << ahead;
    // The snapshots at each commit's stamp: the later has both writes, the
    // earlier neither.
    EXPECT_EQ(read_at(*one, "b", versions[0].stamp).value, "two") << ahead;
    EXPECT_EQ(read_at(*two, "a", versions[0].stamp).value, "two") << ahead;
    EXPECT_EQ(read_at(*one, "b", versions[1].stamp).value, std::nullopt) << ahead;
    EXPECT_EQ(read_at(*two, "a", versions[1].stamp).value, "one") << ahead;
  }
}

// A snapshot reader waits for nobody. A dead coordinator's rows, every range laid
// and nothing decided: read as they were, at once, though its lifetime runs; and
// again once one range was put back and the record cleared, with the intent of
// the other still there.
TEST(TxnCrossRangeSim, ASnapshotReadsUnderAPendingTransactionWithoutWaiting) {
  const SnapshotReader::Rows old{{"k", "old"}};
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_every_lay));
  EXPECT_EQ(world.snapshot(1, 1, world.stamp(1)), old);
  EXPECT_EQ(world.snapshot(1, 2, world.stamp(1)), old);
  world.outlive();
  ASSERT_EQ(world.current(1, 1, "k"), (World::Current{false, "old"}));
  const auto other = world.read(1, 2);
  ASSERT_TRUE(other);
  ASSERT_TRUE(other->rows.at("k").intent);
  EXPECT_EQ(world.snapshot(1, 2, world.stamp(1)), old);
}

// A transaction committed and not yet resolved is in every snapshot at or above
// its commit stamp and in none below it.
TEST(TxnCrossRangeSim, ASnapshotHoldsAnUnresolvedCommitOnlyAboveItsStamp) {
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::after_the_commit));
  for (const dannan::agree::Slot slot : {1u, 2u}) {
    EXPECT_EQ(world.snapshot(1, slot, world.between()), (SnapshotReader::Rows{{"k", "old"}})) << slot;
    EXPECT_EQ(world.snapshot(1, slot, world.stamp(1) + 1000), (SnapshotReader::Rows{{"k", "new"}})) << slot;
    const auto state = world.read(1, slot);
    ASSERT_TRUE(state);
    EXPECT_TRUE(state->rows.at("k").intent) << "a snapshot read finished what it met in slot " << slot;
  }
}

// What a snapshot read of a range settles it for good: a commit begun after it,
// by a node whose clock is far behind the snapshot, goes above it, in the range
// that was read and in the one that was not yet.
TEST(TxnCrossRangeSim, ACommitAfterASnapshotReadGoesAboveItWhateverTheClocks) {
  const SnapshotReader::Rows old{{"k", "old"}};
  World world;
  ASSERT_EQ(world.commit(0, {{1, {{"k", 0, "old"}}}, {2, {{"k", 0, "old"}}}}), Answer::committed);
  world.settle();
  const auto before = world.read(1, 1);
  const auto other = world.read(1, 2);
  ASSERT_TRUE(before && other);
  const auto snapshot = world.stamp(0) + 500'000;
  ASSERT_EQ(world.snapshot(0, 1, snapshot), old);
  ASSERT_EQ(world.commit(1, {{1, {{"k", before->rows.at("k").version(), "new"}}}, {2, {{"k", other->rows.at("k").version(), "new"}}}}), Answer::committed);
  ASSERT_LT(world.stamp(1), snapshot);
  EXPECT_GT(world.told(), snapshot);
  EXPECT_EQ(world.snapshot(0, 1, snapshot), old);
  EXPECT_EQ(world.snapshot(0, 2, snapshot), old);
}

// The same of a transaction met pending: its intents were laid before the
// snapshot was read, so only its record can hold its commit above it.
TEST(TxnCrossRangeSim, APendingTransactionMetByASnapshotCommitsAboveIt) {
  const SnapshotReader::Rows old{{"k", "old"}};
  World world;
  ASSERT_TRUE(world.coordinator_dies(World::Death::not_yet));
  // Within its lifetime, and above any stamp node 0 has to commit at.
  const auto snapshot = world.stamp(0) + 5000;
  ASSERT_EQ(world.snapshot(1, 1, snapshot), old);
  const auto stamp = world.finish_pending();
  ASSERT_TRUE(stamp);
  ASSERT_LT(world.stamp(0), snapshot);
  EXPECT_GT(*stamp, snapshot);
  EXPECT_EQ(world.snapshot(1, 1, snapshot), old);
  EXPECT_EQ(world.snapshot(1, 2, snapshot), old);
}

// Clients on every node running transactions of reads and appends over rows of
// two ranges, each client one after another, the nodes' clocks apart and the
// network slow and losing messages. At `snapshot` (REPEATABLE READ) a
// transaction reads at one stamp, and may append only to a row no newer than it;
// at `read_committed` each read is at a stamp of its own. An append is made on
// the row as a current read finds it, that version being what the commit
// expects. Lists are text, their elements separated by commas.
class ListClients {
 public:
  ListClients(World& world, sim::Isolation level) : _world(world), _level(level) {}

  void run(size_t clients, size_t each) {
    for (size_t i = 0; i < clients; ++i) {
      auto client = std::make_shared<Client>();
      client->number = i;
      client->at = i % 3;
      client->left = each;
      begin(client);
    }
    _running = clients;
    _world.sim().run_until([&] { return _running == 0; }, 20'000'000);
  }
  bool finished() const { return _running == 0; }
  const sim::History& history() const { return _history; }
  size_t committed = 0;
  size_t refused = 0;

 private:
  struct Written {
    uint64_t expected = 0;
    std::vector<uint64_t> list;
  };
  struct Client {
    size_t number = 0;
    size_t at = 0;
    size_t left = 0;
    // The session's last commit: no snapshot of its own is below it.
    uint64_t last = 0;
    uint64_t snapshot = 0;
    size_t index = 0;
    size_t next = 0;
    std::vector<sim::Statement> statements;
    std::map<std::string, Written> mine;
  };
  using Ref = std::shared_ptr<Client>;

  static dannan::agree::Slot slot_of(const std::string& key) { return key == "y" ? 2 : 1; }
  static std::vector<uint64_t> parse(const std::string& text) {
    std::vector<uint64_t> out;
    for (size_t from = 0; from < text.size();) {
      const auto comma = text.find(',', from);
      out.push_back(std::stoull(text.substr(from, comma - from)));
      from = comma == std::string::npos ? text.size() : comma + 1;
    }
    return out;
  }
  static std::string print(const std::vector<uint64_t>& list) {
    std::string out;
    for (const auto element : list) out += (out.empty() ? "" : ",") + std::to_string(element);
    return out;
  }

  uint64_t now(const Ref& me) { return std::max(_world.stamp(me->at), me->last); }
  void later(std::function<void()> task) { _world.sim().after(1 + _world.sim().random.below(5), std::move(task)); }

  void begin(const Ref& me) {
    if (me->left == 0) {
      --_running;
      return;
    }
    --me->left;
    me->statements = sim::random_transaction(_world.sim().random, {"x", "y", "z"}, _elements);
    me->index = _history.invoke(me->number, {}, sim::encode_statements(me->statements), _world.sim().now_ms(), me->at);
    me->next = 0;
    me->mine.clear();
    me->snapshot = now(me);
    later([this, me] { step(me); });
  }
  void cancel(const Ref& me) {
    ++refused;
    _history.cancel(me->index, _world.sim().now_ms());
    later([this, me] { begin(me); });
  }
  void step(const Ref& me) {
    if (me->next == me->statements.size()) return commit(me);
    auto& statement = me->statements[me->next];
    if (const auto mine = me->mine.find(statement.key); mine != me->mine.end()) {
      if (statement.kind == sim::Statement::Kind::read)
        statement.list = mine->second.list;
      else
        mine->second.list.push_back(statement.element);
      ++me->next;
      return later([this, me] { step(me); });
    }
    if (statement.kind == sim::Statement::Kind::append) return lock(me, 0);
    if (_level == sim::Isolation::read_committed) me->snapshot = now(me);
    _world.reader(me->at).read({slot_of(statement.key), range_name}, {statement.key, statement.key + '\0'}, me->snapshot,
                               [this, me](std::optional<SnapshotReader::Rows> rows) {
                                 if (!rows) return cancel(me);
                                 auto& asked = me->statements[me->next++];
                                 if (const auto row = rows->find(asked.key); row != rows->end()) asked.list = parse(row->second);
                                 later([this, me] { step(me); });
                               });
  }
  // An append's current read: an intent met is finished, or waited out.
  void lock(const Ref& me, size_t tries) {
    if (tries == 20) return cancel(me);
    const auto slot = slot_of(me->statements[me->next].key);
    _world.fetch(me->at, slot, [this, me, slot, tries](std::optional<RangeState> state) {
      if (!state) return cancel(me);
      const auto& statement = me->statements[me->next];
      Written written;
      if (const auto row = state->rows.find(statement.key); row != state->rows.end()) {
        if (row->second.intent)
          return _world.committer(me->at).finish(
              slot, *row->second.intent, [this, me, tries](CrossRangeCommitter::Met) { later([this, me, tries] { lock(me, tries + 1); }); });
        const auto& newest = row->second.versions.front();
        if (_level == sim::Isolation::snapshot && newest.stamp > me->snapshot) return cancel(me);
        written.expected = row->second.version();
        written.list = parse(newest.value.value_or(""));
      }
      written.list.push_back(statement.element);
      me->mine[statement.key] = std::move(written);
      ++me->next;
      later([this, me] { step(me); });
    });
  }
  void commit(const Ref& me) {
    if (_world.sim().random.one_in(10)) return cancel(me);
    std::map<dannan::agree::Slot, std::vector<RowWrite>> writes;
    for (const auto& [key, written] : me->mine) writes[slot_of(key)].push_back({key, written.expected, print(written.list)});
    _world.committer(me->at).commit(in_slots(std::move(writes)), [this, me](Answer answer, uint64_t stamp) {
      if (answer == Answer::refused) return cancel(me);
      if (answer == Answer::committed) {
        ++committed;
        me->last = std::max(me->last, stamp);
        _history.answer(me->index, sim::encode_reads(me->statements), _world.sim().now_ms());
      }
      // Unknown: never answered, so the checker takes it either way.
      later([this, me] { begin(me); });
    });
  }

  World& _world;
  const sim::Isolation _level;
  sim::History _history;
  uint64_t _elements = 0;
  size_t _running = 0;
};

// The level a session asked for is the level it had, its own earlier commits
// seen by it (`Order::session`), over ranges and from every node.
class TxnCrossRangeIsolation : public testing::TestWithParam<sim::Isolation> {};

TEST_P(TxnCrossRangeIsolation, NoAnomalyOverTwoRangesFromEveryNode) {
  sim::NetworkFaults faults;
  faults.max_delay_ms = 5;
  faults.drop_one_in = 100;
  World world(7, faults);
  world.skew(0, 40);
  world.skew(1, -40);
  ListClients clients(world, GetParam());
  clients.run(6, 40);
  ASSERT_TRUE(clients.finished());
  const auto verdict = sim::check_isolation(clients.history(), GetParam(), sim::Order::session);
  for (const auto& anomaly : verdict.anomalies) ADD_FAILURE() << anomaly.kind << ": " << anomaly.why;
  EXPECT_TRUE(verdict.ok);
  // Enough of both, or the run showed nothing.
  EXPECT_GT(clients.committed, 60u);
  EXPECT_GT(clients.refused, 20u);
}

INSTANTIATE_TEST_SUITE_P(Levels, TxnCrossRangeIsolation, testing::Values(sim::Isolation::snapshot, sim::Isolation::read_committed),
                         [](const auto& level) { return level.param == sim::Isolation::snapshot ? "Snapshot" : "ReadCommitted"; });

}  // namespace
}  // namespace kvasir::txn
