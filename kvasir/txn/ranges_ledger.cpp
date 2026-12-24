//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/ranges_ledger.h"

#include <boost/asio/post.hpp>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "dannan/net/codec.h"
#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/row_codec.h"

namespace kvasir::txn {

namespace {

Ledger::Answer answer_of(RangeProposer::Answer answer) {
  switch (answer) {
    case RangeProposer::Answer::committed:
      return Ledger::Answer::committed;
    case RangeProposer::Answer::refused:
      return Ledger::Answer::refused;
    case RangeProposer::Answer::unknown:
      break;
  }
  return Ledger::Answer::unknown;
}

Ledger::Answer answer_of(CrossRangeCommitter::Answer answer) {
  switch (answer) {
    case CrossRangeCommitter::Answer::committed:
      return Ledger::Answer::committed;
    case CrossRangeCommitter::Answer::refused:
      return Ledger::Answer::refused;
    case CrossRangeCommitter::Answer::too_many_ranges:
      return Ledger::Answer::too_many_ranges;
    case CrossRangeCommitter::Answer::unknown:
      break;
  }
  return Ledger::Answer::unknown;
}

}  // namespace

struct RangesLedger::Reading {
  // What is asked of one range, by table and key or name, and the range as read.
  struct Asked {
    std::vector<std::pair<uint64_t, std::string>> rows;
    std::vector<std::pair<uint64_t, std::string>> names;
    // This table whole: `rows` and `names` are then what the range is read to hold.
    std::optional<uint64_t> table;
    RangeState state;

    void ask_all_it_holds() {
      rows.clear();
      names.clear();
      for (const auto& [key, row] : state.rows) {
        if (key.starts_with(row_key(""))) rows.emplace_back(*table, key.substr(row_key("").size()));
        if (key.starts_with(name_key(""))) names.emplace_back(*table, key.substr(name_key("").size()));
      }
    }
  };
  std::map<Range, Asked> ranges;
  Read done;
  size_t rereads = 0;
  size_t asking = 0;
  bool failed = false;
};

RangesLedger::RangesLedger(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Home home, Proposer proposer,
                           CrossRangeCommitter& across, Locate locate, Damaged damaged)
    : _agreement(agreement),
      _executor(std::move(executor)),
      _settings(std::move(settings)),
      _home(std::move(home)),
      _proposer(std::move(proposer)),
      _across(across),
      _locate(std::move(locate)),
      _damaged(std::move(damaged)) {}

void RangesLedger::commit(Store::Prepared writes, Committed done) {
  std::map<Range, std::vector<RowWrite>> ranges;
  for (auto& row : writes.rows) {
    std::optional<std::string> value;
    if (row.row) value = encode_row({std::move(*row.row), std::move(row.unique)});
    ranges[_home(row.table)].push_back({row_key(row.key), row.expected, std::move(value)});
  }
  for (auto& name : writes.names) ranges[_home(name.table)].push_back({name_key(name.name), name.expected, std::move(name.key)});
  for (const auto& counters : writes.counters) {
    auto& range = ranges[_home(counters.table)];
    if (counters.next_auto > 0) range.push_back({auto_counter, 0, std::nullopt, counters.next_auto});
    if (counters.next_row_id > 0) range.push_back({row_id_counter, 0, std::nullopt, counters.next_row_id});
  }
  if (ranges.empty()) return boost::asio::post(_executor, [done = std::move(done)] { done(Answer::committed, 0); });
  if (ranges.size() > 1)
    return _across.commit(std::move(ranges),
                          [done = std::move(done)](CrossRangeCommitter::Answer answer, uint64_t stamp) { done(answer_of(answer), stamp); });
  auto& [range, rows] = *ranges.begin();
  _proposer(range).submit(std::move(rows), [done = std::move(done)](RangeProposer::Answer answer, uint64_t stamp) { done(answer_of(answer), stamp); });
}

void RangesLedger::read(Keys keys, Read done) {
  auto reading = std::make_shared<Reading>();
  for (const auto& row : keys.rows) reading->ranges[_home(row.first)].rows.push_back(row);
  for (const auto& name : keys.names) reading->ranges[_home(name.first)].names.push_back(name);
  reading->done = std::move(done);
  fetch(reading);
}

void RangesLedger::read_table(uint64_t table, Read done) {
  auto reading = std::make_shared<Reading>();
  reading->ranges[_home(table)].table = table;
  reading->done = std::move(done);
  fetch(reading);
}

void RangesLedger::fetch(const std::shared_ptr<Reading>& reading) {
  // One more than the ranges, so that none of them ends it early.
  reading->asking = reading->ranges.size() + 1;
  for (auto& [range, asked] : reading->ranges) {
    const auto set = _locate(range.slot);
    if (!set) {
      reading->failed = true;
      fetched(reading);
      continue;
    }
    _agreement.read(_settings.space, range.slot, {range.name}, set->nodes, set->version, {}, _settings.deadline, _executor,
                    [this, reading, &range, &asked](dannan::agree::Outcome outcome) {
                      if (!outcome.committed) {
                        reading->failed = true;
                        return fetched(reading);
                      }
                      try {
                        asked.state = outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]);
                        if (asked.table) asked.ask_all_it_holds();
                      } catch (const dannan::net::DecodeError& e) {
                        reading->failed = true;
                        _damaged(range, e.what());
                      }
                      fetched(reading);
                    });
  }
  fetched(reading);
}

void RangesLedger::fetched(const std::shared_ptr<Reading>& reading) {
  if (--reading->asking > 0) return;
  if (reading->failed) return answer(reading, std::nullopt);
  // A transaction is finished once in each slot it is met in: aborted, it is
  // put back only there.
  std::map<std::pair<dannan::agree::Slot, dannan::agree::TxnId>, RangeState::Intent> met;
  for (const auto& [range, asked] : reading->ranges) {
    const auto meet = [&](const std::string& key) {
      const auto row = asked.state.rows.find(key);
      if (row != asked.state.rows.end() && row->second.intent) met.emplace(std::pair(range.slot, row->second.intent->id), *row->second.intent);
    };
    for (const auto& [table, key] : asked.rows) meet(row_key(key));
    for (const auto& [table, name] : asked.names) meet(name_key(name));
  }
  if (met.empty()) return answer(reading, agreed(*reading));
  if (reading->rereads++ == _settings.rereads) return answer(reading, std::nullopt);
  reading->asking = met.size();
  for (const auto& [where, intent] : met)
    _across.finish(where.first, intent, [this, reading](CrossRangeCommitter::Met what) {
      if (what != CrossRangeCommitter::Met::finished) reading->failed = true;
      if (--reading->asking > 0) return;
      if (reading->failed) return answer(reading, std::nullopt);
      fetch(reading);
    });
}

std::optional<Ledger::Agreed> RangesLedger::agreed(const Reading& reading) const {
  Agreed out;
  for (const auto& [range, asked] : reading.ranges) {
    static constexpr auto newest = [](const RangeState& state, const std::string& key) -> const RangeState::Version* {
      const auto row = state.rows.find(key);
      return row == state.rows.end() || !row->second.version() ? nullptr : &row->second.versions.front();
    };
    for (const auto& [table, key] : asked.rows) {
      auto& row = out.rows.emplace_back(Store::AgreedRow{table, key, 0, std::nullopt, {}});
      const auto* version = newest(asked.state, row_key(key));
      if (!version) continue;
      try {
        auto stored = decode_row(*version->value);
        row.stamp = version->stamp;
        row.row = std::move(stored.row);
        row.unique = std::move(stored.unique);
      } catch (const dannan::net::DecodeError& e) {
        _damaged(range, e.what());
        return std::nullopt;
      }
    }
    for (const auto& [table, name] : asked.names) {
      auto& held = out.names.emplace_back(Store::AgreedName{table, name, 0, std::nullopt});
      const auto* version = newest(asked.state, name_key(name));
      if (!version) continue;
      held.stamp = version->stamp;
      held.key = version->value;
    }
    if (asked.state.counters.empty()) continue;
    std::set<uint64_t> tables;
    for (const auto& row : asked.rows) tables.insert(row.first);
    for (const auto& name : asked.names) tables.insert(name.first);
    if (asked.table) tables.insert(*asked.table);
    const auto counter = [&](const char* name) {
      const auto found = asked.state.counters.find(name);
      return found == asked.state.counters.end() ? 0 : found->second;
    };
    for (const auto table : tables) out.counters.push_back({table, counter(auto_counter), counter(row_id_counter)});
  }
  return out;
}

void RangesLedger::answer(const std::shared_ptr<Reading>& reading, std::optional<Agreed> agreed) {
  boost::asio::post(_executor, [reading, agreed = std::move(agreed)]() mutable { reading->done(std::move(agreed)); });
}

}  // namespace kvasir::txn
