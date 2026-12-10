//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A string literal read between the client's character set, the connection's
// and an introducer's. Every value, warning and refusal was observed on MySQL
// 8.4.13 (2026-12-10).

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "kvasir/exec/charset.h"
#include "kvasir/exec/literal.h"
#include "kvasir/sql/parser.h"

namespace kvasir::exec {
namespace {

struct Read {
  std::string value;
  std::vector<Warning> warnings;
};

// The literal of SELECT <text>, its bytes as a client in `client` sends them.
Read read(const std::string& text, const std::string& client, const std::string& connection) {
  LiteralWarnings warnings;
  sql::ParserOptions options;
  options.literal = [&](sql::Expr& e) { read_literal(e, client, connection, warnings); };
  const auto statements = sql::parse(from_charset(client, "SELECT " + text), options);
  return {statements.at(0).select.items.at(0).expr->value, warnings.all()};
}

std::vector<std::string> messages(const Read& r) {
  std::vector<std::string> out;
  for (const auto& w : r.warnings) out.push_back(std::to_string(w.code) + " " + w.message);
  return out;
}

using V = std::vector<std::string>;

TEST(ExecLiteral, OneSetReadsWhatItSends) {
  EXPECT_EQ(read("'\xe9'", "latin1", "latin1").value, "é");
  auto r = read("'\xc3\xa9'", "ascii", "ascii");
  EXPECT_EQ(own_bytes("ascii", r.value), "\xc3\xa9");
  EXPECT_EQ(messages(r), (V{"1300 Invalid ascii character string: 'C3A9'"}));
  r = read("'a\xf0\x9f\x98\x80"
           "b'",
           "utf8mb3", "utf8mb3");
  EXPECT_EQ(r.value, "a\xf0\x9f\x98\x80"
                     "b");
  EXPECT_EQ(messages(r), (V{"1300 Invalid utf8mb3 character string: 'F09F98'"}));
}

TEST(ExecLiteral, AnotherConnectionsSetConverts) {
  auto r = read("'中a'", "utf8mb4", "latin1");
  EXPECT_EQ(r.value, "?a");
  EXPECT_EQ(messages(r), (V{"1300 Cannot convert string '\\xE4\\xB8\\xADa' from utf8mb4 to latin1"}));
  r = read("'é'", "utf8mb4", "latin1");
  EXPECT_EQ(r.value, "é");
  EXPECT_TRUE(r.warnings.empty());
  r = read("'\xc3\xa9'", "ascii", "utf8mb4");
  EXPECT_EQ(r.value, "??");
  EXPECT_EQ(messages(r), (V{"1300 Cannot convert string '\\xC3\\xA9' from ascii to utf8mb4"}));
  r = read("'a\xf0\x9f\x98\x80"
           "b'",
           "utf8mb3", "utf8mb4");
  EXPECT_EQ(r.value, "a????b");
}

TEST(ExecLiteral, AnIntroducerReadsTheBytesSent) {
  EXPECT_EQ(read("_utf8mb4'\xc3\xa9'", "latin1", "latin1").value, "é");
  EXPECT_EQ(read("_latin1'é'", "utf8mb4", "utf8mb4").value, "Ã©");
  EXPECT_EQ(read("_binary'\xe9'", "latin1", "latin1").value, "\xe9");
  EXPECT_EQ(read("_latin1 x'E9'", "utf8mb4", "utf8mb4").value, "é");
  EXPECT_EQ(read("_latin1 0xE9", "utf8mb4", "utf8mb4").value, "é");
  try {
    read("_utf8mb4 x'E9'", "latin1", "latin1");
    FAIL() << "read";
  } catch (const SqlError& e) {
    EXPECT_EQ(e.code(), 1300);
    EXPECT_STREQ(e.what(), "Invalid utf8mb4 character string: 'E9'");
  }
}

TEST(ExecLiteral, ASetKvasirLacksIsRefused) {
  const auto code = [](const std::string& set) {
    try {
      introduced(set);
    } catch (const SqlError& e) {
      return e.code();
    }
    return uint16_t{0};
  };
  EXPECT_EQ(code("latin2"), 1235);
  EXPECT_EQ(code("foo"), 1054);
  EXPECT_EQ(introduced("latin1").id, 8);
  EXPECT_EQ(introduced("national").charset, "utf8mb3");
  EXPECT_EQ(introduced("UTF8").charset, "utf8mb3");
  EXPECT_THROW(named_set("foo"), SqlError);
}

// Deprecations come before the conversions, whichever was read first.
TEST(ExecLiteral, DeprecationsAreWarnedOfFirst) {
  LiteralWarnings w;
  w.conversions.push_back({"Warning", 1300, "c"});
  w.deprecated.push_back({"Warning", 3720, "d"});
  ASSERT_EQ(w.all().size(), 2u);
  EXPECT_EQ(w.all()[0].code, 3720);
  ASSERT_EQ(read("N'a'", "utf8mb4", "utf8mb4").warnings.size(), 1u);
  EXPECT_EQ(read("N'a'", "utf8mb4", "utf8mb4").warnings[0].code, 3720);
}

}  // namespace
}  // namespace kvasir::exec
