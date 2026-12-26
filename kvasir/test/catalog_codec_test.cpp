//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/catalog_codec.h"

#include <gtest/gtest.h>

#include <string>

#include "dannan/net/codec.h"

namespace kvasir::catalog {
namespace {

// No member is at its default, so one left out of the encoding is missed.
Table full() {
  Table table;
  table.id = 1ull << 40;
  table.name = "t";
  Column a;
  a.name = "a";
  a.type = {TypeKind::decimal, 65, 30, true, true, "utf8mb4", "utf8mb4_bin", true};
  a.nullable = false;
  a.auto_increment = true;
  a.default_kind = Column::Default::value;
  a.default_value = std::string("0\0x", 3);
  a.on_update = true;
  a.comment = "first";
  Column b;
  b.name = "b";
  b.type.kind = TypeKind::year;
  b.default_kind = Column::Default::current_timestamp;
  table.columns = {a, b};
  table.keys = {Key{Key::Kind::primary, "PRIMARY", {{1, 0, false}, {0, 7, true}}, "key"}, Key{Key::Kind::index, "i", {{1, 0, false}}, ""}};
  table.engine = "MyISAM";
  table.charset = "latin1";
  table.collation = "latin1_bin";
  table.auto_increment = 1ull << 63;
  table.comment = "table";
  return table;
}

TEST(CatalogCodec, ADefinitionComesBackAsItWas) {
  EXPECT_EQ(decode_table(encode_table(full())), full());
  EXPECT_EQ(decode_table(encode_table({})), Table{});
  const Database database{"d", "latin1", "latin1_bin", {5, 6}};
  EXPECT_EQ(decode_database(encode_database(database)), database);
}

TEST(CatalogCodec, DamagedBytesAreRefused) {
  const auto table = encode_table(full());
  for (size_t n = 0; n < table.size(); ++n) EXPECT_THROW(decode_table(table.substr(0, n)), dannan::net::DecodeError) << n;
  EXPECT_THROW(decode_table(table + "x"), dannan::net::DecodeError);
  const auto database = encode_database({"d", "latin1", "latin1_bin"});
  for (size_t n = 0; n < database.size(); ++n) EXPECT_THROW(decode_database(database.substr(0, n)), dannan::net::DecodeError) << n;
  EXPECT_THROW(decode_database(database + "x"), dannan::net::DecodeError);
  auto format = table;
  format[0] = 9;
  EXPECT_THROW(decode_table(format), dannan::net::DecodeError);
  // A key on a column that is not there, and a type that is not one.
  auto beyond = full();
  beyond.keys[1].parts[0].column = 2;
  EXPECT_THROW(decode_table(encode_table(beyond)), dannan::net::DecodeError);
  auto kind = full();
  kind.columns[1].type.kind = static_cast<TypeKind>(static_cast<uint8_t>(TypeKind::year) + 1);
  EXPECT_THROW(decode_table(encode_table(kind)), dannan::net::DecodeError);
}

// Names that run together are not one name, and a database is no table.
TEST(CatalogCodec, NoTwoNamesShareAKey) {
  EXPECT_NE(table_key({"a", "bc"}), table_key({"ab", "c"}));
  EXPECT_NE(table_key({"a", ""}), database_key("a"));
  EXPECT_TRUE(is_table_key(table_key({"d", "d"})));
  EXPECT_FALSE(is_table_key(database_key("t")));
}

}  // namespace
}  // namespace kvasir::catalog
