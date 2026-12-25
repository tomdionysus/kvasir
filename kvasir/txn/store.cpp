//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/store.h"

#include <algorithm>
#include <utility>

namespace kvasir::txn {

std::string Store::lock_name(uint64_t table, const std::string& name) { return std::to_string(table) + ":" + name; }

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

bool Store::fold(uint64_t table, const std::string& key, const std::vector<uint64_t>& live) {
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

void Store::fold_written(const std::vector<std::pair<uint64_t, std::string>>& written) {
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

size_t Store::versions(uint64_t table) const {
  dannan::contract::Lock lock(_mutex);
  size_t n = 0;
  if (const auto found = _tables.find(table); found != _tables.end())
    for (const auto& [key, versions] : found->second.by_key) n += versions.size();
  return n;
}

size_t Store::keys(uint64_t table) const {
  dannan::contract::Lock lock(_mutex);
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
  give_up_uses(t, 0);
  for (const auto table : t._closed) {
    const auto it = _users.find(table);
    it->second.closed_by = 0;
    if (it->second.users.empty()) _users.erase(it);
  }
  t._closed.clear();
  _victims.erase(t._id);
  _snapshots.erase(t._id);
  _refused.erase(t._id);
}

bool Store::give_up_uses(Transaction& t, size_t count) {
  const bool any = t._uses.size() > count;
  while (t._uses.size() > count) {
    const auto table = t._uses.back().table;
    t._uses.pop_back();
    if (std::any_of(t._uses.begin(), t._uses.end(), [&](const auto& u) { return u.table == table; })) continue;
    const auto it = _users.find(table);
    it->second.users.erase(t._id);
    if (it->second.users.empty() && it->second.closed_by == 0) _users.erase(it);
  }
  return any;
}

bool Store::holds_anything(uint64_t holder) const {
  for (const auto& [name, h] : _locks)
    if (h.exclusive == holder || h.shared.contains(holder)) return true;
  for (const auto& [table, u] : _users)
    if (u.closed_by == holder || u.users.contains(holder)) return true;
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

std::optional<uint64_t> Store::range_holder(const Transaction& t, uint64_t table, const std::string& key) const {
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

std::vector<uint64_t> Store::waited_for(uint64_t waiter, uint64_t holder) const {
  std::vector<uint64_t> all{holder};
  for (const auto& [table, u] : _users)
    if (u.closed_by == waiter)
      for (const auto user : u.users)
        if (user != waiter && user != holder) all.push_back(user);
  return all;
}

std::optional<uint64_t> Store::circle(uint64_t waiter, uint64_t holder) const {
  std::vector<uint64_t> next = waited_for(waiter, holder);
  std::set<uint64_t> seen;
  while (!next.empty()) {
    const auto at = next.back();
    next.pop_back();
    if (!seen.insert(at).second) continue;
    const auto wait = _waits.find(at);
    if (wait == _waits.end()) continue;
    for (const auto after : waited_for(at, wait->second.holder)) {
      if (after == waiter) return at;
      next.push_back(after);
    }
  }
  return std::nullopt;
}

Store::Wait Store::wait(uint64_t waiter, uint64_t holder, std::function<void()> wake) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    if (!holds_anything(holder)) return Wait::free;
    if (holder == waiter) return Wait::deadlock;
    const auto uses_any = [&](uint64_t id) { return std::any_of(_users.begin(), _users.end(), [&](const auto& u) { return u.second.users.contains(id); }); };
    const bool closing = std::any_of(_users.begin(), _users.end(), [&](const auto& u) { return u.second.closed_by == waiter; });
    std::vector<std::pair<uint64_t, Waiting>> victims;
    while (const auto last = circle(waiter, holder)) {
      // One that uses tables and waits for a change to a definition waits to
      // use one more, and will ask for it again.
      const auto wait = _waits.find(*last);
      if (!closing || wait->second.holder != waiter || !uses_any(*last)) {
        // Ending the others would not help: they wait on.
        for (auto& [id, waiting] : victims) _waits[id] = std::move(waiting);
        return Wait::deadlock;
      }
      victims.emplace_back(*last, std::move(wait->second));
      _waits.erase(wait);
    }
    for (auto& [id, waiting] : victims) {
      _victims.insert(id);
      wakes.push_back(std::move(waiting.wake));
    }
    _waits[waiter] = {holder, std::move(wake)};
  }
  for (auto& w : wakes) w();
  return Wait::waiting;
}

Store::Used Store::use_table(Transaction& t, uint64_t table, Use use, size_t before, uint64_t* holder) {
  std::vector<std::function<void()>> wakes;
  auto answer = Used::used;
  {
    dannan::contract::Lock lock(_mutex);
    bool reads = false, writes = false, read_before = false;
    for (size_t i = 0; i < t._uses.size(); ++i) {
      if (t._uses[i].table != table) continue;
      reads = true;
      writes = writes || t._uses[i].write;
      read_before = read_before || i < before;
    }
    const auto it = _users.find(table);
    const uint64_t closed_by = it == _users.end() ? 0 : it->second.closed_by;
    const bool covered = use == Use::read ? reads : writes;
    if (covered) return Used::used;
    if (closed_by != 0 && closed_by != t._id) {
      answer = read_before || _victims.contains(t._id) ? Used::deadlock : Used::closed;
      if (holder) *holder = closed_by;
      if (give_up_uses(t, before)) wakes = waking(t._id);
    } else {
      _victims.erase(t._id);
      t._uses.push_back({table, use == Use::write});
      _users[table].users.insert(t._id);
    }
  }
  for (auto& wake : wakes) wake();
  return answer;
}

size_t Store::uses(const Transaction& t) const {
  dannan::contract::Lock lock(_mutex);
  return t._uses.size();
}

bool Store::close_table(Transaction& t, uint64_t table, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
  auto& u = _users[table];
  if (u.closed_by != 0 && u.closed_by != t._id) {
    if (holder) *holder = u.closed_by;
    return false;
  }
  u.closed_by = t._id;
  t._closed.insert(table);
  for (const auto user : u.users)
    if (user != t._id) {
      if (holder) *holder = user;
      return false;
    }
  return true;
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

void Store::settle(Transaction& t, std::vector<AgreedRow> rows, std::vector<AgreedName> names, const std::vector<Counters>& counters) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    forget_dropped(t);
    std::vector<std::pair<uint64_t, std::string>> written;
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
    // A table is made if its name was read as held, dropped if as free, and
    // otherwise stays as it was.
    std::erase_if(t._table_changes, [&](const auto& change) {
      const auto read =
          std::find_if(names.begin(), names.end(), [&](const AgreedName& n) { return n.table == change.second.held_in && n.name == change.second.name; });
      return read == names.end() || read->key.has_value() != change.second.made;
    });
    change_tables(t, at);
    release(t);
    fold_written(written);
    wakes = waking(t._id);
    _waits.erase(t._id);
  }
  for (auto& wake : wakes) wake();
}

void Store::forget_dropped(Transaction& t) {
  if (const auto dropped = _refused.find(t._id); dropped != _refused.end())
    for (const auto table : dropped->second) t._writes.erase(table);
}

void Store::apply(Transaction& t, std::optional<uint64_t> stamp) {
  forget_dropped(t);
  std::vector<std::pair<uint64_t, std::string>> written;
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
  for (const auto& [table, change] : t._table_changes) {
    if (change.made) {
      _tables[table].created = at;
    } else {
      drop(table);
    }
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

Store::Place Store::savepoint(Transaction& t) {
  dannan::contract::Lock lock(_mutex);
  // The undo of the statement before the first savepoint is of no more use.
  if (!t._savepoints) t._undo.clear();
  t._savepoints = true;
  t._statement_start = t._undo.size();
  t._statement_locks.clear();
  t._statement_ranges.clear();
  return {t._undo.size(), t._uses.size()};
}

void Store::rollback_to(Transaction& t, Place place) {
  std::vector<std::function<void()>> wakes;
  {
    dannan::contract::Lock lock(_mutex);
    undo_writes(t, place.undo);
    t._statement_start = t._undo.size();
    t._statement_locks.clear();
    t._statement_ranges.clear();
    if (give_up_uses(t, place.uses)) wakes = waking(t._id);
  }
  for (auto& wake : wakes) wake();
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

bool Store::exists(const Transaction& t, uint64_t table, const Rows& rows, const std::string& key) const {
  if (const auto own = t._writes.find(table); own != t._writes.end())
    if (const auto p = own->second.find(key); p != own->second.end()) return p->second.row.has_value();
  const auto found = rows.by_key.find(key);
  return found != rows.by_key.end() && found->second.back().row.has_value();
}

std::optional<std::string> Store::unique_holder(const Transaction& t, uint64_t table, const Rows& rows, const std::string& name, const std::string& except,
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

bool Store::lock_rows(Transaction& t, uint64_t table, const std::vector<std::string>& keys, LockMode mode, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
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

bool Store::held_by_other(const Transaction& t, uint64_t table, const std::string& key, LockMode mode) {
  dannan::contract::Lock lock(_mutex);
  return conflicting(t, lock_name(table, "k" + key), mode).has_value();
}

bool Store::lock_range(Transaction& t, uint64_t table, const KeyRange& range, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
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

void Store::write(Transaction& t, uint64_t table, const std::string& key, Transaction::Pending pending) {
  auto& writes = t._writes[table];
  std::optional<Transaction::Pending> before;
  if (const auto p = writes.find(key); p != writes.end()) before = p->second;
  t._undo.push_back({table, key, std::move(before)});
  writes[key] = std::move(pending);
}

Store::Inserted Store::insert(Transaction& t, uint64_t table, const std::string& key, const std::vector<std::string>& unique, Row row,
                              std::string* duplicate_of, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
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

Store::Inserted Store::update(Transaction& t, uint64_t table, const std::string& key, const std::string& new_key, const std::vector<std::string>& unique,
                              Row row, std::string* duplicate_of, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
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

bool Store::remove(Transaction& t, uint64_t table, const std::string& key, uint64_t* holder) {
  dannan::contract::Lock lock(_mutex);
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

std::optional<Store::Latest> Store::latest(uint64_t table, const std::string& key, uint64_t known) const {
  dannan::contract::Lock lock(_mutex);
  const auto held = _tables.find(table);
  if (held == _tables.end()) return std::nullopt;
  const auto found = held->second.by_key.find(key);
  if (found == held->second.by_key.end() || !found->second.back().row) return std::nullopt;
  const auto& version = found->second.back();
  return Latest{version.stamp, version.stamp == known ? Row{} : *version.row};
}

std::vector<std::string> Store::latest_keys(uint64_t table, const std::string& prefix) const {
  dannan::contract::Lock lock(_mutex);
  std::vector<std::string> keys;
  const auto held = _tables.find(table);
  if (held == _tables.end()) return keys;
  const auto& rows = held->second.by_key;
  for (auto it = rows.lower_bound(prefix); it != rows.end() && it->first.starts_with(prefix); ++it)
    if (it->second.back().row) keys.push_back(it->first);
  return keys;
}

std::vector<Row> Store::rows(Transaction& t, uint64_t table) {
  dannan::contract::Lock lock(_mutex);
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

std::vector<Store::Keyed> Store::current(Transaction& t, uint64_t table) {
  dannan::contract::Lock lock(_mutex);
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

uint64_t Store::reserve_auto(uint64_t table, uint64_t start, uint64_t count) {
  dannan::contract::Lock lock(_mutex);
  auto& rows = _tables[table];
  if (rows.next_auto < start) rows.next_auto = start;
  const uint64_t first = rows.next_auto;
  rows.next_auto += count;
  return first;
}

void Store::saw_auto(uint64_t table, uint64_t start, uint64_t value) {
  dannan::contract::Lock lock(_mutex);
  auto& rows = _tables[table];
  if (rows.next_auto < start) rows.next_auto = start;
  if (value >= rows.next_auto) rows.next_auto = value + 1;
}

uint64_t Store::next_auto(uint64_t table, uint64_t start) const {
  dannan::contract::Lock lock(_mutex);
  const auto found = _tables.find(table);
  return found == _tables.end() ? start : std::max(found->second.next_auto, start);
}

uint64_t Store::next_row_id(uint64_t table) {
  dannan::contract::Lock lock(_mutex);
  return _tables[table].next_row_id++;
}

void Store::make_table(Transaction& t, uint64_t table, uint64_t held_in, std::string name) {
  dannan::contract::Lock lock(_mutex);
  t._table_changes[table] = {true, held_in, std::move(name)};
}

void Store::unmake_table(Transaction& t, uint64_t table, uint64_t held_in, std::string name) {
  dannan::contract::Lock lock(_mutex);
  t._table_changes[table] = {false, held_in, std::move(name)};
}

void Store::create_table(uint64_t table) {
  dannan::contract::Lock lock(_mutex);
  _tables[table].created = ++_last_commit;
}

void Store::open_table(uint64_t table, std::vector<AgreedRow> rows, std::vector<AgreedName> names, const std::vector<Counters>& counters) {
  dannan::contract::Lock lock(_mutex);
  auto& opened = _tables[table];
  opened.created = ++_last_commit;
  for (auto& agreed : rows)
    if (agreed.row) opened.by_key[agreed.key].push_back({opened.created, agreed.stamp, std::move(agreed.row), std::move(agreed.unique)});
  for (auto& agreed : names)
    if (agreed.key) opened.unique[agreed.name] = {std::move(*agreed.key), agreed.stamp};
  for (const auto& agreed : counters) {
    opened.next_auto = std::max(opened.next_auto, agreed.next_auto);
    opened.next_row_id = std::max(opened.next_row_id, agreed.next_row_id);
  }
}

bool Store::readable(const Transaction& t, uint64_t table) const {
  dannan::contract::Lock lock(_mutex);
  const auto found = _tables.find(table);
  return !t._snapshot || found == _tables.end() || found->second.created <= *t._snapshot;
}

void Store::drop_table(uint64_t table) {
  dannan::contract::Lock lock(_mutex);
  drop(table);
}

void Store::drop(uint64_t table) {
  // Every write and locking read holds a lock named for its table.
  const auto prefix = lock_name(table, "");
  for (auto it = _locks.lower_bound(prefix); it != _locks.end() && it->first.starts_with(prefix); ++it) {
    if (it->second.exclusive != 0) _refused[it->second.exclusive].insert(table);
    for (const auto holder : it->second.shared) _refused[holder].insert(table);
  }
  for (const auto& r : _ranges)
    if (r.table == table) _refused[r.holder].insert(table);
  _tables.erase(table);
  std::erase_if(_unfolded, [&](const auto& waiting) { return waiting.first == table; });
}

}  // namespace kvasir::txn
