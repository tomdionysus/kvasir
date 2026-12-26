//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dannan/agree/transaction.h"
#include "dannan/test/fixtures/sim/agreement.h"
#include "kvasir/txn/agreement_registers.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/range_committer.h"
#include "kvasir/txn/snapshot_reader.h"

// Three nodes, unless a test asks for fewer, under Dannan's simulator, running its real Agreement and
// transactions, with Kvasir's committers and readers on top.
namespace kvasir::txn::cross_range {

namespace sim = dannan::test::sim;
using namespace std::chrono_literals;
using Answer = CrossRangeCommitter::Answer;

inline const dannan::agree::Name range_name{'r'};
// A second range in a slot.
inline const dannan::agree::Name beside_name{'s'};

// Writes to the range named `range_name` in each slot.
inline std::map<Range, std::vector<RowWrite>> in_slots(std::map<dannan::agree::Slot, std::vector<RowWrite>> writes) {
  std::map<Range, std::vector<RowWrite>> out;
  for (auto& [slot, rows] : writes) out[{slot, range_name}] = std::move(rows);
  return out;
}

inline RowWrite of_header(RowWrite::Header what) {
  RowWrite write;
  write.key = header_key;
  write.header = what;
  return write;
}

class World {
 public:
  // Nothing lost, and every message a millisecond on its way.
  static sim::NetworkFaults faults() {
    sim::NetworkFaults faults;
    faults.max_delay_ms = 1;
    return faults;
  }
  explicit World(uint64_t seed = 1, sim::NetworkFaults misbehaving = faults(), size_t nodes = 3) : _world(seed), _cluster(_world, nodes, misbehaving, true) {}
  // Every node started again, before any work, with a slot table of `count`:
  // the simulator's is small, so founding it is cheap.
  void with_slots(uint32_t count) {
    for (size_t i = 0; i < _cluster.size(); ++i) _cluster.restart_with_slots(i, count);
  }

  // The registers as node `at` asks for them; every slot is of the three nodes.
  // Whoever asks through them has one of its own, for a restart makes the node a
  // new agreement.
  std::unique_ptr<AgreementRegisters> registers(size_t at) {
    return std::make_unique<AgreementRegisters>(
        _cluster.agreement(at), _world.io.get_executor(), sim::Cluster::space,
        [this](dannan::agree::Slot) { return dannan::agree::ReplicaSet::of(_cluster.ids(), sim::Cluster::genesis_version); }, [this, at] { return stamp(at); });
  }
  // One of Kvasir's classes over registers of its own.
  template <class T>
  struct Over {
    std::unique_ptr<AgreementRegisters> registers;
    std::unique_ptr<T> one;
  };

  // Node `at`'s committer; every slot holds a range,
  // and slot 1 a second.
  CrossRangeCommitter& committer(size_t at) {
    auto& slot = _committers[at];
    if (!slot.one) {
      slot.registers = registers(at);
      slot.one =
          std::make_unique<CrossRangeCommitter>(*slot.registers, _world.io.get_executor(), CrossRangeCommitter::Settings{},
                                                [this, at](dannan::agree::Slot of, std::function<void(std::optional<std::vector<dannan::agree::Name>>)> done) {
                                                  if (!_lists[at]) return done(std::nullopt);
                                                  std::vector<dannan::agree::Name> names{range_name};
                                                  if (of == 1) names.push_back(beside_name);
                                                  done(std::move(names));
                                                });
    }
    return *slot.one;
  }
  // Node `at`'s committer of the range in slot 1 alone.
  RangeCommitter& range_one(size_t at) {
    auto& slot = _range_one[at];
    if (!slot.one) {
      StampedCommitter::Settings settings;
      settings.range = {1, range_name};
      slot.registers = registers(at);
      slot.one = std::make_unique<StampedCommitter>(*slot.registers, _world.io.get_executor(), settings, [this] { return _world.now_ms(); });
    }
    return *slot.one;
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
    committer(0).commit(in_slots({{1, {{key, 0, "across"}}}, {2, {{key, 0, "across"}}}}), [&](Answer a, uint64_t, const std::string&) { race.across = a; });
    _world.after(ms, [&] { range_one(1).commit({{{key, 0, "alone"}}}, [&](std::vector<RangeCommitter::Told> told) { race.alone = told.at(0).answer; }); });
    _world.run_until([&] { return race.across && race.alone; }, 1'000'000);
    return race;
  }

  SnapshotReader& reader(size_t at) {
    auto& slot = _readers[at];
    if (!slot.one) {
      slot.registers = registers(at);
      slot.one = std::make_unique<SnapshotReader>(*slot.registers, _world.io.get_executor(), SnapshotReader::Settings{},
                                                  [this](const Range& range, const std::string&) { damaged.push_back(range.slot); });
    }
    return *slot.one;
  }
  // A range's rows at a snapshot, read from node `at`; none if not answered, or if
  // the range was not there.
  std::optional<SnapshotReader::Rows> snapshot(size_t at, dannan::agree::Slot slot, uint64_t stamp) {
    auto seen = found(at, slot, stamp);
    if (!seen || seen->absent) return std::nullopt;
    return std::move(seen->rows);
  }
  std::optional<SnapshotReader::Found> found(size_t at, dannan::agree::Slot slot, uint64_t stamp) {
    bool answered = false;
    std::optional<SnapshotReader::Found> found;
    reader(at).read({slot, range_name}, {}, stamp, [&](std::optional<SnapshotReader::Found> f) {
      answered = true;
      found = std::move(f);
    });
    _world.run_until([&] { return answered; }, 1'000'000);
    return found;
  }

  // The commit's answer, once the world has run to it; its stamp is `told()`.
  std::optional<Answer> commit(size_t at, std::map<dannan::agree::Slot, std::vector<RowWrite>> writes) {
    return commit_ranges(at, in_slots(std::move(writes)));
  }
  std::optional<Answer> commit_ranges(size_t at, std::map<Range, std::vector<RowWrite>> writes) {
    std::optional<Answer> answer;
    committer(at).commit(std::move(writes), [&](Answer a, uint64_t stamp, const std::string&) {
      answer = a;
      _told = stamp;
    });
    _world.run_until([&] { return answer.has_value(); }, 1'000'000);
    return answer;
  }

  uint64_t told() const { return _told; }

  // Makes the range named `range_name` in each slot, as node 0.
  bool make(const std::vector<dannan::agree::Slot>& slots = {1, 2}) {
    std::map<Range, std::vector<RowWrite>> writes;
    for (const auto slot : slots) writes[{slot, range_name}] = {of_header(RowWrite::Header::make)};
    if (commit_ranges(0, std::move(writes)) != Answer::committed) return false;
    settle();
    return true;
  }

  // Bytes that are no range's written over the range in `slot` by node `at`.
  void damage(size_t at, dannan::agree::Slot slot, std::function<void(bool)> done) {
    const auto nonsense = [](std::span<const std::optional<dannan::agree::Bytes>>) { return dannan::agree::Changed{{dannan::agree::Bytes{0xff}}, {}}; };
    _cluster.agreement(at).change(sim::Cluster::space, slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, nonsense, {}, 2000ms,
                                  _world.io.get_executor(), [done = std::move(done)](dannan::agree::Outcome outcome) { done(outcome.committed); });
  }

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
    fetch(
        at, slot,
        [&](std::optional<RangeState> told) {
          answered = true;
          state = std::move(told);
        },
        name);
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
    if (!state || !state->rows.contains(dead_key)) return std::nullopt;
    Batch batch;
    batch.operations.push_back(Lay{transaction.id(), transaction.record_slot(), {{dead_key, state->rows.at(dead_key).version(), "new"}}});
    bool ended = false;
    std::optional<Verdict> verdict;
    _cluster.agreement(at).change(
        sim::Cluster::space, slot, {name}, _cluster.ids(), sim::Cluster::genesis_version, commit_change(std::move(batch)), {}, 2000ms, _world.io.get_executor(),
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
  // there ("old") as it made them, step by step as CrossRangeCommitter does, and stops for good
  // at `death`. A resolver that does nothing stands for the resolves it never
  // reaches, so the point of its death is exact. Whether it got that far.
  // Whose ranges it writes, `beside` adds the second range of slot 1.
  bool coordinator_dies(Death death, bool beside = false) {
    std::vector<Range> ranges{{1, range_name}, {2, range_name}};
    if (beside) ranges.push_back({1, beside_name});
    std::map<Range, std::vector<RowWrite>> old;
    for (const auto& range : ranges) old[range] = {of_header(RowWrite::Header::make), {dead_key, 0, "old"}};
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
    _committers[0].one.reset();
    _committers[0].registers.reset();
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
  sim::Cluster& cluster() { return _cluster; }

  // The slots whose ranges a snapshot's read found damaged.
  std::vector<dannan::agree::Slot> damaged;
  // The row a coordinator that dies was writing.
  std::string dead_key = "k";

 private:
  static constexpr uint64_t lifetime = 10'000;

  sim::World _world;
  sim::Cluster _cluster;
  std::array<uint64_t, 3> _skew{};
  std::array<bool, 3> _lists{true, true, true};
  std::array<Over<CrossRangeCommitter>, 3> _committers;
  std::array<Over<StampedCommitter>, 3> _range_one;
  std::array<Over<SnapshotReader>, 3> _readers;
  std::shared_ptr<dannan::agree::Agreement::Transaction> _dead;
  uint64_t _between = 0;
  uint64_t _after = 0;
  uint64_t _told = 0;
};

inline std::optional<std::string> value_of(const std::optional<RangeState>& state, const std::string& key) {
  if (!state) return std::nullopt;
  return read_at(*state, key, UINT64_MAX).value;
}

}  // namespace kvasir::txn::cross_range
