//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "dannan/agree/caspaxos.h"
#include "dannan/contract/completion.h"

// What the cluster tells a node about the sets that hold its ranges, and the one
// thing a node asks of it for them.
//
// waiting(), cut_off(), others() and lost() answer what stands when an event is told, or later.
//
// Thread safety: from any thread. Nothing waits.
namespace kvasir::txn {

class ClusterEvents {
 public:
  virtual ~ClusterEvents() = default;

  struct Event {
    enum class What : uint8_t {
      // The set of `slot` was formed again.
      formed_again,
      // Any set may have been: the cluster was founded over, or events were missed.
      any_formed_again,
      // How this node stands is another: what waiting(), cut_off() or others() answers.
      standing,
    };
    What what = What::any_formed_again;
    dannan::agree::Slot slot = 0;
  };
  using Told = std::function<void(const Event&)>;

  // `told` is posted to the ranges' executor, before the first answer the new set
  // gives there: what it does before it returns is done before anything read
  // under the new set is seen. The subscription ends with the call of what is
  // returned; `told` is not called after that.
  virtual dannan::contract::Cancel subscribe(Told told) = 0;

  // Why the ranges cannot be used on this node yet, for a person: it is not
  // founded, or is joining, or has not been told of them. Nothing when they can.
  virtual std::optional<std::string> waiting() const = 0;

  // Why no majority is in this node's reach, for a person, or nothing when one is.
  // Nothing is decided here meanwhile, and nothing read strictly; what this node
  // holds may be read (Registers::read_held). Never so on a node of one.
  virtual std::optional<std::string> cut_off() const = 0;

  // Whether another node writes to the ranges, or may: one is a member with this one,
  // reached or not. Never so on a node of one.
  virtual bool others() const = 0;

  // What the set of `slot` was formed again without, ever, for a person; nothing
  // when it has lost nothing. So a range not found there may have been lost.
  virtual std::optional<std::string> lost(dannan::agree::Slot slot) const = 0;

  // `refused` says why, for a person, or nothing once the hold stands.
  using Held = std::function<void(std::optional<std::string> refused)>;
  // Places the standing hold: no set of Kvasir's that may lose something by it is
  // formed again without a member's own answer, whichever member is gone, until an
  // operator ends the hold for that one. Placed already, it is not placed twice.
  // `held` is posted to `executor`, within a deadline of the port's own.
  virtual void hold_seats(boost::asio::any_io_executor executor, Held held) = 0;
};

}  // namespace kvasir::txn
