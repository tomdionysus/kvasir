//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dannan/contract/thread_safety.h"
#include "kvasir/catalog/table.h"
#include "kvasir/txn/store.h"

// The catalog: the databases and tables, as rows of one table of the store
// (`catalog_table`, laid out by catalog_codec). A change is written by a
// transaction and comes with its commit, as any row does; what is read is the
// latest committed. The catalog keeps no copy to be told of a commit: one whose
// outcome was unknown is settled after its session has gone. Database and table
// names are compared as bytes, case and all, as MySQL compares them with
// lower_case_table_names = 0 (observed on the reference server). The SQL-level
// checks (a name's length and form, a table's definition) are the session's.
//
// Thread safety: safe from any thread. The catalog's lock guards only the
// definitions it has decoded; the store's is taken inside it, never the other
// way round. No operation waits on anything else.
namespace kvasir::catalog {

struct Database {
  std::string name;
  // The defaults its tables take.
  std::string charset;
  std::string collation;
  // Given when it is made, and its own for as long as it lives.
  txn::TableId id = {};
  friend bool operator==(const Database&, const Database&) = default;
};

struct TableName {
  std::string database;
  std::string name;
  friend bool operator==(const TableName&, const TableName&) = default;
  friend auto operator<=>(const TableName&, const TableName&) = default;
};

// The store's table that holds the catalog. No other is given this identity.
inline constexpr txn::TableId catalog_table = 0;

class Catalog {
 public:
  // `new_id` gives what is made its identity.
  Catalog(txn::Store& store, txn::NewId new_id) : _store(store), _new_id(std::move(new_id)) {}

  // What a change came to. Only `done` wrote anything; after `locked` the
  // caller rolls `t` back, waits for `holder` and starts again.
  enum class Changed : uint8_t { done, exists, missing, no_database, locked };
  // Takes the locks the changes below take, for a caller with something to judge
  // first: what is found after `done` cannot change before `t` ends. The name
  // need not be there. A table's is taken with its database's.
  Changed lock_database(txn::Transaction& t, const std::string& name, uint64_t& holder);
  Changed lock_table(txn::Transaction& t, const TableName& name, uint64_t& holder);
  // Each change is written by `t`, a transaction of its own, and is seen by
  // nobody before its commit.
  Changed create_database(txn::Transaction& t, Database database, uint64_t& holder);
  // Gives the database of that name these defaults; it keeps its identity, and its
  // tables their defaults.
  Changed alter_database(txn::Transaction& t, Database database, uint64_t& holder);
  // Its tables go with it; `tables` is set to how many.
  Changed drop_database(txn::Transaction& t, const std::string& name, size_t& tables, uint64_t& holder);
  // Adds the table to the database, giving it its identity. The database's row is
  // written too, as it was: a DROP DATABASE elsewhere cannot commit beside it.
  Changed create_table(txn::Transaction& t, const std::string& database, Table table, uint64_t& holder);
  // Drops the tables named, all or none; `missing` is set to those not found,
  // in the order given. With `if_exists` the ones found are dropped all the
  // same.
  Changed drop_tables(txn::Transaction& t, const std::vector<TableName>& names, bool if_exists, std::vector<TableName>& missing, uint64_t& holder);
  // Makes the table anew, as another of the same definition: a new identity, and
  // AUTO_INCREMENT from 1.
  Changed truncate_table(txn::Transaction& t, const TableName& name, uint64_t& holder);

  // A read that finds nothing succeeds with nothing.
  std::optional<Database> database(const std::string& name) const;
  // Every database's name, in byte order.
  std::vector<std::string> database_names() const;
  std::optional<Table> table(const TableName& name) const;
  // The database's tables' names in byte order; nothing when there is no
  // such database.
  std::optional<std::vector<std::string>> table_names(const std::string& database) const;

 private:
  struct Decoded {
    uint64_t stamp = 0;
    Table table;
  };
  // Writes the table under a new identity, and makes its rows.
  bool write_new(txn::Transaction& t, const std::string& key, Table table, bool replaces, uint64_t& holder);
  bool remove_table(txn::Transaction& t, const TableName& name, txn::TableId id, uint64_t& holder);

  txn::Store& _store;
  const txn::NewId _new_id;
  mutable dannan::contract::Mutex _mutex;
  // By the table's key, each good while its row's stamp is the one it had.
  mutable std::map<std::string, Decoded> _decoded DANNAN_GUARDED_BY(_mutex);
};

}  // namespace kvasir::catalog
