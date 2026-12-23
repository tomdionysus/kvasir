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
          [this] { return 1'000'000 + _world.now_ms(); });
    }
    return *slot;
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

  // Lets every resolve the commits handed Dannan finish.
  void settle() {
    _world.run_until([] { return false; }, 10'000);
  }

 private:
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

}  // namespace
}  // namespace kvasir::txn
