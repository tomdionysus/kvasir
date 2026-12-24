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
#include <memory>
#include <optional>
#include <string>

#include "dannan/agree/agreement.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/range_proposer.h"

// The ledger over the ranges (TODO/2026-12-24-storage-design.md, "The ranges
// adapter"). Each table is in one range, which holds no other's rows, as
// row_codec.h lays them. A commit in one range goes to this node's proposer for
// it; a wider one goes across them, whole or not at all.
//
// A read asks each range strictly, on its own: two ranges are not read at one
// stamp.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with, that of the committers. It outlives
// every call it was given.
namespace kvasir::txn {

class RangesLedger final : public Ledger {
 public:
  using Range = CrossRangeCommitter::Range;
  using Locate = CrossRangeCommitter::Locate;
  // The range a table is in.
  using Home = std::function<Range(uint64_t table)>;
  // This node's one proposer for a range.
  using Proposer = std::function<RangeProposer&(const Range&)>;
  // Told each time a read meets bytes that are not a range's or a row's: they
  // will not mend by being read again, and somebody must hear of it.
  using Damaged = std::function<void(const Range&, const std::string& why)>;

  struct Settings {
    std::string space;
    // Each round of a read.
    std::chrono::milliseconds deadline{2000};
    // How often a read finishes the transactions it met and reads again.
    size_t rereads = 8;
  };

  RangesLedger(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Home home, Proposer proposer,
               CrossRangeCommitter& across, Locate locate, Damaged damaged);

  // Nothing to write is committed, at stamp zero.
  void commit(Store::Prepared writes, Committed done) override;
  // None when a range does not answer, holds damaged bytes, or has a row asked
  // for that a live transaction holds.
  void read(Keys keys, Read done) override;
  void read_table(uint64_t table, Read done) override;

 private:
  struct Reading;
  void fetch(const std::shared_ptr<Reading>& reading);
  void fetched(const std::shared_ptr<Reading>& reading);
  std::optional<Agreed> agreed(const Reading& reading) const;
  void answer(const std::shared_ptr<Reading>& reading, std::optional<Agreed> agreed);

  dannan::agree::Agreement& _agreement;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Home _home;
  const Proposer _proposer;
  CrossRangeCommitter& _across;
  const Locate _locate;
  const Damaged _damaged;
};

}  // namespace kvasir::txn
