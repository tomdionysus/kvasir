//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/catalog.h"

#include <algorithm>
#include <utility>

#include "kvasir/catalog/catalog_codec.h"

namespace kvasir::catalog {

namespace {

using Inserted = txn::Store::Inserted;
using LockMode = txn::Store::LockMode;

txn::Row row_of(std::string definition) { return {std::move(definition)}; }

}  // namespace

Catalog::Changed Catalog::lock_database(txn::Transaction& t, const std::string& name, uint64_t& holder) {
  return _store.lock_rows(t, catalog_table, {database_key(name)}, LockMode::exclusive, &holder) ? Changed::done : Changed::locked;
}

Catalog::Changed Catalog::lock_table(txn::Transaction& t, const TableName& name, uint64_t& holder) {
  return _store.lock_rows(t, catalog_table, {database_key(name.database), table_key(name)}, LockMode::exclusive, &holder) ? Changed::done : Changed::locked;
}

Catalog::Changed Catalog::create_database(txn::Transaction& t, const Database& database, uint64_t& holder) {
  std::string duplicate;
  switch (_store.insert(t, catalog_table, database_key(database.name), {}, row_of(encode_database(database)), &duplicate, &holder)) {
    case Inserted::inserted:
      return Changed::done;
    case Inserted::duplicate:
      return Changed::exists;
    case Inserted::locked:
      break;
  }
  return Changed::locked;
}

Catalog::Changed Catalog::alter_database(txn::Transaction& t, const Database& database, uint64_t& holder) {
  const auto key = database_key(database.name);
  if (lock_database(t, database.name, holder) == Changed::locked) return Changed::locked;
  if (!_store.latest(catalog_table, key)) return Changed::missing;
  if (const auto names = table_names(database.name))
    for (const auto& each : *names)
      if (const auto found = table({database.name, each}); found && !_store.close_table(t, found->id, &holder)) return Changed::locked;
  std::string duplicate;
  if (_store.update(t, catalog_table, key, key, {}, row_of(encode_database(database)), &duplicate, &holder) != Inserted::inserted) return Changed::locked;
  return Changed::done;
}

Catalog::Changed Catalog::drop_database(txn::Transaction& t, const std::string& name, size_t& tables, uint64_t& holder) {
  tables = 0;
  const auto key = database_key(name);
  // Its row is held from here on, so no table is added to it meanwhile.
  if (lock_database(t, name, holder) == Changed::locked) return Changed::locked;
  const auto names = table_names(name);
  if (!names) return Changed::missing;
  std::vector<std::string> keys;
  for (const auto& each : *names) keys.push_back(table_key({name, each}));
  if (!_store.lock_rows(t, catalog_table, keys, LockMode::exclusive, &holder)) return Changed::locked;
  // All closed before any is removed: a wait leaves nothing half done.
  for (const auto& each : *names)
    if (const auto found = table({name, each}); found && !_store.close_table(t, found->id, &holder)) return Changed::locked;
  for (const auto& each : *names) {
    const auto found = table({name, each});
    // Dropped before its row was locked.
    if (!found) continue;
    if (!remove_table(t, {name, each}, found->id, holder)) return Changed::locked;
    ++tables;
  }
  return _store.remove(t, catalog_table, key, &holder) ? Changed::done : Changed::locked;
}

Catalog::Changed Catalog::create_table(txn::Transaction& t, const std::string& database, Table table, uint64_t& holder) {
  const auto held_in = database_key(database);
  const auto key = table_key({database, table.name});
  if (lock_table(t, {database, table.name}, holder) == Changed::locked) return Changed::locked;
  const auto row = _store.latest(catalog_table, held_in);
  if (!row) return Changed::no_database;
  if (_store.latest(catalog_table, key)) return Changed::exists;
  std::string duplicate;
  if (_store.update(t, catalog_table, held_in, held_in, {}, row->row, &duplicate, &holder) != Inserted::inserted) return Changed::locked;
  return write_new(t, key, std::move(table), false, holder) ? Changed::done : Changed::locked;
}

Catalog::Changed Catalog::drop_tables(txn::Transaction& t, const std::vector<TableName>& names, bool if_exists, std::vector<TableName>& missing,
                                      uint64_t& holder) {
  missing.clear();
  std::vector<std::string> keys;
  for (const auto& name : names) keys.push_back(table_key(name));
  std::sort(keys.begin(), keys.end());
  if (!_store.lock_rows(t, catalog_table, keys, LockMode::exclusive, &holder)) return Changed::locked;
  std::vector<std::pair<TableName, uint64_t>> found;
  for (const auto& name : names) {
    if (const auto held = table(name))
      found.emplace_back(name, held->id);
    else
      missing.push_back(name);
  }
  // One at a time in the order of their names, whatever order they were given
  // in, and before one that is missing is told of (observed).
  auto closing = found;
  std::sort(closing.begin(), closing.end(), [](const auto& a, const auto& b) { return table_key(a.first) < table_key(b.first); });
  for (const auto& [name, id] : closing)
    if (!_store.close_table(t, id, &holder)) return Changed::locked;
  if (!missing.empty() && !if_exists) return Changed::missing;
  for (const auto& [name, id] : found)
    if (!remove_table(t, name, id, holder)) return Changed::locked;
  return Changed::done;
}

Catalog::Changed Catalog::truncate_table(txn::Transaction& t, const TableName& name, uint64_t& holder) {
  const auto key = table_key(name);
  if (!_store.lock_rows(t, catalog_table, {key}, LockMode::exclusive, &holder)) return Changed::locked;
  auto held = table(name);
  if (!held) return Changed::missing;
  if (!_store.close_table(t, held->id, &holder)) return Changed::locked;
  _store.unmake_table(t, held->id, catalog_table, id_name(held->id));
  held->auto_increment = 1;
  return write_new(t, key, std::move(*held), true, holder) ? Changed::done : Changed::locked;
}

bool Catalog::write_new(txn::Transaction& t, const std::string& key, Table table, bool replaces, uint64_t& holder) {
  for (;;) {
    table.id = _store.reserve_auto(catalog_table, 1, 1);
    const auto name = id_name(table.id);
    std::string duplicate;
    auto row = row_of(encode_table(table));
    const auto wrote = replaces ? _store.update(t, catalog_table, key, key, {name}, std::move(row), &duplicate, &holder)
                                : _store.insert(t, catalog_table, key, {name}, std::move(row), &duplicate, &holder);
    if (wrote == Inserted::locked) return false;
    // The id is another node's table's, whose commit reached here before its
    // counter did: the next.
    if (wrote == Inserted::duplicate) continue;
    _store.make_table(t, table.id, catalog_table, name);
    return true;
  }
}

bool Catalog::remove_table(txn::Transaction& t, const TableName& name, uint64_t id, uint64_t& holder) {
  if (!_store.remove(t, catalog_table, table_key(name), &holder)) return false;
  _store.unmake_table(t, id, catalog_table, id_name(id));
  return true;
}

std::optional<Table> Catalog::table(const TableName& name) const {
  const auto key = table_key(name);
  dannan::contract::Lock lock(_mutex);
  const auto it = _decoded.find(key);
  const auto found = _store.latest(catalog_table, key, it == _decoded.end() ? 0 : it->second.stamp);
  if (!found) {
    if (it != _decoded.end()) _decoded.erase(it);
    return std::nullopt;
  }
  if (it != _decoded.end() && it->second.stamp == found->stamp) return it->second.table;
  // Those of tables dropped and never asked for since are let go here.
  if (_decoded.size() > _store.keys(catalog_table))
    std::erase_if(_decoded, [&](const auto& d) { return !_store.latest(catalog_table, d.first, d.second.stamp); });
  auto& decoded = _decoded[key];
  decoded = {found->stamp, decode_table(found->row.at(0).value())};
  return decoded.table;
}

std::optional<std::vector<std::string>> Catalog::table_names(const std::string& database) const {
  if (!_store.latest(catalog_table, database_key(database))) return std::nullopt;
  const auto prefix = table_key({database, ""});
  auto names = _store.latest_keys(catalog_table, prefix);
  for (auto& name : names) name.erase(0, prefix.size());
  return names;
}

std::optional<Database> Catalog::database(const std::string& name) const {
  const auto found = _store.latest(catalog_table, database_key(name));
  if (!found) return std::nullopt;
  return decode_database(found->row.at(0).value());
}

std::vector<std::string> Catalog::database_names() const {
  const auto prefix = database_key("");
  auto names = _store.latest_keys(catalog_table, prefix);
  for (auto& name : names) name.erase(0, prefix.size());
  return names;
}

}  // namespace kvasir::catalog
