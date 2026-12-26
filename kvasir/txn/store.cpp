//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/store.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace kvasir::txn {

namespace {

// Where a counter's numbers end.
constexpr uint64_t last_value = std::numeric_limits<uint64_t>::max();

}  // namespace

std::string Store::lock_name(TableId table, const std::string& name) { return table.text() + ":" + name; }

Transaction Store::begin() {
  dannan::contract::Lock lock(_mutex);
  Transaction t;
  t._id = _next_transaction++;
  return t;
}

void Store::take_snapshot(Transaction& t, bool fresh) {
  dannan::contract::Lock lock(_mutex);
  if (fresh || !t._snapshot) set_snapshot(t, _last_commit);
}

void Store::set_snapshot(Transaction& t, uint64_t at) {
  t._snapshot = at;
  _snapshots[t._id] = at;
}

std::vector<uint64_t> Store::live_snapshots() const {
  std::vector<uint64_t> live;
  for (const auto& [id, at] : _snapshots) live.push_back(at);
  return live;
}

bool Store::fold(TableId table, const std::string& key, const std::vector<uint64_t>& live) {
  const auto found = _tables.find(table);
  if (found == _tables.end()) return true;
  auto& by_key = found->second.by_key;
  const auto it = by_key.find(key);
  if (it == by_key.end()) return true;
  auto& versions = it->second;
  // The newest version, and the one each live snapshot sees; no snapshot
  // sees the rest.
  std::vector<bool> needed(versions.size(), false);
  needed.back() = true;
  for (const auto at : live) {
    for (size_t i = versions.size(); i-- > 0;)
      if (versions[i].commit <= at) {
        needed[i] = true;
        break;
      }
  }
  // Compacted in place; a version that stays where it is is not moved onto
  // itself.
  size_t kept = 0;
  for (size_t i = 0; i < versions.size(); ++i) {
    if (!needed[i]) continue;
    if (kept != i) versions[kept] = std::move(versions[i]);
    ++kept;
  }
  versions.resize(kept);
  if (versions.size() > 1) return false;
  // A deleted row every live snapshot sees deleted, or none saw, goes whole.
  if (!versions.front().row) by_key.erase(it);
  return true;
}

void Store::fold_written(const std::vector<std::pair<TableId, std::string>>& written) {
  const auto live = live_snapshots();
  for (const auto& [table, key] : written)
    if (!fold(table, key, live)) _unfolded.insert({table, key});
  for (auto it = _unfolded.begin(); it != _unfolded.end();) {
    if (fold(it->first, it->second, live)) {
      it = _unfolded.erase(it);
    } else {
      ++it;
    }
  }
}

size_t Store::versions(TableId table) const {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  size_t n = 0;
  if (const auto found = _tables.find(table); found != _tables.end())
    for (const auto& [key, versions] : found->second.by_key) n += versions.size();
  return n;
}

size_t Store::keys(TableId table) const {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  const auto found = _tables.find(table);
  return found == _tables.end() ? 0 : found->second.by_key.size();
}

bool Store::KeyRange::contains(const std::string& key) const {
  if (low && (low_inclusive ? key < *low : key <= *low)) return false;
  if (high && (high_inclusive ? key > *high : key >= *high)) return false;
  return true;
}

void Store::release(Transaction& t) {
  for (const auto& name : t._locks) {
    const auto it = _locks.find(name);
    if (it == _locks.end()) continue;
    if (it->second.exclusive == t._id) it->second.exclusive = 0;
    it->second.shared.erase(t._id);
    if (it->second.exclusive == 0 && it->second.shared.empty()) _locks.erase(it);
  }
  std::erase_if(_ranges, [&](const RangeLock& r) { return r.holder == t._id; });
  t._locks.clear();
  t._writes.clear();
  t._table_changes.clear();
  t._undo.clear();
  t._statement_start = 0;
  t._savepoints = false;
  t._statement_locks.clear();
  t._statement_ranges.clear();
  t._snapshot.reset();
  _snapshots.erase(t._id);
  _refused.erase(t._id);
  for (const auto table : t._used) {
    const auto users = _users.find(table);
    users->second.erase(t._id);
    if (users->second.empty()) _users.erase(users);
  }
  t._used.clear();
}

bool Store::holds_anything(uint64_t holder) const {
  for (const auto& [name, h] : _locks)
    if (h.exclusive == holder || h.shared.contains(holder)) return true;
  return std::any_of(_ranges.begin(), _ranges.end(), [&](const RangeLock& r) { return r.holder == holder; });
}

std::optional<uint64_t> Store::conflicting(const Transaction& t, const std::string& name, LockMode mode) const {
  const auto it = _locks.find(name);
  if (it == _locks.end()) return std::nullopt;
  if (it->second.exclusive != 0 && it->second.exclusive != t._id) return it->second.exclusive;
  if (mode == LockMode::exclusive)
    for (const auto other : it->second.shared)
      if (other != t._id) return other;
  return std::nullopt;
}

void Store::take(Transaction& t, const std::string& name, LockMode mode) {
  auto& h = _locks[name];
  const bool had_shared = h.shared.contains(t._id);
  if (h.exclusive == t._id || (mode == LockMode::shared && had_shared)) return;
  if (mode == LockMode::exclusive) {
    h.exclusive = t._id;
    h.shared.erase(t._id);
  } else {
    h.shared.insert(t._id);
  }
  t._statement_locks.emplace_back(name, had_shared);
  t._locks.insert(name);
}

std::optional<uint64_t> Store::range_holder(const Transaction& t, TableId table, const std::string& key) const {
  for (const auto& r : _ranges)
    if (r.table == table && r.holder != t._id && r.range.contains(key)) return r.holder;
  return std::nullopt;
}

std::vector<std::function<void()>> Store::waking(uint64_t holder) {
  std::vector<std::function<void()>> wakes;
  for (auto it = _waits.begin(); it != _waits.end();) {
    if (it->second.holder == holder) {
      wakes.push_back(std::move(it->second.wake));
      it = _waits.erase(it);
    } else {
      ++it;
    }
  }
  return wakes;
}

Store::Wait Store::wait(uint64_t waiter, uint64_t holder, std::function<void()> wake) {
  dannan::contract::Lock lock(_mutex);
  if (!holds_anything(holder)) return Wait::free;
  // Follow what the holder waits for: back at the waiter is a cycle.
  for (uint64_t at = holder;;) {
    if (at == waiter) return Wait::deadlock;
    const auto next = _waits.find(at);
    if (next == _waits.end()) break;
    at = next->second.holder;
  }
  _waits[waiter] = {holder, std::move(wake)};
  return Wait::waiting;
}

void Store::stop_waiting(uint64_t waiter) {
  dannan::contract::Lock lock(_mutex);
  _waits.erase(waiter);
}

bool Store::commit(Transaction& t) {
  std::vector<std::function<void()>> wakes;
  bool committed = false;
  {
    dannan::contract::Lock lock(_mutex);
    committed = !_refused.contains(t._id);
    if (!committed) {
      t._writes.clear();
      t._table_changes.clear();
    }
    apply(t, std::nullopt);
    wakes = waking(t._id);
    _waits.erase(t._id);
  }
  for (auto& wake : wakes) wake();
  return committed;
}

std::optional<Store::Prepared> Store::prepare(Transaction& t) {
  {
    dannan::contract::Lock lock(_mutex);
    if (!_refused.contains(t._id)) {
      Prepared out;
      for (const auto& [table, made] : t._table_changes) out.tables.push_back({table, made});
      for (const auto& [table, writes] : t._writes) {
        const auto& rows = _tables[table];
        // Each name whose holder changes, to its new one.
        std::map<std::string, std::optional<std::string>> moved;
        for (const auto& [key, pending] : writes) {
          Write write{table, key, 0, pending.row, pending.unique};
          if (const auto held = rows.by_key.find(key); held != rows.by_key.end() && held->second.back().row) {
            write.expected = held->second.back().stamp;
            // Given up, unless another row it writes takes it.
            for (const auto& name : held->second.back().unique)
              if (std::find(pending.unique.begin(), pending.unique.end(), name) == pending.unique.end()) moved.try_emplace(name);
          }
          for (const auto& name : pending.unique)
            if (const auto held = rows.unique.find(name); held == rows.unique.end() || held->second.key != key) moved[name] = key;
          out.rows.push_back(std::move(write));
        }
        for (auto& [name, key] : moved) {
          const auto held = rows.unique.find(name);
          out.names.push_back({table, name, held == rows.unique.end() ? 0 : held->second.stamp, std::move(key)});
        }
        if (rows.next_auto > 0 || rows.next_row_id > 1) out.counters.push_back({table, rows.next_auto, rows.next_row_id});
      }
      return out;
    }
  }
  rollback(t);
  return std::nullopt;
}

void Store::finish(Transaction& t, uint64_t stamp) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    apply(t, stamp);
    wakes = waking(t._id);
    _waits.erase(t._id);
  }
  for (auto& wake : wakes) wake();
}

void Store::settle(Transaction& t, std::vector<AgreedRow> rows, std::vector<AgreedName> names, const std::vector<Counters>& counters,
                   const std::vector<TableId>& absent) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    leave_out_gone(t);
    std::vector<std::pair<TableId, std::string>> written;
    const uint64_t at = ++_last_commit;
    for (auto& agreed : rows) {
      // It wrote there, so a table left out is one dropped.
      if (!t._writes.contains(agreed.table)) continue;
      auto& versions = _tables[agreed.table].by_key[agreed.key];
      if (!versions.empty() && versions.back().row.has_value() == agreed.row.has_value() && (!agreed.row || versions.back().stamp == agreed.stamp)) continue;
      written.emplace_back(agreed.table, agreed.key);
      versions.push_back({at, agreed.stamp, std::move(agreed.row), std::move(agreed.unique)});
    }
    for (auto& agreed : names) {
      if (!t._writes.contains(agreed.table)) continue;
      auto& held = _tables[agreed.table].unique;
      if (agreed.key) {
        held[agreed.name] = {*agreed.key, agreed.stamp};
      } else {
        held.erase(agreed.name);
      }
    }
    for (const auto& agreed : counters) {
      if (!t._writes.contains(agreed.table)) continue;
      auto& table = _tables[agreed.table];
      table.next_auto = std::max(table.next_auto, agreed.next_auto);
      table.next_row_id = std::max(table.next_row_id, agreed.next_row_id);
    }
    // What was read not to have happened is left as it was.
    std::erase_if(t._table_changes, [&](const auto& change) {
      const bool there = std::find(absent.begin(), absent.end(), change.first) == absent.end();
      return there != change.second;
    });
    change_tables(t, at);
    release(t);
    fold_written(written);
    wakes = waking(t._id);
    _waits.erase(t._id);
  }
  for (auto& wake : wakes) wake();
}

void Store::leave_out_gone(Transaction& t) {
  const auto found = _refused.find(t._id);
  if (found == _refused.end()) return;
  // A copy: forgetting again adds to what `t` is refused for.
  const auto gone = found->second;
  for (const auto& [table, how] : gone)
    if (t._writes.erase(table) > 0 && how == Gone::forgotten) forget(table);
}

void Store::apply(Transaction& t, std::optional<uint64_t> stamp) {
  leave_out_gone(t);
  std::vector<std::pair<TableId, std::string>> written;
  if (!t._writes.empty() || !t._table_changes.empty()) {
    const uint64_t at = ++_last_commit;
    for (auto& [table, writes] : t._writes) {
      auto& rows = _tables[table];
      for (auto& [key, pending] : writes) {
        written.emplace_back(table, key);
        auto& versions = rows.by_key[key];
        // The unique values the row no longer holds go, those it takes come,
        // and one it keeps stays as it was written.
        if (!versions.empty())
          for (const auto& name : versions.back().unique) {
            if (std::find(pending.unique.begin(), pending.unique.end(), name) != pending.unique.end()) continue;
            const auto held = rows.unique.find(name);
            if (held != rows.unique.end() && held->second.key == key) rows.unique.erase(held);
          }
        for (const auto& name : pending.unique)
          if (const auto held = rows.unique.find(name); held == rows.unique.end() || held->second.key != key) rows.unique[name] = {key, stamp.value_or(at)};
        versions.push_back({at, stamp.value_or(at), std::move(pending.row), std::move(pending.unique)});
      }
    }
    change_tables(t, at);
  }
  release(t);
  // What the commit wrote, and what waited on its snapshot, folded.
  fold_written(written);
}

void Store::change_tables(Transaction& t, uint64_t at) {
  const auto refused = _refused.find(t._id);
  for (const auto& [table, made] : t._table_changes) {
    if (!made) {
      drop(table);
      continue;
    }
    const bool gone = refused != _refused.end() && refused->second.contains(table);
    if (!gone && !_unread.contains(table)) {
      _tables[table].created = at;
      continue;
    }
    // Another node may have written to it since it was decided: what `t` wrote is no
    // longer known to be all it holds, and its range is asked.
    _tables.erase(table);
    std::erase_if(_unfolded, [&](const auto& waiting) { return waiting.first == table; });
    if (!_unread.contains(table)) _unread[table] = ++_last_marking;
  }
}

void Store::rollback(Transaction& t) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    release(t);
    // Its snapshot gone, what waited on it may fold.
    fold_written({});
    wakes = waking(t._id);
    _waits.erase(t._id);
  }
  for (auto& wake : wakes) wake();
}

void Store::begin_statement(Transaction& t) {
  dannan::contract::Lock lock(_mutex);
  if (!t._savepoints) t._undo.clear();
  t._statement_start = t._undo.size();
  t._statement_locks.clear();
  t._statement_ranges.clear();
}

void Store::undo_writes(Transaction& t, size_t place) {
  while (t._undo.size() > place) {
    auto& undo = t._undo.back();
    auto& writes = t._writes[undo.table];
    if (undo.before) {
      writes[undo.key] = std::move(*undo.before);
    } else {
      writes.erase(undo.key);
    }
    if (writes.empty()) t._writes.erase(undo.table);
    t._undo.pop_back();
  }
}

size_t Store::savepoint(Transaction& t) {
  dannan::contract::Lock lock(_mutex);
  // The undo of the statement before the first savepoint is of no more use.
  if (!t._savepoints) t._undo.clear();
  t._savepoints = true;
  t._statement_start = t._undo.size();
  t._statement_locks.clear();
  t._statement_ranges.clear();
  return t._undo.size();
}

void Store::rollback_to(Transaction& t, size_t place) {
  dannan::contract::Lock lock(_mutex);
  undo_writes(t, place);
  t._statement_start = t._undo.size();
  t._statement_locks.clear();
  t._statement_ranges.clear();
}

void Store::forget_savepoints(Transaction& t) {
  dannan::contract::Lock lock(_mutex);
  t._undo.clear();
  t._statement_start = 0;
  t._savepoints = false;
  t._statement_locks.clear();
  t._statement_ranges.clear();
}

void Store::undo_statement(Transaction& t) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    undo_writes(t, t._statement_start);
    // Each lock as it was before the statement, newest first.
    for (auto taken = t._statement_locks.rbegin(); taken != t._statement_locks.rend(); ++taken) {
      const auto& [name, had_shared] = *taken;
      const auto it = _locks.find(name);
      if (it == _locks.end()) continue;
      auto& h = it->second;
      if (h.exclusive == t._id) {
        h.exclusive = 0;
        if (had_shared) h.shared.insert(t._id);
      } else {
        h.shared.erase(t._id);
      }
      const bool still = h.exclusive == t._id || h.shared.contains(t._id);
      if (h.exclusive == 0 && h.shared.empty()) _locks.erase(it);
      if (!still) t._locks.erase(name);
    }
    std::erase_if(_ranges,
                  [&](const RangeLock& r) { return std::find(t._statement_ranges.begin(), t._statement_ranges.end(), r.id) != t._statement_ranges.end(); });
    // Those waiting may find what they wanted free now.
    if (!t._statement_locks.empty() || !t._statement_ranges.empty()) wakes = waking(t._id);
    t._statement_locks.clear();
    t._statement_ranges.clear();
  }
  for (auto& wake : wakes) wake();
}

bool Store::exists(const Transaction& t, TableId table, const Rows& rows, const std::string& key) const {
  if (const auto own = t._writes.find(table); own != t._writes.end())
    if (const auto p = own->second.find(key); p != own->second.end()) return p->second.row.has_value();
  const auto found = rows.by_key.find(key);
  return found != rows.by_key.end() && found->second.back().row.has_value();
}

std::optional<std::string> Store::unique_holder(const Transaction& t, TableId table, const Rows& rows, const std::string& name, const std::string& except,
                                                const std::string& except_too) const {
  const auto own = t._writes.find(table);
  if (own != t._writes.end())
    for (const auto& [key, pending] : own->second)
      if (key != except && key != except_too && pending.row && std::find(pending.unique.begin(), pending.unique.end(), name) != pending.unique.end())
        return key;
  const auto held = rows.unique.find(name);
  if (held == rows.unique.end() || held->second.key == except || held->second.key == except_too) return std::nullopt;
  // A row the transaction has itself changed holds what its change says.
  if (own != t._writes.end() && own->second.contains(held->second.key)) return std::nullopt;
  return held->second.key;
}

std::optional<uint64_t> Store::locked_by_other(const Transaction& t, const std::vector<std::string>& names) const {
  for (const auto& name : names)
    if (const auto other = conflicting(t, name, LockMode::exclusive)) return other;
  return std::nullopt;
}

void Store::take_locks(Transaction& t, const std::vector<std::string>& names) {
  for (const auto& name : names) take(t, name, LockMode::exclusive);
}

bool Store::lock_rows(Transaction& t, TableId table, const std::vector<std::string>& keys, LockMode mode, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  std::vector<std::string> names;
  for (const auto& key : keys) names.push_back(lock_name(table, "k" + key));
  for (const auto& name : names)
    if (const auto other = conflicting(t, name, mode)) {
      if (holder) *holder = *other;
      return false;
    }
  for (const auto& name : names) take(t, name, mode);
  return true;
}

bool Store::held_by_other(const Transaction& t, TableId table, const std::string& key, LockMode mode) {
  dannan::contract::Lock lock(_mutex);
  refuse_forgotten(t, table);
  refuse_unread(table);
  return conflicting(t, lock_name(table, "k" + key), mode).has_value();
}

bool Store::lock_range(Transaction& t, TableId table, const KeyRange& range, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  // Another's write in the range not yet committed holds its row's lock
  // exclusively; the names of one table's rows sort as their keys.
  const std::string prefix = lock_name(table, "k");
  for (auto it = _locks.lower_bound(prefix + range.low.value_or("")); it != _locks.end() && it->first.starts_with(prefix); ++it) {
    const std::string key = it->first.substr(prefix.size());
    if (!range.contains(key)) {
      if (range.high && key > *range.high) break;
      continue;
    }
    if (it->second.exclusive != 0 && it->second.exclusive != t._id) {
      if (holder) *holder = it->second.exclusive;
      return false;
    }
  }
  const uint64_t id = _next_range++;
  _ranges.push_back({id, t._id, table, range});
  t._statement_ranges.push_back(id);
  return true;
}

void Store::write(Transaction& t, TableId table, const std::string& key, Transaction::Pending pending) {
  auto& writes = t._writes[table];
  std::optional<Transaction::Pending> before;
  if (const auto p = writes.find(key); p != writes.end()) before = p->second;
  t._undo.push_back({table, key, std::move(before)});
  writes[key] = std::move(pending);
}

Store::Inserted Store::insert(Transaction& t, TableId table, const std::string& key, const std::vector<std::string>& unique, Row row, std::string* duplicate_of,
                              uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  auto& rows = _tables[table];
  // The names this row must hold: its key, and each unique value.
  std::vector<std::string> names{lock_name(table, "k" + key)};
  for (const auto& u : unique) names.push_back(lock_name(table, "u" + u));
  // Another's lock on the row's names, or a range lock over its key.
  auto other = locked_by_other(t, names);
  if (!other) other = range_holder(t, table, key);
  if (other) {
    if (holder) *holder = *other;
    return Inserted::locked;
  }
  // A duplicate is judged against the latest committed rows, whatever the
  // snapshot (as InnoDB judges it), and against the transaction's own.
  const auto set_duplicate = [&](const std::string& what) {
    if (duplicate_of) *duplicate_of = what;
    return Inserted::duplicate;
  };
  if (exists(t, table, rows, key)) return set_duplicate("");
  for (const auto& u : unique)
    if (unique_holder(t, table, rows, u, key, key)) return set_duplicate(u);
  take_locks(t, names);
  write(t, table, key, {std::move(row), unique});
  return Inserted::inserted;
}

Store::Inserted Store::update(Transaction& t, TableId table, const std::string& key, const std::string& new_key, const std::vector<std::string>& unique,
                              Row row, std::string* duplicate_of, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  auto& rows = _tables[table];
  std::vector<std::string> names{lock_name(table, "k" + key)};
  if (new_key != key) names.push_back(lock_name(table, "k" + new_key));
  for (const auto& u : unique) names.push_back(lock_name(table, "u" + u));
  // A key moved into another's locked range waits as an insert there does.
  auto other = locked_by_other(t, names);
  if (!other && new_key != key) other = range_holder(t, table, new_key);
  if (other) {
    if (holder) *holder = *other;
    return Inserted::locked;
  }
  const auto set_duplicate = [&](const std::string& what) {
    if (duplicate_of) *duplicate_of = what;
    return Inserted::duplicate;
  };
  if (new_key != key && exists(t, table, rows, new_key)) return set_duplicate("");
  for (const auto& u : unique)
    if (unique_holder(t, table, rows, u, key, new_key)) return set_duplicate(u);
  take_locks(t, names);
  if (new_key != key) write(t, table, key, {std::nullopt, {}});
  write(t, table, new_key, {std::move(row), unique});
  return Inserted::inserted;
}

bool Store::remove(Transaction& t, TableId table, const std::string& key, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  _tables[table];
  const std::vector<std::string> names{lock_name(table, "k" + key)};
  if (const auto other = locked_by_other(t, names)) {
    if (holder) *holder = *other;
    return false;
  }
  take_locks(t, names);
  write(t, table, key, {std::nullopt, {}});
  return true;
}

std::optional<Store::Latest> Store::latest(TableId table, const std::string& key, uint64_t known) const {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  const auto held = _tables.find(table);
  if (held == _tables.end()) return std::nullopt;
  const auto found = held->second.by_key.find(key);
  if (found == held->second.by_key.end() || !found->second.back().row) return std::nullopt;
  const auto& version = found->second.back();
  return Latest{version.stamp, version.stamp == known ? Row{} : *version.row};
}

std::vector<std::string> Store::latest_keys(TableId table, const std::string& prefix) const {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  std::vector<std::string> keys;
  const auto held = _tables.find(table);
  if (held == _tables.end()) return keys;
  const auto& rows = held->second.by_key;
  for (auto it = rows.lower_bound(prefix); it != rows.end() && it->first.starts_with(prefix); ++it)
    if (it->second.back().row) keys.push_back(it->first);
  return keys;
}

std::vector<Row> Store::rows(Transaction& t, TableId table) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  if (!t._snapshot) set_snapshot(t, _last_commit);
  std::map<std::string, const std::optional<Row>*> seen;
  if (const auto found = _tables.find(table); found != _tables.end()) {
    for (const auto& [key, versions] : found->second.by_key) {
      // The newest version at or before the snapshot.
      for (auto it = versions.rbegin(); it != versions.rend(); ++it) {
        if (it->commit <= *t._snapshot) {
          seen[key] = &it->row;
          break;
        }
      }
    }
  }
  if (const auto own = t._writes.find(table); own != t._writes.end())
    for (const auto& [key, pending] : own->second) seen[key] = &pending.row;
  std::vector<Row> out;
  out.reserve(seen.size());
  for (const auto& [key, row] : seen)
    if (*row) out.push_back(**row);
  return out;
}

std::vector<Store::Keyed> Store::current(Transaction& t, TableId table) {
  dannan::contract::Lock lock(_mutex);
  use(t, table);
  std::map<std::string, const std::optional<Row>*> seen;
  if (const auto found = _tables.find(table); found != _tables.end())
    for (const auto& [key, versions] : found->second.by_key) seen[key] = &versions.back().row;
  if (const auto own = t._writes.find(table); own != t._writes.end())
    for (const auto& [key, pending] : own->second) seen[key] = &pending.row;
  std::vector<Keyed> out;
  for (const auto& [key, row] : seen)
    if (*row) out.push_back({key, **row});
  return out;
}

void Store::draw_values() {
  dannan::contract::Lock lock(_mutex);
  _drawing = true;
}

std::optional<Store::Draw> Store::wanted(TableId table) const {
  dannan::contract::Lock lock(_mutex);
  const auto found = _tables.find(table);
  if (found == _tables.end() || _unread.contains(table)) return std::nullopt;
  const auto& rows = found->second;
  if (rows.autos.wanted == 0 && rows.row_ids.wanted == 0) return std::nullopt;
  const auto size = [](const Rows::Block& block) { return block.wanted == 0 ? 0 : block.wanted + block.ahead; };
  return Draw{{table, rows.next_auto, rows.next_row_id}, size(rows.autos), size(rows.row_ids)};
}

void Store::drawn(TableId table, const Draw& draw, const Counters& first) {
  static constexpr uint64_t most_ahead = 1024;
  dannan::contract::Lock lock(_mutex);
  const auto found = _tables.find(table);
  if (found == _tables.end()) return;
  const auto add = [](Rows::Block& block, uint64_t& counter, uint64_t from, uint64_t count) {
    if (count == 0 || block.wanted == 0) return;
    // What is left goes on into it, or is a gap.
    if (block.next >= block.end || block.end != from) block.next = from;
    block.end = from > last_value - count ? last_value : from + count;
    block.next = std::max(block.next, block.seen);
    block.wanted = 0;
    block.ahead = std::min(2 * block.ahead, most_ahead);
    counter = std::max(counter, from);
  };
  auto& rows = found->second;
  add(rows.autos, rows.next_auto, first.next_auto, draw.autos);
  add(rows.row_ids, rows.next_row_id, first.next_row_id, draw.row_ids);
}

uint64_t Store::give(TableId table, uint64_t& counter, Rows::Block& block, uint64_t count, uint64_t whole) {
  // Where the numbers end there is nothing to draw, and the row's key alone tells
  // whether a value is free.
  if (!_drawing || counter > last_value - count) {
    const uint64_t first = counter;
    counter += count;
    return first;
  }
  if (block.next >= block.end || block.end - block.next < count) {
    block.wanted = std::max({block.wanted, count, whole});
    throw TableUnread(table);
  }
  const uint64_t first = block.next;
  block.next += count;
  counter = std::max(counter, block.next);
  return first;
}

uint64_t Store::reserve_auto(TableId table, uint64_t start, uint64_t count, uint64_t whole) {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  auto& rows = _tables[table];
  rows.next_auto = std::max(rows.next_auto, start);
  rows.autos.next = std::max(rows.autos.next, start);
  return give(table, rows.next_auto, rows.autos, count, whole);
}

void Store::saw_auto(TableId table, uint64_t start, uint64_t value) {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  auto& rows = _tables[table];
  if (rows.next_auto < start) rows.next_auto = start;
  if (value >= rows.next_auto) rows.next_auto = value + 1;
  if (value == last_value) return;
  rows.autos.seen = std::max(rows.autos.seen, value + 1);
  rows.autos.next = std::max(rows.autos.next, rows.autos.seen);
}

uint64_t Store::next_auto(TableId table, uint64_t start) const {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  const auto found = _tables.find(table);
  if (found == _tables.end()) return start;
  const auto& block = found->second.autos;
  return std::max(block.next < block.end ? block.next : found->second.next_auto, start);
}

uint64_t Store::next_row_id(TableId table, uint64_t whole) {
  dannan::contract::Lock lock(_mutex);
  refuse_unread(table);
  auto& rows = _tables[table];
  return give(table, rows.next_row_id, rows.row_ids, 1, whole);
}

void Store::make_table(Transaction& t, TableId table) {
  dannan::contract::Lock lock(_mutex);
  t._table_changes[table] = true;
}

void Store::unmake_table(Transaction& t, TableId table) {
  dannan::contract::Lock lock(_mutex);
  t._table_changes[table] = false;
}

void Store::create_table(TableId table) {
  dannan::contract::Lock lock(_mutex);
  _tables[table].created = ++_last_commit;
}

void Store::mark_unread(TableId table) {
  dannan::contract::Lock lock(_mutex);
  _unread[table] = ++_last_marking;
}

bool Store::is_unread(TableId table) const {
  dannan::contract::Lock lock(_mutex);
  return _unread.contains(table);
}

std::optional<uint64_t> Store::marking(TableId table) const {
  dannan::contract::Lock lock(_mutex);
  const auto found = _unread.find(table);
  return found == _unread.end() ? std::nullopt : std::optional(found->second);
}

void Store::forget_table(TableId table) {
  dannan::contract::Lock lock(_mutex);
  forget(table);
}

void Store::forget(TableId table) {
  if (!_tables.contains(table) && !_unread.contains(table)) return;
  if (const auto users = _users.find(table); users != _users.end())
    for (const auto user : users->second) _refused[user][table] = Gone::forgotten;
  _tables.erase(table);
  std::erase_if(_unfolded, [&](const auto& waiting) { return waiting.first == table; });
  _unread[table] = ++_last_marking;
}

std::vector<TableId> Store::tables() const {
  dannan::contract::Lock lock(_mutex);
  std::set<TableId> all;
  for (const auto& [table, rows] : _tables) all.insert(table);
  for (const auto& [table, marking] : _unread) all.insert(table);
  return {all.begin(), all.end()};
}

void Store::refuse_unread(TableId table) const {
  if (_unread.contains(table)) throw TableUnread(table);
}

void Store::refuse_forgotten(const Transaction& t, TableId table) const {
  const auto refused = _refused.find(t._id);
  if (refused == _refused.end()) return;
  const auto gone = refused->second.find(table);
  if (gone != refused->second.end() && gone->second == Gone::forgotten) throw TransactionRefused(table);
}

void Store::use(Transaction& t, TableId table) {
  refuse_forgotten(t, table);
  refuse_unread(table);
  if (t._used.insert(table).second) _users[table].insert(t._id);
}

bool Store::open_table(TableId table, uint64_t marking, std::vector<AgreedRow> rows, std::vector<AgreedName> names, const std::vector<Counters>& counters) {
  dannan::contract::Lock lock(_mutex);
  const auto unread = _unread.find(table);
  if (unread == _unread.end() || unread->second != marking) return false;
  _unread.erase(unread);
  // Made and written before any commit counted here, so every snapshot sees it.
  auto& opened = _tables[table];
  for (auto& agreed : rows)
    if (agreed.row) opened.by_key[agreed.key].push_back({0, agreed.stamp, std::move(agreed.row), std::move(agreed.unique)});
  for (auto& agreed : names)
    if (agreed.key) opened.unique[agreed.name] = {std::move(*agreed.key), agreed.stamp};
  for (const auto& agreed : counters) {
    opened.next_auto = std::max(opened.next_auto, agreed.next_auto);
    opened.next_row_id = std::max(opened.next_row_id, agreed.next_row_id);
  }
  return true;
}

bool Store::readable(const Transaction& t, TableId table) const {
  dannan::contract::Lock lock(_mutex);
  const auto found = _tables.find(table);
  return !t._snapshot || found == _tables.end() || found->second.created <= *t._snapshot;
}

void Store::drop_table(TableId table) {
  dannan::contract::Lock lock(_mutex);
  drop(table);
}

void Store::drop(TableId table) {
  // Every write and locking read holds a lock named for its table.
  const auto prefix = lock_name(table, "");
  for (auto it = _locks.lower_bound(prefix); it != _locks.end() && it->first.starts_with(prefix); ++it) {
    if (it->second.exclusive != 0) _refused[it->second.exclusive].try_emplace(table, Gone::dropped);
    for (const auto holder : it->second.shared) _refused[holder].try_emplace(table, Gone::dropped);
  }
  for (const auto& r : _ranges)
    if (r.table == table) _refused[r.holder].try_emplace(table, Gone::dropped);
  _unread.erase(table);
  _tables.erase(table);
  std::erase_if(_unfolded, [&](const auto& waiting) { return waiting.first == table; });
}

}  // namespace kvasir::txn
