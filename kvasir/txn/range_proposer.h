//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "dannan/contract/completion.h"
#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/range_committer.h"

// A range's proposer on one node (TODO/2026-11-20-commit-protocol.md, "A
// commit on one range", step 2): the commits sent to it within a short window
// go as one batch through the range's committer, so a burst of commits costs
// the rounds and syncs of one. One batch is in flight at a time, so batches are
// decided in the order they were made. No two commits of a batch share a row: a
// commit that would is held for the next. Every node may run one for a range
// at once: the version check inside the range's changes keeps that safe, and
// only costs the losers a refusal.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with, the committer's. It outlives the
// answer to its batch in flight, which the committer posts once.
namespace kvasir::txn {

class RangeProposer {
 public:
  using Answer = RangeCommitter::Answer;
  // `stamp` and `why` are RangeCommitter::Told's.
  using Done = std::function<void(Answer, uint64_t stamp, std::string why)>;

  struct Settings {
    // A batch waits this long for more commits, then goes.
    std::chrono::milliseconds window{10};
    // A batch goes at once when it holds this many.
    size_t most = 64;
  };

  RangeProposer(RangeCommitter& committer, boost::asio::any_io_executor executor, Settings settings, dannan::contract::Schedule schedule);

  // Adds the commit to the next batch; `done` is called once, never inline.
  // After stop(), it is answered unknown at once (posted).
  void submit(std::vector<RowWrite> writes, Done done);

  // Before the committer it sends to goes: no batch is sent after it, no wait
  // for a window is left on the clock, and
  // each commit not yet sent is answered unknown (it took no effect, but its
  // caller cannot tell that from a lost answer). The batch in flight is
  // answered as the agreement answers it, if it does.
  void stop();

  // Batches sent, for a test that the proposer batches at all.
  size_t batches() const noexcept { return _batches; }

 private:
  struct Pending {
    std::vector<RowWrite> writes;
    Done done;
  };
  void arm();
  void send();

  RangeCommitter& _committer;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const dannan::contract::Schedule _schedule;
  std::vector<Pending> _pending;
  bool _armed = false;
  // Takes back the last window booked.
  dannan::contract::Cancel _window;
  bool _in_flight = false;
  bool _stopped = false;
  size_t _batches = 0;
};

}  // namespace kvasir::txn
