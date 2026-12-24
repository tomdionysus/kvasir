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
#include <memory>

#include "kvasir/txn/store.h"

// How a session's transaction commits (TODO/2026-12-24-storage-design.md, "The
// session's wait for a commit"). The port: the whole transaction is handed
// over, so that a client that leaves in the middle of its commit strands no
// locks; the node owns the port, and it outlives every session.
namespace kvasir::txn {

class Commits {
 public:
  // How it ended: committed, its rows visible and its locks gone; refused, none
  // of it having taken effect, its locks gone or going as soon as the rows it
  // wrote are read again; unknown, when it may or may not have taken effect and
  // its locks are held until that is settled; or too_many_ranges, refused
  // likewise and sure to be again, because it writes more ranges than one
  // commit can (CrossRangeCommitter::Answer says why, and until when).
  enum class Answer : uint8_t { committed, refused, unknown, too_many_ranges };
  using Done = std::function<void(Answer)>;

  virtual ~Commits() = default;

  // Commits `transaction`, which wrote something. `done` is posted to `executor`
  // once, never called inline, by this port's own deadline at the latest.
  // Thread safety: safe from any thread.
  virtual void commit(std::unique_ptr<Transaction> transaction, boost::asio::any_io_executor executor, Done done) = 0;
};

// Decides on the node's own Store, in memory. It stands until the adapter over
// the ranges does and goes with it: there is one commit path, not two.
class StoreCommits final : public Commits {
 public:
  explicit StoreCommits(Store& store) : _store(store) {}

  void commit(std::unique_ptr<Transaction> transaction, boost::asio::any_io_executor executor, Done done) override;

 private:
  Store& _store;
};

}  // namespace kvasir::txn
