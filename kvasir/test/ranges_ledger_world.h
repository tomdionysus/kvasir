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
      settings.range = range;
      one.first.registers = world.registers(at);
      one.first.one = std::make_unique<StampedCommitter>(*one.first.registers, executor(), settings, [this] { return world.sim().now_ms(); });
      RangeProposer::Settings batches;
      batches.window = 1ms;
      one.second = std::make_unique<RangeProposer>(*one.first.one, executor(), batches, schedule());
    }
    return *one.second;
  }
  RangesLedger& ledger(size_t at) {
    auto& slot = ledgers[at];
    if (!slot.one) {
      slot.registers = world.registers(at);
      slot.one = std::make_unique<RangesLedger>(
          *slot.registers, executor(), RangesLedger::Settings{}, [](TableId table) { return Range{static_cast<dannan::agree::Slot>(table.low), range_name}; },
          [this, at](const Range& range) -> RangeProposer& { return proposer(at, range); }, world.committer(at),
          [this](const Range& range, const std::string&) { damaged.push_back(range.slot); });
    }
    return *slot.one;
  }
  boost::asio::any_io_executor executor() { return world.sim().io.get_executor(); }
  dannan::contract::Schedule schedule() {
    return [this](std::chrono::milliseconds after, std::function<void()> then) { return world.sim().schedule_cancel(after, std::move(then)); };
  }

  Told commit(size_t at, Store::Prepared writes) {
    std::optional<Told> told;
    ledger(at).commit(std::move(writes), [&](Ledger::Answer answer, uint64_t stamp, const std::string&) { told = Told(answer, stamp); });
    EXPECT_FALSE(told) << "answered inline";
    world.sim().run_until([&] { return told.has_value(); }, 1'000'000);
    return told.value_or(Told(Ledger::Answer::unknown, 1));
  }
  // Makes tables, as node 0.
  bool make(const std::vector<uint64_t>& tables) {
    Store::Prepared writes;
    for (const auto table : tables) writes.tables.push_back({table, true});
    const bool made = commit(0, std::move(writes)).first == Ledger::Answer::committed;
    world.settle();
    return made;
  }
  std::optional<Ledger::Agreed> read(size_t at, Ledger::Keys keys) {
    return answer([&](Ledger::Read done) { ledger(at).read(std::move(keys), std::move(done)); });
  }
  std::optional<Ledger::Agreed> read_table(size_t at, TableId table) {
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
  std::map<std::pair<size_t, Range>, std::pair<World::Over<StampedCommitter>, std::unique_ptr<RangeProposer>>> proposers;
  std::map<size_t, World::Over<RangesLedger>> ledgers;
};

}  // namespace kvasir::txn::cross_range
