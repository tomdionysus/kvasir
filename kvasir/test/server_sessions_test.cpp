//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The list of a node's connections, as MySQL 8.4.13's process list shows them
// (observed; TODO/2026-12-25-admin-plugin.md): one not signed in is
// "unauthenticated user", Connect, "Receiving from client"; an idle one is
// Sleep, its State empty and its Info NULL; Time runs from the start of the last
// command, whether or not that has ended.

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "dannan/test/fixtures/stepped_time.h"
#include "kvasir/server/sessions.h"

namespace kvasir::server {
namespace {

using std::chrono::milliseconds;
using std::chrono::seconds;

TEST(ServerSessions, AConnectionNotSignedInIsShownAsOne) {
  dannan::test::SteppedTime time;
  Sessions sessions(time);
  const auto entry = sessions.enter(7, "10.0.0.1:4000");
  time.advance(seconds(2));
  const auto list = sessions.processes();
  ASSERT_EQ(list.size(), 1u);
  EXPECT_EQ(list[0].id, 7u);
  EXPECT_EQ(list[0].user, "unauthenticated user");
  EXPECT_EQ(list[0].host, "10.0.0.1:4000");
  EXPECT_EQ(list[0].database, std::nullopt);
  EXPECT_EQ(list[0].command, "Connect");
  EXPECT_EQ(list[0].seconds, 2);
  EXPECT_EQ(list[0].state, "Receiving from client");
  EXPECT_EQ(list[0].info, std::nullopt);
}

TEST(ServerSessions, ASignedInConnectionSleepsInItsDatabase) {
  dannan::test::SteppedTime time;
  Sessions sessions(time);
  const auto entry = sessions.enter(7, "10.0.0.1:4000");
  time.advance(seconds(5));
  entry->signed_in("root", "shop");
  const auto list = sessions.processes();
  ASSERT_EQ(list.size(), 1u);
  EXPECT_EQ(list[0].user, "root");
  EXPECT_EQ(list[0].database, "shop");
  EXPECT_EQ(list[0].command, "Sleep");
  EXPECT_EQ(list[0].seconds, 0);
  EXPECT_EQ(list[0].state, "");
  EXPECT_EQ(list[0].info, std::nullopt);
}

TEST(ServerSessions, ARunningStatementIsShownWithItsText) {
  dannan::test::SteppedTime time;
  Sessions sessions(time);
  const auto entry = sessions.enter(7, "10.0.0.1:4000");
  entry->signed_in("root", std::nullopt);
  time.advance(seconds(9));
  entry->began("Query", "  /* lead */ SELECT 1 ; ");
  time.advance(milliseconds(1999));
  auto list = sessions.processes();
  ASSERT_EQ(list.size(), 1u);
  EXPECT_EQ(list[0].command, "Query");
  EXPECT_EQ(list[0].seconds, 1);
  EXPECT_EQ(list[0].state, "executing");
  EXPECT_EQ(list[0].info, "/* lead */ SELECT 1");

  entry->now("updating");
  list = sessions.processes();
  EXPECT_EQ(list[0].state, "updating");
  EXPECT_EQ(list[0].info, "/* lead */ SELECT 1");
}

// A two-second statement that ended a second ago shows 3 (observed).
TEST(ServerSessions, AnIdleConnectionsTimeRunsFromItsLastCommandsStart) {
  dannan::test::SteppedTime time;
  Sessions sessions(time);
  const auto entry = sessions.enter(7, "10.0.0.1:4000");
  entry->signed_in("root", std::nullopt);
  entry->began("Query", "USE shop");
  time.advance(seconds(2));
  entry->ended("shop");
  time.advance(seconds(1));
  auto list = sessions.processes();
  ASSERT_EQ(list.size(), 1u);
  EXPECT_EQ(list[0].command, "Sleep");
  EXPECT_EQ(list[0].seconds, 3);
  EXPECT_EQ(list[0].state, "");
  EXPECT_EQ(list[0].info, std::nullopt);
  EXPECT_EQ(list[0].database, "shop");

  // A command with no text begins it again.
  entry->began("Ping", std::nullopt);
  EXPECT_EQ(sessions.processes().at(0).info, std::nullopt);
  entry->ended("shop");
  EXPECT_EQ(sessions.processes().at(0).seconds, 0);
}

TEST(ServerSessions, TheListIsByIdAndAConnectionThatEndsLeavesIt) {
  dannan::test::SteppedTime time;
  Sessions sessions(time);
  const auto later = sessions.enter(9, "10.0.0.2:1");
  auto earlier = sessions.enter(8, "10.0.0.1:1");
  auto list = sessions.processes();
  ASSERT_EQ(list.size(), 2u);
  EXPECT_EQ(list[0].id, 8u);
  EXPECT_EQ(list[1].id, 9u);

  earlier.reset();
  list = sessions.processes();
  ASSERT_EQ(list.size(), 1u);
  EXPECT_EQ(list[0].id, 9u);
}

}  // namespace
}  // namespace kvasir::server
