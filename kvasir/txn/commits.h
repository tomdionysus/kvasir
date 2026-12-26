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
#include <string>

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
  // wrote are read again; table_gone, refused likewise, because a table it wrote
  // or locked rows of was dropped here since; unknown, when it may or may not have taken effect and
  // its locks are held until that is settled; unavailable, none of it having
  // taken effect and its locks gone, because the cluster could not take it and
  // not because another came first; or too_many_ranges, the same but sure to be again, because it writes more ranges than one
  // commit can (CrossRangeCommitter::Answer says why, and until when).
  enum class Answer : uint8_t { committed, refused, table_gone, unknown, unavailable, too_many_ranges };
  // `why` says, for a person, why an unavailable one was not taken; empty where
  // nobody said.
  using Done = std::function<void(Answer, std::string why)>;

  virtual ~Commits() = default;

  // Commits `transaction`, which wrote something. `done` is posted to `executor`
  // once, never called inline, by this port's own deadline at the latest.
  // Thread safety: safe from any thread.
  virtual void commit(std::unique_ptr<Transaction> transaction, boost::asio::any_io_executor executor, Done done) = 0;
};

}  // namespace kvasir::txn
