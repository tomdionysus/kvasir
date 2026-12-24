//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/commits.h"

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kvasir::txn {
namespace {

using Answers = std::vector<Commits::Answer>;

std::unique_ptr<Transaction> writing(Store& store, uint64_t table, const std::string& key) {
  auto t = std::make_unique<Transaction>(store.begin());
  std::string duplicate;
  EXPECT_EQ(store.insert(*t, table, key, {}, Row{"v"}, &duplicate), Store::Inserted::inserted);
  return t;
}

// The executor rule: the answer is posted, never given inside the call.
TEST(StoreCommits, TheAnswerIsPostedOnceAndNeverInline) {
  Store store;
  StoreCommits commits(store);
  boost::asio::io_context io;
  Answers told;
  commits.commit(writing(store, 1, "a"), io.get_executor(), [&](Commits::Answer a) { told.push_back(a); });
  EXPECT_TRUE(told.empty());
  io.run();
  EXPECT_EQ(told, Answers{Commits::Answer::committed});
}

// Answered committed: another transaction meets the row, and no lock is left.
TEST(StoreCommits, ACommittedRowIsThereAndItsLockIsGone) {
  Store store;
  StoreCommits commits(store);
  boost::asio::io_context io;
  commits.commit(writing(store, 1, "a"), io.get_executor(), [](Commits::Answer) {});
  io.run();
  auto next = store.begin();
  std::string duplicate = "unset";
  EXPECT_EQ(store.insert(next, 1, "a", {}, Row{"w"}, &duplicate), Store::Inserted::duplicate);
  EXPECT_EQ(duplicate, "");
  EXPECT_TRUE(store.remove(next, 1, "a"));
  store.rollback(next);
}

// A table it wrote was dropped before it committed: refused, and none of its
// other writes are kept.
TEST(StoreCommits, ACommitThatLostATableIsRefusedWhole) {
  Store store;
  StoreCommits commits(store);
  boost::asio::io_context io;
  auto t = writing(store, 1, "a");
  std::string duplicate;
  ASSERT_EQ(store.insert(*t, 2, "b", {}, Row{"v"}, &duplicate), Store::Inserted::inserted);
  store.drop_table(1);
  Answers told;
  commits.commit(std::move(t), io.get_executor(), [&](Commits::Answer a) { told.push_back(a); });
  io.run();
  EXPECT_EQ(told, Answers{Commits::Answer::refused});
  auto next = store.begin();
  EXPECT_EQ(store.insert(next, 2, "b", {}, Row{"w"}, &duplicate), Store::Inserted::inserted);
  store.rollback(next);
}

}  // namespace
}  // namespace kvasir::txn
