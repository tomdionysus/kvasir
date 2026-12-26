//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/catalog_codec.h"

#include <cstdint>
#include <span>
#include <utility>

#include "dannan/net/codec.h"

namespace kvasir::catalog {

namespace {

constexpr uint8_t database_format = 1;
constexpr uint8_t table_format = 1;

dannan::net::Reader reader_of(const std::string& bytes, uint8_t format) {
  dannan::net::Reader r(std::span(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
  if (const auto found = r.u8(); found != format)
    throw dannan::net::DecodeError("a definition's format is " + std::to_string(format) + ", not " + std::to_string(found));
  return r;
}

std::string taken(dannan::net::Writer& w) {
  const auto bytes = w.take();
  return {bytes.begin(), bytes.end()};
}

// Bounded by the bytes left, so a damaged count allocates nothing it claims.
uint32_t read_count(dannan::net::Reader& r) {
  const auto count = r.u32();
  if (count > r.remaining()) throw dannan::net::DecodeError("a definition claims more than its bytes hold");
  return count;
}

std::string read_string(dannan::net::Reader& r) { return r.string(r.remaining()); }

// A number up to `last`: a flag, or an enumeration's value.
uint8_t read_up_to(dannan::net::Reader& r, uint8_t last) {
  const auto value = r.u8();
  if (value > last) throw dannan::net::DecodeError("a definition holds " + std::to_string(value) + " where the most is " + std::to_string(last));
  return value;
}

bool read_flag(dannan::net::Reader& r) { return read_up_to(r, 1) == 1; }

template <typename Enum>
Enum read_enum(dannan::net::Reader& r, Enum last) {
  return static_cast<Enum>(read_up_to(r, static_cast<uint8_t>(last)));
}

void write_id(dannan::net::Writer& w, txn::TableId id) {
  w.u64(id.high);
  w.u64(id.low);
}

txn::TableId read_id(dannan::net::Reader& r) {
  txn::TableId id;
  id.high = r.u64();
  id.low = r.u64();
  return id;
}

void write_column(dannan::net::Writer& w, const Column& column) {
  w.string(column.name);
  w.u8(static_cast<uint8_t>(column.type.kind));
  w.u32(column.type.length);
  w.u8(column.type.scale);
  w.u8(column.type.is_unsigned);
  w.u8(column.type.zerofill);
  w.string(column.type.charset);
  w.string(column.type.collation);
  w.u8(column.type.states_charset);
  w.u8(column.nullable);
  w.u8(column.auto_increment);
  w.u8(static_cast<uint8_t>(column.default_kind));
  w.string(column.default_value);
  w.u8(column.on_update);
  w.string(column.comment);
}

Column read_column(dannan::net::Reader& r) {
  Column column;
  column.name = read_string(r);
  column.type.kind = read_enum(r, TypeKind::year);
  column.type.length = r.u32();
  column.type.scale = r.u8();
  column.type.is_unsigned = read_flag(r);
  column.type.zerofill = read_flag(r);
  column.type.charset = read_string(r);
  column.type.collation = read_string(r);
  column.type.states_charset = read_flag(r);
  column.nullable = read_flag(r);
  column.auto_increment = read_flag(r);
  column.default_kind = read_enum(r, Column::Default::current_timestamp);
  column.default_value = read_string(r);
  column.on_update = read_flag(r);
  column.comment = read_string(r);
  return column;
}

void write_key(dannan::net::Writer& w, const Key& key) {
  w.u8(static_cast<uint8_t>(key.kind));
  w.string(key.name);
  w.u32(static_cast<uint32_t>(key.parts.size()));
  for (const auto& part : key.parts) {
    w.u32(static_cast<uint32_t>(part.column));
    w.u32(part.prefix);
    w.u8(part.descending);
  }
  w.string(key.comment);
}

Key read_key(dannan::net::Reader& r, size_t columns) {
  Key key;
  key.kind = read_enum(r, Key::Kind::index);
  key.name = read_string(r);
  const auto parts = read_count(r);
  for (uint32_t i = 0; i < parts; ++i) {
    KeyPart part;
    part.column = r.u32();
    if (part.column >= columns) throw dannan::net::DecodeError("a key names a column its table does not have");
    part.prefix = r.u32();
    part.descending = read_flag(r);
    key.parts.push_back(part);
  }
  key.comment = read_string(r);
  return key;
}

}  // namespace

std::string database_key(const std::string& name) { return "d" + name; }

std::string table_key(const TableName& name) { return "t" + name.database + '\0' + name.name; }

bool is_table_key(const std::string& key) noexcept { return key.starts_with('t'); }

std::string encode_database(const Database& database) {
  dannan::net::Writer w;
  w.u8(database_format);
  w.string(database.name);
  w.string(database.charset);
  w.string(database.collation);
  write_id(w, database.id);
  return taken(w);
}

Database decode_database(const std::string& bytes) {
  auto r = reader_of(bytes, database_format);
  Database database;
  database.name = read_string(r);
  database.charset = read_string(r);
  database.collation = read_string(r);
  database.id = read_id(r);
  r.finish();
  return database;
}

std::string encode_table(const Table& table) {
  dannan::net::Writer w;
  w.u8(table_format);
  write_id(w, table.id);
  w.string(table.name);
  w.u32(static_cast<uint32_t>(table.columns.size()));
  for (const auto& column : table.columns) write_column(w, column);
  w.u32(static_cast<uint32_t>(table.keys.size()));
  for (const auto& key : table.keys) write_key(w, key);
  w.string(table.engine);
  w.string(table.charset);
  w.string(table.collation);
  w.u64(table.auto_increment);
  w.string(table.comment);
  return taken(w);
}

Table decode_table(const std::string& bytes) {
  auto r = reader_of(bytes, table_format);
  Table table;
  table.id = read_id(r);
  table.name = read_string(r);
  const auto columns = read_count(r);
  for (uint32_t i = 0; i < columns; ++i) table.columns.push_back(read_column(r));
  const auto keys = read_count(r);
  for (uint32_t i = 0; i < keys; ++i) table.keys.push_back(read_key(r, table.columns.size()));
  table.engine = read_string(r);
  table.charset = read_string(r);
  table.collation = read_string(r);
  table.auto_increment = r.u64();
  table.comment = read_string(r);
  r.finish();
  return table;
}

}  // namespace kvasir::catalog
