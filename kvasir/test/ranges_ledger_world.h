//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/test/cross_range_world.h"
#include "kvasir/txn/range_proposer.h"
#include "kvasir/txn/ranges_ledger.h"

namespace kvasir::txn::cross_range {

using Told = std::pair<Ledger::Answer, uint64_t>;

// A table in the range of the slot of its number, and a ledger on each node.
struct LedgerBed {
  RangeProposer& proposer(size_t at, const Range& range) {
    auto& one = proposers[{at, range}];
    if (!one.second) {
      StampedCommitter::Settings settings;
      settings.space = sim::Cluster::space;
      settings.slot = range.slot;
      settings.name = range.name;
      settings.replicas = world.cluster().ids();
      settings.version = sim::Cluster::genesis_version;
      one.first = std::make_unique<StampedCommitter>(
          world.cluster().agreement(at), executor(), settings, [this, at] { return world.stamp(at); }, [this] { return world.sim().now_ms(); });
      RangeProposer::Settings batches;
      batches.window = 1ms;
      one.second = std::make_unique<RangeProposer>(*one.first, executor(), batches, schedule());
    }
    return *one.second;
  }
  RangesLedger& ledger(size_t at) {
    auto& one = ledgers[at];
    if (!one) {
      RangesLedger::Settings settings;
      settings.space = sim::Cluster::space;
      one = std::make_unique<RangesLedger>(
          world.cluster().agreement(at), executor(), settings, [](uint64_t table) { return Range{static_cast<dannan::agree::Slot>(table), range_name}; },
          [this, at](const Range& range) -> RangeProposer& { return proposer(at, range); }, world.committer(at),
          [this](dannan::agree::Slot) { return world.served(); }, [this](const Range& range, const std::string&) { damaged.push_back(range.slot); });
    }
    return *one;
  }
  boost::asio::any_io_executor executor() { return world.sim().io.get_executor(); }
  RangeProposer::Schedule schedule() {
    return [this](std::chrono::milliseconds after, std::function<void()> then) { world.sim().after(static_cast<uint64_t>(after.count()), std::move(then)); };
  }

  Told commit(size_t at, Store::Prepared writes) {
    std::optional<Told> told;
    ledger(at).commit(std::move(writes), [&](Ledger::Answer answer, uint64_t stamp) { told = Told(answer, stamp); });
    EXPECT_FALSE(told) << "answered inline";
    world.sim().run_until([&] { return told.has_value(); }, 1'000'000);
    return told.value_or(Told(Ledger::Answer::unknown, 1));
  }
  std::optional<Ledger::Agreed> read(size_t at, Ledger::Keys keys) {
    return answer([&](Ledger::Read done) { ledger(at).read(std::move(keys), std::move(done)); });
  }
  std::optional<Ledger::Agreed> read_table(size_t at, uint64_t table) {
    return answer([&](Ledger::Read done) { ledger(at).read_table(table, std::move(done)); });
  }
  std::optional<Ledger::Agreed> answer(const std::function<void(Ledger::Read)>& ask) {
    bool answered = false;
    std::optional<Ledger::Agreed> agreed;
    ask([&](std::optional<Ledger::Agreed> told) {
      answered = true;
      agreed = std::move(told);
    });
    world.sim().run_until([&] { return answered; }, 1'000'000);
    EXPECT_TRUE(answered);
    return agreed;
  }

  World world;
  std::vector<dannan::agree::Slot> damaged;
  std::map<std::pair<size_t, Range>, std::pair<std::unique_ptr<StampedCommitter>, std::unique_ptr<RangeProposer>>> proposers;
  std::map<size_t, std::unique_ptr<RangesLedger>> ledgers;
};

}  // namespace kvasir::txn::cross_range
