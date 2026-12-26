//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <functional>
#include <optional>

#include "dannan/agree/caspaxos.h"
#include "dannan/contract/completion.h"

// What the cluster tells a node about the sets that hold its ranges.
//
// Thread safety: from any thread. Nothing waits.
namespace kvasir::txn {

class ClusterEvents {
 public:
  virtual ~ClusterEvents() = default;

  // The slot whose set was formed again, or nothing when any of them may have
  // been: the cluster was founded over, or events were missed.
  using Told = std::function<void(std::optional<dannan::agree::Slot>)>;

  // `told` is posted to the ranges' executor, before the first answer the new set
  // gives there: what it does before it returns is done before anything read
  // under the new set is seen. The subscription ends with the call of what is
  // returned; `told` is not called after that.
  virtual dannan::contract::Cancel subscribe(Told told) = 0;
};

}  // namespace kvasir::txn
