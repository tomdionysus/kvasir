//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// Every expected type, length, decimals, flags, value, warning and error
// here was observed on MySQL 8.4.13 (Oracle's container on node-b,
// 2026-11-15) with a utf8mb4 client and `mysql --column-type-info`: the
// MySQL 8.4 manual's "Numeric Literals", "Precision Math", "Type Conversion
// in Expression Evaluation", "Arithmetic Operators", "Bit Functions and
// Operators", "Comparison Functions and Operators" and "Logical Operators",
// as the server applies them.

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/exec/expression.h"
#include "kvasir/protocol/types.h"
#include "kvasir/sql/parser.h"

namespace kvasir::exec {
namespace {

std::string type_name(uint8_t t) {
  namespace f = protocol::field_type;
  switch (t) {
    case f::longlong:
      return "LONGLONG";
    case f::newdecimal:
      return "NEWDECIMAL";
    case f::double_:
      return "DOUBLE";
    case f::var_string:
      return "VAR_STRING";
    case f::null:
      return "NULL";
    case f::long_blob:
      return "LONG_BLOB";
    default:
      return "type " + std::to_string(t);
  }
}

// As the mysql client lists them.
std::string flag_names(uint16_t flags) {
  namespace c = protocol::column_flag;
  std::string out;
  const auto add = [&](uint16_t bit, const char* name) {
    if (flags & bit) out += std::string(out.empty() ? "" : " ") + name;
  };
  add(c::not_null, "NOT_NULL");
  add(c::unsigned_, "UNSIGNED");
  add(c::binary, "BINARY");
  add(c::num, "NUM");
  return out;
}

struct Case {
  std::string sql;
  std::string type;
  uint16_t collation;
  uint32_t length;
  int decimals;
  std::string flags;
  std::string value;  // as the text protocol carries it; "NULL" for NULL
};

sql::Statement select(const std::string& sql) { return std::move(sql::parse("SELECT " + sql).at(0)); }

void check(const std::vector<Case>& cases) {
  for (const auto& c : cases) {
    SCOPED_TRACE(c.sql);
    const auto statement = select(c.sql);
    const auto& expr = *statement.select.items.at(0).expr;
    Evaluator evaluator;
    // As a utf8mb4 client is told it, which is what was observed.
    const auto own = evaluator.type(expr);
    const auto type = reported(own, protocol::collation::utf8mb4_0900_ai_ci);
    EXPECT_EQ(type_name(type.field_type), c.type);
    EXPECT_EQ(type.collation, c.collation);
    EXPECT_EQ(type.length, c.length);
    EXPECT_EQ(type.decimals, c.decimals);
    EXPECT_EQ(flag_names(type.flags), c.flags);
    const auto text = to_text(evaluator.value(expr), own);
    EXPECT_EQ(text.value_or("NULL"), c.value);
  }
}

// The user variables @v, a string, and @i, an integer, counting how often
// either's type or value is asked for.
class CountedVariable final : public VariableSource {
 public:
  ResultType system_type(const std::string&, const std::string&) const override { return {}; }
  Value system_value(const std::string&, const std::string&) const override { return {}; }
  ResultType user_type(const std::string& name) const override {
    ++asked;
    if (name == "i") return integer_type(4, false, false);
    ResultType t;
    t.field_type = protocol::field_type::var_string;
    t.collation = protocol::collation::utf8mb4_0900_ai_ci;
    t.length = 40;
    t.decimals = protocol::not_fixed_decimals;
    return t;
  }
  Value user_value(const std::string& name) const override {
    ++asked;
    if (name == "i") return int64_t{2024};
    return std::string("2024");
  }
  bool session_function(const std::string&, ResultType&, Value&) const override { return false; }
  mutable uint64_t asked = 0;
};

// Subqueries of one item and no table, each typed and run by an evaluator of
// its own, as the session does.
class NestedQueries final : public QuerySource {
 public:
  explicit NestedQueries(const EvalSettings& settings) : _settings(settings) {}
  std::vector<QueryColumn> query_columns(const sql::Select& query, const ColumnSource*) override {
    const Evaluator evaluator(_settings);
    return {{evaluator.type(*query.items.at(0).expr), evaluator.text_operand(*query.items.at(0).expr)}};
  }
  std::vector<std::vector<Value>> query_rows(const sql::Select& query, const ColumnSource*) override {
    Evaluator evaluator(_settings);
    evaluator.type(*query.items.at(0).expr);
    return {{evaluator.value(*query.items.at(0).expr)}};
  }

 private:
  const EvalSettings& _settings;
};

// A statement is untrusted input: what it costs to type and to evaluate grows
// with its length, not as a power of how deeply its calls nest (the parser
// takes 200 deep). Twice the depth may ask for the innermost operand about
// twice as often; a call that types its argument twice at every level asks 16
// times as often.
TEST(ExecExpression, NestingCostsNoMoreThanItsDepth) {
  const std::vector<std::pair<std::string, std::string>> calls = {
      {"COALESCE(", ", 'a')"},
      {"IFNULL(", ", 'a')"},
      {"NULLIF(", ", 'a')"},
      {"IF(1, ", ", 'a')"},
      {"CASE WHEN 1 THEN ", " ELSE 'a' END"},
      {"CASE ", " WHEN 'a' THEN 'b' ELSE 'c' END"},
      {"CONCAT(", ", 'a')"},
      {"CONCAT_WS('-', ", ", 'a')"},
      {"UPPER(", ")"},
      {"LEFT(", ", 3)"},
      {"REPLACE(", ", 'a', 'b')"},
      {"TRIM(", ")"},
      {"HEX(", ")"},
      {"CAST(", " AS CHAR)"},
      {"CONVERT(", " USING utf8mb4)"},
      {"ABS(", ")"},
      {"ROUND(", ", 1)"},
      {"DATE(", ")"},
      {"DATE_ADD(", ", INTERVAL 1 DAY)"},
      {"(", " + 1)"},
      {"(", " = 'a')"},
      {"(", " LIKE 'a')"},
      {"(", " IN ('a', 'b'))"},
      {"(", " BETWEEN 'a' AND 'b')"},
      {"(", " AND 1)"},
      {"(-", ")"},
      {"(", " COLLATE utf8mb4_bin)"},
      {"(SELECT ", ")"},
      {"((SELECT ", ") = 'a')"},
      {"((SELECT ", ") IN ('a', 'b'))"},
      {"(((SELECT ", "), 1) = ('a', 1))"},
      {"CONCAT((SELECT ", "), 'a')"},
      {"COALESCE((SELECT ", "), 'a')"},
  };
  for (const auto& [before, after] : calls) {
    SCOPED_TRACE(before + "..." + after);
    const auto asked = [&, &open = before, &close = after](const char* operand, int depth, bool evaluate) {
      std::string sql = operand;
      for (int i = 0; i < depth; ++i) sql = open + sql + close;
      const auto statement = select(sql);
      const auto& expr = *statement.select.items.at(0).expr;
      CountedVariable variable;
      EvalSettings settings;
      settings.variables = &variable;
      NestedQueries queries(settings);
      settings.queries = &queries;
      Evaluator evaluator(settings);
      if (evaluate)
        evaluator.value(expr);
      else
        evaluator.type(expr);
      return variable.asked;
    };
    for (const char* operand : {"@v", "@i"}) {
      SCOPED_TRACE(operand);
      const auto typed = asked(operand, 4, false), typed_twice_as_deep = asked(operand, 8, false);
      EXPECT_LE(typed_twice_as_deep, 3 * typed) << "typing: " << typed << " at 4 deep, " << typed_twice_as_deep << " at 8";
      const auto valued = asked(operand, 4, true), valued_twice_as_deep = asked(operand, 8, true);
      EXPECT_LE(valued_twice_as_deep, 3 * valued) << "evaluating: " << valued << " at 4 deep, " << valued_twice_as_deep << " at 8";
    }
  }
}

// UPPER(), LOWER(), UCASE() and LCASE() (observed on MySQL 8.4.13,
// 2026-11-20): the argument's string type, a number's text in the
// connection's character set, NULL a binary string of 0, a binary string
// unchanged; Unicode 9.0.0's simple mappings under utf8mb4_0900_ai_ci (ß and
// ﬁ unchanged, ς to Σ, ǅ to Ǆ and ǆ, ı to I, İ to i).
TEST(ExecExpression, CaseFunctions) {
  check({
      {"UPPER('abc')", "VAR_STRING", 255, 12, 31, "", "ABC"},
      {"LOWER('ABC')", "VAR_STRING", 255, 12, 31, "", "abc"},
      {"UCASE('a')", "VAR_STRING", 255, 4, 31, "", "A"},
      {"LCASE('A')", "VAR_STRING", 255, 4, 31, "", "a"},
      {"UPPER(1)", "VAR_STRING", 255, 8, 31, "", "1"},
      {"UPPER(1.5)", "VAR_STRING", 255, 16, 31, "", "1.5"},
      {"UPPER(NULL)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"UPPER(X'61')", "VAR_STRING", 63, 1, 31, "BINARY", "a"},
      {"LOWER(_binary'ABC')", "VAR_STRING", 63, 3, 31, "BINARY", "ABC"},
      {"UPPER('aé')", "VAR_STRING", 255, 8, 31, "", "AÉ"},
      {"UPPER('ßﬁ')", "VAR_STRING", 255, 8, 31, "", "ßﬁ"},
      {"UPPER('ςı')", "VAR_STRING", 255, 8, 31, "", "ΣI"},
      {"LOWER('İΣ')", "VAR_STRING", 255, 8, 31, "", "iσ"},
      {"UPPER('ǅ')", "VAR_STRING", 255, 4, 31, "", "Ǆ"},
      {"LOWER('ǅ')", "VAR_STRING", 255, 4, 31, "", "ǆ"},
  });
}

// Integer literals carry a place for a sign; past BIGINT they are UNSIGNED,
// past BIGINT UNSIGNED, DECIMAL.
TEST(ExecExpression, IntegerLiterals) {
  check({
      {"1", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"-1", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "-1"},
      {"2147483648", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2147483648"},
      {"-2147483648", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "-2147483648"},
      {"9223372036854775807", "LONGLONG", 63, 20, 0, "NOT_NULL BINARY NUM", "9223372036854775807"},
      {"9223372036854775808", "LONGLONG", 63, 19, 0, "NOT_NULL UNSIGNED BINARY NUM", "9223372036854775808"},
      {"-9223372036854775808", "LONGLONG", 63, 20, 0, "NOT_NULL BINARY NUM", "-9223372036854775808"},
      {"18446744073709551615", "LONGLONG", 63, 20, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551615"},
      {"18446744073709551616", "NEWDECIMAL", 63, 21, 0, "NOT_NULL BINARY NUM", "18446744073709551616"},
      {"007", "LONGLONG", 63, 4, 0, "NOT_NULL BINARY NUM", "7"},
      {"TRUE", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"FALSE", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
  });
}

TEST(ExecExpression, DecimalAndDoubleLiterals) {
  check({
      {"1.5", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1.5"},
      {"-1.5", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "-1.5"},
      {".5", "NEWDECIMAL", 63, 3, 1, "NOT_NULL BINARY NUM", "0.5"},
      {"5.", "NEWDECIMAL", 63, 2, 0, "NOT_NULL BINARY NUM", "5"},
      {"1.50", "NEWDECIMAL", 63, 5, 2, "NOT_NULL BINARY NUM", "1.50"},
      {"0.0", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "0.0"},
      {"123456789012345678901234567890.5", "NEWDECIMAL", 63, 33, 1, "NOT_NULL BINARY NUM", "123456789012345678901234567890.5"},
      {"1e3", "DOUBLE", 63, 3, 31, "NOT_NULL BINARY NUM", "1000"},
      {"1.5e-3", "DOUBLE", 63, 6, 31, "NOT_NULL BINARY NUM", "0.0015"},
      {"0.1e1", "DOUBLE", 63, 5, 31, "NOT_NULL BINARY NUM", "1"},
      {"-1e308", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "-1e308"},
  });
}

TEST(ExecExpression, StringHexBitAndNullLiterals) {
  check({
      {"'abc'", "VAR_STRING", 255, 12, 31, "NOT_NULL", "abc"},
      {"''", "VAR_STRING", 255, 0, 31, "NOT_NULL", ""},
      {"_latin1'x'", "VAR_STRING", 255, 4, 31, "NOT_NULL", "x"},
      {"N'n'", "VAR_STRING", 255, 4, 31, "NOT_NULL", "n"},
      // Observed 2026-11-17: a binary string stays one.
      {"_binary'ab'", "VAR_STRING", 63, 2, 31, "NOT_NULL BINARY", "ab"},
      {"0x41", "VAR_STRING", 63, 1, 0, "NOT_NULL UNSIGNED BINARY", "A"},
      {"X'4142'", "VAR_STRING", 63, 2, 0, "NOT_NULL UNSIGNED BINARY", "AB"},
      {"b'1'", "VAR_STRING", 63, 1, 0, "NOT_NULL BINARY", "\x01"},
      {"0b1000001", "VAR_STRING", 63, 1, 0, "NOT_NULL BINARY", "A"},
      {"NULL", "NULL", 63, 0, 0, "BINARY NUM", "NULL"},
  });
}

TEST(ExecExpression, IntegerArithmetic) {
  check({
      {"1+1", "LONGLONG", 63, 3, 0, "NOT_NULL BINARY NUM", "2"},
      {"1-2", "LONGLONG", 63, 3, 0, "NOT_NULL BINARY NUM", "-1"},
      {"2*3", "LONGLONG", 63, 3, 0, "NOT_NULL BINARY NUM", "6"},
      {"7 DIV 2", "LONGLONG", 63, 2, 0, "BINARY NUM", "3"},
      {"7 % 3", "LONGLONG", 63, 2, 0, "BINARY NUM", "1"},
      {"-7 % 3", "LONGLONG", 63, 2, 0, "BINARY NUM", "-1"},
      {"9223372036854775807+0", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "9223372036854775807"},
      {"18446744073709551615-1", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551614"},
  });
}

TEST(ExecExpression, DecimalArithmetic) {
  check({
      {"1.5+2.25", "NEWDECIMAL", 63, 6, 2, "NOT_NULL BINARY NUM", "3.75"},
      {"1.5-2.25", "NEWDECIMAL", 63, 6, 2, "NOT_NULL BINARY NUM", "-0.75"},
      {"1.5*2.25", "NEWDECIMAL", 63, 7, 3, "NOT_NULL BINARY NUM", "3.375"},
      {"1+1.5", "NEWDECIMAL", 63, 5, 1, "NOT_NULL BINARY NUM", "2.5"},
      {"1.5/2.25", "NEWDECIMAL", 63, 10, 5, "BINARY NUM", "0.66667"},
      {"1/3", "NEWDECIMAL", 63, 7, 4, "BINARY NUM", "0.3333"},
      {"10/4", "NEWDECIMAL", 63, 8, 4, "BINARY NUM", "2.5000"},
      {"1/3/3/3", "NEWDECIMAL", 63, 15, 12, "BINARY NUM", "0.037037037000"},
      {"7.5 % 2", "NEWDECIMAL", 63, 4, 1, "BINARY NUM", "1.5"},
      {"7 % 2.5", "NEWDECIMAL", 63, 4, 1, "BINARY NUM", "2.0"},
      {"99999999999999999999999999999999999999999999999999999999999999999 + 1", "NEWDECIMAL", 63, 67, 0, "NOT_NULL BINARY NUM", "1" + std::string(65, '0')},
      {"1.000000000000000000000000000001 * 1.5", "NEWDECIMAL", 63, 35, 30, "NOT_NULL BINARY NUM", "1.500000000000000000000000000002"},
  });
}

TEST(ExecExpression, DoubleArithmetic) {
  check({
      {"1+1e0", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"7e0 % 2", "DOUBLE", 63, 23, 31, "BINARY NUM", "1"},
      {"1/3e0", "DOUBLE", 63, 23, 31, "BINARY NUM", "0.3333333333333333"},
      {"0.1+0.2e0", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "0.30000000000000004"},
  });
}

TEST(ExecExpression, IntegerDivisionOfOtherTypes) {
  check({
      {"5 DIV 2.5", "LONGLONG", 63, 3, 0, "BINARY NUM", "2"},
      {"7.5 DIV 2", "LONGLONG", 63, 2, 0, "BINARY NUM", "3"},
      {"1e0 DIV 2", "LONGLONG", 63, 22, 0, "BINARY NUM", "0"},
  });
}

// A constant negative integer negated becomes DECIMAL, except the literal
// 9223372036854775808, whose negation is BIGINT's least value.
TEST(ExecExpression, Negation) {
  check({
      {"-18446744073709551615", "NEWDECIMAL", 63, 21, 0, "NOT_NULL BINARY NUM", "-18446744073709551615"},
      {"- 9223372036854775808", "LONGLONG", 63, 20, 0, "NOT_NULL BINARY NUM", "-9223372036854775808"},
      {"-(-9223372036854775808)", "NEWDECIMAL", 63, 20, 0, "NOT_NULL BINARY NUM", "9223372036854775808"},
      {"- -1", "NEWDECIMAL", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"-0", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "0"},
      {"-0.0", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "0.0"},
      {"-1e0", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "-1"},
  });
}

TEST(ExecExpression, BitOperations) {
  check({
      {"~0", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551615"},
      {"1|2", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "3"},
      {"6&3", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "2"},
      {"1<<3", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "8"},
      {"5^3", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "6"},
      {"~1.5", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551613"},
      {"1.5 | 0", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "2"},
  });
}

TEST(ExecExpression, ComparisonsAndLogic) {
  check({
      {"1=1", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"1<2", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"1<=>NULL", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"1=NULL", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"NOT 1", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"NOT NULL", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"1 AND 0", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"1 AND NULL", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"0 AND NULL", "LONGLONG", 63, 1, 0, "BINARY NUM", "0"},
      {"1 OR NULL", "LONGLONG", 63, 1, 0, "BINARY NUM", "1"},
      {"NULL OR 0", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"1 XOR 1", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"1 IS NULL", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"NULL IS NULL", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"1 IS TRUE", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"2 IN (1,2)", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"2 BETWEEN 1 AND 3", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
  });
}

TEST(ExecExpression, StringsReadAsNumbers) {
  check({
      {"'1'+1", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"'1.5x'+0", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1.5"},
      {"'abc'*2", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "0"},
      // A binary string by its text, unlike a hex literal (observed
      // 2026-11-17).
      {"_binary'12'+1", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "13"},
  });
  Evaluator evaluator;
  evaluator.value(*select("'1.5x'+0").select.items[0].expr);
  ASSERT_EQ(evaluator.warnings().size(), 1u);
  EXPECT_EQ(evaluator.warnings()[0].level, "Warning");
  EXPECT_EQ(evaluator.warnings()[0].code, 1292);
  EXPECT_EQ(evaluator.warnings()[0].message, "Truncated incorrect DOUBLE value: '1.5x'");
  evaluator.clear_warnings();
  evaluator.value(*select("'1'+1").select.items[0].expr);
  EXPECT_TRUE(evaluator.warnings().empty());
}

TEST(ExecExpression, DivisionByZeroIsNullWithAWarning) {
  check({
      {"1/0", "NEWDECIMAL", 63, 7, 4, "BINARY NUM", "NULL"},
      {"1.5/0", "NEWDECIMAL", 63, 8, 5, "BINARY NUM", "NULL"},
      {"1 DIV 0", "LONGLONG", 63, 2, 0, "BINARY NUM", "NULL"},
      {"1 % 0", "LONGLONG", 63, 2, 0, "BINARY NUM", "NULL"},
      {"1/0e0", "DOUBLE", 63, 23, 31, "BINARY NUM", "NULL"},
  });
  Evaluator evaluator;
  evaluator.value(*select("1/0").select.items[0].expr);
  ASSERT_EQ(evaluator.warnings().size(), 1u);
  EXPECT_EQ(evaluator.warnings()[0].code, 1365);
  EXPECT_EQ(evaluator.warnings()[0].message, "Division by 0");
}

void expect_error(const std::string& sql, uint16_t code, const std::string& sqlstate, const std::string& message) {
  SCOPED_TRACE(sql);
  Evaluator evaluator;
  try {
    const auto statement = select(sql);
    evaluator.value(*statement.select.items.at(0).expr);
    FAIL() << "no error";
  } catch (const SqlError& e) {
    EXPECT_EQ(e.code(), code);
    EXPECT_EQ(e.sqlstate(), sqlstate);
    EXPECT_EQ(std::string(e.what()), message);
  }
}

TEST(ExecExpression, OverflowsAreErrorsNamingTheExpression) {
  expect_error("9223372036854775807+1", 1690, "22003", "BIGINT value is out of range in '(9223372036854775807 + 1)'");
  expect_error("-9223372036854775808 - 1", 1690, "22003", "BIGINT value is out of range in '(-(9223372036854775808) - 1)'");
  expect_error("18446744073709551615 + 1", 1690, "22003", "BIGINT UNSIGNED value is out of range in '(18446744073709551615 + 1)'");
  expect_error("0 - 18446744073709551615", 1690, "22003", "BIGINT UNSIGNED value is out of range in '(0 - 18446744073709551615)'");
  expect_error("1e308*10", 1690, "22003", "DOUBLE value is out of range in '(1e308 * 10)'");
  // A literal as it is held.
  expect_error(std::string(90, '4') + " DIV 1", 1690, "22003", "BIGINT value is out of range in '(" + std::string(65, '9') + " DIV 1)'");
  expect_error("9223372036854775807 + (0001.50 > .5)", 1690, "22003", "BIGINT value is out of range in '(9223372036854775807 + (1.50 > 0.5))'");
}

TEST(ExecExpression, WhatIsNotBuiltIsRefused) {
  Evaluator evaluator;
  const auto refused = [&](const std::string& sql) {
    try {
      evaluator.type(*select(sql).select.items.at(0).expr);
    } catch (const SqlError& e) {
      return e.code();
    }
    return uint16_t{0};
  };
  EXPECT_EQ(refused("'a' REGEXP 'A'"), 1235);
  EXPECT_EQ(refused("SOUNDEX('a')"), 1235);
  EXPECT_EQ(refused("a"), 1054);
  // A character set Kvasir does not yet compare in.
  EXPECT_EQ(refused("_latin2'a' = 'A'"), 1235);
  EXPECT_EQ(refused("_latin1'a' = 'A'"), 0);
  EXPECT_EQ(refused("N'a' = 'A'"), 0);
}

// Observed on MySQL 8.4.13, 2026-11-16 (ruling 32): a literal compares under
// collation_connection; a binary string on either side compares bytes.
TEST(ExecExpression, StringsCompareUnderTheConnectionsCollation) {
  check({
      {"'a' = 'A'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'a' < 'b'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'B' > 'a'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'a' != 'á'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"'a' <=> 'A'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'a' = 'a '", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"'a' IN ('A','b')", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'b' BETWEEN 'A' AND 'C'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'ß' = 'ss'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"X'61' = 'a'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"X'41' = 'a'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"'abc' < 'abd'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"NULL = 'a'", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"'a' IN ('b', NULL)", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"_utf8mb4'a' = 'A'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"_binary'a' = 'A'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
  });
}

// Observed on MySQL 8.4.13, 2026-11-16.
TEST(ExecExpression, Like) {
  check({
      {"'a' LIKE 'A'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"'abc' NOT LIKE 'a%'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"'a_c' LIKE 'a|_c' ESCAPE '|'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"NULL LIKE 'a'", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"'a' LIKE NULL", "LONGLONG", 63, 1, 0, "BINARY NUM", "NULL"},
      {"10 LIKE '1%'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"1.5 LIKE '1.%'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"X'61' LIKE 'a'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "1"},
      {"X'61' LIKE 'A'", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
      {"'a%c' LIKE 'a\\\\%c' ESCAPE ''", "LONGLONG", 63, 1, 0, "NOT_NULL BINARY NUM", "0"},
  });
  expect_error("'a' LIKE 'b' ESCAPE 'xy'", 1210, "HY000", "Incorrect arguments to ESCAPE");
}

// COLLATE, observed on MySQL 8.4.13, 2026-11-16: the explicit collation
// wins (coercibility 0); the result is reported in the results character set,
// flagged BINARY for a _bin collation, and never NOT NULL.
TEST(ExecExpression, Collate) {
  check({
      {"'a' COLLATE utf8mb4_bin", "VAR_STRING", 255, 4, 31, "BINARY", "a"},
      {"'a' COLLATE utf8mb4_general_ci", "VAR_STRING", 255, 4, 31, "", "a"},
      {"1 COLLATE utf8mb4_bin", "VAR_STRING", 255, 8, 31, "BINARY", "1"},
      {"'a' = 'A' COLLATE utf8mb4_bin", "LONGLONG", 63, 1, 0, "BINARY NUM", "0"},
      {"'a' COLLATE utf8mb4_bin = 'A'", "LONGLONG", 63, 1, 0, "BINARY NUM", "0"},
      {"'a' COLLATE utf8mb4_0900_as_cs < 'B'", "LONGLONG", 63, 1, 0, "BINARY NUM", "1"},
      {"'ß' = 'ss' COLLATE utf8mb4_general_ci", "LONGLONG", 63, 1, 0, "BINARY NUM", "0"},
      {"'a' COLLATE utf8mb4_BIN = 'A'", "LONGLONG", 63, 1, 0, "BINARY NUM", "0"},
      // An explicit collation outranks a binary string's.
      {"X'41' = 'a' COLLATE utf8mb4_general_ci", "LONGLONG", 63, 1, 0, "BINARY NUM", "1"},
      {"X'61' = 'a' COLLATE utf8mb4_bin", "LONGLONG", 63, 1, 0, "BINARY NUM", "1"},
      {"'a' COLLATE utf8mb4_bin LIKE 'A'", "LONGLONG", 63, 1, 0, "BINARY NUM", "0"},
  });
  const std::string mix = "Illegal mix of collations (utf8mb4_bin,EXPLICIT) and (utf8mb4_general_ci,EXPLICIT) for operation ";
  expect_error("'a' COLLATE utf8mb4_bin = 'A' COLLATE utf8mb4_general_ci", 1267, "HY000", mix + "'='");
  expect_error("'a' COLLATE utf8mb4_bin <> 'A' COLLATE utf8mb4_general_ci", 1267, "HY000", mix + "'<>'");
  expect_error("'a' COLLATE utf8mb4_bin LIKE 'A' COLLATE utf8mb4_general_ci", 1267, "HY000", mix + "'like'");
  const std::string three = "Illegal mix of collations (utf8mb4_bin,EXPLICIT), (utf8mb4_0900_ai_ci,COERCIBLE), (utf8mb4_general_ci,EXPLICIT) for operation ";
  expect_error("'a' COLLATE utf8mb4_bin IN ('A', 'a' COLLATE utf8mb4_general_ci)", 1270, "HY000", three + "' IN '");
  expect_error("'a' COLLATE utf8mb4_bin BETWEEN 'A' AND 'B' COLLATE utf8mb4_general_ci", 1270, "HY000", three + "'between'");
  expect_error("'a' COLLATE latin1_swedish_ci", 1253, "42000", "COLLATION 'latin1_swedish_ci' is not valid for CHARACTER SET 'utf8mb4'");
  expect_error("'a' COLLATE nope", 1273, "HY000", "Unknown collation: 'nope'");
  expect_error("NULL COLLATE utf8mb4_bin", 1253, "42000", "COLLATION 'utf8mb4_bin' is not valid for CHARACTER SET 'binary'");
  expect_error("X'61' COLLATE utf8mb4_bin", 1253, "42000", "COLLATION 'utf8mb4_bin' is not valid for CHARACTER SET 'binary'");
}

TEST(ExecExpression, StringsCompareUnderOtherConnectionCollations) {
  const auto answer = [](const std::string& sql, uint16_t collation) {
    EvalSettings settings;
    settings.result_collation = collation;
    settings.result_max_bytes = collation == 63 ? 1 : 4;
    Evaluator evaluator(settings);
    const auto statement = select(sql);
    return to_text(evaluator.value(*statement.select.items.at(0).expr), evaluator.type(*statement.select.items.at(0).expr)).value_or("NULL");
  };
  EXPECT_EQ(answer("'a' = 'A'", 46), "0");  // utf8mb4_bin
  EXPECT_EQ(answer("'a' = 'a '", 46), "1");
  EXPECT_EQ(answer("'a' = 'A'", 278), "0");  // utf8mb4_0900_as_cs
  EXPECT_EQ(answer("'a' < 'B'", 278), "1");
  EXPECT_EQ(answer("'A' < 'a'", 278), "0");
  EXPECT_EQ(answer("'a' = 'A'", 63), "0");  // binary
  EXPECT_EQ(answer("'a' = 'a '", 63), "0");
}

// The manual's "Flow Control Functions", observed on MySQL 8.4.13,
// 2026-11-17. The result's type is the operands' aggregated (NULL ignored):
// any string makes a string, counted in characters, in the operands'
// collation; else any DOUBLE a DOUBLE; else any DECIMAL a DECIMAL wide
// enough for each; else the widest integer, one wider when signed meets
// unsigned. IFNULL and COALESCE show a DECIMAL at the result's scale, IF and
// CASE at the chosen value's own. Only what is needed is evaluated.
TEST(ExecExpression, FlowControlFunctions) {
  check({
      {"IFNULL(1,2)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"IFNULL(NULL,2)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "2"},
      {"IFNULL(1,NULL)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"IFNULL(-12,3)", "LONGLONG", 63, 3, 0, "NOT_NULL BINARY NUM", "-12"},
      {"IFNULL(TRUE,5)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"IFNULL(1,2.5)", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1.0"},
      {"IFNULL(12.345,123.4)", "NEWDECIMAL", 63, 8, 3, "NOT_NULL BINARY NUM", "12.345"},
      {"IFNULL(1.5,2.25)", "NEWDECIMAL", 63, 5, 2, "NOT_NULL BINARY NUM", "1.50"},
      {"IFNULL(18446744073709551615,1)", "NEWDECIMAL", 63, 21, 0, "NOT_NULL BINARY NUM", "18446744073709551615"},
      {"IFNULL(1.5e0,2)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1.5"},
      {"IFNULL(2.5,1.5e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2.5"},
      {"IFNULL(NULL,1.5e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1.5"},
      {"IFNULL(1,'ab')", "VAR_STRING", 255, 8, 31, "NOT_NULL", "1"},
      {"IFNULL('abc',1)", "VAR_STRING", 255, 12, 31, "NOT_NULL", "abc"},
      {"IFNULL(-12,'a')", "VAR_STRING", 255, 12, 31, "NOT_NULL", "-12"},
      {"IFNULL(2.5,'a')", "VAR_STRING", 255, 16, 31, "NOT_NULL", "2.5"},
      {"IFNULL(1.5e0,'a')", "VAR_STRING", 255, 88, 31, "NOT_NULL", "1.5"},
      {"IFNULL(0x41,'a')", "VAR_STRING", 63, 4, 31, "NOT_NULL BINARY", "A"},
      {"IFNULL(0x41,1)", "VAR_STRING", 63, 2, 31, "NOT_NULL BINARY", "A"},
      {"IFNULL(0x41,0x4243)", "VAR_STRING", 63, 2, 31, "NOT_NULL BINARY", "A"},
      {"IFNULL(_binary'ab','a')", "VAR_STRING", 63, 4, 31, "NOT_NULL BINARY", "ab"},
      {"IFNULL(18446744073709551615,0x01)", "VAR_STRING", 63, 20, 31, "NOT_NULL BINARY", "18446744073709551615"},
      {"IFNULL('a' COLLATE utf8mb4_bin,'b')", "VAR_STRING", 255, 4, 31, "NOT_NULL BINARY", "a"},
      {"IFNULL('a' COLLATE utf8mb4_0900_as_cs,'b')", "VAR_STRING", 255, 4, 31, "NOT_NULL", "a"},
      {"IFNULL(NULL,'a' COLLATE utf8mb4_bin)", "VAR_STRING", 255, 4, 31, "BINARY", "a"},
      {"IFNULL(NULL,NULL)", "NULL", 63, 0, 0, "BINARY NUM", "NULL"},
      {"COALESCE(NULL,1)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"COALESCE(1,NULL)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"COALESCE(NULL,NULL,'x')", "VAR_STRING", 255, 4, 31, "NOT_NULL", "x"},
      {"COALESCE(1,2.25)", "NEWDECIMAL", 63, 5, 2, "NOT_NULL BINARY NUM", "1.00"},
      {"COALESCE(NULL)", "NULL", 63, 0, 0, "BINARY NUM", "NULL"},
      {"NULLIF(1,1)", "LONGLONG", 63, 2, 0, "BINARY NUM", "NULL"},
      {"NULLIF(1,2)", "LONGLONG", 63, 2, 0, "BINARY NUM", "1"},
      {"NULLIF(1,2.5)", "LONGLONG", 63, 2, 0, "BINARY NUM", "1"},
      {"NULLIF('a','A')", "VAR_STRING", 255, 4, 31, "", "NULL"},
      {"NULLIF(2.5,1)", "NEWDECIMAL", 63, 4, 1, "BINARY NUM", "2.5"},
      {"NULLIF(NULL,1)", "NULL", 63, 0, 0, "BINARY NUM", "NULL"},
      {"IF(1,2,3)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "2"},
      {"IF(0,'a','bc')", "VAR_STRING", 255, 8, 31, "NOT_NULL", "bc"},
      {"IF(NULL,1,2.5)", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "2.5"},
      {"IF(1,1,2.5)", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1"},
      {"IF(1,1.5,2.25)", "NEWDECIMAL", 63, 5, 2, "NOT_NULL BINARY NUM", "1.5"},
      {"IF(1,NULL,2)", "LONGLONG", 63, 2, 0, "BINARY NUM", "NULL"},
      {"IF(1,1,1e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1"},
      {"CASE 1 WHEN 1 THEN 'a' ELSE 'bcd' END", "VAR_STRING", 255, 12, 31, "NOT_NULL", "a"},
      {"CASE WHEN 0 THEN 1 END", "LONGLONG", 63, 2, 0, "BINARY NUM", "NULL"},
      {"CASE WHEN 1 THEN 1 ELSE 2.5 END", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1"},
      {"CASE WHEN 1 THEN 1.0 ELSE 1 END", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1.0"},
      {"CASE WHEN 1 THEN 1 ELSE 'a' END", "VAR_STRING", 255, 8, 31, "NOT_NULL", "1"},
      {"CASE 'a' WHEN 'A' THEN 1 ELSE 0 END", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"CASE 1 WHEN 1.0 THEN 'x' WHEN '1' THEN 'y' END", "VAR_STRING", 255, 4, 31, "", "x"},
      {"CASE 1 WHEN NULL THEN 'x' ELSE 'y' END", "VAR_STRING", 255, 4, 31, "NOT_NULL", "y"},
      {"CASE 'a' COLLATE utf8mb4_bin WHEN 'A' THEN 1 WHEN 'a' THEN 2 END", "LONGLONG", 63, 2, 0, "BINARY NUM", "2"},
      {"CASE 1 WHEN 1 THEN 'a' COLLATE utf8mb4_bin ELSE 'b' END", "VAR_STRING", 255, 4, 31, "BINARY", "a"},
  });
  // A condition or a compared string read as a number warns as it is read.
  for (const std::string sql : {"IF('x',1,2)", "CASE '1a' WHEN 1 THEN 'num' ELSE 'no' END"}) {
    SCOPED_TRACE(sql);
    Evaluator evaluator;
    evaluator.value(*select(sql).select.items[0].expr);
    ASSERT_EQ(evaluator.warnings().size(), 1u);
    EXPECT_EQ(evaluator.warnings()[0].code, 1292);
  }
  {
    Evaluator evaluator;
    EXPECT_EQ(to_text(evaluator.value(*select("CASE '1a' WHEN 1 THEN 'num' ELSE 'no' END").select.items[0].expr), {}).value_or("NULL"), "num");
  }
  // What is not needed is not evaluated: no division, so no warning.
  for (const std::string sql : {"IFNULL(1, 1/0)", "COALESCE(NULL, 1, 1/0)", "IF(1, 2, 1/0)", "CASE WHEN 1 THEN 2 ELSE 1/0 END"}) {
    SCOPED_TRACE(sql);
    Evaluator evaluator;
    evaluator.value(*select(sql).select.items[0].expr);
    EXPECT_TRUE(evaluator.warnings().empty());
  }
  const std::string mix = "Illegal mix of collations (utf8mb4_bin,EXPLICIT) and (utf8mb4_0900_as_cs,EXPLICIT) for operation ";
  expect_error("IFNULL('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)", 1267, "HY000", mix + "'ifnull'");
  expect_error("IF(1, 'a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)", 1267, "HY000", mix + "'if'");
  expect_error("NULLIF('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)", 1267, "HY000", mix + "'nullif'");
  expect_error("CASE 1 WHEN 1 THEN 'a' COLLATE utf8mb4_bin ELSE 'b' COLLATE utf8mb4_0900_as_cs END", 1267, "HY000", mix + "'case'");
  expect_error("CASE 'a' COLLATE utf8mb4_bin WHEN 'b' COLLATE utf8mb4_0900_as_cs THEN 1 END", 1267, "HY000", mix + "'case'");
  expect_error("COALESCE('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs, 'c')", 1270, "HY000",
               "Illegal mix of collations (utf8mb4_bin,EXPLICIT), (utf8mb4_0900_as_cs,EXPLICIT), (utf8mb4_0900_ai_ci,COERCIBLE) for operation 'coalesce'");
  expect_error("NULLIF(1)", 1582, "42000", "Incorrect parameter count in the call to native function 'NULLIF'");
  expect_error("IFNULL(1)", 1582, "42000", "Incorrect parameter count in the call to native function 'IFNULL'");
  expect_error("IFNULL(1, 2, 3)", 1582, "42000", "Incorrect parameter count in the call to native function 'IFNULL'");
}

// The manual's "String Functions and Operators": CONCAT, CONCAT_WS, LENGTH
// (OCTET_LENGTH) and CHAR_LENGTH (CHARACTER_LENGTH), observed on MySQL
// 8.4.13, 2026-11-17. CONCAT is NULL when any argument is, CONCAT_WS skips
// NULL arguments (NULL only for a NULL separator); both are as long as
// their arguments' text together, in the arguments' aggregated collation (a
// number's at NUMERIC coercibility, NULL's IGNORABLE), and never NOT NULL.
// LENGTH counts bytes, CHAR_LENGTH characters (bytes of a binary string).
TEST(ExecExpression, ConcatAndLength) {
  check({
      {"CONCAT('a','bc')", "VAR_STRING", 255, 12, 31, "", "abc"},
      {"CONCAT('a',1)", "VAR_STRING", 255, 12, 31, "", "a1"},
      {"CONCAT('a',NULL)", "VAR_STRING", 255, 4, 31, "", "NULL"},
      {"CONCAT(1,2.5)", "VAR_STRING", 255, 24, 31, "", "12.5"},
      {"CONCAT(0x41,'b')", "VAR_STRING", 63, 5, 31, "BINARY", "Ab"},
      {"CONCAT('a' COLLATE utf8mb4_bin,'b')", "VAR_STRING", 255, 8, 31, "BINARY", "ab"},
      {"CONCAT(1.5e0)", "VAR_STRING", 255, 88, 31, "", "1.5"},
      {"CONCAT(NULL)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"CONCAT(-12)", "VAR_STRING", 255, 12, 31, "", "-12"},
      {"CONCAT(_binary'a','\xC3\xA9')", "VAR_STRING", 63, 5, 31, "BINARY", "a\xC3\xA9"},
      {"CONCAT_WS(',','a','b')", "VAR_STRING", 255, 12, 31, "", "a,b"},
      {"CONCAT_WS(',','a',NULL,'b')", "VAR_STRING", 255, 16, 31, "", "a,b"},
      {"CONCAT_WS(NULL,'a')", "VAR_STRING", 255, 4, 31, "", "NULL"},
      {"CONCAT_WS(',',1,2)", "VAR_STRING", 255, 20, 31, "", "1,2"},
      {"CONCAT_WS('--','a')", "VAR_STRING", 255, 4, 31, "", "a"},
      {"LENGTH('abc')", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "3"},
      {"LENGTH('\xC3\xA9')", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "2"},
      {"LENGTH(NULL)", "LONGLONG", 63, 10, 0, "BINARY NUM", "NULL"},
      {"LENGTH(123)", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "3"},
      {"LENGTH(1.5e0)", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "3"},
      {"OCTET_LENGTH('\xC3\xA9')", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "2"},
      {"CHAR_LENGTH('\xC3\xA9')", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "1"},
      {"CHARACTER_LENGTH('abc')", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "3"},
      {"CHAR_LENGTH(0x4142)", "LONGLONG", 63, 10, 0, "NOT_NULL BINARY NUM", "2"},
  });
  expect_error("CONCAT('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)", 1267, "HY000",
               "Illegal mix of collations (utf8mb4_bin,EXPLICIT) and (utf8mb4_0900_as_cs,EXPLICIT) for operation 'concat'");
  expect_error("CONCAT()", 1582, "42000", "Incorrect parameter count in the call to native function 'CONCAT'");
  expect_error("CONCAT_WS(',')", 1582, "42000", "Incorrect parameter count in the call to native function 'CONCAT_WS'");
  expect_error("LENGTH()", 1582, "42000", "Incorrect parameter count in the call to native function 'LENGTH'");
  expect_error("LENGTH(1,2)", 1582, "42000", "Incorrect parameter count in the call to native function 'LENGTH'");
}

// HEX, observed on MySQL 8.4.13, 2026-12-10: a string's bytes, a number's 64
// bits; in the connection's collation, and never NOT NULL.
TEST(ExecExpression, Hex) {
  check({
      {"HEX('a\xC3\xA9')", "VAR_STRING", 255, 64, 31, "", "61C3A9"},
      {"HEX('')", "VAR_STRING", 255, 0, 31, "", ""},
      {"HEX(NULL)", "VAR_STRING", 255, 0, 31, "", "NULL"},
      {"HEX(x'0F')", "VAR_STRING", 255, 8, 31, "", "0F"},
      {"HEX(CONVERT('\xC3\xA9' USING latin1) COLLATE latin1_bin)", "VAR_STRING", 255, 8, 31, "", "E9"},
      {"HEX('a' COLLATE utf8mb4_bin)", "VAR_STRING", 255, 32, 31, "", "61"},
      {"HEX(HEX('a'))", "VAR_STRING", 255, 256, 31, "", "3631"},
      {"HEX(CONCAT('a',1))", "VAR_STRING", 255, 96, 31, "", "6131"},
      {"HEX(DATE '2024-01-02')", "VAR_STRING", 255, 80, 31, "", "323032342D30312D3032"},
      {"HEX(255)", "VAR_STRING", 255, 64, 31, "", "FF"},
      {"HEX(0)", "VAR_STRING", 255, 64, 31, "", "0"},
      {"HEX(-1)", "VAR_STRING", 255, 64, 31, "", "FFFFFFFFFFFFFFFF"},
      {"HEX(18446744073709551615)", "VAR_STRING", 255, 64, 31, "", "FFFFFFFFFFFFFFFF"},
      {"HEX(2.5)", "VAR_STRING", 255, 64, 31, "", "3"},
      {"HEX(-1.5)", "VAR_STRING", 255, 64, 31, "", "FFFFFFFFFFFFFFFE"},
      {"HEX(-0.4)", "VAR_STRING", 255, 64, 31, "", "0"},
      {"HEX(2.5e0)", "VAR_STRING", 255, 64, 31, "", "2"},
  });
  // Past a BIGINT: its nearest end, with a warning for a DECIMAL and none for
  // a constant DOUBLE.
  Evaluator evaluator;
  EXPECT_EQ(std::get<std::string>(evaluator.value(*select("HEX(99999999999999999999.0)").select.items[0].expr)), "7FFFFFFFFFFFFFFF");
  ASSERT_EQ(evaluator.warnings().size(), 1u);
  EXPECT_EQ(evaluator.warnings()[0].code, 1292);
  EXPECT_EQ(evaluator.warnings()[0].message, "Truncated incorrect DECIMAL value: '99999999999999999999.0'");
  EXPECT_EQ(std::get<std::string>(evaluator.value(*select("HEX(1e30)").select.items[0].expr)), "7FFFFFFFFFFFFFFF");
  EXPECT_EQ(evaluator.warnings().size(), 1u);
  expect_error("HEX()", 1582, "42000", "Incorrect parameter count in the call to native function 'HEX'");
  expect_error("HEX(1,2)", 1582, "42000", "Incorrect parameter count in the call to native function 'HEX'");
}

// SUBSTRING (SUBSTR, MID), LEFT and RIGHT, observed on MySQL 8.4.13,
// 2026-11-17: in characters (bytes of a binary string), a position from 1,
// or from the end when negative, 0 giving nothing; a number rounded to an
// integer. Never NOT NULL; as long as the string, less what a constant
// position or length takes away.
TEST(ExecExpression, SubstringLeftAndRight) {
  check({
      {"SUBSTRING('abcdef',2)", "VAR_STRING", 255, 20, 31, "", "bcdef"},
      {"SUBSTRING('abcdef',2,3)", "VAR_STRING", 255, 12, 31, "", "bcd"},
      {"SUBSTRING('abcdef',-2)", "VAR_STRING", 255, 8, 31, "", "ef"},
      {"SUBSTRING('abcdef',0)", "VAR_STRING", 255, 0, 31, "", ""},
      {"SUBSTRING('abcdef',2,-1)", "VAR_STRING", 255, 0, 31, "", ""},
      {"SUBSTRING('abcdef',-10)", "VAR_STRING", 255, 0, 31, "", ""},
      {"SUBSTRING('abcdef',7)", "VAR_STRING", 255, 0, 31, "", ""},
      {"SUBSTRING('abcdef',3,100)", "VAR_STRING", 255, 16, 31, "", "cdef"},
      {"SUBSTRING('abcdef',2.5)", "VAR_STRING", 255, 16, 31, "", "cdef"},
      {"SUBSTRING('abcdef',1.5e0)", "VAR_STRING", 255, 20, 31, "", "bcdef"},
      {"SUBSTR('h\xC3\xA9llo',2,2)", "VAR_STRING", 255, 8, 31, "", "\xC3\xA9l"},
      {"MID('abc',2,1)", "VAR_STRING", 255, 4, 31, "", "b"},
      {"MID('a',1)", "VAR_STRING", 255, 4, 31, "", "a"},
      {"SUBSTRING('abcdef' FROM 3)", "VAR_STRING", 255, 16, 31, "", "cdef"},
      {"SUBSTRING('abcdef' FROM 2 FOR 2)", "VAR_STRING", 255, 8, 31, "", "bc"},
      {"SUBSTR('abc' FROM 2)", "VAR_STRING", 255, 8, 31, "", "bc"},
      {"SUBSTRING(12345,2,2)", "VAR_STRING", 255, 8, 31, "", "23"},
      {"SUBSTRING(NULL,1)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"SUBSTRING('abc',NULL)", "VAR_STRING", 255, 12, 31, "", "NULL"},
      {"SUBSTRING('abc',1,NULL)", "VAR_STRING", 255, 12, 31, "", "NULL"},
      {"SUBSTRING(_binary'h\xC3\xA9llo',2,2)", "VAR_STRING", 63, 2, 31, "BINARY", "\xC3\xA9"},
      {"LEFT('abcdef',2)", "VAR_STRING", 255, 8, 31, "", "ab"},
      {"RIGHT('abcdef',2)", "VAR_STRING", 255, 8, 31, "", "ef"},
      {"LEFT('abc',-1)", "VAR_STRING", 255, 0, 31, "", ""},
      {"RIGHT('abc',-1)", "VAR_STRING", 255, 0, 31, "", ""},
      {"LEFT('abc',10)", "VAR_STRING", 255, 12, 31, "", "abc"},
      {"LEFT(NULL,1)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"LEFT('abc',NULL)", "VAR_STRING", 255, 12, 31, "", "NULL"},
      {"LEFT(12345,2)", "VAR_STRING", 255, 8, 31, "", "12"},
      {"RIGHT('h\xC3\xA9llo',3)", "VAR_STRING", 255, 12, 31, "", "llo"},
      {"LEFT('abc',1.5)", "VAR_STRING", 255, 8, 31, "", "ab"},
      {"LEFT('abc','2x')", "VAR_STRING", 255, 8, 31, "", "ab"},
      {"RIGHT(_binary'h\xC3\xA9llo',2)", "VAR_STRING", 63, 2, 31, "BINARY", "lo"},
      {"LEFT(_binary'ab',1)", "VAR_STRING", 63, 1, 31, "BINARY", "a"},
  });
  // A string read as an integer warns of what is left over.
  Evaluator evaluator;
  evaluator.value(*select("LEFT('abc','2x')").select.items[0].expr);
  ASSERT_FALSE(evaluator.warnings().empty());
  EXPECT_EQ(evaluator.warnings().back().code, 1292);
  EXPECT_EQ(evaluator.warnings().back().message, "Truncated incorrect INTEGER value: '2x'");
}

// TRIM, LTRIM, RTRIM, REPLACE, LOCATE, INSTR, POSITION, LPAD, RPAD, REPEAT
// and REVERSE, observed on MySQL 8.4.13, 2026-11-17. The string results
// hold their first argument's collation and are never NOT NULL; TRIM and
// REPLACE match bytes, LOCATE compares under the collation. A length or
// count that is not a constant makes a LONG BLOB; a result past
// max_allowed_packet is NULL with warning 1301.
TEST(ExecExpression, MoreStringFunctions) {
  check({
      {"TRIM('  ab  ')", "VAR_STRING", 255, 24, 31, "", "ab"},
      {"LTRIM('  ab  ')", "VAR_STRING", 255, 24, 31, "", "ab  "},
      {"RTRIM('  ab  ')", "VAR_STRING", 255, 24, 31, "", "  ab"},
      {"TRIM(LEADING 'x' FROM 'xxabxx')", "VAR_STRING", 255, 24, 31, "", "abxx"},
      {"TRIM(TRAILING 'x' FROM 'xxabxx')", "VAR_STRING", 255, 24, 31, "", "xxab"},
      {"TRIM(BOTH 'xy' FROM 'xyxyabxy')", "VAR_STRING", 255, 32, 31, "", "ab"},
      {"TRIM('x' FROM 'xabx')", "VAR_STRING", 255, 16, 31, "", "ab"},
      {"TRIM(LEADING FROM '  a')", "VAR_STRING", 255, 12, 31, "", "a"},
      {"TRIM(TRAILING '' FROM 'a')", "VAR_STRING", 255, 4, 31, "", "a"},
      {"TRIM(BOTH 'ab' FROM 'ababa')", "VAR_STRING", 255, 20, 31, "", "a"},
      {"TRIM(NULL)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"TRIM(12)", "VAR_STRING", 255, 12, 31, "", "12"},
      {"TRIM(_binary' a ')", "VAR_STRING", 63, 3, 31, "BINARY", "a"},
      {"TRIM('a' FROM NULL)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"TRIM(NULL FROM 'a')", "VAR_STRING", 255, 4, 31, "", "NULL"},
      {"TRIM('a' COLLATE utf8mb4_bin FROM 'b' COLLATE utf8mb4_0900_as_cs)", "VAR_STRING", 255, 4, 31, "", "b"},
      {"REPLACE('abcabc','b','XY')", "VAR_STRING", 255, 24, 31, "", "aXYcaXYc"},
      {"REPLACE('abc','','x')", "VAR_STRING", 255, 12, 31, "", "abc"},
      {"REPLACE('aAa','a','b')", "VAR_STRING", 255, 12, 31, "", "bAb"},
      {"REPLACE(NULL,'a','b')", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"REPLACE('abc','b',NULL)", "VAR_STRING", 255, 12, 31, "", "NULL"},
      {"REPLACE(123,2,9)", "VAR_STRING", 255, 16, 31, "", "193"},
      {"REPLACE('ab','b','xyz')", "VAR_STRING", 255, 16, 31, "", "axyz"},
      {"REPLACE('ab','','xyz')", "VAR_STRING", 255, 16, 31, "", "ab"},
      {"LOCATE('b','abcb')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('b','abcb',3)", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "4"},
      {"LOCATE('B','abc')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('','abc')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "1"},
      {"LOCATE('','abc',4)", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "4"},
      {"LOCATE('','abc',5)", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE('x','abc')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE(NULL,'a')", "LONGLONG", 63, 11, 0, "BINARY NUM", "NULL"},
      {"LOCATE('b','abc',0)", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE('b','abcb',-1)", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE('b','abc',NULL)", "LONGLONG", 63, 11, 0, "BINARY NUM", "NULL"},
      {"LOCATE('\xC3\xA9','a\xC3\xA9"
       "b')",
       "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      // Observed 2026-12-10: the searched string is looked at in windows of
      // the needle's length in bytes, from each character's start, without
      // padding; under this collation a character cut off at the window's end
      // is overlooked.
      {"LOCATE('A','b\xC3\xA1')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE('\xC3\xA1','baa')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE('\xC3\xA1','b\xC3\x81')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('\xC3\x9F','ass')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('ss','a\xC3\x9F')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('\xC3\xA1','xa\xCC\x81')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('\xC3\xA1','xa\xE1\xBA\x9E')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "2"},
      {"LOCATE('\xC3\xA9','e')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "0"},
      {"LOCATE('\xCC\x81','\xE1\xBA\x9E')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "1"},
      {"LOCATE('ab ','ab\xC3\xA1' COLLATE utf8mb4_general_ci)", "LONGLONG", 63, 11, 0, "BINARY NUM", "0"},
      // Under general_ci a window that cuts a character matches nothing.
      {"LOCATE('\xC3\xA1','xa\xE1\xBA\x9E' COLLATE utf8mb4_general_ci)", "LONGLONG", 63, 11, 0, "BINARY NUM", "0"},
      {"LOCATE('\xC3\xA1','xa\xE1\xBA\x9E' COLLATE utf8mb4_unicode_ci)", "LONGLONG", 63, 11, 0, "BINARY NUM", "2"},
      {"LOCATE('\xC3\x9F','ass' COLLATE utf8mb4_general_ci)", "LONGLONG", 63, 11, 0, "BINARY NUM", "0"},
      {"INSTR('abcb','c')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "3"},
      {"POSITION('c' IN 'abc')", "LONGLONG", 63, 11, 0, "NOT_NULL BINARY NUM", "3"},
      {"LOCATE('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)", "LONGLONG", 63, 11, 0, "BINARY NUM", "0"},
      {"LPAD('ab',5,'xy')", "VAR_STRING", 255, 20, 31, "", "xyxab"},
      {"RPAD('ab',5,'xy')", "VAR_STRING", 255, 20, 31, "", "abxyx"},
      {"LPAD('abcdef',3,'x')", "VAR_STRING", 255, 12, 31, "", "abc"},
      {"LPAD('ab',5,'')", "VAR_STRING", 255, 20, 31, "", ""},
      {"LPAD('ab',-1,'x')", "LONG_BLOB", 255, 67108864, 31, "", "NULL"},
      {"LPAD(NULL,3,'x')", "VAR_STRING", 63, 3, 31, "BINARY", "NULL"},
      {"LPAD('a',3,NULL)", "VAR_STRING", 255, 12, 31, "", "NULL"},
      {"RPAD(1,3,0)", "VAR_STRING", 255, 12, 31, "", "100"},
      {"LPAD('ab', 0, 'x')", "VAR_STRING", 255, 0, 31, "", ""},
      {"RPAD('\xC3\xA9',3,'\xC3\xBC')", "VAR_STRING", 255, 12, 31, "", "\xC3\xA9\xC3\xBC\xC3\xBC"},
      {"REPEAT('ab',3)", "VAR_STRING", 255, 24, 31, "", "ababab"},
      {"REPEAT('ab',0)", "VAR_STRING", 255, 0, 31, "", ""},
      {"REPEAT('ab',-1)", "LONG_BLOB", 255, 67108864, 31, "", ""},
      {"REPEAT(NULL,2)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"REPEAT(1,2)", "VAR_STRING", 255, 16, 31, "", "11"},
      {"REVERSE('abc')", "VAR_STRING", 255, 12, 31, "", "cba"},
      {"REVERSE('h\xC3\xA9llo')", "VAR_STRING", 255, 20, 31, "", "oll\xC3\xA9h"},
      {"REVERSE(NULL)", "VAR_STRING", 63, 0, 31, "BINARY", "NULL"},
      {"REVERSE(123)", "VAR_STRING", 255, 16, 31, "", "321"},
      {"REVERSE(_binary'ab')", "VAR_STRING", 63, 2, 31, "BINARY", "ba"},
  });
  for (const auto& [sql, message] : std::vector<std::pair<std::string, std::string>>{
           {"REPEAT('ab', 40000000)", "Result of repeat() was larger than max_allowed_packet (67108864) - truncated"},
           {"LPAD('a', 70000000, 'x')", "Result of lpad() was larger than max_allowed_packet (67108864) - truncated"}}) {
    SCOPED_TRACE(sql);
    Evaluator evaluator;
    const auto statement = select(sql);
    const auto& expr = *statement.select.items[0].expr;
    const auto type = reported(evaluator.type(expr), protocol::collation::utf8mb4_0900_ai_ci);
    EXPECT_EQ(type_name(type.field_type), "LONG_BLOB");
    EXPECT_EQ(type.length, 67108864u);
    EXPECT_TRUE(is_null(evaluator.value(expr)));
    ASSERT_EQ(evaluator.warnings().size(), 1u);
    EXPECT_EQ(evaluator.warnings()[0].code, 1301);
    EXPECT_EQ(evaluator.warnings()[0].message, message);
  }
  expect_error("LOCATE('a')", 1582, "42000", "Incorrect parameter count in the call to native function 'LOCATE'");
  expect_error("LOCATE('a','b',1,2)", 1582, "42000", "Incorrect parameter count in the call to native function 'LOCATE'");
  expect_error("INSTR('a')", 1582, "42000", "Incorrect parameter count in the call to native function 'INSTR'");
  expect_error("LPAD('a',1)", 1582, "42000", "Incorrect parameter count in the call to native function 'LPAD'");
  expect_error("LTRIM('a','b')", 1582, "42000", "Incorrect parameter count in the call to native function 'LTRIM'");
}

// A string result past max_allowed_packet is NULL with warning 1301, naming
// the function and the limit in force; one of exactly the limit is kept
// (observed on MySQL 8.4.13 at several limits, 2026-12-23 and 24). REPEAT,
// CONCAT, CONCAT_WS and REPLACE count the result's bytes in its own set; LPAD
// and RPAD the string's bytes and the set's widest character for each one to
// pad; CAST the length asked for, whatever its argument. REPEAT once and a
// REPLACE that does not lengthen are not checked. The reported type and length do not follow it.
TEST(ExecExpression, AStringResultPastMaxAllowedPacket) {
  EvalSettings settings;
  settings.max_allowed_packet = 1024;
  const auto length_of = [&](const std::string& sql, std::vector<std::string>& warned) -> std::optional<size_t> {
    Evaluator evaluator(settings);
    const auto statement = select(sql);
    const auto v = evaluator.value(*statement.select.items[0].expr);
    for (const auto& w : evaluator.warnings()) {
      EXPECT_EQ(w.code, 1301) << sql;
      warned.push_back(w.message);
    }
    if (is_null(v)) return std::nullopt;
    return std::get<std::string>(v).size();
  };
  for (const auto& [sql, bytes] : std::vector<std::pair<std::string, size_t>>{{"REPEAT('a',1024)", 1024},
                                                                              {"REPEAT('\xC3\xA9',512)", 1024},
                                                                              {"CONCAT(REPEAT('a',1000),REPEAT('b',24))", 1024},
                                                                              {"CONCAT_WS(',',REPEAT('a',1000),REPEAT('b',23))", 1024},
                                                                              {"REPLACE(REPEAT('a',512),'a','bb')", 1024},
                                                                              {"REPLACE(CONCAT('x',REPEAT('a',1022)),'x','yy')", 1024},
                                                                              {"LPAD('a',256,'b')", 256},
                                                                              {"RPAD('a',256,'b')", 256},
                                                                              {"LPAD(REPEAT('a',10),263,'b')", 263},
                                                                              {"LPAD(REPEAT('\xC3\xA9',10),261,'b')", 271},
                                                                              {"RPAD(REPEAT('a',10),263,'')", 0},
                                                                              {"LPAD(CONVERT('a' USING latin1),1024,'b')", 1024},
                                                                              {"REPEAT(CONVERT('\xC3\xA9' USING latin1),1024)", 2048},
                                                                              {"REPEAT(HEX(REPEAT('a',1000)),1)", 2000},
                                                                              {"REPLACE(HEX(REPEAT('a',1000)),'61','zz')", 2000},
                                                                              {"REPLACE(HEX(REPEAT('a',1000)),'q','zz')", 2000},
                                                                              {"LPAD(_binary'a',1024,_binary'b')", 1024},
                                                                              {"LPAD(REPEAT('a',1024),1000,'b')", 1000},
                                                                              {"LPAD(REPEAT('a',1024),1024,'')", 1024},
                                                                              {"CAST('a' AS CHAR(1024))", 1},
                                                                              {"CAST('a' AS BINARY(1024))", 1024},
                                                                              {"CAST(HEX(REPEAT('a',1024)) AS CHAR)", 2048},
                                                                              {"HEX(REPEAT('a',1024))", 2048}}) {
    SCOPED_TRACE(sql);
    std::vector<std::string> warned;
    EXPECT_EQ(length_of(sql, warned), std::optional<size_t>(bytes));
    EXPECT_TRUE(warned.empty());
  }
  for (const auto& [sql, name] : std::vector<std::pair<std::string, std::string>>{{"REPEAT('a',1025)", "repeat"},
                                                                                  {"REPEAT('\xC3\xA9',513)", "repeat"},
                                                                                  {"CONCAT(REPEAT('a',1000),REPEAT('b',25))", "concat"},
                                                                                  {"CONCAT(REPEAT('a',1000),REPEAT('b',25),NULL)", "concat"},
                                                                                  {"CONCAT(REPEAT('a',1025),'b')", "repeat"},
                                                                                  {"CONCAT_WS(',',REPEAT('a',1000),REPEAT('b',24))", "concat_ws"},
                                                                                  {"REPLACE(REPEAT('a',513),'a','bb')", "replace"},
                                                                                  {"LPAD('a',257,'b')", "lpad"},
                                                                                  {"RPAD('a',257,'b')", "rpad"},
                                                                                  {"LPAD('a',257,'')", "lpad"},
                                                                                  {"LPAD(REPEAT('a',10),264,'b')", "lpad"},
                                                                                  {"LPAD(REPEAT('\xC3\xA9',10),262,'b')", "lpad"},
                                                                                  {"RPAD(REPEAT('a',10),264,'')", "rpad"},
                                                                                  {"LPAD(CONVERT('a' USING latin1),1025,'b')", "lpad"},
                                                                                  {"REPEAT(CONVERT('\xC3\xA9' USING latin1),1025)", "repeat"},
                                                                                  {"REPEAT(HEX(REPEAT('a',1000)),2)", "repeat"},
                                                                                  {"CONCAT(HEX(REPEAT('a',1000)),'')", "concat"},
                                                                                  {"CAST(CAST('x' AS SIGNED) AS CHAR(1025))", "cast_as_char"},
                                                                                  {"LPAD(_binary'a',1025,_binary'b')", "lpad"},
                                                                                  {"CAST('a' AS CHAR(1025))", "cast_as_char"},
                                                                                  {"CONVERT('a', CHAR(1025))", "cast_as_char"},
                                                                                  {"CAST('a' AS BINARY(1025))", "cast_as_binary"},
                                                                                  {"CAST(NULL AS BINARY(1025))", "cast_as_binary"}}) {
    SCOPED_TRACE(sql);
    std::vector<std::string> warned;
    EXPECT_EQ(length_of(sql, warned), std::nullopt);
    EXPECT_EQ(warned, (std::vector<std::string>{"Result of " + name + "() was larger than max_allowed_packet (1024) - truncated"}));
  }
  // A NULL before the overflow ends CONCAT with nothing to warn of; so does a
  // NULL pad. CONCAT_WS skips the argument that overflowed.
  for (const char* sql : {"CONCAT(NULL,REPEAT('a',1000),REPEAT('b',25))", "LPAD('a',1024,NULL)"}) {
    std::vector<std::string> warned;
    EXPECT_EQ(length_of(sql, warned), std::nullopt) << sql;
    EXPECT_TRUE(warned.empty()) << sql;
  }
  std::vector<std::string> warned;
  EXPECT_EQ(length_of("CONCAT_WS(',',REPEAT('a',1025),'bcd')", warned), std::optional<size_t>(3));
  EXPECT_EQ(warned, (std::vector<std::string>{"Result of repeat() was larger than max_allowed_packet (1024) - truncated"}));

  const auto statement = select("REPEAT('ab', 40000000)");
  EXPECT_EQ(Evaluator(settings).type(*statement.select.items[0].expr).length, Evaluator().type(*statement.select.items[0].expr).length);
}

// The manual's "Mathematical Functions": ABS, SIGN, FLOOR, CEILING (CEIL),
// ROUND, TRUNCATE and MOD, observed on MySQL 8.4.13, 2026-11-17. An exact
// argument gives an exact result: an integer's, or a DECIMAL rounded half
// away from zero (FLOOR and CEILING a BIGINT while 18 digits hold it; ROUND
// one digit wider for the carry, TRUNCATE not); anything else a DOUBLE,
// rounded half to even. MOD is the % operator.
TEST(ExecExpression, NumberFunctions) {
  check({
      {"ABS(-5)", "LONGLONG", 63, 2, 0, "NOT_NULL BINARY NUM", "5"},
      {"ABS(-2.50)", "NEWDECIMAL", 63, 5, 2, "NOT_NULL BINARY NUM", "2.50"},
      {"ABS(-1.5e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1.5"},
      {"ABS(NULL)", "DOUBLE", 63, 17, 0, "BINARY NUM", "NULL"},
      {"ABS('-3')", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "3"},
      {"ABS(18446744073709551615)", "LONGLONG", 63, 20, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551615"},
      {"ABS(0x41)", "DOUBLE", 63, 17, 0, "NOT_NULL UNSIGNED BINARY NUM", "65"},
      {"ABS(-9223372036854775807)", "LONGLONG", 63, 20, 0, "NOT_NULL BINARY NUM", "9223372036854775807"},
      {"SIGN(-5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "-1"},
      {"SIGN(0)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "0"},
      {"SIGN(2.5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "1"},
      {"SIGN(-1e0)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "-1"},
      {"SIGN(NULL)", "LONGLONG", 63, 21, 0, "BINARY NUM", "NULL"},
      {"SIGN('x')", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "0"},
      {"FLOOR(1.5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "1"},
      {"FLOOR(-1.5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "-2"},
      {"FLOOR(1.5e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1"},
      {"FLOOR(7)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "7"},
      {"FLOOR(NULL)", "DOUBLE", 63, 23, 31, "BINARY NUM", "NULL"},
      {"FLOOR('2.7')", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"FLOOR(12345678901234567.5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "12345678901234567"},
      {"FLOOR(-12345678901234567.5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "-12345678901234568"},
      {"FLOOR(123456789012345678.5)", "NEWDECIMAL", 63, 20, 0, "NOT_NULL BINARY NUM", "123456789012345678"},
      {"FLOOR(123456789012345678901.5)", "NEWDECIMAL", 63, 23, 0, "NOT_NULL BINARY NUM", "123456789012345678901"},
      {"FLOOR(18446744073709551615)", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551615"},
      {"CEILING(1.2)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "2"},
      {"CEIL(-1.2)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "-1"},
      {"CEILING(1.2e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"CEILING(5)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "5"},
      {"CEILING(99.99)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "100"},
      {"CEILING(0x41)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "65"},
      {"ROUND(1.5)", "NEWDECIMAL", 63, 3, 0, "NOT_NULL BINARY NUM", "2"},
      {"ROUND(2.5)", "NEWDECIMAL", 63, 3, 0, "NOT_NULL BINARY NUM", "3"},
      {"ROUND(-1.5)", "NEWDECIMAL", 63, 3, 0, "NOT_NULL BINARY NUM", "-2"},
      {"ROUND(-0.4)", "NEWDECIMAL", 63, 3, 0, "NOT_NULL BINARY NUM", "0"},
      {"ROUND(1.25,1)", "NEWDECIMAL", 63, 5, 1, "NOT_NULL BINARY NUM", "1.3"},
      {"ROUND(123.456,-1)", "NEWDECIMAL", 63, 5, 0, "NOT_NULL BINARY NUM", "120"},
      {"ROUND(1.234,5)", "NEWDECIMAL", 63, 6, 3, "NOT_NULL BINARY NUM", "1.234"},
      {"ROUND(9999999999999999.5)", "NEWDECIMAL", 63, 18, 0, "NOT_NULL BINARY NUM", "10000000000000000"},
      {"ROUND(1.5,NULL)", "NEWDECIMAL", 63, 3, 0, "BINARY NUM", "NULL"},
      {"ROUND(1.5e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"ROUND(2.5e0)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"ROUND(1.2345e0, 2)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1.23"},
      {"ROUND('1.5')", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "2"},
      {"ROUND(NULL)", "DOUBLE", 63, 23, 31, "BINARY NUM", "NULL"},
      {"ROUND(15)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "15"},
      {"ROUND(-15)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "-15"},
      {"ROUND(15,-1)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "20"},
      {"ROUND(18446744073709551615)", "LONGLONG", 63, 21, 0, "NOT_NULL UNSIGNED BINARY NUM", "18446744073709551615"},
      {"TRUNCATE(1.99,1)", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1.9"},
      {"TRUNCATE(-1.99,1)", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "-1.9"},
      {"TRUNCATE(1.99e0,1)", "DOUBLE", 63, 23, 31, "NOT_NULL BINARY NUM", "1.9"},
      {"TRUNCATE(199,-2)", "LONGLONG", 63, 21, 0, "NOT_NULL BINARY NUM", "100"},
      {"TRUNCATE(1.5,0)", "NEWDECIMAL", 63, 2, 0, "NOT_NULL BINARY NUM", "1"},
      {"TRUNCATE(1.5,3)", "NEWDECIMAL", 63, 4, 1, "NOT_NULL BINARY NUM", "1.5"},
      {"TRUNCATE(NULL,1)", "DOUBLE", 63, 23, 31, "BINARY NUM", "NULL"},
      {"TRUNCATE(1.5,NULL)", "NEWDECIMAL", 63, 2, 0, "BINARY NUM", "NULL"},
      {"MOD(7,3)", "LONGLONG", 63, 2, 0, "BINARY NUM", "1"},
      {"MOD(-7,3)", "LONGLONG", 63, 2, 0, "BINARY NUM", "-1"},
      {"MOD(7.5,2)", "NEWDECIMAL", 63, 4, 1, "BINARY NUM", "1.5"},
      {"MOD(7,0)", "LONGLONG", 63, 2, 0, "BINARY NUM", "NULL"},
      {"MOD(7e0,2)", "DOUBLE", 63, 23, 31, "BINARY NUM", "1"},
      {"7 MOD 3", "LONGLONG", 63, 2, 0, "BINARY NUM", "1"},
  });
  expect_error("ABS(-9223372036854775808)", 1690, "22003", "BIGINT value is out of range in 'abs(-(9223372036854775808))'");
}

TEST(ExecExpression, ColumnNames) {
  const auto names = [](const std::string& sql) {
    std::vector<std::string> out;
    for (const auto& item : select(sql).select.items) out.push_back(column_name(item, "utf8mb4", "utf8mb4"));
    return out;
  };
  EXPECT_EQ(names("1+1, 'abc', _latin1'x', 1 AS one, 'a' 'b', 0x41, @@version_comment"),
            (std::vector<std::string>{"1+1", "abc", "x", "one", "a", "0x41", "@@version_comment"}));
  // Names are held in utf8mb3: a character past the BMP becomes '?'
  // (observed).
  EXPECT_EQ(names("'\xF0\x9F\x98\x80', 'a\xF0\x9F\x98\x80"
                  "b', '\xF0\x9F\x98\x80' LIKE '_'"),
            (std::vector<std::string>{"?", "a?b", "'?' LIKE '_'"}));
}

// Observed on MySQL 8.4.13: each takes one argument.
TEST(ExecExpression, CaseFunctionsArguments) {
  expect_error("UPPER()", 1582, "42000", "Incorrect parameter count in the call to native function 'UPPER'");
  expect_error("LOWER(1, 2)", 1582, "42000", "Incorrect parameter count in the call to native function 'LOWER'");
  expect_error("UCASE()", 1582, "42000", "Incorrect parameter count in the call to native function 'UCASE'");
}

}  // namespace
}  // namespace kvasir::exec
