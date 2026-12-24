//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "dannan/agree/agreement.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/ranges_ledger.h"

// Every range in a slot, as CrossRangeCommitter's `Ranges` is to tell it: the
// catalog's range is read strictly, each time, and the tables whose home is the
// slot are picked out of it. The catalog's own range is one of its slot's.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with, the committer's. It outlives every
// call it was given.
namespace kvasir::txn {

class SlotRanges {
 public:
  using Range = CrossRangeCommitter::Range;
  using Locate = CrossRangeCommitter::Locate;
  using Home = RangesLedger::Home;
  using Damaged = RangesLedger::Damaged;
  using Done = std::function<void(std::optional<std::vector<dannan::agree::Name>>)>;

  struct Settings {
    std::string space;
    // Where the catalog is.
    Range catalog;
    std::chrono::milliseconds deadline{2000};
  };

  SlotRanges(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Home home, Locate locate, Damaged damaged);

  // None when the catalog did not answer in time or is damaged: never a list
  // that may be short. `done` is posted once, never called inline.
  void in(dannan::agree::Slot slot, Done done);

 private:
  std::vector<dannan::agree::Name> found(dannan::agree::Slot slot, const RangeState& catalog) const;

  dannan::agree::Agreement& _agreement;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Home _home;
  const Locate _locate;
  const Damaged _damaged;
};

}  // namespace kvasir::txn
