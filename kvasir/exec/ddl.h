//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <string>
#include <vector>

#include "kvasir/catalog/table.h"
#include "kvasir/exec/expression.h"
#include "kvasir/exec/variables.h"
#include "kvasir/sql/ast.h"

// CREATE TABLE's checks and what a table's columns report, as MySQL 8.4.13
// makes and reports them (observed 2026-11-16): the data types with their
// limits and MySQL's deprecation warnings, NULL and DEFAULT, AUTO_INCREMENT,
// keys and their names, the 3,072-byte key and 65,535-byte row limits, and
// the engine. Text columns take utf8mb4, utf8mb3 or binary; the rest of
// MySQL's character sets are refused as not yet converted.
namespace kvasir::exec {

struct TableContext {
  // Where it goes, as named in errors and warnings.
  std::string database;
  // The database's defaults.
  std::string charset;
  std::string collation;
  // sql_mode's NO_ENGINE_SUBSTITUTION.
  bool no_engine_substitution = true;
  // For DEFAULT's literals.
  EvalSettings eval;
};

// A table's name as CREATE TABLE checks it: 1059 past 64 characters, 1103
// for an empty one or one ending in a space.
void check_table_name(const std::string& name);

// 1302, two options of CREATE that cannot both hold.
SqlError conflicting(const std::string& first, const std::string& second);

// Reads one CHARACTER SET or COLLATE option of CREATE DATABASE, ALTER DATABASE
// or CREATE TABLE as MySQL does (observed): its warning added, held against
// `chosen`, what the options before it gave (null for none), which it then
// replaces. Throws SqlError for one unknown (1115, 1273) or in conflict (1302,
// 1253).
void read_charset_option(const sql::DatabaseOption& option, const CollationInfo*& chosen, std::vector<Warning>& warnings);

// What MySQL does as it reads the columns' types and the table's options,
// whether or not the table is then made: their deprecations, and the character
// sets and collations they name looked up. Returns the collation the table's
// options give, null for none. Throws SqlError as read_charset_option does.
const CollationInfo* read_definition(const sql::CreateTable& spec, std::vector<Warning>& warnings);

// The table the definition makes, its warnings and notes added; `given` is what
// read_definition returned. Throws SqlError for a definition MySQL refuses.
catalog::Table define_table(const sql::CreateTable& spec, const CollationInfo* given, const TableContext& context, std::vector<Warning>& warnings);

// What a table's column reports as a result column, its keys in its flags:
// text in the results' collation, at `result_max_bytes` a character.
ResultType column_result_type(const catalog::Table& table, size_t column, const EvalSettings& eval);

// The id of a column's own collation (0 for a column that is not text).
uint16_t column_collation_id(const catalog::Column& column);

}  // namespace kvasir::exec
