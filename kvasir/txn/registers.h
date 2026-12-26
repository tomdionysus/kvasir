//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dannan/agree/agreement.h"
#include "kvasir/txn/range_commit.h"

// The agreed registers the ranges are kept in, as Kvasir asks for them: the port
// between the range classes and Dannan. A caller names a slot and a register and
// nothing else. Which nodes hold it, at which formation, and the hybrid clock a
// stamp comes from are behind the port.
//
// Every call has a deadline. `done` is told once, posted on the executor the
// registers were built with, never inline. Thread safety: none of its own; every
// call is made on that executor.
namespace kvasir::txn {

// A range: its register's name, and the slot it is in. A slot holds any number
// of them, since a cluster's slots are fixed and its tables are not.
struct Range {
  dannan::agree::Slot slot = 0;
  dannan::agree::Name name;
  friend auto operator<=>(const Range&, const Range&) = default;
};

class Registers {
 public:
  using Deadline = std::chrono::milliseconds;

  // How a change or a read ended. Neither committed nor unknown: it took no
  // effect, `why` saying why not.
  struct Told {
    bool committed = false;
    // It may or may not have taken effect.
    bool unknown = false;
    std::string why;
    // The register as it now is; none: never written.
    std::optional<dannan::agree::Bytes> value;
    // What the change answered.
    dannan::agree::Bytes result;
    // The register's slot commits nothing at or below this from now on; zero
    // when it was not asked for or a replica keeps none.
    uint64_t floor = 0;
  };
  using Done = std::function<void(Told)>;

  // Resolves what was laid in `slot` for a transaction, and calls `done` once,
  // with why not or with nothing: Dannan's Agreement::Resolver.
  using Resolver = std::function<void(dannan::agree::Slot slot, const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp,
                                      std::function<void(std::string why)> done)>;

  // What a sweep found and did.
  struct Swept {
    // Transactions finished whose owners had not.
    size_t finished = 0;
    // Left for another sweep, `why` giving the first one's reason; or why the
    // sweep ended early.
    size_t left = 0;
    std::string why{};
    // Every slot was gone through.
    bool whole = false;
  };

  // A transaction begun, whose intents its owner lays by change(); then ended
  // once, by commit() or abort(). One dropped without either expires.
  class Transaction {
   public:
    virtual ~Transaction() = default;
    virtual dannan::agree::TxnId id() const = 0;
    virtual dannan::agree::Slot record_slot() const = 0;
    // Committed above `after` and every reader's floor, then each of `slots`
    // resolved. Every intent has been laid by now.
    virtual void commit(std::vector<dannan::agree::Slot> slots, uint64_t after, Resolver resolver, Deadline deadline,
                        std::function<void(dannan::agree::TxnOutcome)> done) = 0;
    virtual void abort(std::vector<dannan::agree::Slot> slots, Resolver resolver) = 0;
  };

  virtual ~Registers() = default;

  // Whether `slot` is one these registers hold. A change over several asks of
  // each before it begins anything; a call on one not held is refused.
  virtual bool holds(dannan::agree::Slot slot) const = 0;

  // An id no node and no restart gives twice.
  virtual dannan::agree::OperationId operation_id() = 0;

  // One change of one register. With `raise`, the slot's stamp floor is raised to
  // at least that (zero: only told) by the same change.
  virtual void change(const Range& range, dannan::agree::Change change, std::optional<uint64_t> raise, Deadline deadline, Done done) = 0;
  // The same at a commit stamp the registers choose and hand the change.
  virtual void change_stamped(const Range& range, dannan::agree::StampedChange change, Deadline deadline, Done done) = 0;
  // A strict read: what a majority holds, or not committed.
  virtual void read(const Range& range, Deadline deadline, Done done) = 0;
  // What this node holds as decided, which may be old. No majority is asked, so it
  // answers on a node cut off.
  virtual void read_held(const Range& range, Deadline deadline, Done done) = 0;

  // Begins a transaction, its record in `slot`; none when it could not be
  // written, and then why not. Others may abort it `lifetime` stamp units on.
  virtual void begin(dannan::agree::Slot slot, uint64_t lifetime, Deadline deadline,
                     std::function<void(std::shared_ptr<Transaction>, std::string why)> done) = 0;
  // Where the transaction an intent names stands, and its commit stamp when it is
  // committed; no state when it could not be learnt. A pending one commits above
  // `snapshot` from then on.
  virtual void state(const RangeState::Intent& intent, uint64_t snapshot, Deadline deadline,
                     std::function<void(std::optional<dannan::agree::TxnState>, uint64_t commit_stamp)> done) = 0;
  // Finishes, as far as it may be, the transaction whose intent was met in
  // `slot`: where it stood, or no state when something was left to finish.
  // Pending is a live one, and nothing was done.
  virtual void finish(dannan::agree::Slot slot, const RangeState::Intent& met, Resolver resolver, Deadline deadline,
                      std::function<void(std::optional<dannan::agree::TxnState>)> done) = 0;
  // Finishes every transaction whose owner died, of the records this node holds:
  // one on every node finds them all. A live one's is left. Safe beside anything
  // else, and beside another node's.
  virtual void sweep(Resolver resolver, Deadline deadline, std::function<void(Swept)> done) = 0;
};

// Why nothing is asked of a slot this node knows no set for.
inline std::string why_unserved(dannan::agree::Slot slot) { return "nobody is known to serve slot " + std::to_string(slot); }

}  // namespace kvasir::txn
