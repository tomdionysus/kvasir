//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The key encoding and ORDER BY comparison as their contracts in rows.h
// state them: a NULL key part sorts first and is named NULL; ORDER BY puts
// NULL first, numbers by value whatever their kind, strings under the
// collation.

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "kvasir/exec/collation.h"
#include "kvasir/exec/decimal.h"
#include "kvasir/exec/rows.h"
#include "kvasir/exec/variables.h"

namespace kvasir::exec {
namespace {

catalog::Table two_columns() {
  catalog::Table t;
  t.name = "t";
  catalog::Column a;
  a.name = "a";
  catalog::Column b;
  b.name = "b";
  b.type.kind = catalog::TypeKind::varchar;
  b.type.length = 10;
  b.type.charset = "utf8mb4";
  b.type.collation = "utf8mb4_0900_ai_ci";
  t.columns = {a, b};
  catalog::Key k;
  k.kind = catalog::Key::Kind::index;
  k.name = "k";
  k.parts = {{0}, {1}};
  t.keys = {k};
  return t;
}

TEST(ExecRows, ANullKeyPartSortsFirst) {
  const auto t = two_columns();
  const txn::Row null_a{std::nullopt, std::string("x")};
  const txn::Row low_a{std::string("-5"), std::string("x")};
  const auto null_key = encode_key(t, t.keys[0], null_a);
  EXPECT_LT(null_key, encode_key(t, t.keys[0], low_a));
  EXPECT_EQ(null_key[0], '\0');
  EXPECT_LT(encode_key(t, t.keys[0], {std::string("1"), std::nullopt}), encode_key(t, t.keys[0], {std::string("1"), std::string("")}));
}

TEST(ExecRows, ANullKeyPartIsNamedNull) {
  const auto t = two_columns();
  EXPECT_EQ(key_text(t, t.keys[0], {std::nullopt, std::string("x")}), "NULL-x");
  EXPECT_EQ(key_text(t, t.keys[0], {std::string("3"), std::nullopt}), "3-NULL");
}

// Two rows' keys are equal, and ordered, exactly as their strings compare
// under the column's collation, whatever number of weights a character has and
// wherever the spaces are: a UNIQUE key refuses a sharp s beside 'ss' under
// utf8mb4_unicode_ci (observed, as is the order of the strings with spaces
// and tabs).
TEST(ExecRows, TextKeysOrderAsTheCollationCompares) {
  const std::vector<std::string> strings = {
      "",
      " ",
      "\t",
      "a",
      "a ",
      "a  ",
      "a\t",
      "a \t",
      "a  \t",
      "a b",
      "a  b",
      "ab",
      "s",
      "s s",
      "s\ts",
      "ss",
      "ss\t",
      "SS ",
      "\xC3\x9F",
      "\xC3\x9Fs",
      "s\xC3\x9F",
      "\xCC\x81",
      "a\xCC\x81",
      "\xC3\xA1",
      " \t",
      " a",
      "\xE4\xB8\xAD",
      "\xF0\x9F\x98\x80",
      "\xF0\x9F\x98\x81",
      "\xEF\xBF\xBD",
      std::string("\0", 1),
      std::string("a\0b", 3),
  };
  for (const char* name : {"utf8mb4_unicode_ci", "utf8mb4_general_ci", "utf8mb4_bin", "utf8mb4_0900_ai_ci", "utf8mb4_0900_as_cs"}) {
    SCOPED_TRACE(name);
    auto t = two_columns();
    t.columns[1].type.collation = name;
    const auto key = [&](const std::string& s) { return encode_key(t, t.keys[0], {std::string("1"), s}); };
    const auto* collation = collation_by_id(find_collation(name)->id);
    ASSERT_TRUE(collation);
    for (const auto& a : strings)
      for (const auto& b : strings) {
        const int order = key(a).compare(key(b));
        EXPECT_EQ((order > 0) - (order < 0), collation->compare(a, b)) << testing::PrintToString(a) << " and " << testing::PrintToString(b);
      }
  }
}

TEST(ExecRows, NumbersOfEveryKindOrderByValue) {
  EXPECT_EQ(compare_for_order(Value{1.5}, Value{int64_t{2}}, 0), -1);
  EXPECT_EQ(compare_for_order(Value{uint64_t{3}}, Value{2.5}, 0), 1);
  EXPECT_EQ(compare_for_order(Value{Decimal::from_int(2)}, Value{2.0}, 0), 0);
  EXPECT_EQ(compare_for_order(Value{int64_t{-1}}, Value{uint64_t{0}}, 0), -1);
  // A string against a number, as the number it reads as.
  EXPECT_EQ(compare_for_order(Value{std::string("10")}, Value{9.5}, 0), 1);
  EXPECT_EQ(compare_for_order(Value{2.0}, Value{std::string("2abc")}, 0), 0);
  EXPECT_EQ(compare_for_order(Value{}, Value{1.0}, 0), -1);
  EXPECT_EQ(compare_for_order(Value{}, Value{}, 0), 0);
}

}  // namespace
}  // namespace kvasir::exec
