//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/storage.h"

#include <string>
#include <utility>

namespace kvasir::server {

namespace {

txn::SlotRanges::Settings slot_settings() {
  txn::SlotRanges::Settings settings;
  settings.catalog = Storage::home(0);
  return settings;
}

}  // namespace

Storage::Range Storage::home(txn::TableId table) {
  const auto name = "t" + table.text();
  return {static_cast<dannan::agree::Slot>(table.low % dannan::agree::default_slots), dannan::agree::Name(name.begin(), name.end())};
}

Storage::Storage(Parts parts)
    : _parts(std::move(parts)),
      _slot_ranges(_parts.registers, _parts.executor, slot_settings(), home, [this](const Range& range, const std::string& why) { damaged(range, why); }),
      _across(_parts.registers, _parts.executor, {}, [this](dannan::agree::Slot slot, txn::SlotRanges::Done done) { _slot_ranges.in(slot, std::move(done)); }),
      _ledger(
          _parts.registers, _parts.executor, {}, home, [this](const Range& range) -> txn::RangeProposer& { return proposer(range); }, _across,
          [this](const Range& range, const std::string& why) { damaged(range, why); }),
      _catalog(_rows, _parts.new_id),
      _commits(_rows, _ledger, _parts.executor, {}, _parts.schedule),
      _tables(
          _rows, _ledger, [this](txn::TableId table, uint64_t marking, txn::Ledger::Agreed agreed) { return open_table(table, marking, std::move(agreed)); },
          _parts.executor, {}, _parts.schedule),
      _opening(_ledger, _rows, {}, _parts.schedule,
               {[this] { return _parts.events.waiting(); }, [this] { return _parts.events.lost(home(catalog::catalog_table).slot); },
                [this](const std::string& why) { _parts.log.warn("waiting for the cluster: " + why); }, [this] { return _parts.events.cut_off(); },
                [this](const std::string& why) { _parts.log.warn("cut off: the catalog is the one this node last held, and may be old: " + why); },
                [this](txn::ClusterEvents::Held held) { _parts.events.hold_seats(_parts.executor, std::move(held)); }}),
      _sweeper(_parts.registers, _across.resolver(), {}, _parts.schedule,
               [this](const std::string& why) { _parts.log.warn("what dead nodes left is not all finished yet: " + why); }) {}

void Storage::open(catalog::Opening::Done done) {
  // Before anything is read, so that no set is formed again unheard.
  _subscription = _parts.events.subscribe([this](const txn::ClusterEvents::Event& event) { hear(event); });
  if (_parts.events.others()) _rows.draw_values();
  _opening.open([this, done = std::move(done)](std::optional<std::string> refused) {
    if (!refused) _sweeper.start();
    done(std::move(refused));
  });
}

void Storage::stop() {
  _stopped = true;
  if (const auto cancel = std::exchange(_subscription, nullptr)) cancel();
  _opening.stop();
  _sweeper.stop();
  _tables.stop();
  _commits.stop();
  for (auto& [range, one] : _proposers) one.batches->stop();
}

void Storage::hear(const txn::ClusterEvents::Event& event) {
  using What = txn::ClusterEvents::Event::What;
  // Once so it stays so until this node is started again: its counters may lag what
  // the others drew, and only an opening reads them anew.
  if (_parts.events.others()) _rows.draw_values();
  if (event.what != What::standing)
    for (const auto table : _rows.tables())
      if (event.what != What::formed_again || home(table).slot == event.slot) _rows.forget_table(table);
  _opening.wake();
  _sweeper.soon();
}

txn::Opened Storage::open_table(txn::TableId table, uint64_t marking, txn::Ledger::Agreed agreed) {
  if (table == catalog::catalog_table) {
    auto opened = catalog::open_catalog(_rows, marking, std::move(agreed));
    if (opened.how == txn::Opened::How::damaged) _parts.log.error("the catalog is damaged: " + opened.why);
    return opened;
  }
  const bool opened = _rows.open_table(table, marking, std::move(agreed.rows), std::move(agreed.names), agreed.counters);
  return {opened ? txn::Opened::How::opened : txn::Opened::How::not_so_marked, {}};
}

txn::RangeProposer& Storage::proposer(const Range& range) {
  auto& one = _proposers[range];
  if (!one.batches) {
    txn::StampedCommitter::Settings settings;
    settings.range = range;
    one.committer = std::make_unique<txn::StampedCommitter>(_parts.registers, _parts.executor, settings, [this] { return _parts.clock.unix_ms(); });
    one.batches = std::make_unique<txn::RangeProposer>(*one.committer, _parts.executor, txn::RangeProposer::Settings{}, _parts.schedule);
    if (_stopped) one.batches->stop();
  }
  return *one.batches;
}

void Storage::damaged(const Range& range, const std::string& why) {
  _parts.log.error("range " + std::string(range.name.begin(), range.name.end()) + " in slot " + std::to_string(range.slot) + " is damaged: " + why);
}

}  // namespace kvasir::server
