//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/range_commit.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace kvasir::txn {

namespace {

using dannan::agree::TxnId;

// The format's version, first: an unknown one is refused, never guessed.
constexpr uint8_t range_format = 3;

// The largest row value a range state holds (MySQL's largest row, a LONGBLOB).
constexpr size_t value_maximum = 4u * 1024 * 1024 * 1024 - 1;

uint64_t current_version(const RangeState& state, const std::string& key) {
  const auto it = state.rows.find(key);
  return it == state.rows.end() ? 0 : it->second.version();
}

void write_applied(dannan::net::Writer& w, const Applied& applied) {
  w.u8(static_cast<uint8_t>(applied.verdict));
  w.u64(applied.stamp);
}

Applied read_applied(dannan::net::Reader& r) {
  const auto byte = r.u8();
  if (byte < static_cast<uint8_t>(Verdict::committed) || byte > static_cast<uint8_t>(Verdict::absent))
    throw dannan::net::DecodeError("a verdict is 1 to 7, not " + std::to_string(byte));
  return Applied{static_cast<Verdict>(byte), r.u64()};
}

// A commit as the applied window remembers it.
std::optional<Applied> remembered(const dannan::agree::AppliedWindow& window, const dannan::agree::OperationId& id) {
  const auto reply = window.find(id);
  if (!reply) return std::nullopt;
  dannan::net::Reader r(*reply);
  const auto applied = read_applied(r);
  r.finish();
  return applied;
}

bool holds_intent(const RangeState& state, const std::string& key) {
  const auto it = state.rows.find(key);
  return it != state.rows.end() && it->second.intent.has_value();
}

bool of_header(const RowWrite& write) { return write.header != RowWrite::Header::none; }

// Whether the write puts a version in a row, the header's among them: a counter's
// does not, nor a look at the header.
bool of_row(const RowWrite& write) { return !write.at_least && write.header != RowWrite::Header::made; }

std::string row_of(const RowWrite& write) { return of_header(write) ? header_key : write.key; }

std::optional<std::string> value_of(const RowWrite& write) {
  if (write.header == RowWrite::Header::make) return std::string();
  return write.header == RowWrite::Header::end ? std::nullopt : write.value;
}

// What keeps the writes from being applied, none if nothing does. That the range is
// not there goes before any rival, whatever the order of the writes.
std::optional<Verdict> hindrance(const RangeState& state, const std::vector<RowWrite>& writes) {
  bool refused = false;
  for (const auto& write : writes) {
    if (write.header == RowWrite::Header::none) {
      refused = refused || (!write.at_least && (holds_intent(state, write.key) || current_version(state, write.key) != write.expected));
      continue;
    }
    const bool there = current_version(state, header_key) != 0;
    // Being made or ended by another: nobody can say yet which it will be.
    if (holds_intent(state, header_key))
      refused = true;
    else if (write.header == RowWrite::Header::make)
      refused = refused || there;
    else if (!there)
      return Verdict::absent;
    else if (write.header == RowWrite::Header::end)
      refused = refused || std::any_of(state.rows.begin(), state.rows.end(), [](const auto& row) { return row.second.intent.has_value(); });
  }
  if (refused) return Verdict::refused;
  return std::nullopt;
}

void put_version(RangeState::Row& row, uint64_t stamp, std::optional<std::string> value) {
  row.versions.insert(row.versions.begin(), RangeState::Version{stamp, std::move(value)});
}

// The range has ended: its header stays, saying so, until it is trimmed.
void empty(RangeState& state) {
  state.counters.clear();
  for (auto it = state.rows.begin(); it != state.rows.end();) {
    if (it->first != header_key) it->second.versions.clear();
    it = it->second.versions.empty() && !it->second.intent ? state.rows.erase(it) : std::next(it);
  }
}

void raise(RangeState& state, const RowWrite& write) {
  auto& counter = state.counters[write.key];
  counter = std::max(counter, *write.at_least);
}

Applied apply_commit(RangeState& state, dannan::agree::AppliedWindow& window, const Commit& commit, uint64_t stamp, uint64_t now) {
  if (const auto first = remembered(window, commit.id)) return *first;
  const auto hindered = hindrance(state, commit.writes);
  const Applied applied = hindered ? Applied{*hindered} : Applied{Verdict::committed, stamp};
  dannan::net::Writer reply;
  write_applied(reply, applied);
  switch (window.note(commit.id, reply.take(), commit.issued_unix_ms, now)) {
    case dannan::agree::Noted::noted:
      break;
    case dannan::agree::Noted::too_old:
      return {Verdict::unknown};
    case dannan::agree::Noted::full:
    case dannan::agree::Noted::ahead:
      return {Verdict::not_applied};
    case dannan::agree::Noted::released:
      // Released by its issuer, so applied before: a retry that must not
      // apply again, and whose first answer is gone.
      return {Verdict::unknown};
  }
  if (applied.verdict != Verdict::committed) return applied;
  bool ended = false;
  for (const auto& write : commit.writes) {
    if (write.at_least)
      raise(state, write);
    else if (of_row(write))
      put_version(state.rows[row_of(write)], stamp, value_of(write));
    ended = ended || write.header == RowWrite::Header::end;
  }
  if (ended) empty(state);
  return applied;
}

Verdict apply_lay(RangeState& state, const Lay& lay) {
  if (state.resolved.contains(lay.id) || lay.id.stamp() <= state.resolved_floor) return Verdict::refused;
  // Laid before (a retried change): a lay is whole, so its first row says. One
  // with no row is laid again, which changes nothing.
  const auto first = std::find_if(lay.writes.begin(), lay.writes.end(), of_row);
  if (first != lay.writes.end()) {
    const auto it = state.rows.find(row_of(*first));
    if (it != state.rows.end() && it->second.intent && it->second.intent->id == lay.id) return Verdict::laid;
  }
  if (const auto hindered = hindrance(state, lay.writes)) return *hindered;
  for (const auto& write : lay.writes) {
    if (write.at_least)
      raise(state, write);
    else if (of_row(write))
      state.rows[row_of(write)].intent = RangeState::Intent{lay.id, lay.record_slot, value_of(write)};
  }
  return Verdict::laid;
}

Verdict apply_resolve(RangeState& state, const Resolve& resolve) {
  if (state.resolved.contains(resolve.id)) return Verdict::resolved;
  bool ended = false;
  for (auto it = state.rows.begin(); it != state.rows.end();) {
    auto& row = it->second;
    if (!row.intent || row.intent->id != resolve.id) {
      ++it;
      continue;
    }
    ended = ended || (resolve.committed && it->first == header_key && !row.intent->value);
    if (resolve.committed) put_version(row, resolve.commit_stamp, std::move(row.intent->value));
    row.intent.reset();
    it = row.versions.empty() ? state.rows.erase(it) : std::next(it);
  }
  if (ended) empty(state);
  state.resolved.insert(resolve.id);
  return Verdict::resolved;
}

// Versions no snapshot at or above the horizon reads go: those older than the
// newest at or below it. A row whose only version left is a delete at or below
// the horizon, holding no intent, goes whole.
void trim(RangeState& state, uint64_t horizon) {
  if (horizon == 0) return;
  for (auto it = state.rows.begin(); it != state.rows.end();) {
    auto& versions = it->second.versions;
    const auto at_or_below = std::find_if(versions.begin(), versions.end(), [&](const auto& version) { return version.stamp <= horizon; });
    if (at_or_below != versions.end()) versions.erase(std::next(at_or_below), versions.end());
    const bool gone = !it->second.intent && versions.size() == 1 && !versions.front().value && versions.front().stamp <= horizon;
    it = gone ? state.rows.erase(it) : std::next(it);
  }
}

// Resolved ids begun before `before` go, raising the floor to the highest
// begin stamp forgotten; never past an intent still laid.
void forget(RangeState& state, uint64_t before) {
  if (before == 0) return;
  for (const auto& [key, row] : state.rows)
    if (row.intent) before = std::min(before, row.intent->id.stamp());
  for (auto it = state.resolved.begin(); it != state.resolved.end() && it->stamp() < before;) {
    state.resolved_floor = std::max(state.resolved_floor, it->stamp());
    it = state.resolved.erase(it);
  }
}

}  // namespace

std::vector<Applied> apply_batch(RangeState& state, const Batch& batch, const RangeBounds& bounds) {
  auto window = state.applied.empty() ? dannan::agree::AppliedWindow(bounds.window) : dannan::agree::AppliedWindow::decode(state.applied, bounds.window);
  bool noted = false;
  if (batch.release) {
    window.release(batch.release->issuer, batch.release->open);
    noted = true;
  }
  std::vector<Applied> out;
  out.reserve(batch.operations.size());
  for (const auto& operation : batch.operations) {
    if (const auto* commit = std::get_if<Commit>(&operation)) {
      out.push_back(apply_commit(state, window, *commit, batch.stamp, batch.now_unix_ms));
      noted = true;
    } else if (const auto* lay = std::get_if<Lay>(&operation)) {
      out.push_back({apply_lay(state, *lay)});
    } else {
      out.push_back({apply_resolve(state, std::get<Resolve>(operation))});
    }
  }
  if (noted) state.applied = window.encode();
  trim(state, batch.horizon);
  forget(state, batch.forget_before);
  return out;
}

std::optional<Applied> find_applied(const RangeState& state, const dannan::agree::OperationId& id, const RangeBounds& bounds) {
  if (state.applied.empty()) return std::nullopt;
  return remembered(dannan::agree::AppliedWindow::decode(state.applied, bounds.window), id);
}

Seen read_at(const RangeState& state, const std::string& key, uint64_t stamp) {
  const auto it = state.rows.find(key);
  if (it == state.rows.end()) return {};
  Seen seen;
  seen.intent = it->second.intent;
  for (const auto& version : it->second.versions)
    if (version.stamp <= stamp) {
      seen.value = version.value;
      break;
    }
  return seen;
}

namespace {

void write_optional(dannan::net::Writer& w, const std::optional<std::string>& value) {
  w.u8(value ? 1 : 0);
  if (value) w.string(*value);
}

std::optional<std::string> read_optional(dannan::net::Reader& r) {
  const auto present = r.u8();
  if (present > 1) throw dannan::net::DecodeError("a value's presence is 0 or 1, not " + std::to_string(present));
  if (present == 0) return std::nullopt;
  return r.string(value_maximum);
}

void write_id(dannan::net::Writer& w, const TxnId& id) { w.raw(id.bytes); }

TxnId read_id(dannan::net::Reader& r) {
  TxnId id;
  id.bytes = r.fixed<40>();
  return id;
}

// A count bounded by the bytes left, so a damaged count allocates nothing it
// merely claims.
uint64_t read_count(dannan::net::Reader& r, const char* what) {
  const auto count = r.u64();
  if (count > r.remaining()) throw dannan::net::DecodeError(std::string("a range claims more ") + what + " than its bytes hold");
  return count;
}

}  // namespace

dannan::net::Bytes encode_range(const RangeState& state) {
  dannan::net::Writer w;
  w.u8(range_format);
  w.u64(state.rows.size());
  for (const auto& [key, row] : state.rows) {
    w.string(key);
    w.u64(row.versions.size());
    for (const auto& version : row.versions) {
      w.u64(version.stamp);
      write_optional(w, version.value);
    }
    w.u8(row.intent ? 1 : 0);
    if (row.intent) {
      write_id(w, row.intent->id);
      w.u32(row.intent->record_slot);
      write_optional(w, row.intent->value);
    }
  }
  w.bytes(state.applied);
  w.u64(state.resolved.size());
  for (const auto& id : state.resolved) write_id(w, id);
  w.u64(state.resolved_floor);
  w.u64(state.counters.size());
  for (const auto& [name, value] : state.counters) {
    w.string(name);
    w.u64(value);
  }
  return w.take();
}

RangeState decode_range(std::span<const uint8_t> bytes) {
  RangeState state;
  if (bytes.empty()) return state;
  dannan::net::Reader r(bytes);
  if (const auto format = r.u8(); format != range_format) throw dannan::net::DecodeError("a range's format is 3, not " + std::to_string(format));
  const auto rows = read_count(r, "rows");
  for (uint64_t i = 0; i < rows; ++i) {
    auto key = r.string(value_maximum);
    RangeState::Row row;
    const auto versions = read_count(r, "versions");
    for (uint64_t j = 0; j < versions; ++j) {
      RangeState::Version version;
      version.stamp = r.u64();
      version.value = read_optional(r);
      row.versions.push_back(std::move(version));
    }
    const auto has_intent = r.u8();
    if (has_intent > 1) throw dannan::net::DecodeError("an intent's presence is 0 or 1, not " + std::to_string(has_intent));
    if (has_intent) {
      RangeState::Intent intent;
      intent.id = read_id(r);
      intent.record_slot = r.u32();
      intent.value = read_optional(r);
      row.intent = std::move(intent);
    }
    state.rows.emplace(std::move(key), std::move(row));
  }
  state.applied = r.bytes();
  const auto resolved = read_count(r, "resolved transactions");
  for (uint64_t i = 0; i < resolved; ++i) state.resolved.insert(read_id(r));
  state.resolved_floor = r.u64();
  const auto counters = read_count(r, "counters");
  for (uint64_t i = 0; i < counters; ++i) {
    auto name = r.string(value_maximum);
    state.counters[std::move(name)] = r.u64();
  }
  r.finish();
  return state;
}

dannan::net::Bytes encode_applied(const std::vector<Applied>& applied) {
  dannan::net::Writer w;
  w.u32(static_cast<uint32_t>(applied.size()));
  for (const auto& each : applied) write_applied(w, each);
  return w.take();
}

std::vector<Applied> decode_applied(std::span<const uint8_t> bytes) {
  dannan::net::Reader r(bytes);
  const auto count = r.u32();
  if (count > r.remaining()) throw dannan::net::DecodeError("a list of what became of a batch claims more than its bytes hold");
  std::vector<Applied> out;
  for (uint32_t i = 0; i < count; ++i) out.push_back(read_applied(r));
  r.finish();
  return out;
}

namespace {

dannan::agree::Changed changed_by(const Batch& batch, const RangeBounds& bounds, std::span<const std::optional<dannan::agree::Bytes>> current) {
  auto state = current.empty() || !current[0] ? RangeState{} : decode_range(*current[0]);
  const auto applied = apply_batch(state, batch, bounds);
  return dannan::agree::Changed{{encode_range(state)}, encode_applied(applied)};
}

}  // namespace

dannan::agree::Change commit_change(Batch batch, RangeBounds bounds) {
  if (batch.stamp == 0)
    for (const auto& operation : batch.operations)
      if (std::holds_alternative<Commit>(operation)) throw std::invalid_argument("a commit on one range needs the stamp its change commits at");
  return [batch = std::move(batch), bounds](std::span<const std::optional<dannan::agree::Bytes>> current) { return changed_by(batch, bounds, current); };
}

dannan::agree::StampedChange stamped_commit_change(Batch batch, RangeBounds bounds) {
  return [batch = std::move(batch), bounds](std::span<const std::optional<dannan::agree::Bytes>> current, uint64_t stamp) {
    auto stamped = batch;
    stamped.stamp = stamp;
    return changed_by(stamped, bounds, current);
  };
}

dannan::agree::Change draw_change(std::vector<CounterDraw> draws) {
  return [draws = std::move(draws)](std::span<const std::optional<dannan::agree::Bytes>> current) {
    auto held = current.empty() ? std::nullopt : current[0];
    auto state = held ? decode_range(*held) : RangeState{};
    dannan::net::Writer w;
    // One being made or dropped counts as there: a counter in a range that comes to
    // nothing harms nobody.
    const auto header = state.rows.find(header_key);
    if (header == state.rows.end() || (header->second.version() == 0 && !header->second.intent)) {
      w.u32(0);
      return dannan::agree::Changed{{std::move(held)}, w.take()};
    }
    w.u32(static_cast<uint32_t>(draws.size()));
    for (const auto& draw : draws) {
      auto& counter = state.counters[draw.name];
      const auto first = std::max(counter, draw.at_least);
      counter = first > std::numeric_limits<uint64_t>::max() - draw.count ? std::numeric_limits<uint64_t>::max() : first + draw.count;
      w.u64(first);
    }
    return dannan::agree::Changed{{encode_range(state)}, w.take()};
  };
}

std::optional<std::vector<uint64_t>> decode_drawn(std::span<const uint8_t> bytes) {
  dannan::net::Reader r(bytes);
  const auto count = r.u32();
  if (count > r.remaining()) throw dannan::net::DecodeError("a list of what was drawn claims more than its bytes hold");
  std::vector<uint64_t> out;
  for (uint32_t i = 0; i < count; ++i) out.push_back(r.u64());
  r.finish();
  return out.empty() ? std::nullopt : std::optional(std::move(out));
}

}  // namespace kvasir::txn
