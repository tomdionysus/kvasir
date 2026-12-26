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
  void submit(const std::string& key) { submit(std::vector<RowWrite>{{key, 0, "v"}}); }
  void submit(std::vector<RowWrite> writes) {
    proposer.submit(std::move(writes), [this](RangeProposer::Answer answer, uint64_t, const std::string& reason) {
      told.push_back(answer);
      why.push_back(reason);
    });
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
  std::vector<std::string> why;
};

TEST(RangeProposer, EachCommitOfABatchIsToldItsOwnReason) {
  Bed b;
  b.submit("a");
  b.submit("b");
  b.waits.run();
  ASSERT_EQ(b.committer.answers.size(), 1u);
  b.committer.answers[0]({{RangeProposer::Answer::unavailable, 0, "no majority"}, {RangeProposer::Answer::refused}});
  b.run();
  EXPECT_EQ(b.why, (std::vector<std::string>{"no majority", ""}));
}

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

RowWrite header(RowWrite::Header what) {
  RowWrite write;
  write.key = header_key;
  write.header = what;
  return write;
}

// Every commit to a table looks at its header: that alone keeps none apart.
TEST(RangeProposer, CommitsThatOnlyLookAtTheHeaderGoTogether) {
  Bed b;
  b.submit({header(RowWrite::Header::made), {"a", 0, "v"}});
  b.submit({header(RowWrite::Header::made), {"b", 0, "v"}});
  b.waits.run();
  ASSERT_EQ(b.committer.sent.size(), 1u);
  EXPECT_EQ(b.committer.sent[0].size(), 2u);
}

// One that makes or ends the range goes with none that looks, before it or after.
TEST(RangeProposer, ACommitThatMakesOrEndsTheRangeGoesAlone) {
  for (const auto what : {RowWrite::Header::make, RowWrite::Header::end}) {
    for (const bool first : {true, false}) {
      SCOPED_TRACE(testing::Message() << static_cast<int>(what) << first);
      Bed b;
      b.submit({header(first ? what : RowWrite::Header::made)});
      b.submit({header(first ? RowWrite::Header::made : what)});
      b.waits.run();
      ASSERT_EQ(b.committer.sent.size(), 1u);
      EXPECT_EQ(b.committer.sent[0].size(), 1u);
    }
  }
}

}  // namespace
}  // namespace kvasir::txn
