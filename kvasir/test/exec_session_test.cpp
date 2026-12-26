//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A session running the statements a client sends as it connects. Expected
// columns, values, refusals and status flags were observed on MySQL 8.4.13
// (Oracle's container on node-b, 2026-11-15/16) with a utf8mb4 client;
// the version strings are Kvasir's (the design, rulings 20 and 26).

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dannan/contract/time_source.h"
#include "kvasir/catalog/catalog.h"
#include "kvasir/exec/session.h"
#include "kvasir/protocol/types.h"
#include "kvasir/test/counting_ids.h"
#include "kvasir/test/driven_session.h"
#include "kvasir/test/forgotten.h"
#include "kvasir/txn/store.h"

namespace kvasir::exec {
namespace {

namespace f = protocol::field_type;
namespace c = protocol::column_flag;

const VariableRegistry& registry() {
  static const VariableRegistry r("ephemeral", "8.4.13-kvasir", "Kvasir - The Distributed Relational Database (in memory, not durable)");
  return r;
}

// The node's rows, which every session of a node shares.
txn::Store& node_store() {
  static txn::Store s;
  return s;
}

// And its catalog.
catalog::Catalog& node_catalog() {
  static catalog::Catalog c(node_store(), test::counting_ids());
  return c;
}

// The real clock, for the tests that need no particular time.
const dannan::contract::WallClock& wall() {
  static const dannan::contract::SystemWallClock c;
  return c;
}

DrivenSession make(catalog::Catalog& c = node_catalog(), txn::Store& rows = node_store()) {
  return DrivenSession(registry(), c, rows, wall(), SessionInfo{"root", "10.0.0.1", 7});
}

// Runs every statement in `sql`; the last one's outcome.
Outcome run(DrivenSession& s, const std::string& sql) {
  Outcome last;
  for (const auto& statement : sql::parse(sql, s.parser_options())) last = s.execute(statement);
  return last;
}

std::vector<std::string> row(const Outcome& o, size_t i = 0) {
  std::vector<std::string> out;
  for (const auto& v : o.result.value().rows.at(i)) out.push_back(v.value_or("NULL"));
  return out;
}

struct Refusal {
  uint16_t code = 0;
  std::string sqlstate;
  std::string message;
};

Refusal refusal(DrivenSession& s, const std::string& sql) {
  try {
    run(s, sql);
  } catch (const SqlError& e) {
    return {e.code(), e.sqlstate(), e.what()};
  }
  return {};
}

TEST(ExecSession, TheVersionCommentQuery) {
  auto s = make();
  const auto o = run(s, "select @@version_comment limit 1");
  ASSERT_TRUE(o.result);
  ASSERT_EQ(o.result->columns.size(), 1u);
  EXPECT_EQ(o.result->columns[0].name, "@@version_comment");
  EXPECT_EQ(o.result->columns[0].type.field_type, f::var_string);
  EXPECT_EQ(o.result->columns[0].type.collation, 255);
  EXPECT_EQ(o.result->columns[0].type.length, 87380u);
  ASSERT_EQ(o.result->rows.size(), 1u);
  EXPECT_EQ(row(o), (std::vector<std::string>{"Kvasir - The Distributed Relational Database (in memory, not durable)"}));
}

TEST(ExecSession, ConnectorQueries) {
  auto s = make();
  const auto o = run(s,
                     "SELECT @@session.auto_increment_increment AS auto_increment_increment, @@character_set_client AS character_set_client, "
                     "@@character_set_connection AS character_set_connection, @@character_set_results AS character_set_results, "
                     "@@collation_connection AS collation_connection, @@max_allowed_packet AS max_allowed_packet, @@sql_mode AS sql_mode, "
                     "@@system_time_zone AS system_time_zone, @@time_zone AS time_zone, @@transaction_isolation AS transaction_isolation, "
                     "@@wait_timeout AS wait_timeout");
  EXPECT_EQ(o.result->columns[0].name, "auto_increment_increment");
  EXPECT_EQ(row(o),
            (std::vector<std::string>{"1", "utf8mb4", "utf8mb4", "utf8mb4", "utf8mb4_0900_ai_ci", "67108864",
                                      "ONLY_FULL_GROUP_BY,STRICT_TRANS_TABLES,NO_ZERO_IN_DATE,NO_ZERO_DATE,ERROR_FOR_DIVISION_BY_ZERO,NO_ENGINE_SUBSTITUTION",
                                      "UTC", "SYSTEM", "REPEATABLE-READ", "28800"}));
}

TEST(ExecSession, WhereAndLimitOnTheOneRow) {
  auto s = make();
  EXPECT_TRUE(run(s, "SELECT 1 LIMIT 0").result->rows.empty());
  EXPECT_TRUE(run(s, "SELECT 1, 2 LIMIT 1 OFFSET 1").result->rows.empty());
  EXPECT_TRUE(run(s, "SELECT 1, 2 LIMIT 1, 1").result->rows.empty());
  EXPECT_TRUE(run(s, "SELECT 1 WHERE 0").result->rows.empty());
  EXPECT_TRUE(run(s, "SELECT 1 WHERE NULL").result->rows.empty());
  EXPECT_EQ(run(s, "SELECT 1 FROM DUAL WHERE 1").result->rows.size(), 1u);
  EXPECT_EQ(run(s, "SELECT 1 LIMIT 5").result->rows.size(), 1u);
  EXPECT_EQ(run(s, "SELECT 1, 'a'").result->columns.size(), 2u);
}

TEST(ExecSession, SelectsThatNeedATableAreRefused) {
  auto s = make();
  auto r = refusal(s, "SELECT *");
  EXPECT_EQ(r.code, 1096);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_EQ(r.message, "No tables used");
  r = refusal(s, "SELECT a FROM t");
  EXPECT_EQ(r.code, 1046);
  EXPECT_EQ(r.sqlstate, "3D000");
  EXPECT_EQ(r.message, "No database selected");
  r = refusal(s, "SELECT * FROM nope.t");
  EXPECT_EQ(r.code, 1049);
  EXPECT_EQ(r.message, "Unknown database 'nope'");
  r = refusal(s, "SELECT 1 ORDER BY nope");
  EXPECT_EQ(r.code, 1054);
  EXPECT_EQ(r.message, "Unknown column 'nope' in 'order clause'");
}

TEST(ExecSession, UseKnowsNoDatabaseYet) {
  auto s = make();
  const auto r = refusal(s, "USE nope");
  EXPECT_EQ(r.code, 1049);
  EXPECT_EQ(r.sqlstate, "42000");
  EXPECT_EQ(r.message, "Unknown database 'nope'");
  EXPECT_FALSE(s.database());
  const auto o = run(s, "SELECT DATABASE()");
  EXPECT_EQ(row(o), (std::vector<std::string>{"NULL"}));
}

TEST(ExecSession, UserVariablesKeepTheirTypes) {
  auto s = make();
  run(s, "SET @i = 1, @d = 1.5, @r = 1e0, @s = 'abc', @n = NULL, @b = 0x41, @u = 18446744073709551615");
  const auto o = run(s, "SELECT @i, @d, @r, @s, @n, @b, @u, @i + 1, @s + 0, @d + 1, @d * 2, @nope");
  const auto& cols = o.result->columns;
  EXPECT_EQ(row(o), (std::vector<std::string>{"1", "1.5", "1", "abc", "NULL", "A", "18446744073709551615", "2", "0", "2.500000000000000000000000000000",
                                              "3.000000000000000000000000000000", "NULL"}));
  EXPECT_EQ(cols[0].type.field_type, f::longlong);
  EXPECT_EQ(cols[0].type.length, 21u);
  EXPECT_EQ(cols[0].type.flags, c::binary | c::num);
  EXPECT_EQ(cols[1].type.field_type, f::newdecimal);
  EXPECT_EQ(cols[1].type.length, 67u);
  EXPECT_EQ(cols[1].type.decimals, 30);
  EXPECT_EQ(cols[2].type.field_type, f::double_);
  EXPECT_EQ(cols[2].type.length, 23u);
  EXPECT_EQ(cols[3].type.field_type, f::long_blob);
  EXPECT_EQ(cols[3].type.collation, 255);
  EXPECT_EQ(cols[3].type.length, 268435440u);
  EXPECT_EQ(cols[3].type.flags, 0);
  EXPECT_EQ(cols[4].type.field_type, f::medium_blob);
  EXPECT_EQ(cols[4].type.collation, 63);
  EXPECT_EQ(cols[4].type.length, 16777215u);
  EXPECT_EQ(cols[4].type.flags, c::binary);
  EXPECT_EQ(cols[5].type.field_type, f::medium_blob);
  EXPECT_EQ(cols[6].type.flags, c::unsigned_ | c::binary | c::num);
  EXPECT_EQ(cols[6].type.length, 21u);
  EXPECT_EQ(cols[7].type.length, 22u);
  EXPECT_EQ(cols[8].type.field_type, f::double_);
  EXPECT_EQ(cols[9].type.length, 68u);
  EXPECT_EQ(cols[10].type.length, 67u);
  EXPECT_EQ(cols[11].type.field_type, f::var_string);
  EXPECT_EQ(cols[11].type.collation, 63);
  EXPECT_EQ(cols[11].type.length, 65532u);
  EXPECT_EQ(cols[11].type.flags, c::binary);
}

TEST(ExecSession, SetEvaluatesEveryValueBeforeAssigningAny) {
  auto s = make();
  run(s, "SET @a = 1, @b = @a + 1");
  EXPECT_EQ(row(run(s, "SELECT @b")), (std::vector<std::string>{"NULL"}));
  run(s, "SET @b = @a + 1");
  EXPECT_EQ(row(run(s, "SELECT @b")), (std::vector<std::string>{"2"}));
}

TEST(ExecSession, UserVariableNamesIgnoreCase) {
  auto s = make();
  run(s, "SET @Mixed = 5");
  EXPECT_EQ(row(run(s, "SELECT @mixed, @MIXED")), (std::vector<std::string>{"5", "5"}));
}

TEST(ExecSession, SettingSystemVariables) {
  auto s = make();
  run(s, "SET autocommit = 0, sql_mode = 'ANSI_QUOTES', SESSION wait_timeout = 100");
  EXPECT_EQ(row(run(s, "SELECT @@autocommit, @@sql_mode, @@wait_timeout")), (std::vector<std::string>{"0", "ANSI_QUOTES", "100"}));
  run(s, "SET autocommit = ON");
  EXPECT_EQ(row(run(s, "SELECT @@autocommit")), (std::vector<std::string>{"1"}));
  // A bare word is the value's name.
  run(s, "SET autocommit = OFF");
  EXPECT_EQ(row(run(s, "SELECT @@autocommit")), (std::vector<std::string>{"0"}));
  run(s, "SET @@session.autocommit = DEFAULT");
  EXPECT_EQ(row(run(s, "SELECT @@autocommit")), (std::vector<std::string>{"1"}));
  EXPECT_EQ(refusal(s, "SET autocommit = 2").code, 1231);
  EXPECT_EQ(refusal(s, "SET nope = 1").code, 1193);
  EXPECT_EQ(refusal(s, "SELECT @@session.version_comment").code, 1238);
}

TEST(ExecSession, SqlModeChangesHowStatementsRead) {
  auto s = make();
  EXPECT_FALSE(s.parser_options().lexer.ansi_quotes);
  run(s, "SET sql_mode = 'ANSI'");
  EXPECT_TRUE(s.parser_options().lexer.ansi_quotes);
  EXPECT_TRUE(s.parser_options().pipes_as_concat);
  run(s, "SET sql_mode = 'NO_BACKSLASH_ESCAPES'");
  EXPECT_TRUE(s.parser_options().lexer.no_backslash_escapes);
  EXPECT_FALSE(s.parser_options().lexer.ansi_quotes);
}

TEST(ExecSession, SetNames) {
  auto s = make();
  run(s, "SET NAMES utf8mb4 COLLATE utf8mb4_bin");
  EXPECT_EQ(row(run(s, "SELECT @@character_set_client, @@character_set_results, @@collation_connection")),
            (std::vector<std::string>{"utf8mb4", "utf8mb4", "utf8mb4_bin"}));
  // String results are reported in the connection's collation.
  EXPECT_EQ(run(s, "SELECT 'a'").result->columns[0].type.collation, 46);
  EXPECT_EQ(run(s, "SELECT @@sql_mode").result->columns[0].type.collation, 46);
  run(s, "SET NAMES DEFAULT");
  EXPECT_EQ(row(run(s, "SELECT @@collation_connection")), (std::vector<std::string>{"utf8mb4_0900_ai_ci"}));
  run(s, "SET CHARACTER SET utf8mb4");
  EXPECT_EQ(row(run(s, "SELECT @@character_set_connection")), (std::vector<std::string>{"utf8mb4"}));
  // The connection's pair is the current database's (the manual's SET
  // CHARACTER SET).
  run(s, "CREATE DATABASE other COLLATE latin1_bin");
  run(s, "USE other");
  run(s, "SET CHARACTER SET utf8mb4");
  EXPECT_EQ(row(run(s, "SELECT @@character_set_client, @@character_set_connection, @@collation_connection")),
            (std::vector<std::string>{"utf8mb4", "latin1", "latin1_bin"}));
  run(s, "SET NAMES utf8mb4");
  auto r = refusal(s, "SET NAMES nope");
  EXPECT_EQ(r.code, 1115);
  EXPECT_EQ(r.message, "Unknown character set: 'nope'");
  EXPECT_EQ(refusal(s, "SET NAMES latin2").code, 1235);
  EXPECT_EQ(refusal(s, "SET NAMES utf8mb4 COLLATE utf8mb4_nope").code, 1273);
}

// Observed on MySQL 8.4.13, 2026-12-10, as are the two tests after it.
TEST(ExecSession, SetNamesInTheOtherSets) {
  using V = std::vector<std::string>;
  auto s = make();
  const std::string sql = "SELECT @@character_set_client, @@character_set_connection, @@character_set_results, @@collation_connection";
  run(s, "SET NAMES latin1");
  EXPECT_TRUE(s.warnings().empty());
  auto o = run(s, sql);
  EXPECT_EQ(row(o), (V{"latin1", "latin1", "latin1", "latin1_swedish_ci"}));
  EXPECT_EQ(o.result->columns[0].type.length, 21845u);
  EXPECT_EQ(o.result->columns[0].type.collation, 8);
  // Refused whole: nothing changes.
  EXPECT_EQ(refusal(s, "SET NAMES utf8mb4 COLLATE latin1_bin").code, 1253);
  EXPECT_EQ(refusal(s, "SET NAMES ascii COLLATE nope").code, 1273);
  EXPECT_EQ(row(run(s, sql)), (V{"latin1", "latin1", "latin1", "latin1_swedish_ci"}));
  run(s, "SET NAMES latin1 COLLATE latin1_bin");
  o = run(s, "SELECT 'a'");
  EXPECT_EQ(o.result->columns[0].type.collation, 47);
  EXPECT_EQ(o.result->columns[0].type.flags, c::not_null | c::binary);

  run(s, "SET NAMES utf8mb3");
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].code, 1287);
  run(s, "SET NAMES utf8");
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].code, 3719);
  EXPECT_EQ(row(run(s, sql)), (V{"utf8mb3", "utf8mb3", "utf8mb3", "utf8mb3_general_ci"}));
}

TEST(ExecSession, ValuesNamesAndErrorsInTheSessionsSets) {
  using V = std::vector<std::string>;
  auto s = make();
  const auto ask = [&](const std::string& sql) { return s.execute(s.parse(sql)); };
  ask("SET NAMES latin1");
  auto o = ask("SELECT '\xe9', HEX('\xe9'), _utf8mb4'\xe4\xb8\xad'");
  EXPECT_EQ(row(o), (V{"\xe9", "E9", "?"}));
  EXPECT_EQ(o.result->columns[0].name, "\xe9");
  EXPECT_EQ(o.result->columns[0].type.length, 1u);
  // In a bare name é is a letter and © is not (observed on MySQL 8.4.13,
  // 2026-12-10).
  const auto refused = [&](const std::string& sql) {
    try {
      ask(sql);
    } catch (const SqlError& e) {
      return std::to_string(e.code()) + " " + s.for_client(e.what());
    }
    return std::string("ran");
  };
  EXPECT_EQ(refused("SELECT \xe9"), "1054 Unknown column '\xe9' in 'field list'");
  const auto syntax = refused("SELECT \xa9");
  EXPECT_EQ(syntax.substr(0, 5), "1064 ");
  EXPECT_NE(syntax.find("near '\xa9' at line 1"), std::string::npos) << syntax;
  // No results set: each column in its own set's bytes.
  ask("SET character_set_results = NULL");
  EXPECT_EQ(row(ask("SELECT '\xe9', _utf8mb4'\xc3\xa9'")), (V{"\xe9", "\xc3\xa9"}));

  ask("SET NAMES ascii");
  o = ask("SELECT '\xc3\xa9', HEX('\xc3\xa9')");
  EXPECT_EQ(row(o), (V{"\xc3\xa9", "C3A9"}));
  EXPECT_EQ(o.result->columns[0].name, "");
  EXPECT_EQ(o.result->columns[1].name, "HEX('\?\?')");
  ASSERT_EQ(s.warnings().size(), 2u);
  EXPECT_EQ(s.warnings()[0].message, "Invalid ascii character string: 'C3A9'");

  ask("SET NAMES utf8mb3");
  EXPECT_EQ(row(ask("SELECT 'a\xf0\x9f\x98\x80', _utf8mb4'a\xf0\x9f\x98\x80'")), (V{"a\xf0\x9f\x98\x80", "a?"}));
  try {
    ask("SELECT 1 AS `a\xf0\x9f\x98\x80`");
    FAIL() << "ran";
  } catch (const SqlError& e) {
    EXPECT_EQ(e.code(), 1300);
    EXPECT_STREQ(e.what(), "Invalid utf8mb3 character string: 'a\\xF0\\x9F\\x98\\x80'");
  }
}

// A literal holding what is no character of its own set joins no other set's
// string (observed on MySQL 8.4.13, 2026-12-10).
TEST(ExecSession, AConstantItsSetCannotConvert) {
  auto s = make();
  const auto refused = [&](const std::string& sql) {
    try {
      s.execute(s.parse(sql));
    } catch (const SqlError& e) {
      return std::to_string(e.code()) + " " + e.what();
    }
    return std::string("ran");
  };
  s.execute(s.parse("SET NAMES ascii"));
  EXPECT_EQ(refused("SELECT _utf8mb4'a' = '\xc3\xa9'"),
            "1267 Illegal mix of collations (utf8mb4_0900_ai_ci,COERCIBLE) and (ascii_general_ci,COERCIBLE) for operation '='");
  EXPECT_EQ(refused("SELECT _latin1'a' = CONCAT('\xc3\xa9', 'a')"),
            "1267 Illegal mix of collations (latin1_swedish_ci,COERCIBLE) and (ascii_general_ci,COERCIBLE) for operation '='");
  EXPECT_EQ(refused("SELECT _utf8mb4'a' = 'a', '\xc3\xa9' = '\xc3\xa9', _binary'a' = '\xc3\xa9'"), "ran");
  s.execute(s.parse("SET NAMES utf8mb3"));
  EXPECT_EQ(refused("SELECT _utf8mb4'a' = 'a\xf0\x9f\x98\x80'"),
            "1267 Illegal mix of collations (utf8mb4_0900_ai_ci,COERCIBLE) and (utf8mb3_general_ci,COERCIBLE) for operation '='");
  EXPECT_EQ(refused("SELECT _utf8mb4'a' = '\xc3\xa9'"), "ran");
  // SHOW WARNINGS is never BINARY, whatever the collation.
  s.execute(s.parse("SET NAMES utf8mb3 COLLATE utf8mb3_bin"));
  const auto o = run(s, "SHOW WARNINGS");
  EXPECT_EQ(o.result->columns[0].type.flags, c::not_null);
  EXPECT_EQ(o.result->columns[2].type.flags, c::not_null);
}

// What a text is refused for is the session's last error, as a statement's is.
TEST(ExecSession, ParseRecordsItsRefusals) {
  auto s = make();
  const auto code = [&](const std::string& sql) {
    try {
      s.parse(sql);
    } catch (const SqlError& e) {
      EXPECT_EQ(e.sqlstate(), "42000");
      EXPECT_EQ(s.warnings().size(), 1u);
      return std::to_string(e.code()) + " " + e.what();
    }
    return std::string();
  };
  EXPECT_EQ(code("SELEC").substr(0, 5), "1064 ");
  EXPECT_EQ(code(""), "1065 Query was empty");
  const auto second = code("SELECT 1;\nSELECT 2");
  EXPECT_NE(second.find("near 'SELECT 2' at line 2"), std::string::npos) << second;
}

// Observed on MySQL 8.4.13 (Oracle's container, 2026-11-19): the `mysql`
// client's `status` command reads @@character_set_database. Both variables
// follow USE, are the server's with no database, and DEFAULT is the
// database's pair; setting either warns it will become read-only, and
// carries the other with it.
TEST(ExecSession, TheDatabaseCharacterSet) {
  txn::Store rows;
  catalog::Catalog cat{rows, test::counting_ids()};
  auto s = make(cat, rows);
  using V = std::vector<std::string>;
  const auto pair = [&] { return row(run(s, "SELECT @@character_set_database, @@collation_database")); };
  const Warning collation_warning{"Warning", 1681, "Updating 'collation_database' is deprecated. It will be made read-only in a future release."};
  const Warning charset_warning{"Warning", 1681, "Updating 'character_set_database' is deprecated. It will be made read-only in a future release."};
  const auto warned = [&](const std::vector<Warning>& expected) {
    ASSERT_EQ(s.warnings().size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
      EXPECT_EQ(s.warnings()[i].level, expected[i].level) << i;
      EXPECT_EQ(s.warnings()[i].code, expected[i].code) << i;
      EXPECT_EQ(s.warnings()[i].message, expected[i].message) << i;
    }
  };

  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_0900_ai_ci"}));
  EXPECT_EQ(row(run(s, "SELECT @@global.character_set_database, @@session.collation_database")), (V{"utf8mb4", "utf8mb4_0900_ai_ci"}));
  const auto o = run(s, "SELECT @@character_set_database");
  EXPECT_EQ(o.result->columns[0].type.field_type, f::var_string);
  EXPECT_EQ(o.result->columns[0].type.length, 87380u);
  EXPECT_EQ(o.result->columns[0].type.collation, 255);

  run(s, "CREATE DATABASE kv_dbcs COLLATE utf8mb4_bin");
  run(s, "CREATE DATABASE kv_dbcs2 CHARACTER SET binary");
  run(s, "USE kv_dbcs2");
  EXPECT_EQ(pair(), (V{"binary", "binary"}));
  run(s, "USE kv_dbcs");
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_bin"}));

  run(s, "SET collation_database = 'utf8mb4_0900_as_cs'");
  warned({collation_warning});
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_0900_as_cs"}));
  run(s, "SET character_set_database = 'binary'");
  warned({charset_warning});
  EXPECT_EQ(pair(), (V{"binary", "binary"}));
  run(s, "SET collation_database = DEFAULT");
  warned({collation_warning});
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_bin"}));
  run(s, "SET character_set_database = 'UTF8MB4'");
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_0900_ai_ci"}));
  run(s, "SET collation_database = 'utf8mb4_general_ci', character_set_database = 'binary'");
  warned({collation_warning, charset_warning});
  EXPECT_EQ(pair(), (V{"binary", "binary"}));
  run(s, "SET character_set_database = DEFAULT");
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_bin"}));

  auto r = refusal(s, "SET character_set_database = 'nope'");
  EXPECT_EQ(r.code, 1115);
  EXPECT_EQ(r.message, "Unknown character set: 'nope'");
  r = refusal(s, "SET collation_database = 'utf8mb4_nope'");
  EXPECT_EQ(r.code, 1273);
  EXPECT_EQ(r.message, "Unknown collation: 'utf8mb4_nope'");
  r = refusal(s, "SET collation_database = NULL");
  EXPECT_EQ(r.code, 1231);
  EXPECT_EQ(r.message, "Variable 'collation_database' can't be set to the value of 'NULL'");
  EXPECT_EQ(refusal(s, "SET character_set_database = NULL").message, "Variable 'character_set_database' can't be set to the value of 'NULL'");
  r = refusal(s, "SET collation_connection = NULL");
  EXPECT_EQ(r.code, 1231);
  EXPECT_EQ(r.message, "Variable 'collation_connection' can't be set to the value of 'NULL'");

  // Dropping another database changes nothing; dropping the current one
  // leaves the server's.
  run(s, "DROP DATABASE kv_dbcs2");
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_bin"}));
  run(s, "DROP DATABASE kv_dbcs");
  EXPECT_EQ(pair(), (V{"utf8mb4", "utf8mb4_0900_ai_ci"}));
}

// Observed on MySQL 8.4.13 (2026-11-20, Go's driver through a capturing
// proxy): the collation a client asks for in its handshake is the session's
// as SET NAMES <its character set> COLLATE <it> makes it, and results are
// reported in it. Go asks for utf8mb4_general_ci (45) by default;
// latin1, ascii and utf8mb3 are 8, 11 and 33. One Kvasir does not know leaves
// the server's.
TEST(ExecSession, TheHandshakesCollation) {
  using V = std::vector<std::string>;
  const auto with = [](uint16_t collation) {
    return DrivenSession(registry(), node_catalog(), node_store(), wall(), SessionInfo{"root", "10.0.0.1", 7, collation});
  };
  const std::string sql = "SELECT @@character_set_client, @@character_set_connection, @@character_set_results, @@collation_connection, 'a'";
  auto s = with(45);
  auto o = run(s, sql);
  EXPECT_EQ(row(o), (V{"utf8mb4", "utf8mb4", "utf8mb4", "utf8mb4_general_ci", "a"}));
  for (const auto& c : o.result->columns) EXPECT_EQ(c.type.collation, 45) << c.name;
  EXPECT_EQ(o.result->columns[0].type.length, 87380u);
  EXPECT_EQ(o.result->columns[4].type.flags, c::not_null);
  // COM_RESET_CONNECTION keeps it.
  run(s, "SET NAMES utf8mb4");
  s.reset();
  EXPECT_EQ(row(run(s, "SELECT @@collation_connection")), (V{"utf8mb4_general_ci"}));

  auto bin = with(46);
  o = run(bin, sql);
  EXPECT_EQ(row(o), (V{"utf8mb4", "utf8mb4", "utf8mb4", "utf8mb4_bin", "a"}));
  for (const auto& c : o.result->columns) EXPECT_EQ(c.type.collation, 46) << c.name;
  EXPECT_EQ(o.result->columns[4].type.flags, c::not_null | c::binary);

  auto latin1 = with(8);
  EXPECT_EQ(row(run(latin1, sql)), (V{"latin1", "latin1", "latin1", "latin1_swedish_ci", "a"}));
  auto ascii = with(11);
  EXPECT_EQ(row(run(ascii, sql)), (V{"ascii", "ascii", "ascii", "ascii_general_ci", "a"}));
  auto utf8mb3 = with(33);
  EXPECT_EQ(row(run(utf8mb3, sql)), (V{"utf8mb3", "utf8mb3", "utf8mb3", "utf8mb3_general_ci", "a"}));

  auto binary = with(63);
  EXPECT_EQ(row(run(binary, sql)), (V{"binary", "binary", "binary", "binary", "a"}));

  for (const uint16_t other : {uint16_t{0}, uint16_t{255}}) {
    auto s2 = with(other);
    EXPECT_EQ(row(run(s2, sql)), (V{"utf8mb4", "utf8mb4", "utf8mb4", "utf8mb4_0900_ai_ci", "a"})) << other;
  }
}

// Prepared statements, from what MySQL 8.4.13 answered Go's driver and
// mysql-connector-python (captured through a proxy, 2026-11-20). Flags are
// compared without NUM, which MySQL's server does not send (its client
// library adds it).
struct Typed {
  uint8_t field_type = 0;
  uint16_t collation = 0;
  uint32_t length = 0;
  uint8_t decimals = 0;
  uint16_t flags = 0;
  friend bool operator==(const Typed&, const Typed&) = default;
  friend std::ostream& operator<<(std::ostream& o, const Typed& t) {
    return o << int{t.field_type} << "/" << t.collation << "/" << t.length << "/" << int{t.decimals} << "/" << t.flags;
  }
};

std::vector<Typed> typed(const std::vector<Column>& columns) {
  std::vector<Typed> out;
  for (const auto& col : columns)
    out.push_back({col.type.field_type, col.type.collation, col.type.length, col.type.decimals, static_cast<uint16_t>(col.type.flags & ~c::num)});
  return out;
}

Prepared prepare(DrivenSession& s, const std::string& sql) {
  auto options = s.parser_options();
  options.placeholders = true;
  return s.prepare(std::move(sql::parse(sql, options).at(0)));
}

protocol::BoundValue bound(uint8_t type, decltype(protocol::BoundValue::value) value, bool is_unsigned = false) {
  return {{type, is_unsigned}, std::move(value)};
}

std::vector<std::optional<std::string>> values(const Outcome& o, size_t i = 0) { return o.result.value().rows.at(i); }

template <typename F>
Refusal refusal_of(F f) {
  try {
    f();
  } catch (const SqlError& e) {
    return {e.code(), e.sqlstate(), e.what()};
  }
  return {};
}

constexpr uint16_t binary_set = 63, ai_ci = 255, bin_flag = c::binary, unsigned_flag = c::unsigned_;
const Typed longlong_param{f::longlong, binary_set, 21, 0, bin_flag};

struct PreparedBed {
  txn::Store rows;
  catalog::Catalog node{rows, test::counting_ids()};
  DrivenSession s;
  explicit PreparedBed(uint16_t collation = 255) : s(registry(), node, rows, wall(), SessionInfo{"root", "10.0.0.1", 7, collation}) {
    for (const char* sql :
         {"CREATE DATABASE kv_prep", "USE kv_prep", "CREATE TABLE t (a INT PRIMARY KEY, b VARCHAR(10))", "INSERT INTO t VALUES (1, 'x'), (2, 'y')"})
      run(s, sql);
  }
};

TEST(ExecSessionPrepared, ASelectWithParameters) {
  PreparedBed b(45);
  const auto p = prepare(b.s, "SELECT a, b FROM t WHERE a > ? AND b <> ?");
  EXPECT_EQ(p.id, 1u);
  ASSERT_EQ(p.params.size(), 2u);
  EXPECT_EQ(p.params[0].name, "?");
  EXPECT_EQ(typed(p.params), (std::vector<Typed>{longlong_param, {f::var_string, 45, 65532, 31, 0}}));
  // The result as the same text query reports it.
  const auto text = run(b.s, "SELECT a, b FROM t");
  EXPECT_EQ(typed(p.columns), typed(text.result->columns));
  EXPECT_EQ(p.columns[1].schema, "kv_prep");
  EXPECT_EQ(p.columns[1].original_name, "b");

  auto o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{0}), bound(f::string, std::string("zz"))}));
  ASSERT_EQ(o.result->rows.size(), 2u);
  EXPECT_EQ(values(o, 1), (std::vector<std::optional<std::string>>{"2", "y"}));
  EXPECT_EQ(typed(o.result->columns), typed(text.result->columns));
  o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{1}), bound(f::string, std::string("x"))}));
  ASSERT_EQ(o.result->rows.size(), 1u);
  EXPECT_EQ(values(o), (std::vector<std::optional<std::string>>{"2", "y"}));
}

// Drivers send a number past 2^53 as a string: it names its own row only.
TEST(ExecSessionPrepared, AStringParameterIsComparedExactly) {
  PreparedBed b;
  run(b.s, "CREATE TABLE w (id INT PRIMARY KEY, b BIGINT, d DECIMAL(30,2))");
  run(b.s, "INSERT INTO w VALUES (1, 9007199254740992, 9007199254740992), (2, 9007199254740993, 9007199254740993)");
  for (const std::string column : {"b", "d"}) {
    SCOPED_TRACE(column);
    const auto p = prepare(b.s, "SELECT id FROM w WHERE " + column + " = ?");
    const auto o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::string, std::string("9007199254740993"))}));
    ASSERT_EQ(o.result->rows.size(), 1u);
    EXPECT_EQ(values(o), (std::vector<std::optional<std::string>>{"2"}));
  }
  const auto p = prepare(b.s, "DELETE FROM w WHERE b = ?");
  EXPECT_EQ(b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::string, std::string("9007199254740992"))})).affected_rows, 1u);
}

TEST(ExecSessionPrepared, EachParameterTypeAsBound) {
  PreparedBed b(45);
  const auto p = prepare(b.s, "SELECT ?, ? + 1, CONCAT(?, 'x'), ?");
  const Typed string45{f::var_string, 45, 65532, 31, 0};
  EXPECT_EQ(typed(p.params), (std::vector<Typed>{string45, longlong_param, string45, string45}));
  EXPECT_EQ(typed(p.columns), (std::vector<Typed>{string45, {f::longlong, binary_set, 22, 0, bin_flag}, {f::medium_blob, 45, 262144, 31, 0}, string45}));
  const auto o = b.s.execute_prepared(
      p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{-5}), bound(f::double_, 2.5), bound(f::string, std::string("ab")), bound(f::null, std::monostate{})}));
  EXPECT_EQ(typed(o.result->columns),
            (std::vector<Typed>{longlong_param, {f::double_, binary_set, 23, 31, bin_flag}, {f::medium_blob, 45, 262144, 31, 0}, string45}));
  EXPECT_EQ(values(o), (std::vector<std::optional<std::string>>{"-5", "3.5", "abx", std::nullopt}));

  // Go: an unsigned BIGINT, a float sent as DOUBLE, bytes, a TINY; python: a
  // DECIMAL.
  PreparedBed c;
  const auto q = prepare(c.s, "SELECT ?, ?, ?, ?, ?");
  const auto r =
      c.s.execute_prepared(q.id, c.s.bind(q.id, {bound(f::longlong, UINT64_MAX, true), bound(f::double_, 1.5), bound(f::string, std::string("\x01\x02")),
                                                 bound(f::tiny, int64_t{1}), bound(f::decimal, std::string("1.25"))}));
  EXPECT_EQ(typed(r.result->columns), (std::vector<Typed>{{f::longlong, binary_set, 21, 0, static_cast<uint16_t>(bin_flag | unsigned_flag)},
                                                          {f::double_, binary_set, 23, 31, bin_flag},
                                                          {f::var_string, ai_ci, 65532, 31, 0},
                                                          longlong_param,
                                                          {f::newdecimal, binary_set, 67, 30, bin_flag}}));
  EXPECT_EQ(values(r), (std::vector<std::optional<std::string>>{"18446744073709551615", "1.5", std::string("\x01\x02"), "1", "1.25"}));
  // Dates and times by their binary fields (observed through
  // mysql-connector-python: a DATE stays a DATE, a DATETIME or TIMESTAMP is
  // DATETIME(6), a TIME TIME(6), one past 838:59:59 clamped silently).
  const auto t = c.s.execute_prepared(
      q.id,
      c.s.bind(q.id, {bound(f::date, std::string("\xe8\x07\x02\x1d", 4)), bound(f::datetime, std::string("\xe8\x07\x02\x1d\x0c\x22\x38", 7)),
                      bound(f::timestamp, std::string("\xe8\x07\x02\x1d\x0c\x22\x38\x08\x0a\x0c\x00", 11)),
                      bound(f::time, std::string("\x01\x01\x00\x00\x00\x02\x02\x03", 8)), bound(f::time, std::string("\x00\x28\x00\x00\x00\x00\x00\x01", 8))}));
  const Typed time6{f::time, binary_set, 17, 6, bin_flag};
  EXPECT_EQ(typed(t.result->columns),
            (std::vector<Typed>{
                {f::date, binary_set, 10, 0, bin_flag}, {f::datetime, binary_set, 26, 6, bin_flag}, {f::datetime, binary_set, 26, 6, bin_flag}, time6, time6}));
  EXPECT_EQ(values(t), (std::vector<std::optional<std::string>>{"2024-02-29", "2024-02-29 12:34:56.000000", "2024-02-29 12:34:56.789000", "-26:02:03.000000",
                                                                "838:59:59.000000"}));
  // Zero-length values are the zero date and time.
  const auto z = c.s.execute_prepared(q.id, c.s.bind(q.id, {bound(f::date, std::string()), bound(f::datetime, std::string()), bound(f::time, std::string()),
                                                            bound(f::null, std::monostate{}), bound(f::null, std::monostate{})}));
  EXPECT_EQ(values(z), (std::vector<std::optional<std::string>>{"0000-00-00", "0000-00-00 00:00:00.000000", "00:00:00.000000", std::nullopt, std::nullopt}));
}

// A FLOAT is held whole: text sends it to six significant digits, and a binary
// row its four bytes, which lose nothing.
TEST(ExecSessionPrepared, AFloatIsShortenedOnlyAsText) {
  PreparedBed b;
  run(b.s, "CREATE TABLE fl (f FLOAT, z FLOAT ZEROFILL, m FLOAT(10,2))");
  run(b.s, "INSERT INTO fl VALUES (16777217, 16777217, 123.456)");
  const std::string sql = "SELECT f, z, m FROM fl";
  EXPECT_EQ(values(run(b.s, sql)), (std::vector<std::optional<std::string>>{"16777200", "000016777200", "123.46"}));
  const auto p = prepare(b.s, sql);
  EXPECT_EQ(values(b.s.execute_prepared(p.id, {})), (std::vector<std::optional<std::string>>{"16777216", "16777216", "123.45999908447266"}));
}

// A DOUBLE computed from one of fixed decimals has decimals itself: text is
// rounded to them, and the value stays whole.
TEST(ExecSessionPrepared, AComputedDoubleIsRoundedOnlyAsText) {
  PreparedBed b;
  run(b.s, "CREATE TABLE db (d DOUBLE(10,2), v VARCHAR(20))");
  run(b.s, "INSERT INTO db (d) VALUES (1.25)");
  const std::string sql = "SELECT d * d, d / 2, -d, SUM(d * d), IF(1, d, 1) FROM db GROUP BY d";
  EXPECT_EQ(values(run(b.s, sql)), (std::vector<std::optional<std::string>>{"1.56", "0.625000", "-1.25", "1.56", "1.25"}));
  const auto p = prepare(b.s, sql);
  EXPECT_EQ(values(b.s.execute_prepared(p.id, {})), (std::vector<std::optional<std::string>>{"1.5625", "0.625", "-1.25", "1.5625", "1.25"}));
  EXPECT_EQ(values(run(b.s, "SELECT CONCAT(d * d), d * d * 1000 FROM db")), (std::vector<std::optional<std::string>>{"1.56", "1562.50"}));
  EXPECT_EQ(values(run(b.s, "SELECT x * 1000 FROM (SELECT d * d AS x FROM db UNION SELECT d * d FROM db) q")),
            (std::vector<std::optional<std::string>>{"1560.00"}));
}

// What a query hands another is the whole float.
TEST(ExecSession, AFloatGoesWholeFromQueryToQuery) {
  PreparedBed b;
  run(b.s, "CREATE TABLE fl (f FLOAT)");
  run(b.s, "INSERT INTO fl VALUES (16777217)");
  for (const std::string source :
       {"SELECT f FROM fl", "SELECT MAX(f) FROM fl", "SELECT f FROM (SELECT DISTINCT f FROM fl) AS d", "SELECT f FROM fl UNION SELECT f FROM fl",
        "SELECT x.f FROM fl AS x JOIN fl AS y ON x.f = y.f", "SELECT (SELECT f FROM fl)"}) {
    SCOPED_TRACE(source);
    run(b.s, "CREATE TABLE copy (d DOUBLE)");
    run(b.s, "INSERT INTO copy " + source);
    EXPECT_EQ(values(run(b.s, "SELECT d FROM copy")), (std::vector<std::optional<std::string>>{"16777216"}));
    run(b.s, "DROP TABLE copy");
  }
}

// A locking read over a join has no rows of a derived table to lock: they are
// the statement's own.
struct JoinedDerivedBed : PreparedBed {
  JoinedDerivedBed() {
    run(s, "CREATE TABLE jt (a INT PRIMARY KEY, b INT)");
    run(s, "INSERT INTO jt VALUES (1, 10), (2, 20)");
  }
  const std::string joined = "SELECT jt.a FROM jt JOIN (SELECT 2 AS two) AS d ON jt.a = d.two";
};

TEST(ExecSession, AnInsertReadsAJoinWithADerivedTable) {
  JoinedDerivedBed b;
  run(b.s, "CREATE TABLE copy (a INT)");
  run(b.s, "INSERT INTO copy " + b.joined);
  EXPECT_EQ(values(run(b.s, "SELECT a FROM copy")), (std::vector<std::optional<std::string>>{"2"}));
}

TEST(ExecSession, ForUpdateReadsAJoinWithADerivedTable) {
  JoinedDerivedBed b;
  EXPECT_EQ(values(run(b.s, b.joined + " FOR UPDATE")), (std::vector<std::optional<std::string>>{"2"}));
}

TEST(ExecSession, ASerializableTransactionReadsAJoinWithADerivedTable) {
  JoinedDerivedBed b;
  run(b.s, "SET transaction_isolation = 'SERIALIZABLE'");
  run(b.s, "BEGIN");
  EXPECT_EQ(values(run(b.s, b.joined)), (std::vector<std::optional<std::string>>{"2"}));
  run(b.s, "COMMIT");
}

// ON DUPLICATE KEY UPDATE reads the source's row the new row came from, however
// the SELECT orders and cuts its rows.
TEST(ExecSession, AnUpsertReadsItsOwnSourceRow) {
  PreparedBed b;
  run(b.s, "CREATE TABLE src (a INT, b INT)");
  run(b.s, "INSERT INTO src VALUES (1, 10), (2, 20), (3, 30)");
  run(b.s, "CREATE TABLE dst (id INT PRIMARY KEY, v INT)");
  const std::vector<std::pair<std::string, std::vector<std::optional<std::string>>>> cases = {
      {"SELECT a FROM src", {"10", "20", "30"}},
      {"SELECT a FROM src ORDER BY b DESC LIMIT 1 OFFSET 1", {"0", "20", "0"}},
      {"SELECT DISTINCT a FROM src ORDER BY a DESC LIMIT 2", {"0", "20", "30"}},
      {"SELECT a FROM src HAVING a > 1", {"0", "20", "30"}},
      {"(SELECT a FROM src ORDER BY a) ORDER BY a DESC LIMIT 2", {"0", "20", "30"}},
      {"(SELECT a FROM src) ORDER BY a DESC LIMIT 1 OFFSET 1", {"0", "20", "0"}},
      {"SELECT x.a FROM src AS x JOIN (SELECT 1 AS one) AS y ORDER BY x.a DESC LIMIT 2", {"0", "20", "30"}},
  };
  for (const auto& [source, expected] : cases) {
    SCOPED_TRACE(source);
    run(b.s, "REPLACE INTO dst VALUES (1, 0), (2, 0), (3, 0)");
    run(b.s, "INSERT INTO dst (id) " + source + " ON DUPLICATE KEY UPDATE v = b");
    std::vector<std::optional<std::string>> got;
    for (const auto* id : {"1", "2", "3"}) got.push_back(values(run(b.s, std::string("SELECT v FROM dst WHERE id = ") + id)).at(0));
    EXPECT_EQ(got, expected);
  }
}

// A table with a column of each type a parameter can stand beside.
struct NeighbourBed : PreparedBed {
  NeighbourBed() {
    run(s,
        "CREATE TABLE n (i INT, bu BIGINT UNSIGNED, d DECIMAL(10,2), r DOUBLE, fl FLOAT, s VARCHAR(20), sb VARCHAR(20) COLLATE utf8mb4_bin, "
        "l VARCHAR(20) CHARACTER SET latin1, x TEXT, vb VARBINARY(20), bl BLOB, dt DATE, dm DATETIME(3), tm TIME(1), y YEAR)");
    run(s, "INSERT INTO n (i, bu, d, r, s, dt, dm, tm) VALUES (1, 5, 1.50, 1.5, '1.5x', '2026-01-02', '2026-01-02 03:04:05.5', '03:04:05.5')");
  }
};

// The parameters a client is told of, observed on 8.4.13.
const Typed unsigned_param{f::longlong, binary_set, 21, 0, static_cast<uint16_t>(bin_flag | unsigned_flag)};
const Typed decimal_param{f::newdecimal, binary_set, 67, 30, bin_flag};
const Typed double_param{f::double_, binary_set, 23, 31, bin_flag};
const Typed string_param{f::var_string, ai_ci, 65532, 31, 0};
const Typed binary_param{f::var_string, binary_set, 65535, 31, bin_flag};
const Typed date_param{f::date, ai_ci, 40, 0, 0};
const Typed datetime_param{f::datetime, ai_ci, 104, 6, 0};
const Typed time_param{f::time, ai_ci, 68, 6, 0};

void expect_parameters(DrivenSession& s, const std::vector<std::pair<std::string, std::vector<Typed>>>& cases) {
  for (const auto& [sql, want] : cases) {
    SCOPED_TRACE(sql);
    try {
      const auto p = prepare(s, sql);
      EXPECT_EQ(typed(p.params), want);
      s.close_prepared(p.id);
    } catch (const SqlError& e) {
      ADD_FAILURE() << e.code() << " " << e.what();
    }
  }
}

TEST(ExecSessionPrepared, AParameterTakesItsNeighboursType) {
  NeighbourBed b;
  for (const std::string op : {"? = ", "? + ", "? <=> ", "? % "}) {
    expect_parameters(b.s, {{"SELECT " + op + "i FROM n", {longlong_param}},
                            {"SELECT " + op + "bu FROM n", {unsigned_param}},
                            {"SELECT " + op + "d FROM n", {decimal_param}},
                            {"SELECT " + op + "r FROM n", {double_param}},
                            {"SELECT " + op + "fl FROM n", {double_param}},
                            {"SELECT " + op + "s FROM n", {string_param}},
                            {"SELECT " + op + "dt FROM n", {date_param}},
                            {"SELECT " + op + "dm FROM n", {datetime_param}},
                            {"SELECT " + op + "tm FROM n", {time_param}}});
  }
  expect_parameters(b.s, {{"SELECT sb = ? FROM n", {{f::var_string, ai_ci, 65532, 31, bin_flag}}},
                          {"SELECT l = ? FROM n", {{f::var_string, ai_ci, 262140, 31, 0}}},
                          {"SELECT x = ? FROM n", {{f::long_blob, ai_ci, 4294967295u, 31, 0}}},
                          {"SELECT vb = ? FROM n", {binary_param}},
                          {"SELECT bl = ? FROM n", {{f::long_blob, binary_set, 4294967295u, 31, bin_flag}}},
                          {"SELECT y = ? FROM n", {{f::year, binary_set, 4, 0, static_cast<uint16_t>(bin_flag | unsigned_flag)}}},
                          {"SELECT ? = 1.5", {decimal_param}},
                          {"SELECT ? = 1e0", {double_param}},
                          {"SELECT ? = d * 2 FROM n", {decimal_param}},
                          {"SELECT ? = i / 2 FROM n", {decimal_param}},
                          {"SELECT ? = LENGTH(s) FROM n", {longlong_param}},
                          {"SELECT ? = NULL", {binary_param}},
                          {"SELECT ? = X'41'", {binary_param}},
                          {"SELECT ? = NOW()", {datetime_param}},
                          {"SELECT ? = CURDATE()", {date_param}}});
}

TEST(ExecSessionPrepared, TheFirstKnownOperandTypesAParameter) {
  NeighbourBed b;
  expect_parameters(b.s, {{"SELECT ? IN (i, d) FROM n", {longlong_param}},
                          {"SELECT ? IN (s, i) FROM n", {string_param}},
                          {"SELECT ? IN (dt, s) FROM n", {date_param}},
                          {"SELECT i IN (d, ?) FROM n", {longlong_param}},
                          {"SELECT ? BETWEEN d AND i FROM n", {decimal_param}},
                          {"SELECT dm BETWEEN ? AND ? FROM n", {datetime_param, datetime_param}},
                          {"SELECT COALESCE(i, d, ?) FROM n", {longlong_param}},
                          {"SELECT COALESCE(?, NULL, d) FROM n", {binary_param}},
                          {"SELECT IFNULL(?, d), NULLIF(?, dt) FROM n", {decimal_param, date_param}},
                          {"SELECT IF(?, ?, d) FROM n", {longlong_param, decimal_param}},
                          {"SELECT CASE i WHEN ? THEN d WHEN 2 THEN ? ELSE s END FROM n", {longlong_param, decimal_param}},
                          {"SELECT CASE WHEN ? THEN ? ELSE d END FROM n", {string_param, decimal_param}},
                          {"SELECT CASE ? WHEN ? THEN 1 END", {string_param, string_param}},
                          // Made of parameters alone, it takes what is beside it.
                          {"SELECT (? + ?) + d FROM n", {decimal_param, decimal_param}},
                          {"SELECT (? + 1) + 1.5", {longlong_param}},
                          {"SELECT d + (? + i) FROM n", {longlong_param}},
                          {"SELECT -? = d, ABS(?) = d, FLOOR(?) = 1.5 FROM n", {decimal_param, decimal_param, decimal_param}},
                          {"SELECT COALESCE(?, ?) = i FROM n", {longlong_param, longlong_param}},
                          {"SELECT IF(i, ?, ?) + d FROM n", {decimal_param, decimal_param}},
                          {"SELECT (SELECT ?) + i FROM n", {string_param}},
                          {"SELECT (? = ?) = d FROM n", {string_param, string_param}},
                          {"SELECT (? AND i) + d FROM n", {longlong_param}},
                          {"SELECT ROW(i, d) = ROW(?, ?) FROM n", {longlong_param, decimal_param}}});
}

TEST(ExecSessionPrepared, AParametersOwnPlaceTypesIt) {
  NeighbourBed b;
  expect_parameters(
      b.s,
      {{"SELECT -?, ? * ?, ? DIV ?, MOD(?, ?)", {double_param, double_param, double_param, longlong_param, longlong_param, double_param, double_param}},
       {"SELECT ~?, ? | ?", {binary_param, binary_param, binary_param}},
       {"SELECT ? << i, i << ? FROM n", {binary_param, longlong_param}},
       {"SELECT NOT ?, ? AND ?, ? XOR 1", {longlong_param, longlong_param, longlong_param, longlong_param}},
       {"SELECT ? IS NULL, ? LIKE ?", {string_param, string_param, string_param}},
       {"SELECT vb LIKE ? FROM n", {binary_param}},
       {"SELECT ROUND(?, ?), TRUNCATE(d, ?) FROM n", {decimal_param, longlong_param, longlong_param}},
       {"SELECT ABS(?), FLOOR(?), SIGN(?)", {double_param, double_param, double_param}},
       {"SELECT SUBSTRING(?, ?, ?), LEFT(s, ?) FROM n", {string_param, longlong_param, longlong_param, longlong_param}},
       {"SELECT REPEAT(?, ?), LPAD(?, ?, ?)", {string_param, longlong_param, string_param, longlong_param, string_param}},
       {"SELECT LOCATE(?, ?, ?)", {string_param, string_param, longlong_param}},
       {"SELECT CONCAT(?, i) + i, LENGTH(?), HEX(?) FROM n", {string_param, string_param, string_param}},
       {"SELECT SUM(?) + 1, AVG(?), MAX(?) + 1, COUNT(?) = ? FROM n", {double_param, double_param, string_param, string_param, longlong_param}},
       {"SELECT CAST(? AS SIGNED), CAST(? AS DECIMAL(5,2)), CAST(? AS CHAR), CAST(? AS BINARY)", {longlong_param, decimal_param, string_param, binary_param}},
       {"SELECT CAST(? AS DATE), CAST(? AS DATETIME), CAST(? AS TIME)", {date_param, datetime_param, datetime_param}},
       {"SELECT DATE_ADD(?, INTERVAL ? DAY), dm + INTERVAL ? SECOND FROM n", {date_param, longlong_param, decimal_param}},
       {"SELECT DATEDIFF(?, ?), YEAR(?), DATE_FORMAT(?, ?)", {datetime_param, datetime_param, datetime_param, datetime_param, string_param}},
       {"SELECT TIMESTAMPDIFF(DAY, ?, ?), UNIX_TIMESTAMP(?), FROM_UNIXTIME(?)", {datetime_param, datetime_param, datetime_param, decimal_param}}});
}

TEST(ExecSessionPrepared, AFunctionsParameters) {
  NeighbourBed b;
  expect_parameters(
      b.s, {{"SELECT REVERSE(?), TRIM(? FROM ?), CONCAT_WS(?, ?), STRCMP(?, ?), STRCMP(d, ?) FROM n",
             {string_param, string_param, string_param, string_param, string_param, string_param, string_param, decimal_param}},
            {"SELECT RPAD(?, ?, ?), RIGHT(?, ?)", {string_param, longlong_param, string_param, string_param, longlong_param}},
            {"SELECT HOUR(?), LAST_DAY(?), TO_DAYS(?), WEEK(?, ?), YEARWEEK(?, ?)",
             {datetime_param, datetime_param, datetime_param, datetime_param, longlong_param, datetime_param, longlong_param}},
            {"SELECT FROM_DAYS(?), FROM_UNIXTIME(?, ?), MAKEDATE(?, ?)", {longlong_param, decimal_param, string_param, longlong_param, longlong_param}},
            {"SELECT MAKETIME(?, ?, ?), SEC_TO_TIME(?), TIME_TO_SEC(?)", {longlong_param, longlong_param, decimal_param, decimal_param, time_param}},
            {"SELECT TIMEDIFF(?, dm), TIMEDIFF(tm, ?), TIMEDIFF(?, ?) FROM n", {datetime_param, time_param, string_param, string_param}},
            {"SELECT ADDTIME(?, ?), SUBTIME(dm, ?), STR_TO_DATE(?, ?), TIME_FORMAT(?, ?) FROM n",
             {time_param, time_param, time_param, string_param, string_param, datetime_param, string_param}},
            {"SELECT DATE_ADD(?, INTERVAL ? HOUR), DATE_ADD(?, INTERVAL ? MONTH), DATE_ADD(?, INTERVAL ? DAY_HOUR), DATE_ADD(?, INTERVAL ? SECOND)",
             {datetime_param, longlong_param, date_param, longlong_param, datetime_param, string_param, datetime_param, decimal_param}},
            {"SELECT EXTRACT(YEAR FROM ?), DATE(?), TIME(?)", {datetime_param, date_param, datetime_param}},
            {"SELECT CEILING(?) = i, SIGN(?) = d, ROUND(?) = i FROM n", {longlong_param, double_param, decimal_param}},
            {"SELECT STD(?), VAR_POP(?), BIT_OR(?) FROM n", {decimal_param, decimal_param, {f::var_string, binary_set, 511, 31, bin_flag}}},
            {"SELECT CAST(? AS DOUBLE), CAST(? AS UNSIGNED), CONVERT(? USING latin1)", {double_param, longlong_param, {f::var_string, ai_ci, 262140, 31, 0}}},
            {"SELECT NOT (? + ?), CONCAT(? + ?, 'a'), MAX(? + ?)", {longlong_param, longlong_param, string_param, string_param, string_param, string_param}},
            {"SELECT ? IS TRUE, ? COLLATE utf8mb4_bin", {longlong_param, {f::var_string, ai_ci, 65532, 31, bin_flag}}},
            {"SELECT i ^ ?, d | ?, vb | ?, ? & ? & i FROM n", {longlong_param, decimal_param, binary_param, binary_param, binary_param}},
            {"SELECT 1 FROM n HAVING ?", {longlong_param}},
            {"SELECT 1 FROM n AS a JOIN n AS c ON ?", {longlong_param}},
            {"SELECT 1 FROM n WHERE -?", {longlong_param}}});
}

TEST(ExecSessionPrepared, AParameterIsTypedWhereverItStands) {
  NeighbourBed b;
  expect_parameters(b.s, {{"SELECT 1 FROM n WHERE d = ? AND dt > ?", {decimal_param, date_param}},
                          {"SELECT 1 FROM n WHERE ?", {longlong_param}},
                          {"SELECT 1 FROM n AS a JOIN n AS c ON a.d = ? AND c.dm < ?", {decimal_param, datetime_param}},
                          {"SELECT d AS q FROM n HAVING q > ?", {decimal_param}},
                          {"SELECT SUM(i) FROM n HAVING SUM(i) > ?", {decimal_param}},
                          {"SELECT 1 FROM n ORDER BY d + ?", {decimal_param}},
                          {"SELECT 1 FROM n ORDER BY ?", {string_param}},
                          {"SELECT (SELECT 1 FROM t WHERE n.d = ? LIMIT 1) FROM n", {decimal_param}},
                          {"SELECT EXISTS(SELECT 1 FROM n WHERE d = ?)", {decimal_param}},
                          {"SELECT 1 FROM n WHERE ? IN (SELECT d FROM n) AND ? = ANY (SELECT dt FROM n)", {decimal_param, date_param}},
                          {"SELECT q.k = ? FROM (SELECT d + ? AS k FROM n) AS q", {decimal_param, decimal_param}},
                          {"SELECT d + ? FROM n UNION SELECT ?", {decimal_param, string_param}},
                          {"SELECT bu = ? FROM n LIMIT ?", {unsigned_param, unsigned_param}},
                          {"INSERT INTO n (i, bu, d, r, s, vb, dt, dm, tm) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                           {longlong_param, unsigned_param, decimal_param, double_param, string_param, binary_param, date_param, datetime_param, time_param}},
                          {"INSERT INTO n (d) VALUES (? + 1)", {longlong_param}},
                          {"INSERT INTO n (i) VALUES (1) ON DUPLICATE KEY UPDATE d = ?", {decimal_param}},
                          {"UPDATE n SET d = ?, dt = ? WHERE r = ? LIMIT ?", {decimal_param, date_param, double_param, unsigned_param}},
                          {"UPDATE n, t SET n.d = ? WHERE n.dm = ? AND t.a = ?", {decimal_param, datetime_param, longlong_param}},
                          {"DELETE FROM n WHERE d = ?", {decimal_param}}});
}

// A parameter beside an unsigned column is unsigned, and is no LIMIT's count:
// it takes a value of another type as any other does.
TEST(ExecSessionPrepared, AnUnsignedParameterIsNotALimit) {
  NeighbourBed b;
  run(b.s, "PREPARE k FROM 'SELECT bu = ?, bu + ? FROM n LIMIT ?'");
  run(b.s, "SET @a = '5', @b = 1.5, @n = 1");
  EXPECT_EQ(values(run(b.s, "EXECUTE k USING @a, @b, @n")), (std::vector<std::optional<std::string>>{"1", "6.500000000000000000000000000000"}));
}

// Compared with a DECIMAL or a DOUBLE, an integer's parameter is read from its
// text as one: '1.5' is in (7, 1.50).
TEST(ExecSessionPrepared, AParameterIsReadAsItIsCompared) {
  NeighbourBed b;
  run(b.s, "UPDATE n SET i = 7");
  run(b.s, "SET @t = '1.5'");
  for (const std::string condition : {"? IN (i, d)", "? IN (i, r)", "? BETWEEN 1.2 AND i", "CASE ? WHEN i THEN 0 WHEN d THEN 1 END"}) {
    SCOPED_TRACE(condition);
    run(b.s, "PREPARE k FROM 'SELECT i FROM n WHERE " + condition + "'");
    EXPECT_EQ(values(run(b.s, "EXECUTE k USING @t")), (std::vector<std::optional<std::string>>{"7"}));
  }
}

// A whole date with a time makes a DATE's parameter a DATETIME, and has every
// type taken again, the DECIMAL's beside it too; a date alone, or a text that
// is no whole date, does not.
TEST(ExecSessionPrepared, ADatesParameterGivenATimeIsADatetime) {
  const auto types = [](NeighbourBed& b, const std::string& value) {
    run(b.s, "SET @v = " + value + ", @t = '1.5x'");
    const auto result = run(b.s, "EXECUTE k USING @v, @t");
    std::vector<uint8_t> out;
    for (const auto& column : result.result->columns) out.push_back(static_cast<uint8_t>(column.type.field_type));
    return out;
  };
  const std::vector<uint8_t> retyped{static_cast<uint8_t>(f::datetime), static_cast<uint8_t>(f::var_string)};
  const std::vector<uint8_t> held{static_cast<uint8_t>(f::date), static_cast<uint8_t>(f::newdecimal)};
  for (const std::string value : {"'2026-01-02 03:00:00'", "'2026-01-02 00:00:00'", "'20260102030000'", "20260102030000", "20260102000000"}) {
    SCOPED_TRACE(value);
    NeighbourBed b;
    run(b.s, "PREPARE k FROM 'SELECT IFNULL(?, dt), IFNULL(?, d) FROM n'");
    EXPECT_EQ(types(b, value), retyped);
    EXPECT_EQ(types(b, "'2026-01-02'"), retyped);
  }
  for (const std::string value : {"'2026-01-02'", "20260102", "'20260102'", "'x'", "5", "'2026-01-02x'", "'2026-01-02 03:00:00x'", "NULL"}) {
    SCOPED_TRACE(value);
    NeighbourBed b;
    run(b.s, "PREPARE k FROM 'SELECT IFNULL(?, dt), IFNULL(?, d) FROM n'");
    EXPECT_EQ(types(b, value), held);
  }
}

TEST(ExecSessionPrepared, ValuesReadAsTheTypeInferred) {
  NeighbourBed b;
  const auto answer = [&](const std::string& sql, const protocol::BoundValue& given) {
    const auto prepared = prepare(b.s, sql);
    return values(b.s.execute_prepared(prepared.id, b.s.bind(prepared.id, {given}))).at(0);
  };
  const auto text = [](const char* v) { return bound(f::string, std::string(v)); };
  EXPECT_EQ(answer("SELECT d + ? FROM n", text("2.25")), "3.750000000000000000000000000000");
  EXPECT_EQ(answer("SELECT d + ? FROM n", bound(f::longlong, int64_t{1})), "2.500000000000000000000000000000");
  EXPECT_EQ(answer("SELECT d + ? FROM n", bound(f::double_, 1.5)), "3");
  EXPECT_EQ(answer("SELECT d = ? FROM n", text("1.5x")), "1");
  EXPECT_EQ(answer("SELECT r + ? FROM n", text("1.5x")), "3");
  EXPECT_EQ(answer("SELECT dt = ? FROM n", text("2026-01-02")), "1");
  EXPECT_EQ(answer("SELECT dt = ? FROM n", bound(f::longlong, int64_t{20260102})), "1");
  EXPECT_EQ(answer("SELECT dt = ? FROM n", text("2026-01-02 03:00:00")), "0");
  EXPECT_EQ(answer("SELECT dt = ? FROM n", text("x")), std::nullopt);
  EXPECT_EQ(answer("SELECT dm > ? FROM n", text("2026-01-02")), "1");
  EXPECT_EQ(answer("SELECT tm = ? FROM n", text("03:04:05.5")), "1");
  EXPECT_EQ(answer("SELECT IFNULL(?, dt) FROM n", text("x")), "2026-01-02");
  EXPECT_EQ(answer("SELECT IFNULL(?, d) FROM n", text("x")), "0.000000000000000000000000000000");
  EXPECT_EQ(answer("SELECT COALESCE(NULL, ?)", text("ab")), "ab");
}

TEST(ExecSessionPrepared, ChangesAndLimits) {
  PreparedBed b;
  auto p = prepare(b.s, "INSERT INTO t VALUES (?, ?)");
  EXPECT_TRUE(p.columns.empty());
  EXPECT_EQ(typed(p.params), (std::vector<Typed>{longlong_param, {f::var_string, ai_ci, 65532, 31, 0}}));
  auto o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{9}), bound(f::null, std::monostate{})}));
  EXPECT_FALSE(o.result);
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(row(run(b.s, "SELECT a, b FROM t WHERE a = 9")), (std::vector<std::string>{"9", "NULL"}));
  p = prepare(b.s, "DELETE FROM t WHERE a = ?");
  EXPECT_EQ(typed(p.params), (std::vector<Typed>{longlong_param}));
  o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{9})}));
  EXPECT_EQ(o.affected_rows, 1u);
  // A value set into an integer column is a BIGINT parameter.
  p = prepare(b.s, "UPDATE t SET a = ? WHERE a = 2");
  EXPECT_EQ(typed(p.params), (std::vector<Typed>{longlong_param}));
  o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{7})}));
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(row(run(b.s, "SELECT a, b FROM t WHERE a = 7")), (std::vector<std::string>{"7", "y"}));

  p = prepare(b.s, "SELECT ? FROM t LIMIT ?");
  EXPECT_EQ(typed(p.params),
            (std::vector<Typed>{{f::var_string, ai_ci, 65532, 31, 0}, {f::longlong, binary_set, 21, 0, static_cast<uint16_t>(bin_flag | unsigned_flag)}}));
  o = b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{1}), bound(f::longlong, int64_t{1})}));
  EXPECT_EQ(typed(o.result->columns), (std::vector<Typed>{longlong_param}));
  ASSERT_EQ(o.result->rows.size(), 1u);
  EXPECT_EQ(values(o), (std::vector<std::optional<std::string>>{"1"}));
}

// A LIMIT or OFFSET placeholder as MySQL 8.4.13 reads what COM_STMT_EXECUTE
// binds to it (observed through mysql-connector-python's binary protocol): a
// negative integer is 1690, a DOUBLE or DECIMAL 1210, NULL is 0, and a
// string is read as strtoull reads it, its leading digits, a minus sign
// wrapping and past 2^64 the largest; no warnings.
TEST(ExecSessionPrepared, LimitParameters) {
  PreparedBed b;
  const auto p = prepare(b.s, "SELECT a FROM t ORDER BY a LIMIT ?");
  const auto rows = [&](protocol::BoundValue v) { return b.s.execute_prepared(p.id, b.s.bind(p.id, {std::move(v)})).result->rows.size(); };
  EXPECT_EQ(rows(bound(f::longlong, int64_t{1})), 1u);
  EXPECT_EQ(rows(bound(f::longlong, uint64_t{18446744073709551615u}, true)), 2u);
  EXPECT_EQ(rows(bound(f::null, std::monostate{})), 0u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("1"))), 1u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("1.9"))), 1u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("2x"))), 2u);
  EXPECT_EQ(rows(bound(f::var_string, std::string(" +1"))), 1u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("1e1"))), 1u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("0x2"))), 0u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("x"))), 0u);
  EXPECT_EQ(rows(bound(f::var_string, std::string(""))), 0u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("-1"))), 2u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("-0"))), 0u);
  EXPECT_EQ(rows(bound(f::var_string, std::string("99999999999999999999"))), 2u);
  EXPECT_TRUE(b.s.warnings().empty());

  auto r = refusal_of([&] { rows(bound(f::longlong, int64_t{-1})); });
  EXPECT_EQ(r.code, 1690);
  EXPECT_EQ(r.sqlstate, "22003");
  EXPECT_EQ(r.message, "signed integer value is out of range in 'mysqld_stmt_execute'");
  for (auto v : {bound(f::double_, 1.5), bound(f::double_, 2.0), bound(f::newdecimal, std::string("1"))}) {
    r = refusal_of([&] { rows(v); });
    EXPECT_EQ(r.code, 1210);
    EXPECT_EQ(r.sqlstate, "HY000");
    EXPECT_EQ(r.message, "Incorrect arguments to mysqld_stmt_execute");
  }

  // The offset alike: a string's leading digits, -1 past every row.
  const auto q = prepare(b.s, "SELECT a FROM t ORDER BY a LIMIT ?, 5");
  const auto from = [&](protocol::BoundValue v) { return b.s.execute_prepared(q.id, b.s.bind(q.id, {std::move(v)})).result->rows.size(); };
  EXPECT_EQ(from(bound(f::var_string, std::string("1"))), 1u);
  EXPECT_EQ(from(bound(f::var_string, std::string("-1"))), 0u);
  EXPECT_EQ(from(bound(f::null, std::monostate{})), 2u);
  EXPECT_EQ(refusal_of([&] { from(bound(f::longlong, int64_t{-5})); }).code, 1690);
}

// A parameter keeps the type an execute gave it until a value is of a wider
// class, an integer of the other signedness, or a date or time it could not
// hold (observed on 8.4.13 through COM_STMT_EXECUTE, as under EXECUTE).
TEST(ExecSessionPrepared, AParameterKeepsItsTypeFromOneExecuteToTheNext) {
  PreparedBed b;
  // A date or time as a result's column, which is not as a parameter is told.
  const Typed date_column{f::date, binary_set, 10, 0, bin_flag}, datetime_column{f::datetime, binary_set, 26, 6, bin_flag},
      time_column{f::time, binary_set, 17, 6, bin_flag};
  const auto integer = [](int64_t v) { return bound(f::longlong, v); };
  const auto text = [](const char* v) { return bound(f::var_string, std::string(v)); };
  const auto real = [](double v) { return bound(f::double_, v); };
  const auto null = bound(f::null, std::monostate{});
  const auto date = bound(f::date, std::string("\xea\x07\x0c\x0b", 4));
  const auto datetime = bound(f::datetime, std::string("\xe8\x07\x02\x1d\x0c\x22\x38", 7));
  const auto time = bound(f::time, std::string("\x00\x00\x00\x00\x00\x02\x03\x04", 8));
  struct Step {
    protocol::BoundValue given;
    Typed type;
    std::optional<std::string> value;
    std::string warning;
  };
  const auto follow = [&](const std::vector<Step>& steps) {
    const auto p = prepare(b.s, "SELECT ?");
    for (size_t i = 0; i < steps.size(); ++i) {
      SCOPED_TRACE("execute " + std::to_string(i));
      const auto o = b.s.execute_prepared(p.id, b.s.bind(p.id, {steps[i].given}));
      EXPECT_EQ(typed(o.result->columns), (std::vector<Typed>{steps[i].type}));
      EXPECT_EQ(values(o), (std::vector<std::optional<std::string>>{steps[i].value}));
      EXPECT_EQ(b.s.warnings().empty() ? "" : b.s.warnings()[0].message, steps[i].warning);
    }
  };
  follow({{integer(1), longlong_param, "1", ""},
          {text("x"), longlong_param, "0", "Truncated incorrect INTEGER value: 'x'"},
          {text("7"), longlong_param, "7", ""},
          {null, longlong_param, std::nullopt, ""},
          {real(1.5), double_param, "1.5", ""},
          {integer(1), double_param, "1", ""},
          {text("2x"), double_param, "2", "Truncated incorrect DOUBLE value: '2x'"},
          {bound(f::newdecimal, std::string("1.25")), double_param, "1.25", ""}});
  follow({{integer(1), longlong_param, "1", ""}, {text("1.5"), decimal_param, "1.5", ""}, {integer(1), decimal_param, "1", ""}});
  follow({{text("a"), string_param, "a", ""}, {integer(1), longlong_param, "1", ""}});
  follow({{bound(f::longlong, uint64_t{5}, true), unsigned_param, "5", ""}, {integer(-1), longlong_param, "-1", ""}});
  follow({{integer(1), longlong_param, "1", ""},
          {date, date_column, "2026-12-11", ""},
          {text("2026-01-02"), date_column, "2026-01-02", ""},
          {integer(20260102), date_column, "2026-01-02", ""},
          {text("x"), date_column, std::nullopt, "Incorrect datetime value: 'x'"},
          {real(1.5), date_column, std::nullopt, "Incorrect datetime value: '1.5'"},
          {null, date_column, std::nullopt, ""}});
  // MySQL keeps a DATETIME over a TIME and a TIME over a DATETIME, and loses
  // the date; a value here keeps its own type then.
  follow({{date, date_column, "2026-12-11", ""},
          {datetime, datetime_column, "2024-02-29 12:34:56.000000", ""},
          {date, datetime_column, "2026-12-11 00:00:00.000000", ""},
          {time, time_column, "02:03:04.000000", ""},
          {integer(1), time_column, "00:00:01.000000", ""},
          {text("x"), time_column, std::nullopt, "Truncated incorrect time value: 'x'"},
          {datetime, datetime_column, "2024-02-29 12:34:56.000000", ""}});

  // Every parameter is typed again with the one that has to be.
  const auto p = prepare(b.s, "SELECT ?, ?, ?");
  const auto types = [&](std::vector<protocol::BoundValue> given) {
    return typed(b.s.execute_prepared(p.id, b.s.bind(p.id, std::move(given))).result->columns);
  };
  EXPECT_EQ(types({integer(1), text("x"), date}), (std::vector<Typed>{longlong_param, string_param, date_column}));
  EXPECT_EQ(types({text("2"), text("x"), null}), (std::vector<Typed>{longlong_param, string_param, date_column}));
  EXPECT_EQ(types({real(1.5), integer(1), null}), (std::vector<Typed>{double_param, longlong_param, string_param}));

  // A LIMIT's count is refused whatever was bound before.
  const auto q = prepare(b.s, "SELECT ? LIMIT ?");
  const auto rows = [&](protocol::BoundValue v, protocol::BoundValue n) {
    return b.s.execute_prepared(q.id, b.s.bind(q.id, {std::move(v), std::move(n)})).result->rows.size();
  };
  EXPECT_EQ(rows(integer(1), integer(1)), 1u);
  EXPECT_EQ(rows(text("x"), text("1x")), 1u);
  EXPECT_EQ(refusal_of([&] { rows(integer(1), integer(-1)); }).code, 1690);
  EXPECT_EQ(refusal_of([&] { rows(integer(1), real(1.5)); }).code, 1210);
}

// In the database current at its prepare, whatever is current since
// (observed); and no statement that would change what that is.
TEST(ExecSessionPrepared, AStatementKeepsItsDatabase) {
  PreparedBed b;
  const auto p = prepare(b.s, "SELECT DATABASE(), b FROM t WHERE a = ?");
  run(b.s, "CREATE DATABASE other");
  run(b.s, "USE other");
  EXPECT_EQ(values(b.s.execute_prepared(p.id, b.s.bind(p.id, {bound(f::longlong, int64_t{2})}))), (std::vector<std::optional<std::string>>{"kv_prep", "y"}));
  EXPECT_EQ(row(run(b.s, "SELECT DATABASE()")), (std::vector<std::string>{"other"}));
  const auto drop = prepare(b.s, "DROP DATABASE other");
  b.s.execute_prepared(drop.id, {});
  EXPECT_EQ(row(run(b.s, "SELECT DATABASE()")), (std::vector<std::string>{"NULL"}));
  for (const char* text : {"USE kv_prep", "BEGIN", "START TRANSACTION", "SHOW WARNINGS", "ALTER DATABASE kv_prep CHARACTER SET utf8mb4",
                           "PREPARE p FROM 'SELECT 1'", "EXECUTE p", "DEALLOCATE PREPARE p"}) {
    SCOPED_TRACE(text);
    const auto r = refusal_of([&] { prepare(b.s, text); });
    EXPECT_EQ(r.code, 1295);
    EXPECT_EQ(r.sqlstate, "HY000");
    EXPECT_EQ(r.message, "This command is not supported in the prepared statement protocol yet");
  }
}

// A column's type reaches a parameter given to it whole, and those of an
// expression with no type of its own; a SELECT's items take their columns' in
// each part of a set operation (observed on MySQL 8.4.13, 2026-12-11).
TEST(ExecSessionPrepared, AColumnTypesWhatItIsGiven) {
  NeighbourBed b;
  for (const std::string form : {"INSERT INTO n (d) VALUES (", "INSERT INTO n (d) SELECT (", "REPLACE INTO n (d) SELECT (", "UPDATE n SET d = ("}) {
    expect_parameters(b.s, {{form + "?)", {decimal_param}},
                            {form + "-?)", {decimal_param}},
                            {form + "ABS(?))", {decimal_param}},
                            {form + "? + ?)", {decimal_param, decimal_param}},
                            {form + "IFNULL(?, ?))", {decimal_param, decimal_param}},
                            {form + "IF(?, ?, ?))", {longlong_param, decimal_param, decimal_param}},
                            {form + "CASE WHEN 1 THEN ? END)", {decimal_param}},
                            {form + "? + 1)", {longlong_param}},
                            {form + "? = ?)", {string_param, string_param}},
                            {form + "CONCAT(?))", {string_param}}});
  }
  expect_parameters(b.s, {{"INSERT INTO n (dt) VALUES (? + ?)", {date_param, date_param}}, {"INSERT INTO n (dt) VALUES (ROUND(?, 1))", {decimal_param}}});
}

TEST(ExecSessionPrepared, InsertSelectParameters) {
  NeighbourBed b;
  expect_parameters(b.s,
                    {{"INSERT INTO n (i, d, s, dt) SELECT ?, ?, ?, ?", {longlong_param, decimal_param, string_param, date_param}},
                     {"INSERT INTO n (i, d, s, dt) SELECT ?, ?, ?, ? FROM n", {longlong_param, decimal_param, string_param, date_param}},
                     {"INSERT INTO n (d) SELECT DISTINCT ? FROM n", {decimal_param}},
                     {"INSERT INTO n (d) SELECT ? FROM n GROUP BY i", {decimal_param}},
                     {"INSERT INTO n (d, i) SELECT ?, COUNT(*) FROM n", {decimal_param}},
                     {"INSERT INTO n (d) SELECT MAX(?)", {string_param}},
                     {"INSERT INTO n (d) SELECT ? UNION SELECT ?", {decimal_param, decimal_param}},
                     {"INSERT INTO n (d) SELECT 1 UNION ALL SELECT ?", {decimal_param}},
                     {"INSERT INTO n (d) SELECT ? FROM n INTERSECT SELECT ?", {decimal_param, decimal_param}},
                     {"INSERT INTO n (d) (SELECT ?) UNION (SELECT 1 UNION ALL SELECT ?) ORDER BY 1 LIMIT ?", {decimal_param, decimal_param, unsigned_param}},
                     {"INSERT INTO n (d) SELECT (SELECT ?)", {string_param}},
                     {"INSERT INTO n (d) SELECT x FROM (SELECT ? AS x) z", {string_param}},
                     {"INSERT INTO n (i, d, s) SELECT x.*, ? FROM (SELECT 1 a, 2 b) x", {string_param}},
                     {"INSERT INTO n (i, dt) SELECT x.*, ? FROM (SELECT 1 a) x GROUP BY a", {date_param}},
                     {"INSERT INTO n (i, d) SELECT x.*, ? FROM (SELECT 1 a) x JOIN (SELECT 2 b) y", {decimal_param}},
                     {"INSERT INTO n (d) SELECT ? AS x FROM n HAVING x > 1", {decimal_param}},
                     {"INSERT INTO n (d) SELECT ? AS x FROM n ORDER BY x LIMIT ?", {decimal_param, unsigned_param}},
                     {"INSERT INTO n (d) SELECT i FROM n WHERE dt = ?", {date_param}},
                     {"INSERT INTO n (d) SELECT 1 FROM n WHERE (SELECT ?) = 1", {string_param}},
                     {"INSERT INTO n (i) SELECT ? ON DUPLICATE KEY UPDATE d = ?", {longlong_param, decimal_param}}});
  // Its rows are described to nobody.
  EXPECT_TRUE(prepare(b.s, "INSERT INTO n (i) SELECT i FROM n").columns.empty());
  // Nothing is inserted until it runs.
  EXPECT_EQ(row(run(b.s, "SELECT COUNT(*) FROM n")), (std::vector<std::string>{"1"}));
}

// An INSERT's columns, its count of values and what it reads are checked at
// the prepare (observed on MySQL 8.4.13, 2026-12-11).
TEST(ExecSessionPrepared, AnInsertIsCheckedAtThePrepare) {
  NeighbourBed b;
  const auto refused = [&](const std::string& sql, int code, const std::string& message) {
    SCOPED_TRACE(sql);
    const auto r = refusal_of([&] { prepare(b.s, sql); });
    EXPECT_EQ(r.code, code);
    EXPECT_EQ(r.message, message);
  };
  for (const std::string source : {"SELECT ", "VALUES ("}) {
    const std::string end = source == "SELECT " ? "" : ")";
    refused("INSERT INTO n (i, d) " + source + "?" + end, 1136, "Column count doesn't match value count at row 1");
    refused("INSERT INTO n (i, nope) " + source + "?, ?" + end, 1054, "Unknown column 'nope' in 'field list'");
    refused("INSERT INTO n (i, i) " + source + "?, ?" + end, 1110, "Column 'i' specified twice");
    refused("INSERT INTO n (i) " + source + "?" + end + " ON DUPLICATE KEY UPDATE nope = ?", 1054, "Unknown column 'nope' in 'field list'");
  }
  refused("INSERT INTO n (i) SELECT nope FROM n WHERE i = ?", 1054, "Unknown column 'nope' in 'field list'");
  refused("INSERT INTO n (i) SELECT i FROM nope WHERE i = ?", 1146, "Table 'kv_prep.nope' doesn't exist");
}

TEST(ExecSessionPrepared, WhatIsRefused) {
  PreparedBed b;
  // A table that is not there, at the prepare.
  auto r = refusal_of([&] { prepare(b.s, "SELECT * FROM nope WHERE a = ?"); });
  EXPECT_EQ(r.code, 1146);
  EXPECT_EQ(r.message, "Table 'kv_prep.nope' doesn't exist");
  r = refusal_of([&] { prepare(b.s, "INSERT INTO nope VALUES (?)"); });
  EXPECT_EQ(r.code, 1146);
  // A column that is not there, at the prepare (observed).
  r = refusal_of([&] { prepare(b.s, "UPDATE t SET nope = ?"); });
  EXPECT_EQ(r.code, 1054);
  EXPECT_EQ(r.sqlstate, "42S22");
  EXPECT_EQ(r.message, "Unknown column 'nope' in 'field list'");
  // What the text query refuses as not built, the prepare refuses alike.
  r = refusal_of([&] { prepare(b.s, "INSERT INTO t TABLE t"); });
  EXPECT_EQ(r.code, 1235);
  EXPECT_EQ(r.message, "This version of Kvasir doesn't yet support 'INSERT ... TABLE'");
  // An id not prepared, or closed.
  r = refusal_of([&] { b.s.execute_prepared(5, {}); });
  EXPECT_EQ(r.code, 1243);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_EQ(r.message, "Unknown prepared statement handler (5) given to mysqld_stmt_execute");
  const auto p = prepare(b.s, "SELECT 1");
  EXPECT_EQ(b.s.parameter_types(p.id, "mysqld_stmt_execute").size(), 0u);
  b.s.close_prepared(p.id);
  b.s.close_prepared(p.id);
  EXPECT_EQ(refusal_of([&] { b.s.parameter_types(p.id, "mysqld_stmt_reset"); }).message,
            "Unknown prepared statement handler (" + std::to_string(p.id) + ") given to mysqld_stmt_reset");
  // COM_RESET_CONNECTION forgets them.
  const auto q = prepare(b.s, "SELECT 1");
  b.s.reset();
  EXPECT_EQ(refusal_of([&] { b.s.execute_prepared(q.id, {}); }).code, 1243);
  // At most max_prepared_statements.
  PreparedBed many;
  for (size_t i = 0; i < max_prepared_statements; ++i) prepare(many.s, "SELECT 1");
  r = refusal_of([&] { prepare(many.s, "SELECT 1"); });
  EXPECT_EQ(r.code, 1461);
  EXPECT_EQ(r.sqlstate, "42000");
  EXPECT_EQ(r.message, "Can't create more than max_prepared_stmt_count statements (current value: 16382)");
}

// PREPARE, EXECUTE and DEALLOCATE PREPARE (the manual's "Prepared
// Statements"; observed on MySQL 8.4.13). The differential session holds the
// values each type gives; these are what a client of one session relies on.
TEST(ExecSessionPreparedSql, ANamedStatementRunsWithItsVariables) {
  PreparedBed b;
  run(b.s, "PREPARE p FROM 'SELECT b FROM t WHERE a = ?'");
  run(b.s, "SET @a = 2");
  EXPECT_EQ(row(run(b.s, "EXECUTE P USING @a")), (std::vector<std::string>{"y"}));
  run(b.s, "SET @a = 1");
  EXPECT_EQ(row(run(b.s, "EXECUTE p USING @a")), (std::vector<std::string>{"x"}));
  run(b.s, "SET @q = 'INSERT INTO t VALUES (?, ?)', @a = 3, @b = 'z'");
  run(b.s, "PREPARE p FROM @q");
  EXPECT_EQ(run(b.s, "EXECUTE p USING @a, @b").affected_rows, 1u);
  EXPECT_EQ(row(run(b.s, "SELECT b FROM t WHERE a = 3")), (std::vector<std::string>{"z"}));
  run(b.s, "DEALLOCATE PREPARE p");
  const auto r = refusal(b.s, "EXECUTE p USING @a, @b");
  EXPECT_EQ(r.code, 1243);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_EQ(r.message, "Unknown prepared statement handler (p) given to EXECUTE");
  EXPECT_EQ(refusal(b.s, "DROP PREPARE p").message, "Unknown prepared statement handler (p) given to DEALLOCATE PREPARE");
}

TEST(ExecSessionPreparedSql, WhatIsRefused) {
  PreparedBed b;
  run(b.s, "PREPARE p FROM 'SELECT ?'");
  auto r = refusal(b.s, "EXECUTE p");
  EXPECT_EQ(r.code, 1210);
  EXPECT_EQ(r.message, "Incorrect arguments to EXECUTE");
  // A PREPARE that fails has dropped the one of its name.
  EXPECT_EQ(refusal(b.s, "PREPARE p FROM 'SELEC'").code, 1064);
  EXPECT_EQ(refusal(b.s, "EXECUTE p USING @a").code, 1243);
  EXPECT_EQ(refusal(b.s, "PREPARE p FROM ''").code, 1065);
  for (const char* text : {"PREPARE q FROM ''SELECT 1''", "EXECUTE q", "DEALLOCATE PREPARE q", "USE kv_prep", "BEGIN", "SHOW WARNINGS"}) {
    r = refusal(b.s, std::string("PREPARE p FROM '") + text + "'");
    EXPECT_EQ(r.code, 1295) << text;
    EXPECT_EQ(r.message, "This command is not supported in the prepared statement protocol yet");
  }
  // A LIMIT takes an integer only.
  run(b.s, "PREPARE p FROM 'SELECT a FROM t ORDER BY a LIMIT ?'");
  run(b.s, "SET @one = 1, @text = '1', @less = -1, @none = NULL");
  EXPECT_EQ(run(b.s, "EXECUTE p USING @one").result->rows.size(), 1u);
  EXPECT_EQ(run(b.s, "EXECUTE p USING @none").result->rows.size(), 0u);
  EXPECT_EQ(refusal(b.s, "EXECUTE p USING @text").code, 1210);
  r = refusal(b.s, "EXECUTE p USING @less");
  EXPECT_EQ(r.code, 1690);
  EXPECT_EQ(r.message, "unsigned integer value is out of range in 'EXECUTE'");
}

// Observed: the synonyms are warned of as the text is read, by the PREPARE
// and not the EXECUTE, and before a syntax error after them.
TEST(ExecSessionPreparedSql, DeprecatedSynonymsAreWarnedOf) {
  PreparedBed b;
  const std::string synonym = "'|| as a synonym for OR' is deprecated and will be removed in a future release. Please use OR instead";
  run(b.s, "SELECT 1 || 0");
  EXPECT_EQ(row(run(b.s, "SHOW WARNINGS")), (std::vector<std::string>{"Warning", "1287", synonym}));
  run(b.s, "PREPARE p FROM 'SELECT 1 || 0'");
  EXPECT_EQ(row(run(b.s, "SHOW WARNINGS")), (std::vector<std::string>{"Warning", "1287", synonym}));
  run(b.s, "EXECUTE p");
  EXPECT_TRUE(run(b.s, "SHOW WARNINGS").result->rows.empty());
  EXPECT_EQ(refusal(b.s, "PREPARE p FROM 'SELECT 1 || 0 FROM FROM'").code, 1064);
  EXPECT_EQ(run(b.s, "SHOW WARNINGS").result->rows.size(), 2u);
}

TEST(ExecSessionPreparedSql, ItRunsInTheDatabaseOfItsPrepare) {
  PreparedBed b;
  run(b.s, "PREPARE p FROM 'SELECT COUNT(*) FROM t'");
  run(b.s, "PREPARE bad FROM 'INSERT INTO t VALUES (1, NULL)'");
  run(b.s, "CREATE DATABASE other");
  run(b.s, "USE other");
  EXPECT_EQ(row(run(b.s, "EXECUTE p")), (std::vector<std::string>{"2"}));
  EXPECT_EQ(row(run(b.s, "SELECT DATABASE()")), (std::vector<std::string>{"other"}));
  // A failure leaves the session's own too.
  EXPECT_EQ(refusal(b.s, "EXECUTE bad").code, 1062);
  EXPECT_EQ(row(run(b.s, "SELECT DATABASE()")), (std::vector<std::string>{"other"}));
  // One that drops the session's own leaves it with none.
  run(b.s, "PREPARE gone FROM 'DROP DATABASE other'");
  run(b.s, "USE kv_prep");
  run(b.s, "EXECUTE gone");
  EXPECT_EQ(row(run(b.s, "SELECT DATABASE()")), (std::vector<std::string>{"kv_prep"}));
  run(b.s, "PREPARE gone FROM 'DROP DATABASE kv_prep'");
  run(b.s, "EXECUTE gone");
  EXPECT_EQ(row(run(b.s, "SELECT DATABASE()")), (std::vector<std::string>{"NULL"}));
}

TEST(ExecSessionPreparedSql, NamesAndIdsAreCountedTogether) {
  PreparedBed b;
  const auto first = prepare(b.s, "SELECT 1");
  run(b.s, "PREPARE p FROM 'SELECT 2'");
  // Neither takes the other's place.
  EXPECT_EQ(values(b.s.execute_prepared(first.id, {})), (std::vector<std::optional<std::string>>{"1"}));
  EXPECT_EQ(row(run(b.s, "EXECUTE p")), (std::vector<std::string>{"2"}));
  for (size_t i = 2; i < max_prepared_statements; ++i) prepare(b.s, "SELECT 1");
  EXPECT_EQ(refusal(b.s, "PREPARE q FROM 'SELECT 1'").code, 1461);
  // The same name again takes its own place.
  run(b.s, "PREPARE p FROM 'SELECT 3'");
  EXPECT_EQ(row(run(b.s, "EXECUTE p")), (std::vector<std::string>{"3"}));
  // COM_RESET_CONNECTION forgets the names.
  b.s.reset();
  EXPECT_EQ(refusal(b.s, "EXECUTE p").code, 1243);
}

TEST(ExecSession, TransactionsShowInTheStatusFlags) {
  auto s = make();
  constexpr uint16_t in_trans = 1, autocommit = 2;
  EXPECT_EQ(s.status_flags(), autocommit);
  run(s, "BEGIN");
  EXPECT_EQ(s.status_flags(), in_trans | autocommit);
  run(s, "COMMIT");
  EXPECT_EQ(s.status_flags(), autocommit);
  // SERVER_STATUS_IN_TRANS_READONLY beside SERVER_STATUS_IN_TRANS (the
  // protocol's status flags).
  constexpr uint16_t read_only = 0x2000;
  run(s, "START TRANSACTION READ ONLY");
  EXPECT_TRUE(s.in_transaction());
  EXPECT_EQ(s.status_flags(), in_trans | autocommit | read_only);
  run(s, "ROLLBACK");
  EXPECT_EQ(s.status_flags(), autocommit);
  EXPECT_FALSE(s.in_transaction());
  run(s, "SET autocommit = 0");
  EXPECT_EQ(s.status_flags(), 0);
  run(s, "BEGIN");
  // Turning autocommit on commits the transaction open.
  run(s, "SET autocommit = 1");
  EXPECT_FALSE(s.in_transaction());
  EXPECT_EQ(s.status_flags(), autocommit);
}

TEST(ExecSession, WarningsBelongToTheLastStatement) {
  auto s = make();
  run(s, "SELECT 1/0");
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].code, 1365);
  run(s, "SELECT 1");
  EXPECT_TRUE(s.warnings().empty());
  run(s, "SET wait_timeout = 0");
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].code, 1292);
}

TEST(ExecSession, ShowWarningsListsTheLastStatementsDiagnostics) {
  auto s = make();
  run(s, "SELECT 1/0, '1.5x'+0");
  auto o = run(s, "SHOW WARNINGS");
  const auto& cols = o.result->columns;
  ASSERT_EQ(cols.size(), 3u);
  EXPECT_EQ(cols[0].name, "Level");
  EXPECT_EQ(cols[0].type.field_type, f::var_string);
  EXPECT_EQ(cols[0].type.length, 28u);
  EXPECT_EQ(cols[0].type.flags, c::not_null);
  EXPECT_EQ(cols[1].name, "Code");
  EXPECT_EQ(cols[1].type.field_type, f::long_);
  EXPECT_EQ(cols[1].type.length, 5u);
  EXPECT_EQ(cols[1].type.flags, c::not_null | c::unsigned_ | c::binary | c::num);
  EXPECT_EQ(cols[2].name, "Message");
  EXPECT_EQ(cols[2].type.length, 2048u);
  ASSERT_EQ(o.result->rows.size(), 2u);
  EXPECT_EQ(row(o, 0), (std::vector<std::string>{"Warning", "1365", "Division by 0"}));
  EXPECT_EQ(row(o, 1), (std::vector<std::string>{"Warning", "1292", "Truncated incorrect DOUBLE value: '1.5x'"}));
  // SHOW WARNINGS leaves them where they are.
  EXPECT_EQ(run(s, "SHOW WARNINGS").result->rows.size(), 2u);
  EXPECT_EQ(run(s, "SHOW WARNINGS LIMIT 1").result->rows.size(), 1u);
  EXPECT_EQ(run(s, "SHOW WARNINGS LIMIT 1, 5").result->rows.size(), 1u);
  EXPECT_TRUE(run(s, "SHOW ERRORS").result->rows.empty());
  o = run(s, "SHOW COUNT(*) WARNINGS");
  EXPECT_EQ(o.result->columns[0].name, "@@session.warning_count");
  EXPECT_EQ(o.result->columns[0].type.length, 21u);
  EXPECT_EQ(row(o), (std::vector<std::string>{"2"}));
  EXPECT_EQ(row(run(s, "SELECT @@warning_count, @@error_count")), (std::vector<std::string>{"2", "0"}));
  run(s, "SELECT 1");
  EXPECT_TRUE(run(s, "SHOW WARNINGS").result->rows.empty());
}

TEST(ExecSession, AnErrorIsInTheDiagnostics) {
  auto s = make();
  EXPECT_EQ(refusal(s, "SELECT nope").code, 1054);
  auto o = run(s, "SHOW ERRORS");
  ASSERT_EQ(o.result->rows.size(), 1u);
  EXPECT_EQ(row(o), (std::vector<std::string>{"Error", "1054", "Unknown column 'nope' in 'field list'"}));
  EXPECT_EQ(run(s, "SHOW WARNINGS").result->rows.size(), 1u);
  EXPECT_EQ(row(run(s, "SHOW COUNT(*) ERRORS")), (std::vector<std::string>{"1"}));
  // A statement that never reached the session: the connection records it.
  s.record_error(1064, "You have an error");
  EXPECT_EQ(row(run(s, "SHOW ERRORS")), (std::vector<std::string>{"Error", "1064", "You have an error"}));
}

TEST(ExecSession, AnErrorsRowCount) {
  // -1 after any failure, and FOUND_ROWS() is still the last result's.
  auto s = make();
  run(s, "SELECT 1 UNION ALL SELECT 2");
  run(s, "SET @x = 1");
  EXPECT_EQ(refusal(s, "SET @x = nope").code, 1054);
  EXPECT_EQ(row(run(s, "SELECT ROW_COUNT(), FOUND_ROWS()")), (std::vector<std::string>{"-1", "2"}));
  run(s, "SET @x = 1");
  s.record_error(1064, "You have an error");
  EXPECT_EQ(row(run(s, "SELECT ROW_COUNT(), FOUND_ROWS()")), (std::vector<std::string>{"-1", "1"}));
}

// COLLATION(), CHARSET() and COERCIBILITY() (the manual, "Information
// Functions"; observed on MySQL 8.4.13, 2026-12-11).
TEST(ExecSession, CollationFunctions) {
  using V = std::vector<std::string>;
  auto s = make();
  auto o = run(s, "SELECT COLLATION('a'), CHARSET('a'), COERCIBILITY('a')");
  EXPECT_EQ(row(o), (V{"utf8mb4_0900_ai_ci", "utf8mb4", "4"}));
  const auto& cols = o.result->columns;
  EXPECT_EQ(cols[0].type.field_type, f::var_string);
  EXPECT_EQ(cols[0].type.length, 256u);
  EXPECT_EQ(cols[0].type.decimals, 31);
  EXPECT_EQ(cols[0].type.flags, 0);
  EXPECT_EQ(cols[2].type.field_type, f::longlong);
  EXPECT_EQ(cols[2].type.length, 10u);
  EXPECT_EQ(cols[2].type.flags, c::not_null | c::binary | c::num);
  EXPECT_EQ(row(run(s, "SELECT COLLATION(NULL), COERCIBILITY(NULL), CHARSET(1), COERCIBILITY(1)")), (V{"binary", "6", "binary", "5"}));
  EXPECT_EQ(row(run(s, "SELECT COERCIBILITY('a' COLLATE utf8mb4_bin), COERCIBILITY(USER()), COERCIBILITY(CAST(1 AS CHAR))")), (V{"0", "3", "2"}));
  run(s, "SET @s = 'a', @n = 1");
  EXPECT_EQ(row(run(s, "SELECT COLLATION(@s), COERCIBILITY(@s), COLLATION(@n), COERCIBILITY(@n)")), (V{"utf8mb4_0900_ai_ci", "2", "binary", "2"}));
  EXPECT_EQ(row(run(s, "SELECT COLLATION(COLLATION('a')), COERCIBILITY(CHARSET('a')), COERCIBILITY(COERCIBILITY('a'))")), (V{"utf8mb3_general_ci", "4", "5"}));
  EXPECT_EQ(refusal(s, "SELECT COERCIBILITY()").code, 1582);
  EXPECT_EQ(refusal(s, "SELECT COLLATION((1, 2))").code, 1241);
  EXPECT_EQ(refusal(s, "SELECT COLLATION(nope)").code, 1054);
}

// The argument is typed and never evaluated: no warnings, and a subquery of
// two rows is no error.
TEST(ExecSession, CollationFunctionsDoNotEvaluate) {
  using V = std::vector<std::string>;
  auto s = make();
  EXPECT_EQ(row(run(s, "SELECT COLLATION(CAST('x' AS SIGNED)), COERCIBILITY(1 / 0)")), (V{"binary", "5"}));
  EXPECT_TRUE(run(s, "SHOW WARNINGS").result->rows.empty());
  EXPECT_EQ(row(run(s, "SELECT COLLATION((SELECT 'a' UNION SELECT 'b'))")), (V{"utf8mb4_0900_ai_ci"}));
}

// A derived table's column is as coercible as the expression it selects,
// save a MIN or MAX of a string selected bare, which is a column's.
TEST(ExecSession, ADerivedColumnKeepsItsCoercibility) {
  using V = std::vector<std::string>;
  auto s = make();
  const auto coercibility = [&](const std::string& query) { return row(run(s, "SELECT COERCIBILITY(x) FROM (" + query + ") q"))[0]; };
  EXPECT_EQ(coercibility("SELECT 'a' x"), "4");
  EXPECT_EQ(coercibility("SELECT 'a' COLLATE utf8mb4_bin x"), "0");
  EXPECT_EQ(coercibility("SELECT USER() x"), "3");
  EXPECT_EQ(coercibility("SELECT 1 x"), "5");
  EXPECT_EQ(coercibility("SELECT NULL x"), "6");
  EXPECT_EQ(coercibility("SELECT y x FROM (SELECT 'a' y) p"), "4");
  EXPECT_EQ(coercibility("SELECT 'a' x UNION SELECT 'a' COLLATE utf8mb4_bin"), "0");
  EXPECT_EQ(coercibility("SELECT USER() x UNION SELECT 'a' LIMIT 1"), "3");
  EXPECT_EQ(coercibility("SELECT MAX('a') x"), "2");
  EXPECT_EQ(coercibility("SELECT CONCAT(MAX('a'), 'b') x"), "4");
  EXPECT_EQ(row(run(s, "SELECT x = 'A' FROM (SELECT 'a' COLLATE utf8mb4_bin x) q")), (V{"0"}));
  EXPECT_EQ(refusal(s, "SELECT x = 'A' COLLATE utf8mb4_0900_ai_ci FROM (SELECT 'a' COLLATE utf8mb4_bin x) q").code, 1267);
}

TEST(ExecSession, SessionFunctions) {
  auto s = make();
  run(s, "SET @x = 1");
  auto o =
      run(s, "SELECT CONNECTION_ID(), VERSION(), USER(), CURRENT_USER(), SESSION_USER(), SYSTEM_USER(), LAST_INSERT_ID(), ROW_COUNT(), SCHEMA(), CURRENT_USER");
  EXPECT_EQ(row(o), (std::vector<std::string>{"7", "8.4.13-kvasir", "root@10.0.0.1", "root@%", "root@10.0.0.1", "root@10.0.0.1", "0", "0", "NULL", "root@%"}));
  const auto& cols = o.result->columns;
  EXPECT_EQ(cols[0].type.field_type, f::longlong);
  EXPECT_EQ(cols[0].type.length, 21u);
  EXPECT_EQ(cols[0].type.flags, c::not_null | c::unsigned_ | c::binary | c::num);
  EXPECT_EQ(cols[1].type.field_type, f::var_string);
  EXPECT_EQ(cols[1].type.length, 52u);
  EXPECT_EQ(cols[1].type.flags, c::not_null);
  EXPECT_EQ(cols[2].type.length, 1152u);
  EXPECT_EQ(cols[2].type.flags, 0);
  EXPECT_EQ(cols[6].type.flags, c::not_null | c::unsigned_ | c::binary | c::num);
  EXPECT_EQ(cols[7].type.flags, c::not_null | c::binary | c::num);
  EXPECT_EQ(cols[7].type.length, 21u);
  EXPECT_EQ(cols[9].name, "CURRENT_USER");
  // After a SELECT, ROW_COUNT() is -1 and FOUND_ROWS() its rows.
  EXPECT_EQ(row(run(s, "SELECT ROW_COUNT(), FOUND_ROWS()")), (std::vector<std::string>{"-1", "1"}));
}

// The manual's examples (String Comparison Functions, STRCMP): -1, 0 or 1
// by the collation the two arguments aggregate to, NULL for a NULL, and 1267
// for collations that cannot be reconciled. Connector/C++'s getTables uses it.
// CAST and CONVERT beyond what the differential gate holds: a multibyte
// CHAR cut by characters, BINARY cut by bytes, a hex literal and a DOUBLE as
// DECIMAL; the character sets and types not built yet refused (1235).
TEST(ExecSession, Casts) {
  auto s = make();
  EXPECT_EQ(row(run(s, "SELECT CAST('héllo' AS CHAR(2)), CAST('héllo' AS BINARY(2)), CAST(X'0102' AS DECIMAL), CAST(2.25e0 AS DECIMAL(3,1))")),
            (std::vector<std::string>{"hé", "h\xc3", "258", "2.3"}));
  EXPECT_EQ(s.warnings().size(), 2u);
  EXPECT_EQ(s.warnings()[0].message, "Truncated incorrect CHAR(2) value: 'héllo'");
  EXPECT_EQ(s.warnings()[1].message, "Truncated incorrect BINARY(2) value: 'héllo'");
  EXPECT_EQ(row(run(s, "SELECT CAST(X'41' AS SIGNED), CAST(-1e30 AS SIGNED), CAST(1e30 AS UNSIGNED), CAST(-12.5 AS DECIMAL(2,0))")),
            (std::vector<std::string>{"65", "-9223372036854775808", "18446744073709551615", "-13"}));
  EXPECT_EQ(
      row(run(s, "SELECT CAST('1e-2' AS DECIMAL(5,3)), CAST('12.5e-1' AS DECIMAL(5,2)), CAST(2.5e0 AS UNSIGNED), CAST(18446744073709551615 AS DECIMAL(20,0))")),
      (std::vector<std::string>{"0.010", "1.25", "3", "18446744073709551615"}));
  EXPECT_EQ(row(run(s, "SELECT CAST('a' AS CHAR CHARACTER SET latin1)")), (std::vector<std::string>{"a"}));
  EXPECT_EQ(refusal(s, "SELECT CAST('a' AS CHAR CHARACTER SET latin2)").code, 1235);
  // An unsigned number, a DOUBLE and a hex literal as dates and times.
  EXPECT_EQ(row(run(s, "SELECT CAST(18446744073709551615 AS DATE), CAST(20240203e0 AS DATE), CAST(X'01' AS TIME), CAST(10203.5e0 AS TIME)")),
            (std::vector<std::string>{"NULL", "2024-02-03", "00:00:01", "01:02:04"}));
  EXPECT_EQ(refusal(s, "SELECT CAST('2024' AS YEAR)").message, "This version of Kvasir doesn't yet support 'CAST AS YEAR'");
  EXPECT_EQ(refusal(s, "SELECT CAST(TIME '10:00:00' AS DATE)").message, "This version of Kvasir doesn't yet support 'CAST of a TIME AS DATE'");
}

// NOW() and its kin read the session's wall clock at the statement's start,
// in its time zone (SYSTEM is UTC), the UTC ones in UTC; a fraction is cut,
// not rounded; past 6 digits is 1426 naming the function as MySQL does.
TEST(ExecSession, TheClock) {
  struct SteppedClock : dannan::contract::WallClock {
    uint64_t ms = 0;
    uint64_t micro = 0;
    uint64_t unix_ms() const noexcept override { return ms; }
    uint64_t unix_us() const noexcept override { return ms * 1000 + micro; }
  } clock;
  clock.ms = 1709210096789;  // 2024-02-29 12:34:56.789 UTC
  clock.micro = 123;         // and 123 microseconds (Dannan 0.12.0's unix_us)
  DrivenSession s(registry(), node_catalog(), node_store(), clock, SessionInfo{"root", "localhost", 1});
  EXPECT_EQ(row(run(s, "SELECT NOW(), NOW(3), CURDATE(), CURTIME(), UTC_TIMESTAMP(6), CURRENT_TIMESTAMP, SYSDATE(1), CURTIME(2)")),
            (std::vector<std::string>{"2024-02-29 12:34:56", "2024-02-29 12:34:56.789", "2024-02-29", "12:34:56", "2024-02-29 12:34:56.789123",
                                      "2024-02-29 12:34:56", "2024-02-29 12:34:56.7", "12:34:56.78"}));
  run(s, "SET time_zone = '+10:00'");
  EXPECT_EQ(row(run(s, "SELECT NOW(), UTC_TIMESTAMP(), CURRENT_DATE, UTC_DATE(), UTC_TIME()")),
            (std::vector<std::string>{"2024-02-29 22:34:56", "2024-02-29 12:34:56", "2024-02-29", "2024-02-29", "12:34:56"}));
  run(s, "SET time_zone = '-13:00'");
  EXPECT_EQ(row(run(s, "SELECT LOCALTIMESTAMP, LOCALTIME(), CURRENT_TIME"))[0], "2024-02-28 23:34:56");
  clock.ms += 1000;
  EXPECT_EQ(row(run(s, "SELECT NOW() + 0"))[0], "20240228233457");
  // A TIME read as a date takes the statement's date, in the session's zone.
  EXPECT_EQ(row(run(s, "SELECT YEAR(TIME '10:00:00'), DATE(TIME '25:00:00'), DAYOFMONTH(TIME '-01:00:00')")),
            (std::vector<std::string>{"2024", "2024-02-29", "27"}));
  EXPECT_EQ(refusal(s, "SELECT NOW(7)").message, "Too-big precision 7 specified for 'now'. Maximum is 6.");
  EXPECT_EQ(refusal(s, "SELECT CURTIME(9)").message, "Too-big precision 9 specified for 'curtime'. Maximum is 6.");
  EXPECT_EQ(refusal(s, "SELECT CURDATE(1)").code, 1582);
}

// Date arithmetic (observed on MySQL 8.4.13, TODO/2026-11-23-temporal-
// notes.md): a TIME moved by a day or longer, or read as a date, takes the
// statement's date; a TIME past 838:59:59, or a date past 9999-12-31, is
// NULL with 1441.
TEST(ExecSession, Intervals) {
  struct SteppedClock : dannan::contract::WallClock {
    uint64_t ms = 0;
    uint64_t unix_ms() const noexcept override { return ms; }
  } clock;
  clock.ms = 1709210096789;  // 2024-02-29 12:34:56.789 UTC
  DrivenSession s(registry(), node_catalog(), node_store(), clock, SessionInfo{"root", "localhost", 1});
  EXPECT_EQ(row(run(s,
                    "SELECT TIME '10:00:00' + INTERVAL 1 DAY, ADDDATE(TIME '10:00:00', 1), TIMESTAMPDIFF(HOUR, TIME '10:00:00', '2024-02-29 12:00'), "
                    "EXTRACT(DAY FROM TIME '30:00:00'), EXTRACT(DAY_HOUR FROM TIME '30:00:00')")),
            (std::vector<std::string>{"2024-03-01 10:00:00", "2024-03-01 10:00:00", "2", "1", "30"}));
  EXPECT_EQ(row(run(s,
                    "SELECT DATE_ADD(TIME '23:00:00', INTERVAL 2 HOUR), DATE_SUB(TIME '01:00:00', INTERVAL '1:30' HOUR_MINUTE), "
                    "TIME '-01:02:03.5' + INTERVAL 1 SECOND")),
            (std::vector<std::string>{"25:00:00", "-00:30:00", "-01:02:02.5"}));
  EXPECT_EQ(row(run(s, "SELECT TIME '838:00:00' + INTERVAL 1 HOUR, DATE '9999-12-31' + INTERVAL 1 DAY, DATE '2024-01-01' + INTERVAL '1 2 3' DAY_HOUR")),
            (std::vector<std::string>{"NULL", "NULL", "NULL"}));
  ASSERT_EQ(s.warnings().size(), 3u);
  EXPECT_EQ(s.warnings()[0].message, "Datetime function: time field overflow");
  EXPECT_EQ(s.warnings()[1].message, "Datetime function: datetime field overflow");
  EXPECT_EQ(s.warnings()[2].message, "Datetime function: date_add_interval field overflow");
  // DATE_FORMAT reads a TIME on the statement's date; TIME_FORMAT signs a
  // negative TIME once and refuses a date's specifiers.
  EXPECT_EQ(row(run(s,
                    "SELECT DATE_FORMAT(TIME '100:00:00', '%H %d %T'), TIME_FORMAT(TIME '-01:02:03', '%H %T'), TIME_FORMAT('10:00', '%j'), "
                    "WEEK(TIME '10:00:00', 3)")),
            (std::vector<std::string>{"04 04 04:00:00", "-01 01:02:03", "NULL", "9"}));
  // UNIX_TIMESTAMP and FROM_UNIXTIME in the session's zone; a TIME on the
  // statement's date.
  EXPECT_EQ(row(run(s, "SELECT UNIX_TIMESTAMP(), UNIX_TIMESTAMP('2024-02-29 12:34:56'), FROM_UNIXTIME(1709210096), UNIX_TIMESTAMP(TIME '00:00:01')")),
            (std::vector<std::string>{"1709210096", "1709210096", "2024-02-29 12:34:56", "1709164801"}));
  run(s, "SET time_zone = '+01:00'");
  EXPECT_EQ(row(run(s, "SELECT UNIX_TIMESTAMP('2024-02-29 13:34:56'), FROM_UNIXTIME(1709210096, '%H:%i')")), (std::vector<std::string>{"1709210096", "13:34"}));
  run(s, "SET time_zone = '+00:00'");
  // STR_TO_DATE's type follows a format folded from constants; a column's
  // varying format gives DATETIME(6).
  EXPECT_EQ(row(run(s, "SELECT STR_TO_DATE('2024-02-29', CONCAT('%Y-', '%m-%d')), STR_TO_DATE('10:00', LOWER('%H:%I'))")),
            (std::vector<std::string>{"2024-02-29", "10:00:00"}));
  // Day number 365 and under is the zero date; a year moves to year 0.
  EXPECT_EQ(row(run(s, "SELECT DATE '0001-01-01' - INTERVAL 1 DAY, DATE '0001-01-01' + INTERVAL -1 YEAR")),
            (std::vector<std::string>{"0000-00-00", "0000-01-01"}));
}

// DEFAULT CURRENT_TIMESTAMP and ON UPDATE CURRENT_TIMESTAMP (observed on
// MySQL 8.4.13, TODO/2026-11-23-temporal-notes.md): an omitted column, or
// DEFAULT, takes the statement's time at the column's fraction digits; an
// UPDATE (plain, multiple-table, or ON DUPLICATE KEY UPDATE) that changes a
// row stamps its ON UPDATE columns it does not set; one that changes
// nothing leaves them.
TEST(ExecSession, ClockDefaults) {
  struct SteppedClock : dannan::contract::WallClock {
    uint64_t ms = 0;
    uint64_t unix_ms() const noexcept override { return ms; }
  } clock;
  clock.ms = 1709210096789;  // 2024-02-29 12:34:56.789 UTC
  txn::Store rows;
  catalog::Catalog node{rows, test::counting_ids()};
  DrivenSession s(registry(), node, rows, clock, SessionInfo{"root", "localhost", 1});
  run(s, "CREATE DATABASE c; USE c");
  run(s,
      "CREATE TABLE t (id INT PRIMARY KEY, a DATETIME DEFAULT CURRENT_TIMESTAMP, b TIMESTAMP(3) NOT NULL DEFAULT NOW(3) ON UPDATE "
      "LOCALTIMESTAMP(3), c DATETIME ON UPDATE CURRENT_TIMESTAMP, n INT)");
  run(s, "INSERT INTO t (id, n) VALUES (1, 1)");
  EXPECT_EQ(row(run(s, "SELECT a, b, c FROM t")), (std::vector<std::string>{"2024-02-29 12:34:56", "2024-02-29 12:34:56.789", "NULL"}));
  clock.ms += 60000;
  run(s, "UPDATE t SET n = 2");
  EXPECT_EQ(row(run(s, "SELECT a, b, c FROM t")), (std::vector<std::string>{"2024-02-29 12:34:56", "2024-02-29 12:35:56.789", "2024-02-29 12:35:56"}));
  clock.ms += 60000;
  EXPECT_EQ(run(s, "UPDATE t SET n = 2").affected_rows, 0u);
  EXPECT_EQ(row(run(s, "SELECT b FROM t"))[0], "2024-02-29 12:35:56.789");
  // What an UPDATE sets is its own.
  run(s, "UPDATE t SET n = 3, c = '2000-01-01 00:00:00'");
  EXPECT_EQ(row(run(s, "SELECT b, c FROM t")), (std::vector<std::string>{"2024-02-29 12:36:56.789", "2000-01-01 00:00:00"}));
  run(s, "UPDATE t SET a = DEFAULT");
  EXPECT_EQ(row(run(s, "SELECT a FROM t"))[0], "2024-02-29 12:36:56");
  clock.ms += 60000;
  run(s, "INSERT INTO t (id, n) VALUES (1, 4) ON DUPLICATE KEY UPDATE n = VALUES(n)");
  EXPECT_EQ(row(run(s, "SELECT b, n FROM t"))[0], "2024-02-29 12:37:56.789");
  clock.ms += 60000;
  run(s, "CREATE TABLE u (id INT PRIMARY KEY, t_id INT)");
  run(s, "INSERT INTO u VALUES (1, 1)");
  run(s, "UPDATE t JOIN u ON t.id = u.t_id SET t.n = 5");
  EXPECT_EQ(row(run(s, "SELECT b FROM t"))[0], "2024-02-29 12:38:56.789");
  // The session's zone.
  run(s, "SET time_zone = '+01:00'");
  run(s, "INSERT INTO t (id, n) VALUES (2, 1)");
  EXPECT_EQ(row(run(s, "SELECT a FROM t WHERE id = 2"))[0], "2024-02-29 13:38:56");

  EXPECT_EQ(refusal(s, "CREATE TABLE bad (a DATETIME(3) DEFAULT CURRENT_TIMESTAMP)").message, "Invalid default value for 'a'");
  EXPECT_EQ(refusal(s, "CREATE TABLE bad (a DATE DEFAULT NOW())").message, "Invalid default value for 'a'");
  EXPECT_EQ(refusal(s, "CREATE TABLE bad (a INT ON UPDATE CURRENT_TIMESTAMP)").message, "Invalid ON UPDATE clause for 'a' column");
  EXPECT_EQ(refusal(s, "CREATE TABLE bad (a DATETIME ON UPDATE CURRENT_TIMESTAMP(2))").message, "Invalid ON UPDATE clause for 'a' column");
  EXPECT_EQ(refusal(s, "CREATE TABLE bad (a DATETIME ON UPDATE NOW(999))").code, 1294);
  EXPECT_THROW(run(s, "CREATE TABLE bad (a DATETIME ON UPDATE 1)"), sql::SyntaxError);
}

TEST(ExecSession, Strcmp) {
  auto s = make();
  EXPECT_EQ(row(run(s, "SELECT STRCMP('text', 'text2'), STRCMP('text2', 'text'), STRCMP('text', 'text'), STRCMP(NULL, 'a'), STRCMP('a', NULL)")),
            (std::vector<std::string>{"-1", "1", "0", "NULL", "NULL"}));
  run(s,
      "SET @s1 = _utf8mb4 'x' COLLATE utf8mb4_0900_ai_ci, @s2 = _utf8mb4 'X' COLLATE utf8mb4_0900_ai_ci, "
      "@s3 = _utf8mb4 'x' COLLATE utf8mb4_0900_as_cs, @s4 = _utf8mb4 'X' COLLATE utf8mb4_0900_as_cs");
  EXPECT_EQ(row(run(s, "SELECT STRCMP(@s1, @s2), STRCMP(@s3, @s4), STRCMP(@s1, @s3 COLLATE utf8mb4_0900_ai_ci)")), (std::vector<std::string>{"0", "-1", "0"}));
  const auto mixed = refusal(s, "SELECT STRCMP(@s1, @s3)");
  EXPECT_EQ(mixed.code, 1267);
  EXPECT_EQ(mixed.message, "Illegal mix of collations (utf8mb4_0900_ai_ci,IMPLICIT) and (utf8mb4_0900_as_cs,IMPLICIT) for operation 'strcmp'");
  EXPECT_EQ(refusal(s, "SELECT STRCMP('a')").code, 1582);
}

TEST(ExecSession, ColumnNames) {
  auto s = make();
  const auto o = run(s, "SELECT 1+1, 'abc', 1 AS one, @@version_comment, @a");
  std::vector<std::string> names;
  for (const auto& c : o.result->columns) names.push_back(c.name);
  EXPECT_EQ(names, (std::vector<std::string>{"1+1", "abc", "one", "@@version_comment", "@a"}));
}

// A generated name is cut to at most 255 bytes, a character whole, with no
// warning (observed on MySQL 8.4.13: 300 a's give 255, 200 é's 127 of them).
TEST(ExecSession, AGeneratedColumnNameIsCutTo255Bytes) {
  auto s = make();
  std::string e;
  for (int i = 0; i < 200; ++i) e += "é";
  const auto o = run(s, "SELECT LENGTH('" + std::string(300, 'a') + "'), '" + e + "'");
  EXPECT_EQ(o.result->columns[0].name, "LENGTH('" + std::string(247, 'a'));
  std::string cut;
  for (int i = 0; i < 127; ++i) cut += "é";
  EXPECT_EQ(o.result->columns[1].name, cut);
  EXPECT_EQ(row(o), (std::vector<std::string>{"300", e}));
  EXPECT_TRUE(s.warnings().empty());
}

// Under DISTINCT, an ORDER BY expression that is not a select item may name
// only the list's columns: else 3065, naming the expression's position and
// the first other column (observed on MySQL 8.4.13).
TEST(ExecSession, DistinctOrdersOnlyByWhatItLists) {
  txn::Store rows;
  catalog::Catalog node{rows, test::counting_ids()};
  auto s = make(node, rows);
  run(s, "CREATE DATABASE kv_d");
  run(s, "CREATE TABLE kv_d.t (a INT PRIMARY KEY, b INT, c INT)");
  run(s, "INSERT INTO kv_d.t VALUES (1, 2, 3), (2, 2, 1)");
  const auto message = [](int n, const std::string& column) {
    return "Expression #" + std::to_string(n) + " of ORDER BY clause is not in SELECT list, references column '" + column +
           "' which is not in SELECT list; this is incompatible with DISTINCT";
  };
  auto r = refusal(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY c");
  EXPECT_EQ(r.code, 3065);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_EQ(r.message, message(1, "kv_d.t.c"));
  EXPECT_EQ(refusal(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY a").message, message(1, "kv_d.t.a"));
  EXPECT_EQ(refusal(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY b, c").message, message(2, "kv_d.t.c"));
  EXPECT_EQ(refusal(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY c + b").message, message(1, "kv_d.t.c"));
  EXPECT_EQ(refusal(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY ABS(c)").message, message(1, "kv_d.t.c"));
  EXPECT_EQ(refusal(s, "SELECT DISTINCT b FROM kv_d.t AS u ORDER BY c DESC").message, message(1, "kv_d.u.c"));
  EXPECT_EQ(refusal(s, "SELECT DISTINCT b + c FROM kv_d.t ORDER BY c").message, message(1, "kv_d.t.c"));

  EXPECT_EQ(row(run(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY b + 1")), (std::vector<std::string>{"2"}));
  EXPECT_EQ(row(run(s, "SELECT DISTINCT b AS x FROM kv_d.t ORDER BY x")), (std::vector<std::string>{"2"}));
  EXPECT_EQ(row(run(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY 1")), (std::vector<std::string>{"2"}));
  EXPECT_EQ(row(run(s, "SELECT DISTINCT b FROM kv_d.t ORDER BY t.b")), (std::vector<std::string>{"2"}));
  EXPECT_EQ(row(run(s, "SELECT DISTINCT b + c FROM kv_d.t ORDER BY b + c")), (std::vector<std::string>{"3"}));
  EXPECT_EQ(row(run(s, "SELECT DISTINCT b, c FROM kv_d.t ORDER BY c")), (std::vector<std::string>{"2", "1"}));
  EXPECT_EQ(row(run(s, "SELECT DISTINCT * FROM kv_d.t ORDER BY c")), (std::vector<std::string>{"2", "2", "1"}));
  // Without DISTINCT, any column.
  EXPECT_EQ(row(run(s, "SELECT b FROM kv_d.t ORDER BY c")), (std::vector<std::string>{"2"}));
}

// Leading blanks and control characters leave a name; an alias keeps at most
// 256 bytes, a character whole, and an alias changed is warned of, 1466 with
// its unchanged text or 1474 when nothing is left; a generated name changes
// without a warning (observed on MySQL 8.4.13).
TEST(ExecSession, AnAliasIsTrimmedAndCutWithAWarning) {
  auto s = make();
  const auto names = [](const Outcome& o) {
    std::vector<std::string> out;
    for (const auto& c : o.result->columns) out.push_back(c.name);
    return out;
  };
  auto o = run(s, "SELECT 1 AS '  x', '  y', 2 AS '\tt'");
  EXPECT_EQ(names(o), (std::vector<std::string>{"x", "y", "t"}));
  ASSERT_EQ(s.warnings().size(), 2u);
  EXPECT_EQ(s.warnings()[0].code, 1466);
  EXPECT_EQ(s.warnings()[0].message, "Leading spaces are removed from name '  x'");
  EXPECT_EQ(s.warnings()[1].message, "Leading spaces are removed from name '\tt'");

  o = run(s, "SELECT 1 AS ' '");
  EXPECT_EQ(names(o), (std::vector<std::string>{""}));
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].code, 1474);
  EXPECT_EQ(s.warnings()[0].message, "Name ' ' has become ''");

  const std::string b(300, 'b');
  std::string ae = "a";
  for (int i = 0; i < 200; ++i) ae += "é";
  o = run(s, "SELECT 1 AS " + b + ", 2 AS `" + ae + "`");
  EXPECT_EQ(names(o)[0], std::string(256, 'b'));
  EXPECT_EQ(names(o)[1], ae.substr(0, 255));
  ASSERT_EQ(s.warnings().size(), 2u);
  EXPECT_EQ(s.warnings()[0].message, "Leading spaces are removed from name '" + b + "'");

  // From a table, the same.
  run(s, "CREATE DATABASE kv_alias");
  run(s, "CREATE TABLE kv_alias.t (a INT)");
  o = run(s, "SELECT a AS '  z' FROM kv_alias.t");
  EXPECT_EQ(names(o), (std::vector<std::string>{"z"}));
  EXPECT_EQ(s.warnings().size(), 1u);
  run(s, "DROP DATABASE kv_alias");
}

// CREATE DATABASE, DROP DATABASE, SHOW DATABASES and USE, observed on MySQL
// 8.4.13, 2026-11-16 (lower_case_table_names = 0).
TEST(ExecSession, Databases) {
  txn::Store rows;
  catalog::Catalog node{rows, test::counting_ids()};
  auto s = make(node, rows);
  auto other = make(node, rows);
  const auto expect_refused = [&](const std::string& sql, uint16_t code, const std::string& state, const std::string& message) {
    SCOPED_TRACE(sql);
    const auto r = refusal(s, sql);
    EXPECT_EQ(r.code, code);
    EXPECT_EQ(r.sqlstate, state);
    EXPECT_EQ(r.message, message);
  };

  auto o = run(s, "CREATE DATABASE kv_probe");
  EXPECT_FALSE(o.result);
  EXPECT_EQ(o.affected_rows, 1u);
  expect_refused("CREATE DATABASE kv_probe", 1007, "HY000", "Can't create database 'kv_probe'; database exists");
  // IF NOT EXISTS: one row affected all the same, and a note.
  o = run(s, "CREATE DATABASE IF NOT EXISTS kv_probe");
  EXPECT_EQ(o.affected_rows, 1u);
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].level, "Note");
  EXPECT_EQ(s.warnings()[0].code, 1007);
  run(s, "CREATE SCHEMA kv_Probe");
  run(s, "CREATE DATABASE kv_probe2 CHARACTER SET utf8mb4 COLLATE utf8mb4_bin");
  run(s, "CREATE DATABASE `kv.probe`");
  expect_refused("CREATE DATABASE kv_probe4 COLLATE nope", 1273, "HY000", "Unknown collation: 'nope'");
  expect_refused("CREATE DATABASE kv_probe5 CHARACTER SET utf8mb4 COLLATE latin1_swedish_ci", 1253, "42000",
                 "COLLATION 'latin1_swedish_ci' is not valid for CHARACTER SET 'utf8mb4'");
  expect_refused("CREATE DATABASE `kv probe `", 1102, "42000", "Incorrect database name 'kv probe '");
  const std::string long_name(65, 'a');
  expect_refused("CREATE DATABASE " + long_name, 1059, "42000", "Identifier name '" + long_name + "' is too long");
  expect_refused("CREATE DATABASE information_schema", 1044, "42000", "Access denied for user 'root'@'10.0.0.1' to database 'information_schema'");
  // Kvasir's own refusal: a character set it does not yet convert.
  expect_refused("CREATE DATABASE kv_probe3 DEFAULT CHARSET = latin2", 1235, "42000", "This version of Kvasir doesn't yet support 'character set latin2'");

  expect_refused("CREATE DATABASE kv_probe3 COLLATE latin2_bin", 1235, "42000", "This version of Kvasir doesn't yet support 'collation latin2_bin'");
  // Nor does it encrypt a database, or hold one read-only.
  expect_refused("CREATE DATABASE kv_probe3 ENCRYPTION 'Y'", 1235, "42000", "This version of Kvasir doesn't yet support 'ENCRYPTION = 'Y''");
  expect_refused("ALTER DATABASE kv_probe ENCRYPTION 'N' ENCRYPTION 'y'", 1235, "42000", "This version of Kvasir doesn't yet support 'ENCRYPTION = 'Y''");
  expect_refused("ALTER DATABASE kv_probe COLLATE latin1_bin READ ONLY = 1", 1235, "42000", "This version of Kvasir doesn't yet support 'READ ONLY = 1'");
  expect_refused("ALTER DATABASE kv_probe3 READ ONLY = 1", 3503, "42Y07", "Database 'kv_probe3' doesn't exist");
  EXPECT_EQ(run(s, "ALTER DATABASE kv_probe ENCRYPTION 'Y' ENCRYPTION 'N'").affected_rows, 1u);

  // Another session of the node sees them.
  run(other, "USE kv_probe");
  EXPECT_EQ(other.database(), "kv_probe");

  o = run(s, "SHOW DATABASES LIKE 'kv%'");
  ASSERT_TRUE(o.result);
  ASSERT_EQ(o.result->columns.size(), 1u);
  const auto& column = o.result->columns[0];
  EXPECT_EQ(column.name, "Database (kv%)");
  EXPECT_EQ(column.type.field_type, f::var_string);
  EXPECT_EQ(column.type.collation, 255);
  EXPECT_EQ(column.type.length, 256u);
  EXPECT_EQ(column.type.decimals, 0);
  EXPECT_EQ(column.type.flags, c::not_null | c::binary | c::no_default_value);
  std::vector<std::string> names;
  for (size_t i = 0; i < o.result->rows.size(); ++i) names.push_back(row(o, i).at(0));
  EXPECT_EQ(names, (std::vector<std::string>{"kv.probe", "kv_Probe", "kv_probe", "kv_probe2"}));
  o = run(s, "SHOW SCHEMAS LIKE 'kv_probe'");
  names.clear();
  for (size_t i = 0; i < o.result->rows.size(); ++i) names.push_back(row(o, i).at(0));
  EXPECT_EQ(names, (std::vector<std::string>{"kv.probe", "kv_probe"}));
  EXPECT_EQ(run(s, "SHOW DATABASES").result->columns[0].name, "Database");

  run(s, "USE kv_probe");
  expect_refused("SELECT * FROM kv_probe.t", 1146, "42S02", "Table 'kv_probe.t' doesn't exist");
  expect_refused("SELECT * FROM t", 1146, "42S02", "Table 'kv_probe.t' doesn't exist");
  o = run(s, "DROP DATABASE kv_probe");
  EXPECT_EQ(o.affected_rows, 0u);
  // Dropping the current database leaves none current.
  EXPECT_FALSE(s.database());
  expect_refused("DROP DATABASE kv_probe", 1008, "HY000", "Can't drop database 'kv_probe'; database doesn't exist");
  // Known difference: MySQL's OK packet counts one warning here but its
  // diagnostics area is left empty (SHOW WARNINGS lists nothing,
  // @@warning_count is 0); Kvasir keeps the note its OK packet counts.
  o = run(s, "DROP DATABASE IF EXISTS kv_probe");
  EXPECT_EQ(o.affected_rows, 0u);
  ASSERT_EQ(s.warnings().size(), 1u);
  EXPECT_EQ(s.warnings()[0].code, 1008);
  expect_refused("USE kv_probe", 1049, "42000", "Unknown database 'kv_probe'");
  run(s, "DROP SCHEMA kv_Probe");
  EXPECT_EQ(node.database_names(), (std::vector<std::string>{"kv.probe", "kv_probe2"}));
  EXPECT_EQ(node.database("kv_probe2")->collation, "utf8mb4_bin");
}

// A result column's definition, as the probe printed it: type, collation,
// length, decimals and flags.
struct Shape {
  uint8_t field_type;
  uint16_t collation;
  uint32_t length;
  uint8_t decimals;
  uint16_t flags;
  friend bool operator==(const Shape&, const Shape&) = default;
};

std::ostream& operator<<(std::ostream& out, const Shape& s) {
  return out << "{" << int(s.field_type) << ", " << s.collation << ", " << s.length << ", " << int(s.decimals) << ", " << s.flags << "}";
}

std::vector<Shape> shapes(const Outcome& o) {
  std::vector<Shape> out;
  for (const auto& col : o.result.value().columns) out.push_back({col.type.field_type, col.type.collation, col.type.length, col.type.decimals, col.type.flags});
  return out;
}

// A session on a node of its own, with database pt current.
struct TableBed {
  txn::Store rows;
  catalog::Catalog node{rows, test::counting_ids()};
  DrivenSession s = make(node, rows);
  TableBed() { run(s, "CREATE DATABASE pt; USE pt"); }
  // Another client of the same node.
  DrivenSession other() {
    auto o = make(node, rows);
    run(o, "USE pt");
    return o;
  }

  void expect_refused(const std::string& sql, uint16_t code, const std::string& state, const std::string& message) {
    SCOPED_TRACE(sql);
    const auto r = refusal(s, sql);
    EXPECT_EQ(r.code, code);
    EXPECT_EQ(r.sqlstate, state);
    EXPECT_EQ(r.message, message);
  }
  void expect_warnings(const std::vector<Warning>& expected) {
    ASSERT_EQ(s.warnings().size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
      EXPECT_EQ(s.warnings()[i].level, expected[i].level) << i;
      EXPECT_EQ(s.warnings()[i].code, expected[i].code) << i;
      EXPECT_EQ(s.warnings()[i].message, expected[i].message) << i;
    }
  }
};

constexpr uint16_t bin = 63, ai = 255;
constexpr uint16_t num = c::num, nn = c::not_null, pri = c::primary_key, uni = c::unique_key, mul = c::multiple_key, part = c::part_key,
                   nodef = c::no_default_value, autoinc = c::auto_increment, uns = c::unsigned_, zf = c::zerofill, blob = c::blob, binflag = c::binary;

// Observed on MySQL 8.4.13, 2026-11-19: between two IMPLICIT strings,
// utf8mb4 outranks utf8mb3, its superset, even utf8mb3_bin (v = mb compares
// without case); a tie of two utf8mb4 or two utf8mb3 collations is as
// before.
TEST(ExecSessionTables, Utf8mb4OutranksUtf8mb3) {
  TableBed b;
  run(b.s, "CREATE TABLE sup (v VARCHAR(10), m VARCHAR(4) CHARACTER SET utf8mb3, mb VARCHAR(4) CHARACTER SET utf8mb3 COLLATE utf8mb3_bin)");
  run(b.s, "INSERT INTO sup VALUES ('M', 'm', 'm')");
  auto o = run(b.s, "SELECT CONCAT(m, v), v = m, m = v, v < m, CONCAT(m, 'a'), CONCAT(mb, v), v = mb, IFNULL(m, v), v LIKE m FROM sup");
  EXPECT_EQ(row(o), (std::vector<std::string>{"mM", "1", "1", "0", "ma", "mM", "1", "m", "1"}));
  const Shape compared{f::longlong, bin, 1, 0, binflag | num};
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::var_string, ai, 56, 31, 0},
                                           compared,
                                           compared,
                                           compared,
                                           {f::var_string, ai, 20, 31, 0},
                                           {f::var_string, ai, 56, 31, 0},
                                           compared,
                                           {f::var_string, ai, 40, 31, 0},
                                           compared}));
  o = run(b.s, "SELECT COALESCE(v, m, mb) FROM sup");
  EXPECT_EQ(row(o), (std::vector<std::string>{"M"}));
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::var_string, ai, 40, 31, 0}}));
}

// Observed on MySQL 8.4.13, 2026-12-10.
TEST(ExecSessionTables, Utf8mb3UnicodeCiColumns) {
  TableBed b;
  run(b.s,
      "CREATE TABLE v (id INT, g VARCHAR(5) CHARACTER SET utf8mb3, b VARCHAR(5) CHARACTER SET utf8mb3 COLLATE utf8mb3_bin, "
      "n VARCHAR(5) COLLATE utf8mb3_unicode_ci, m VARCHAR(5) CHARACTER SET utf8mb4, UNIQUE KEY (n))");
  run(b.s, "INSERT INTO v VALUES (1, 'ß', 'ß', 'ß', 'ß')");
  b.expect_refused("INSERT INTO v (n) VALUES ('SS')", 1062, "23000", "Duplicate entry 'SS' for key 'v.n'");
  auto o = run(b.s, "SELECT n = m, b = n, n = 'SS', b = 'SS', n LIKE 'ss' FROM v");
  EXPECT_EQ(row(o), (std::vector<std::string>{"1", "1", "1", "0", "0"}));
  // COLLATE takes a utf8mb3 collation over a utf8mb3 string only.
  o = run(b.s,
          "SELECT g COLLATE utf8mb3_unicode_ci = 'ss', b COLLATE utf8mb3_unicode_ci = 'SS', n COLLATE utf8mb3_bin = 'SS', "
          "n COLLATE utf8mb3_general_ci = 's' FROM v");
  EXPECT_EQ(row(o), (std::vector<std::string>{"1", "1", "0", "1"}));
  b.expect_refused("SELECT g = n FROM v", 1267, "HY000",
                   "Illegal mix of collations (utf8mb3_general_ci,IMPLICIT) and (utf8mb3_unicode_ci,IMPLICIT) for operation '='");
  b.expect_refused("SELECT m COLLATE utf8mb3_unicode_ci FROM v", 1253, "42000", "COLLATION 'utf8mb3_unicode_ci' is not valid for CHARACTER SET 'utf8mb4'");
  b.expect_refused("SELECT n COLLATE utf8mb4_unicode_ci FROM v", 1253, "42000", "COLLATION 'utf8mb4_unicode_ci' is not valid for CHARACTER SET 'utf8mb3'");
  b.expect_refused("CREATE TABLE w (c VARCHAR(5) CHARACTER SET utf8mb4 COLLATE utf8mb3_unicode_ci)", 1253, "42000",
                   "COLLATION 'utf8mb3_unicode_ci' is not valid for CHARACTER SET 'utf8mb4'");
}

TEST(ExecSessionTables, Utf8mb3Databases) {
  TableBed b;
  run(b.s, "CREATE DATABASE kv_three CHARACTER SET utf8mb3");
  run(b.s, "USE kv_three");
  EXPECT_EQ(row(run(b.s, "SELECT @@character_set_database, @@collation_database")), (std::vector<std::string>{"utf8mb3", "utf8mb3_general_ci"}));
  run(b.s, "CREATE DATABASE kv_three_uni COLLATE utf8mb3_unicode_ci");
  run(b.s, "USE kv_three_uni");
  EXPECT_EQ(row(run(b.s, "SELECT @@character_set_database, @@collation_database")), (std::vector<std::string>{"utf8mb3", "utf8mb3_unicode_ci"}));
  run(b.s, "CREATE TABLE t (c VARCHAR(5))");
  run(b.s, "INSERT INTO t VALUES ('ß')");
  EXPECT_EQ(row(run(b.s, "SELECT c = 'SS' FROM t")), (std::vector<std::string>{"1"}));
  b.expect_refused("CREATE DATABASE kv_three_not CHARACTER SET utf8mb3 COLLATE utf8mb4_bin", 1253, "42000",
                   "COLLATION 'utf8mb4_bin' is not valid for CHARACTER SET 'utf8mb3'");
}

// The numeric types' columns: MySQL 8.4.13, 2026-11-16.
TEST(ExecSessionTables, NumericColumns) {
  TableBed b;
  auto o = run(b.s,
               "CREATE TABLE t2 (a TINYINT, b SMALLINT, c MEDIUMINT, d INT, e BIGINT, f TINYINT UNSIGNED, g INT UNSIGNED ZEROFILL, "
               "h BIGINT UNSIGNED, i INT(5), j BOOL, k BOOLEAN, l INTEGER)");
  EXPECT_FALSE(o.result);
  EXPECT_EQ(o.affected_rows, 0u);
  o = run(b.s, "SELECT * FROM t2");
  EXPECT_TRUE(o.result->rows.empty());
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::tiny, bin, 4, 0, num},
                                           {f::short_, bin, 6, 0, num},
                                           {f::int24, bin, 9, 0, num},
                                           {f::long_, bin, 11, 0, num},
                                           {f::longlong, bin, 20, 0, num},
                                           {f::tiny, bin, 3, 0, uns | num},
                                           {f::long_, bin, 10, 0, uns | zf | num},
                                           {f::longlong, bin, 20, 0, uns | num},
                                           {f::long_, bin, 5, 0, num},
                                           {f::tiny, bin, 1, 0, num},
                                           {f::tiny, bin, 1, 0, num},
                                           {f::long_, bin, 11, 0, num}}));
  const auto& first = o.result->columns[0];
  EXPECT_EQ(first.name, "a");
  EXPECT_EQ(first.schema, "pt");
  EXPECT_EQ(first.table, "t2");
  EXPECT_EQ(first.original_table, "t2");
  EXPECT_EQ(first.original_name, "a");

  run(b.s,
      "CREATE TABLE t3 (a DECIMAL, b DECIMAL(10,2), c DECIMAL(65,30), d NUMERIC(5), e FLOAT, f DOUBLE, g FLOAT(7,3), h DOUBLE(10,4), i REAL, "
      "j DECIMAL(5,2) UNSIGNED, k FLOAT(30), l DOUBLE PRECISION, m DEC(4,1), n FIXED(3), o DECIMAL(0), p FLOAT(255,30), q FLOAT(24), r FLOAT(0))");
  o = run(b.s, "SELECT * FROM t3");
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::newdecimal, bin, 11, 0, num},
                                           {f::newdecimal, bin, 12, 2, num},
                                           {f::newdecimal, bin, 67, 30, num},
                                           {f::newdecimal, bin, 6, 0, num},
                                           {f::float_, bin, 12, 31, num},
                                           {f::double_, bin, 22, 31, num},
                                           {f::float_, bin, 7, 3, num},
                                           {f::double_, bin, 10, 4, num},
                                           {f::double_, bin, 22, 31, num},
                                           {f::newdecimal, bin, 6, 2, uns | num},
                                           {f::double_, bin, 22, 31, num},
                                           {f::double_, bin, 22, 31, num},
                                           {f::newdecimal, bin, 6, 1, num},
                                           {f::newdecimal, bin, 4, 0, num},
                                           {f::newdecimal, bin, 11, 0, num},
                                           {f::float_, bin, 255, 30, num},
                                           {f::float_, bin, 12, 31, num},
                                           {f::float_, bin, 12, 31, num}}));
}

TEST(ExecSessionTables, StringColumns) {
  TableBed b;
  run(b.s,
      "CREATE TABLE t4 (a CHAR, b CHAR(10), c VARCHAR(20), d BINARY(4), e VARBINARY(8), f TEXT, g TINYTEXT, h MEDIUMTEXT, i LONGTEXT, j BLOB, "
      "k TINYBLOB, l MEDIUMBLOB, m LONGBLOB, n VARCHAR(5) CHARACTER SET utf8mb3, o VARCHAR(5) COLLATE utf8mb4_bin, p CHAR(3) BINARY, q TEXT(100), "
      "r BLOB(300), s VARCHAR(10) CHARACTER SET binary, t NATIONAL CHAR(2), u NCHAR(2), v NVARCHAR(3), w CHAR(0))");
  const auto o = run(b.s, "SELECT * FROM t4");
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::string, ai, 4, 0, 0},
                                           {f::string, ai, 40, 0, 0},
                                           {f::var_string, ai, 80, 0, 0},
                                           {f::string, bin, 4, 0, binflag},
                                           {f::var_string, bin, 8, 0, binflag},
                                           {f::blob, ai, 262140, 0, blob},
                                           {f::blob, ai, 1020, 0, blob},
                                           {f::blob, ai, 67108860, 0, blob},
                                           {f::blob, ai, 4294967295u, 0, blob},
                                           {f::blob, bin, 65535, 0, blob | binflag},
                                           {f::blob, bin, 255, 0, blob | binflag},
                                           {f::blob, bin, 16777215, 0, blob | binflag},
                                           {f::blob, bin, 4294967295u, 0, blob | binflag},
                                           {f::var_string, ai, 20, 0, 0},
                                           {f::var_string, ai, 20, 0, binflag},
                                           {f::string, ai, 12, 0, binflag},
                                           {f::blob, ai, 262140, 0, blob},
                                           {f::blob, bin, 65535, 0, blob | binflag},
                                           {f::var_string, bin, 10, 0, binflag},
                                           {f::string, ai, 8, 0, 0},
                                           {f::string, ai, 8, 0, 0},
                                           {f::var_string, ai, 12, 0, 0},
                                           {f::string, ai, 0, 0, 0}}));
}

// NOT NULL, DEFAULT, AUTO_INCREMENT and keys, in the flags.
TEST(ExecSessionTables, KeysAndDefaultsInTheFlags) {
  TableBed b;
  run(b.s,
      "CREATE TABLE t5 (a INT NOT NULL, b INT NULL, c INT DEFAULT 5, d INT NOT NULL DEFAULT 7, e INT AUTO_INCREMENT PRIMARY KEY, "
      "f VARCHAR(3) DEFAULT 'x', g INT UNIQUE, h INT COMMENT 'hi', i INT DEFAULT NULL)");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM t5")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | nodef | num},
                                                                      {f::long_, bin, 11, 0, num},
                                                                      {f::long_, bin, 11, 0, num},
                                                                      {f::long_, bin, 11, 0, nn | num},
                                                                      {f::long_, bin, 11, 0, nn | pri | autoinc | num | part},
                                                                      {f::var_string, ai, 12, 0, 0},
                                                                      {f::long_, bin, 11, 0, uni | num | part},
                                                                      {f::long_, bin, 11, 0, num},
                                                                      {f::long_, bin, 11, 0, num}}));
  run(b.s, "CREATE TABLE t6 (a INT, b INT, PRIMARY KEY (a, b), UNIQUE KEY u (b), KEY k (a), INDEX (b))");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM t6")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | mul | nodef | num | part},
                                                                      {f::long_, bin, 11, 0, nn | pri | uni | mul | nodef | num | part}}));
  // The first UNIQUE key over NOT NULL columns serves as the primary key.
  run(b.s, "CREATE TABLE u2 (a INT NOT NULL UNIQUE, b INT)");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u2")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part}, {f::long_, bin, 11, 0, num}}));
  run(b.s, "CREATE TABLE u3 (a INT NOT NULL, b INT NOT NULL, UNIQUE (a, b))");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u3")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part}, {f::long_, bin, 11, 0, nn | pri | nodef | num | part}}));
  run(b.s, "CREATE TABLE u4 (a INT, b INT, UNIQUE (a, b), KEY (b, a))");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u4")), (std::vector<Shape>{{f::long_, bin, 11, 0, mul | num | part}, {f::long_, bin, 11, 0, mul | num | part}}));
  run(b.s, "CREATE TABLE u5 (a INT UNIQUE KEY, b INT NOT NULL UNIQUE, c INT NOT NULL PRIMARY KEY)");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u5")), (std::vector<Shape>{{f::long_, bin, 11, 0, uni | num | part},
                                                                      {f::long_, bin, 11, 0, nn | uni | nodef | num | part},
                                                                      {f::long_, bin, 11, 0, nn | pri | nodef | num | part}}));
  run(b.s, "CREATE TABLE u26 (a VARCHAR(10), KEY (a(3)))");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u26")), (std::vector<Shape>{{f::var_string, ai, 40, 0, mul | part}}));
  run(b.s, "CREATE TABLE u31 (a SERIAL)");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u31")), (std::vector<Shape>{{f::longlong, bin, 20, 0, nn | pri | uns | autoinc | num | part}}));
  run(b.s, "CREATE TABLE u32 (a INT SERIAL DEFAULT VALUE)");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM u32")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | autoinc | num | part}}));
  // AUTO_INCREMENT makes a column NOT NULL; it need only begin a key.
  run(b.s, "CREATE TABLE w29 (a INT AUTO_INCREMENT, KEY (a))");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM w29")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | mul | autoinc | num | part}}));
  run(b.s, "CREATE TABLE w31 (a INT, b INT AUTO_INCREMENT, KEY (b, a))");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM w31")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, num | part}, {f::long_, bin, 11, 0, nn | mul | autoinc | num | part}}));
  // NOT NULL then NULL: the last one written.
  run(b.s, "CREATE TABLE w26 (a INT NOT NULL NULL)");
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM w26")), (std::vector<Shape>{{f::long_, bin, 11, 0, num}}));
}

// Defaults that fit, and the notes some give.
TEST(ExecSessionTables, Defaults) {
  TableBed b;
  for (const char* sql :
       {"CREATE TABLE w14 (a VARCHAR(5) DEFAULT 'ab   ')", "CREATE TABLE w17 (a INT DEFAULT ' 12 ')",
        "CREATE TABLE w18 (a INT DEFAULT 2.5, b INT DEFAULT -2.5, c INT DEFAULT 2.5e0, d INT DEFAULT 3.5e0, e INT DEFAULT '2.5')",
        "CREATE TABLE w22 (a TINYINT UNSIGNED DEFAULT 255, b TINYINT DEFAULT -128, c BIGINT UNSIGNED DEFAULT 18446744073709551615, "
        "d BIGINT DEFAULT -9223372036854775808)",
        "CREATE TABLE w24 (a BINARY(3) DEFAULT 'ab')", "CREATE TABLE w27 (a CHAR(2) DEFAULT X'6162')", "CREATE TABLE w28 (a INT DEFAULT X'01')",
        "CREATE TABLE u8 (a CHAR(2) DEFAULT 'ab ')", "CREATE TABLE u10 (a INT DEFAULT 1.5)", "CREATE TABLE w35 (a VARCHAR(3) DEFAULT 'é')",
        "CREATE TABLE w36 (a INT UNSIGNED ZEROFILL DEFAULT 5)",
        "CREATE TABLE u6 (b INT DEFAULT -3, c DECIMAL(5,2) DEFAULT 1.23, d VARCHAR(5) DEFAULT 12, e DOUBLE DEFAULT '1e3', f INT DEFAULT TRUE)"}) {
    SCOPED_TRACE(sql);
    run(b.s, sql);
    if (std::string(sql).find("ZEROFILL") == std::string::npos) {
      EXPECT_TRUE(b.s.warnings().empty());
    }
  }
  run(b.s, "CREATE TABLE u7 (a DECIMAL(5,2) DEFAULT 1.234)");
  b.expect_warnings({{"Note", 1265, "Data truncated for column 'a' at row 1"}});
  run(b.s, "CREATE TABLE w20 (a DECIMAL(3,1) DEFAULT 99.94)");
  b.expect_warnings({{"Note", 1265, "Data truncated for column 'a' at row 1"}});
  run(b.s, "CREATE TABLE w15 (a VARCHAR(2) DEFAULT 'ab ')");
  b.expect_warnings({{"Note", 1265, "Data truncated for column 'a' at row 1"}});

  const std::string invalid = "Invalid default value for ";
  b.expect_refused("CREATE TABLE t20 (a INT DEFAULT 'x')", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE t21 (a INT NOT NULL DEFAULT NULL)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE w25 (a INT DEFAULT NULL NOT NULL)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE t24 (a TINYINT DEFAULT 300)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE t25 (a VARCHAR(2) DEFAULT 'abc')", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE u9 (a INT UNSIGNED DEFAULT -1)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE w16 (a INT DEFAULT '12abc')", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE w19 (a DECIMAL(3,1) DEFAULT 99.95)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE w21 (a FLOAT DEFAULT 1e40)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE w23 (a BINARY(3) DEFAULT 'ab', b VARBINARY(2) DEFAULT 'abc')", 1067, "42000", invalid + "'b'");
  b.expect_refused("CREATE TABLE u35 (a INT AUTO_INCREMENT DEFAULT 3 KEY)", 1067, "42000", invalid + "'a'");
  b.expect_refused("CREATE TABLE u6b (a INT DEFAULT 1, g INT DEFAULT CURRENT_TIMESTAMP)", 1067, "42000", invalid + "'g'");
  b.expect_refused("CREATE TABLE t22 (a TEXT DEFAULT 'x')", 1101, "42000", "BLOB, TEXT, GEOMETRY or JSON column 'a' can't have a default value");
}

// MySQL's deprecation warnings, one per column in the order written
// (TINYINT(1) warns too).
TEST(ExecSessionTables, DeprecationWarnings) {
  TableBed b;
  run(b.s,
      "CREATE TABLE w1 (a INT(5), b INT ZEROFILL, c FLOAT(7,3), d DOUBLE(10,2), e DECIMAL(5,2) UNSIGNED, f FLOAT UNSIGNED, g TINYINT(1), "
      "h BIGINT(20), i INT(11))");
  const Warning width{"Warning", 1681, "Integer display width is deprecated and will be removed in a future release."};
  const Warning zerofill{"Warning", 1681,
                         "The ZEROFILL attribute is deprecated and will be removed in a future release. Use the LPAD function to zero-pad numbers, or "
                         "store the formatted numbers in a CHAR column."};
  const Warning digits{"Warning", 1681, "Specifying number of digits for floating point data types is deprecated and will be removed in a future release."};
  const Warning unsigned_{"Warning", 1681,
                          "UNSIGNED for decimal and floating point data types is deprecated and support for it will be removed in a future release."};
  b.expect_warnings({width, zerofill, digits, digits, unsigned_, unsigned_, width, width, width});
}

TEST(ExecSessionTables, DefinitionsMySqlRefuses) {
  TableBed b;
  run(b.s, "CREATE TABLE t1 (a INT)");
  b.expect_refused("CREATE TABLE t1 (a INT)", 1050, "42S01", "Table 't1' already exists");
  // IF NOT EXISTS: a note, before the definition is looked at.
  run(b.s, "CREATE TABLE IF NOT EXISTS t1 (a INT, a INT)");
  b.expect_warnings({{"Note", 1050, "Table 't1' already exists"}});
  b.expect_refused("CREATE TABLE t11 (a INT, a INT)", 1060, "42S21", "Duplicate column name 'a'");
  b.expect_refused("CREATE TABLE t11 (a INT, A INT)", 1060, "42S21", "Duplicate column name 'A'");
  b.expect_refused("CREATE TABLE t13 (a INT PRIMARY KEY, b INT PRIMARY KEY)", 1068, "42000", "Multiple primary key defined");
  b.expect_refused("CREATE TABLE t29 (a INT, PRIMARY KEY (a), PRIMARY KEY (a))", 1068, "42000", "Multiple primary key defined");
  b.expect_refused("CREATE TABLE t5 (e INT PRIMARY KEY, i INT KEY)", 1068, "42000", "Multiple primary key defined");
  const std::string auto_column = "Incorrect table definition; there can be only one auto column and it must be defined as a key";
  b.expect_refused("CREATE TABLE t14 (a INT AUTO_INCREMENT)", 1075, "42000", auto_column);
  b.expect_refused("CREATE TABLE t15 (a INT AUTO_INCREMENT KEY, b INT AUTO_INCREMENT UNIQUE)", 1075, "42000", auto_column);
  b.expect_refused("CREATE TABLE w30 (a INT, b INT AUTO_INCREMENT, PRIMARY KEY (a, b))", 1075, "42000", auto_column);
  b.expect_refused("CREATE TABLE u33 (a FLOAT AUTO_INCREMENT KEY)", 1063, "42000", "Incorrect column specifier for column 'a'");
  b.expect_refused("CREATE TABLE u34 (a VARCHAR(5) AUTO_INCREMENT KEY)", 1063, "42000", "Incorrect column specifier for column 'a'");
  b.expect_refused("CREATE TABLE t30 (a FLOAT(54))", 1063, "42000", "Incorrect column specifier for column 'a'");
  b.expect_refused("CREATE TABLE t16 (a VARCHAR(70000))", 1074, "42000", "Column length too big for column 'a' (max = 16383); use BLOB or TEXT instead");
  b.expect_refused("CREATE TABLE t32 (a VARCHAR(16384))", 1074, "42000", "Column length too big for column 'a' (max = 16383); use BLOB or TEXT instead");
  b.expect_refused("CREATE TABLE t17 (a CHAR(256))", 1074, "42000", "Column length too big for column 'a' (max = 255); use BLOB or TEXT instead");
  b.expect_refused("CREATE TABLE w42 (a VARCHAR(70000) CHARACTER SET binary)", 1074, "42000",
                   "Column length too big for column 'a' (max = 65535); use BLOB or TEXT instead");
  b.expect_refused("CREATE TABLE t18 (a DECIMAL(66))", 1426, "42000", "Too-big precision 66 specified for 'a'. Maximum is 65.");
  b.expect_refused("CREATE TABLE t19 (a DECIMAL(5,6))", 1427, "42000", "For float(M,D), double(M,D) or decimal(M,D), M must be >= D (column 'a').");
  b.expect_refused("CREATE TABLE w3 (a DECIMAL(5,31))", 1425, "42000", "Too big scale 31 specified for column 'a'. Maximum is 30.");
  b.expect_refused("CREATE TABLE w6 (a FLOAT(255,31))", 1425, "42000", "Too big scale 31 specified for column 'a'. Maximum is 30.");
  b.expect_refused("CREATE TABLE w5 (a FLOAT(256,2))", 1439, "42000", "Display width out of range for column 'a' (max = 255)");
  b.expect_refused("CREATE TABLE t31 (a INT(300))", 1439, "42000", "Display width out of range for column 'a' (max = 255)");
  b.expect_refused("CREATE TABLE nodb.t (a INT)", 1049, "42000", "Unknown database 'nodb'");
  b.expect_refused("CREATE TABLE t26 (a INT PRIMARY KEY, KEY (zz))", 1072, "42000", "Key column 'zz' doesn't exist in table");
  b.expect_refused("CREATE TABLE `t27 ` (a INT)", 1103, "42000", "Incorrect table name 't27 '");
  b.expect_refused("CREATE TABLE `` (a INT)", 1103, "42000", "Incorrect table name ''");
  b.expect_refused("CREATE TABLE t28 (`a ` INT)", 1166, "42000", "Incorrect column name 'a '");
  b.expect_refused("CREATE TABLE w37 (`` INT)", 1166, "42000", "Incorrect column name ''");
  const std::string long_name(65, 'a');
  b.expect_refused("CREATE TABLE " + long_name + " (a INT)", 1059, "42000", "Identifier name '" + long_name + "' is too long");
  b.expect_refused("CREATE TABLE u23 (" + long_name + " INT)", 1059, "42000", "Identifier name '" + long_name + "' is too long");
  b.expect_refused("CREATE TABLE u27 (a TEXT, PRIMARY KEY (a))", 1170, "42000", "BLOB/TEXT column 'a' used in key specification without a key length");
  b.expect_refused("CREATE TABLE u29 (a INT NULL PRIMARY KEY)", 1171, "42000",
                   "All parts of a PRIMARY KEY must be NOT NULL; if you need NULL in a key, use UNIQUE instead");
  b.expect_refused("CREATE TABLE w9 (a INT, KEY k (a), KEY k (a))", 1061, "42000", "Duplicate key name 'k'");
  b.expect_refused("CREATE TABLE w34 (a INT UNIQUE, b INT, KEY a (b))", 1061, "42000", "Duplicate key name 'a'");
  b.expect_refused("CREATE TABLE x12 (a INT, KEY (a), b INT, KEY a (b))", 1061, "42000", "Duplicate key name 'a'");
  b.expect_refused("CREATE TABLE w32 (a INT, `PRIMARY` INT, KEY `PRIMARY` (a))", 1280, "42000", "Incorrect index name 'PRIMARY'");
  const std::string prefix =
      "Incorrect prefix key; the used key part isn't a string, the used length is longer than the key part, or the storage engine doesn't support unique "
      "prefix keys";
  b.expect_refused("CREATE TABLE w10 (a INT, KEY (a(2)))", 1089, "HY000", prefix);
  b.expect_refused("CREATE TABLE w11 (a VARCHAR(5), KEY (a(6)))", 1089, "HY000", prefix);
  b.expect_refused("CREATE TABLE w12 (a VARCHAR(1000), KEY (a))", 1071, "42000", "Specified key was too long; max key length is 3072 bytes");
  const std::string row_size =
      "Row size too large. The maximum row size for the used table type, not counting BLOBs, is 65535. This includes storage overhead, check the manual. "
      "You have to change some columns to TEXT or BLOBs";
  b.expect_refused("CREATE TABLE w44 (a VARBINARY(65533))", 1118, "42000", row_size);
  b.expect_refused("CREATE TABLE w45 (a VARCHAR(16383), b INT)", 1118, "42000", row_size);
  b.expect_refused("CREATE TABLE y2 (a VARBINARY(65471), b TEXT, c LONGBLOB, d DECIMAL(20,5), e CHAR(10) CHARACTER SET binary, f TINYBLOB, g MEDIUMTEXT)", 1118,
                   "42000", row_size);
  b.expect_refused("CREATE TABLE y4 (a VARBINARY(65532) NOT NULL, b TINYINT)", 1118, "42000", row_size);
  b.expect_refused("CREATE TABLE u11 (a VARCHAR(5) CHARACTER SET utf8mb3 COLLATE utf8mb4_bin)", 1253, "42000",
                   "COLLATION 'utf8mb4_bin' is not valid for CHARACTER SET 'utf8mb3'");
  b.expect_refused("CREATE TABLE w41 (a INT) CHARSET utf8mb4 COLLATE utf8mb3_bin", 1253, "42000",
                   "COLLATION 'utf8mb3_bin' is not valid for CHARACTER SET 'utf8mb4'");
  b.expect_refused("CREATE TABLE u12 (a VARCHAR(5) CHARACTER SET nope)", 1115, "42000", "Unknown character set: 'nope'");
  b.expect_refused("CREATE TABLE u13 (a VARCHAR(5) COLLATE nope)", 1273, "HY000", "Unknown collation: 'nope'");
  b.expect_refused("CREATE TABLE t9 (a INT) ENGINE=Nope", 1286, "42000", "Unknown storage engine 'Nope'");
  b.expect_refused("CREATE TABLE information_schema.x (a INT)", 1044, "42000", "Access denied for user 'root'@'10.0.0.1' to database 'information_schema'");
  // What fits, just.
  for (const char* sql :
       {"CREATE TABLE w7 (a FLOAT(255,30))", "CREATE TABLE w13 (a VARCHAR(768), KEY (a))", "CREATE TABLE w43 (a VARBINARY(65532))",
        "CREATE TABLE y5 (a VARBINARY(65533) NOT NULL)",
        "CREATE TABLE x4 (a VARBINARY(65525), b TINYINT, c TINYINT, d TINYINT, e TINYINT, "
        "f TINYINT, g TINYINT, h TINYINT)",
        "CREATE TABLE y1 (a VARBINARY(65470), b TEXT, c LONGBLOB, d DECIMAL(20,5), e CHAR(10) CHARACTER SET binary, f TINYBLOB, g MEDIUMTEXT)",
        "CREATE TABLE w46 (a VARCHAR(16000), b VARCHAR(10))", "CREATE TABLE t7 (a INT) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci",
        "CREATE TABLE u14 (a INT) ENGINE=innodb", "CREATE TABLE u17 (a INT) ENGINE = InnoDB, AUTO_INCREMENT = 5, COMMENT 'c'",
        "CREATE TABLE t33 (a VARCHAR(16383))", "CREATE TABLE T1 (a INT)"}) {
    SCOPED_TRACE(sql);
    EXPECT_EQ(refusal(b.s, sql).code, 0);
  }
  // Kvasir's own refusals: what it does not yet carry out.
  b.expect_refused("CREATE TABLE u18 LIKE t1", 1235, "42000", "This version of Kvasir doesn't yet support 'CREATE TABLE ... LIKE'");
  b.expect_refused("CREATE TABLE u24 (f BIT)", 1235, "42000", "This version of Kvasir doesn't yet support 'the BIT type'");
  b.expect_refused("CREATE TABLE u36 (a INT) CHARSET latin2", 1235, "42000", "This version of Kvasir doesn't yet support 'character set latin2'");
  b.expect_refused("CREATE TABLE u37 (a VARCHAR(3) CHARACTER SET latin2)", 1235, "42000", "This version of Kvasir doesn't yet support 'character set latin2'");
}

// An engine other than InnoDB: with NO_ENGINE_SUBSTITUTION (the default) it
// is refused as unknown; without, InnoDB is used with two warnings.
TEST(ExecSessionTables, EngineSubstitution) {
  TableBed b;
  run(b.s, "SET sql_mode = ''");
  run(b.s, "CREATE TABLE u16 (a INT) ENGINE=Nope");
  b.expect_warnings({{"Warning", 1286, "Unknown storage engine 'Nope'"}, {"Warning", 1266, "Using storage engine InnoDB for table 'u16'"}});
  EXPECT_EQ(b.node.table({"pt", "u16"})->engine, "InnoDB");
}

TEST(ExecSessionTables, DuplicateIndexesWarn) {
  TableBed b;
  run(b.s, "CREATE TABLE u28 (a INT, KEY (a), KEY (a))");
  b.expect_warnings({{"Warning", 1831, "Duplicate index 'a_2' defined on the table 'pt.u28'. This is deprecated and will be disallowed in a future release."}});
  run(b.s, "CREATE TABLE w33 (a INT, b INT, KEY (a), KEY (a, b), UNIQUE (a), UNIQUE (a))");
  b.expect_warnings({{"Warning", 1831, "Duplicate index 'a_4' defined on the table 'pt.w33'. This is deprecated and will be disallowed in a future release."}});
  run(b.s, "CREATE TABLE x13 (a INT, KEY a (a), b INT UNIQUE, c INT, KEY (a))");
  b.expect_warnings({{"Warning", 1831, "Duplicate index 'a_2' defined on the table 'pt.x13'. This is deprecated and will be disallowed in a future release."}});
  std::vector<std::string> names;
  const auto w33 = b.node.table({"pt", "w33"});
  ASSERT_TRUE(w33);
  for (const auto& k : w33->keys) names.push_back(k.name);
  EXPECT_EQ(names, (std::vector<std::string>{"a", "a_2", "a_3", "a_4"}));
}

std::vector<std::string> column_of(const Outcome& o, size_t column = 0) {
  std::vector<std::string> out;
  for (const auto& r : o.result.value().rows) out.push_back(r.at(column).value_or("NULL"));
  return out;
}

// The design's DDL: a commit is refused when a table it wrote, or locked rows
// of, was dropped since, so that no part of the transaction is kept without
// the rest. MySQL makes the DDL wait instead.
TEST(ExecSessionTables, ACommitIsRefusedWhenItsTableIsGone) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE t (i INT)");
  run(b.s, "CREATE TABLE kept (i INT)");
  const auto remake = [&] {
    run(other, "DROP TABLE t");
    run(other, "CREATE TABLE t (i INT)");
  };
  // Written before and after: neither row stays, nor the other table's.
  run(b.s, "START TRANSACTION");
  run(b.s, "INSERT INTO kept VALUES (1)");
  run(b.s, "INSERT INTO t VALUES (1)");
  remake();
  run(b.s, "INSERT INTO t VALUES (2)");
  b.expect_refused("COMMIT", 1213, "40001", "Table definition has changed; try restarting transaction");
  EXPECT_EQ(column_of(run(b.s, "SELECT COUNT(*) FROM t")), (std::vector<std::string>{"0"}));
  EXPECT_EQ(column_of(run(b.s, "SELECT COUNT(*) FROM kept")), (std::vector<std::string>{"0"}));
  // The transaction is over, its locks free, and the next one commits.
  run(b.s, "INSERT INTO t VALUES (3)");
  EXPECT_EQ(column_of(run(other, "SELECT i FROM t")), (std::vector<std::string>{"3"}));
  // Rows it only locked.
  run(b.s, "START TRANSACTION");
  run(b.s, "SELECT * FROM t FOR SHARE");
  run(b.s, "INSERT INTO kept VALUES (4)");
  remake();
  b.expect_refused("COMMIT", 1213, "40001", "Table definition has changed; try restarting transaction");
  // A commit another statement makes is refused too, and that statement not
  // run.
  run(b.s, "START TRANSACTION");
  run(b.s, "INSERT INTO t VALUES (5)");
  remake();
  b.expect_refused("CREATE TABLE unmade (i INT)", 1213, "40001", "Table definition has changed; try restarting transaction");
  b.expect_refused("SELECT * FROM unmade", 1146, "42S02", "Table 'pt.unmade' doesn't exist");
  // Rolled back, there is nothing to refuse; and a database's tables go alike.
  run(b.s, "START TRANSACTION");
  run(b.s, "INSERT INTO t VALUES (6)");
  remake();
  run(b.s, "ROLLBACK");
  run(b.s, "START TRANSACTION");
  run(b.s, "INSERT INTO t VALUES (7)");
  run(other, "DROP DATABASE pt");
  b.expect_refused("COMMIT", 1213, "40001", "Table definition has changed; try restarting transaction");
}

// A snapshot older than a table cannot read it (observed: 1412, locking reads
// and UPDATE too); INSERT can write it, and READ COMMITTED reads it.
TEST(ExecSessionTables, ASnapshotOlderThanATableCannotReadIt) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE a (i INT)");
  run(b.s, "INSERT INTO a VALUES (1)");
  run(b.s, "START TRANSACTION");
  run(b.s, "SELECT * FROM a");
  run(other, "CREATE TABLE n (i INT)");
  for (const char* sql : {"SELECT * FROM n", "SELECT COUNT(*) FROM n", "SELECT * FROM n FOR SHARE", "SELECT * FROM a, n", "INSERT INTO a SELECT i FROM n",
                          "UPDATE n SET i = 10", "DELETE FROM n", "SELECT * FROM a WHERE i IN (SELECT i FROM n)"})
    b.expect_refused(sql, 1412, "HY000", "Table definition has changed, please retry transaction");
  run(b.s, "INSERT INTO n VALUES (9)");
  run(b.s, "COMMIT");
  EXPECT_EQ(column_of(run(b.s, "SELECT i FROM n")), (std::vector<std::string>{"9"}));
  EXPECT_EQ(column_of(run(b.s, "SELECT i FROM a")), (std::vector<std::string>{"1"}));
  run(b.s, "SET TRANSACTION ISOLATION LEVEL READ COMMITTED");
  run(b.s, "START TRANSACTION");
  run(b.s, "SELECT * FROM a");
  run(other, "CREATE TABLE m (i INT)");
  EXPECT_EQ(column_of(run(b.s, "SELECT * FROM m")), std::vector<std::string>{});
  run(b.s, "UPDATE m SET i = 10");
  run(b.s, "COMMIT");
}

// TRUNCATE TABLE: the manual's "drops and re-creates the table" (observed:
// 0 rows affected, AUTO_INCREMENT from 1 whatever CREATE gave).
TEST(ExecSessionTables, TruncateEmptiesATable) {
  TableBed b;
  run(b.s, "CREATE TABLE t (id INT AUTO_INCREMENT PRIMARY KEY, a INT, UNIQUE KEY (a)) AUTO_INCREMENT = 7 COMMENT 'kept'");
  run(b.s, "INSERT INTO t (a) VALUES (1), (2)");
  EXPECT_EQ(run(b.s, "TRUNCATE TABLE t").affected_rows, 0u);
  EXPECT_EQ(column_of(run(b.s, "SELECT COUNT(*) FROM t")), (std::vector<std::string>{"0"}));
  // Its rows' unique values are free again, its definition as it was.
  run(b.s, "INSERT INTO t (a) VALUES (2)");
  EXPECT_EQ(column_of(run(b.s, "SELECT id FROM t")), (std::vector<std::string>{"1"}));
  b.expect_refused("INSERT INTO t (a) VALUES (2)", 1062, "23000", "Duplicate entry '2' for key 't.a'");
  EXPECT_NE(column_of(run(b.s, "SHOW CREATE TABLE t"), 1).at(0).find("COMMENT='kept'"), std::string::npos);
  run(b.s, "TRUNCATE pt.t");
  EXPECT_EQ(column_of(run(b.s, "SELECT COUNT(*) FROM t")), (std::vector<std::string>{"0"}));
  b.expect_refused("TRUNCATE nope", 1146, "42S02", "Table 'pt.nope' doesn't exist");
  b.expect_refused("TRUNCATE nodb.t", 1146, "42S02", "Table 'nodb.t' doesn't exist");
  EXPECT_EQ(refusal(b.s, "TRUNCATE information_schema.tables").code, 1044);
  // It commits what is open, and is refused where nothing may be written.
  run(b.s, "CREATE TABLE u (i INT)");
  run(b.s, "START TRANSACTION");
  run(b.s, "INSERT INTO u VALUES (1)");
  run(b.s, "TRUNCATE t");
  run(b.s, "ROLLBACK");
  EXPECT_EQ(column_of(run(b.s, "SELECT i FROM u")), (std::vector<std::string>{"1"}));
  run(b.s, "SET SESSION TRANSACTION READ ONLY");
  b.expect_refused("TRUNCATE u", 1792, "25006", "Cannot execute statement in a READ ONLY transaction.");
  EXPECT_EQ(column_of(run(b.s, "SELECT i FROM u")), (std::vector<std::string>{"1"}));
}

// Beside another transaction it is a DROP and a CREATE.
TEST(ExecSessionTables, TruncateBesideATransaction) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE t (i INT)");
  run(b.s, "INSERT INTO t VALUES (1)");
  run(b.s, "START TRANSACTION");
  run(b.s, "INSERT INTO t VALUES (2)");
  run(other, "TRUNCATE t");
  run(b.s, "INSERT INTO t VALUES (3)");
  b.expect_refused("COMMIT", 1213, "40001", "Table definition has changed; try restarting transaction");
  EXPECT_EQ(column_of(run(b.s, "SELECT COUNT(*) FROM t")), (std::vector<std::string>{"0"}));
  run(b.s, "INSERT INTO t VALUES (4)");
  run(b.s, "START TRANSACTION");
  run(b.s, "SELECT * FROM t");
  run(other, "TRUNCATE t");
  b.expect_refused("SELECT * FROM t", 1412, "HY000", "Table definition has changed, please retry transaction");
  run(b.s, "COMMIT");
  EXPECT_EQ(column_of(run(b.s, "SELECT COUNT(*) FROM t")), (std::vector<std::string>{"0"}));
}

TEST(ExecSessionTables, ShowAndDropTables) {
  TableBed b;
  for (const char* name : {"t1", "T1", "t10", "t2", "t3", "t4"}) run(b.s, std::string("CREATE TABLE ") + name + " (a INT)");
  auto o = run(b.s, "SHOW TABLES");
  ASSERT_EQ(o.result->columns.size(), 1u);
  EXPECT_EQ(o.result->columns[0].name, "Tables_in_pt");
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::var_string, ai, 256, 0, nn | binflag | nodef}}));
  EXPECT_EQ(column_of(o), (std::vector<std::string>{"T1", "t1", "t10", "t2", "t3", "t4"}));
  o = run(b.s, "SHOW TABLES LIKE 't1%'");
  EXPECT_EQ(o.result->columns[0].name, "Tables_in_pt (t1%)");
  EXPECT_EQ(column_of(o), (std::vector<std::string>{"t1", "t10"}));
  o = run(b.s, "SHOW FULL TABLES");
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::var_string, ai, 256, 0, nn | binflag | nodef}, {f::string, ai, 44, 0, nn | binflag | c::enum_ | nodef}}));
  EXPECT_EQ(o.result->columns[1].name, "Table_type");
  EXPECT_EQ(column_of(o, 1), std::vector<std::string>(6, "BASE TABLE"));

  o = run(b.s, "DROP TABLE t1");
  EXPECT_EQ(o.affected_rows, 0u);
  b.expect_refused("DROP TABLE t1", 1051, "42S02", "Unknown table 'pt.t1'");
  run(b.s, "DROP TABLE IF EXISTS t1");
  b.expect_warnings({{"Note", 1051, "Unknown table 'pt.t1'"}});
  // All or none.
  b.expect_refused("DROP TABLE t2, nothere, t3", 1051, "42S02", "Unknown table 'pt.nothere'");
  EXPECT_EQ(column_of(run(b.s, "SHOW TABLES")), (std::vector<std::string>{"T1", "t10", "t2", "t3", "t4"}));
  run(b.s, "DROP TABLE IF EXISTS t4, nothere2");
  b.expect_warnings({{"Note", 1051, "Unknown table 'pt.nothere2'"}});
  b.expect_refused("DROP TABLES t5", 1051, "42S02", "Unknown table 'pt.t5'");
  b.expect_refused("DROP TABLE t2, t2", 1066, "42000", "Not unique table/alias: 't2'");
  // Several missing: each named.
  b.expect_refused("DROP TABLE n1, t2, n2", 1051, "42S02", "Unknown table 'pt.n1,pt.n2'");

  // Another database's tables, by name or with FROM.
  run(b.s, "CREATE DATABASE other; CREATE TABLE other.t40 (a INT)");
  o = run(b.s, "SHOW TABLES FROM other");
  EXPECT_EQ(o.result->columns[0].name, "Tables_in_other");
  EXPECT_EQ(column_of(o), (std::vector<std::string>{"t40"}));
  EXPECT_EQ(column_of(run(b.s, "SHOW TABLES IN other LIKE 't4%'")), (std::vector<std::string>{"t40"}));
  b.expect_refused("SHOW TABLES FROM nodb", 1049, "42000", "Unknown database 'nodb'");
  // A missing database's table is an unknown table.
  b.expect_refused("DROP TABLE nodb.t", 1051, "42S02", "Unknown table 'nodb.t'");
  b.expect_refused("DROP TABLE other.t40, other.zz, nodb.q", 1051, "42S02", "Unknown table 'other.zz,nodb.q'");
  // DROP DATABASE counts the tables it drops.
  run(b.s, "CREATE TABLE other.t41 (a INT)");
  EXPECT_EQ(run(b.s, "DROP DATABASE other").affected_rows, 2u);
  run(b.s, "DROP DATABASE pt");
  b.expect_refused("CREATE TABLE t41 (a INT)", 1046, "3D000", "No database selected");
  b.expect_refused("SHOW TABLES", 1046, "3D000", "No database selected");
  b.expect_refused("DROP TABLE t", 1046, "3D000", "No database selected");
  b.expect_refused("DROP TABLE IF EXISTS t", 1046, "3D000", "No database selected");
}

// SELECT over a table: its columns by name, qualified or not, or *; no rows
// until INSERT.
TEST(ExecSessionTables, SelectNamesColumns) {
  TableBed b;
  run(b.s, "CREATE TABLE t6 (a INT, b INT, PRIMARY KEY (a, b), UNIQUE KEY u (b), KEY k (a), INDEX (b))");
  b.expect_refused("SELECT * FROM nothere", 1146, "42S02", "Table 'pt.nothere' doesn't exist");
  auto o = run(b.s, "SELECT a FROM t6");
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | mul | nodef | num | part}}));
  EXPECT_TRUE(o.result->rows.empty());
  b.expect_refused("SELECT zz FROM t6", 1054, "42S22", "Unknown column 'zz' in 'field list'");
  o = run(b.s, "SELECT t6.a, pt.t6.b, A FROM t6");
  EXPECT_EQ(o.result->columns.size(), 3u);
  EXPECT_EQ(o.result->columns[2].name, "A");
  EXPECT_EQ(o.result->columns[2].original_name, "a");
  o = run(b.s, "SELECT x.a AS y, b FROM t6 AS x");
  EXPECT_EQ(o.result->columns[0].name, "y");
  EXPECT_EQ(o.result->columns[0].original_name, "a");
  EXPECT_EQ(o.result->columns[0].table, "x");
  EXPECT_EQ(o.result->columns[0].original_table, "t6");
  b.expect_refused("SELECT t6.a FROM t6 AS x", 1054, "42S22", "Unknown column 't6.a' in 'field list'");
  o = run(b.s, "SELECT x.*, 1 FROM t6 x");
  EXPECT_EQ(o.result->columns.size(), 3u);
  EXPECT_EQ(o.result->columns[2].schema, "");
  o = run(b.s, "SELECT a, b FROM t6 WHERE a = 1 ORDER BY b LIMIT 3");
  EXPECT_TRUE(o.result->rows.empty());
  b.expect_refused("SELECT a FROM t6 WHERE zz = 1", 1054, "42S22", "Unknown column 'zz' in 'where clause'");
  b.expect_refused("SELECT a FROM t6 ORDER BY zz", 1054, "42S22", "Unknown column 'zz' in 'order clause'");
}

using Rows = std::vector<std::vector<std::string>>;

Rows rows_of(const Outcome& o) {
  Rows out;
  for (const auto& r : o.result.value().rows) {
    out.emplace_back();
    for (const auto& v : r) out.back().push_back(v.value_or("NULL"));
  }
  return out;
}

// INSERT, observed on MySQL 8.4.13 (2026-11-16): values stored as columns
// store them, DEFAULT, AUTO_INCREMENT (a statement reserves a value for each
// of its rows when it first needs one, and those of a failed statement are
// lost), and MySQL's refusals, a failed statement leaving nothing.
TEST(ExecSessionRows, Insert) {
  TableBed b;
  run(b.s, "CREATE TABLE t (id INT AUTO_INCREMENT PRIMARY KEY, a INT, b VARCHAR(3) DEFAULT 'x', c DECIMAL(5,2), d INT NOT NULL)");
  auto o = run(b.s, "INSERT INTO t (a, d) VALUES (1, 10)");
  EXPECT_FALSE(o.result);
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.last_insert_id, 1u);
  EXPECT_EQ(o.info, "");
  EXPECT_EQ(row(run(b.s, "SELECT LAST_INSERT_ID(), ROW_COUNT()")), (std::vector<std::string>{"1", "1"}));
  o = run(b.s, "INSERT INTO t (a, d) VALUES (2, 20), (3, 30)");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.last_insert_id, 2u);
  EXPECT_EQ(o.info, "Records: 2  Duplicates: 0  Warnings: 0");
  EXPECT_EQ(row(run(b.s, "SELECT LAST_INSERT_ID(), ROW_COUNT()")), (std::vector<std::string>{"2", "2"}));
  run(b.s, "INSERT INTO t VALUES (10, 4, 'abc', 1.5, 40)");
  run(b.s, "INSERT INTO t VALUES (NULL, 5, 'y', 2, 50)");
  run(b.s, "INSERT t SET a = 6, d = 60");
  b.expect_refused("INSERT INTO t (d) VALUES (DEFAULT)", 1364, "HY000", "Field 'd' doesn't have a default value");
  b.expect_refused("INSERT INTO t (a) VALUES (7)", 1364, "HY000", "Field 'd' doesn't have a default value");
  b.expect_refused("INSERT INTO t () VALUES ()", 1364, "HY000", "Field 'd' doesn't have a default value");
  b.expect_refused("INSERT INTO t (a, d) VALUES (8)", 1136, "21S01", "Column count doesn't match value count at row 1");
  b.expect_refused("INSERT INTO t VALUES (1)", 1136, "21S01", "Column count doesn't match value count at row 1");
  b.expect_refused("INSERT INTO t (zz) VALUES (1)", 1054, "42S22", "Unknown column 'zz' in 'field list'");
  b.expect_refused("INSERT INTO t (a, a, d) VALUES (1, 1, 1)", 1110, "42000", "Column 'a' specified twice");
  b.expect_refused("INSERT INTO t (id, d) VALUES (1, 1)", 1062, "23000", "Duplicate entry '1' for key 't.PRIMARY'");
  b.expect_refused("INSERT INTO t (b, d) VALUES ('abcd', 1)", 1406, "22001", "Data too long for column 'b' at row 1");
  b.expect_refused("INSERT INTO t (a, d) VALUES (99999999999, 1)", 1264, "22003", "Out of range value for column 'a' at row 1");
  b.expect_refused("INSERT INTO t (a, d) VALUES ('x', 1)", 1366, "HY000", "Incorrect integer value: 'x' for column 'a' at row 1");
  b.expect_refused("INSERT INTO t (a, d) VALUES ('12x', 1)", 1265, "01000", "Data truncated for column 'a' at row 1");
  run(b.s, "INSERT INTO t (c, d) VALUES (1.234, 1)");
  b.expect_warnings({{"Note", 1265, "Data truncated for column 'c' at row 1"}});
  run(b.s, "INSERT INTO t (b, d) VALUES ('ab ', 1)");
  run(b.s, "INSERT INTO t (b, d) VALUES ('abc  ', 1)");
  b.expect_warnings({{"Note", 1265, "Data truncated for column 'b' at row 1"}});
  b.expect_refused("INSERT INTO t (d) VALUES (NULL)", 1048, "23000", "Column 'd' cannot be null");
  b.expect_refused("INSERT INTO t (a, d) VALUES (1, 2), (2, NULL)", 1048, "23000", "Column 'd' cannot be null");
  b.expect_refused("INSERT INTO t (a, d) VALUES (100, 1), (101, 'q')", 1366, "HY000", "Incorrect integer value: 'q' for column 'd' at row 2");
  // 0 is no value: the next one is taken, past the four lost above.
  o = run(b.s, "INSERT INTO t (id, d) VALUES (0, 1)");
  EXPECT_EQ(o.last_insert_id, 20u);
  b.expect_refused("INSERT INTO nothere VALUES (1)", 1146, "42S02", "Table 'pt.nothere' doesn't exist");
  b.expect_refused("INSERT INTO kv_none.t VALUES (1)", 1049, "42000", "Unknown database 'kv_none'");

  o = run(b.s, "SELECT * FROM t");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "1", "x", "NULL", "10"},
                              {"2", "2", "x", "NULL", "20"},
                              {"3", "3", "x", "NULL", "30"},
                              {"10", "4", "abc", "1.50", "40"},
                              {"11", "5", "y", "2.00", "50"},
                              {"12", "6", "x", "NULL", "60"},
                              {"13", "NULL", "x", "1.23", "1"},
                              {"14", "NULL", "ab ", "NULL", "1"},
                              {"15", "NULL", "abc", "NULL", "1"},
                              {"20", "NULL", "x", "NULL", "1"}}));
  o = run(b.s, "SELECT * FROM t WHERE a > 3 ORDER BY id DESC LIMIT 2");
  EXPECT_EQ(rows_of(o), (Rows{{"12", "6", "x", "NULL", "60"}, {"11", "5", "y", "2.00", "50"}}));
  // Expressions over the columns, and a string compared under its collation.
  o = run(b.s, "SELECT id, a + 1, b, c * 2 FROM t WHERE b = 'X' AND id < 14");
  EXPECT_EQ(shapes(o), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | autoinc | num | part},
                                           {f::longlong, bin, 12, 0, binflag | num},
                                           {f::var_string, ai, 12, 0, 0},
                                           {f::newdecimal, bin, 8, 2, binflag | num}}));
  EXPECT_EQ(rows_of(o),
            (Rows{{"1", "2", "x", "NULL"}, {"2", "3", "x", "NULL"}, {"3", "4", "x", "NULL"}, {"12", "7", "x", "NULL"}, {"13", "NULL", "x", "2.46"}}));
}

// What each type keeps, and how it is sent.
TEST(ExecSessionRows, StoredValues) {
  TableBed b;
  Outcome o;
  run(b.s, "CREATE TABLE u (a INT, b CHAR(3), c VARBINARY(4), d FLOAT, e DOUBLE, f BIGINT UNSIGNED, g TEXT, h BINARY(3))");
  run(b.s, "INSERT INTO u VALUES (1, 'ab ', 'x', 1.1, 1.1, 18446744073709551615, 'long text', 'a')");
  run(b.s, "INSERT INTO u (a, d) VALUES (3.5e0, 3.4e38), (-2.5, 1e-10), (2.5, NULL)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM u")), (Rows{{"1", "ab", "x", "1.1", "1.1", "18446744073709551615", "long text", std::string("a\0\0", 3)},
                                                        {"4", "NULL", "NULL", "3.4e38", "NULL", "NULL", "NULL", "NULL"},
                                                        {"-3", "NULL", "NULL", "0.0000000001", "NULL", "NULL", "NULL", "NULL"},
                                                        {"3", "NULL", "NULL", "NULL", "NULL", "NULL", "NULL", "NULL"}}));
  // A FLOAT computes as the float it holds.
  EXPECT_EQ(row(run(b.s, "SELECT d * 1 FROM u WHERE a = 1")), (std::vector<std::string>{"1.100000023841858"}));
  run(b.s, "CREATE TABLE z (a INT(5) ZEROFILL, b DECIMAL(6,2) ZEROFILL, c DOUBLE, e INT UNIQUE)");
  run(b.s, "INSERT INTO z VALUES (42, 3.5, -0.0, 1)");
  o = run(b.s, "SELECT *, a + 0 FROM z");
  EXPECT_EQ(rows_of(o), (Rows{{"00042", "0003.50", "0", "1", "42"}}));
  // Arithmetic counts INT's own digits, not the display width (found by the
  // differential gate).
  EXPECT_EQ(o.result->columns[4].type.length, 11u);
  b.expect_refused("INSERT INTO z (e) VALUES (1)", 1062, "23000", "Duplicate entry '1' for key 'z.e'");
  run(b.s, "INSERT INTO z (e) VALUES (NULL), (NULL)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT e FROM z ORDER BY e")), (Rows{{"NULL"}, {"NULL"}, {"1"}}));
  b.expect_refused("INSERT INTO z (b) VALUES ('x')", 1366, "HY000", "Incorrect decimal value: 'x' for column 'b' at row 1");
  b.expect_refused("INSERT INTO z (b) VALUES ('1.5x')", 1366, "HY000", "Incorrect decimal value: '1.5x' for column 'b' at row 1");
  b.expect_refused("INSERT INTO z (c) VALUES ('x')", 1265, "01000", "Data truncated for column 'c' at row 1");
  b.expect_refused("INSERT INTO z (b) VALUES (99999)", 1264, "22003", "Out of range value for column 'b' at row 1");
  run(b.s, "CREATE TABLE m (b VARCHAR(5) CHARACTER SET utf8mb3)");
  b.expect_refused("INSERT INTO m VALUES (X'F09F9880')", 1366, "HY000", "Incorrect string value: '\\xF0\\x9F\\x98\\x80' for column 'b' at row 1");
}

// Order: a table with no primary key keeps the order rows came in; ORDER BY
// puts NULL first ascending and last descending; a string key orders and
// collides under its collation, which pads no spaces.
TEST(ExecSessionRows, Order) {
  TableBed b;
  run(b.s, "CREATE TABLE n (a INT, b VARCHAR(5))");
  run(b.s, "INSERT INTO n VALUES (3, 'c'), (1, 'a'), (NULL, 'n'), (2, 'b')");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n")), (Rows{{"3", "c"}, {"1", "a"}, {"NULL", "n"}, {"2", "b"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n ORDER BY a")), (Rows{{"NULL", "n"}, {"1", "a"}, {"2", "b"}, {"3", "c"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n ORDER BY a DESC")), (Rows{{"3", "c"}, {"2", "b"}, {"1", "a"}, {"NULL", "n"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b FROM n ORDER BY b DESC LIMIT 1, 2")), (Rows{{"c"}, {"b"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b AS x FROM n ORDER BY x LIMIT 1")), (Rows{{"a"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b, a FROM n ORDER BY 2 DESC LIMIT 1")), (Rows{{"c", "3"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a, b FROM n WHERE b LIKE 'a%' OR a IS NULL")), (Rows{{"1", "a"}, {"NULL", "n"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n AS x WHERE x.a = 1")), (Rows{{"1", "a"}}));
  run(b.s, "CREATE TABLE k (s VARCHAR(5) PRIMARY KEY, v INT)");
  run(b.s, "INSERT INTO k VALUES ('b', 1), ('a', 2), ('C', 3)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM k")), (Rows{{"a", "2"}, {"b", "1"}, {"C", "3"}}));
  b.expect_refused("INSERT INTO k VALUES ('A', 4)", 1062, "23000", "Duplicate entry 'A' for key 'k.PRIMARY'");
  run(b.s, "INSERT INTO k VALUES ('a ', 4)");
  EXPECT_EQ(run(b.s, "SELECT * FROM k").result->rows.size(), 4u);
}

// With autocommit each statement is a transaction, one whose only table is in
// a subquery too: it ends with its statement, and the next reads what has
// committed since.
TEST(ExecSessionRows, ASubquerysTransactionEndsWithItsStatement) {
  for (const std::string reading : {"SELECT (SELECT COUNT(*) FROM t)", "SET @x = (SELECT COUNT(*) FROM t)", "SELECT 1 WHERE EXISTS (SELECT * FROM t)",
                                    "SELECT * FROM (SELECT COUNT(*) FROM t) AS d"}) {
    SCOPED_TRACE(reading);
    TableBed b;
    auto other = b.other();
    run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
    run(b.s, "INSERT INTO t VALUES (1)");
    run(b.s, reading);
    run(other, "INSERT INTO t VALUES (2)");
    EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"2"}}));
    // One refused ends too.
    EXPECT_EQ(refusal(b.s, "SELECT (SELECT a FROM t)").code, 1242);
    run(other, "INSERT INTO t VALUES (3)");
    EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"3"}}));
  }
}

// SET TRANSACTION (the manual, "SET TRANSACTION Statement"; each answer
// observed on MySQL 8.4.13, 2026-12-11).
constexpr const char* read_only_refused = "Cannot execute statement in a READ ONLY transaction.";

TEST(ExecSessionRows, SetTransactionIsTheNextTransactionsAlone) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  run(b.s, "SET TRANSACTION ISOLATION LEVEL READ COMMITTED, READ ONLY");
  // Not shown.
  EXPECT_EQ(row(run(b.s, "SELECT @@transaction_isolation, @@transaction_read_only")), (std::vector<std::string>{"REPEATABLE-READ", "0"}));
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"0"}}));
  run(other, "INSERT INTO t VALUES (1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"1"}}));
  b.expect_refused("INSERT INTO t VALUES (2)", 1792, "25006", read_only_refused);
  run(b.s, "COMMIT");
  // The one after is the session's again: one snapshot, and writes.
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"1"}}));
  run(other, "INSERT INTO t VALUES (2)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"1"}}));
  run(b.s, "INSERT INTO t VALUES (3)");
  run(b.s, "COMMIT");

  // Nor inside a transaction.
  const std::string in_progress = "Transaction characteristics can't be changed while a transaction is in progress";
  run(b.s, "BEGIN");
  b.expect_refused("SET TRANSACTION READ ONLY", 1568, "25001", in_progress);
  b.expect_refused("SET @@transaction_isolation = 'SERIALIZABLE'", 1568, "25001", in_progress);
  b.expect_refused("SET @@transaction_isolation = 'nope'", 1231, "42000", "Variable 'transaction_isolation' can't be set to the value of 'nope'");
  // A SET with one refused assigns nothing.
  b.expect_refused("SET @a = 5, @@transaction_read_only = 1", 1568, "25001", in_progress);
  EXPECT_EQ(row(run(b.s, "SELECT @a")), (std::vector<std::string>{"NULL"}));
  run(b.s, "COMMIT");
  run(b.s, "SET autocommit = 0");
  run(b.s, "SET TRANSACTION READ WRITE");
  run(b.s, "SELECT * FROM t");
  b.expect_refused("SET TRANSACTION READ ONLY", 1568, "25001", in_progress);
}

TEST(ExecSessionRows, WhatUsesUpSetTransaction) {
  TableBed b;
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  run(b.s, "INSERT INTO t VALUES (0)");
  int next = 1;
  const auto writes = [&] { return refusal(b.s, "INSERT INTO t VALUES (" + std::to_string(next++) + ")").code == 0; };
  for (const std::string used : {"SELECT a FROM t", "SELECT (SELECT COUNT(*) FROM t)", "SET @x = (SELECT COUNT(*) FROM t)", "SHOW TABLES", "SHOW DATABASES",
                                 "SELECT COUNT(*) FROM information_schema.SCHEMATA", "COMMIT", "ROLLBACK", "BEGIN; COMMIT",
                                 "SET SESSION TRANSACTION READ WRITE", "SET transaction_read_only = 0"}) {
    SCOPED_TRACE(used);
    run(b.s, "SET TRANSACTION READ ONLY");
    run(b.s, used);
    EXPECT_TRUE(writes());
  }
  for (const std::string kept : {"SELECT 1", "USE pt", "PREPARE p FROM 'SELECT a FROM t'", "SHOW CREATE TABLE t", "SHOW WARNINGS", "SET autocommit = 1",
                                 "SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ", "SET @y = 1"}) {
    SCOPED_TRACE(kept);
    run(b.s, "SET TRANSACTION READ ONLY");
    run(b.s, kept);
    EXPECT_FALSE(writes());
    // Nor does the refusal use it up, nor a table that is not there.
    EXPECT_EQ(refusal(b.s, "SELECT * FROM nosuch").code, 1146);
    EXPECT_FALSE(writes());
    run(b.s, "COMMIT");
  }
  // A statement refused once its transaction is open has used it up.
  run(b.s, "SET TRANSACTION READ ONLY");
  EXPECT_EQ(refusal(b.s, "SELECT (SELECT a FROM t)").code, 1242);
  EXPECT_TRUE(writes());
}

// One that waits for a lock and runs again runs as it was first to.
TEST(ExecSessionRows, AStatementRunAgainKeepsItsSetTransaction) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  run(b.s, "INSERT INTO t VALUES (1), (5)");
  run(other, "BEGIN");
  run(other, "UPDATE t SET a = 2 WHERE a = 1");
  // READ ONLY refuses no FOR SHARE, and shows that the setting stays.
  run(b.s, "SET TRANSACTION READ ONLY");
  EXPECT_THROW(run(b.s, "SELECT * FROM t FOR SHARE"), LockWaitNeeded);
  EXPECT_EQ(refusal(b.s, "INSERT INTO t VALUES (9)").code, 1792);
  run(other, "COMMIT");
  EXPECT_EQ(run(b.s, "SELECT * FROM t FOR SHARE").result->rows.size(), 2u);
  run(b.s, "INSERT INTO t VALUES (9)");
}

TEST(ExecSessionRows, SessionCharacteristicsLeaveTheTransactionUnderWay) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"0"}}));
  run(b.s, "SET SESSION TRANSACTION ISOLATION LEVEL READ COMMITTED, READ ONLY");
  EXPECT_EQ(row(run(b.s, "SELECT @@transaction_isolation, @@transaction_read_only")), (std::vector<std::string>{"READ-COMMITTED", "1"}));
  run(other, "INSERT INTO t VALUES (1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"0"}}));
  run(b.s, "INSERT INTO t VALUES (2)");
  run(b.s, "COMMIT");
  // Every transaction after is READ ONLY, but one begun READ WRITE.
  b.expect_refused("INSERT INTO t VALUES (3)", 1792, "25006", read_only_refused);
  run(b.s, "BEGIN");
  b.expect_refused("INSERT INTO t VALUES (3)", 1792, "25006", read_only_refused);
  run(b.s, "START TRANSACTION READ WRITE");
  run(b.s, "INSERT INTO t VALUES (3)");
  // DDL commits what came before and is then refused, before it looks.
  b.expect_refused("CREATE TABLE t (a INT)", 1792, "25006", read_only_refused);
  EXPECT_FALSE(b.s.in_transaction());
  EXPECT_EQ(rows_of(run(other, "SELECT COUNT(*) FROM t")), (Rows{{"3"}}));
  for (const char* ddl : {"DROP TABLE nosuch", "CREATE DATABASE pt", "DROP DATABASE nosuch", "ALTER DATABASE pt COLLATE utf8mb4_bin"})
    b.expect_refused(ddl, 1792, "25006", read_only_refused);
}

TEST(ExecSessionRows, AReadOnlyTransactionWritesNothing) {
  TableBed b;
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  run(b.s, "INSERT INTO t VALUES (1)");
  run(b.s, "START TRANSACTION READ ONLY");
  for (const char* write :
       {"INSERT INTO t VALUES (2)", "INSERT INTO t SELECT 2", "REPLACE INTO t VALUES (1)", "UPDATE t SET a = 3", "DELETE FROM t",
        "INSERT INTO nosuch VALUES (1, 2)", "UPDATE t SET nosuch = 1", "DELETE FROM nosuch", "DELETE t FROM t JOIN nosuch", "UPDATE t, nosuch SET t.a = 1",
        "SELECT * FROM t FOR UPDATE", "SELECT * FROM nosuch FOR UPDATE", "SELECT (SELECT a FROM t FOR UPDATE)",
        "SELECT * FROM (SELECT * FROM t FOR UPDATE) AS d", "PREPARE p FROM 'INSERT INTO t VALUES (?)'", "PREPARE p FROM 'DELETE FROM t'"})
    b.expect_refused(write, 1792, "25006", read_only_refused);
  EXPECT_EQ(refusal(b.s, "INSERT INTO information_schema.SCHEMATA VALUES (1)").code, 1044);
  EXPECT_EQ(refusal(b.s, "DELETE FROM information_schema.SCHEMATA").code, 1044);
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM t FOR SHARE")), (Rows{{"1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT 1 FOR UPDATE")), (Rows{{"1"}}));
  run(b.s, "PREPARE p FROM 'CREATE TABLE u (a INT)'");
  EXPECT_TRUE(b.s.in_transaction());
  // Its implicit commit ends the READ ONLY transaction first.
  run(b.s, "EXECUTE p");
  EXPECT_FALSE(b.s.in_transaction());
  run(b.s, "INSERT INTO t VALUES (2)");
}

// The manual's "Consistent Nonlocking Reads" across two sessions of one
// node: what a transaction writes no one else sees until it commits; a
// REPEATABLE READ transaction reads the snapshot of its first read;
// ROLLBACK leaves nothing; a failed statement undoes only itself; DDL
// commits first ("Statements That Cause an Implicit Commit").
TEST(ExecSessionRows, Transactions) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO t VALUES (1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a FROM t")), (Rows{{"1"}}));
  EXPECT_TRUE(rows_of(run(other, "SELECT a FROM t")).empty());
  run(b.s, "COMMIT");
  EXPECT_EQ(rows_of(run(other, "SELECT a FROM t")), (Rows{{"1"}}));

  run(other, "START TRANSACTION");
  EXPECT_EQ(rows_of(run(other, "SELECT a FROM t")), (Rows{{"1"}}));
  run(b.s, "INSERT INTO t VALUES (2)");
  EXPECT_EQ(rows_of(run(other, "SELECT a FROM t")), (Rows{{"1"}}));
  run(other, "COMMIT");
  EXPECT_EQ(rows_of(run(other, "SELECT a FROM t")), (Rows{{"1"}, {"2"}}));

  // READ COMMITTED: each statement sees what has committed.
  run(other, "SET transaction_isolation = 'READ-COMMITTED'");
  run(other, "BEGIN");
  EXPECT_EQ(run(other, "SELECT a FROM t").result->rows.size(), 2u);
  run(b.s, "INSERT INTO t VALUES (3)");
  EXPECT_EQ(run(other, "SELECT a FROM t").result->rows.size(), 3u);
  run(other, "COMMIT");

  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO t VALUES (4)");
  b.expect_refused("INSERT INTO t VALUES (5), (4)", 1062, "23000", "Duplicate entry '4' for key 't.PRIMARY'");
  EXPECT_EQ(run(b.s, "SELECT a FROM t").result->rows.size(), 4u);
  run(b.s, "ROLLBACK");
  EXPECT_EQ(run(b.s, "SELECT a FROM t").result->rows.size(), 3u);

  // autocommit = 0 opens a transaction with the first statement.
  run(b.s, "SET autocommit = 0");
  run(b.s, "INSERT INTO t VALUES (6)");
  EXPECT_TRUE(b.s.in_transaction());
  EXPECT_EQ(run(other, "SELECT a FROM t").result->rows.size(), 3u);
  // DDL commits what came before it.
  run(b.s, "CREATE TABLE t2 (a INT)");
  EXPECT_EQ(run(other, "SELECT a FROM t").result->rows.size(), 4u);
  run(b.s, "SET autocommit = 1");

  // A row another transaction has written and not committed: the statement
  // must wait for its lock (the command phase waits; see
  // server_commands_test), and leaves nothing behind meanwhile.
  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO t VALUES (7)");
  EXPECT_THROW(run(other, "INSERT INTO t VALUES (7)"), LockWaitNeeded);
  EXPECT_FALSE(other.in_transaction());
  run(b.s, "COMMIT");
  EXPECT_EQ(refusal(other, "INSERT INTO t VALUES (7)").code, 1062);

  // A dropped table's rows go with it.
  run(b.s, "DROP TABLE t");
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  EXPECT_TRUE(run(b.s, "SELECT a FROM t").result->rows.empty());

  // SERIALIZABLE: in a transaction (BEGIN, or autocommit off) a plain SELECT
  // reads FOR SHARE, so others' changes to what it read, and inserts into
  // the keys it read, wait; a SELECT that is its own transaction locks
  // nothing past itself (the manual, "Transaction Isolation Levels").
  run(b.s, "INSERT INTO t VALUES (1), (2)");
  run(b.s, "SET transaction_isolation = 'SERIALIZABLE'");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a FROM t")), (Rows{{"1"}, {"2"}}));
  run(other, "INSERT INTO t VALUES (3)");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a FROM t WHERE a = 1")), (Rows{{"1"}}));
  EXPECT_THROW(run(other, "DELETE FROM t WHERE a = 1"), LockWaitNeeded);
  run(other, "DELETE FROM t WHERE a = 2");
  EXPECT_EQ(rows_of(run(other, "SELECT a FROM t WHERE a = 1")), (Rows{{"1"}}));
  run(b.s, "COMMIT");
  run(b.s, "SET autocommit = 0");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM t")), (Rows{{"2"}}));
  EXPECT_THROW(run(other, "INSERT INTO t VALUES (9)"), LockWaitNeeded);
  run(b.s, "COMMIT");
  run(other, "INSERT INTO t VALUES (9)");
  run(b.s, "SET autocommit = 1");
  run(b.s, "SET transaction_isolation = 'REPEATABLE-READ'");
}

// UPDATE and DELETE, observed on MySQL 8.4.13 (2026-11-16): UPDATE counts
// the rows it changed, says how many matched, and sets columns in the order
// written, each seeing those before; a raised AUTO_INCREMENT value carries
// the counter past it; DELETE removes row by row.
TEST(ExecSessionRows, UpdateAndDelete) {
  TableBed b;
  run(b.s, "CREATE TABLE t (id INT AUTO_INCREMENT PRIMARY KEY, a INT, b VARCHAR(3) DEFAULT 'x', d INT NOT NULL, u INT UNIQUE)");
  run(b.s, "INSERT INTO t (a, d, u) VALUES (1, 10, 1), (2, 20, 2), (3, 30, 3), (4, 40, NULL)");
  auto o = run(b.s, "UPDATE t SET a = a + 10 WHERE id <= 2");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.info, "Rows matched: 2  Changed: 2  Warnings: 0");
  EXPECT_EQ(row(run(b.s, "SELECT ROW_COUNT()")), (std::vector<std::string>{"2"}));
  o = run(b.s, "UPDATE t SET a = a WHERE id = 1");
  EXPECT_EQ(o.affected_rows, 0u);
  EXPECT_EQ(o.info, "Rows matched: 1  Changed: 0  Warnings: 0");
  b.expect_refused("UPDATE t SET b = 'abcd' WHERE id = 1", 1406, "22001", "Data too long for column 'b' at row 1");
  b.expect_refused("UPDATE t SET d = NULL WHERE id = 1", 1048, "23000", "Column 'd' cannot be null");
  b.expect_refused("UPDATE t SET u = 2 WHERE id = 1", 1062, "23000", "Duplicate entry '2' for key 't.u'");
  b.expect_refused("UPDATE t SET id = 2 WHERE id = 1", 1062, "23000", "Duplicate entry '2' for key 't.PRIMARY'");
  b.expect_refused("UPDATE t SET zz = 1", 1054, "42S22", "Unknown column 'zz' in 'field list'");
  b.expect_refused("UPDATE t SET a = 'x' WHERE id = 1", 1366, "HY000", "Incorrect integer value: 'x' for column 'a' at row 1");
  run(b.s, "UPDATE t SET b = DEFAULT WHERE id = 3");
  o = run(b.s, "UPDATE t SET a = 5, b = 'yy' WHERE a > 100");
  EXPECT_EQ(o.info, "Rows matched: 0  Changed: 0  Warnings: 0");
  run(b.s, "UPDATE t SET a = a + 1 ORDER BY id DESC LIMIT 2");
  run(b.s, "UPDATE t SET id = id + 10 WHERE id = 4");
  run(b.s, "UPDATE t SET b = 'ab ' WHERE id = 2");
  EXPECT_TRUE(b.s.warnings().empty());
  run(b.s, "UPDATE t SET a = NULL, b = NULL WHERE id = 3");
  b.expect_refused("UPDATE nothere SET a = 1", 1146, "42S02", "Table 'pt.nothere' doesn't exist");
  run(b.s, "UPDATE t AS x SET x.a = 7 WHERE x.id = 2");
  b.expect_refused("UPDATE t SET a = 1 WHERE zz = 1", 1054, "42S22", "Unknown column 'zz' in 'where clause'");
  b.expect_refused("UPDATE t SET d = DEFAULT WHERE id = 2", 1364, "HY000", "Field 'd' doesn't have a default value");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM t")),
            (Rows{{"1", "11", "x", "10", "1"}, {"2", "7", "ab ", "20", "2"}, {"3", "NULL", "NULL", "30", "3"}, {"14", "5", "x", "40", "NULL"}}));
  o = run(b.s, "DELETE FROM t WHERE id = 2");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.info, "");
  EXPECT_EQ(run(b.s, "DELETE FROM t WHERE a > 1000").affected_rows, 0u);
  run(b.s, "DELETE FROM t ORDER BY id DESC LIMIT 1");
  b.expect_refused("DELETE FROM nothere", 1146, "42S02", "Table 'pt.nothere' doesn't exist");
  b.expect_refused("DELETE FROM t WHERE zz = 1", 1054, "42S22", "Unknown column 'zz' in 'where clause'");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM t")), (Rows{{"1", "11", "x", "10", "1"}, {"3", "NULL", "NULL", "30", "3"}}));
  // The key and the unique value of a row deleted are free again.
  run(b.s, "INSERT INTO t (id, a, d, u) VALUES (2, 9, 9, 2)");
  EXPECT_EQ(run(b.s, "DELETE FROM t").affected_rows, 3u);
  // The counter went past 14, which an UPDATE set.
  EXPECT_EQ(run(b.s, "INSERT INTO t (a, d) VALUES (1, 1)").last_insert_id, 15u);

  run(b.s, "CREATE TABLE n (a INT, b INT)");
  run(b.s, "INSERT INTO n VALUES (1, 1), (2, 2), (1, 3)");
  run(b.s, "UPDATE n SET b = b * 10 WHERE a = 1");
  run(b.s, "DELETE FROM n WHERE b = 2");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n")), (Rows{{"1", "10"}, {"1", "30"}}));
  run(b.s, "UPDATE n SET a = 1, a = 2");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n")), (Rows{{"2", "10"}, {"2", "30"}}));
  run(b.s, "UPDATE n SET b = a, a = b");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM n")), (Rows{{"2", "2"}, {"2", "2"}}));
}

// Arithmetic carries 81 digits. A literal past them is held as MySQL holds it,
// never read beyond what was parsed (observed on MySQL 8.4.13, 2026-12-11).
TEST(ExecSessionRows, ALiteralPastTheDigitsCarriedIsHeldNotMisread) {
  TableBed b;
  const std::string long_whole(90, '9');
  const std::string largest(65, '9');
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + long_whole)), (Rows{{largest}}));
  const auto warnings = rows_of(run(b.s, "SHOW WARNINGS"));
  ASSERT_EQ(warnings.size(), 1u);
  EXPECT_EQ(warnings[0][2], "Truncated incorrect DECIMAL value: '" + std::string(81, '9') + "'");
  EXPECT_EQ(rows_of(run(b.s, "SELECT -" + long_whole + ".5")), (Rows{{"-" + largest}}));
  // Nine words of nine digits: a written 0 takes one of them; cut, not rounded.
  EXPECT_EQ(rows_of(run(b.s, "SELECT 0." + std::string(90, '6'))), (Rows{{"0." + std::string(72, '6')}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + std::string(90, '0') + "7.5")), (Rows{{"7.5"}}));

  run(b.s, "CREATE TABLE t (id INT PRIMARY KEY, d DECIMAL(10,2))");
  run(b.s, "INSERT INTO t VALUES (1, 0." + std::string(90, '3') + "), (2, 5)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, d FROM t WHERE d < " + long_whole)), (Rows{{"1", "0.33"}, {"2", "5.00"}}));
  EXPECT_EQ(rows_of(run(b.s, "SHOW WARNINGS")).size(), 1u);

  // A string stored in a column of numbers is bounded too: 60 digits, a point
  // and 22 more are ten words.
  run(b.s, "CREATE TABLE h (id INT PRIMARY KEY, a DECIMAL(65,0), b BIGINT)");
  const std::string fours(60, '4');
  EXPECT_EQ(refusal(b.s, "INSERT INTO h (id, a) VALUES (1, '" + fours + "." + std::string(22, '5') + "')").code, 1366);
  EXPECT_EQ(refusal(b.s, "INSERT INTO h (id, b) VALUES (1, '" + fours + "." + std::string(22, '5') + "')").code, 1264);
  run(b.s, "INSERT INTO h (id, a) VALUES (1, '" + fours + "." + std::string(18, '5') + "')");
  run(b.s, "INSERT INTO h (id, b) VALUES (2, '-1." + std::string(90, '6') + "')");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a FROM h WHERE id = 1")), (Rows{{fours.substr(1) + "5"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b FROM h WHERE id = 2")), (Rows{{"-2"}}));

  // ROUND past them is NULL, and no error.
  const std::string widest(81, '9');
  EXPECT_EQ(rows_of(run(b.s, "SELECT ROUND(" + widest + ", -1) IS NULL, ROUND(" + widest + ", -82)")), (Rows{{"1", "0"}}));
}

// A quoted number beside a BIGINT or DECIMAL column is compared exactly, not
// as a DOUBLE, whose 53 bits hold 9007199254740992 and not the number after
// it (observed on MySQL 8.4.13, 2026-12-11). A statement that matched the
// neighbour too would change or delete a row it does not name.
TEST(ExecSessionRows, AQuotedNumberNamesItsOwnRowOnly) {
  TableBed b;
  run(b.s, "CREATE TABLE t (id INT PRIMARY KEY, b BIGINT, u BIGINT UNSIGNED, d DECIMAL(30,2), n INT DEFAULT 0)");
  run(b.s,
      "INSERT INTO t (id, b, u, d) VALUES (1, 9007199254740992, 18446744073709551614, 9007199254740992), "
      "(2, 9007199254740993, 18446744073709551615, 9007199254740993)");
  const auto ids = [&](const std::string& where) { return rows_of(run(b.s, "SELECT id FROM t WHERE " + where)); };
  for (const std::string column : {"b", "d"}) {
    SCOPED_TRACE(column);
    EXPECT_EQ(ids(column + " = '9007199254740992'"), (Rows{{"1"}}));
    EXPECT_EQ(ids("'9007199254740993' = " + column), (Rows{{"2"}}));
    EXPECT_EQ(ids(column + " > '9007199254740992'"), (Rows{{"2"}}));
    EXPECT_EQ(ids(column + " != '9007199254740993'"), (Rows{{"1"}}));
    EXPECT_EQ(ids(column + " IN ('9007199254740993')"), (Rows{{"2"}}));
    EXPECT_EQ(ids(column + " BETWEEN '9007199254740993' AND '9007199254740993'"), (Rows{{"2"}}));
    EXPECT_EQ(ids("NULLIF(" + column + ", '9007199254740993') IS NULL"), (Rows{{"2"}}));
  }
  EXPECT_EQ(ids("u = '18446744073709551615'"), (Rows{{"2"}}));
  EXPECT_EQ(ids("b BETWEEN '9007199254740993' AND '9007199254740994'"), (Rows{{"2"}}));
  // MySQL compares these as DOUBLE: a computed BIGINT, and a DECIMAL beside
  // more than one element or between two unlike strings.
  EXPECT_EQ(ids("d BETWEEN '9007199254740993' AND '9007199254740994'"), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(ids("b + 0 = '9007199254740992'"), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(ids("d IN ('9007199254740992', '1')"), (Rows{{"1"}, {"2"}}));

  EXPECT_EQ(run(b.s, "UPDATE t SET n = n + 1 WHERE b = '9007199254740993'").affected_rows, 1u);
  EXPECT_EQ(run(b.s, "UPDATE t SET n = n + 1 WHERE d = '9007199254740993'").affected_rows, 1u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, n FROM t")), (Rows{{"1", "0"}, {"2", "2"}}));
  EXPECT_EQ(run(b.s, "DELETE FROM t WHERE d = '9007199254740992.5'").affected_rows, 0u);
  EXPECT_EQ(run(b.s, "DELETE FROM t WHERE b = '9007199254740993'").affected_rows, 1u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM t")), (Rows{{"1"}}));
  EXPECT_EQ(run(b.s, "DELETE FROM t WHERE d = '9007199254740993'").affected_rows, 0u);
}

// UPDATE and DELETE in transactions: they build on the latest commit, not
// the snapshot (InnoDB's current read), so no change is lost; a row another
// transaction holds must be waited for; ROLLBACK brings rows back.
TEST(ExecSessionRows, UpdatesInTransactions) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE c (id INT PRIMARY KEY, n INT)");
  run(b.s, "INSERT INTO c VALUES (1, 0)");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM c")), (Rows{{"0"}}));
  run(other, "UPDATE c SET n = n + 1");
  // The snapshot still says 0; the UPDATE adds to the 1 committed.
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM c")), (Rows{{"0"}}));
  run(b.s, "UPDATE c SET n = n + 1");
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM c")), (Rows{{"2"}}));
  // Its row is locked until it ends.
  EXPECT_THROW(run(other, "UPDATE c SET n = 100"), LockWaitNeeded);
  EXPECT_THROW(run(other, "DELETE FROM c"), LockWaitNeeded);
  run(b.s, "COMMIT");
  EXPECT_EQ(rows_of(run(other, "SELECT n FROM c")), (Rows{{"2"}}));
  run(b.s, "BEGIN");
  run(b.s, "DELETE FROM c");
  EXPECT_TRUE(run(b.s, "SELECT n FROM c").result->rows.empty());
  EXPECT_EQ(rows_of(run(other, "SELECT n FROM c")), (Rows{{"2"}}));
  run(b.s, "ROLLBACK");
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM c")), (Rows{{"2"}}));
}

// Locking reads, as two sessions saw them on MySQL 8.4.13: a plain read never
// waits; FOR UPDATE and FOR SHARE NOWAIT on a held row are 3572; SKIP LOCKED
// leaves held rows out; a held row makes the reader wait; shared locks share
// and keep an UPDATE out; a locking read sees the latest commit where the
// snapshot does not; OF names the table (3568), a table takes one clause
// (3569); a locking read keeps others' inserts out of the table's keys,
// but under READ COMMITTED.
TEST(ExecSessionRows, LockingReads) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE lk (id INT PRIMARY KEY, n INT)");
  run(b.s, "INSERT INTO lk VALUES (1, 10), (2, 20), (3, 30)");
  const std::string nowait = "Statement aborted because lock(s) could not be acquired immediately and NOWAIT is set.";

  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM lk WHERE id = 1 FOR UPDATE")), (Rows{{"1", "10"}}));
  EXPECT_EQ(rows_of(run(other, "SELECT * FROM lk WHERE id = 1")), (Rows{{"1", "10"}}));
  auto r = refusal(other, "SELECT * FROM lk WHERE id = 1 FOR UPDATE NOWAIT");
  EXPECT_EQ(r.code, 3572);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_EQ(r.message, nowait);
  EXPECT_EQ(refusal(other, "SELECT * FROM lk WHERE id = 1 FOR SHARE NOWAIT").code, 3572);
  EXPECT_EQ(rows_of(run(other, "SELECT * FROM lk FOR UPDATE SKIP LOCKED")), (Rows{{"2", "20"}, {"3", "30"}}));
  EXPECT_THROW(run(other, "SELECT * FROM lk WHERE id = 1 FOR UPDATE"), LockWaitNeeded);
  run(other, "UPDATE lk SET n = 21 WHERE id = 2");
  run(b.s, "COMMIT");

  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM lk WHERE id = 2 FOR SHARE")), (Rows{{"2", "21"}}));
  EXPECT_EQ(rows_of(run(other, "SELECT * FROM lk WHERE id = 2 FOR SHARE")), (Rows{{"2", "21"}}));
  EXPECT_EQ(rows_of(run(other, "SELECT * FROM lk WHERE id = 2 LOCK IN SHARE MODE")), (Rows{{"2", "21"}}));
  EXPECT_THROW(run(other, "UPDATE lk SET n = 22 WHERE id = 2"), LockWaitNeeded);
  run(other, "UPDATE lk SET n = 33 WHERE id = 3");
  run(b.s, "COMMIT");

  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM lk WHERE id = 3")), (Rows{{"33"}}));
  run(other, "UPDATE lk SET n = 34 WHERE id = 3");
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM lk WHERE id = 3")), (Rows{{"33"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM lk WHERE id = 3 FOR SHARE")), (Rows{{"34"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM lk FOR SHARE")), (Rows{{"3"}}));
  run(b.s, "COMMIT");

  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM lk FOR UPDATE OF lk")), (Rows{{"1"}, {"2"}, {"3"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM lk AS x WHERE id = 1 FOR UPDATE OF x")), (Rows{{"1"}}));
  r = refusal(b.s, "SELECT * FROM lk FOR UPDATE OF u");
  EXPECT_EQ(r.code, 3568);
  EXPECT_EQ(r.message, "Unresolved table name `u` in locking clause.");
  r = refusal(b.s, "SELECT * FROM lk FOR SHARE FOR UPDATE");
  EXPECT_EQ(r.code, 3569);
  EXPECT_EQ(r.message, "Table lk appears in multiple locking clauses.");
  EXPECT_THROW(run(b.s, "SELECT * FROM lk LOCK IN SHARE MODE NOWAIT"), sql::SyntaxError);
  EXPECT_THROW(run(b.s, "SELECT * FROM lk FOR UPDATE NOWAIT SKIP LOCKED"), sql::SyntaxError);
  EXPECT_EQ(rows_of(run(b.s, "SELECT 1 FOR UPDATE")), (Rows{{"1"}}));

  // The keys read are kept from others' inserts until the reader ends.
  run(b.s, "BEGIN");
  run(b.s, "SELECT * FROM lk WHERE n > 100 FOR UPDATE");
  EXPECT_THROW(run(other, "INSERT INTO lk VALUES (9, 90)"), LockWaitNeeded);
  run(b.s, "COMMIT");
  run(other, "INSERT INTO lk VALUES (9, 90)");
  // READ COMMITTED takes no such locks.
  run(b.s, "SET SESSION transaction_isolation = 'READ-COMMITTED'");
  run(b.s, "BEGIN");
  run(b.s, "SELECT * FROM lk WHERE n > 100 FOR UPDATE");
  run(other, "INSERT INTO lk VALUES (8, 80)");
  run(b.s, "COMMIT");

  // A WHERE that bounds the integer primary key locks only that stretch of
  // keys, as InnoDB's next-key locks over the index do.
  run(b.s, "SET SESSION transaction_isolation = 'REPEATABLE-READ'");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM lk WHERE id = 2 FOR UPDATE")), (Rows{{"2"}}));
  run(other, "INSERT INTO lk VALUES (5, 50)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM lk WHERE id BETWEEN 3 AND 7 AND n >= 0 FOR SHARE")), (Rows{{"3"}, {"5"}}));
  EXPECT_THROW(run(other, "INSERT INTO lk VALUES (6, 60)"), LockWaitNeeded);
  run(other, "INSERT INTO lk VALUES (10, 100)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM lk WHERE id IN (11, 13) FOR SHARE")), (Rows{}));
  EXPECT_THROW(run(other, "INSERT INTO lk VALUES (12, 120)"), LockWaitNeeded);
  run(other, "INSERT INTO lk VALUES (14, 140)");
  run(b.s, "COMMIT");
  run(other, "INSERT INTO lk VALUES (6, 60)");

  // A constant on the left is read as the key's bound; bounds of one side
  // meet at the narrower; a bound that cannot be read leaves the range whole.
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM lk WHERE 20 < id AND id > 12 AND 30 >= id AND id <= 40 FOR SHARE")), (Rows{}));
  EXPECT_THROW(run(other, "INSERT INTO lk VALUES (25, 250)"), LockWaitNeeded);
  run(other, "INSERT INTO lk VALUES (20, 200)");
  run(other, "INSERT INTO lk VALUES (31, 310)");
  run(b.s, "COMMIT");
  EXPECT_EQ(refusal(b.s, "SELECT id FROM lk WHERE id = 9223372036854775807 + 1 FOR SHARE").code, 1690);
}

// SET autocommit = 1 commits the transaction open only where autocommit was
// off (observed on MySQL 8.4.13).
TEST(ExecSessionRows, AutocommitAlreadyOnCommitsNothing) {
  TableBed b;
  run(b.s, "CREATE TABLE ac (id INT PRIMARY KEY)");
  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO ac VALUES (1)");
  run(b.s, "SET autocommit = 1");
  EXPECT_TRUE(b.s.in_transaction());
  run(b.s, "ROLLBACK");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM ac")), (Rows{}));
  run(b.s, "SET autocommit = 0");
  run(b.s, "INSERT INTO ac VALUES (2)");
  run(b.s, "SET autocommit = 1");
  EXPECT_FALSE(b.s.in_transaction());
  run(b.s, "ROLLBACK");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM ac")), (Rows{{"2"}}));
}

// WITH CONSISTENT SNAPSHOT reads as of the START TRANSACTION under REPEATABLE
// READ, and is ignored with a warning at any other level (observed).
TEST(ExecSessionRows, ConsistentSnapshot) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE cs (id INT PRIMARY KEY)");
  run(b.s, "START TRANSACTION WITH CONSISTENT SNAPSHOT");
  EXPECT_TRUE(b.s.warnings().empty());
  run(other, "INSERT INTO cs VALUES (1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM cs")), (Rows{}));
  run(b.s, "COMMIT");
  run(b.s, "START TRANSACTION");
  run(other, "INSERT INTO cs VALUES (2)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM cs")), (Rows{{"1"}, {"2"}}));
  run(b.s, "COMMIT");
  for (const char* level : {"READ UNCOMMITTED", "READ COMMITTED", "SERIALIZABLE"}) {
    run(b.s, std::string("SET TRANSACTION ISOLATION LEVEL ") + level);
    run(b.s, "START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY");
    ASSERT_EQ(b.s.warnings().size(), 1u) << level;
    EXPECT_EQ(b.s.warnings()[0].level, "Warning");
    EXPECT_EQ(b.s.warnings()[0].code, 138);
    EXPECT_EQ(b.s.warnings()[0].message,
              "InnoDB: WITH CONSISTENT SNAPSHOT was ignored because this phrase can only be used with REPEATABLE READ isolation level.");
    EXPECT_TRUE(b.s.in_transaction());
    run(b.s, "ROLLBACK");
  }
}

// Savepoints (the manual, "SAVEPOINT, ROLLBACK TO SAVEPOINT, and RELEASE
// SAVEPOINT Statements"): ROLLBACK TO undoes the rows after it and drops the
// savepoints after it; RELEASE drops it and those after it and undoes nothing;
// one set again moves to the end; the transaction's end drops them all.
TEST(ExecSessionRows, Savepoints) {
  TableBed b;
  run(b.s, "CREATE TABLE sp (id INT PRIMARY KEY, n INT, UNIQUE KEY (n))");
  const auto missing = [&](const std::string& sql, const std::string& name) {
    const auto r = refusal(b.s, sql);
    EXPECT_EQ(r.code, 1305) << sql;
    EXPECT_EQ(r.sqlstate, "42000") << sql;
    EXPECT_EQ(r.message, "SAVEPOINT " + name + " does not exist") << sql;
  };
  const auto all = [&] { return rows_of(run(b.s, "SELECT id, n FROM sp ORDER BY id")); };

  // Its own transaction, under autocommit, ends with it.
  run(b.s, "SAVEPOINT a");
  EXPECT_FALSE(b.s.in_transaction());
  missing("ROLLBACK TO a", "a");
  missing("RELEASE SAVEPOINT a", "a");

  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO sp VALUES (1, 1)");
  run(b.s, "SAVEPOINT a");
  run(b.s, "INSERT INTO sp VALUES (2, 2)");
  run(b.s, "SAVEPOINT b");
  run(b.s, "UPDATE sp SET n = 10, id = 11 WHERE id = 1");
  run(b.s, "DELETE FROM sp WHERE id = 2");
  EXPECT_EQ(all(), (Rows{{"11", "10"}}));
  run(b.s, "ROLLBACK TO SAVEPOINT b");
  EXPECT_EQ(all(), (Rows{{"1", "1"}, {"2", "2"}}));
  run(b.s, "ROLLBACK WORK TO A");
  EXPECT_EQ(all(), (Rows{{"1", "1"}}));
  missing("ROLLBACK TO b", "b");
  EXPECT_TRUE(b.s.in_transaction());

  // A statement that fails undoes itself alone and leaves the savepoints.
  run(b.s, "INSERT INTO sp VALUES (3, 3)");
  EXPECT_EQ(refusal(b.s, "INSERT INTO sp VALUES (4, 4), (5, 3)").code, 1062);
  EXPECT_EQ(all(), (Rows{{"1", "1"}, {"3", "3"}}));
  run(b.s, "SAVEPOINT b");
  // Set again, a stands after b.
  run(b.s, "SAVEPOINT a");
  run(b.s, "INSERT INTO sp VALUES (6, 6)");
  run(b.s, "ROLLBACK TO b");
  missing("ROLLBACK TO a", "a");
  EXPECT_EQ(all(), (Rows{{"1", "1"}, {"3", "3"}}));

  run(b.s, "SAVEPOINT c");
  run(b.s, "INSERT INTO sp VALUES (7, 7)");
  run(b.s, "RELEASE SAVEPOINT b");
  missing("ROLLBACK TO c", "c");
  EXPECT_EQ(all(), (Rows{{"1", "1"}, {"3", "3"}, {"7", "7"}}));
  // With none left, a failed statement still undoes itself alone.
  EXPECT_EQ(refusal(b.s, "INSERT INTO sp VALUES (8, 8), (9, 7)").code, 1062);
  run(b.s, "SAVEPOINT d");
  run(b.s, "COMMIT");
  EXPECT_EQ(all(), (Rows{{"1", "1"}, {"3", "3"}, {"7", "7"}}));
  run(b.s, "BEGIN");
  missing("ROLLBACK TO d", "d");
  run(b.s, "SAVEPOINT d");
  run(b.s, "ROLLBACK");
  run(b.s, "BEGIN");
  missing("ROLLBACK TO d", "d");
  run(b.s, "SAVEPOINT d");
  run(b.s, "BEGIN");
  missing("ROLLBACK TO d", "d");
  run(b.s, "SAVEPOINT d");
  run(b.s, "CREATE TABLE sp2 (a INT)");
  missing("ROLLBACK TO d", "d");
}

// A savepoint's name is told from others as utf8mb3_general_ci tells them, its
// trailing spaces counting; an empty quoted one is a name, and an unquoted
// `savepoint` is one too (observed).
TEST(ExecSessionRows, SavepointNames) {
  TableBed b;
  run(b.s, "BEGIN");
  run(b.s, "SAVEPOINT `\xC3\xA9`");
  run(b.s, "ROLLBACK TO e");
  run(b.s, "ROLLBACK TO \xC3\x89");
  EXPECT_EQ(refusal(b.s, "ROLLBACK TO `e `").message, "SAVEPOINT e  does not exist");
  run(b.s, "SAVEPOINT ``");
  run(b.s, "ROLLBACK TO ``");
  run(b.s, "SAVEPOINT savepoint");
  run(b.s, "ROLLBACK TO SAVEPOINT savepoint");
  EXPECT_THROW(run(b.s, "ROLLBACK TO savepoint"), sql::SyntaxError);
  for (const char* text : {"SAVEPOINT a", "ROLLBACK TO a", "RELEASE SAVEPOINT a"})
    EXPECT_EQ(refusal(b.s, std::string("PREPARE p FROM '") + text + "'").code, 1295) << text;
}

// With autocommit off a savepoint stands before any transaction is open, and
// opens none; turning autocommit on drops them, even then (observed).
TEST(ExecSessionRows, SavepointsWithoutAutocommit) {
  TableBed b;
  run(b.s, "CREATE TABLE sa (id INT PRIMARY KEY)");
  run(b.s, "SET autocommit = 0");
  run(b.s, "SAVEPOINT a");
  EXPECT_FALSE(b.s.in_transaction());
  run(b.s, "SET TRANSACTION ISOLATION LEVEL READ COMMITTED");
  run(b.s, "SET autocommit = 0");
  run(b.s, "INSERT INTO sa VALUES (1)");
  run(b.s, "ROLLBACK TO a");
  EXPECT_TRUE(b.s.in_transaction());
  EXPECT_EQ(refusal(b.s, "SET TRANSACTION READ ONLY").code, 1568);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM sa")), (Rows{}));
  run(b.s, "COMMIT");
  EXPECT_EQ(refusal(b.s, "ROLLBACK TO a").code, 1305);
  run(b.s, "SAVEPOINT a");
  run(b.s, "SET autocommit = 1");
  run(b.s, "SET autocommit = 0");
  EXPECT_EQ(refusal(b.s, "ROLLBACK TO a").code, 1305);
}

// What ROLLBACK TO keeps, as two sessions saw it on MySQL 8.4.13: where the
// transaction had used a table before the savepoint, every lock taken since
// and its snapshot; where it had not, neither.
TEST(ExecSessionRows, SavepointsAndLocks) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE sl (id INT PRIMARY KEY, n INT)");
  run(b.s, "INSERT INTO sl VALUES (1, 1), (2, 2)");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM sl")), (Rows{{"2"}}));
  run(b.s, "SAVEPOINT a");
  run(b.s, "UPDATE sl SET n = 5 WHERE id = 1");
  run(b.s, "INSERT INTO sl VALUES (3, 3)");
  run(b.s, "ROLLBACK TO a");
  EXPECT_THROW(run(other, "UPDATE sl SET n = 6 WHERE id = 1"), LockWaitNeeded);
  EXPECT_THROW(run(other, "INSERT INTO sl VALUES (3, 3)"), LockWaitNeeded);
  run(other, "INSERT INTO sl VALUES (4, 4)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM sl")), (Rows{{"2"}}));
  run(b.s, "COMMIT");
  run(other, "INSERT INTO sl VALUES (3, 3)");

  run(b.s, "BEGIN");
  run(b.s, "SAVEPOINT a");
  run(b.s, "UPDATE sl SET n = 5 WHERE id = 1");
  EXPECT_THROW(run(other, "UPDATE sl SET n = 6 WHERE id = 1"), LockWaitNeeded);
  run(b.s, "ROLLBACK TO a");
  run(other, "UPDATE sl SET n = 6 WHERE id = 1");
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM sl WHERE id = 1")), (Rows{{"6"}}));
  EXPECT_TRUE(b.s.in_transaction());
  run(b.s, "ROLLBACK TO a");
  run(b.s, "COMMIT");
}

// An upsert whose row another transaction holds waits for it; an INSERT ...
// SELECT whose source fails leaves nothing.
TEST(ExecSessionRows, UpsertsWaitAndSourcesFail) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE w (id INT PRIMARY KEY, k INT UNIQUE, n INT)");
  run(b.s, "INSERT INTO w VALUES (1, 1, 1)");
  run(b.s, "BEGIN");
  run(b.s, "SELECT * FROM w WHERE id = 1 FOR SHARE");
  EXPECT_THROW(run(other, "INSERT INTO w VALUES (5, 1, 5) ON DUPLICATE KEY UPDATE n = 7"), LockWaitNeeded);
  run(b.s, "COMMIT");
  EXPECT_EQ(run(other, "INSERT INTO w VALUES (5, 1, 5) ON DUPLICATE KEY UPDATE n = 7").affected_rows, 2u);
  b.expect_refused("INSERT INTO w SELECT * FROM missing", 1146, "42S02", "Table 'pt.missing' doesn't exist");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM w")), (Rows{{"1", "1", "7"}}));
}

// INSERT IGNORE's OK: only the rows inserted are affected; several rows give
// "Records: n  Duplicates: d  Warnings: w"; a skipped row's generated value
// is the next row's, and the statement's id is the first row inserted's
// (observed on MySQL 8.4.13 through PyMySQL).
TEST(ExecSessionRows, InsertIgnoreCountsWhatItInserted) {
  TableBed b;
  run(b.s, "CREATE TABLE g (id INT AUTO_INCREMENT PRIMARY KEY, u VARCHAR(3) UNIQUE, n INT NOT NULL)");
  run(b.s, "INSERT INTO g VALUES (1, 'a', 1)");
  auto o = run(b.s, "INSERT IGNORE INTO g VALUES (1, 'b', 2), (2, 'a', 3), (3, 'c', 4)");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.info, "Records: 3  Duplicates: 2  Warnings: 2");
  o = run(b.s, "INSERT IGNORE INTO g VALUES (1, 'b', 2)");
  EXPECT_EQ(o.affected_rows, 0u);
  EXPECT_EQ(o.info, "");
  EXPECT_EQ(b.s.warnings().size(), 1u);
  o = run(b.s, "INSERT IGNORE INTO g (u, n) VALUES ('dddd', NULL)");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.last_insert_id, 4u);
  EXPECT_EQ(b.s.warnings().size(), 2u);
  o = run(b.s, "INSERT IGNORE INTO g (u, n) VALUES ('c', 1), ('e', 1)");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.info, "Records: 2  Duplicates: 1  Warnings: 1");
  EXPECT_EQ(o.last_insert_id, 5u);
  o = run(b.s, "INSERT IGNORE INTO g (u, n) VALUES ('c', 1)");
  EXPECT_EQ(o.affected_rows, 0u);
  EXPECT_EQ(o.last_insert_id, 0u);
  o = run(b.s, "INSERT IGNORE INTO g (u, n) VALUES ('h', 1)");
  EXPECT_EQ(o.last_insert_id, 8u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, u, n FROM g ORDER BY id")),
            (Rows{{"1", "a", "1"}, {"3", "c", "4"}, {"4", "ddd", "0"}, {"5", "e", "1"}, {"8", "h", "1"}}));
}

// REPLACE deletes each row its new row would duplicate, by any unique key,
// then inserts it: each deleted row and each inserted counts; several rows
// give "Records: n  Duplicates: <deleted>  Warnings: w"; a generated id is
// always new. The OK's id is the first generated, else the AUTO_INCREMENT
// value given (observed on MySQL 8.4.13 through PyMySQL).
TEST(ExecSessionRows, ReplaceDeletesWhatItsRowWouldDuplicate) {
  TableBed b;
  run(b.s, "CREATE TABLE r (id INT AUTO_INCREMENT PRIMARY KEY, u VARCHAR(3) UNIQUE, n INT NOT NULL DEFAULT 7)");
  auto o = run(b.s, "INSERT INTO r VALUES (1, 'a', 1), (2, 'b', 2), (3, 'c', 3)");
  EXPECT_EQ(o.last_insert_id, 3u);
  o = run(b.s, "REPLACE INTO r VALUES (4, 'd', 4)");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.last_insert_id, 4u);
  o = run(b.s, "REPLACE INTO r VALUES (1, 'a', 10)");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.last_insert_id, 1u);
  o = run(b.s, "REPLACE INTO r VALUES (2, 'c', 20)");
  EXPECT_EQ(o.affected_rows, 3u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, u, n FROM r ORDER BY id")), (Rows{{"1", "a", "10"}, {"2", "c", "20"}, {"4", "d", "4"}}));
  o = run(b.s, "REPLACE INTO r (u, n) VALUES ('d', 40), ('e', 50), ('e', 51)");
  EXPECT_EQ(o.affected_rows, 5u);
  EXPECT_EQ(o.info, "Records: 3  Duplicates: 2  Warnings: 0");
  EXPECT_EQ(o.last_insert_id, 5u);
  o = run(b.s, "REPLACE r SET id = 9, u = 'z'");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.last_insert_id, 9u);
  o = run(b.s, "REPLACE INTO r (u) VALUES ('a')");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.last_insert_id, 10u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, u, n FROM r ORDER BY id")),
            (Rows{{"2", "c", "20"}, {"5", "d", "40"}, {"7", "e", "51"}, {"9", "z", "7"}, {"10", "a", "7"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT LAST_INSERT_ID()")), (Rows{{"10"}}));
  b.expect_refused("REPLACE INTO r (u, n) VALUES ('q', NULL)", 1048, "23000", "Column 'n' cannot be null");
}

// INSERT ... ON DUPLICATE KEY UPDATE: a row inserted is 1 affected, a row
// updated 2, one the assignments leave as it was 0; several rows give
// "Records: n  Duplicates: d  Warnings: w"; the OK's id is a generated
// value, else the updated row's AUTO_INCREMENT value; LAST_INSERT_ID()
// moves only for a generated one (observed on MySQL 8.4.13 through PyMySQL).
TEST(ExecSessionRows, OnDuplicateKeyUpdateUpdatesTheRowAKeyHolds) {
  TableBed b;
  run(b.s, "CREATE TABLE p (id INT AUTO_INCREMENT PRIMARY KEY, u VARCHAR(3) UNIQUE, n INT NOT NULL DEFAULT 0)");
  run(b.s, "INSERT INTO p VALUES (1, 'a', 1), (2, 'b', 2)");
  auto o = run(b.s, "INSERT INTO p (u, n) VALUES ('c', 3) ON DUPLICATE KEY UPDATE n = n + 100");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.last_insert_id, 3u);
  o = run(b.s, "INSERT INTO p (u, n) VALUES ('a', 5) ON DUPLICATE KEY UPDATE n = n + 100");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.last_insert_id, 1u);
  o = run(b.s, "INSERT INTO p (u, n) VALUES ('a', 5) ON DUPLICATE KEY UPDATE n = n");
  EXPECT_EQ(o.affected_rows, 0u);
  EXPECT_EQ(o.last_insert_id, 0u);
  o = run(b.s, "INSERT INTO p (u, n) VALUES ('b', 7) ON DUPLICATE KEY UPDATE n = VALUES(n)");
  EXPECT_EQ(o.affected_rows, 2u);
  ASSERT_EQ(b.s.warnings().size(), 1u);
  EXPECT_EQ(b.s.warnings()[0].code, 1287);
  run(b.s, "INSERT INTO p (u, n) VALUES ('b', 8) AS new ON DUPLICATE KEY UPDATE n = new.n + p.n");
  run(b.s, "INSERT INTO p (u, n) VALUES ('b', 9) AS new (x, y) ON DUPLICATE KEY UPDATE n = y + new.y");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, u, n FROM p ORDER BY id")), (Rows{{"1", "a", "101"}, {"2", "b", "18"}, {"3", "c", "3"}}));
  o = run(b.s, "INSERT INTO p (u, n) VALUES ('a', 1), ('d', 4), ('a', 2) ON DUPLICATE KEY UPDATE n = n + VALUES(n)");
  EXPECT_EQ(o.affected_rows, 5u);
  EXPECT_EQ(o.info, "Records: 3  Duplicates: 2  Warnings: 1");
  EXPECT_EQ(o.last_insert_id, 9u);
  b.expect_refused("INSERT INTO p (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE u = 'b'", 1062, "23000", "Duplicate entry 'b' for key 'p.u'");
  o = run(b.s, "INSERT INTO p (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE id = id + 10, n = id");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.last_insert_id, 11u);
  b.expect_refused("INSERT INTO p (u, n) VALUES ('z', 1) ON DUPLICATE KEY UPDATE nope = 1", 1054, "42S22", "Unknown column 'nope' in 'field list'");
  b.expect_refused("INSERT INTO p (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE n = NULL", 1048, "23000", "Column 'n' cannot be null");
  o = run(b.s, "INSERT IGNORE INTO p (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE n = NULL");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(b.s.warnings().size(), 1u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, u, n FROM p ORDER BY id")), (Rows{{"2", "b", "18"}, {"3", "c", "3"}, {"9", "d", "4"}, {"11", "a", "0"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT LAST_INSERT_ID()")), (Rows{{"9"}}));
}

// INSERT ... SELECT and REPLACE ... SELECT as PyMySQL saw them on MySQL
// 8.4.13: the info line always; AUTO_INCREMENT values reserved 1, 2, 4 at a
// time, as rows not counted ahead; the OK's id only a generated one; a
// table's column copied too long is 1265, an expression 1406; a table may
// feed itself.
TEST(ExecSessionRows, InsertSelect) {
  TableBed b;
  run(b.s, "CREATE TABLE s (a INT, b VARCHAR(5))");
  run(b.s, "CREATE TABLE t (id INT AUTO_INCREMENT PRIMARY KEY, a INT, b VARCHAR(3) UNIQUE)");
  run(b.s, "INSERT INTO s VALUES (1, 'x'), (2, 'y'), (3, 'zzzz'), (4, 'x')");
  auto o = run(b.s, "INSERT INTO t (a, b) SELECT a, b FROM s WHERE a = 1");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.info, "Records: 1  Duplicates: 0  Warnings: 0");
  EXPECT_EQ(o.last_insert_id, 1u);
  o = run(b.s, "INSERT INTO t (a, b) SELECT a, b FROM s WHERE a = 2 OR a = 9");
  EXPECT_EQ(o.last_insert_id, 2u);
  b.expect_refused("INSERT INTO t (a, b) SELECT a, b FROM s WHERE a = 3", 1265, "01000", "Data truncated for column 'b' at row 1");
  o = run(b.s, "INSERT IGNORE INTO t (a, b) SELECT a, b FROM s");
  EXPECT_EQ(o.affected_rows, 1u);
  EXPECT_EQ(o.info, "Records: 4  Duplicates: 3  Warnings: 4");
  EXPECT_EQ(o.last_insert_id, 3u);
  ASSERT_EQ(b.s.warnings().size(), 4u);
  EXPECT_EQ(b.s.warnings()[2].message, "Data truncated for column 'b' at row 3");
  o = run(b.s, "INSERT INTO t (a, b) SELECT a, b FROM s WHERE a > 100");
  EXPECT_EQ(o.affected_rows, 0u);
  EXPECT_EQ(o.info, "Records: 0  Duplicates: 0  Warnings: 0");
  b.expect_refused("INSERT INTO t (a) SELECT a, b FROM s", 1136, "21S01", "Column count doesn't match value count at row 1");
  o = run(b.s, "INSERT INTO t SELECT NULL, a + 10, CONCAT(b, a) FROM s WHERE a <= 2 ORDER BY a DESC LIMIT 1");
  EXPECT_EQ(o.last_insert_id, 6u);
  o = run(b.s, "INSERT INTO t (a, b) SELECT a, b FROM s WHERE a = 1 ON DUPLICATE KEY UPDATE a = t.a + 100");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.info, "Records: 1  Duplicates: 1  Warnings: 0");
  EXPECT_EQ(o.last_insert_id, 0u);
  o = run(b.s, "INSERT INTO t (a, b) SELECT a, b FROM s WHERE a = 2 ON DUPLICATE KEY UPDATE a = VALUES(a) + 200");
  EXPECT_EQ(o.info, "Records: 1  Duplicates: 1  Warnings: 1");
  o = run(b.s, "REPLACE INTO t (a, b) SELECT a, b FROM s WHERE a = 2");
  EXPECT_EQ(o.affected_rows, 2u);
  EXPECT_EQ(o.info, "Records: 1  Duplicates: 1  Warnings: 0");
  EXPECT_EQ(o.last_insert_id, 9u);
  b.expect_refused("INSERT INTO t (a, b) SELECT COUNT(*), MAX(b) FROM s", 1406, "22001", "Data too long for column 'b' at row 1");
  b.expect_refused("INSERT INTO t (a, b) SELECT a, b FROM t WHERE id = 1", 1062, "23000", "Duplicate entry 'x' for key 't.b'");
  o = run(b.s, "INSERT INTO t (a, b) SELECT a + 1000, CONCAT('q', id) FROM t");
  EXPECT_EQ(o.affected_rows, 4u);
  EXPECT_EQ(o.info, "Records: 4  Duplicates: 0  Warnings: 0");
  EXPECT_EQ(o.last_insert_id, 11u);
  b.expect_refused("INSERT INTO t (a, b) SELECT 'nine', 'n'", 1366, "HY000", "Incorrect integer value: 'nine' for column 'a' at row 1");
  o = run(b.s, "INSERT INTO t (a, b) (SELECT 5, 'p')");
  EXPECT_EQ(o.last_insert_id, 18u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM t ORDER BY id")), (Rows{{"1", "101", "x"},
                                                                    {"3", "3", "zzz"},
                                                                    {"6", "12", "y2"},
                                                                    {"9", "2", "y"},
                                                                    {"11", "1101", "q1"},
                                                                    {"12", "1003", "q3"},
                                                                    {"13", "1012", "q6"},
                                                                    {"14", "1002", "q9"},
                                                                    {"18", "5", "p"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT LAST_INSERT_ID()")), (Rows{{"18"}}));
}

// INSERT ... SELECT reads its source with shared locks and the source's key
// range, but under READ COMMITTED (the manual, "Locks Set by Different SQL
// Statements in InnoDB").
TEST(ExecSessionRows, InsertSelectLocksItsSource) {
  TableBed b;
  auto other = b.other();
  run(b.s, "CREATE TABLE src (id INT PRIMARY KEY, n INT)");
  run(b.s, "CREATE TABLE dst (id INT PRIMARY KEY, n INT)");
  run(b.s, "INSERT INTO src VALUES (1, 10), (2, 20), (5, 50)");
  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO dst SELECT * FROM src WHERE id <= 2");
  EXPECT_EQ(rows_of(run(other, "SELECT n FROM src WHERE id = 1")), (Rows{{"10"}}));
  EXPECT_EQ(rows_of(run(other, "SELECT n FROM src WHERE id = 1 FOR SHARE")), (Rows{{"10"}}));
  EXPECT_THROW(run(other, "UPDATE src SET n = 11 WHERE id = 1"), LockWaitNeeded);
  EXPECT_THROW(run(other, "INSERT INTO src VALUES (0, 0)"), LockWaitNeeded);
  run(other, "UPDATE src SET n = 51 WHERE id = 5");
  run(other, "INSERT INTO src VALUES (7, 70)");
  run(b.s, "COMMIT");
  run(other, "UPDATE src SET n = 11 WHERE id = 1");

  run(b.s, "SET SESSION transaction_isolation = 'READ-COMMITTED'");
  run(b.s, "BEGIN");
  run(b.s, "INSERT INTO dst SELECT id + 10, n FROM src WHERE id <= 2");
  run(other, "UPDATE src SET n = 12 WHERE id = 1");
  run(b.s, "COMMIT");
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM dst ORDER BY id")), (Rows{{"1", "10"}, {"2", "20"}, {"11", "11"}, {"12", "20"}}));
}

TEST(ExecSessionRows, InsertsKvasirDoesNotYetCarryOut) {
  TableBed b;
  run(b.s, "CREATE TABLE n (a INT, b INT)");
  b.expect_refused("INSERT INTO n TABLE n", 1235, "42000", "This version of Kvasir doesn't yet support 'INSERT ... TABLE'");
  b.expect_refused("REPLACE INTO n TABLE n", 1235, "42000", "This version of Kvasir doesn't yet support 'REPLACE ... TABLE'");
  b.expect_refused("INSERT INTO n (a, b) VALUES (5, a)", 1235, "42000", "This version of Kvasir doesn't yet support 'columns in VALUES'");
}

using Shapes = std::vector<Shape>;
constexpr uint16_t group_flag = 32768;  // GROUP_FLAG, NUM's bit

// Observed on MySQL 8.4.13, 2026-12-11.
struct ToldBed : TableBed {
  ToldBed() {
    run(s, "CREATE TABLE m (i INT, dt DATE, e DATE NOT NULL)");
    run(s, "INSERT INTO m VALUES (7, '2026-01-02', '2026-01-05'), (8, '2026-01-03', '2026-01-05')");
  }
  Shapes shapes_of(const std::string& sql) { return shapes(run(s, sql)); }
};

// A date an expression holds as text is told in the connection's character
// set; one a temporary table holds is a date, and arithmetic reads the date.
TEST(ExecSessionTold, ADateHeldAsText) {
  ToldBed b;
  const Shape text{f::date, ai, 40, 0, 0}, date{f::date, bin, 10, 0, binflag};
  for (const std::string e : {"IF(1, dt, NULL)", "IFNULL(dt, dt)", "COALESCE(dt, NULL)", "CASE WHEN 1 THEN dt END", "(SELECT MAX(dt) FROM m)"}) {
    SCOPED_TRACE(e);
    EXPECT_EQ(b.shapes_of("SELECT " + e + " FROM m"), (Shapes{text}));
  }
  EXPECT_EQ(b.shapes_of("SELECT MAX(dt), MAX(IFNULL(dt, e)), NULLIF(MAX(dt), 1) FROM m"), (Shapes{text, text, {f::var_string, ai, 40, 31, 0}}));
  EXPECT_EQ(b.shapes_of("SELECT IFNULL(dt, e) FROM m"), (Shapes{{f::date, ai, 40, 0, nn}}));
  EXPECT_EQ(b.shapes_of("SELECT NULLIF(dt, e) FROM m"), (Shapes{{f::var_string, ai, 40, 31, 0}}));
  EXPECT_EQ(b.shapes_of("SELECT MAX(dt) FROM m GROUP BY i"), (Shapes{date}));
  EXPECT_EQ(b.shapes_of("SELECT IFNULL(dt, dt) + 0 FROM m"), (Shapes{{f::longlong, bin, 10, 0, binflag | num}}));
  run(b.s, "SET character_set_results = latin1");
  EXPECT_EQ(b.shapes_of("SELECT IFNULL(dt, dt) FROM m"), (Shapes{{f::date, 8, 10, 0, 0}}));
}

// ORDER BY over a derived table sorts rows; it makes no temporary table's
// fields of its expressions.
TEST(ExecSessionTold, OrderingADerivedTableKeepsItsTypes) {
  ToldBed b;
  EXPECT_EQ(b.shapes_of("SELECT CONCAT(a, 'x'), a + 0 c FROM (SELECT dt a FROM m) q ORDER BY c"),
            (Shapes{{f::var_string, ai, 44, 31, 0}, {f::longlong, bin, 10, 0, binflag | num}}));
}

// AND and OR do not read their right where the left decides; a constant right
// is read once all the same, and NULL decides nothing.
TEST(ExecSessionTold, AndAndOrStopWhereTheLeftDecides) {
  ToldBed b;
  const Warning divided{"Warning", 1365, "Division by 0"};
  for (const std::string e : {"i = 9 AND 1 / (i - i)", "i > 1 OR 1 / (i - i)", "0 AND 1 / 0", "1 OR 1 / 0"}) {
    SCOPED_TRACE(e);
    run(b.s, "SELECT " + e + " FROM m");
    b.expect_warnings({});
  }
  EXPECT_EQ(rows_of(run(b.s, "SELECT NULL AND 1 / 0, NULL OR 1 / 0")).size(), 1u);
  b.expect_warnings({divided, divided});
}

// The tables the aggregate probes ran over (MySQL 8.4.13, 2026-11-17).
struct GroupBed : TableBed {
  GroupBed() {
    run(s, "CREATE TABLE t (id INT PRIMARY KEY, g VARCHAR(10), i INT, u INT UNSIGNED, b BIGINT, d DECIMAL(6,2), f DOUBLE, s VARCHAR(20), ti TINYINT)");
    run(s,
        "INSERT INTO t VALUES (1,'a',10,1,100,1.50,1.5,'x',1),(2,'a',20,2,200,2.25,2.5,'y',2),(3,'b',NULL,3,NULL,NULL,NULL,NULL,NULL),"
        "(4,'b',5,4,5,0.10,0.1,'z',3),(5,NULL,7,5,7,7.00,7,'w',4)");
    run(s,
        "CREATE TABLE v (id INT PRIMARY KEY, k INT NOT NULL, n INT, d DECIMAL(6,2), f DOUBLE, c CHAR(3), s VARCHAR(5) NOT NULL DEFAULT '', z INT(4) "
        "ZEROFILL, bs VARBINARY(4), tx TEXT)");
    run(s, "INSERT INTO v VALUES (1,1,1,1.00,1,'a','x',1,'p','t'),(2,1,2,2.00,2,'a','y',2,'q','u'),(3,2,3,3.00,3,'b','z',3,'r','v')");
    run(s, "CREATE TABLE w (id INT PRIMARY KEY, a CHAR(2) NOT NULL, b VARCHAR(3), c VARCHAR(3) NOT NULL, e TEXT, i INT, d DECIMAL(4,1) NOT NULL, x DOUBLE)");
    run(s, "INSERT INTO w VALUES (1,'p','q','r','s',1,1.0,1),(2,'p','q','r','s',2,2.0,2)");
  }
  Rows rows(const std::string& sql) { return rows_of(run(s, sql)); }
  Shapes shapes_of(const std::string& sql) { return shapes(run(s, sql)); }
};

// The manual's "Aggregate Function Descriptions": COUNT, SUM, AVG, MIN and
// MAX, with DISTINCT; NULL skipped; over no rows COUNT is 0 and the others
// NULL; a query with an aggregate and no GROUP BY is one group. Types as
// observed: COUNT a BIGINT; SUM of an exact value DECIMAL with 22 more
// digits, AVG with div_precision_increment more digits and decimals; of a
// DOUBLE or a string, DOUBLE (a string read as a number, warning 1292); MIN
// and MAX the argument's own type.
TEST(ExecSessionGroups, Aggregates) {
  GroupBed b;
  auto o = run(b.s, "SELECT COUNT(*), COUNT(i), COUNT(DISTINCT g), SUM(i), SUM(u), SUM(b), SUM(d), SUM(f), SUM(ti) FROM t");
  EXPECT_EQ(rows_of(o), (Rows{{"5", "4", "2", "42", "15", "312", "10.85", "11.1", "10"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::longlong, bin, 21, 0, nn | binflag | num},
                               {f::longlong, bin, 21, 0, nn | binflag | num},
                               {f::longlong, bin, 21, 0, nn | binflag | num},
                               {f::newdecimal, bin, 33, 0, binflag | num},
                               {f::newdecimal, bin, 33, 0, binflag | num},
                               {f::newdecimal, bin, 42, 0, binflag | num},
                               {f::newdecimal, bin, 30, 2, binflag | num},
                               {f::double_, bin, 23, 31, binflag | num},
                               {f::newdecimal, bin, 26, 0, binflag | num}}));
  o = run(b.s, "SELECT AVG(i), AVG(u), AVG(b), AVG(d), AVG(f), AVG(ti) FROM t");
  EXPECT_EQ(rows_of(o), (Rows{{"10.5000", "3.0000", "78.0000", "2.712500", "2.775", "2.5000"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::newdecimal, bin, 16, 4, binflag | num},
                               {f::newdecimal, bin, 16, 4, binflag | num},
                               {f::newdecimal, bin, 25, 4, binflag | num},
                               {f::newdecimal, bin, 12, 6, binflag | num},
                               {f::double_, bin, 23, 31, binflag | num},
                               {f::newdecimal, bin, 9, 4, binflag | num}}));
  o = run(b.s, "SELECT MIN(i), MAX(i), MIN(u), MAX(d), MIN(f), MAX(s), MIN(g), MAX(ti), MIN(b) FROM t");
  EXPECT_EQ(rows_of(o), (Rows{{"5", "20", "1", "7.00", "0.1", "z", "a", "4", "5"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::long_, bin, 11, 0, binflag | num},
                               {f::long_, bin, 11, 0, binflag | num},
                               {f::long_, bin, 10, 0, uns | binflag | num},
                               {f::newdecimal, bin, 8, 2, binflag | num},
                               {f::double_, bin, 22, 31, binflag | num},
                               {f::var_string, ai, 80, 31, 0},
                               {f::var_string, ai, 40, 31, 0},
                               {f::tiny, bin, 4, 0, binflag | num},
                               {f::longlong, bin, 20, 0, binflag | num}}));
  // MIN and MAX of a column: no ZEROFILL, BLOB or key flags, a TEXT's length
  // counted in characters once more.
  o = run(b.s, "SELECT MIN(z), MAX(c), MIN(bs), MIN(tx), MAX(f), MIN(n) FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "b", "p", "t", "3", "1"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::long_, bin, 10, 0, uns | binflag | num},
                               {f::string, ai, 12, 31, 0},
                               {f::var_string, bin, 4, 31, binflag},
                               {f::blob, ai, 1048560, 31, 0},
                               {f::double_, bin, 22, 31, binflag | num},
                               {f::long_, bin, 11, 0, binflag | num}}));
  EXPECT_EQ(b.rows("SELECT COUNT(*), SUM(i), AVG(i), MIN(i), MAX(s) FROM t WHERE id > 100"), (Rows{{"0", "NULL", "NULL", "NULL", "NULL"}}));
  o = run(b.s, "SELECT 1 + COUNT(*), SUM(i) / COUNT(i), SUM(i) * 2 FROM t");
  EXPECT_EQ(rows_of(o), (Rows{{"6", "10.5000", "84"}}));
  EXPECT_EQ(shapes(o),
            (Shapes{{f::longlong, bin, 22, 0, nn | binflag | num}, {f::newdecimal, bin, 38, 4, binflag | num}, {f::newdecimal, bin, 34, 0, binflag | num}}));
  EXPECT_EQ(b.rows("SELECT SUM(DISTINCT i), AVG(DISTINCT u), COUNT(DISTINCT g, s) FROM t"), (Rows{{"42", "3.0000", "3"}}));
  EXPECT_EQ(b.rows("SELECT COUNT(DISTINCT k), COUNT(DISTINCT c) FROM v"), (Rows{{"2", "2"}}));
  o = run(b.s, "SELECT SUM(k > 1), COUNT(n = 2), SUM(-n), AVG(n * 1.5) FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "3", "-6", "3.00000"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::newdecimal, bin, 24, 0, binflag | num},
                               {f::longlong, bin, 21, 0, nn | binflag | num},
                               {f::newdecimal, bin, 33, 0, binflag | num},
                               {f::newdecimal, bin, 18, 5, binflag | num}}));
  o = run(b.s, "SELECT SUM(9223372036854775807), SUM(18446744073709551615) FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"27670116110564327421", "55340232221128654845"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::newdecimal, bin, 42, 0, binflag | num}, {f::newdecimal, bin, 43, 0, binflag | num}}));
  // Strings summed as numbers, a warning for each that is not one, row by
  // row.
  o = run(b.s, "SELECT SUM(c), SUM(s) FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"0", "0"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::double_, bin, 23, 31, binflag | num}, {f::double_, bin, 23, 31, binflag | num}}));
  b.expect_warnings({{"Warning", 1292, "Truncated incorrect DOUBLE value: 'a'"},
                     {"Warning", 1292, "Truncated incorrect DOUBLE value: 'x'"},
                     {"Warning", 1292, "Truncated incorrect DOUBLE value: 'a'"},
                     {"Warning", 1292, "Truncated incorrect DOUBLE value: 'y'"},
                     {"Warning", 1292, "Truncated incorrect DOUBLE value: 'b'"},
                     {"Warning", 1292, "Truncated incorrect DOUBLE value: 'z'"}});
  EXPECT_EQ(b.rows("SELECT SUM('1x') FROM v"), (Rows{{"3"}}));
  EXPECT_EQ(b.s.warnings().size(), 3u);
  // BIT_AND, BIT_OR and BIT_XOR as unsigned BIGINTs; STD and VARIANCE over
  // the population, as DOUBLE.
  o = run(b.s, "SELECT BIT_AND(i), BIT_OR(i), BIT_XOR(i), STD(i), VARIANCE(i) FROM t");
  EXPECT_EQ(rows_of(o), (Rows{{"0", "31", "28", "5.766281297335398", "33.25"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::longlong, bin, 21, 0, nn | uns | binflag | num},
                               {f::longlong, bin, 21, 0, nn | uns | binflag | num},
                               {f::longlong, bin, 21, 0, nn | uns | binflag | num},
                               {f::double_, bin, 23, 31, binflag | num},
                               {f::double_, bin, 23, 31, binflag | num}}));
  // Without a table: one row.
  EXPECT_EQ(b.rows("SELECT COUNT(*)"), (Rows{{"1"}}));
  o = run(b.s, "SELECT SUM(1), MIN(2), AVG(3)");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "2", "3.0000"}}));
  EXPECT_EQ(shapes(o),
            (Shapes{{f::newdecimal, bin, 24, 0, binflag | num}, {f::longlong, bin, 2, 0, binflag | num}, {f::newdecimal, bin, 7, 4, binflag | num}}));
  // HAVING without GROUP BY filters the one group.
  EXPECT_TRUE(b.rows("SELECT COUNT(*) FROM v HAVING COUNT(*) > 5").empty());
  // A column beside an aggregate needs WHERE to fix it, and then is nullable.
  o = run(b.s, "SELECT COUNT(*), k FROM v WHERE k = 1");
  EXPECT_EQ(rows_of(o), (Rows{{"2", "1"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::longlong, bin, 21, 0, nn | binflag | num}, {f::long_, bin, 11, 0, nodef | num}}));
}

// GROUP BY: groups in the order they are first met, NULL a group of its
// own; a column, an alias or a position; HAVING over the groups (an alias,
// a grouped column or an aggregate); ORDER BY and LIMIT after.
TEST(ExecSessionGroups, GroupBy) {
  GroupBed b;
  auto o = run(b.s, "SELECT g, COUNT(*), SUM(i) FROM t GROUP BY g");
  EXPECT_EQ(rows_of(o), (Rows{{"a", "2", "30"}, {"b", "2", "5"}, {"NULL", "1", "7"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 40, 0, group_flag}, {f::longlong, bin, 21, 0, nn | num}, {f::newdecimal, bin, 33, 0, num}}));
  EXPECT_EQ(b.rows("SELECT g, COUNT(*) AS n FROM t GROUP BY g ORDER BY n DESC, g"), (Rows{{"a", "2"}, {"b", "2"}, {"NULL", "1"}}));
  EXPECT_EQ(b.rows("SELECT g, SUM(i) FROM t GROUP BY g HAVING SUM(i) > 10"), (Rows{{"a", "30"}}));
  EXPECT_EQ(b.rows("SELECT g, SUM(i) s FROM t GROUP BY g HAVING s > 10"), (Rows{{"a", "30"}}));
  EXPECT_EQ(b.rows("SELECT COUNT(*) FROM t GROUP BY g"), (Rows{{"2"}, {"2"}, {"1"}}));
  EXPECT_EQ(b.rows("SELECT g FROM t GROUP BY 1"), (Rows{{"a"}, {"b"}, {"NULL"}}));
  EXPECT_EQ(b.rows("SELECT g AS k, COUNT(*) FROM t GROUP BY k"), (Rows{{"a", "2"}, {"b", "2"}, {"NULL", "1"}}));
  EXPECT_EQ(b.rows("SELECT SUM(id) FROM t GROUP BY g ORDER BY g"), (Rows{{"5"}, {"3"}, {"7"}}));
  EXPECT_EQ(b.rows("SELECT k FROM v GROUP BY k HAVING COUNT(*) > 1"), (Rows{{"1"}}));
  EXPECT_EQ(b.rows("SELECT k AS x FROM v GROUP BY k HAVING x > 1"), (Rows{{"2"}}));
  EXPECT_EQ(b.rows("SELECT k FROM v GROUP BY k HAVING k > 1"), (Rows{{"2"}}));
  EXPECT_EQ(b.rows("SELECT COUNT(*) AS cnt FROM v GROUP BY k HAVING cnt > 1"), (Rows{{"2"}}));
  EXPECT_EQ(b.rows("SELECT k FROM v GROUP BY k ORDER BY SUM(n) DESC"), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(b.rows("SELECT COUNT(*) FROM v GROUP BY k HAVING SUM(n) > 0 ORDER BY k DESC LIMIT 1"), (Rows{{"1"}}));
  EXPECT_EQ(b.rows("SELECT k, COUNT(*) FROM v GROUP BY k ORDER BY COUNT(*) DESC, k LIMIT 1 OFFSET 1"), (Rows{{"2", "1"}}));
  EXPECT_EQ(b.rows("SELECT k + 1 FROM v GROUP BY k + 1"), (Rows{{"2"}, {"3"}}));
  EXPECT_EQ(b.rows("SELECT k * 2 FROM v GROUP BY k"), (Rows{{"2"}, {"4"}}));
  EXPECT_EQ(b.rows("SELECT 1 FROM v GROUP BY k"), (Rows{{"1"}, {"1"}}));
  EXPECT_EQ(b.rows("SELECT k FROM v GROUP BY K"), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(b.rows("SELECT v.k FROM v GROUP BY k"), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(b.rows("SELECT k FROM v GROUP BY v.k"), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(b.rows("SELECT MAX(n), MIN(n) FROM v GROUP BY k ORDER BY MAX(n)"), (Rows{{"2", "1"}, {"3", "3"}}));
  EXPECT_TRUE(b.rows("SELECT MIN(c), MAX(c) FROM v WHERE id > 99 GROUP BY k").empty());
  // A column fixed by the group: the primary key, or WHERE.
  EXPECT_EQ(b.rows("SELECT k, c FROM v GROUP BY id"), (Rows{{"1", "a"}, {"1", "a"}, {"2", "b"}}));
  EXPECT_EQ(b.rows("SELECT n, COUNT(*) FROM v WHERE n = 2 GROUP BY k"), (Rows{{"2", "1"}}));
  // SELECT DISTINCT: each row once, through a temporary table as GROUP BY
  // is, unless the list holds a whole key.
  EXPECT_EQ(b.rows("SELECT DISTINCT k FROM v"), (Rows{{"1"}, {"2"}}));
  o = run(b.s, "SELECT DISTINCT c, k FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"a", "1"}, {"b", "2"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::string, ai, 12, 0, group_flag}, {f::long_, bin, 11, 0, nn | nodef | num}}));
  EXPECT_EQ(b.rows("SELECT DISTINCT c FROM v ORDER BY c DESC"), (Rows{{"b"}, {"a"}}));
  o = run(b.s, "SELECT DISTINCT k + 1 FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"2"}, {"3"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::longlong, bin, 12, 0, nn | num}}));
  o = run(b.s, "SELECT DISTINCT * FROM w");
  EXPECT_EQ(rows_of(o).size(), 2u);
  EXPECT_EQ(shapes(o)[2], (Shape{f::var_string, ai, 12, 0, 0}));
}

// What a grouped result's columns report: MySQL groups through a temporary
// table, so a bare column, a bare COUNT, SUM, MIN or MAX, or an expression
// over columns is reported as that table's field (a number without BINARY,
// a string with 0 decimals, MIN and MAX of a column as the column less NOT
// NULL and its keys, a nullable GROUP BY column with GROUP_FLAG), while a
// constant, AVG and an expression over aggregates keep their own. A group
// WHERE fixes, or a DISTINCT aggregate, needs no such table.
TEST(ExecSessionGroups, GroupedColumns) {
  GroupBed b;
  auto o = run(b.s, "SELECT k, n, d, f, c, s, z, bs, id FROM v GROUP BY id");
  EXPECT_EQ(shapes(o), (Shapes{{f::long_, bin, 11, 0, nn | nodef | num},
                               {f::long_, bin, 11, 0, num},
                               {f::newdecimal, bin, 8, 2, num},
                               {f::double_, bin, 22, 31, num},
                               {f::string, ai, 12, 0, 0},
                               {f::var_string, ai, 20, 0, nn},
                               {f::long_, bin, 4, 0, uns | zf | num},
                               {f::var_string, bin, 4, 0, binflag},
                               {f::long_, bin, 11, 0, nn | pri | nodef | num | part}}));
  EXPECT_EQ(rows_of(o).front(), (std::vector<std::string>{"1", "1", "1.00", "1", "a", "x", "0001", "p", "1"}));
  o = run(b.s, "SELECT k, k + 1, 'lit', 5, 2.5, NULL, COUNT(*), SUM(n), MIN(c), MAX(s), MIN(z), MAX(bs), AVG(d) FROM v GROUP BY k");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "2", "lit", "5", "2.5", "NULL", "2", "3", "a", "y", "0001", "q", "1.500000"},
                              {"2", "3", "lit", "5", "2.5", "NULL", "1", "3", "b", "z", "0003", "r", "3.000000"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::long_, bin, 11, 0, nn | nodef | num},
                               {f::longlong, bin, 12, 0, nn | num},
                               {f::var_string, ai, 12, 31, nn},
                               {f::longlong, bin, 2, 0, nn | binflag | num},
                               {f::newdecimal, bin, 4, 1, nn | binflag | num},
                               {f::null, bin, 0, 0, binflag | num},
                               {f::longlong, bin, 21, 0, nn | num},
                               {f::newdecimal, bin, 33, 0, num},
                               {f::string, ai, 12, 0, 0},
                               {f::var_string, ai, 20, 0, 0},
                               {f::long_, bin, 4, 0, uns | zf | num},
                               {f::var_string, bin, 4, 0, binflag},
                               {f::newdecimal, bin, 12, 6, binflag | num}}));
  EXPECT_EQ(b.shapes_of("SELECT k AS kk, MIN(tx), COUNT(n) FROM v GROUP BY kk"),
            (Shapes{{f::long_, bin, 11, 0, nn | nodef | num}, {f::blob, ai, 262140, 0, blob}, {f::longlong, bin, 21, 0, nn | num}}));
  EXPECT_EQ(b.shapes_of("SELECT a, b, c FROM w GROUP BY a, b, c"),
            (Shapes{{f::string, ai, 8, 0, nn | nodef}, {f::var_string, ai, 12, 0, group_flag}, {f::var_string, ai, 12, 0, nn | nodef}}));
  EXPECT_EQ(b.shapes_of("SELECT e FROM w GROUP BY e"), (Shapes{{f::blob, ai, 262140, 0, blob | group_flag}}));
  EXPECT_EQ(b.shapes_of("SELECT b AS bb, a FROM w GROUP BY bb, a"), (Shapes{{f::var_string, ai, 12, 0, group_flag}, {f::string, ai, 8, 0, nn | nodef}}));
  EXPECT_EQ(b.shapes_of("SELECT MIN(id), MAX(a), MIN(c), MIN(e), MIN(i + 1), MAX(d), MIN(x) FROM w GROUP BY b"),
            (Shapes{{f::long_, bin, 11, 0, nodef | num},
                    {f::string, ai, 8, 0, nodef},
                    {f::var_string, ai, 12, 0, nodef},
                    {f::blob, ai, 262140, 0, blob},
                    {f::longlong, bin, 12, 0, num},
                    {f::newdecimal, bin, 6, 1, nodef | num},
                    {f::double_, bin, 22, 31, num}}));
  o = run(b.s, "SELECT COUNT(*) + 0.5, -COUNT(*), COUNT(*) * k FROM v GROUP BY k");
  EXPECT_EQ(rows_of(o), (Rows{{"2.5", "-2", "2"}, {"1.5", "-1", "2"}}));
  EXPECT_EQ(
      shapes(o),
      (Shapes{{f::newdecimal, bin, 24, 1, nn | binflag | num}, {f::longlong, bin, 21, 0, nn | binflag | num}, {f::longlong, bin, 31, 0, nn | binflag | num}}));
  EXPECT_EQ(b.shapes_of("SELECT 1 + 1, a, 'x' FROM w GROUP BY a"),
            (Shapes{{f::longlong, bin, 3, 0, nn | binflag | num}, {f::string, ai, 8, 0, nn | nodef}, {f::var_string, ai, 4, 31, nn}}));
  o = run(b.s, "SELECT MIN(1), MAX('s'), SUM(2), COUNT(3) FROM w GROUP BY a");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "s", "4", "2"}}));
  EXPECT_EQ(shapes(o),
            (Shapes{{f::longlong, bin, 2, 0, num}, {f::var_string, ai, 4, 0, 0}, {f::newdecimal, bin, 24, 0, num}, {f::longlong, bin, 21, 0, nn | num}}));
  // No temporary table: a group WHERE fixes, or a DISTINCT aggregate.
  EXPECT_EQ(b.shapes_of("SELECT a, COUNT(*) FROM w WHERE a = 'p' GROUP BY a"),
            (Shapes{{f::string, ai, 8, 0, nn | nodef}, {f::longlong, bin, 21, 0, nn | binflag | num}}));
  EXPECT_EQ(b.shapes_of("SELECT b, COUNT(*) FROM w WHERE b = 'q' GROUP BY b"),
            (Shapes{{f::var_string, ai, 12, 0, 0}, {f::longlong, bin, 21, 0, nn | binflag | num}}));
  EXPECT_EQ(b.shapes_of("SELECT a, COUNT(*) FROM w WHERE a = 'p' AND id > 0 GROUP BY a, b"),
            (Shapes{{f::string, ai, 8, 0, nn | nodef}, {f::longlong, bin, 21, 0, nn | num}}));
  o = run(b.s, "SELECT a, b, i + 1, COUNT(DISTINCT i), SUM(i), MIN(i), MAX(b) FROM w GROUP BY a, b, i + 1");
  EXPECT_EQ(rows_of(o), (Rows{{"p", "q", "2", "1", "1", "1", "q"}, {"p", "q", "3", "1", "2", "2", "q"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::string, ai, 8, 0, nn | nodef},
                               {f::var_string, ai, 12, 0, 0},
                               {f::longlong, bin, 12, 0, binflag | num},
                               {f::longlong, bin, 21, 0, nn | binflag | num},
                               {f::newdecimal, bin, 33, 0, binflag | num},
                               {f::long_, bin, 11, 0, binflag | num},
                               {f::var_string, ai, 12, 31, 0}}));
}

// Groups read off an index, or sorted for a DISTINCT aggregate, need no
// temporary table (COUNT(*) keeps BINARY), but only when ORDER BY can use
// the same order (observed on MySQL 8.4).
TEST(ExecSessionGroups, GroupedInAnIndexsOrder) {
  GroupBed b;
  run(b.s, "CREATE TABLE ix (id INT PRIMARY KEY, c INT, d INT, e INT, f INT, KEY (c, d))");
  run(b.s, "INSERT INTO ix VALUES (1,1,1,1,1),(2,1,2,1,2),(3,2,2,2,1),(4,3,1,2,1)");
  run(b.s, "CREATE TABLE iy (id INT PRIMARY KEY, c INT, d INT, KEY (c, d DESC))");
  run(b.s, "INSERT INTO iy VALUES (1,1,1),(2,1,2),(3,2,2)");
  run(b.s, "CREATE TABLE iz (id INT PRIMARY KEY, a_id INT, v INT, KEY (a_id))");
  run(b.s, "INSERT INTO iz VALUES (1,1,5),(2,1,6),(3,2,7),(4,3,8),(5,4,9)");
  const auto direct = [&](const std::string& count, const std::string& rest) {
    const auto shape = b.shapes_of("SELECT COUNT(" + count + ") FROM " + rest).front();
    return shape == Shape{f::longlong, bin, 21, 0, nn | binflag | num};
  };
  for (const char* rest : {"ix GROUP BY c",
                           "ix GROUP BY c ORDER BY NULL",
                           "ix GROUP BY c ORDER BY 5+1",
                           "ix GROUP BY c ORDER BY NULL, c",
                           "ix GROUP BY c ORDER BY c DESC",
                           "ix GROUP BY c, d",
                           "ix GROUP BY c, d ORDER BY c",
                           "ix GROUP BY c, d ORDER BY c DESC, d DESC",
                           "ix GROUP BY c, d, c ORDER BY c, c DESC, d",
                           "ix GROUP BY c, d, id ORDER BY c, d, id",
                           "ix WHERE c = 1 GROUP BY d",
                           "ix WHERE c = 1 GROUP BY d, c ORDER BY d DESC",
                           "ix WHERE c = 1 GROUP BY c, d ORDER BY c, d DESC",
                           "ix WHERE d = 1 GROUP BY c ORDER BY d",
                           "ix WHERE c = 1 GROUP BY c ORDER BY MAX(d)",
                           "iy GROUP BY c, d ORDER BY c, d DESC",
                           "iy GROUP BY c, d ORDER BY c DESC, d",
                           "ix LEFT JOIN iz ON iz.a_id = ix.id GROUP BY ix.c",
                           "ix LEFT JOIN iz ON iz.a_id = ix.id GROUP BY ix.c ORDER BY ix.c DESC",
                           "ix LEFT JOIN iz ON iz.a_id = ix.id WHERE ix.c = 1 GROUP BY ix.d"})
    EXPECT_TRUE(direct("*", rest)) << rest;
  for (const char* rest :
       {"ix GROUP BY c ORDER BY COUNT(*)", "ix GROUP BY c ORDER BY 1", "ix GROUP BY c ORDER BY c DESC, MAX(d)", "ix GROUP BY c ORDER BY c + 0",
        "ix GROUP BY c ORDER BY COUNT(*) LIMIT 1", "ix GROUP BY c, d ORDER BY d", "ix GROUP BY c, d ORDER BY d, c", "ix GROUP BY c, d ORDER BY c, d DESC",
        "ix GROUP BY d, c", "ix GROUP BY d, c ORDER BY c, d", "ix GROUP BY id, c", "ix GROUP BY id ORDER BY id, c", "ix GROUP BY c, id",
        "iy GROUP BY c, d ORDER BY c, d", "ix LEFT JOIN iz ON iz.a_id = ix.id GROUP BY ix.c ORDER BY MAX(iz.v)",
        "ix LEFT JOIN iz ON iz.a_id = ix.id GROUP BY ix.id ORDER BY COUNT(*)", "ix LEFT JOIN iz ON iz.a_id = ix.id GROUP BY ix.c, ix.d ORDER BY ix.d"})
    EXPECT_FALSE(direct("*", rest)) << rest;
  for (const char* rest :
       {"ix GROUP BY e ORDER BY e DESC", "ix GROUP BY e, f ORDER BY e", "ix GROUP BY e, f ORDER BY e, f DESC", "ix GROUP BY e, f ORDER BY NULL",
        "ix GROUP BY d, c", "ix GROUP BY e + 1 ORDER BY e + 1", "ix WHERE f = 1 GROUP BY e, f ORDER BY f, e"})
    EXPECT_TRUE(direct("DISTINCT d", rest)) << rest;
  for (const char* rest : {"ix GROUP BY e ORDER BY MAX(d)", "ix GROUP BY e ORDER BY 1 LIMIT 1", "ix GROUP BY e, f ORDER BY f", "ix GROUP BY e, f ORDER BY f, e",
                           "ix GROUP BY c, d ORDER BY d", "ix GROUP BY c ORDER BY COUNT(*)"})
    EXPECT_FALSE(direct("DISTINCT d", rest)) << rest;

  // Through a temporary table a column loses its keys, and one that table
  // groups by has GROUP_FLAG; not where it only sorts or sifts the groups.
  run(b.s, "CREATE TABLE iv (id INT PRIMARY KEY, s VARCHAR(5), x VARCHAR(5), d INT, KEY (s))");
  run(b.s, "INSERT INTO iv VALUES (1,'a','p',1),(2,'a','q',2),(3,'b','p',2),(4,'c','q',1)");
  const auto text = [&](const std::string& sql, uint16_t flags) { EXPECT_EQ(b.shapes_of(sql).front(), (Shape{f::var_string, ai, 20, 0, flags})) << sql; };
  const uint16_t keyed = c::multiple_key | part;
  text("SELECT s, COUNT(*) FROM iv GROUP BY s ORDER BY s", keyed);
  text("SELECT s, COUNT(*) FROM iv GROUP BY s ORDER BY COUNT(*)", 0);
  text("SELECT s, x, COUNT(*) FROM iv GROUP BY s, x", group_flag);
  text("SELECT x, COUNT(*) FROM iv GROUP BY x ORDER BY COUNT(*)", group_flag);
  text("SELECT x, COUNT(DISTINCT d) FROM iv GROUP BY x ORDER BY COUNT(*)", 0);
  text("SELECT DISTINCT s, COUNT(*) FROM iv GROUP BY s", keyed);
  text("SELECT DISTINCT s, id, COUNT(*) FROM iv GROUP BY s, id", keyed);
  text("SELECT DISTINCT s, COUNT(*) FROM iv GROUP BY s, id", group_flag);
  text("SELECT DISTINCT s, COUNT(*) FROM iv GROUP BY s ORDER BY COUNT(*)", 0);
  text("SELECT DISTINCT x, COUNT(DISTINCT s) FROM iv GROUP BY x, d", 0);
  text("SELECT DISTINCT s, COUNT(*) FROM iv WHERE x = 'p' GROUP BY s, x", group_flag);
}

// The refusals: ONLY_FULL_GROUP_BY (1055, 1140), an aggregate where none
// may be (1111, 1056), a name or position not there (1054); without
// ONLY_FULL_GROUP_BY a column not grouped takes its group's first row.
TEST(ExecSessionGroups, Refusals) {
  GroupBed b;
  const std::string incompatible = "; this is incompatible with sql_mode=only_full_group_by";
  b.expect_refused("SELECT g, i FROM t GROUP BY g", 1055, "42000",
                   "Expression #2 of SELECT list is not in GROUP BY clause and contains nonaggregated column 'pt.t.i' which is not functionally dependent on "
                   "columns in GROUP BY clause" +
                       incompatible);
  b.expect_refused("SELECT k FROM v GROUP BY k ORDER BY n", 1055, "42000",
                   "Expression #1 of ORDER BY clause is not in GROUP BY clause and contains nonaggregated column 'pt.v.n' which is not functionally dependent "
                   "on columns in GROUP BY clause" +
                       incompatible);
  b.expect_refused("SELECT id, COUNT(*) FROM t", 1140, "42000",
                   "In aggregated query without GROUP BY, expression #1 of SELECT list contains nonaggregated column 'pt.t.id'" + incompatible);
  b.expect_refused("SELECT COUNT(*) FROM t WHERE COUNT(*) > 1", 1111, "HY000", "Invalid use of group function");
  b.expect_refused("SELECT COUNT(COUNT(*)) FROM v", 1111, "HY000", "Invalid use of group function");
  b.expect_refused("SELECT MAX(n) FROM v GROUP BY MAX(n)", 1056, "42000", "Can't group on 'MAX(n)'");
  b.expect_refused("SELECT k FROM v GROUP BY k HAVING n > 1", 1054, "42S22", "Unknown column 'n' in 'having clause'");
  b.expect_refused("SELECT SUM(n) FROM v GROUP BY 2", 1054, "42S22", "Unknown column '2' in 'group statement'");
  b.expect_refused("SELECT k FROM v GROUP BY nope", 1054, "42S22", "Unknown column 'nope' in 'group statement'");
  b.expect_refused("SELECT k FROM v GROUP BY k WITH ROLLUP", 1235, "42000", "This version of Kvasir doesn't yet support 'WITH ROLLUP'");
  b.expect_refused("SELECT GROUP_CONCAT(c) FROM v", 1235, "42000", "This version of Kvasir doesn't yet support 'GROUP_CONCAT'");
  // What joins do not yet carry out.
  b.expect_refused("SELECT * FROM v JOIN information_schema.tables ON 1", 1235, "42000",
                   "This version of Kvasir doesn't yet support 'joins over information_schema'");
  run(b.s, "SET SESSION sql_mode = ''");
  EXPECT_EQ(b.rows("SELECT k, n FROM v GROUP BY k ORDER BY k"), (Rows{{"1", "1"}, {"2", "3"}}));
  auto o = run(b.s, "SELECT id, COUNT(*) FROM v");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "3"}}));
  EXPECT_EQ(shapes(o).front(), (Shape{f::long_, bin, 11, 0, pri | nodef | num | part}));
  b.expect_refused("SELECT k FROM v GROUP BY k HAVING n > 1", 1054, "42S22", "Unknown column 'n' in 'having clause'");
  b.expect_refused("SELECT MAX(n) FROM v WHERE MAX(n) > 1", 1111, "HY000", "Invalid use of group function");
}

// The flow control functions over a table's columns, observed on MySQL
// 8.4.13, 2026-11-17: a column counts as an expression over it would (a
// TEXT's length once more in characters); integers keep the widest column
// type, one wider where signed meets unsigned; a string result is a CHAR
// only when every string is, a BLOB when any is.
// Inner joins as observed on MySQL 8.4.13 (2026-11-23): JOIN with ON, a
// comma list with WHERE, CROSS JOIN and STRAIGHT_JOIN all give the same rows;
// `*` is each table's columns in written order, `t.*` one table's; a name
// two tables hold is ambiguous (1052, the clause unquoted); an ON sees only
// its own join's tables (1054 'on clause'); a table or alias twice is 1066.
// Each column keeps its own table's metadata. On the fixed plan (the
// maintainer's ruling of 2026-11-23) the first table written is read first:
// a join sorted by another table's columns, or DISTINCT, goes through a
// temporary table, dropping key flags.
TEST(ExecSessionJoins, InnerJoins) {
  TableBed b;
  run(b.s, "CREATE TABLE a (id INT PRIMARY KEY, x VARCHAR(10) NOT NULL, n INT)");
  run(b.s, "CREATE TABLE b (id INT PRIMARY KEY, a_id INT NOT NULL, y VARCHAR(5))");
  run(b.s, "INSERT INTO a VALUES (1,'one',10),(2,'two',NULL),(3,'three',30)");
  run(b.s, "INSERT INTO b VALUES (10,1,'p'),(11,1,'q'),(12,3,NULL),(13,9,'z')");
  const Rows joined{{"1", "one", "10", "10", "1", "p"}, {"1", "one", "10", "11", "1", "q"}, {"3", "three", "30", "12", "3", "NULL"}};
  for (const auto* sql : {"SELECT * FROM a JOIN b ON a.id = b.a_id ORDER BY b.id", "SELECT * FROM a, b WHERE a.id = b.a_id ORDER BY b.id",
                          "SELECT * FROM a INNER JOIN b ON a.id = b.a_id ORDER BY b.id", "SELECT * FROM a CROSS JOIN b WHERE a.id = b.a_id ORDER BY b.id",
                          "SELECT * FROM a STRAIGHT_JOIN b ON a.id = b.a_id ORDER BY b.id", "SELECT * FROM (a, b) WHERE a.id = b.a_id ORDER BY b.id",
                          "SELECT * FROM a JOIN b ON a.id = b.a_id AND b.id > 0 ORDER BY 4"}) {
    SCOPED_TRACE(sql);
    EXPECT_EQ(rows_of(run(b.s, sql)), joined);
  }
  // Unsorted, each column as its table reports it.
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM a JOIN b ON a.id = b.a_id")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part},
                                                                                             {f::var_string, ai, 40, 0, nn | nodef},
                                                                                             {f::long_, bin, 11, 0, num},
                                                                                             {f::long_, bin, 11, 0, nn | pri | nodef | num | part},
                                                                                             {f::long_, bin, 11, 0, nn | nodef | num},
                                                                                             {f::var_string, ai, 20, 0, 0}}));
  // Sorted by the first table's columns, read in order; by another's, or
  // DISTINCT, through a temporary table: key flags gone, expressions fields.
  EXPECT_EQ(shapes(run(b.s, "SELECT b.id, a.n + 1 FROM b JOIN a ON a.id = b.a_id ORDER BY b.id")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part}, {f::longlong, bin, 12, 0, c::binary | num}}));
  EXPECT_EQ(shapes(run(b.s, "SELECT a.id, x, a.n + 1 FROM a, b ORDER BY 1, b.id")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | nodef | num}, {f::var_string, ai, 40, 0, nn | nodef}, {f::longlong, bin, 12, 0, num}}));
  EXPECT_EQ(shapes(run(b.s, "SELECT DISTINCT b.id FROM b JOIN a ON a.id = b.a_id")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | nodef | num}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT p.x, q.x FROM a p JOIN a q ON q.id = p.id + 1 ORDER BY p.id")), (Rows{{"one", "two"}, {"two", "three"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b.*, a.x FROM a JOIN b ON a.id = b.a_id WHERE b.y = 'q'")), (Rows{{"11", "1", "q", "one"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT pt.a.id, a.x FROM pt.a JOIN b ON pt.a.id = b.a_id WHERE b.id = 12")), (Rows{{"3", "three"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, b.id, c.n FROM a JOIN b ON a.id = b.a_id JOIN a AS c ON c.n = a.n ORDER BY b.id")),
            (Rows{{"1", "10", "10"}, {"1", "11", "10"}, {"3", "12", "30"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id FROM a JOIN (b JOIN a AS c ON c.id = b.a_id) ON a.id = b.a_id ORDER BY b.id")), (Rows{{"1"}, {"1"}, {"3"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT DISTINCT a.x FROM a JOIN b ON a.id = b.a_id ORDER BY a.x")), (Rows{{"one"}, {"three"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, b.id FROM a JOIN b ON a.id = b.a_id ORDER BY b.id DESC LIMIT 1, 1")), (Rows{{"1", "11"}}));

  b.expect_refused("SELECT id FROM a JOIN b ON a.id = b.a_id", 1052, "23000", "Column 'id' in field list is ambiguous");
  b.expect_refused("SELECT 1 FROM a JOIN b ON 1 WHERE id = 1", 1052, "23000", "Column 'id' in where clause is ambiguous");
  b.expect_refused("SELECT 1 FROM a JOIN b ON id = 1", 1052, "23000", "Column 'id' in on clause is ambiguous");
  b.expect_refused("SELECT x FROM a JOIN b ON a.id = b.a_id ORDER BY id", 1052, "23000", "Column 'id' in order clause is ambiguous");
  b.expect_refused("SELECT x FROM a JOIN b ON a.id = b.a_id WHERE zz = 1", 1054, "42S22", "Unknown column 'zz' in 'where clause'");
  b.expect_refused("SELECT 1 FROM a, b JOIN a AS c ON a.id = c.id", 1054, "42S22", "Unknown column 'a.id' in 'on clause'");
  b.expect_refused("SELECT 1 FROM a JOIN b ON b.a_id = c.id JOIN a c ON 1", 1054, "42S22", "Unknown column 'c.id' in 'on clause'");
  b.expect_refused("SELECT a.id FROM a AS t", 1054, "42S22", "Unknown column 'a.id' in 'field list'");
  b.expect_refused("SELECT 1 FROM a JOIN a", 1066, "42000", "Not unique table/alias: 'a'");
  b.expect_refused("SELECT 1 FROM a AS a JOIN b AS a ON 1", 1066, "42000", "Not unique table/alias: 'a'");
  b.expect_refused("SELECT zz.* FROM a JOIN b ON 1", 1051, "42S02", "Unknown table 'zz'");
  b.expect_refused("SELECT 1 FROM a JOIN nope ON 1", 1146, "42S02", "Table 'pt.nope' doesn't exist");
}

// Locking reads over joins (the manual, "Locking Reads"; errors observed on
// MySQL 8.4.13): each table under a clause, all of them without OF, has the
// rows the joined rows WHERE kept locked, and its key range; OF names a
// table by its alias (3568 else), one clause each (3569, in backquotes when
// OF named it). SERIALIZABLE reads a join in a transaction as FOR SHARE,
// grouped or not.
TEST(ExecSessionJoins, LockingReads) {
  TableBed b;
  run(b.s, "CREATE TABLE a (id INT PRIMARY KEY, x VARCHAR(10) NOT NULL)");
  run(b.s, "CREATE TABLE b (id INT PRIMARY KEY, a_id INT NOT NULL)");
  run(b.s, "INSERT INTO a VALUES (1,'one'),(2,'two'),(3,'three')");
  run(b.s, "INSERT INTO b VALUES (10,1),(11,1),(12,3)");
  auto other = b.other();

  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, b.id FROM a JOIN b ON a.id = b.a_id WHERE b.id = 10 FOR UPDATE")), (Rows{{"1", "10"}}));
  EXPECT_THROW(run(other, "UPDATE a SET x = 'uno' WHERE id = 1"), LockWaitNeeded);
  EXPECT_THROW(run(other, "UPDATE b SET a_id = 2 WHERE id = 10"), LockWaitNeeded);
  run(other, "UPDATE a SET x = 'dos' WHERE id = 2");
  run(other, "UPDATE b SET a_id = 3 WHERE id = 11");
  run(b.s, "COMMIT");

  // OF one table: only its rows.
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT t.x FROM a AS t JOIN b ON t.id = b.a_id WHERE b.id = 12 FOR SHARE OF t")), (Rows{{"three"}}));
  EXPECT_THROW(run(other, "UPDATE a SET x = 'tres' WHERE id = 3"), LockWaitNeeded);
  run(other, "UPDATE b SET a_id = 3 WHERE id = 12");
  run(b.s, "COMMIT");

  // NOWAIT and SKIP LOCKED against a row another transaction holds.
  run(other, "BEGIN");
  run(other, "UPDATE b SET a_id = 1 WHERE id = 10");
  b.expect_refused("SELECT a.id FROM a JOIN b ON a.id = b.a_id FOR UPDATE NOWAIT", 3572, "HY000",
                   "Statement aborted because lock(s) could not be acquired immediately and NOWAIT is set.");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT b.id FROM a JOIN b ON a.id = b.a_id ORDER BY b.id FOR UPDATE OF b SKIP LOCKED")), (Rows{{"11"}, {"12"}}));
  // Without either, the statement waits, holding nothing meanwhile.
  EXPECT_THROW(run(b.s, "SELECT a.id FROM a JOIN b ON a.id = b.a_id WHERE b.id = 10 FOR SHARE OF b"), LockWaitNeeded);
  EXPECT_THROW(run(b.s, "SELECT a.id, COUNT(*) FROM a JOIN b ON a.id = b.a_id GROUP BY a.id FOR UPDATE"), LockWaitNeeded);
  run(b.s, "ROLLBACK");
  run(other, "ROLLBACK");

  b.expect_refused("SELECT 1 FROM a JOIN b ON 1 FOR UPDATE OF zz", 3568, "HY000", "Unresolved table name `zz` in locking clause.");
  b.expect_refused("SELECT 1 FROM a JOIN b ON 1 FOR UPDATE OF a FOR SHARE OF a", 3569, "HY000", "Table `a` appears in multiple locking clauses.");
  b.expect_refused("SELECT 1 FROM a AS t JOIN b ON 1 FOR UPDATE OF a", 3568, "HY000", "Unresolved table name `a` in locking clause.");
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM a JOIN b ON a.id = b.a_id FOR UPDATE OF a FOR SHARE OF b")), (Rows{{"3"}}));

  // SERIALIZABLE: a plain read of a join in a transaction shares its rows'
  // locks; grouped too.
  run(b.s, "SET transaction_isolation = 'SERIALIZABLE'");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id FROM a JOIN b ON a.id = b.a_id WHERE b.id = 12")), (Rows{{"3"}}));
  run(other, "UPDATE a SET x = 'tres' WHERE id = 3");
  run(b.s, "BEGIN");
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, COUNT(*) FROM a JOIN b ON a.id = b.a_id WHERE a.id = 3 GROUP BY a.id")), (Rows{{"3", "2"}}));
  EXPECT_THROW(run(other, "UPDATE a SET x = 'three' WHERE id = 3"), LockWaitNeeded);
  run(other, "UPDATE a SET x = 'one' WHERE id = 1");
  run(b.s, "COMMIT");
  run(b.s, "SET transaction_isolation = 'REPEATABLE-READ'");
}

// Outer joins, USING and NATURAL, as observed on MySQL 8.4.13 (2026-11-23):
// a LEFT JOIN keeps each left row nothing on the right matched, the right
// side NULL; RIGHT JOIN the reverse; the inner side's columns lose NOT NULL
// and keep their key flags. USING's columns come once, first, from the left
// table (a RIGHT JOIN's right), then each side's others; a bare USING name
// is that column, a qualified one the table's own. NATURAL is USING every
// shared column; with none it is a cross join. A sorted join keeps key
// flags only when each later table is found through an index.
TEST(ExecSessionJoins, OuterJoinsAndUsing) {
  TableBed b;
  run(b.s, "CREATE TABLE a (id INT PRIMARY KEY, x VARCHAR(10) NOT NULL, n INT)");
  run(b.s, "CREATE TABLE b (id INT PRIMARY KEY, a_id INT NOT NULL, y VARCHAR(5))");
  run(b.s, "CREATE TABLE c (k INT, m INT)");
  run(b.s, "INSERT INTO a VALUES (1,'one',10),(2,'two',NULL),(3,'three',30)");
  run(b.s, "INSERT INTO b VALUES (10,1,'p'),(11,1,'q'),(12,3,NULL),(13,9,'z')");
  run(b.s, "INSERT INTO c VALUES (1, 2)");

  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, b.id FROM a LEFT JOIN b ON a.id = b.a_id ORDER BY a.id, b.id")),
            (Rows{{"1", "10"}, {"1", "11"}, {"2", "NULL"}, {"3", "12"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, b.id FROM a RIGHT JOIN b ON a.id = b.a_id ORDER BY b.id")),
            (Rows{{"1", "10"}, {"1", "11"}, {"3", "12"}, {"NULL", "13"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.x, b.y FROM a LEFT JOIN b ON a.id = b.a_id AND b.y = 'q' ORDER BY a.id")),
            (Rows{{"one", "q"}, {"two", "NULL"}, {"three", "NULL"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.x FROM a LEFT JOIN b ON a.id = b.a_id WHERE b.id IS NULL")), (Rows{{"two"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, b.id, c.m FROM a LEFT JOIN b ON a.id = b.a_id LEFT JOIN c ON c.k = b.a_id ORDER BY a.id, b.id")),
            (Rows{{"1", "10", "2"}, {"1", "11", "2"}, {"2", "NULL", "NULL"}, {"3", "12", "NULL"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.x, COALESCE(b.y, '-') FROM a LEFT JOIN b ON a.id = b.a_id AND b.y = 'q' ORDER BY a.id")),
            (Rows{{"one", "q"}, {"two", "-"}, {"three", "-"}}));
  // Unsorted: the inner side's columns and expressions lose NOT NULL only.
  EXPECT_EQ(shapes(run(b.s, "SELECT a.id, b.id, a.id + 1, b.id + 1 FROM a LEFT JOIN b ON a.id = b.a_id")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part},
                                {f::long_, bin, 11, 0, pri | nodef | num | part},
                                {f::longlong, bin, 12, 0, nn | c::binary | num},
                                {f::longlong, bin, 12, 0, c::binary | num}}));
  // Sorted with b read whole (b.a_id is no key's): a temporary table.
  EXPECT_EQ(shapes(run(b.s, "SELECT a.id, b.id FROM a LEFT JOIN b ON a.id = b.a_id ORDER BY a.x")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | nodef | num}, {f::long_, bin, 11, 0, nodef | num}}));

  // USING: the merged column first, then the left's, then the right's.
  const auto star = [&](const std::string& sql) {
    std::vector<std::string> names;
    const auto outcome = run(b.s, sql);
    for (const auto& col : outcome.result.value().columns) names.push_back(col.name);
    return names;
  };
  EXPECT_EQ(star("SELECT * FROM a LEFT JOIN b USING (id)"), (std::vector<std::string>{"id", "x", "n", "a_id", "y"}));
  EXPECT_EQ(star("SELECT * FROM a RIGHT JOIN b USING (id)"), (std::vector<std::string>{"id", "a_id", "y", "x", "n"}));
  EXPECT_EQ(star("SELECT * FROM a JOIN b USING (id) JOIN a AS d USING (id)"), (std::vector<std::string>{"id", "x", "n", "a_id", "y", "x", "n"}));
  EXPECT_EQ(star("SELECT * FROM a NATURAL JOIN c"), (std::vector<std::string>{"id", "x", "n", "k", "m"}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM a LEFT JOIN b USING (id) ORDER BY id")),
            (Rows{{"1", "one", "10", "NULL", "NULL"}, {"2", "two", "NULL", "NULL", "NULL"}, {"3", "three", "30", "NULL", "NULL"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, a.id, b.id FROM a LEFT JOIN b USING (id) ORDER BY 1")),
            (Rows{{"1", "1", "NULL"}, {"2", "2", "NULL"}, {"3", "3", "NULL"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, a.id, b.id FROM a RIGHT JOIN b USING (id) ORDER BY 1")),
            (Rows{{"10", "NULL", "10"}, {"11", "NULL", "11"}, {"12", "NULL", "12"}, {"13", "NULL", "13"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT * FROM a NATURAL JOIN a AS d ORDER BY id")), (Rows{{"1", "one", "10"}, {"3", "three", "30"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, c.k FROM a NATURAL JOIN c ORDER BY a.id")), (Rows{{"1", "1"}, {"2", "1"}, {"3", "1"}}));
  // Found through b's primary key: no temporary table, key flags kept; the
  // merged column is the left table's, b's the inner side's.
  EXPECT_EQ(shapes(run(b.s, "SELECT * FROM a LEFT JOIN b USING (id) ORDER BY id")), (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part},
                                                                                                        {f::var_string, ai, 40, 0, nn | nodef},
                                                                                                        {f::long_, bin, 11, 0, num},
                                                                                                        {f::long_, bin, 11, 0, nodef | num},
                                                                                                        {f::var_string, ai, 20, 0, 0}}));

  b.expect_refused("SELECT * FROM a JOIN b USING (zz)", 1054, "42S22", "Unknown column 'zz' in 'from clause'");
  b.expect_refused("SELECT * FROM a JOIN b USING (a_id)", 1054, "42S22", "Unknown column 'a_id' in 'from clause'");
  b.expect_refused("SELECT * FROM a, b JOIN c USING (id)", 1054, "42S22", "Unknown column 'id' in 'from clause'");
}

// Grouping over joins, as observed on MySQL 8.4.13 (2026-11-23): groups of
// the joined rows; COUNT over an outer join's NULL side counts 0. Under
// ONLY_FULL_GROUP_BY a column follows from the grouped ones through a key
// of its table, and through an equality of the join (GROUP BY b.a_id reads
// a.x when a.id = b.a_id). Grouping goes through a temporary table unless
// the plan's first table is grouped by one of its indexes and each later
// table is found through an index.
TEST(ExecSessionJoins, Grouping) {
  TableBed b;
  run(b.s, "CREATE TABLE a (id INT PRIMARY KEY, x VARCHAR(10) NOT NULL, n INT)");
  run(b.s, "CREATE TABLE b (id INT PRIMARY KEY, a_id INT NOT NULL, y VARCHAR(5))");
  run(b.s, "INSERT INTO a VALUES (1,'one',10),(2,'two',NULL),(3,'three',30)");
  run(b.s, "INSERT INTO b VALUES (10,1,'p'),(11,1,'q'),(12,3,NULL),(13,9,'z')");

  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, COUNT(b.id), COUNT(*), MAX(b.y), SUM(b.id) FROM a LEFT JOIN b ON a.id = b.a_id GROUP BY a.id ORDER BY a.id")),
            (Rows{{"1", "2", "2", "q", "21"}, {"2", "0", "1", "NULL", "NULL"}, {"3", "1", "1", "NULL", "12"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.x, COUNT(*) FROM a JOIN b ON a.id = b.a_id GROUP BY a.x ORDER BY a.x")), (Rows{{"one", "2"}, {"three", "1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*), COUNT(b.y), MIN(a.x) FROM a, b")), (Rows{{"12", "9", "one"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a.id, COUNT(*) FROM a JOIN b ON a.id = b.a_id GROUP BY a.id HAVING COUNT(*) > 1")), (Rows{{"1", "2"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b.a_id, a.x FROM b JOIN a ON a.id = b.a_id GROUP BY b.a_id ORDER BY 1")), (Rows{{"1", "one"}, {"3", "three"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT b.id, a.x FROM b JOIN a ON a.id = b.a_id GROUP BY b.id ORDER BY 1")),
            (Rows{{"10", "one"}, {"11", "one"}, {"12", "three"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT DISTINCT a.x FROM a JOIN b ON 1 GROUP BY a.x, b.y ORDER BY a.x")), (Rows{{"one"}, {"three"}, {"two"}}));

  // A temporary table: key flags gone, COUNT without BINARY.
  EXPECT_EQ(shapes(run(b.s, "SELECT a.id, COUNT(b.id) FROM a LEFT JOIN b ON a.id = b.a_id GROUP BY a.id")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | nodef | num}, {f::longlong, bin, 21, 0, nn | num}}));
  // Off b's primary key, with a found by its own: none.
  EXPECT_EQ(shapes(run(b.s, "SELECT b.id, COUNT(*) FROM b JOIN a ON a.id = b.a_id GROUP BY b.id")),
            (std::vector<Shape>{{f::long_, bin, 11, 0, nn | pri | nodef | num | part}, {f::longlong, bin, 21, 0, nn | c::binary | num}}));
  // No GROUP BY: one group, no temporary table.
  EXPECT_EQ(shapes(run(b.s, "SELECT COUNT(*) FROM a, b")), (std::vector<Shape>{{f::longlong, bin, 21, 0, nn | c::binary | num}}));

  b.expect_refused("SELECT b.a_id, b.y FROM b JOIN a ON a.id = b.a_id GROUP BY b.a_id", 1055, "42000",
                   "Expression #2 of SELECT list is not in GROUP BY clause and contains nonaggregated column 'pt.b.y' which is not functionally dependent on "
                   "columns in GROUP BY clause; this is incompatible with sql_mode=only_full_group_by");
  b.expect_refused("SELECT a.x, b.y FROM a JOIN b ON a.id = b.a_id GROUP BY a.x", 1055, "42000",
                   "Expression #2 of SELECT list is not in GROUP BY clause and contains nonaggregated column 'pt.b.y' which is not functionally dependent on "
                   "columns in GROUP BY clause; this is incompatible with sql_mode=only_full_group_by");
  b.expect_refused("SELECT id, COUNT(*) FROM a JOIN b ON 1 GROUP BY id", 1052, "23000", "Column 'id' in field list is ambiguous");
  b.expect_refused("SELECT COUNT(*) FROM a JOIN b ON 1 GROUP BY id", 1052, "23000", "Column 'id' in group statement is ambiguous");
}

// Multiple-table UPDATE and DELETE, as observed on MySQL 8.4.13
// (2026-11-23): each row of a table changed that a kept joined row holds is
// changed once, by the first; ROW_COUNT counts the rows changed in every
// table. A DELETE names its targets as the references name them (1109
// else). UPDATE takes no ORDER BY or LIMIT (1221); a bare SET column two
// tables hold is 1052. The tables changed are locked as UPDATE locks them,
// the others shared.
TEST(ExecSessionJoins, MultipleTableChanges) {
  TableBed b;
  run(b.s, "CREATE TABLE a (id INT PRIMARY KEY, x VARCHAR(10) NOT NULL, n INT)");
  run(b.s, "CREATE TABLE b (id INT PRIMARY KEY, a_id INT NOT NULL, y VARCHAR(5))");
  run(b.s, "INSERT INTO a VALUES (1,'one',10),(2,'two',NULL),(3,'three',30)");
  run(b.s, "INSERT INTO b VALUES (10,1,'p'),(11,1,'q'),(12,3,NULL),(13,9,'z')");

  auto changed = run(b.s, "UPDATE a JOIN b ON a.id = b.a_id SET a.n = a.n + 1, b.y = 'u'");
  EXPECT_EQ(changed.affected_rows, 5u);
  EXPECT_EQ(changed.info, "Rows matched: 5  Changed: 5  Warnings: 0");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, n FROM a ORDER BY id")), (Rows{{"1", "11"}, {"2", "NULL"}, {"3", "31"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT id, y FROM b ORDER BY id")), (Rows{{"10", "u"}, {"11", "u"}, {"12", "u"}, {"13", "z"}}));
  EXPECT_EQ(run(b.s, "UPDATE a, b SET a.n = b.id WHERE a.id = b.a_id AND b.id = 12").affected_rows, 1u);
  EXPECT_EQ(run(b.s, "UPDATE a LEFT JOIN b ON a.id = b.a_id SET a.x = CONCAT(a.x, '!') WHERE b.id IS NULL").affected_rows, 1u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT x, n FROM a ORDER BY id")), (Rows{{"one", "11"}, {"two!", "NULL"}, {"three", "12"}}));
  // A column only one table holds needs no qualifier; each SET sees those
  // of its table before it.
  run(b.s, "UPDATE a JOIN b ON a.id = b.a_id SET n = 1, a.x = CONCAT(n, '')");
  EXPECT_EQ(rows_of(run(b.s, "SELECT x, n FROM a ORDER BY id")), (Rows{{"1", "1"}, {"two!", "NULL"}, {"1", "1"}}));

  b.expect_refused("UPDATE a JOIN b ON a.id = b.a_id SET id = 1", 1052, "23000", "Column 'id' in field list is ambiguous");
  b.expect_refused("UPDATE a JOIN b ON a.id = b.a_id SET a.n = 1 ORDER BY a.id", 1221, "HY000", "Incorrect usage of UPDATE and ORDER BY");
  b.expect_refused("UPDATE a JOIN b ON a.id = b.a_id SET a.n = 1 LIMIT 1", 1221, "HY000", "Incorrect usage of UPDATE and LIMIT");
  b.expect_refused("UPDATE a JOIN b ON a.id = b.a_id SET zz.n = 1", 1054, "42S22", "Unknown column 'zz.n' in 'field list'");
  b.expect_refused("DELETE zz FROM a JOIN b ON 1", 1109, "42S02", "Unknown table 'zz' in MULTI DELETE");
  b.expect_refused("DELETE a FROM a AS t JOIN b ON 1 WHERE 0", 1109, "42S02", "Unknown table 'a' in MULTI DELETE");
  // A change that fails leaves nothing behind.
  b.expect_refused("UPDATE a JOIN b ON a.id = b.a_id SET b.id = 13", 1062, "23000", "Duplicate entry '13' for key 'b.PRIMARY'");
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM b ORDER BY id")), (Rows{{"10"}, {"11"}, {"12"}, {"13"}}));

  EXPECT_EQ(run(b.s, "DELETE t FROM a AS t JOIN b ON 1 WHERE 0").affected_rows, 0u);
  EXPECT_EQ(run(b.s, "DELETE a, b FROM a JOIN b ON a.id = b.a_id WHERE a.id = 3").affected_rows, 2u);
  EXPECT_EQ(run(b.s, "DELETE FROM b USING a JOIN b ON a.id = b.a_id WHERE a.id = 1").affected_rows, 2u);
  EXPECT_EQ(run(b.s, "DELETE pt.b.* FROM b LEFT JOIN a ON a.id = b.a_id WHERE a.id IS NULL").affected_rows, 1u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM a ORDER BY id")), (Rows{{"1"}, {"2"}}));
  EXPECT_TRUE(rows_of(run(b.s, "SELECT id FROM b")).empty());

  // The rows changed are locked; the other tables' rows read are shared.
  run(b.s, "INSERT INTO b VALUES (20, 1, 'r')");
  auto other = b.other();
  run(b.s, "BEGIN");
  run(b.s, "UPDATE b JOIN a ON a.id = b.a_id SET b.y = a.x");
  EXPECT_THROW(run(other, "UPDATE b SET y = 'w' WHERE id = 20"), LockWaitNeeded);
  EXPECT_THROW(run(other, "UPDATE a SET x = 'w' WHERE id = 1"), LockWaitNeeded);
  run(other, "UPDATE a SET x = 'w' WHERE id = 2");
  run(b.s, "COMMIT");
  EXPECT_EQ(rows_of(run(b.s, "SELECT y FROM b")), (Rows{{"1"}}));
}

TEST(ExecSessionFunctions, FlowControlOverColumns) {
  TableBed b;
  run(b.s,
      "CREATE TABLE f (i INT, u INT UNSIGNED NOT NULL, b BIGINT, d DECIMAL(6,2), v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, t TINYINT, x TEXT, "
      "db DOUBLE, vb VARBINARY(5))");
  run(b.s, "INSERT INTO f VALUES (1, 2, 3, 4.5, 'abc', 'x', 7, 'tt', 1.25, 'zz')");
  auto o = run(b.s,
               "SELECT IFNULL(i,u), IFNULL(u,u), IFNULL(t,t), IFNULL(t,i), IFNULL(i,b), IFNULL(d,i), IFNULL(v,c), IFNULL(v,x), IFNULL(v,i), "
               "COALESCE(i,v,d), IFNULL(db,d), IFNULL(vb,v), IFNULL(u,-1), IFNULL(c,c) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "2", "7", "7", "1", "4.50", "abc", "abc", "abc", "1", "1.25", "zz", "2", "x"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::longlong, bin, 11, 0, nn | binflag | num},
                               {f::long_, bin, 10, 0, nn | uns | binflag | num},
                               {f::tiny, bin, 4, 0, binflag | num},
                               {f::long_, bin, 11, 0, binflag | num},
                               {f::longlong, bin, 20, 0, binflag | num},
                               {f::newdecimal, bin, 14, 2, binflag | num},
                               {f::var_string, ai, 40, 31, binflag},
                               {f::blob, ai, 1048560, 31, 0},
                               {f::var_string, ai, 44, 31, 0},
                               {f::var_string, ai, 44, 31, 0},
                               {f::double_, bin, 23, 31, binflag | num},
                               {f::var_string, bin, 40, 31, binflag},
                               {f::longlong, bin, 10, 0, nn | binflag | num},
                               {f::string, ai, 12, 31, binflag}}));
  o = run(b.s,
          "SELECT IFNULL(db,'a'), IFNULL(c,'a'), IFNULL(x,x), IFNULL(i,'a'), IFNULL(d,'a'), IFNULL(c,v), IFNULL(v,_binary'a'), IFNULL(t,1), "
          "IFNULL(i,1.5), IFNULL(u,1.5), IFNULL(b,1.5), IFNULL(t,2.5), IFNULL(i,1e0), IFNULL(c,1), IFNULL(NULL,v), IFNULL(NULL,t) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"1.25", "x", "tt", "1", "4.50", "x", "abc", "7", "1.0", "2.0", "3.0", "7.0", "1", "x", "abc", "7"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 88, 31, nn},
                               {f::var_string, ai, 12, 31, nn | binflag},
                               {f::blob, ai, 1048560, 31, 0},
                               {f::var_string, ai, 44, 31, nn},
                               {f::var_string, ai, 32, 31, nn},
                               {f::var_string, ai, 40, 31, binflag},
                               {f::var_string, ai, 40, 31, nn},
                               {f::longlong, bin, 4, 0, nn | binflag | num},
                               {f::newdecimal, bin, 13, 1, nn | binflag | num},
                               {f::newdecimal, bin, 13, 1, nn | binflag | num},
                               {f::newdecimal, bin, 22, 1, nn | binflag | num},
                               {f::newdecimal, bin, 6, 1, nn | binflag | num},
                               {f::double_, bin, 23, 31, nn | binflag | num},
                               {f::string, ai, 12, 31, nn | binflag},
                               {f::var_string, ai, 40, 31, 0},
                               {f::tiny, bin, 4, 0, binflag | num}}));
  // NULLIF reports its first argument, never NOT NULL.
  o = run(b.s, "SELECT NULLIF(i,1), NULLIF(v,'x'), NULLIF(u,2), NULLIF(t,1), NULLIF(c,1), NULLIF(x,1), NULLIF(db,1) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"NULL", "abc", "NULL", "7", "x", "tt", "1.25"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::long_, bin, 11, 0, binflag | num},
                               {f::var_string, ai, 40, 31, 0},
                               {f::long_, bin, 10, 0, uns | binflag | num},
                               {f::tiny, bin, 4, 0, binflag | num},
                               {f::string, ai, 12, 31, binflag},
                               {f::blob, ai, 1048560, 31, 0},
                               {f::double_, bin, 22, 31, binflag | num}}));
  o = run(b.s,
          "SELECT IF(i,v,c), IF(1,t,t), CASE i WHEN 1 THEN u ELSE t END, CASE WHEN i THEN x END, IF(1, i, d), CASE WHEN 1 THEN i ELSE d END, "
          "COALESCE(i, d), IFNULL(d, 1.123) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"abc", "7", "2", "tt", "1", "1", "1.00", "4.500"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 40, 31, binflag},
                               {f::tiny, bin, 4, 0, binflag | num},
                               {f::longlong, bin, 10, 0, binflag | num},
                               {f::blob, ai, 1048560, 31, 0},
                               {f::newdecimal, bin, 14, 2, binflag | num},
                               {f::newdecimal, bin, 14, 2, binflag | num},
                               {f::newdecimal, bin, 14, 2, binflag | num},
                               {f::newdecimal, bin, 9, 3, nn | binflag | num}}));
}

// CONCAT, CONCAT_WS, LENGTH and CHAR_LENGTH over columns, observed on MySQL
// 8.4.13, 2026-11-17: a column counts by its own length; past 65535 bytes
// the result is a MEDIUM or LONG BLOB, whose text length is counted in
// characters once more, and at most max_allowed_packet.
TEST(ExecSessionFunctions, ConcatAndLengthOverColumns) {
  TableBed b;
  run(b.s,
      "CREATE TABLE f (i INT, u INT UNSIGNED NOT NULL, b BIGINT, d DECIMAL(6,2), v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, t TINYINT, x TEXT, "
      "db DOUBLE, vb VARBINARY(5))");
  run(b.s, "INSERT INTO f VALUES (1, 2, 3, 4.5, 'abc', 'x', 7, 'tt', 1.25, 'zz')");
  auto o = run(b.s,
               "SELECT CONCAT(v,c), CONCAT(i,v), CONCAT(u), CONCAT(x,'a'), CONCAT(vb,v), CONCAT(c), CONCAT(d), CONCAT(db), CONCAT_WS(v,c,i), LENGTH(v), "
               "CHAR_LENGTH(x), LENGTH(u), CONCAT(v, v, v, v) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"abcx", "1abc", "2", "tta", "zzabc", "x", "4.50", "1.25", "xabc1", "3", "2", "1", "abcabcabcabc"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 52, 31, binflag},
                               {f::var_string, ai, 84, 31, 0},
                               {f::var_string, ai, 40, 31, 0},
                               {f::medium_blob, ai, 1048576, 31, 0},
                               {f::var_string, bin, 45, 31, binflag},
                               {f::var_string, ai, 12, 31, binflag},
                               {f::var_string, ai, 32, 31, 0},
                               {f::var_string, ai, 88, 31, 0},
                               {f::var_string, ai, 96, 31, binflag},
                               {f::longlong, bin, 10, 0, binflag | num},
                               {f::longlong, bin, 10, 0, binflag | num},
                               {f::longlong, bin, 10, 0, nn | binflag | num},
                               {f::var_string, ai, 160, 31, 0}}));
  run(b.s, "CREATE TABLE g (a VARCHAR(100), b VARCHAR(200), m VARCHAR(8000), t TINYTEXT, bl BLOB, vb VARBINARY(300), mt MEDIUMTEXT, x TEXT)");
  o = run(b.s,
          "SELECT CONCAT(a,a), CONCAT(b,b), CONCAT(b,b,b), CONCAT(m), CONCAT(m,m), CONCAT(m,m,m,m,m), CONCAT(t), CONCAT(bl), CONCAT(x), "
          "CONCAT(vb, vb), CONCAT(mt), CONCAT(x,x,x,x,x), CONCAT(vb,vb,vb,vb,vb,vb,vb,vb) FROM g");
  EXPECT_EQ(rows_of(o), Rows{});
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 800, 31, 0},
                               {f::var_string, ai, 1600, 31, 0},
                               {f::var_string, ai, 2400, 31, 0},
                               {f::var_string, ai, 32000, 31, 0},
                               {f::var_string, ai, 64000, 31, 0},
                               {f::medium_blob, ai, 640000, 31, 0},
                               {f::var_string, ai, 1020, 31, 0},
                               {f::var_string, bin, 65535, 31, binflag},
                               {f::medium_blob, ai, 1048560, 31, 0},
                               {f::var_string, bin, 600, 31, binflag},
                               {f::long_blob, ai, 67108864, 31, 0},
                               {f::medium_blob, ai, 5242800, 31, 0},
                               {f::var_string, bin, 2400, 31, binflag}}));
}

// A DECIMAL, or a BIGINT column, beside a constant string is compared exactly,
// where doubles cannot tell 2^53 from 2^53 + 1; an expression over a BIGINT, a
// variable and two constants are compared as DOUBLEs (observed, as is that a
// text with more after its number is still that number, exactly).
TEST(ExecSessionTables, AQuotedNumberIsComparedExactly) {
  TableBed b;
  run(b.s, "CREATE TABLE q (id INT PRIMARY KEY, d DECIMAL(30,2), b BIGINT, u BIGINT UNSIGNED)");
  run(b.s, "INSERT INTO q VALUES (1, 9007199254740993, 9007199254740993, 18446744073709551615)");
  const auto one = [&](const std::string& items) { return rows_of(run(b.s, "SELECT " + items + " FROM q")); };
  EXPECT_EQ(one("b = '9007199254740992', b = '9007199254740993', '9007199254740992' < b, u = '18446744073709551614'"), (Rows{{"0", "1", "1", "0"}}));
  EXPECT_EQ(one("d = '9007199254740992', d + 0 = '9007199254740992', d > '9007199254740992'"), (Rows{{"0", "0", "1"}}));
  EXPECT_EQ(one("b IN ('9007199254740992', '1'), b BETWEEN '1' AND '9007199254740992', (b, 1) = ('9007199254740992', 1)"), (Rows{{"0", "0", "0"}}));
  EXPECT_EQ(one("b + 0 = '9007199254740992', b = '9007199254740992x', d IN ('9007199254740992', '1')"), (Rows{{"1", "0", "1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM q WHERE b = '9007199254740992'")), Rows{});
  run(b.s, "DELETE FROM q WHERE b = '9007199254740992'");
  EXPECT_EQ(one("id"), (Rows{{"1"}}));
}

// DOUBLEs of fixed decimals are equal when nearer than half of the last place
// either has, and as text have the type's decimals; a set operation keeps the
// most of its parts' (observed).
TEST(ExecSessionTables, DoublesOfFixedDecimals) {
  TableBed b;
  run(b.s, "CREATE TABLE d (id INT PRIMARY KEY, d DOUBLE(10,2), e DOUBLE(8,3), p DOUBLE, i INT)");
  run(b.s, "INSERT INTO d VALUES (1, 1.25, 1.125, 1.25, 1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT d / 3 = 0.4166667, d / 3 = 0.42, d / 3 = p / 3 FROM d")), (Rows{{"1", "0", "1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT CONCAT(d), CONCAT(d / 3), CONCAT(e) FROM d")), (Rows{{"1.25", "0.416667", "1.125"}}));
  const auto both = run(b.s, "SELECT d FROM d UNION SELECT e FROM d");
  EXPECT_EQ(both.result->columns[0].type.length, 11u);
  EXPECT_EQ(both.result->columns[0].type.decimals, 3);
  EXPECT_EQ(rows_of(run(b.s, "SELECT d / 3 FROM d UNION SELECT 'a'")), (Rows{{"0.4166666666666667"}, {"a"}}));
}

// The digits a quotient and a ROUND are told with where the operands carry more
// decimals than a column may (observed).
TEST(ExecSessionTables, LengthsPastADecimalsThirtyPlaces) {
  TableBed b;
  run(b.s, "CREATE TABLE n (a DECIMAL(20,0), d DECIMAL(40,28))");
  run(b.s, "INSERT INTO n VALUES (1, 1)");
  const std::string forty = ".1234567890123456789012345678901234567890", thirty_one = ".1234567890123456789012345678901";
  const auto lengths = [&](const std::string& items) {
    std::vector<uint32_t> out;
    const auto answer = run(b.s, "SELECT " + items + " FROM n");
    for (const auto& column : answer.result->columns) out.push_back(column.type.length);
    return out;
  };
  EXPECT_EQ(lengths("a DIV 1, a DIV 1.5, a DIV 1.25, 1 DIV " + thirty_one), (std::vector<uint32_t>{21, 22, 22, 22}));
  EXPECT_EQ(lengths(forty + " / 3, d / 3, 3 / d, 1 / " + forty + ", a / " + thirty_one), (std::vector<uint32_t>{46, 46, 35, 47, 57}));
  EXPECT_EQ(lengths("ROUND(" + thirty_one + ", 31), ROUND(" + thirty_one + ", 90), ROUND(.123456789012345678901234567890, 30)"),
            (std::vector<uint32_t>{33, 33, 32}));
}

// A derived table that is not merged holds its DECIMALs as fields: 30 decimals,
// rounded, and 65 digits at the most; merged, they are as computed (observed).
TEST(ExecSessionTables, ADerivedTablesDecimalsAreFields) {
  TableBed b;
  run(b.s, "CREATE TABLE n (b DECIMAL(20,0), h DECIMAL(65,0))");
  run(b.s, "INSERT INTO n VALUES (1, 1)");
  const std::string forty = ".1234567890123456789012345678901234567890",
                    sixes = ".666666666666666666666666666666666666666666666666666666666666666666666666666666666";
  const auto held = run(b.s, "SELECT * FROM (SELECT " + sixes + " x, 12" + forty + " y, " + std::string(69, '9') + ".5 z) q");
  EXPECT_EQ(rows_of(held), (Rows{{"0.666666666666666666666666666667", "12.123456789012345678901234567890", std::string(64, '9') + ".9"}}));
  EXPECT_EQ(held.result->columns[0].type.length, 32u);
  EXPECT_EQ(held.result->columns[0].type.decimals, 30);
  EXPECT_EQ(held.result->columns[1].type.length, 34u);
  EXPECT_EQ(held.result->columns[2].type.length, 67u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT x = " + sixes + ", x = .666666666666666666666666666667 FROM (SELECT " + sixes + " x) q")), (Rows{{"0", "1"}}));
  const auto sums = run(b.s, "SELECT * FROM (SELECT SUM(" + forty + ") s, SUM(" + sixes +
                                 ") t, SUM(h) u, SUM(b + .12345678901234567890123456789012345678901234567890) v FROM n) q");
  EXPECT_EQ(sums.result->columns[0].type.length, 54u);
  EXPECT_EQ(sums.result->columns[1].type.length, 67u);
  EXPECT_EQ(sums.result->columns[2].type.length, 88u);
  EXPECT_EQ(sums.result->columns[3].type.length, 47u);
  const auto merged = run(b.s, "SELECT * FROM (SELECT 12" + forty + " y FROM n) q");
  EXPECT_EQ(rows_of(merged), (Rows{{"12" + forty}}));
  EXPECT_EQ(merged.result->columns[0].type.length, 44u);
}

// What a temporary table holds is a DECIMAL field's value: DISTINCT, GROUP BY
// and UNION tell rows apart by it, sort by it and show it (observed).
TEST(ExecSessionTables, ATemporaryTablesDecimalsAreFields) {
  TableBed b;
  run(b.s, "CREATE TABLE n (id INT PRIMARY KEY, a DECIMAL(65,2))");
  run(b.s, "INSERT INTO n VALUES (1, 1), (2, 1)");
  const std::string e = "a + IF(id = 1, .1234567890123456789012345678901234567890, .1234567890123456789012345678901)";
  const std::string held = "1.123456789012345678901234567890";
  EXPECT_EQ(rows_of(run(b.s, "SELECT DISTINCT " + e + " h FROM n")), (Rows{{held}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + e + " h, COUNT(*) FROM n GROUP BY h")), (Rows{{held, "2"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + e + " h FROM n GROUP BY h HAVING h = " + held)), (Rows{{held}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + e + " h FROM n UNION SELECT " + e + " FROM n")), (Rows{{held}}));
  EXPECT_EQ(rows_of(run(b.s,
                        "SELECT DISTINCT x.id, x.a * 0 + IF(x.id = 1, .1234567890123456789012345678901234567890, 0) h "
                        "FROM n x JOIN n y ON x.id = y.id ORDER BY x.id")),
            (Rows{{"1", "0.123456789012345678901234567890"}, {"2", "0.000000000000000000000000000000"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(DISTINCT " + e + "), MAX(DISTINCT " + e + ") FROM n")), (Rows{{"1", "1.1234567890123456789012345678901234567890"}}));
  const std::string forty = ".1234567890123456789012345678901234567890", thirty_one = ".1234567890123456789012345678901";
  const auto joined = run(b.s, "SELECT " + forty + " h UNION SELECT " + thirty_one);
  EXPECT_EQ(rows_of(joined), (Rows{{"0.123456789012345678901234567890"}}));
  EXPECT_EQ(joined.result->columns[0].type.length, 57u);
  EXPECT_EQ(joined.result->columns[0].type.decimals, 30);
  // Of 31 decimals, all its digits count as whole ones beside another.
  EXPECT_EQ(run(b.s, "SELECT IF(id = 1, " + forty + ", " + thirty_one + ") FROM n").result->columns[0].type.length, 67u);
  EXPECT_EQ(run(b.s, "SELECT IF(id = 1, " + thirty_one + ", " + thirty_one + ") FROM n").result->columns[0].type.length, 64u);
  EXPECT_EQ(run(b.s, "SELECT IF(id = 1, " + forty + ", .123456789012345678901234567890) FROM n").result->columns[0].type.length, 42u);
  // A sum of them shows all 31, whatever its values had.
  EXPECT_EQ(rows_of(run(b.s, "SELECT SUM(IF(id < 0, " + thirty_one + ", 1)) / COUNT(*), SUM(DISTINCT IF(id < 0, " + thirty_one + ", 1)) FROM n"))[0][1],
            "1." + std::string(31, '0'));
  // The most a field holds follows its own digits, not always 65.
  const std::string whole = "1234567890123456789012345678901234567890";
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + whole + thirty_one + " h UNION SELECT " + whole + thirty_one)),
            (Rows{{std::string(34, '9') + "." + std::string(30, '9')}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT " + whole.substr(0, 34) + forty + " h UNION SELECT " + whole.substr(0, 34) + forty)),
            (Rows{{std::string(25, '9') + "." + std::string(30, '9')}}));
  // Past 65 digits, the most it holds.
  const std::string most = std::string(63, '9') + ".99";
  run(b.s, "CREATE TABLE m (id INT PRIMARY KEY, a DECIMAL(65,2))");
  run(b.s, "INSERT INTO m VALUES (1, " + std::string(63, '9') + ".98), (2, " + most + ")");
  EXPECT_EQ(rows_of(run(b.s, "SELECT DISTINCT a + id FROM m")), (Rows{{most}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a + id h, COUNT(*) FROM m GROUP BY h")), (Rows{{most, "2"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a + id FROM m UNION SELECT a + id FROM m")), (Rows{{most}}));
}

// A quotient carries more digits than it shows: rows are told apart, and sorted,
// by those it shows, and groups add up those alone (observed).
TEST(ExecSessionTables, QuotientsAreGroupedAndSortedAsShown) {
  TableBed b;
  run(b.s, "CREATE TABLE q (id INT PRIMARY KEY, a DECIMAL(20,6), g INT)");
  run(b.s, "INSERT INTO q VALUES (1, 1, 1), (2, 1.000001, 1), (3, 2, 2), (4, 1, 2)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT DISTINCT a / 300000 FROM q")), (Rows{{"0.0000033333"}, {"0.0000066667"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT a / 300000 h, COUNT(*) FROM q GROUP BY h")), (Rows{{"0.0000033333", "3"}, {"0.0000066667", "1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(DISTINCT a / 300000), SUM(DISTINCT a / 300000), SUM(a / 300000) FROM q")),
            (Rows{{"2", "0.0000100000", "0.0000166667"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT g, SUM(a / 300000), AVG(a / 300000) FROM q GROUP BY g")),
            (Rows{{"1", "0.0000066666", "0.00000333330000"}, {"2", "0.0000100000", "0.00000500000000"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT id FROM q ORDER BY a / 300000 DESC, id DESC")), (Rows{{"3"}, {"4"}, {"2"}, {"1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT x.id FROM q x JOIN q y ON x.id = y.id ORDER BY x.a / 300000 DESC, y.id DESC")), (Rows{{"3"}, {"4"}, {"2"}, {"1"}}));
  // An AVG is worked out from what is held, and is not itself held.
  run(b.s, "CREATE TABLE r (id INT PRIMARY KEY, a DECIMAL(20,6), g INT)");
  run(b.s, "INSERT INTO r VALUES (1, 1, 1), (2, 0, 1), (3, 0, 1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT g, AVG(a) v FROM r GROUP BY g HAVING v > 0.3333333333")), (Rows{{"1", "0.3333333333"}}));
}

// A DECIMAL column refuses a number of more than 81 whole digits as one it
// cannot read, and stores its limit for one when errors are ignored (observed).
TEST(ExecSessionTables, ANumberTooLongForADecimalToRead) {
  TableBed b;
  run(b.s, "CREATE TABLE s (id INT PRIMARY KEY, n DECIMAL(10,2))");
  EXPECT_EQ(refusal(b.s, "INSERT INTO s VALUES (1, '1e80')").code, 1264);
  EXPECT_EQ(refusal(b.s, "INSERT INTO s VALUES (1, '1e81')").code, 1366);
  EXPECT_EQ(refusal(b.s, "INSERT INTO s VALUES (1, 1e100)").code, 1264);
  run(b.s, "INSERT IGNORE INTO s VALUES (1, '1e81'), (2, '-1e100')");
  EXPECT_EQ(rows_of(run(b.s, "SHOW WARNINGS")).size(), 2u);
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM s ORDER BY id")), (Rows{{"99999999.99"}, {"-99999999.99"}}));
}

// NULLIF's constant string beside a BIGINT column is the integer it is read as.
TEST(ExecSessionTables, NullifTakesAStringAsABigint) {
  TableBed b;
  run(b.s, "CREATE TABLE q (b BIGINT, i INT)");
  run(b.s, "INSERT INTO q VALUES (1, 1)");
  EXPECT_EQ(rows_of(run(b.s, "SELECT NULLIF('5', b), NULLIF('1', b), CONCAT(NULLIF('abc', b)), NULLIF('5.4', b), NULLIF('5', i) FROM q")),
            (Rows{{"5", "NULL", "0", "5.4", "5"}}));
}

// TRIM, REPLACE, LOCATE, LPAD, RPAD, REPEAT and REVERSE over columns,
// observed on MySQL 8.4.13, 2026-11-17: the first argument's collation; a
// length or count from a column makes a LONG BLOB; REPLACE as long as the
// string times one less than the replacement's length (at least once).
TEST(ExecSessionFunctions, MoreStringFunctionsOverColumns) {
  TableBed b;
  run(b.s, "CREATE TABLE f (i INT, v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, x TEXT, vb VARBINARY(5))");
  run(b.s, "INSERT INTO f VALUES (1, 'abc', 'x', 'tt', 'zz')");
  auto o = run(b.s,
               "SELECT LPAD(v, i, 'x'), REPEAT(v, i), TRIM(c), REPLACE(v, 'b', c), REVERSE(x), LOCATE(c, v), RPAD(c, 4, v), TRIM(BOTH c FROM v), "
               "REPEAT(vb, 2), LPAD(v, 3, vb) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"a", "abc", "x", "axc", "tt", "0", "xabc", "abc", "zzzz", "abc"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::long_blob, ai, 268435456, 31, 0},
                               {f::long_blob, ai, 268435456, 31, 0},
                               {f::var_string, ai, 12, 31, binflag},
                               {f::var_string, ai, 80, 31, 0},
                               {f::medium_blob, ai, 1048560, 31, 0},
                               {f::longlong, bin, 11, 0, binflag | num},
                               {f::var_string, ai, 16, 31, binflag},
                               {f::var_string, ai, 40, 31, 0},
                               {f::var_string, bin, 10, 31, binflag},
                               {f::var_string, ai, 12, 31, 0}}));
  o = run(b.s,
          "SELECT REPLACE(v,'b',v), REPLACE(v,v,'xyz'), REPLACE(v,'bc',c), REPLACE(c,'b',v), REPLACE('abc','b',c), REPLACE(v,'b',''), "
          "REPLACE(v, c, 'x') FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"aabcc", "xyz", "ax", "x", "axc", "ac", "abc"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 360, 31, 0},
                               {f::var_string, ai, 80, 31, 0},
                               {f::var_string, ai, 80, 31, 0},
                               {f::var_string, ai, 108, 31, binflag},
                               {f::var_string, ai, 24, 31, 0},
                               {f::var_string, ai, 40, 31, 0},
                               {f::var_string, ai, 40, 31, 0}}));
}

// ABS, FLOOR, ROUND, TRUNCATE, SIGN and CEILING over columns, observed on
// MySQL 8.4.13, 2026-11-17: ABS keeps an integer column's length as a
// BIGINT; ROUND with a decimals count that is not a constant keeps the
// column's scale.
TEST(ExecSessionFunctions, NumberFunctionsOverColumns) {
  TableBed b;
  run(b.s, "CREATE TABLE f (i INT, u INT UNSIGNED NOT NULL, d DECIMAL(6,2), t TINYINT, db DOUBLE)");
  run(b.s, "INSERT INTO f VALUES (1, 2, 4.5, 7, 1.25)");
  auto o = run(b.s,
               "SELECT ABS(i), ABS(u), ABS(d), ABS(t), FLOOR(d), FLOOR(i), FLOOR(db), ROUND(d), ROUND(d, 1), ROUND(d, i), ROUND(i, i), "
               "TRUNCATE(d, 1), SIGN(d), CEILING(u), ROUND(i, -1), ROUND(u) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"1", "2", "4.50", "7", "4", "1", "1", "5", "4.5", "4.50", "1", "4.5", "1", "2", "0", "2"}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::longlong, bin, 11, 0, binflag | num},
                               {f::longlong, bin, 10, 0, nn | uns | binflag | num},
                               {f::newdecimal, bin, 8, 2, binflag | num},
                               {f::longlong, bin, 4, 0, binflag | num},
                               {f::longlong, bin, 21, 0, binflag | num},
                               {f::longlong, bin, 21, 0, binflag | num},
                               {f::double_, bin, 23, 31, binflag | num},
                               {f::newdecimal, bin, 6, 0, binflag | num},
                               {f::newdecimal, bin, 8, 1, binflag | num},
                               {f::newdecimal, bin, 8, 2, binflag | num},
                               {f::longlong, bin, 21, 0, binflag | num},
                               {f::newdecimal, bin, 7, 1, binflag | num},
                               {f::longlong, bin, 21, 0, binflag | num},
                               {f::longlong, bin, 21, 0, nn | uns | binflag | num},
                               {f::longlong, bin, 21, 0, binflag | num},
                               {f::longlong, bin, 21, 0, nn | uns | binflag | num}}));
}

// SUBSTRING, LEFT and RIGHT over columns, observed on MySQL 8.4.13,
// 2026-11-17: a position or length from a column takes nothing from the
// length; a short enough piece of a TEXT is a VARCHAR.
TEST(ExecSessionFunctions, SubstringOverColumns) {
  TableBed b;
  run(b.s, "CREATE TABLE f (i INT, d DECIMAL(6,2), v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, x TEXT, vb VARBINARY(5))");
  run(b.s, "INSERT INTO f VALUES (1, 4.5, 'abc', 'x', 'tt', 'zz')");
  auto o = run(b.s,
               "SELECT SUBSTRING(v,2), SUBSTRING(v,i), SUBSTRING(v,1,i), LEFT(v,2), RIGHT(c,1), LEFT(x,3), SUBSTRING(i,1,1), LEFT(vb,1), "
               "SUBSTRING(v,-1), LEFT(d, 2) FROM f");
  EXPECT_EQ(rows_of(o), (Rows{{"bc", "abc", "a", "ab", "x", "tt", "1", "z", "c", "4."}}));
  EXPECT_EQ(shapes(o), (Shapes{{f::var_string, ai, 36, 31, 0},
                               {f::var_string, ai, 40, 31, 0},
                               {f::var_string, ai, 40, 31, 0},
                               {f::var_string, ai, 8, 31, 0},
                               {f::var_string, ai, 4, 31, binflag},
                               {f::var_string, ai, 12, 31, 0},
                               {f::var_string, ai, 4, 31, 0},
                               {f::var_string, bin, 1, 31, binflag},
                               {f::var_string, ai, 4, 31, 0},
                               {f::var_string, ai, 8, 31, 0}}));
}

// information_schema's views Kvasir does not build yet are refused as not
// yet supported, in any case, where MySQL would answer them (the design,
// plan 1c); a name MySQL does not have is MySQL's 1109.
TEST(ExecSessionInformationSchema, ViewsNotBuiltAreRefused) {
  TableBed b;
  b.expect_refused("SELECT * FROM information_schema.VIEWS", 1235, "42000", "This version of Kvasir doesn't yet support 'information_schema.VIEWS'");
  b.expect_refused("SELECT * FROM INFORMATION_SCHEMA.routines", 1235, "42000", "This version of Kvasir doesn't yet support 'information_schema.ROUTINES'");
  b.expect_refused("SELECT * FROM information_schema.NOPE", 1109, "42S02", "Unknown table 'NOPE' in information_schema");
}

// A type Kvasir does not build yet is refused as not yet supported, where
// MySQL would create the table.
TEST(ExecSessionDdl, TypesNotBuiltAreRefused) {
  TableBed b;
  b.expect_refused("CREATE TABLE d (a JSON)", 1235, "42000", "This version of Kvasir doesn't yet support 'the JSON type'");
  b.expect_refused("CREATE TABLE d (a DATE DEFAULT (CURRENT_DATE))", 1235, "42000", "This version of Kvasir doesn't yet support 'DEFAULT (expression)'");
}

// Index and column options Kvasir does not build yet are refused as not yet
// supported, where MySQL would take them.
TEST(ExecSessionDdl, OptionsNotBuiltAreRefused) {
  TableBed b;
  b.expect_refused("CREATE TABLE o1 (a INT, KEY (a) INVISIBLE)", 1235, "42000", "This version of Kvasir doesn't yet support 'index option INVISIBLE'");
  b.expect_refused("CREATE TABLE o2 (a INT STORAGE DISK)", 1235, "42000", "This version of Kvasir doesn't yet support 'column attribute STORAGE'");
  b.expect_refused("CREATE TABLE o3 (a INT VISIBLE)", 1235, "42000", "This version of Kvasir doesn't yet support 'column attribute VISIBLE'");
}

// ASCII is CHARACTER SET latin1 and UNICODE is ucs2 (the manual's "String
// Data Type Syntax"; MySQL creates both). A column cannot yet hold ucs2.
TEST(ExecSessionDdl, CharacterSetsNotBuiltAreRefused) {
  TableBed b;
  EXPECT_EQ(refusal(b.s, "CREATE TABLE c1 (a CHAR(1) ASCII)").code, 0);
  EXPECT_EQ(refusal(b.s, "INSERT INTO c1 VALUES ('é')").code, 0);
  b.expect_refused("CREATE TABLE c2 (a CHAR(1) UNICODE)", 1235, "42000", "This version of Kvasir doesn't yet support 'character set ucs2'");
}

// A number read as text is the column's as shown, with ZEROFILL's zeros (the
// manual's "Numeric Type Attributes"; MySQL 8.4 observed): through a derived
// table, the branch IF takes, and a copy to a TEXT; not through arithmetic, a
// scalar subquery, nor MAX but under GROUP BY.
TEST(ExecSession, ZerofillReadAsText) {
  TableBed b;
  EXPECT_EQ(refusal(b.s, "CREATE TABLE zt (k INT, i INT(6) ZEROFILL, p FLOAT, v VARCHAR(9), t TEXT)").code, 0);
  EXPECT_EQ(refusal(b.s, "INSERT INTO zt (k, i, p) VALUES (1, 42, 0.1)").code, 0);
  EXPECT_EQ(row(run(b.s, "SELECT CONCAT(i), CAST(i AS CHAR), i LIKE '000042', CONCAT(i + 0), HEX(i), CONCAT(IF(1, i, 1.5)) FROM zt")),
            (std::vector<std::string>{"000042", "000042", "1", "42", "2A", "000042"}));
  EXPECT_EQ(row(run(b.s, "SELECT CONCAT(x.i), CONCAT((SELECT i FROM zt)) FROM (SELECT i FROM zt) AS x")), (std::vector<std::string>{"000042", "42"}));
  EXPECT_EQ(row(run(b.s, "SELECT CONCAT(MAX(i)), CONCAT(MAX(p)) FROM zt")), (std::vector<std::string>{"42", "0.10000000149011612"}));
  EXPECT_EQ(row(run(b.s, "SELECT CONCAT(MAX(i)), CONCAT(MAX(p)) FROM zt GROUP BY k")), (std::vector<std::string>{"000042", "0.1"}));
  EXPECT_EQ(refusal(b.s, "UPDATE zt SET v = i, t = i").code, 0);
  EXPECT_EQ(row(run(b.s, "SELECT v, t FROM zt")), (std::vector<std::string>{"42", "000042"}));
}

// An expression's own collation, not its column's, groups, orders and drops
// duplicates (the manual's "Using COLLATE in SQL Statements"; MySQL 8.4
// observed).
TEST(ExecSession, CollateGroupsAndOrders) {
  TableBed b;
  EXPECT_EQ(refusal(b.s, "CREATE TABLE ct (a VARCHAR(5), n INT)").code, 0);
  EXPECT_EQ(refusal(b.s, "INSERT INTO ct VALUES ('b', 1), ('B', 2), ('a', 3)").code, 0);
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM ct GROUP BY a COLLATE utf8mb4_bin ORDER BY a COLLATE utf8mb4_bin")), (Rows{{"1"}, {"1"}, {"1"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT COUNT(*) FROM ct GROUP BY a ORDER BY a")), (Rows{{"1"}, {"2"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT DISTINCT a COLLATE utf8mb4_bin x FROM ct ORDER BY x")), (Rows{{"B"}, {"a"}, {"b"}}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT n FROM ct ORDER BY a COLLATE utf8mb4_bin")), (Rows{{"2"}, {"3"}, {"1"}}));
}

// A TIME is ordered by the time it says, not as text (the manual's "The TIME
// Type": from '-838:59:59' to '838:59:59'); bytes are ordered as bytes.
TEST(ExecSession, TimesAreOrderedAsTimes) {
  TableBed b;
  EXPECT_EQ(refusal(b.s, "CREATE TABLE tt (b TIME, v VARBINARY(9))").code, 0);
  EXPECT_EQ(refusal(b.s, "INSERT INTO tt VALUES ('-01:00:00', '-1:'), ('100:00:00', '9:'), ('-02:00:00', '-2:'), ('99:00:00', '10:'), (NULL, NULL)").code, 0);
  EXPECT_EQ(rows_of(run(b.s, "SELECT b FROM tt ORDER BY b")), (Rows{{"NULL"}, {"-02:00:00"}, {"-01:00:00"}, {"99:00:00"}, {"100:00:00"}}));
  EXPECT_EQ(row(run(b.s, "SELECT MIN(b), MAX(b) FROM tt")), (std::vector<std::string>{"-02:00:00", "100:00:00"}));
  EXPECT_EQ(rows_of(run(b.s, "SELECT v FROM tt ORDER BY v")), (Rows{{"NULL"}, {"-1:"}, {"-2:"}, {"10:"}, {"9:"}}));
}

// VALUES() means something only in ON DUPLICATE KEY UPDATE, and is NULL
// anywhere else (the manual's "Miscellaneous Functions").
TEST(ExecSession, ValuesOutsideAnUpsertIsNull) {
  TableBed b;
  EXPECT_EQ(refusal(b.s, "CREATE TABLE ct (a VARCHAR(5), n INT)").code, 0);
  EXPECT_EQ(refusal(b.s, "INSERT INTO ct VALUES ('b', 1)").code, 0);
  EXPECT_EQ(row(run(b.s, "SELECT VALUES(a), VALUES(n) IS NULL FROM ct")), (std::vector<std::string>{"NULL", "1"}));
  b.expect_refused("SELECT VALUES(nope) FROM ct", 1054, "42S22", "Unknown column 'nope' in 'field list'");
}

// A user variable set to NULL keeps the collation it had; a new one is
// binary (MySQL 8.4 observed).
TEST(ExecSession, AVariableSetToNullKeepsItsCollation) {
  auto s = make();
  run(s, "SET @s = 'a' COLLATE utf8mb4_bin, @fresh = NULL");
  EXPECT_EQ(row(run(s, "SELECT COLLATION(@s), COLLATION(@fresh)")), (std::vector<std::string>{"utf8mb4_bin", "binary"}));
  run(s, "SET @s = NULL");
  EXPECT_EQ(row(run(s, "SELECT @s IS NULL, COLLATION(@s)")), (std::vector<std::string>{"1", "utf8mb4_bin"}));
}

// NULLIF, IF and CASE nested deeply, read as text, are answered at once: no
// level evaluates its argument's nest twice over.
TEST(ExecSession, FlowControlReadAsTextNestsDeeply) {
  for (const std::string shape : {"NULLIF(", "IF(1, ", "CASE WHEN 1 THEN "}) {
    std::string sql = "SELECT CONCAT(";
    for (int i = 0; i < 40; ++i) sql += shape;
    sql += "7";
    for (int i = 0; i < 40; ++i) sql += shape == "CASE WHEN 1 THEN " ? " END" : ", 1)";
    auto s = make();
    EXPECT_EQ(row(run(s, sql + ")")), std::vector<std::string>{"7"}) << shape;
  }
}

// A statement is untrusted input: subqueries 24 deep are answered at once,
// where a level that typed or ran its own more than once would double the
// work each time and never finish.
TEST(ExecSession, SubqueriesNestDeeply) {
  struct Nesting {
    std::string before, after;
    // What each level puts behind the innermost 'a'; or the value itself.
    std::string adds, gives;
  };
  const Nesting nestings[] = {
      {"CONCAT((SELECT ", "), 'b')", "b", ""},
      {"(SELECT MAX(", "))", "", "a"},
      {"(SELECT 'a' HAVING MAX(", ") = 'a')", "", "a"},
      {"(SELECT CONCAT(MIN(", "), 'b'))", "b", ""},
      {"(SELECT MAX(x) FROM (SELECT 'a' x) d GROUP BY ", ")", "", "a"},
      {"(SELECT x FROM (SELECT ", " x) d)", "", "a"},
      {"(SELECT CONCAT(", ", x) FROM (SELECT 'b' x) d)", "b", ""},
      {"(SELECT CONCAT(", ", x, y) FROM (SELECT 'b' x) d JOIN (SELECT 'c' y) e)", "bc", ""},
      {"(SELECT x FROM (SELECT 'a' x) d WHERE ", " = 'a')", "", "a"},
      {"(SELECT x FROM (SELECT 'a' x) d ORDER BY ", ")", "", "a"},
      {"(SELECT ", " UNION SELECT NULL LIMIT 1)", "", "a"},
      // 'a' is a match (1), then 'a' beside 1 is not (0), then beside 0 is.
      {"(('a', 1) IN (SELECT ", ", 1))", "", "0"},
  };
  for (const auto& shape : nestings) {
    std::string sql = "SELECT ", value = shape.gives.empty() ? "a" : shape.gives;
    for (int i = 0; i < 24; ++i) sql += shape.before;
    sql += "'a'";
    for (int i = 0; i < 24; ++i) {
      sql += shape.after;
      value += shape.adds;
    }
    auto s = make();
    EXPECT_EQ(row(run(s, sql)), std::vector<std::string>{value}) << shape.before;
  }
}

// A session whose commits the test decides, beside one of the same node that
// runs its own to their end (TODO/2026-12-24-storage-design.md, "The session's
// wait for a commit").
struct CommitBed : TableBed {
  Session raw{registry(), node, rows, wall(), SessionInfo{"root", "10.0.0.3", 9}};
  CommitBed() {
    run(s, "CREATE TABLE t (a INT PRIMARY KEY)");
    ask("USE pt");
  }
  Outcome ask(const std::string& sql) { return raw.execute(raw.parse(sql)); }
  bool waits(const std::string& sql) {
    try {
      ask(sql);
    } catch (const CommitNeeded&) {
      return true;
    }
    return false;
  }
  std::optional<Outcome> decide() {
    const auto t = raw.take_commit();
    EXPECT_TRUE(rows.commit(*t));
    return raw.commit_answered(txn::Commits::Answer::committed);
  }
  // Not committed after all: rolled back, the session told `answer`.
  Refusal lose(txn::Commits::Answer answer, const std::string& why = {}) {
    const auto t = raw.take_commit();
    rows.rollback(*t);
    try {
      raw.commit_answered(answer, why);
    } catch (const SqlError& e) {
      return {e.code(), e.sqlstate(), e.what()};
    }
    return {};
  }
  // The rows of t as the other session sees them.
  std::string seen() { return row(run(s, "SELECT COUNT(*) FROM t")).at(0); }
};
// The table t is there and its rows are not read yet.
struct UnreadBed : CommitBed {
  txn::TableId id = node.table({"pt", "t"})->id;
  UnreadBed() {
    run(s, "CREATE TABLE other (a INT PRIMARY KEY)");
    rows.drop_table(id);
    rows.mark_unread(id);
  }
  void read() { EXPECT_TRUE(rows.open_table(id, rows.marking(id).value_or(0), {{id, "k1", 7, txn::Row{"1"}, {}}, {id, "k2", 7, txn::Row{"2"}, {}}}, {}, {})); }
  bool unread(const std::string& sql) {
    try {
      ask(sql);
    } catch (const txn::TableUnread& e) {
      EXPECT_EQ(e.table(), id);
      return true;
    } catch (const CommitNeeded&) {
      raw.take_commit();
    }
    return false;
  }
};

TEST(ExecSessionUnread, EveryStatementThatNeedsTheRowsWaitsForThem) {
  UnreadBed b;
  for (const char* sql : {"SELECT * FROM t", "SELECT * FROM t FOR UPDATE", "SELECT o.a FROM other o LEFT JOIN t ON o.a = t.a",
                          "SELECT (SELECT COUNT(*) FROM t)", "INSERT INTO t VALUES (1)", "REPLACE INTO t VALUES (1)", "INSERT INTO other SELECT a FROM t",
                          "UPDATE t SET a = 5", "DELETE FROM t", "SHOW CREATE TABLE t"})
    EXPECT_TRUE(b.unread(sql)) << sql;
}

// Another node may write: what a statement is short of is drawn, and it runs again.
struct DrawBed : CommitBed {
  DrawBed() {
    run(s, "CREATE TABLE g (id INT PRIMARY KEY AUTO_INCREMENT, v INT)");
    run(s, "CREATE TABLE h (v INT)");
    std::string many = "INSERT INTO t VALUES (0)";
    for (int i = 1; i < 40; ++i) many += ", (" + std::to_string(i) + ")";
    run(s, many);
    rows.draw_values();
  }
  // How often `sql` was short of values before it was done.
  size_t draws(const std::string& sql) {
    for (size_t drawn = 0; drawn < 10; ++drawn) {
      try {
        ask(sql);
        return drawn;
      } catch (const CommitNeeded&) {
        decide();
        return drawn;
      } catch (const txn::TableUnread& e) {
        const auto draw = rows.wanted(e.table());
        if (!draw) break;
        auto& next = counters[e.table()];
        const txn::Store::Counters first{e.table(), std::max(next.next_auto, draw->at_least.next_auto), std::max(next.next_row_id, draw->at_least.next_row_id)};
        next = {e.table(), first.next_auto + draw->autos, first.next_row_id + draw->row_ids};
        rows.drawn(e.table(), *draw, first);
      }
    }
    ADD_FAILURE() << sql << " is short of values for ever";
    return 0;
  }
  // What the agreement would hold.
  std::map<txn::TableId, txn::Store::Counters> counters;
};

// However many rows it writes, and it leaves nothing of the run that was cut short.
TEST(ExecSessionUnread, AStatementIsShortOfValuesOnce) {
  DrawBed b;
  EXPECT_EQ(b.draws("INSERT INTO g (v) VALUES (1), (2), (3)"), 1u);
  EXPECT_EQ(row(run(b.s, "SELECT COUNT(*), MIN(id), MAX(id) FROM g")), (std::vector<std::string>{"3", "1", "3"}));
  EXPECT_EQ(b.draws("INSERT INTO g (v) VALUES (4)"), 0u);
  EXPECT_EQ(b.draws("INSERT INTO g (v) SELECT a FROM t"), 1u);
  EXPECT_EQ(row(run(b.s, "SELECT COUNT(*), COUNT(DISTINCT id), MIN(id) FROM g")), (std::vector<std::string>{"44", "44", "1"}));
  EXPECT_EQ(b.draws("INSERT INTO h SELECT a FROM t"), 1u);
  EXPECT_EQ(b.draws("INSERT INTO h VALUES (1)"), 0u);
  EXPECT_EQ(b.draws("INSERT INTO h SELECT a FROM t"), 1u);
  EXPECT_EQ(row(run(b.s, "SELECT COUNT(*) FROM h")), std::vector<std::string>{"81"});
}

TEST(ExecSessionUnread, WhatNeedsNoRowsWaitsForNone) {
  UnreadBed b;
  for (const char* sql : {"SELECT * FROM other", "SHOW TABLES", "SHOW COLUMNS FROM t", "SELECT TABLE_NAME FROM information_schema.TABLES"})
    EXPECT_FALSE(b.unread(sql)) << sql;
  EXPECT_EQ(b.raw.prepare(b.raw.parse("SELECT a FROM t WHERE a = ?", true)).columns.size(), 1u);
  EXPECT_FALSE(b.unread("DROP TABLE t"));
}

// Run again, it finds everything as it was the first time.
TEST(ExecSessionUnread, AStatementThatMetAnUnreadTableLeavesNothingBehind) {
  UnreadBed b;
  b.ask("SET @n = 1");
  b.ask("SELECT CAST('x' AS SIGNED)");
  EXPECT_TRUE(b.unread("SELECT * FROM t"));
  EXPECT_EQ(row(b.ask("SELECT @@warning_count")), std::vector<std::string>{"1"});
  EXPECT_TRUE(b.unread("SET @n = @n + 1, @m = (SELECT COUNT(*) FROM t)"));
  EXPECT_EQ(row(b.ask("SELECT @n, @m IS NULL")), (std::vector<std::string>{"1", "1"}));
  b.read();
  b.ask("SET @n = @n + 1, @m = (SELECT COUNT(*) FROM t)");
  EXPECT_EQ(row(b.ask("SELECT @n, @m")), (std::vector<std::string>{"2", "2"}));
}

TEST(ExecSessionUnread, SetTransactionStaysForTheStatementRunAgain) {
  UnreadBed b;
  b.ask("SET TRANSACTION READ ONLY");
  EXPECT_TRUE(b.unread("SELECT * FROM t"));
  try {
    b.ask("INSERT INTO other VALUES (1)");
    ADD_FAILURE() << "SET TRANSACTION was used up";
  } catch (const SqlError& e) {
    EXPECT_EQ(e.code(), 1792);
  } catch (const CommitNeeded&) {
    ADD_FAILURE() << "SET TRANSACTION was used up";
  }
}

// The transaction and its snapshot go on, and see the table.
TEST(ExecSessionUnread, ATransactionGoesOnWithATableReadLate) {
  UnreadBed b;
  b.ask("BEGIN");
  b.ask("INSERT INTO other VALUES (1)");
  b.ask("SELECT * FROM other");
  EXPECT_TRUE(b.unread("SELECT COUNT(*) FROM t"));
  b.read();
  EXPECT_EQ(row(b.ask("SELECT COUNT(*) FROM t")), std::vector<std::string>{"2"});
  EXPECT_EQ(row(b.ask("SELECT COUNT(*) FROM other")), std::vector<std::string>{"1"});
  EXPECT_TRUE(b.waits("COMMIT"));
  b.decide();
}

// What it read of the table may be gone: the whole of it is rolled back, as a
// deadlock's victim is, and the client runs it again.
TEST(ExecSessionUnread, ATransactionThatReadAForgottenTableIsRolledBackAtItsNextUse) {
  UnreadBed b;
  b.read();
  b.ask("BEGIN");
  b.ask("INSERT INTO other VALUES (1)");
  b.ask("SELECT * FROM t");
  b.rows.forget_table(b.id);
  try {
    b.ask("SELECT * FROM t");
    ADD_FAILURE() << "not refused";
  } catch (const SqlError& e) {
    EXPECT_EQ(e.code(), 1213);
    EXPECT_EQ(e.sqlstate(), "40001");
  }
  EXPECT_EQ(row(b.ask("SHOW WARNINGS")).at(1), "1213");
  EXPECT_EQ(row(b.ask("SELECT COUNT(*) FROM other")), std::vector<std::string>{"0"});
  // No transaction is open: this one is its own, and the table is read first.
  EXPECT_TRUE(b.waits("INSERT INTO other VALUES (1)"));
  b.decide();
  EXPECT_TRUE(b.unread("SELECT * FROM t"));
}

TEST(ExecSessionUnread, ATransactionThatOnlyReadAForgottenTableIsRefusedAtCommit) {
  UnreadBed b;
  b.read();
  b.ask("BEGIN");
  b.ask("SELECT * FROM t");
  b.rows.forget_table(b.id);
  try {
    b.ask("COMMIT");
    ADD_FAILURE() << "not refused";
  } catch (const SqlError& e) {
    EXPECT_EQ(e.code(), 1213);
  }
}

// Prepared again, it finds the diagnostics as they were the first time.
TEST(ExecSessionUnread, APreparedStatementThatMetAnUnreadCatalogLeavesNothingBehind) {
  UnreadBed b;
  b.ask("SELECT CAST('x' AS SIGNED)");
  test::Forgotten catalog(b.rows, catalog::catalog_table);
  EXPECT_THROW(b.raw.prepare(b.raw.parse("SELECT a FROM other", true)), txn::TableUnread);
  catalog.read_again();
  EXPECT_EQ(row(b.ask("SELECT @@warning_count")), std::vector<std::string>{"1"});
  EXPECT_EQ(b.raw.prepare(b.raw.parse("SELECT a FROM other", true)).columns.size(), 1u);
}

// By a name that needs no catalog. Nor does a table's: it goes by its number while
// the catalog that names it is not there to ask.
TEST(ExecSessionUnread, ACatalogThatCannotBeReadIsAnsweredByName) {
  UnreadBed b;
  const test::Forgotten catalog(b.rows, catalog::catalog_table);
  const auto lost = b.raw.table_not_read(catalog::catalog_table, txn::Tables::Answer::lost, "");
  EXPECT_EQ(lost.code(), 1812);
  EXPECT_STREQ(lost.what(), "Tablespace is missing for table `mysql`.`tables`.");
  const auto away = b.raw.table_not_read(catalog::catalog_table, txn::Tables::Answer::unavailable, "no majority");
  EXPECT_EQ(away.code(), 1297);
  EXPECT_STREQ(away.what(), "Got temporary error 1 'the catalog cannot be read now (no majority)' from Kvasir");
  EXPECT_EQ(b.raw.table_not_read(b.id, txn::Tables::Answer::lost, "").what(), "Tablespace is missing for table " + b.id.text() + ".");
}

TEST(ExecSessionUnread, ATableThatCannotBeReadIsAnsweredByName) {
  UnreadBed b;
  EXPECT_TRUE(b.unread("SELECT * FROM t"));
  const auto lost = b.raw.table_not_read(b.id, txn::Tables::Answer::lost, "");
  EXPECT_EQ(lost.code(), 1812);
  EXPECT_EQ(lost.sqlstate(), "HY000");
  EXPECT_STREQ(lost.what(), "Tablespace is missing for table `pt`.`t`.");
  EXPECT_EQ(row(b.ask("SHOW WARNINGS")), (std::vector<std::string>{"Error", "1812", "Tablespace is missing for table `pt`.`t`."}));
  const auto away = b.raw.table_not_read(b.id, txn::Tables::Answer::unavailable, "no majority");
  EXPECT_EQ(away.code(), 1297);
  EXPECT_STREQ(away.what(), "Got temporary error 1 'the rows of `pt`.`t` cannot be read now (no majority)' from Kvasir");
}

TEST(ExecSessionCommit, AWriteIsAnsweredAndSeenOnlyOnceItIsDecided) {
  CommitBed b;
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1), (2)"));
  EXPECT_EQ(b.seen(), "0");
  const auto o = b.decide();
  ASSERT_TRUE(o);
  EXPECT_EQ(o->affected_rows, 2u);
  EXPECT_EQ(o->info, "Records: 2  Duplicates: 0  Warnings: 0");
  EXPECT_EQ(b.seen(), "2");
  EXPECT_EQ(row(b.ask("SELECT ROW_COUNT()")), (std::vector<std::string>{"2"}));
}

// The cluster's reason is a person's to read, and MySQL's messages end at 512
// bytes: a long one is cut, never inside a character.
TEST(ExecSessionCommit, AnUnavailableCommitSaysWhy) {
  const auto told = [](const std::string& why) {
    CommitBed b;
    EXPECT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
    const auto refused = b.lose(txn::Commits::Answer::unavailable, why);
    EXPECT_EQ(refused.code, 1180);
    // SHOW WARNINGS gives the same words.
    EXPECT_EQ(row(b.ask("SHOW WARNINGS")).at(2), refused.message);
    return refused.message;
  };
  const std::string before = "Got error 1 - 'The transaction was rolled back: the cluster could not commit it", after = "' during COMMIT";
  EXPECT_EQ(told(""), before + after);
  EXPECT_EQ(told("no majority"), before + " (no majority)" + after);
  EXPECT_EQ(told(std::string(200, 'x')), before + " (" + std::string(200, 'x') + ")" + after);
  EXPECT_EQ(told(std::string(201, 'x')), before + " (" + std::string(200, 'x') + "...)" + after);
  EXPECT_EQ(told(std::string(199, 'x') + "\xc3\xa9"), before + " (" + std::string(199, 'x') + "...)" + after);
}

// MySQL's own answer keeps MySQL's words, whatever came with it.
TEST(ExecSessionCommit, ARefusedCommitKeepsMySqlsWords) {
  CommitBed b;
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  EXPECT_EQ(b.lose(txn::Commits::Answer::refused, "no majority").message, "Deadlock found when trying to get lock; try restarting transaction");
}

TEST(ExecSessionCommit, WhatWroteNothingDoesNotWait) {
  CommitBed b;
  EXPECT_FALSE(b.waits("SELECT a FROM t"));
  EXPECT_FALSE(b.waits("UPDATE t SET a = 5 WHERE a = 4"));
  EXPECT_FALSE(b.waits("BEGIN"));
  EXPECT_FALSE(b.waits("SELECT a FROM t"));
  EXPECT_FALSE(b.waits("COMMIT"));
  EXPECT_FALSE(b.waits("BEGIN"));
  EXPECT_FALSE(b.waits("INSERT INTO t VALUES (1)"));
  EXPECT_FALSE(b.waits("ROLLBACK"));
  EXPECT_EQ(b.seen(), "0");
}

TEST(ExecSessionCommit, CommitWaitsAndTheTransactionIsOver) {
  CommitBed b;
  b.ask("BEGIN");
  b.ask("INSERT INTO t VALUES (1)");
  EXPECT_TRUE(b.raw.in_transaction());
  ASSERT_TRUE(b.waits("COMMIT"));
  EXPECT_EQ(b.seen(), "0");
  EXPECT_TRUE(b.decide());
  EXPECT_FALSE(b.raw.in_transaction());
  EXPECT_EQ(b.seen(), "1");
}

// The statement ran before its commit was handed over: it is not run again.
TEST(ExecSessionCommit, SetAutocommitRunsOnce) {
  CommitBed b;
  b.ask("SET autocommit = 0, @a = 1");
  b.ask("INSERT INTO t VALUES (1)");
  ASSERT_TRUE(b.waits("SET @a = @a + 1, autocommit = 1"));
  EXPECT_TRUE(b.decide());
  EXPECT_EQ(row(b.ask("SELECT @a, @@autocommit")), (std::vector<std::string>{"2", "1"}));
  EXPECT_EQ(b.seen(), "1");
}

// BEGIN and DDL commit what came before them, and begin only then.
TEST(ExecSessionCommit, WhatCommitsFirstRunsAfterwards) {
  for (const std::string sql : {"BEGIN", "CREATE TABLE u (a INT)"}) {
    SCOPED_TRACE(sql);
    CommitBed b;
    b.ask("BEGIN");
    b.ask("INSERT INTO t VALUES (1)");
    ASSERT_TRUE(b.waits(sql));
    EXPECT_FALSE(b.node.table({"pt", "u"}));
    EXPECT_FALSE(b.decide());
    EXPECT_EQ(b.seen(), "1");
    // DDL is a commit of its own, waited for in its turn.
    ASSERT_EQ(b.waits(sql), sql != "BEGIN");
    EXPECT_FALSE(b.node.table({"pt", "u"}));
    if (sql != "BEGIN") {
      EXPECT_TRUE(b.decide());
    }
    EXPECT_EQ(b.raw.in_transaction(), sql == "BEGIN");
    EXPECT_EQ(b.node.table({"pt", "u"}).has_value(), sql != "BEGIN");
  }
}

// Refused is MySQL's deadlock error, all of it rolled back; one that cannot be
// told is its own error, never a success or a plain failure.
TEST(ExecSessionCommit, ACommitThatDidNotHappenIsAnError) {
  CommitBed b;
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  auto r = b.lose(txn::Commits::Answer::refused);
  EXPECT_EQ(r.code, 1213);
  EXPECT_EQ(r.sqlstate, "40001");
  EXPECT_EQ(r.message, "Deadlock found when trying to get lock; try restarting transaction");
  EXPECT_EQ(row(b.ask("SHOW WARNINGS")).at(1), "1213");
  EXPECT_EQ(b.seen(), "0");

  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  r = b.lose(txn::Commits::Answer::unknown);
  EXPECT_EQ(r.code, 1180);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_EQ(row(b.ask("SHOW WARNINGS")).at(1), "1180");

  // Too wide is told apart from both: not to be run again, and not in doubt.
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  const std::string in_doubt = r.message;
  r = b.lose(txn::Commits::Answer::too_many_ranges);
  EXPECT_EQ(r.code, 1180);
  EXPECT_NE(r.message, in_doubt);

  // Nor is one the cluster could not take a deadlock: run again at once, it
  // would be refused again for as long as the majority is away.
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  const std::string too_wide = r.message;
  r = b.lose(txn::Commits::Answer::unavailable);
  EXPECT_EQ(r.code, 1180);
  EXPECT_EQ(r.sqlstate, "HY000");
  EXPECT_NE(r.message, in_doubt);
  EXPECT_NE(r.message, too_wide);
  EXPECT_EQ(b.seen(), "0");

  // One that was to run afterwards does not.
  b.ask("BEGIN");
  b.ask("INSERT INTO t VALUES (1)");
  ASSERT_TRUE(b.waits("CREATE TABLE u (a INT)"));
  EXPECT_EQ(b.lose(txn::Commits::Answer::refused).code, 1213);
  EXPECT_EQ(row(b.ask("SHOW WARNINGS")).at(1), "1213");
  EXPECT_FALSE(b.node.table({"pt", "u"}));
  EXPECT_FALSE(b.raw.in_transaction());
}

TEST(ExecSessionCommit, NothingRunsBeforeTheAnswer) {
  CommitBed b;
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  EXPECT_THROW(b.ask("SELECT 1"), std::logic_error);
  EXPECT_TRUE(b.decide());
  EXPECT_FALSE(b.waits("SELECT 1"));
}

// Each DDL statement is one commit: nothing of it is seen before, and nothing
// at all when it is refused, its session's current database included.
TEST(ExecSessionCommit, ADefinitionComesWithItsCommit) {
  CommitBed b;
  run(b.s, "INSERT INTO t VALUES (1)");
  const auto was = b.node.table({"pt", "t"})->id;
  const auto database = [&] { return row(b.ask("SELECT DATABASE(), @@character_set_database")); };
  const auto before = database();
  for (const std::string sql :
       {"CREATE DATABASE other", "CREATE TABLE u (a INT)", "ALTER DATABASE pt CHARACTER SET latin1", "TRUNCATE TABLE t", "DROP TABLE t", "DROP DATABASE pt"}) {
    SCOPED_TRACE(sql);
    ASSERT_TRUE(b.waits(sql));
    EXPECT_EQ(b.lose(txn::Commits::Answer::refused).code, 1213);
    EXPECT_EQ(b.node.database_names(), std::vector<std::string>{"pt"});
    EXPECT_EQ(b.node.table_names("pt"), std::vector<std::string>{"t"});
    EXPECT_EQ(b.node.table({"pt", "t"})->id, was);
    EXPECT_EQ(b.seen(), "1");
    EXPECT_EQ(database(), before);
  }
  ASSERT_TRUE(b.waits("ALTER DATABASE pt CHARACTER SET latin1"));
  EXPECT_TRUE(b.decide());
  EXPECT_EQ(database(), (std::vector<std::string>{"pt", "latin1"}));
  ASSERT_TRUE(b.waits("TRUNCATE TABLE t"));
  EXPECT_EQ(b.seen(), "1");
  EXPECT_TRUE(b.decide());
  EXPECT_EQ(b.seen(), "0");
  ASSERT_TRUE(b.waits("DROP DATABASE pt"));
  EXPECT_EQ(b.seen(), "0");
  const auto dropped = b.decide();
  ASSERT_TRUE(dropped);
  EXPECT_EQ(dropped->affected_rows, 1u);
  EXPECT_FALSE(b.node.database("pt"));
  EXPECT_EQ(row(b.ask("SELECT DATABASE() IS NULL")), std::vector<std::string>{"1"});
}

// IF EXISTS and IF NOT EXISTS with nothing to do commit nothing, and leave no
// lock behind.
TEST(ExecSessionCommit, ADefinitionWithNothingToDoDoesNotWait) {
  CommitBed b;
  for (const std::string sql :
       {"CREATE DATABASE IF NOT EXISTS pt", "CREATE TABLE IF NOT EXISTS t (a INT)", "DROP TABLE IF EXISTS u", "DROP DATABASE IF EXISTS other"}) {
    SCOPED_TRACE(sql);
    EXPECT_FALSE(b.waits(sql));
    EXPECT_EQ(row(b.ask("SHOW COUNT(*) WARNINGS")), std::vector<std::string>{"1"});
  }
  run(b.s, "CREATE TABLE u (a INT)");
  run(b.s, "CREATE DATABASE other");
  run(b.s, "DROP DATABASE pt");
}

// Two sessions defining one name: the second waits for the first's commit, and
// finds what it left.
TEST(ExecSessionCommit, ADefinitionWaitsForAnothersCommit) {
  CommitBed b;
  ASSERT_TRUE(b.waits("CREATE TABLE u (a INT)"));
  EXPECT_THROW(run(b.s, "CREATE TABLE u (b INT)"), LockWaitNeeded);
  EXPECT_THROW(run(b.s, "DROP DATABASE pt"), LockWaitNeeded);
  EXPECT_TRUE(b.decide());
  EXPECT_EQ(refusal(b.s, "CREATE TABLE u (b INT)").code, 1050);
  ASSERT_TRUE(b.waits("DROP TABLE u"));
  EXPECT_THROW(run(b.s, "CREATE TABLE u (b INT)"), LockWaitNeeded);
  EXPECT_TRUE(b.decide());
  run(b.s, "CREATE TABLE u (b INT)");
  EXPECT_EQ(b.node.table({"pt", "u"})->columns.at(0).name, "b");
  ASSERT_TRUE(b.waits("CREATE DATABASE other"));
  EXPECT_THROW(run(b.s, "ALTER DATABASE other COLLATE latin1_bin"), LockWaitNeeded);
  EXPECT_THROW(run(b.s, "CREATE TABLE other.v (a INT)"), LockWaitNeeded);
  EXPECT_TRUE(b.decide());
  run(b.s, "ALTER DATABASE other COLLATE latin1_bin");
  EXPECT_EQ(b.node.database("other")->collation, "latin1_bin");
}

// The manual, lock_wait_timeout: the wait for a definition's lock, a year
// unless set, apart from innodb_lock_wait_timeout, a row's. Values out of range
// are clamped with 1292 (observed).
TEST(ExecSessionCommit, ADefinitionWaitsByItsOwnTimeout) {
  CommitBed b;
  const auto limit = [&](const std::string& sql) {
    try {
      run(b.s, sql);
    } catch (const LockWaitNeeded& wait) {
      return b.s.lock_wait_timeout(wait);
    }
    ADD_FAILURE() << "did not wait: " << sql;
    return uint64_t{0};
  };
  EXPECT_EQ(row(b.ask("SELECT @@lock_wait_timeout")), std::vector<std::string>{"31536000"});
  ASSERT_TRUE(b.waits("CREATE TABLE u (a INT)"));
  EXPECT_EQ(limit("CREATE TABLE u (b INT)"), 31536000u);
  run(b.s, "SET innodb_lock_wait_timeout = 7");
  run(b.s, "SET lock_wait_timeout = 3");
  EXPECT_EQ(limit("DROP DATABASE pt"), 3u);
  run(b.s, "SET lock_wait_timeout = 0");
  EXPECT_EQ(limit("DROP DATABASE pt"), 1u);
  EXPECT_TRUE(b.decide());
  ASSERT_TRUE(b.waits("INSERT INTO t VALUES (1)"));
  EXPECT_EQ(limit("INSERT INTO t VALUES (1)"), 7u);
  EXPECT_TRUE(b.decide());
}

TEST(ExecSessionCommit, ASessionThatEndsWithItsCommitUntakenFreesItsLocks) {
  TableBed b;
  run(b.s, "CREATE TABLE t (a INT PRIMARY KEY)");
  {
    Session gone(registry(), b.node, b.rows, wall(), SessionInfo{"root", "10.0.0.3", 9});
    EXPECT_THROW(gone.execute(gone.parse("INSERT INTO pt.t VALUES (1)")), CommitNeeded);
    EXPECT_THROW(run(b.s, "INSERT INTO t VALUES (1)"), LockWaitNeeded);
  }
  EXPECT_EQ(run(b.s, "INSERT INTO t VALUES (1)").affected_rows, 1u);
}

}  // namespace
}  // namespace kvasir::exec
