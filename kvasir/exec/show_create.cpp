//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/show_create.h"

#include <algorithm>
#include <string_view>
#include <vector>

#include "kvasir/exec/information_schema.h"
#include "kvasir/exec/utf8.h"
#include "kvasir/exec/variables.h"

namespace kvasir::exec {

namespace {

using catalog::Column;
using catalog::Key;
using catalog::TypeKind;

std::string quoted_name(std::string_view name) {
  std::string out = "`";
  for (const char ch : name) {
    if (ch == '`') out += '`';
    out += ch;
  }
  return out + "`";
}

// A quote is doubled; a backslash, a newline, a carriage return and a NUL are
// escaped (observed: a tab and 1A stand as they are).
std::string quoted_text(std::string_view text) {
  std::string out = "'";
  for (const char ch : text) {
    switch (ch) {
      case '\'':
        out += "''";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\0':
        out += "\\0";
        break;
      default:
        out += ch;
    }
  }
  return out + "'";
}

// Bytes that are not utf8mb3 text are written in hexadecimal (observed: a
// four-byte character is among them).
std::string quoted_bytes(std::string_view bytes) {
  bool text = true;
  for (size_t at = 0; text && at < bytes.size();) {
    const size_t length = utf8::decode(bytes, at).second;
    text = length != 0 && length <= 3;
    at += length;
  }
  if (text) return quoted_text(bytes);
  constexpr std::string_view digits = "0123456789ABCDEF";
  std::string out = "0x";
  for (const char ch : bytes) {
    const auto byte = static_cast<uint8_t>(ch);
    out += digits[byte >> 4];
    out += digits[byte & 0xf];
  }
  return out;
}

// Whether a default collation is stated: utf8mb4's always, for its default
// has changed between versions; another set's only when it is not its default.
bool states_collation(const std::string& charset, const std::string& collation) {
  const auto* usual = default_collation(charset);
  return charset == "utf8mb4" || !usual || usual->name != collation;
}

std::string column_text(const Column& column, const catalog::Table& table) {
  const auto& type = column.type;
  std::string out = quoted_name(column.name) + " " + column_type(type);
  if (catalog::is_text(type.kind)) {
    if (type.states_charset || type.collation != table.collation) {
      out += " CHARACTER SET " + type.charset + " COLLATE " + type.collation;
    } else if (const auto* usual = default_collation(type.charset); !usual || usual->name != type.collation) {
      out += " COLLATE " + type.collation;
    }
  }
  if (!column.nullable)
    out += " NOT NULL";
  else if (type.kind == TypeKind::timestamp)
    out += " NULL";
  const std::string now = "CURRENT_TIMESTAMP" + (type.scale ? "(" + std::to_string(type.scale) + ")" : std::string());
  switch (column.default_kind) {
    case Column::Default::value:
      out += " DEFAULT " + (catalog::is_binary(type.kind) ? quoted_bytes(column.default_value) : quoted_text(column.default_value));
      break;
    case Column::Default::current_timestamp:
      out += " DEFAULT " + now;
      break;
    case Column::Default::none:
    case Column::Default::null:
      if (column.nullable && !catalog::is_blob(type.kind)) out += " DEFAULT NULL";
      break;
  }
  if (column.on_update) out += " ON UPDATE " + now;
  if (column.auto_increment) out += " AUTO_INCREMENT";
  if (!column.comment.empty()) out += " COMMENT " + quoted_text(column.comment);
  return out;
}

std::string key_text(const Key& key, const catalog::Table& table) {
  std::string out;
  switch (key.kind) {
    case Key::Kind::primary:
      out = "PRIMARY KEY";
      break;
    case Key::Kind::unique:
      out = "UNIQUE KEY " + quoted_name(key.name);
      break;
    case Key::Kind::index:
      out = "KEY " + quoted_name(key.name);
      break;
  }
  out += " (";
  for (size_t i = 0; i < key.parts.size(); ++i) {
    const auto& part = key.parts[i];
    if (i) out += ",";
    out += quoted_name(table.columns[part.column].name);
    if (part.prefix) out += "(" + std::to_string(part.prefix) + ")";
    if (part.descending) out += " DESC";
  }
  out += ")";
  if (!key.comment.empty()) out += " COMMENT " + quoted_text(key.comment);
  return out;
}

// Where MySQL lists a key: the primary key, then the unique keys that could
// serve as one, those with a prefix after them, those with a nullable column,
// and the rest (observed).
int key_rank(const Key& key, const catalog::Table& table) {
  if (key.kind == Key::Kind::primary) return 0;
  if (key.kind == Key::Kind::index) return 4;
  if (std::any_of(key.parts.begin(), key.parts.end(), [&](const auto& part) { return table.columns[part.column].nullable; })) return 3;
  return std::any_of(key.parts.begin(), key.parts.end(), [](const auto& part) { return part.prefix != 0; }) ? 2 : 1;
}

}  // namespace

std::string create_database_text(const catalog::Database& database, bool if_not_exists) {
  std::string out = "CREATE DATABASE ";
  if (if_not_exists) out += "/*!32312 IF NOT EXISTS*/ ";
  out += quoted_name(database.name) + " /*!40100 DEFAULT CHARACTER SET " + database.charset;
  if (states_collation(database.charset, database.collation)) out += " COLLATE " + database.collation;
  return out + " */ /*!80016 DEFAULT ENCRYPTION='N' */";
}

std::string create_table_text(const catalog::Table& table, uint64_t next_auto) {
  std::string out = "CREATE TABLE " + quoted_name(table.name) + " (";
  std::string separator = "\n  ";
  for (const auto& column : table.columns) {
    out += separator + column_text(column, table);
    separator = ",\n  ";
  }
  std::vector<const Key*> keys;
  for (const auto& key : table.keys) keys.push_back(&key);
  std::stable_sort(keys.begin(), keys.end(), [&](const Key* a, const Key* b) { return key_rank(*a, table) < key_rank(*b, table); });
  for (const auto* key : keys) out += separator + key_text(*key, table);
  out += "\n) ENGINE=" + table.engine;
  const bool counts = std::any_of(table.columns.begin(), table.columns.end(), [](const auto& column) { return column.auto_increment; });
  if (counts && next_auto > 1) out += " AUTO_INCREMENT=" + std::to_string(next_auto);
  out += " DEFAULT CHARSET=" + table.charset;
  if (states_collation(table.charset, table.collation)) out += " COLLATE=" + table.collation;
  if (!table.comment.empty()) out += " COMMENT=" + quoted_text(table.comment);
  return out;
}

}  // namespace kvasir::exec
