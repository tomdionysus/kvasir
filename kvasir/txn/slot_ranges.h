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

#include "kvasir/txn/ranges_ledger.h"
#include "kvasir/txn/registers.h"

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
  using Home = RangesLedger::Home;
  using Damaged = RangesLedger::Damaged;
  using Done = std::function<void(std::optional<std::vector<dannan::agree::Name>>)>;

  struct Settings {
    // Where the catalog is.
    Range catalog;
    std::chrono::milliseconds deadline{2000};
  };

  SlotRanges(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Home home, Damaged damaged);

  // None when the catalog did not answer in time or is damaged: never a list
  // that may be short. `done` is posted once, never called inline.
  void in(dannan::agree::Slot slot, Done done);

 private:
  std::vector<dannan::agree::Name> found(dannan::agree::Slot slot, const RangeState& catalog) const;

  Registers& _registers;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Home _home;
  const Damaged _damaged;
};

}  // namespace kvasir::txn
