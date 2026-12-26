//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <functional>
#include <optional>
#include <string>

#include "dannan/agree/caspaxos.h"
#include "dannan/contract/completion.h"

// What the cluster tells a node about the sets that hold its ranges.
//
// waiting() and lost() answer what stands when an event is told, or later.
//
// Thread safety: from any thread. Nothing waits.
namespace kvasir::txn {

class ClusterEvents {
 public:
  virtual ~ClusterEvents() = default;

  // The slot whose set was formed again, or nothing when any of them may have
  // been: the cluster was founded over, or events were missed. Nothing also when
  // what waiting() answers has changed.
  using Told = std::function<void(std::optional<dannan::agree::Slot>)>;

  // `told` is posted to the ranges' executor, before the first answer the new set
  // gives there: what it does before it returns is done before anything read
  // under the new set is seen. The subscription ends with the call of what is
  // returned; `told` is not called after that.
  virtual dannan::contract::Cancel subscribe(Told told) = 0;

  // Why the ranges cannot be used on this node yet, for a person: it is not
  // founded, or is joining, or has not been told of them. Nothing when they can.
  virtual std::optional<std::string> waiting() const = 0;

  // What the set of `slot` was formed again without, ever, for a person; nothing
  // when it has lost nothing. So a range not found there may have been lost.
  virtual std::optional<std::string> lost(dannan::agree::Slot slot) const = 0;
};

}  // namespace kvasir::txn
