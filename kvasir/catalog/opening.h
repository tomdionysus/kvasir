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
#include <optional>
#include <string>

#include "dannan/contract/completion.h"
#include "kvasir/catalog/catalog.h"
#include "kvasir/txn/ledger.h"
#include "kvasir/txn/ledger_tables.h"
#include "kvasir/txn/store.h"

// A node's store opened from the ranges before it serves anyone
// (TODO/2026-12-24-storage-design.md, "Opening"): the catalog is read, and every
// table it defines is marked unread, to be read when a statement first needs its
// rows (txn::Tables). So a start costs the same however much the tables hold, and
// a table that is lost or not to be had stops nobody but those who ask for it.
// Without its catalog a node serves nothing, and says why. Where there is no
// catalog yet it is made, by whichever node comes first, once every member's seats
// are held; but not where it may have been lost, or its tables would be taken for
// never made. While the cluster is not
// there for this node yet it waits, however long. A node cut off, which can read
// nothing strictly, opens on the catalog as it holds it, so that people can sign
// in: what it says may be old, and nothing is decided on it, since a commit is
// checked against the ranges themselves.
//
// Thread safety: none of its own. Its calls and completions run on the ledger's
// one executor. It outlives the opening it was asked for,
// or is stopped, and then the reads still out.
namespace kvasir::catalog {

// Opens the catalog on what was read of it, asked for under `marking`: at a start,
// and when its set was formed again under a node that runs. Every table it defines
// that the store does not hold is marked unread first, so that none is taken for an
// empty one; those held that it no longer defines are dropped, but only once it is
// open. A damaged one changes nothing, and stays unread.
// Runs on the ledger's executor, as the commits' ends do.
txn::Opened open_catalog(txn::Store& store, uint64_t marking, txn::Ledger::Agreed agreed);

class Opening {
 public:
  struct Settings {
    // How often the catalog is asked for, and the time between: its range may not
    // answer yet, or hold a transaction that is still being decided.
    size_t tries = 30;
    std::chrono::milliseconds pause{1000};
  };
  // What the cluster says of the catalog's range (txn::ClusterEvents), asked on the
  // ledger's executor.
  struct Cluster {
    // Why it cannot be used here yet, or nothing.
    std::function<std::optional<std::string>()> waiting;
    // What its set has lost, or nothing.
    std::function<std::optional<std::string>()> lost;
    // Told why the opening waits, once for each reason in turn.
    std::function<void(const std::string& why)> waits;
    // Why this node reaches no majority, or nothing.
    std::function<std::optional<std::string>()> cut_off;
    // Told, with why, that the catalog opened is the one held here.
    std::function<void(const std::string& why)> old;
    // Has every member's seats held (txn::ClusterEvents::hold_seats); never told inline.
    std::function<void(std::function<void(std::optional<std::string> refused)> held)> hold;
  };
  // Nothing when the store is open, otherwise why it is not; the catalog then
  // stays marked unread, and is never taken for an empty one.
  using Done = std::function<void(std::optional<std::string> refused)>;

  Opening(txn::Ledger& ledger, txn::Store& store, Settings settings, dannan::contract::Schedule schedule, Cluster cluster);

  // Once. `done` is told once, never inline, with nothing still being read;
  // after stop(), never.
  void open(Done done);

  // The cluster has told something: an opening that waits for it asks again, and
  // the catalog a node cut off opened on is forgotten once it is cut off no more,
  // to be read again when it is next needed. On the ledger's executor.
  void wake();

  // Before the ledger goes: nothing more is read, and no pause is left on the
  // clock. Whoever stops it is going, and waits for no answer.
  void stop();

 private:
  void read(size_t tried);
  // The catalog as this node holds it, which uses no try.
  void read_held(size_t tried);
  // The catalog is open, or damaged, or was forgotten while it was read: then it is
  // asked for again. Whether it is open.
  bool opened(size_t tried, uint64_t marking, txn::Ledger::Agreed agreed);
  // Whether the cluster is not there yet: the same try is then made again when the
  // opening is woken.
  bool wait(size_t tried);
  void wait_for(size_t tried, std::string why);
  // Once for each reason in turn.
  void tell(std::string why);
  // After a pause, or at once when `now`.
  void again(size_t tried, bool now);
  // The seats held first: with no catalog there is no table yet, so whatever stops
  // this between the two, no table is ever without the hold having been placed. Two
  // nodes that do it at once may place two, which costs an operator a second ending.
  void hold(size_t tried);
  void make_catalog(size_t tried);
  void finish(std::optional<std::string> refused);

  txn::Ledger& _ledger;
  txn::Store& _store;
  const Settings _settings;
  const dannan::contract::Schedule _schedule;
  const Cluster _cluster;
  Done _done;
  // Set while the catalog waits to be asked for again.
  dannan::contract::Cancel _pause;
  // The try to be made when it is woken, while it waits for the cluster.
  std::optional<size_t> _waiting;
  // The reason last told.
  std::optional<std::string> _waits_for;
  // The catalog opened is the one held here, and not yet forgotten.
  bool _old = false;
  bool _stopped = false;
};

}  // namespace kvasir::catalog
