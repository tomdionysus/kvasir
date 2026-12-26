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
#include <string>

#include "kvasir/txn/table_id.h"

// How what a statement needs of a table and this node lacks is had: its rows, not
// read yet (Store::mark_unread), or more of its values (Store::wanted). The port: the
// node owns it, and it outlives every session.
namespace kvasir::txn {

class Tables {
 public:
  // read: the store holds what it lacked, or the table is gone, and the statement
  // that met it may run again. lost: it is defined and its rows are nowhere; it is
  // never taken for an empty one. unavailable: it could not be read in time.
  enum class Answer : uint8_t { read, lost, unavailable };
  // `why` says, for a person, why an unavailable one could not be read.
  using Done = std::function<void(Answer, const std::string& why)>;

  virtual ~Tables() = default;

  // Reads `table`, or draws the values it wants. Those who ask for one table at once
  // share one read, or one draw, which may leave one of them short again. `done` is
  // posted to `executor` once, never called inline, by this port's own deadline
  // at the latest.
  // Thread safety: safe from any thread.
  virtual void read(TableId table, boost::asio::any_io_executor executor, Done done) = 0;
};

}  // namespace kvasir::txn
