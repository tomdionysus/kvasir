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
#include <memory>
#include <set>

#include "kvasir/txn/commits.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/store.h"

// The commit port over a ledger (TODO/2026-12-24-storage-design.md, "The ranges
// adapter"): what a transaction wrote is prepared in the store, decided by the
// ledger, and finished in the store. One that was refused, or whose outcome is
// not known, is settled: its rows and names are read from the ledger until they
// can be had, the store takes them for its own, and only then do its locks go.
// The client is not kept waiting for that.
//
// Thread safety: commit() is safe from any thread; everything else runs on the
// executor it is built with, the ledger's. It outlives the answers the ledger
// owes it and the waits it scheduled.
namespace kvasir::txn {

class LedgerCommits final : public Commits {
 public:
  // A wait the caller's clock runs: the simulator's schedule, or a timer.
  using Schedule = std::function<void(std::chrono::milliseconds, std::function<void()>)>;

  struct Settings {
    // A client is answered by then, unknown if nothing else is known.
    std::chrono::milliseconds deadline{10'000};
    // How long after a read that could not be had it is asked for again.
    std::chrono::milliseconds retry{500};
  };

  LedgerCommits(Store& store, Ledger& ledger, boost::asio::any_io_executor executor, Settings settings, Schedule schedule);

  void commit(std::unique_ptr<Transaction> transaction, boost::asio::any_io_executor executor, Done done) override;

  // Before the ledger goes: every client still waiting is answered unknown, a
  // commit not yet sent is refused, and nothing more is read. What was not
  // settled keeps its locks, and goes with the store.
  void stop();

  // Commits that hold their locks still, answered or not.
  size_t unsettled() const noexcept { return _open.size(); }

 private:
  struct Commit;
  void send(const std::shared_ptr<Commit>& commit);
  void decided(const std::shared_ptr<Commit>& commit, Ledger::Answer answer, uint64_t stamp);
  void settle(const std::shared_ptr<Commit>& commit);
  void read(const std::shared_ptr<Commit>& commit, std::optional<Ledger::Agreed> agreed);
  // Tells the client, unless it has been told.
  static void tell(const std::shared_ptr<Commit>& commit, Answer answer);

  Store& _store;
  Ledger& _ledger;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Schedule _schedule;
  std::set<std::shared_ptr<Commit>> _open;
  bool _stopped = false;
};

}  // namespace kvasir::txn
