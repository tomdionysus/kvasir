//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "dannan/contract/completion.h"
#include "dannan/contract/time_source.h"
#include "dannan/status/log.h"
#include "kvasir/catalog/catalog.h"
#include "kvasir/catalog/opening.h"
#include "kvasir/txn/cluster_events.h"
#include "kvasir/txn/cross_range_committer.h"
#include "kvasir/txn/ledger_commits.h"
#include "kvasir/txn/ledger_tables.h"
#include "kvasir/txn/range_committer.h"
#include "kvasir/txn/range_proposer.h"
#include "kvasir/txn/ranges_ledger.h"
#include "kvasir/txn/registers.h"
#include "kvasir/txn/slot_ranges.h"
#include "kvasir/txn/store.h"
#include "kvasir/txn/sweeper.h"

// What a node keeps its tables in, put together
// (TODO/2026-12-24-storage-design.md, "Opening"): the ranges, over the registers it
// is given, the soft copy of them that statements read, and the port commits go
// through. Which nodes hold a register, and how many there are, it never asks. A
// part of the composition root: the node and the tests of crashes build this same
// one.
//
// Thread safety: rows(), catalog(), commits() and tables() are as safe as what they give;
// everything else runs on `executor`, which runs one thing at a time.
namespace kvasir::server {

class Storage {
 public:
  using Range = txn::Range;

  // All of it outlives this.
  struct Parts {
    // What the ranges are kept in, told on `executor`.
    txn::Registers& registers;
    boost::asio::any_io_executor executor;
    const dannan::contract::WallClock& clock;
    // Whose tasks run on `executor`.
    dannan::contract::Schedule schedule;
    // What was read of a set formed again is forgotten, and read again when it is
    // next needed.
    txn::ClusterEvents& events;
    // Gives each table and database made its identity.
    txn::NewId new_id;
    dannan::status::ScopedLogger log;
  };

  explicit Storage(Parts parts);
  // Once `executor` runs nothing more.
  ~Storage() = default;
  Storage(const Storage&) = delete;
  Storage& operator=(const Storage&) = delete;

  // Reads the catalog from its range, once, before anybody is served; a table's
  // rows are read when a statement first needs them (tables()). `done` is told
  // once, never inline: nothing, or why the node may not serve.
  void open(catalog::Opening::Done done);

  // Every client still waiting for its commit or a table is answered, nothing more is sent,
  // and an opening under way tells nobody. No wait of this is left on the clock.
  void stop();

  txn::Store& rows() noexcept { return _rows; }
  catalog::Catalog& catalog() noexcept { return _catalog; }
  txn::LedgerCommits& commits() noexcept { return _commits; }
  txn::LedgerTables& tables() noexcept { return _tables; }

  // The range table `table` is in; the catalog is table 0.
  static Range home(txn::TableId table);

 private:
  struct Proposer {
    std::unique_ptr<txn::StampedCommitter> committer;
    std::unique_ptr<txn::RangeProposer> batches;
  };
  txn::RangeProposer& proposer(const Range& range);
  void damaged(const Range& range, const std::string& why);
  // Forgets every table of a set formed again, the catalog's own among them, and
  // brings the next sweep forward.
  void hear(const txn::ClusterEvents::Event& event);
  txn::Opened open_table(txn::TableId table, uint64_t marking, txn::Ledger::Agreed agreed);

  const Parts _parts;
  txn::SlotRanges _slot_ranges;
  txn::CrossRangeCommitter _across;
  std::map<Range, Proposer> _proposers;
  txn::RangesLedger _ledger;
  txn::Store _rows;
  catalog::Catalog _catalog;
  txn::LedgerCommits _commits;
  txn::LedgerTables _tables;
  catalog::Opening _opening;
  // From the opening on.
  txn::Sweeper _sweeper;
  // Of the cluster's events, from open() to stop().
  dannan::contract::Cancel _subscription;
  bool _stopped = false;
};

}  // namespace kvasir::server
