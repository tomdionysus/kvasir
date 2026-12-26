//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/storage.h"

#include <boost/asio/post.hpp>
#include <utility>

namespace kvasir::server {

namespace {

using dannan::agree::Agreement;

inline constexpr const char* space = "kvasir";
inline constexpr uint64_t first_version = 0;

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
      _replicas(dannan::agree::ReplicaSet::of({_parts.self}, first_version)),
      _agreement(
          _parts.executor, _parts.self, _parts.epoch, Agreement::Table{dannan::agree::default_slots, _replicas},
          // There is no other node to call.
          [executor = _parts.executor](const dannan::identity::NodeId&, dannan::net::MessageType, dannan::net::Bytes, std::chrono::milliseconds,
                                       std::chrono::milliseconds, dannan::net::Progress,
                                       std::function<void(std::optional<dannan::net::Bytes>, dannan::agree::Unanswered)> done) {
            boost::asio::post(executor, [done = std::move(done)] { done(std::nullopt, {}); });
          },
          [self = _parts.self](const dannan::identity::NodeId& node, const std::string&) { return node == self; }, &_parts.time, _parts.schedule,
          [this](const std::string& key, std::optional<dannan::net::Bytes> value) {
            if (value)
              _adverts[key] = std::move(*value);
            else
              _adverts.erase(key);
          },
          [this](const std::string& key) {
            std::vector<std::pair<dannan::identity::NodeId, dannan::net::Bytes>> told;
            if (const auto found = _adverts.find(key); found != _adverts.end()) told.emplace_back(_parts.self, found->second);
            return told;
          }),
      _registers(
          _agreement, _parts.executor, space, [this](dannan::agree::Slot) { return _replicas; }, [this] { return _parts.clock.unix_ms(); }),
      _slot_ranges(_registers, _parts.executor, slot_settings(), home, [this](const Range& range, const std::string& why) { damaged(range, why); }),
      _across(_registers, _parts.executor, {}, [this](dannan::agree::Slot slot, txn::SlotRanges::Done done) { _slot_ranges.in(slot, std::move(done)); }),
      _ledger(
          _registers, _parts.executor, {}, home, [this](const Range& range) -> txn::RangeProposer& { return proposer(range); }, _across,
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
                [this](txn::ClusterEvents::Held held) { _parts.events.hold_seats(_parts.executor, std::move(held)); }}) {
  _agreement.serve(space, space, _parts.acceptors);
}

void Storage::open(catalog::Opening::Done done) {
  if (!_parts.acceptors->ready())
    return boost::asio::post(_parts.executor, [done = std::move(done)] { done("the storage may not vote: it was lost, or was never made"); });
  // Before anything is read, so that no set is formed again unheard.
  _subscription = _parts.events.subscribe([this](const txn::ClusterEvents::Event& event) { hear(event); });
  _opening.open(std::move(done));
}

void Storage::stop() {
  _stopped = true;
  if (const auto cancel = std::exchange(_subscription, nullptr)) cancel();
  _opening.stop();
  _tables.stop();
  _commits.stop();
  for (auto& [range, one] : _proposers) one.batches->stop();
}

void Storage::hear(const txn::ClusterEvents::Event& event) {
  using What = txn::ClusterEvents::Event::What;
  if (event.what != What::standing)
    for (const auto table : _rows.tables())
      if (event.what != What::formed_again || home(table).slot == event.slot) _rows.forget_table(table);
  _opening.wake();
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
    one.committer = std::make_unique<txn::StampedCommitter>(_registers, _parts.executor, settings, [this] { return _parts.clock.unix_ms(); });
    one.batches = std::make_unique<txn::RangeProposer>(*one.committer, _parts.executor, txn::RangeProposer::Settings{}, _parts.schedule);
    if (_stopped) one.batches->stop();
  }
  return *one.batches;
}

void Storage::damaged(const Range& range, const std::string& why) {
  _parts.log.error("range " + std::string(range.name.begin(), range.name.end()) + " in slot " + std::to_string(range.slot) + " is damaged: " + why);
}

}  // namespace kvasir::server
