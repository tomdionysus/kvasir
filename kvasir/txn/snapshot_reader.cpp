//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/snapshot_reader.h"

#include <boost/asio/post.hpp>
#include <set>
#include <span>
#include <utility>

#include "dannan/agree/transaction.h"
#include "dannan/net/codec.h"

namespace kvasir::txn {

struct SnapshotReader::Reading {
  Range range;
  dannan::agree::ReplicaSet set;
  Keys keys;
  uint64_t snapshot = 0;
  Done done;
  size_t rereads = 0;
  RangeState state;
  // What is known of each transaction met: whether its write is in the snapshot.
  std::map<dannan::agree::TxnId, bool> within;
  // Those found without a record once: an intent of theirs still there when the
  // range is read again was never decided committed.
  std::set<dannan::agree::TxnId> gone;
  size_t asking = 0;
  bool again = false;
  bool failed = false;

  bool wanted(const std::string& key) const { return key >= keys.first && (!keys.end || key < *keys.end); }
};

SnapshotReader::SnapshotReader(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Locate locate, Damaged damaged)
    : _agreement(agreement),
      _executor(std::move(executor)),
      _settings(std::move(settings)),
      _locate(std::move(locate)),
      _damaged(std::move(damaged)) {}

void SnapshotReader::read(Range range, Keys keys, uint64_t snapshot, Done done) {
  auto reading = std::make_shared<Reading>();
  reading->range = std::move(range);
  reading->keys = std::move(keys);
  reading->snapshot = snapshot;
  reading->done = std::move(done);
  auto set = _locate(reading->range.slot);
  if (!set) return answer(reading, std::nullopt);
  reading->set = std::move(*set);
  fetch(reading);
}

void SnapshotReader::fetch(const std::shared_ptr<Reading>& reading) {
  const auto same = [](std::span<const std::optional<dannan::agree::Bytes>> current) {
    dannan::agree::Changed out;
    out.values.assign(current.begin(), current.end());
    out.repeatable = true;
    return out;
  };
  _agreement.change(
      _settings.space, reading->range.slot, {reading->range.name}, reading->set.nodes, reading->set.version, same, {}, _settings.deadline, _executor,
      [this, reading](dannan::agree::Outcome outcome) {
        // Without the floor raised, a later commit could still land in the snapshot.
        if (!outcome.committed || outcome.stamp_floor.value_or(0) < reading->snapshot) return answer(reading, std::nullopt);
        try {
          reading->state = outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]);
        } catch (const dannan::net::DecodeError& e) {
          _damaged(reading->range, e.what());
          return answer(reading, std::nullopt);
        }
        settle(reading);
      },
      reading->snapshot);
}

void SnapshotReader::settle(const std::shared_ptr<Reading>& reading) {
  std::map<dannan::agree::TxnId, RangeState::Intent> met;
  for (const auto& [key, row] : reading->state.rows) {
    if (!row.intent || !reading->wanted(key) || reading->within.contains(row.intent->id)) continue;
    if (reading->gone.contains(row.intent->id))
      reading->within[row.intent->id] = false;
    else
      met.emplace(row.intent->id, *row.intent);
  }
  reading->again = false;
  // One more than the asks, so that none of them ends it early.
  reading->asking = met.size() + 1;
  for (const auto& [id, intent] : met) {
    const auto record = _locate(intent.record_slot);
    if (!record) {
      reading->failed = true;
      asked(reading);
      continue;
    }
    _agreement.txn_state(
        _settings.space, dannan::agree::Intent{id, intent.record_slot, std::nullopt}, record->nodes, record->version, _settings.deadline, _executor,
        [this, reading, id](std::optional<dannan::agree::TxnState> state, dannan::agree::TxnRecord told, dannan::agree::Outcome) {
          if (!state) {
            reading->failed = true;
          } else if (*state == dannan::agree::TxnState::gone) {
            reading->gone.insert(id);
            reading->again = true;
          } else {
            reading->within[id] = *state == dannan::agree::TxnState::committed && told.commit_stamp <= reading->snapshot;
          }
          asked(reading);
        },
        reading->snapshot);
  }
  asked(reading);
}

void SnapshotReader::asked(const std::shared_ptr<Reading>& reading) {
  if (--reading->asking > 0) return;
  if (reading->failed) return answer(reading, std::nullopt);
  if (reading->again) {
    if (reading->rereads++ == _settings.rereads) return answer(reading, std::nullopt);
    return fetch(reading);
  }
  Rows rows;
  for (const auto& [key, row] : reading->state.rows) {
    if (!reading->wanted(key)) continue;
    auto seen = read_at(reading->state, key, reading->snapshot);
    auto& value = seen.intent && reading->within.at(seen.intent->id) ? seen.intent->value : seen.value;
    if (value) rows.emplace(key, std::move(*value));
  }
  answer(reading, std::move(rows));
}

void SnapshotReader::answer(const std::shared_ptr<Reading>& reading, std::optional<Rows> rows) {
  boost::asio::post(_executor, [reading, rows = std::move(rows)] { reading->done(rows); });
}

}  // namespace kvasir::txn
