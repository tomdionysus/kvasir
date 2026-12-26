//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/snapshot_reader.h"

#include <algorithm>
#include <boost/asio/post.hpp>
#include <set>
#include <span>
#include <utility>

#include "dannan/net/codec.h"

namespace kvasir::txn {

struct SnapshotReader::Reading {
  Range range;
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

  // Whether a row is asked for. The header is judged for itself, whatever is.
  bool wanted(const std::string& key) const { return key != header_key && key >= keys.first && (!keys.end || key < *keys.end); }
};

SnapshotReader::SnapshotReader(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Damaged damaged)
    : _registers(registers), _executor(std::move(executor)), _settings(std::move(settings)), _damaged(std::move(damaged)) {}

void SnapshotReader::read(Range range, Keys keys, uint64_t snapshot, Done done) {
  auto reading = std::make_shared<Reading>();
  reading->range = std::move(range);
  reading->keys = std::move(keys);
  reading->snapshot = snapshot;
  reading->done = std::move(done);
  fetch(reading);
}

void SnapshotReader::fetch(const std::shared_ptr<Reading>& reading) {
  const auto same = [](std::span<const std::optional<dannan::agree::Bytes>> current) {
    dannan::agree::Changed out;
    out.values.assign(current.begin(), current.end());
    out.repeatable = true;
    return out;
  };
  _registers.change(reading->range, same, reading->snapshot, _settings.deadline, [this, reading](Registers::Told told) {
    // Without the floor raised, a later commit could still land in the snapshot.
    if (!told.committed || told.floor < reading->snapshot) return answer(reading, std::nullopt);
    try {
      reading->state = told.value ? decode_range(*told.value) : RangeState{};
    } catch (const dannan::net::DecodeError& e) {
      _damaged(reading->range, e.what());
      return answer(reading, std::nullopt);
    }
    settle(reading);
  });
}

void SnapshotReader::settle(const std::shared_ptr<Reading>& reading) {
  std::map<dannan::agree::TxnId, RangeState::Intent> met;
  for (const auto& [key, row] : reading->state.rows) {
    if (!row.intent || (key != header_key && !reading->wanted(key)) || reading->within.contains(row.intent->id)) continue;
    if (reading->gone.contains(row.intent->id))
      reading->within[row.intent->id] = false;
    else
      met.emplace(row.intent->id, *row.intent);
  }
  reading->again = false;
  // One more than the asks, so that none of them ends it early.
  reading->asking = met.size() + 1;
  for (const auto& [id, intent] : met) {
    _registers.state(intent, reading->snapshot, _settings.deadline, [this, reading, id](std::optional<dannan::agree::TxnState> state, uint64_t commit_stamp) {
      if (!state) {
        reading->failed = true;
      } else if (*state == dannan::agree::TxnState::gone) {
        reading->gone.insert(id);
        reading->again = true;
      } else {
        reading->within[id] = *state == dannan::agree::TxnState::committed && commit_stamp <= reading->snapshot;
      }
      asked(reading);
    });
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
  const auto value_of = [&reading](const std::string& key) {
    auto seen = read_at(reading->state, key, reading->snapshot);
    return seen.intent && reading->within.at(seen.intent->id) ? std::move(seen.intent->value) : std::move(seen.value);
  };
  // Ended since, its rows at the snapshot are gone too.
  const auto header = reading->state.rows.find(header_key);
  const bool ended =
      header != reading->state.rows.end() && std::any_of(header->second.versions.begin(), header->second.versions.end(),
                                                         [&](const auto& version) { return version.stamp > reading->snapshot && !version.value; });
  if (ended || !value_of(header_key)) return answer(reading, Found{true, {}});
  Rows rows;
  for (const auto& [key, row] : reading->state.rows) {
    if (!reading->wanted(key)) continue;
    if (auto value = value_of(key)) rows.emplace(key, std::move(*value));
  }
  answer(reading, Found{false, std::move(rows)});
}

void SnapshotReader::answer(const std::shared_ptr<Reading>& reading, std::optional<Found> found) {
  boost::asio::post(_executor, [reading, found = std::move(found)] { reading->done(found); });
}

}  // namespace kvasir::txn
