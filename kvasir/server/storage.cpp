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
  settings.space = space;
  settings.catalog = Storage::home(0);
  return settings;
}

txn::CrossRangeCommitter::Settings across_settings() {
  txn::CrossRangeCommitter::Settings settings;
  settings.space = space;
  return settings;
}

txn::RangesLedger::Settings ledger_settings() {
  txn::RangesLedger::Settings settings;
  settings.space = space;
  return settings;
}

}  // namespace

Storage::Range Storage::home(uint64_t table) {
  const auto name = "t" + std::to_string(table);
  return {static_cast<dannan::agree::Slot>(table % dannan::agree::default_slots), dannan::agree::Name(name.begin(), name.end())};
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
      _slot_ranges(
          _agreement, _parts.executor, slot_settings(), home, [this](dannan::agree::Slot) { return served(); },
          [this](const Range& range, const std::string& why) { damaged(range, why); }),
      _across(
          _agreement, _parts.executor, across_settings(), [this](dannan::agree::Slot) { return served(); },
          [this](dannan::agree::Slot slot, txn::SlotRanges::Done done) { _slot_ranges.in(slot, std::move(done)); }, [this] { return _parts.clock.unix_ms(); }),
      _ledger(
          _agreement, _parts.executor, ledger_settings(), home, [this](const Range& range) -> txn::RangeProposer& { return proposer(range); }, _across,
          [this](dannan::agree::Slot) { return served(); }, [this](const Range& range, const std::string& why) { damaged(range, why); }),
      _commits(_rows, _ledger, _parts.executor, {}, _parts.schedule),
      _opening(_ledger, _rows, _catalog, {}, _parts.schedule) {
  _agreement.serve(space, space, _parts.acceptors);
}

void Storage::open(catalog::Opening::Done done) {
  if (!_parts.acceptors->ready())
    return boost::asio::post(_parts.executor, [done = std::move(done)] { done("the storage may not vote: it was lost, or was never made"); });
  _opening.open(std::move(done));
}

void Storage::stop() {
  _stopped = true;
  _opening.stop();
  _commits.stop();
  for (auto& [range, one] : _proposers) one.batches->stop();
}

txn::RangeProposer& Storage::proposer(const Range& range) {
  auto& one = _proposers[range];
  if (!one.batches) {
    txn::StampedCommitter::Settings settings;
    settings.space = space;
    settings.slot = range.slot;
    settings.name = range.name;
    settings.replicas = {_parts.self};
    settings.version = first_version;
    const auto unix_ms = [this] { return _parts.clock.unix_ms(); };
    one.committer = std::make_unique<txn::StampedCommitter>(_agreement, _parts.executor, settings, unix_ms, unix_ms);
    one.batches = std::make_unique<txn::RangeProposer>(*one.committer, _parts.executor, txn::RangeProposer::Settings{}, _parts.schedule);
    if (_stopped) one.batches->stop();
  }
  return *one.batches;
}

void Storage::damaged(const Range& range, const std::string& why) {
  _parts.log.error("range " + std::string(range.name.begin(), range.name.end()) + " in slot " + std::to_string(range.slot) + " is damaged: " + why);
}

}  // namespace kvasir::server
