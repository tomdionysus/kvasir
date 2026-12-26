//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <gtest/gtest.h>

#include <boost/asio/any_io_executor.hpp>
#include <boost/asio/post.hpp>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "kvasir/txn/cluster_events.h"

namespace kvasir::test {

// Tells the node what the test says, on the ranges' executor as it is asked to.
struct FakeEvents final : txn::ClusterEvents {
  dannan::contract::Cancel subscribe(Told of) override {
    EXPECT_FALSE(told) << "subscribed twice";
    ++subscriptions;
    told = std::move(of);
    return [this] { told = nullptr; };
  }
  std::optional<std::string> waiting() const override { return waits_for; }
  std::optional<std::string> cut_off() const override { return std::nullopt; }
  bool others() const override { return several; }
  std::optional<std::string> lost(dannan::agree::Slot slot) const override {
    const auto found = losses.find(slot);
    return found == losses.end() ? std::nullopt : std::optional(found->second);
  }
  void hold_seats(boost::asio::any_io_executor executor, Held held) override {
    ++holds;
    boost::asio::post(executor, [held = std::move(held)] { held(std::nullopt); });
  }
  size_t holds = 0;
  bool several = false;
  std::optional<std::string> waits_for;
  std::map<dannan::agree::Slot, std::string> losses;
  size_t subscriptions = 0;
  // While somebody is subscribed.
  Told told;
};

}  // namespace kvasir::test
