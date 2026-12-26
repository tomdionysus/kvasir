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

#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/range_proposer.h"
#include "kvasir/txn/registers.h"

// The ledger over the ranges (TODO/2026-12-24-storage-design.md, "The ranges
// adapter"). Each table is in one range, which holds no other's rows, as
// row_codec.h lays them. A commit in one range goes to this node's proposer for
// it; a wider one goes across them, whole or not at all.
//
// A read asks each range strictly, on its own: two ranges are not read at one
// stamp. Only read_table_held() asks this node's own copy.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with, that of the committers. It outlives
// every call it was given.
namespace kvasir::txn {

class RangesLedger final : public Ledger {
 public:
  // The range a table is in.
  using Home = std::function<Range(TableId table)>;
  // This node's one proposer for a range.
  using Proposer = std::function<RangeProposer&(const Range&)>;
  // Told each time a read meets bytes that are not a range's or a row's: they
  // will not mend by being read again, and somebody must hear of it.
  using Damaged = std::function<void(const Range&, const std::string& why)>;

  struct Settings {
    // Each round of a read.
    std::chrono::milliseconds deadline{2000};
    // How often a read finishes the transactions it met and reads again.
    size_t rereads = 8;
  };

  RangesLedger(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Home home, Proposer proposer, CrossRangeCommitter& across,
               Damaged damaged);

  // Nothing to write is committed, at stamp zero.
  void commit(Store::Prepared writes, Committed done) override;
  // None when a range does not answer, holds damaged bytes, or has a row asked
  // for that a live transaction holds.
  void read(Keys keys, Read done) override;
  void read_table(TableId table, Read done) override;
  void read_table_held(TableId table, Read done) override;
  void draw(TableId table, const Store::Draw& draw, std::function<void(std::optional<Drawn>)> done) override;

 private:
  struct Reading;
  void fetch(const std::shared_ptr<Reading>& reading);
  void fetched(const std::shared_ptr<Reading>& reading);
  std::optional<Agreed> agreed(const Reading& reading) const;
  void answer(const std::shared_ptr<Reading>& reading, std::optional<Agreed> agreed);

  Registers& _registers;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Home _home;
  const Proposer _proposer;
  CrossRangeCommitter& _across;
  const Damaged _damaged;
};

}  // namespace kvasir::txn
