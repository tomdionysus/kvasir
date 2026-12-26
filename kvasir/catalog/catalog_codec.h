//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <string>

#include "kvasir/catalog/catalog.h"
#include "kvasir/catalog/table.h"

// The catalog as rows of a table of its own (TODO/2026-12-24-storage-design.md,
// "DDL as commits"): a row for each database, under its name, and one for each table,
// under its database's name and its own.
namespace kvasir::catalog {

std::string database_key(const std::string& name);
// No name holds a NUL, so one ends the database's.
std::string table_key(const TableName& name);
// The unique name a table's row holds for its id, so that two nodes creating at
// once never commit two tables with one.
std::string id_name(txn::TableId id);
bool is_table_key(const std::string& key) noexcept;

std::string encode_database(const Database& database);
std::string encode_table(const Table& table);
// Throw dannan::net::DecodeError for bytes that are not one.
Database decode_database(const std::string& bytes);
Table decode_table(const std::string& bytes);

}  // namespace kvasir::catalog
