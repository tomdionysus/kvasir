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
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/registers.h"

// Reads ranges as they stood at one commit stamp, the snapshot
// (TODO/2026-12-23-cross-range-notes.md, "Meeting an intent"). Each range read
// has its stamp floor raised to the snapshot by the read itself, an identity
// change of the range's own register, so nothing commits there at or below it
// afterwards: every range read at one snapshot, whenever and from whichever
// node, is of one moment. It waits for no writer: a row a pending transaction
// holds is read as it was, that transaction's record being raised above the
// snapshot in the asking.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with (Dannan's agreement posts there).
// It outlives every read it was given.
namespace kvasir::txn {

class SnapshotReader {
 public:
  // Told each time a read meets bytes that are not a range's: they will not
  // mend by being read again, and somebody must hear of it.
  using Damaged = std::function<void(const Range&, const std::string& why)>;

  struct Settings {
    // Each step's deadline.
    std::chrono::milliseconds deadline{2000};
    // How many times a range is read again because a transaction met in it was
    // cleared between the read and the asking.
    size_t rereads = 8;
  };

  // The rows asked for: from `first` up to `end`, which is not among them
  // (none: to the range's last).
  struct Keys {
    std::string first;
    std::optional<std::string> end;
  };
  using Rows = std::map<std::string, std::string>;
  // The rows that existed at the snapshot, by key. Absent, the range was not there
  // at it, or has been ended since and its rows are gone: no row can be told, which
  // is never the same as there being none.
  struct Found {
    bool absent = false;
    Rows rows;
    friend bool operator==(const Found&, const Found&) = default;
  };
  // None when the range could not be read at the snapshot (a majority or a record did not answer in time, a
  // replica's store keeps no stamp floor, or its bytes are damaged), never a
  // guess.
  using Done = std::function<void(std::optional<Found>)>;

  SnapshotReader(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Damaged damaged);

  // The rows `keys` of `range` at `snapshot`, a stamp of the hybrid
  // clock no older than the horizon the range was trimmed to. `done` is posted
  // once, never called inline.
  void read(Range range, Keys keys, uint64_t snapshot, Done done);

 private:
  struct Reading;
  void fetch(const std::shared_ptr<Reading>& reading);
  void settle(const std::shared_ptr<Reading>& reading);
  void asked(const std::shared_ptr<Reading>& reading);
  void answer(const std::shared_ptr<Reading>& reading, std::optional<Found> found);

  Registers& _registers;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Damaged _damaged;
};

}  // namespace kvasir::txn
