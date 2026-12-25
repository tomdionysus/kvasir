//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <optional>
#include <utility>
#include <vector>

#include "dannan/test/fixtures/hand_schedule.h"
#include "kvasir/txn/range_proposer.h"

// What a proposer does with its waits; what it commits is in txn_commit_sim_test.
namespace kvasir::txn {
namespace {

struct HeldCommitter final : RangeCommitter {
  void commit(std::vector<std::vector<RowWrite>> commits, Done done) override {
    sent.push_back(std::move(commits));
    answers.push_back(std::move(done));
  }
  std::vector<std::vector<std::vector<RowWrite>>> sent;
  std::vector<Done> answers;
};

struct Bed {
  void submit(const std::string& key) {
    proposer.submit({{key, 0, "v"}}, [this](RangeProposer::Answer answer, uint64_t) { told.push_back(answer); });
  }
  void run() {
    io.restart();
    io.run();
  }

  boost::asio::io_context io;
  HeldCommitter committer;
  dannan::test::HandSchedule waits;
  RangeProposer proposer{committer, io.get_executor(), {}, waits.schedule()};
  std::vector<RangeProposer::Answer> told;
};

TEST(RangeProposer, StoppingLeavesNoWaitForTheWindow) {
  Bed b;
  b.submit("a");
  ASSERT_EQ(b.waits.live(), 1u);
  b.proposer.stop();
  EXPECT_EQ(b.waits.live(), 0u);
  b.run();
  EXPECT_EQ(b.told, std::vector{RangeProposer::Answer::unknown});
  EXPECT_TRUE(b.committer.sent.empty());
}

// Nor does the answer to the batch in flight book one after it.
TEST(RangeProposer, ABatchAnsweredAfterStoppingLeavesNoWait) {
  Bed b;
  b.submit("a");
  b.waits.run();
  ASSERT_EQ(b.committer.sent.size(), 1u);
  b.submit("b");
  b.proposer.stop();
  b.committer.answers[0]({{RangeProposer::Answer::committed, 7}});
  EXPECT_EQ(b.waits.live(), 0u);
  b.run();
  EXPECT_EQ(b.told, (std::vector{RangeProposer::Answer::unknown, RangeProposer::Answer::committed}));
}

}  // namespace
}  // namespace kvasir::txn
