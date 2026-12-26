//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <chrono>
#include <string>
#include <vector>

#include "dannan/test/fixtures/hand_schedule.h"
#include "kvasir/test/fake_registers.h"
#include "kvasir/txn/sweeper.h"

namespace kvasir::txn {
namespace {

using namespace std::chrono_literals;
using Delays = std::vector<std::chrono::milliseconds>;

struct Bed {
  // The sweep under way ends so.
  void answer(Registers::Swept swept) {
    registers.swept(registers.sweeps.size() - 1, std::move(swept));
    io.restart();
    io.run();
  }
  void clean() { answer({.finished = 1, .whole = true}); }
  size_t sweeps() const { return registers.sweeps.size(); }

  boost::asio::io_context io;
  FakeRegisters registers{io.get_executor()};
  dannan::test::HandSchedule clock;
  size_t resolved = 0;
  std::vector<std::string> failing;
  Sweeper sweeper{registers,
                  [this](dannan::agree::Slot, const dannan::agree::TxnId&, dannan::agree::TxnState, uint64_t, std::function<void(std::string)>) { ++resolved; },
                  {.soon = 15s, .every = 1h, .again = 5min, .deadline = 20s},
                  clock.schedule(),
                  [this](const std::string& why) { failing.push_back(why); }};
};

TEST(Sweeper, TheFirstComesSoonAfterTheStart) {
  Bed b;
  EXPECT_EQ(b.clock.live(), 0u);
  b.sweeper.start();
  EXPECT_EQ(b.clock.delays(), Delays{15s});
  EXPECT_EQ(b.sweeps(), 0u);
  b.clock.run();
  ASSERT_EQ(b.sweeps(), 1u);
  EXPECT_EQ(b.registers.sweeps[0].deadline, 20s);
  // With what resolves the rows' intents.
  b.registers.sweeps[0].resolver(0, {}, dannan::agree::TxnState::committed, 1, [](const std::string&) {});
  EXPECT_EQ(b.resolved, 1u);
}

TEST(Sweeper, NothingComesBeforeTheStart) {
  Bed b;
  b.sweeper.soon();
  EXPECT_EQ(b.clock.live(), 0u);
  EXPECT_EQ(b.sweeps(), 0u);
}

TEST(Sweeper, OneThatLeftNothingIsFollowedInAnHour) {
  Bed b;
  b.sweeper.start();
  b.clock.run();
  // One at a time.
  EXPECT_EQ(b.clock.live(), 0u);
  b.clean();
  EXPECT_EQ(b.clock.delays(), Delays{1h});
  b.clock.run();
  EXPECT_EQ(b.sweeps(), 2u);
}

TEST(Sweeper, OneThatLeftSomethingIsFollowedInFiveMinutes) {
  Bed b;
  b.sweeper.start();
  b.clock.run();
  b.answer({.left = 1, .why = "a replica is away", .whole = true});
  EXPECT_EQ(b.clock.delays(), Delays{5min});
  b.clock.run();
  b.answer({.why = "the deadline passed", .whole = false});
  EXPECT_EQ(b.clock.delays(), Delays{5min});
}

TEST(Sweeper, AnEventBringsTheNextForward) {
  Bed b;
  b.sweeper.start();
  b.clock.run();
  b.clean();
  b.sweeper.soon();
  EXPECT_EQ(b.clock.delays(), Delays{15s});
  // The first event's wait stands: a flurry of them puts nothing off.
  const auto booked = b.clock.ever();
  b.sweeper.soon();
  EXPECT_EQ(b.clock.ever(), booked);
  b.clock.run();
  EXPECT_EQ(b.sweeps(), 2u);
}

TEST(Sweeper, AnEventDuringOneIsFollowedByAnother) {
  Bed b;
  b.sweeper.start();
  b.clock.run();
  b.sweeper.soon();
  EXPECT_EQ(b.clock.live(), 0u);
  EXPECT_EQ(b.sweeps(), 1u);
  b.clean();
  EXPECT_EQ(b.clock.delays(), Delays{15s});
  b.clock.run();
  b.clean();
  // That event has been served.
  EXPECT_EQ(b.clock.delays(), Delays{1h});
}

TEST(Sweeper, WhatWasLeftIsToldOnceUntilNothingIs) {
  Bed b;
  b.sweeper.start();
  const auto next = [&b](Registers::Swept swept) {
    b.clock.run();
    b.answer(std::move(swept));
  };
  next({.left = 1, .why = "first", .whole = true});
  next({.why = "second", .whole = false});
  EXPECT_EQ(b.failing, std::vector<std::string>{"first"});
  next({.whole = true});
  next({.left = 2, .why = "third", .whole = true});
  EXPECT_EQ(b.failing, (std::vector<std::string>{"first", "third"}));
}

TEST(Sweeper, OneStoppedLeavesNoWait) {
  Bed b;
  b.sweeper.start();
  b.sweeper.stop();
  EXPECT_EQ(b.clock.live(), 0u);
  b.sweeper.soon();
  b.sweeper.start();
  EXPECT_EQ(b.clock.live(), 0u);
}

TEST(Sweeper, OneStoppedAsItSweepsBooksNoOther) {
  Bed b;
  b.sweeper.start();
  b.clock.run();
  b.sweeper.soon();
  b.sweeper.stop();
  b.answer({.left = 1, .why = "stopping", .whole = false});
  EXPECT_EQ(b.clock.live(), 0u);
  EXPECT_TRUE(b.failing.empty());
}

}  // namespace
}  // namespace kvasir::txn
