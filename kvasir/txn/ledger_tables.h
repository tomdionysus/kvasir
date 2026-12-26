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
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "dannan/contract/completion.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/store.h"
#include "kvasir/txn/tables.h"

// Tables read from the ledger into the store when they are first needed, and more of
// a table's values drawn when the store wants them. What does not answer is asked for
// again for as long as anybody waits for it.
//
// Thread safety: read() from any thread; the rest on `executor`, the ledger's,
// which runs one thing at a time. It outlives the reads still out, or is stopped.
namespace kvasir::txn {

// What became of a table that was read.
struct Opened {
  // not_so_marked: it does not stand under the marking it was asked for, so what was
  // read says nothing of it. damaged: what was read is not what a table holds.
  enum class How : uint8_t { opened, not_so_marked, damaged };
  How how = How::opened;
  // What is damaged, for a person.
  std::string why;
};
// Opens the store's table on what was read of it, asked for under `marking`. Nothing
// of it is served before that, nor when it is not opened.
using OpenTable = std::function<Opened(TableId table, uint64_t marking, Ledger::Agreed agreed)>;

class LedgerTables final : public Tables {
 public:
  struct Settings {
    // Tables read, or drawn from, at the same time; more wait their turn.
    size_t at_once = 16;
    // How long whoever asks is kept.
    std::chrono::milliseconds deadline{30'000};
    // Before a table that did not answer is asked for again: its range may hold
    // a transaction that is still being decided.
    std::chrono::milliseconds pause{1000};
  };

  // `open` is called on `executor`, with a table that is there.
  LedgerTables(Store& store, Ledger& ledger, OpenTable open, boost::asio::any_io_executor executor, Settings settings, dannan::contract::Schedule schedule);

  void read(TableId table, boost::asio::any_io_executor executor, Done done) override;

  // Before the ledger goes: all who wait are told it is unavailable, as is whoever
  // asks later; nothing more is read, and no wait is left on the clock.
  void stop();

 private:
  struct Asker {
    // Let go once told: its io context may go before this one's.
    boost::asio::any_io_executor executor;
    Done done;
    dannan::contract::Cancel deadline;
  };
  struct Reading {
    std::map<uint64_t, Asker> askers;
    // Asked of the ledger and not answered.
    bool out = false;
    // In `_turn`.
    bool queued = false;
    // Set while it waits to be asked for again.
    dannan::contract::Cancel pause;
  };
  void ask(TableId table, boost::asio::any_io_executor executor, Done done);
  void want(TableId table);
  void more();
  void took(TableId table, uint64_t marking, std::optional<Ledger::Agreed> agreed);
  void drew(TableId table, const Store::Draw& draw, std::optional<Ledger::Drawn> drawn);
  // Asked for again after a pause, if anybody still waits.
  void again(TableId table);
  void finish(TableId table, Answer answer, const std::string& why = {});
  void expire(TableId table, uint64_t asker);
  static void tell(Asker asker, Answer answer, const std::string& why);

  Store& _store;
  Ledger& _ledger;
  const OpenTable _open;
  const boost::asio::any_io_executor _executor;
  const Settings _settings;
  const dannan::contract::Schedule _schedule;
  std::map<TableId, Reading> _readings;
  std::deque<TableId> _turn;
  size_t _out = 0;
  uint64_t _next_asker = 0;
  bool _stopped = false;
};

}  // namespace kvasir::txn
