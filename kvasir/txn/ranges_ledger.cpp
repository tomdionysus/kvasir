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
    case RangeProposer::Answer::unavailable:
      return Ledger::Answer::unavailable;
    case RangeProposer::Answer::absent:
      return Ledger::Answer::absent;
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
    case CrossRangeCommitter::Answer::unavailable:
      return Ledger::Answer::unavailable;
    case CrossRangeCommitter::Answer::too_many_ranges:
      return Ledger::Answer::too_many_ranges;
    case CrossRangeCommitter::Answer::absent:
      return Ledger::Answer::absent;
    case CrossRangeCommitter::Answer::unknown:
      break;
  }
  return Ledger::Answer::unknown;
}

RowWrite header_write(RowWrite::Header what) {
  RowWrite write;
  write.key = header_key;
  write.header = what;
  return write;
}

}  // namespace

struct RangesLedger::Reading {
  // What is asked of one range, by table and key or name, and the range as read.
  struct Asked {
    std::vector<std::pair<TableId, std::string>> rows;
    std::vector<std::pair<TableId, std::string>> names;
    // Asked only whether they are there.
    std::set<TableId> there;
    // This table whole: `rows` and `names` are then what the range is read to hold.
    std::optional<TableId> table;
    RangeState state;

    std::set<TableId> tables() const {
      auto out = there;
      for (const auto& row : rows) out.insert(row.first);
      for (const auto& name : names) out.insert(name.first);
      if (table) out.insert(*table);
      return out;
    }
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
  // As this node holds them, with nothing met in them finished.
  bool held = false;
  size_t rereads = 0;
  size_t asking = 0;
  bool failed = false;
};

RangesLedger::RangesLedger(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Home home, Proposer proposer,
                           CrossRangeCommitter& across, Damaged damaged)
    : _registers(registers),
      _executor(std::move(executor)),
      _settings(std::move(settings)),
      _home(std::move(home)),
      _proposer(std::move(proposer)),
      _across(across),
      _damaged(std::move(damaged)) {}

void RangesLedger::commit(Store::Prepared writes, Committed done) {
  std::map<Range, std::vector<RowWrite>> ranges;
  // What the commit asks of each table's range: to be made, to be ended, or to be
  // there. One it ends takes everything in it along, so nothing else is sent there.
  std::map<TableId, RowWrite::Header> headers;
  for (const auto& table : writes.tables) headers[table.table] = table.made ? RowWrite::Header::make : RowWrite::Header::end;
  const auto ends = [&headers](TableId table) { return headers.try_emplace(table, RowWrite::Header::made).first->second == RowWrite::Header::end; };
  for (auto& row : writes.rows) {
    if (ends(row.table)) continue;
    std::optional<std::string> value;
    if (row.row) value = encode_row({std::move(*row.row), std::move(row.unique)});
    ranges[_home(row.table)].push_back({row_key(row.key), row.expected, std::move(value)});
  }
  for (auto& name : writes.names)
    if (!ends(name.table)) ranges[_home(name.table)].push_back({name_key(name.name), name.expected, std::move(name.key)});
  for (const auto& counters : writes.counters) {
    if (ends(counters.table)) continue;
    auto& range = ranges[_home(counters.table)];
    if (counters.next_auto > 0) range.push_back({auto_counter, 0, std::nullopt, counters.next_auto});
    if (counters.next_row_id > 0) range.push_back({row_id_counter, 0, std::nullopt, counters.next_row_id});
  }
  for (const auto& [table, header] : headers) ranges[_home(table)].push_back(header_write(header));
  if (ranges.empty()) return boost::asio::post(_executor, [done = std::move(done)] { done(Answer::committed, 0, {}); });
  if (ranges.size() > 1)
    return _across.commit(std::move(ranges), [done = std::move(done)](CrossRangeCommitter::Answer answer, uint64_t stamp, const std::string& why) {
      done(answer_of(answer), stamp, why);
    });
  auto& [range, rows] = *ranges.begin();
  _proposer(range).submit(
      std::move(rows), [done = std::move(done)](RangeProposer::Answer answer, uint64_t stamp, const std::string& why) { done(answer_of(answer), stamp, why); });
}

void RangesLedger::read(Keys keys, Read done) {
  auto reading = std::make_shared<Reading>();
  for (const auto& row : keys.rows) reading->ranges[_home(row.first)].rows.push_back(row);
  for (const auto& name : keys.names) reading->ranges[_home(name.first)].names.push_back(name);
  for (const auto table : keys.tables) reading->ranges[_home(table)].there.insert(table);
  reading->done = std::move(done);
  fetch(reading);
}

void RangesLedger::read_table(TableId table, Read done) {
  auto reading = std::make_shared<Reading>();
  reading->ranges[_home(table)].table = table;
  reading->done = std::move(done);
  fetch(reading);
}

void RangesLedger::read_table_held(TableId table, Read done) {
  auto reading = std::make_shared<Reading>();
  reading->ranges[_home(table)].table = table;
  reading->done = std::move(done);
  reading->held = true;
  fetch(reading);
}

void RangesLedger::draw(TableId table, const Store::Draw& draw, std::function<void(std::optional<Drawn>)> done) {
  const auto range = _home(table);
  _registers.change(range, draw_change({{auto_counter, draw.at_least.next_auto, draw.autos}, {row_id_counter, draw.at_least.next_row_id, draw.row_ids}}),
                    std::nullopt, _settings.deadline, [this, table, range, done = std::move(done)](Registers::Told told) {
                      if (!told.committed) return done(std::nullopt);
                      std::optional<std::vector<uint64_t>> first;
                      try {
                        first = decode_drawn(told.result);
                        if (first && first->size() != 2) throw dannan::net::DecodeError("a draw's answer is of another draw");
                      } catch (const dannan::net::DecodeError& e) {
                        _damaged(range, e.what());
                        return done(std::nullopt);
                      }
                      done(first ? Drawn{Store::Counters{table, first->at(0), first->at(1)}} : Drawn{});
                    });
}

void RangesLedger::fetch(const std::shared_ptr<Reading>& reading) {
  // One more than the ranges, so that none of them ends it early.
  reading->asking = reading->ranges.size() + 1;
  for (auto& [range, asked] : reading->ranges) {
    auto taken = [this, reading, &range, &asked](Registers::Told told) {
      if (!told.committed) {
        reading->failed = true;
        return fetched(reading);
      }
      try {
        asked.state = told.value ? decode_range(*told.value) : RangeState{};
        if (asked.table) asked.ask_all_it_holds();
      } catch (const dannan::net::DecodeError& e) {
        reading->failed = true;
        _damaged(range, e.what());
      }
      fetched(reading);
    };
    if (reading->held)
      _registers.read_held(range, _settings.deadline, std::move(taken));
    else
      _registers.read(range, _settings.deadline, std::move(taken));
  }
  fetched(reading);
}

void RangesLedger::fetched(const std::shared_ptr<Reading>& reading) {
  if (--reading->asking > 0) return;
  if (reading->failed) return answer(reading, std::nullopt);
  if (reading->held) return answer(reading, agreed(*reading));
  // A transaction is finished once in each slot it is met in: aborted, it is
  // put back only there.
  std::map<std::pair<dannan::agree::Slot, dannan::agree::TxnId>, RangeState::Intent> met;
  for (const auto& [range, asked] : reading->ranges) {
    const auto meet = [&](const std::string& key) {
      const auto row = asked.state.rows.find(key);
      if (row != asked.state.rows.end() && row->second.intent) met.emplace(std::pair(range.slot, row->second.intent->id), *row->second.intent);
    };
    meet(header_key);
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
    if (!newest(asked.state, header_key)) {
      for (const auto table : asked.tables()) out.absent.push_back(table);
      continue;
    }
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
    const auto counter = [&](const char* name) {
      const auto found = asked.state.counters.find(name);
      return found == asked.state.counters.end() ? 0 : found->second;
    };
    for (const auto table : asked.tables()) out.counters.push_back({table, counter(auto_counter), counter(row_id_counter)});
  }
  return out;
}

void RangesLedger::answer(const std::shared_ptr<Reading>& reading, std::optional<Agreed> agreed) {
  boost::asio::post(_executor, [reading, agreed = std::move(agreed)]() mutable { reading->done(std::move(agreed)); });
}

}  // namespace kvasir::txn
