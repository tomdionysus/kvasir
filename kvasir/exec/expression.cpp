//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/expression.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "kvasir/catalog/table.h"
#include "kvasir/exec/charset.h"
#include "kvasir/exec/collation.h"
#include "kvasir/exec/literal.h"
#include "kvasir/exec/number_text.h"
#include "kvasir/exec/utf8.h"
#include "kvasir/exec/variables.h"
#include "kvasir/protocol/types.h"
#include "kvasir/sql/keywords.h"

namespace kvasir::exec {

namespace {

namespace f = protocol::field_type;
namespace c = protocol::column_flag;
using sql::Expr;
using sql::ExprKind;
// Wide enough that no sum or product of two 64-bit operands overflows it
// unseen; GCC and Clang both have it.
__extension__ typedef __int128 Int;

constexpr uint16_t binary_collation = protocol::collation::binary;
constexpr uint8_t any_decimals = protocol::not_fixed_decimals;
// The length MySQL gives a computed DOUBLE.
constexpr uint32_t double_length = 23;

[[noreturn]] void not_yet(const std::string& what) {
  throw SqlError(er_not_supported_yet, "42000", "This version of Kvasir doesn't yet support '" + what + "'");
}

}  // namespace

ResultType integer_type(int precision, bool is_unsigned, bool not_null) {
  ResultType t;
  t.field_type = f::longlong;
  t.collation = binary_collation;
  t.precision = precision;
  t.length = static_cast<uint32_t>(precision + (is_unsigned ? 0 : 1));
  t.flags = static_cast<uint16_t>(c::binary | c::num | (is_unsigned ? c::unsigned_ : 0) | (not_null ? c::not_null : 0));
  return t;
}

ResultType boolean_type(bool not_null) {
  auto t = integer_type(1, false, not_null);
  t.length = 1;
  return t;
}

ResultType decimal_type(int precision, int decimals, bool not_null) {
  ResultType t;
  t.field_type = f::newdecimal;
  t.collation = binary_collation;
  t.precision = precision;
  t.decimals = static_cast<uint8_t>(decimals);
  t.length = static_cast<uint32_t>(precision + (decimals > 0 ? 1 : 0) + 1);
  t.flags = static_cast<uint16_t>(c::binary | c::num | (not_null ? c::not_null : 0));
  return t;
}

int counted_precision(const Expr& e, const ResultType& type) {
  const bool written = e.kind == ExprKind::integer || e.kind == ExprKind::decimal;
  return written ? type.precision : std::min(type.precision, static_cast<int>(decimal_max_precision));
}

ResultType double_type(uint32_t length, bool not_null) {
  ResultType t;
  t.field_type = f::double_;
  t.collation = binary_collation;
  t.length = length;
  t.decimals = any_decimals;
  t.precision = static_cast<int>(length) - 1;
  t.flags = static_cast<uint16_t>(c::binary | c::num | (not_null ? c::not_null : 0));
  return t;
}

namespace {

bool not_null(const ResultType& t) { return (t.flags & c::not_null) != 0; }

// How arithmetic treats an operand.
enum class Domain { integer, decimal, real };

Domain domain_of(const ResultType& t) {
  // A DATE, TIME or DATETIME is the number its digits make, a DECIMAL with
  // a fraction.
  if (is_temporal_type(t)) return t.decimals ? Domain::decimal : Domain::integer;
  // A table's column may be any of the integer types.
  if (t.field_type == f::longlong || t.field_type == f::long_ || t.field_type == f::int24 || t.field_type == f::short_ || t.field_type == f::tiny ||
      t.field_type == f::year)
    return Domain::integer;
  if (t.field_type == f::newdecimal) return Domain::decimal;
  // A hex or bit literal is an unsigned integer in a numeric context.
  if (t.number_string) return Domain::integer;
  return Domain::real;
}

bool is_string(const ResultType& t) {
  return t.field_type == f::var_string || t.field_type == f::string || t.field_type == f::blob || t.field_type == f::tiny_blob ||
         t.field_type == f::medium_blob || t.field_type == f::long_blob;
}
bool is_text(const ResultType& t) { return is_string(t) && t.collation != binary_collation; }
// utf8mb4_bin, utf8mb4_0900_bin, utf8mb3_bin, latin1_bin and ascii_bin
// (observed: UPPER of information_schema's DATA_TYPE is flagged BINARY).
bool is_bin(uint16_t collation) { return collation == 46 || collation == 309 || collation == 83 || collation == 47 || collation == 65; }

size_t characters(const std::string& s) {
  size_t n = 0;
  for (const char ch : s)
    if ((static_cast<uint8_t>(ch) & 0xc0) != 0x80) ++n;
  return n;
}

bool arithmetic(const std::string& op) { return op == "+" || op == "-" || op == "*" || op == "/" || op == "DIV" || op == "%"; }
bool comparison(const std::string& op) { return op == "=" || op == "<=>" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">="; }
bool logical(const std::string& op) { return op == "AND" || op == "OR" || op == "XOR"; }
bool bitwise(const std::string& op) { return op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>"; }

// The written digits of an integer literal, without leading zeros.
std::string_view significant(std::string_view digits) {
  const auto first = digits.find_first_not_of('0');
  return first == std::string_view::npos ? std::string_view("0") : digits.substr(first);
}

std::optional<uint64_t> parse_uint(std::string_view digits) {
  uint64_t v = 0;
  const auto r = std::from_chars(digits.data(), digits.data() + digits.size(), v);
  if (r.ec != std::errc() || r.ptr != digits.data() + digits.size()) return std::nullopt;
  return v;
}

double parse_double(std::string_view text) {
  double v = 0;
  std::from_chars(text.data(), text.data() + text.size(), v);
  return v;
}

// A DECIMAL literal's text as MySQL reads it: of the zeros it starts with, one
// is kept (observed: 007.5 has the digits of 07.5).
HeldLiteral written_literal(std::string_view text) {
  while (text.starts_with("00")) text.remove_prefix(1);
  return held_literal(text);
}

}  // namespace

bool is_string_type(const ResultType& t) { return is_string(t); }
bool is_number_type(const ResultType& t) { return !is_string(t) && !is_temporal_type(t) && t.field_type != f::null; }
bool is_bin_collation(uint16_t collation) { return is_bin(collation); }

namespace {

// VALUES(column), as ON DUPLICATE KEY UPDATE writes it.
bool is_values(const Expr& e) {
  return e.kind == ExprKind::call && sql::same_word(e.value, "VALUES") && e.args.size() == 1 && e.args[0] && e.args[0]->kind == ExprKind::column;
}

ResultType null_type() {
  ResultType t;
  t.field_type = f::null;
  t.collation = binary_collation;
  t.flags = c::binary | c::num;
  return t;
}

bool is_integer(const ResultType& t) {
  return t.field_type == f::longlong || t.field_type == f::long_ || t.field_type == f::int24 || t.field_type == f::short_ || t.field_type == f::tiny;
}

// The digits an integer of this type can hold.
int integer_digits(const ResultType& t) {
  switch (t.field_type) {
    case f::tiny:
      return 3;
    case f::short_:
      return 5;
    case f::int24:
      return 8;
    case f::long_:
      return 10;
    default:
      return t.is_unsigned() ? 20 : 19;
  }
}

// A literal's characters. In utf8mb3 each byte of one past the BMP is a
// character (observed: 'a' before one is 5 long).
size_t literal_characters(const std::string& s, uint16_t collation) {
  size_t n = characters(s);
  const auto* info = find_collation(collation);
  if (info && info->charset == "utf8mb3")
    for (const char ch : s)
      if ((static_cast<uint8_t>(ch) & 0xf8) == 0xf0) n += 3;
  return n;
}

bool is_blob(uint8_t type) { return type == f::blob || type == f::tiny_blob || type == f::medium_blob || type == f::long_blob; }

// IFNULL, COALESCE, NULLIF and IF (CASE is its own kind of node).
bool is_flow_control(const Expr& e) {
  return e.kind == ExprKind::call && (e.value == "IFNULL" || e.value == "COALESCE" || e.value == "NULLIF" || e.value == "IF");
}

}  // namespace

uint32_t widest_character(uint16_t collation) {
  if (collation == binary_collation) return 1;
  const auto* info = find_collation(collation);
  return info ? static_cast<uint32_t>(catalog::max_bytes_per_character(info->charset)) : 4;
}

ResultType reported(const ResultType& type, std::optional<uint16_t> results) {
  if (!results || type.collation == binary_collation) return type;
  ResultType t = type;
  const uint64_t to = widest_character(*results);
  const uint64_t length = is_blob(type.field_type) ? uint64_t{type.length} * to : uint64_t{type.length} / widest_character(type.collation) * to;
  t.length = static_cast<uint32_t>(std::min<uint64_t>(length, UINT32_MAX));
  t.collation = *results;
  return t;
}

ResultType told(const ResultType& type, uint16_t collation) {
  if (!type.told_as) return type;
  ResultType t = type;
  t.told_as = 0;
  t.field_type = type.told_as;
  if (type.field_type == f::null) return t;
  t.collation = collation;
  t.length = type.length * widest_character(collation);
  if (is_string(t)) t.decimals = any_decimals;
  t.flags = static_cast<uint16_t>(t.flags & ~c::binary);
  return t;
}

// Whether an expression names a column anywhere in it.
bool mentions_column(const sql::Expr& e) {
  // A subquery may read the outer row (a correlated one).
  if (e.kind == sql::ExprKind::column || e.kind == sql::ExprKind::subquery) return true;
  for (const auto& a : e.args)
    if (a && mentions_column(*a)) return true;
  return (e.operand && mentions_column(*e.operand)) || (e.otherwise && mentions_column(*e.otherwise));
}

ResultType column_as_expression(const ResultType& column) {
  ResultType t = column;
  if (is_temporal_type(column)) {
    // A derived table's is told in the connection's character set.
    t.length /= widest_character(column.collation);
    t.collation = binary_collation;
  }
  // A derived table's NULL, told as a string.
  if (column.field_type == f::null && column.told_as) {
    t.decimals = any_decimals;
    t.flags = c::binary;
    return t;
  }
  const bool unsigned_ = column.is_unsigned();
  if (is_string(column)) {
    t.decimals = any_decimals;
    // A TEXT's length counted in characters once more (observed: a TEXT
    // column is 262140 under utf8mb4 results, MIN of it 1048560).
    if (column.field_type == f::blob && column.collation != binary_collation)
      t.length = static_cast<uint32_t>(std::min<uint64_t>(uint64_t{column.length} * widest_character(column.collation), UINT32_MAX));
    t.flags = static_cast<uint16_t>(column.collation == binary_collation || (column.flags & c::binary) ? c::binary : 0);
    return t;
  }
  // At least the column's own length (observed: information_schema's
  // CHARACTER_OCTET_LENGTH, a BIGINT of length 21, stays 21 in a CASE).
  if (column.flags & c::zerofill) t.zero_fill = column.length;
  if (is_integer(column)) t.length = std::max(column.length, static_cast<uint32_t>(integer_digits(column) + (unsigned_ ? 0 : 1)));
  t.flags = static_cast<uint16_t>(c::binary | (is_temporal_type(column) ? 0 : c::num) | (unsigned_ ? c::unsigned_ : 0));
  return t;
}

uint32_t expression_length(const ResultType& t) {
  // Only a column's own type has a number without the BINARY flag.
  return is_integer(t) && !(t.flags & c::binary) ? column_as_expression(t).length : t.length;
}

// Past 30 decimals it has none fixed (observed).
ResultType double_type_of(uint32_t whole, int decimals, bool not_null) {
  if (decimals > static_cast<int>(decimal_max_scale)) return double_type(double_length, not_null);
  auto t = double_type(whole + static_cast<uint32_t>(decimals), not_null);
  t.decimals = static_cast<uint8_t>(decimals);
  return t;
}

int real_decimals(const ResultType& t) {
  if (t.number_string) return 0;
  // A NULL that is a derived table's column is read as a string (observed).
  if (t.field_type == f::null) return t.told_as ? any_decimals : 0;
  if (is_string_type(t)) return any_decimals;
  return is_integer(t) ? 0 : t.decimals;
}

uint32_t whole_length(const ResultType& t) {
  if (t.field_type == f::null) return 0;
  const auto length = expression_length(t);
  return length - std::min(length, static_cast<uint32_t>(real_decimals(t)));
}

bool ResultType::nullable() const noexcept { return (flags & c::not_null) == 0; }
bool ResultType::is_unsigned() const noexcept { return (flags & c::unsigned_) != 0; }

namespace {

// A double's shortest digits in fixed notation with `decimals` places, or
// nothing when it needs more of them.
std::optional<std::string> padded_double(double v, int decimals) {
  if (!std::isfinite(v)) return std::nullopt;
  char buffer[64];
  const auto end = std::to_chars(buffer, buffer + sizeof buffer, v, std::chars_format::scientific).ptr;
  // [-]d[.ddd]e(+|-)xx
  const std::string_view text(buffer, static_cast<size_t>(end - buffer));
  const bool negative = text.front() == '-';
  const auto e = text.find('e');
  std::string digits;
  for (const char ch : text.substr(0, e))
    if (ch >= '0' && ch <= '9') digits.push_back(ch);
  int exponent = 0;
  std::from_chars(text.data() + e + (text[e + 1] == '+' ? 2 : 1), end, exponent);
  while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
  if (v == 0) exponent = 0;
  const int places = static_cast<int>(digits.size()) - 1 - exponent;
  if (places > decimals) return std::nullopt;
  if (exponent < 0) {
    digits.insert(0, static_cast<size_t>(-exponent), '0');
    exponent = 0;
  }
  digits.resize(static_cast<size_t>(exponent + 1 + decimals), '0');
  if (decimals > 0) digits.insert(static_cast<size_t>(exponent + 1), ".");
  return (negative ? "-" : "") + digits;
}

}  // namespace

ResultType held_decimal(ResultType t, bool literal) {
  const bool past = t.decimals > decimal_max_scale && (literal || t.decimals <= decimal_max_precision);
  const auto drop = [&] {
    t.length -= t.decimals - uint32_t{decimal_max_scale};
    t.precision -= t.decimals - decimal_max_scale;
    t.decimals = decimal_max_scale;
  };
  if (past && literal) drop();
  t.precision = std::min(t.precision, static_cast<int>(decimal_max_precision));
  if (t.decimals > 0) t.length = std::min(t.length, uint32_t{decimal_max_precision + 2});
  if (past && !literal) drop();
  t.decimals = std::min<uint8_t>(t.decimals, decimal_max_scale);
  return t;
}

Value as_field_value(Value value, const ResultType& type) {
  const auto* d = std::get_if<Decimal>(&value);
  if (!d || type.field_type != f::newdecimal) return value;
  const auto field = held_decimal(type);
  return d->held(field.decimals, field.precision);
}

Value as_sort_key(Value value, const ResultType& type) {
  const auto* d = std::get_if<Decimal>(&value);
  if (!d || type.field_type != f::newdecimal || d->frac() <= type.decimals) return value;
  return d->rounded(type.decimals);
}

std::optional<std::string> to_text(const Value& value, const ResultType& type) {
  struct Visitor {
    const ResultType& type;
    std::optional<std::string> operator()(std::monostate) const { return std::nullopt; }
    std::optional<std::string> operator()(int64_t v) const { return std::to_string(v); }
    std::optional<std::string> operator()(uint64_t v) const { return std::to_string(v); }
    std::optional<std::string> operator()(const Decimal& v) const {
      return type.own_scale || type.decimals == any_decimals ? v.to_string() : v.text(type.decimals);
    }
    // A FLOAT result (MIN of a FLOAT column) is shown as a FLOAT column is:
    // six digits. Either kind has its decimals where they are fixed: a
    // DOUBLE(M,D)'s, and what is computed from one (observed).
    std::optional<std::string> operator()(double v) const {
      const bool real = type.field_type == f::float_ || type.field_type == f::double_;
      if (!real) return format_double(v);
      if (type.decimals == any_decimals) return type.field_type == f::float_ ? format_float_display(v) : format_double(v);
      // The digits that read back the same, with zeros after them, where they
      // need no more decimals; else rounded.
      if (auto text = padded_double(v, type.decimals)) return text;
      // The largest DOUBLE's 309 digits and 30 decimals.
      char buffer[384];
      std::snprintf(buffer, sizeof buffer, "%.*f", static_cast<int>(type.decimals), v);
      return std::string(buffer);
    }
    std::optional<std::string> operator()(const std::string& v) const { return v; }
  };
  return std::visit(Visitor{type}, value);
}

std::optional<std::string> read_text(const Value& value, const ResultType& type) {
  const auto* real = std::get_if<double>(&value);
  auto text = real && type.whole_float && type.decimals == any_decimals ? format_double(*real) : to_text(value, type);
  const uint32_t width = type.flags & c::zerofill ? type.length : type.zero_fill;
  if (text && !std::holds_alternative<std::string>(value) && text->size() < width) text->insert(0, width - text->size(), '0');
  return text;
}

Evaluator::Evaluator(EvalSettings settings) : Evaluator(std::move(settings), std::make_shared<KnownByExpr>()) {}

Evaluator::Evaluator(EvalSettings settings, std::shared_ptr<KnownByExpr> known) : _settings(std::move(settings)), _known(std::move(known)) {}

ResultType Evaluator::type(const Expr& e) const {
  settle(e);
  // An operand with none of its own is as quick to ask again.
  if (e.args.empty() && !e.operand && !e.otherwise && !e.query) return typed(e);
  if (const auto found = _known->find(&e); found != _known->end() && found->second.type) return *found->second.type;
  const auto t = typed(e);
  (*_known)[&e].type = t;
  return t;
}

ResultType Evaluator::typed(const Expr& e) const {
  switch (e.kind) {
    case ExprKind::null:
      return null_type();
    case ExprKind::boolean:
      return boolean_type(true);
    case ExprKind::integer: {
      const auto digits = significant(e.value);
      const int precision = static_cast<int>(e.value.size());
      const auto v = parse_uint(digits);
      if (v && *v <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return integer_type(precision, false, true);
      if (v) return integer_type(precision, true, true);
      return decimal_type(held_literal(digits).over ? decimal_max_precision : precision, 0, true);
    }
    case ExprKind::decimal: {
      const auto held = written_literal(e.value);
      return decimal_type(held.whole + held.fraction, held.fraction, true);
    }
    case ExprKind::floating:
      return double_type(static_cast<uint32_t>(e.value.size()), true);
    case ExprKind::string: {
      ResultType t;
      t.field_type = f::var_string;
      if (sql::same_word(e.charset, "binary")) {
        t.collation = binary_collation;
        t.length = static_cast<uint32_t>(e.value.size());
        t.decimals = any_decimals;
        t.flags = c::not_null | c::binary;
        return t;
      }
      // With an introducer, its set's default collation, whatever the
      // connection's is (observed).
      const bool own = !e.charset.empty();
      t.collation = own ? introduced(e.charset).id : _settings.result_collation;
      t.length = static_cast<uint32_t>(literal_characters(e.value, t.collation)) * (own ? widest_character(t.collation) : _settings.result_max_bytes);
      t.decimals = any_decimals;
      t.flags = static_cast<uint16_t>(c::not_null | (!own && _settings.result_collation_binary ? c::binary : 0));
      return t;
    }
    case ExprKind::hex:
    case ExprKind::bits: {
      ResultType t;
      t.field_type = f::var_string;
      t.collation = binary_collation;
      t.length = static_cast<uint32_t>(e.value.size());
      // Its digits are its largest value's (observed: SUM of a one-byte
      // literal has precision 3 + 22, AVG of two bytes 5 + 4).
      static constexpr std::array<int, 9> literal_digits = {1, 3, 5, 8, 10, 13, 15, 17, 20};
      t.precision = literal_digits[std::min<size_t>(e.value.size(), literal_digits.size() - 1)];
      t.number_string = true;
      t.flags = static_cast<uint16_t>(c::not_null | c::binary | (e.kind == ExprKind::hex ? c::unsigned_ : 0));
      return t;
    }
    case ExprKind::unary: {
      const auto a = type(*e.args[0]);
      if (e.value == "NOT") return boolean_type(not_null(a));
      if (e.value == "~") {
        auto t = integer_type(21, true, not_null(a));
        return t;
      }
      if (e.value != "-") not_yet(e.value);
      // A DATE, TIME or DATETIME negated is a DOUBLE at its fraction's digits
      // (observed: -DATE is 17 long, -TIME '10:00:00.25' 19 with 2).
      // So is a hex or bit literal, with none.
      if (is_temporal_type(a) || a.number_string) {
        return double_type_of(double_whole, real_decimals(a), not_null(a));
      }
      const auto domain = domain_of(a);
      if (a.field_type == f::null || is_text(a) || domain == Domain::real) return double_type_of(double_whole, real_decimals(a), not_null(a));
      if (domain == Domain::decimal) return decimal_type(a.precision, a.decimals, not_null(a));
      // A constant at or past 2^63 as an unsigned word becomes DECIMAL, but for
      // the literal 9223372036854775808.
      Evaluator scratch(_settings, _known);
      const auto v = scratch.value(*e.args[0]);
      uint64_t bits = 0;
      if (const auto* i = std::get_if<int64_t>(&v)) bits = static_cast<uint64_t>(*i);
      if (const auto* u = std::get_if<uint64_t>(&v)) bits = *u;
      const uint64_t least = uint64_t{1} << 63;
      if (bits >= least && !(bits == least && e.args[0]->kind == ExprKind::integer)) return decimal_type(a.precision, 0, not_null(a));
      return integer_type(a.precision, false, not_null(a));
    }
    case ExprKind::binary: {
      if (comparison(e.value) && (arity(*e.args[0]) > 1 || arity(*e.args[1]) > 1)) return row_type(e);
      const auto a = type(*e.args[0]);
      const auto b = type(*e.args[1]);
      const auto& op = e.value;
      const bool both = not_null(a) && not_null(b);
      if (comparison(op)) {
        string_collation({{e.args[0].get(), a}, {e.args[1].get(), b}}, op);
        // ANY or ALL over a subquery may be NULL (observed).
        if (e.args[1]->kind == ExprKind::subquery && !e.args[1]->scope.empty()) return boolean_type(false);
        return boolean_type(op == "<=>" || both);
      }
      if (logical(op)) return boolean_type(both);
      if (bitwise(op)) return integer_type(21, true, both);
      if (!arithmetic(op)) not_yet(op);
      const auto da = domain_of(a);
      const auto db = domain_of(b);
      const bool real = da == Domain::real || db == Domain::real;
      const bool decimal = !real && (da == Domain::decimal || db == Domain::decimal);
      const bool divides = op == "/" || op == "DIV" || op == "%";
      const bool result_not_null = both && !divides;
      // The digits a whole quotient has at the most (observed).
      constexpr int quotient_digits = 21;
      const int pa = a.precision, pb = b.precision;
      const int sa = da == Domain::decimal ? a.decimals : 0, sb = db == Domain::decimal ? b.decimals : 0;
      if (op == "DIV") {
        // The left's whole digits and the right's decimals; a string counts
        // its characters on either side, and NULL none (observed). It is one
        // long at the least.
        const auto quotient = [&](int precision) {
          auto t = integer_type(precision, a.is_unsigned() || b.is_unsigned(), false);
          t.length = std::max(t.length, uint32_t{1});
          return t;
        };
        if (real) {
          constexpr int most = quotient_digits;
          const auto digits = [&](const ResultType& t, int own) {
            if (t.field_type == f::null) return 0;
            if (is_string(t) && !t.number_string) return static_cast<int>(std::min<uint32_t>(t.length / widest_character(t.collation), most));
            if (domain_of(t) != Domain::real) return own;
            const bool fixed = t.decimals != any_decimals;
            if (&t == &b) return fixed ? static_cast<int>(t.decimals) : most;
            // A DOUBLE's whole digits are the most less its decimals, a
            // FLOAT's its length less them (observed).
            const int length = t.field_type == f::float_ ? static_cast<int>(t.length) : most + 1;
            return fixed || t.field_type == f::float_ ? std::max(length - (fixed ? t.decimals : 0), 0) : most;
          };
          return quotient(std::min(digits(a, pa - sa) + digits(b, sb), most));
        }
        return quotient(std::min(pa - sa + sb, quotient_digits));
      }
      if (real) {
        // Room for the wider whole part, a quotient for its left's, and the
        // most decimals (observed).
        const int decimals = std::max(real_decimals(a), real_decimals(b));
        if (op == "/") return double_type_of(std::min(whole_length(a), double_whole), decimals + _settings.div_precision_increment, false);
        return double_type_of(std::max(whole_length(a), whole_length(b)), decimals, result_not_null);
      }
      const int ca = counted_precision(*e.args[0], a), cb = counted_precision(*e.args[1], b);
      if (op == "/") {
        // The digits are counted with every decimal, those past the scale a
        // DECIMAL stops at too (observed).
        const int increment = _settings.div_precision_increment;
        const int scale = std::min(sa + increment, static_cast<int>(decimal_max_scale));
        return decimal_type(std::min(ca + sb + increment, static_cast<int>(decimal_max_precision)), scale, false);
      }
      if (op == "%") {
        // As precise as the more precise of the two, a sign's place beside it
        // even where it is UNSIGNED, as the left is (observed).
        const int precision = std::max(ca, cb);
        auto t = decimal ? decimal_type(precision, std::max(sa, sb), false) : integer_type(precision, a.is_unsigned(), false);
        if (!decimal) t.length = static_cast<uint32_t>(precision + 1);
        if (a.is_unsigned()) t.flags |= c::unsigned_;
        return t;
      }
      if (decimal) {
        // A product's precision stops at 65; a sum's does not (observed).
        if (op == "*")
          return decimal_type(std::min(pa + pb, static_cast<int>(decimal_max_precision)), std::min(sa + sb, static_cast<int>(decimal_max_scale)),
                              result_not_null);
        const int scale = std::max(sa, sb);
        const int whole = std::max(ca - sa, cb - sb);
        return decimal_type(whole + 1 + scale, scale, result_not_null);
      }
      if (op == "*") return integer_type(pa + pb, a.is_unsigned() || b.is_unsigned(), result_not_null);
      return integer_type(std::max(pa, pb) + 1, a.is_unsigned() || b.is_unsigned(), result_not_null);
    }
    case ExprKind::is:
      type(*e.args[0]);
      return boolean_type(true);
    case ExprKind::row:
      // A row where one value belongs (observed).
      throw SqlError(1241, "21000", "Operand should contain 1 column(s)");
    case ExprKind::in:
    case ExprKind::between: {
      if (e.kind == ExprKind::in && arity(*e.args[0]) > 1) return row_type(e);
      bool all = true;
      std::vector<Operand> operands;
      for (const auto& arg : e.args) {
        operands.push_back({arg.get(), type(*arg)});
        all = all && not_null(operands.back().type);
        // IN over a subquery may be NULL (observed).
        if (arg->kind == ExprKind::subquery) all = false;
      }
      string_collation(operands, e.kind == ExprKind::in ? " IN " : "between");
      return boolean_type(all);
    }
    case ExprKind::subquery:
      return subquery_type(e);
    case ExprKind::like: {
      const auto a = type(*e.args[0]);
      const auto b = type(*e.args[1]);
      string_collation({{e.args[0].get(), a}, {e.args[1].get(), b}}, "like");
      if (e.args.size() > 2) type(*e.args[2]);
      return boolean_type(not_null(a) && not_null(b));
    }
    case ExprKind::collate: {
      // In the collation named, flagged BINARY for a _bin collation, and
      // never NOT NULL (observed).
      const auto operand = type(*e.args[0]);
      const uint16_t collation = explicit_collation(e);
      ResultType t;
      t.field_type = f::var_string;
      t.collation = collation;
      t.length = is_string(operand) ? operand.length : expression_length(operand) * _settings.result_max_bytes;
      t.decimals = any_decimals;
      t.flags = static_cast<uint16_t>(is_bin(collation) ? c::binary : 0);
      return t;
    }
    case ExprKind::regexp:
      not_yet("REGEXP");
    case ExprKind::column: {
      if (const auto found = found_column(e.path)) return found->type;
      std::string name;
      for (size_t i = 0; i < e.path.size(); ++i) name += (i ? "." : "") + e.path[i];
      throw SqlError(er_bad_field_error, "42S22", "Unknown column '" + name + "' in 'field list'");
    }
    case ExprKind::call:
      if (e.value == "CAST" || e.value == "TEMPORAL") return cast_type(e);
      if (const auto t = time_function(e)) return *t;
      if (const auto t = date_function(e)) return *t;
      if (const auto t = interval_function(e)) return *t;
      if (const auto t = format_function(e)) return *t;
      if (const auto t = time_arithmetic(e)) return *t;
      if (is_aggregate(e)) {
        if (_settings.aggregates)
          if (const auto t = _settings.aggregates->aggregate_type(e)) return *t;
        throw SqlError(er_invalid_group_func_use, "HY000", "Invalid use of group function");
      }
      if (is_flow_control(e)) return flow_type(e).type;
      if (const auto m = string_function(e)) return m->type;
      if (const auto t = number_function(e)) return *t;
      if (e.args.empty() && !e.star && _settings.variables) {
        ResultType t;
        Value unused;
        if (_settings.variables->session_function(e.value, t, unused)) return t;
      }
      if (const auto found = inserted(e)) return found->type;
      if (is_values(e)) {
        // NULL anywhere else (observed), once its column is found.
        type(*e.args[0]);
        return null_type();
      }
      not_yet("function " + e.value);
    case ExprKind::case_when:
      return flow_type(e).type;
    case ExprKind::user_variable:
      if (!_settings.variables) not_yet("variables");
      return _settings.variables->user_type(e.value);
    case ExprKind::system_variable:
      if (!_settings.variables) not_yet("variables");
      return _settings.variables->system_type(e.scope, e.value);
    case ExprKind::placeholder:
      return parameter(e).type;
    default:
      not_yet("this expression");
  }
}

bool Parameter::unread() const noexcept { return string && std::holds_alternative<std::string>(value) && !is_string_type(type); }

Value Evaluator::given(const Expr& e) {
  if (e.kind == ExprKind::placeholder && parameter(e).unread()) return parameter(e).value;
  return value(e);
}

std::optional<std::string> Evaluator::text_of(const Expr& e) {
  const auto t = type(e);
  const bool takes_one = e.kind == ExprKind::case_when || (e.kind == ExprKind::call && (e.value == "IF" || e.value == "NULLIF"));
  // NULLIF of a string taken as an integer is that integer's text.
  const bool taken_integer = e.value == "NULLIF" && takes_one && is_string(type(*e.args[0]));
  if (!takes_one || taken_integer || !is_number_type(t)) return read_text(given(e), t);
  const auto* taken = chosen(e);
  return taken ? text_of(*taken) : std::nullopt;
}

Value Evaluator::shown(const Expr& e) { return e.kind == ExprKind::placeholder && parameter(e).type.field_type == f::newdecimal ? given(e) : value(e); }

std::pair<Value, ResultType> Evaluator::stored(const Expr& e) {
  if (e.kind != ExprKind::placeholder || !parameter(e).unread()) return {value(e), type(e)};
  const auto& text = parameter(e).value;
  ResultType t;
  t.field_type = f::var_string;
  t.collation = _settings.result_collation;
  t.length = static_cast<uint32_t>(std::get<std::string>(text).size());
  t.decimals = protocol::not_fixed_decimals;
  t.parameter_text = true;
  return {text, t};
}

Value Evaluator::read_parameter(const Expr& e, const ResultType& as) {
  const auto& value = parameter(e).value;
  const auto& text = std::get<std::string>(value);
  if (is_temporal_type(as)) return temporal_value(value, stored(e).second, temporal_kind_of(as), as.decimals);
  const auto incorrect = [&](const char* type) {
    _warnings.push_back({"Warning", er_truncated_wrong_value, std::string("Truncated incorrect ") + type + " value: '" + text + "'"});
  };
  if (as.field_type == f::double_) return real(value, stored(e).second);
  if (as.field_type == f::newdecimal) {
    const auto n = leading(text, true);
    if (n.rest) incorrect("DECIMAL");
    return read_decimal(n);
  }
  const auto n = leading_integer(text);
  if (n.rest || n.over) incorrect("INTEGER");
  return as.is_unsigned() ? Value{n.bits} : Value{static_cast<int64_t>(n.bits)};
}

std::optional<Evaluator::Typed> Evaluator::reread(const Expr& e, const std::vector<ResultType>& beside) {
  if (e.kind != ExprKind::placeholder || !parameter(e).unread() || is_temporal_type(parameter(e).type)) return std::nullopt;
  if (domain_of(parameter(e).type) != Domain::integer) return std::nullopt;
  std::optional<ResultType> as;
  for (const auto& t : beside) {
    if (is_temporal_type(t) || t.field_type == f::null || domain_of(t) == Domain::integer) continue;
    if (domain_of(t) == Domain::real) {
      as = double_parameter();
    } else if (!as) {
      as = decimal_parameter();
    }
  }
  if (!as) return std::nullopt;
  return Typed{read_parameter(e, *as), *as};
}

const Parameter& Evaluator::parameter(const Expr& e) const {
  const size_t i = std::stoul(e.value);
  if (!_settings.parameters || i >= _settings.parameters->size()) not_yet("placeholders");
  return (*_settings.parameters)[i];
}

namespace {

std::string collation_text(uint16_t id) {
  const auto* info = find_collation(id);
  return info ? info->name : std::to_string(id);
}

std::string lower_text(const std::string& s) {
  std::string out;
  for (const char ch : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  return out;
}

// How much a character set holds: each holds every character of those below
// it (utf8mb4, utf8mb3, latin1, ascii); 0 for any other.
int breadth(std::string_view charset) {
  static constexpr std::array<std::string_view, 4> narrowest_first = {"ascii", "latin1", "utf8mb3", "utf8mb4"};
  const auto at = std::find(narrowest_first.begin(), narrowest_first.end(), charset);
  return at == narrowest_first.end() ? 0 : static_cast<int>(at - narrowest_first.begin()) + 1;
}

// Of two collations, the one whose character set holds the other's
// (observed); nothing for two of one set.
std::optional<uint16_t> superset(uint16_t a, uint16_t b) {
  const auto* x = find_collation(a);
  const auto* y = find_collation(b);
  if (!x || !y) return std::nullopt;
  const int wide_a = breadth(x->charset), wide_b = breadth(y->charset);
  if (wide_a == 0 || wide_b == 0 || wide_a == wide_b) return std::nullopt;
  return wide_a > wide_b ? a : b;
}

std::string coercibility_text(int coercibility) {
  static const char* const names[] = {"EXPLICIT", "NONE", "IMPLICIT", "SYSCONST", "COERCIBLE", "NUMERIC", "IGNORABLE"};
  return names[coercibility];
}

// The operation as MySQL names it in an illegal mix.
std::string operation_text(const std::string& op) { return op == "!=" ? "<>" : op; }

}  // namespace

std::pair<uint16_t, int> Evaluator::derivation(const Expr& e, const ResultType& t) const {
  switch (e.kind) {
    case ExprKind::placeholder:
      return {t.collation, coercible_coercibility};
    case ExprKind::string:
      return {t.collation, coercible_coercibility};
    case ExprKind::hex:
    case ExprKind::bits:
      return {binary_collation, coercible_coercibility};
    case ExprKind::user_variable:
      return {t.collation, implicit_coercibility};
    case ExprKind::call:
      // MIN and MAX hold their argument's collation.
      if (is_aggregate(e) && !e.args.empty()) {
        const auto& rows = _settings.aggregates ? _settings.aggregates->row_evaluator() : *this;
        return rows.derivation(*e.args[0], rows.type(*e.args[0]));
      }
      if (is_flow_control(e)) return flow_type(e).derivation;
      if (const auto m = string_function(e)) return m->derivation;
      // A cast and VALUES() hold theirs as a column does, the session's own
      // functions (USER()) the server's, and any other, a date's text or a
      // name, the connection's as a literal does (observed).
      if (e.value == "CAST") return {t.collation, implicit_coercibility};
      if (const auto found = inserted(e)) return {found->collation, implicit_coercibility};
      if (e.args.empty()) return {utf8mb3_general_ci, sysconst_coercibility};
      return {t.collation, coercible_coercibility};
    case ExprKind::case_when:
      return flow_type(e).derivation;
    case ExprKind::system_variable:
      return {utf8mb3_general_ci, sysconst_coercibility};
    case ExprKind::collate: {
      auto& known = (*_known)[&e].derivation;
      if (!known) known = Derivation{explicit_collation(e), explicit_coercibility};
      return *known;
    }
    case ExprKind::column:
      if (const auto found = found_column(e.path)) return {found->collation, found->text ? found->text().told().derivation.second : implicit_coercibility};
      not_yet("comparing these strings");
    case ExprKind::subquery:
      // As what it selects holds it (observed: a literal's is COERCIBLE).
      return text_operand(e).derivation;
    default:
      not_yet("comparing these strings");
  }
}

uint16_t Evaluator::compared_under(const Expr& e) const {
  const auto t = type(e);
  if (!is_string(t)) return 0;
  // A column's own: how strongly it holds it, which may be refused, is not
  // asked.
  const auto found = e.kind == ExprKind::column ? found_column(e.path) : std::nullopt;
  const auto collation = found ? found->collation : derivation(e, t).first;
  if (!collation_by_id(collation)) not_yet("comparing strings under " + collation_text(collation));
  return collation;
}

std::optional<ColumnSource::Found> Evaluator::found_column(const std::vector<std::string>& path) const {
  if (_settings.columns)
    if (auto found = _settings.columns->find_column(path)) return found;
  if (_settings.outer) return _settings.outer->find_column(path);
  return std::nullopt;
}

std::string Evaluator::charset_of(const Expr& e, const ResultType& t) const {
  if (!is_string(t)) {
    // NULL is a binary string; a number becomes one in the connection's
    // character set (observed).
    if (t.field_type == f::null) return "binary";
    const auto* connection = find_collation(_settings.result_collation);
    return connection ? connection->charset : "utf8mb4";
  }
  const auto* info = find_collation(derivation(e, t).first);
  return info ? info->charset : "binary";
}

std::string Evaluator::text_charset(const Expr& e) const { return charset_of(e, type(e)); }

uint16_t Evaluator::explicit_collation(const Expr& e) const {
  const auto& operand = *e.args[0];
  const auto charset = charset_of(operand, type(operand));
  const auto not_valid = [&]() { return SqlError(1253, "42000", "COLLATION '" + e.value + "' is not valid for CHARACTER SET '" + charset + "'"); };
  const auto* info = find_collation(without_utf8_alias(e.value));
  if (!info) {
    // A collation of a character set Kvasir does not convert is MySQL's, and
    // not valid for any operand Kvasir holds.
    if (charset_not_converted(std::string_view(e.value).substr(0, e.value.find('_')))) throw not_valid();
    throw SqlError(1273, "HY000", "Unknown collation: '" + e.value + "'");
  }
  if (!sql::same_word(info->charset, charset)) throw not_valid();
  return info->id;
}

std::optional<ColumnSource::Found> Evaluator::inserted(const sql::Expr& e) const {
  if (!is_values(e) || !_settings.columns) return std::nullopt;
  return _settings.columns->inserted_column(e.args[0]->path.back());
}

std::optional<uint16_t> Evaluator::string_collation(const std::vector<Operand>& operands, const std::string& operation) const {
  // Only strings take part; the first operand must be one, and with two
  // operands both must, or they compare as numbers.
  std::vector<Derivation> strings;
  std::vector<const Expr*> exprs;
  for (size_t i = 0; i < operands.size(); ++i) {
    if (!is_string(operands[i].type)) {
      if (i == 0 || operands.size() == 2) return std::nullopt;
      continue;
    }
    strings.push_back(derivation(*operands[i].expr, operands[i].type));
    exprs.push_back(operands[i].expr);
  }
  if (strings.size() < 2) return std::nullopt;
  const auto chosen = aggregate_collations(strings, operation, false, [&](size_t i) { return text_operand(*exprs[i]); });
  if (!collation_by_id(chosen.first)) not_yet("comparing strings under " + collation_text(chosen.first));
  return chosen.first;
}

Evaluator::Derivation Evaluator::aggregate_collations(const std::vector<Derivation>& strings, const std::string& operation, bool gives_string,
                                                      const std::function<TextOperand(size_t)>& operand) const {
  const auto illegal_mix = [&]() {
    if (strings.size() > 3) return SqlError(1271, "HY000", "Illegal mix of collations for operation '" + operation_text(operation) + "'");
    std::string message = "Illegal mix of collations ";
    for (size_t i = 0; i < strings.size(); ++i) {
      if (i) message += strings.size() == 2 ? " and " : ", ";
      message += "(" + collation_text(strings[i].first) + "," + coercibility_text(strings[i].second) + ")";
    }
    message += " for operation '" + operation_text(operation) + "'";
    return SqlError(strings.size() == 2 ? 1267 : 1270, "HY000", message);
  };
  auto chosen = strings[0];
  for (size_t i = 1; i < strings.size(); ++i) {
    const auto next = strings[i];
    if (next.second < chosen.second) {
      chosen = next;
    } else if (next.second == chosen.second && next.first != chosen.first) {
      // A tie: a binary string wins, then the wider character set, then a _bin
      // collation beside another (but never between two explicit ones);
      // anything else is refused.
      if (chosen.first == binary_collation || next.first == binary_collation) {
        chosen.first = binary_collation;
      } else if (const auto wider = superset(chosen.first, next.first)) {
        chosen.first = *wider;
      } else if (chosen.second != explicit_coercibility && is_bin(chosen.first) != is_bin(next.first)) {
        if (is_bin(next.first)) chosen = next;
      } else {
        throw illegal_mix();
      }
    }
  }
  // A string of a wider set than the one chosen must fit it.
  const auto width = [](uint16_t id) {
    const auto* info = find_collation(id);
    return info ? breadth(info->charset) : 0;
  };
  const int held = width(chosen.first);
  for (size_t i = 0; held != 0 && i < strings.size(); ++i) {
    if (strings[i].second >= numeric_coercibility) continue;
    const bool wider = width(strings[i].first) > held;
    const auto* from = find_collation(strings[i].first);
    const auto* to = find_collation(chosen.first);
    // A narrower set's literal may still hold what is no character of it: a
    // byte past 7F in ascii, four bytes in utf8mb3. Nothing else takes it.
    const bool malformed = !wider && strings[i].second == coercible_coercibility && from && from->charset != to->charset &&
                           (from->charset == "ascii" || from->charset == "utf8mb3");
    if (!wider && !malformed) continue;
    if (strings[i].second == implicit_coercibility) throw illegal_mix();
    const auto text = operand(i);
    bool lost = false;
    if (text.constant) exec::converted(from->charset, to->charset, *text.constant, &lost);
    const bool refused = text.constant ? lost : wider && gives_string && !text.ascii;
    if (refused && text.parameter)
      throw SqlError(3988, "HY000",
                     "Conversion from collation " + collation_text(strings[i].first) + " into " + collation_text(chosen.first) + " impossible for parameter");
    if (refused) throw illegal_mix();
  }
  return chosen;
}

Evaluator::Derivation Evaluator::aggregate_texts(const std::vector<const sql::Expr*>& texts, const std::string& operation, bool gives_string) const {
  std::vector<Derivation> strings;
  for (const auto* e : texts) strings.push_back(text_derivation(*e));
  return aggregate_collations(strings, operation, gives_string, [&](size_t i) { return text_operand(*texts[i]); });
}

Evaluator::Derivation Evaluator::aggregated_collation(const std::vector<TextOperand>& strings, const std::string& operation) const {
  std::vector<Derivation> derivations;
  for (const auto& s : strings) derivations.push_back(s.told().derivation);
  return aggregate_collations(derivations, operation, true, [&](size_t i) { return strings[i]; });
}

bool Evaluator::ascii_only(const Expr& e) const {
  const auto ascii = [](const std::string& s) { return charset_holds("ascii", s); };
  switch (e.kind) {
    case ExprKind::string:
      return ascii(e.value);
    case ExprKind::placeholder:
      return ascii(to_text(parameter(e).value, parameter(e).type).value_or(""));
    case ExprKind::user_variable:
      return false;
    case ExprKind::system_variable:
      return true;
    case ExprKind::subquery:
      return !e.value.empty() || text_operand(e).ascii;
    case ExprKind::column: {
      const auto t = type(e);
      if (!is_string(t) || charset_of(e, t) == "ascii") return true;
      const auto found = found_column(e.path);
      return found && found->text && found->text().ascii;
    }
    default:
      break;
  }
  if (e.kind == ExprKind::call && e.value == "HEX") return true;
  const auto& reader = _settings.aggregates && is_aggregate(e) ? _settings.aggregates->row_evaluator() : *this;
  const auto each = [&](const sql::ExprPtr& a) { return !a || reader.ascii_only(*a); };
  return !is_string(type(e)) || (std::all_of(e.args.begin(), e.args.end(), each) && each(e.otherwise));
}

Value Evaluator::under(Value v, const Expr& e, const ResultType& t, std::optional<uint16_t> collation) const {
  if (!collation || is_null(v) || !is_string(t)) return v;
  return under(std::move(v), charset_of(e, t), collation);
}

Value Evaluator::under(Value v, const std::string& charset, std::optional<uint16_t> collation) const {
  auto* text = std::get_if<std::string>(&v);
  const auto* info = collation ? find_collation(*collation) : nullptr;
  if (!text || !info || info->charset == charset) return v;
  if (info->charset == "binary") return own_bytes(charset, *text);
  const auto cannot = [&]() {
    return SqlError(3854, "HY000", "Cannot convert string '" + shown_bytes(own_bytes(charset, *text)) + "' from " + charset + " to " + info->charset);
  };
  if (charset == "binary") {
    // latin1 and ascii have a character for a byte; UTF-8 must be well formed.
    if (info->charset == "latin1" || info->charset == "ascii") return from_charset(info->charset, *text);
    if (!charset_holds(info->charset, *text)) throw cannot();
    return v;
  }
  bool lost = false;
  exec::converted(charset, info->charset, *text, &lost);
  if (lost) throw cannot();
  return v;
}

namespace {

// A numeric operand, read as one domain.
Int as_int(const Value& v) {
  if (const auto* i = std::get_if<int64_t>(&v)) return *i;
  if (const auto* u = std::get_if<uint64_t>(&v)) return *u;
  if (const auto* s = std::get_if<std::string>(&v)) {
    // A binary string is an unsigned integer, big-endian.
    uint64_t out = 0;
    for (const char ch : *s) out = (out << 8) | static_cast<uint8_t>(ch);
    return out;
  }
  return 0;
}

Decimal as_decimal(const Value& v) {
  if (const auto* d = std::get_if<Decimal>(&v)) return *d;
  if (const auto* i = std::get_if<int64_t>(&v)) return Decimal::from_int(*i);
  if (const auto* u = std::get_if<uint64_t>(&v)) return Decimal::from_uint(*u);
  return Decimal::from_uint(static_cast<uint64_t>(as_int(v)));
}

}  // namespace

uint64_t bit_operand(const Value& v, const ResultType& from) {
  const auto signed_text = [](std::string_view text) -> uint64_t {
    if (!text.empty() && text[0] == '-') {
      int64_t i = 0;
      std::from_chars(text.data(), text.data() + text.size(), i);
      return static_cast<uint64_t>(i);
    }
    uint64_t u = 0;
    std::from_chars(text.data() + (!text.empty() && text[0] == '+'), text.data() + text.size(), u);
    return u;
  };
  if (const auto* i = std::get_if<int64_t>(&v)) return static_cast<uint64_t>(*i);
  if (const auto* u = std::get_if<uint64_t>(&v)) return *u;
  if (const auto* d = std::get_if<Decimal>(&v)) return signed_text(d->rounded(0).to_string());
  if (const auto* r = std::get_if<double>(&v)) {
    const double x = std::rint(*r);
    return x < 0 ? static_cast<uint64_t>(static_cast<int64_t>(x)) : static_cast<uint64_t>(x);
  }
  if (is_null(v)) return 0;
  const auto& s = std::get<std::string>(v);
  if (from.number_string) return static_cast<uint64_t>(as_int(v));
  size_t start = 0;
  while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\n')) ++start;
  return signed_text(std::string_view(s).substr(start));
}

bool is_aggregate(const Expr& e) {
  static constexpr std::array<std::string_view, 18> names{"AVG",           "BIT_AND",        "BIT_OR", "BIT_XOR",  "COUNT",   "GROUP_CONCAT",
                                                          "JSON_ARRAYAGG", "JSON_OBJECTAGG", "MAX",    "MIN",      "STD",     "STDDEV",
                                                          "STDDEV_POP",    "STDDEV_SAMP",    "SUM",    "VARIANCE", "VAR_POP", "VAR_SAMP"};
  return e.kind == ExprKind::call && std::find(names.begin(), names.end(), e.value) != names.end();
}

double Evaluator::real(const Value& v, const ResultType& t) {
  if (const auto* d = std::get_if<double>(&v)) return *d;
  if (const auto* d = std::get_if<Decimal>(&v)) return d->to_double();
  if (const auto* i = std::get_if<int64_t>(&v)) return static_cast<double>(*i);
  if (const auto* u = std::get_if<uint64_t>(&v)) return static_cast<double>(*u);
  if (is_null(v)) return 0;
  if (is_temporal_type(t)) {
    const auto n = temporal_number(v, t);
    if (const auto* d = std::get_if<Decimal>(&n)) return d->to_double();
    return static_cast<double>(std::get<int64_t>(n));
  }
  const auto& s = std::get<std::string>(v);
  if (t.number_string) return static_cast<double>(static_cast<uint64_t>(as_int(v)));
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
  const size_t start = i;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
  size_t digits = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i, ++digits;
  if (i < s.size() && s[i] == '.') {
    ++i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i, ++digits;
  }
  size_t end = digits ? i : start;
  if (digits && i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    size_t k = i + 1;
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
    if (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) {
      while (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) ++k;
      end = k;
    }
  }
  size_t rest = end;
  while (rest < s.size() && s[rest] == ' ') ++rest;
  if (rest != s.size()) _warnings.push_back({"Warning", er_truncated_wrong_value, "Truncated incorrect DOUBLE value: '" + s + "'"});
  std::string number(s.substr(start, end - start));
  if (!number.empty() && number[0] == '+') number.erase(0, 1);
  return number.empty() ? 0.0 : parse_double(number);
}

std::optional<bool> Evaluator::truth(const Value& v, const ResultType& t) {
  if (is_null(v)) return std::nullopt;
  if (const auto* d = std::get_if<Decimal>(&v)) return !d->is_zero();
  if (std::holds_alternative<int64_t>(v) || std::holds_alternative<uint64_t>(v)) return as_int(v) != 0;
  return real(v, t) != 0;
}

std::optional<int> Evaluator::compare_values(const Value& x, const ResultType& tx, const Value& y, const ResultType& ty, std::optional<uint16_t> collation,
                                             bool quiet_x, bool quiet_y) {
  if (is_null(x) || is_null(y)) return std::nullopt;
  if (is_temporal_type(tx) || is_temporal_type(ty)) {
    if (const auto c = compare_temporal(x, tx, y, ty)) return c;
    return compare_as_numbers(x, tx, y, ty, quiet_x, quiet_y);
  }
  if (collation) {
    const auto* sx = std::get_if<std::string>(&x);
    const auto* sy = std::get_if<std::string>(&y);
    if (sx && sy) return collation_by_id(*collation)->compare(*sx, *sy);
  }
  const auto dx = domain_of(tx), dy = domain_of(ty);
  if (dx == Domain::integer && dy == Domain::integer) {
    const Int a = as_int(x), b = as_int(y);
    return a < b ? -1 : a > b ? 1 : 0;
  }
  if (dx == Domain::real || dy == Domain::real) {
    const auto quietly = [&](const Value& v, const ResultType& t, bool quiet) {
      const auto held = _warnings.size();
      const double r = real(v, t);
      if (quiet) _warnings.erase(_warnings.begin() + static_cast<std::ptrdiff_t>(held), _warnings.end());
      return r;
    };
    const double a = quietly(x, tx, quiet_x), b = quietly(y, ty, quiet_y);
    return a < b ? -1 : a > b ? 1 : 0;
  }
  return compare(as_decimal(x), as_decimal(y));
}

Evaluator::Stands Evaluator::stands(const Expr& e) const {
  if (const auto found = _known->find(&e); found != _known->end() && found->second.stands) return *found->second.stands;
  const auto s = stands_afresh(e);
  (*_known)[&e].stands = s;
  return s;
}

Evaluator::Stands Evaluator::stands_afresh(const Expr& e) const {
  if (e.kind == ExprKind::column) return text_operand(e).field ? Stands::field : Stands::varying;
  if (e.kind == ExprKind::user_variable || e.kind == ExprKind::system_variable || is_aggregate(e)) return Stands::varying;
  const auto constant = [&](const sql::ExprPtr& a) { return !a || stands(*a) == Stands::constant; };
  if (e.kind == ExprKind::subquery) {
    // One that reads no table is as constant as what it selects, through a
    // set operation as well (observed).
    const auto fixed = [&](const auto& self, const sql::Select& q) -> bool {
      if (q.set) return self(self, q.set->left) && self(self, q.set->right);
      return q.from.empty() && constant(q.where) && constant(q.having) &&
             std::all_of(q.items.begin(), q.items.end(), [&](const sql::SelectItem& i) { return i.expr && constant(i.expr); });
    };
    return e.value.empty() && fixed(fixed, *e.query) ? Stands::constant : Stands::varying;
  }
  // A function of the session's (USER()) has no arguments, and is none.
  if (e.kind == ExprKind::call && e.args.empty()) return Stands::varying;
  return std::all_of(e.args.begin(), e.args.end(), constant) && constant(e.operand) && constant(e.otherwise) ? Stands::constant : Stands::varying;
}

std::optional<Evaluator::Typed> Evaluator::taken_beside(const Side& constant, const Side& other) {
  if (is_null(constant.value) || is_null(other.value) || constant.type.number_string || other.type.number_string) return std::nullopt;
  if (is_temporal_type(constant.type) || is_temporal_type(other.type)) return std::nullopt;
  const auto* text = std::get_if<std::string>(&constant.value);
  const auto* number = std::get_if<double>(&constant.value);
  const bool beside_decimal = other.type.field_type == f::newdecimal;
  if (beside_decimal ? !text : (!text && !number) || domain_of(other.type) != Domain::integer) return std::nullopt;
  if (constant.varying || stands(*constant.expr) != Stands::constant) return std::nullopt;
  const auto other_stands = stands(*other.expr);
  if (other_stands == Stands::constant || (!beside_decimal && other_stands != Stands::field)) return std::nullopt;

  const auto read = leading(text ? *text : format_double(*number), true);
  if (beside_decimal) {
    const auto before = _warnings.size();
    const auto whole = held(read, text);
    if (constant.quiet) _warnings.erase(_warnings.begin() + static_cast<std::ptrdiff_t>(before), _warnings.end());
    return Typed{whole, decimal_type(decimal_max_precision, 0, true), read.rest};
  }
  const auto exact = hold_decimal(read);
  if (exact.over) return std::nullopt;
  const auto nearest = exact.value.rounded(0);
  const auto digits = nearest.to_string();
  const bool negative = digits.front() == '-';
  const auto magnitude = parse_uint(std::string_view(digits).substr(negative ? 1 : 0));
  if (!magnitude) return std::nullopt;
  const Int whole = negative ? -static_cast<Int>(*magnitude) : static_cast<Int>(*magnitude);
  const bool is_unsigned = other.type.is_unsigned();
  if (is_unsigned ? whole < 0 : whole < std::numeric_limits<int64_t>::min() || whole > std::numeric_limits<int64_t>::max()) return std::nullopt;
  // Reading it as a DOUBLE warns of what is left over.
  const auto before = _warnings.size();
  const bool same = real(constant.value, constant.type) == nearest.to_double();
  if (!same || constant.quiet) _warnings.erase(_warnings.begin() + static_cast<std::ptrdiff_t>(before), _warnings.end());
  if (!same) return std::nullopt;
  if (is_unsigned) return Typed{*magnitude, integer_type(20, true, true), read.rest};
  return Typed{static_cast<int64_t>(whole), integer_type(19, false, true), read.rest};
}

Evaluator::Side Evaluator::side(const Expr& e, std::optional<uint16_t> collation) {
  const auto t = type(e);
  return {&e, under(value(e), e, t, collation), t};
}

std::optional<int> Evaluator::compare_sides(const Side& x, const Side& y, std::optional<uint16_t> collation) {
  if (const auto taken = taken_beside(x, y)) return compare_values(taken->value, taken->type, y.value, y.type, std::nullopt);
  if (const auto taken = taken_beside(y, x)) return compare_values(x.value, x.type, taken->value, taken->type, std::nullopt);
  return compare_fixed(compare_values(x.value, x.type, y.value, y.type, collation, x.quiet, y.quiet), x.value, x.type, y.value, y.type);
}

std::optional<int> Evaluator::compare_fixed(std::optional<int> order, const Value& x, const ResultType& tx, const Value& y, const ResultType& ty) const {
  if (!order || *order == 0 || (tx.field_type != f::double_ && ty.field_type != f::double_)) return order;
  const auto number = [](const Value& v, const ResultType& t) -> std::optional<double> {
    if (t.field_type == f::float_ || t.number_string || is_temporal_type(t) || real_decimals(t) == any_decimals) return std::nullopt;
    if (const auto* i = std::get_if<int64_t>(&v)) return static_cast<double>(*i);
    if (const auto* u = std::get_if<uint64_t>(&v)) return static_cast<double>(*u);
    if (const auto* d = std::get_if<Decimal>(&v)) return d->to_double();
    if (const auto* r = std::get_if<double>(&v)) return *r;
    return std::nullopt;
  };
  const auto a = number(x, tx), b = number(y, ty);
  if (!a || !b) return order;
  return std::fabs(*a - *b) < 5 / std::pow(10.0, std::max(real_decimals(tx), real_decimals(ty)) + 1) ? 0 : *order;
}

bool Evaluator::read_before(const Expr& e) {
  const auto t = type(e);
  if (!is_string(t) || t.number_string) return false;
  // A function of the session's (USER()) has no arguments.
  const bool same = stands(e) == Stands::constant || (e.kind == ExprKind::call && e.args.empty());
  return same && !_converted.insert(&e).second;
}

std::optional<Evaluator::Typed> Evaluator::nullif_integer(const Expr& first, const Expr& second) {
  const auto tf = type(first), ts = type(second);
  if (!is_string(tf) || tf.number_string || ts.field_type != f::longlong || stands(first) != Stands::constant) return std::nullopt;
  return taken_beside({&first, value(first), tf, true}, {&second, int64_t{0}, ts});
}

Decimal Evaluator::held(const Leading& number, const std::string* text) {
  const auto read = hold_decimal(number);
  const auto incorrect = [&](const std::string& what) {
    _warnings.push_back({"Warning", er_truncated_wrong_value, "Truncated incorrect DECIMAL value: '" + what + "'"});
  };
  if (read.over) incorrect(read.written);
  if (text && (number.rest || read.over || read.cut)) incorrect(*text);
  return read.value;
}

Value Evaluator::value(const Expr& e) {
  const auto to_double = [&](const Value& v, const ResultType& t) -> double { return real(v, t); };
  const auto boolean = [](std::optional<bool> b) -> Value {
    if (!b) return {};
    return int64_t{*b ? 1 : 0};
  };
  const auto division_by_zero = [&]() -> Value {
    _warnings.push_back({"Warning", er_division_by_zero, "Division by 0"});
    return {};
  };
  const auto out_of_range = [&](const char* what) -> SqlError {
    return SqlError(er_data_out_of_range, "22003",
                    std::string(what) + " value is out of range in '" + mysql_text(e, _settings.columns, _settings.result_collation) + "'");
  };

  const auto literal = [&](const HeldLiteral& held) -> Value {
    // Read once for the statement, so warned of once (observed).
    if (held.over && _converted.insert(&e).second)
      _warnings.push_back({"Warning", er_truncated_wrong_value,
                           "Truncated incorrect DECIMAL value: '" + e.value.substr(0, static_cast<size_t>(decimal_max_digits)) + "'", true});
    return *Decimal::parse(held.text);
  };

  switch (e.kind) {
    case ExprKind::null:
      return {};
    case ExprKind::boolean:
      return int64_t{e.value == "TRUE" ? 1 : 0};
    case ExprKind::integer: {
      const auto digits = significant(e.value);
      const auto v = parse_uint(digits);
      if (v && *v <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return static_cast<int64_t>(*v);
      if (v) return *v;
      return literal(held_literal(digits));
    }
    case ExprKind::decimal:
      return literal(written_literal(e.value));
    case ExprKind::floating:
      return parse_double(e.value);
    case ExprKind::string:
    case ExprKind::hex:
    case ExprKind::bits:
      return e.value;
    case ExprKind::unary: {
      const auto t = type(e);
      const auto at = type(*e.args[0]);
      const auto a = temporal_number(value(*e.args[0]), at);
      if (e.value == "NOT") {
        const auto b = truth(a, at);
        return boolean(b ? std::optional<bool>(!*b) : std::nullopt);
      }
      if (is_null(a)) return {};
      if (e.value == "~") {
        if (const auto* d = std::get_if<Decimal>(&a)) return ~static_cast<uint64_t>(d->rounded(0).to_int().value_or(0));
        if (const auto* r = std::get_if<double>(&a)) return ~static_cast<uint64_t>(std::llround(*r));
        return ~static_cast<uint64_t>(as_int(a));
      }
      // "-"
      if (t.field_type == f::double_) return -to_double(a, at);
      if (t.field_type == f::newdecimal) return as_decimal(a).negated();
      const Int negated = -as_int(a);
      if (negated < std::numeric_limits<int64_t>::min() || negated > std::numeric_limits<int64_t>::max()) throw out_of_range("BIGINT");
      return static_cast<int64_t>(negated);
    }
    case ExprKind::binary: {
      if (comparison(e.value) && (arity(*e.args[0]) > 1 || arity(*e.args[1]) > 1)) return row_value(e);
      const auto& op = e.value;
      const auto ta = type(*e.args[0]);
      const auto tb = type(*e.args[1]);
      if (logical(op)) {
        const auto x = truth(value(*e.args[0]), ta);
        // The right is not read where the left decides, but a constant is
        // beside a left that is not one, as MySQL folds it first (observed).
        if (x && (op == "AND" ? !*x : op == "OR" && *x) && (mentions_column(*e.args[1]) || !mentions_column(*e.args[0]))) return int64_t{*x};
        const auto y = truth(value(*e.args[1]), tb);
        if (op == "AND") {
          if ((x && !*x) || (y && !*y)) return int64_t{0};
          if (!x || !y) return {};
          return int64_t{1};
        }
        if (op == "OR") {
          if ((x && *x) || (y && *y)) return int64_t{1};
          if (!x || !y) return {};
          return int64_t{0};
        }
        if (!x || !y) return {};
        return int64_t{*x != *y ? 1 : 0};
      }
      // A comparison with ANY or ALL ( query ): ANY true when one row's is,
      // ALL false when one row's is; else NULL if any was, else the other.
      if (comparison(op) && e.args[1]->kind == ExprKind::subquery && !e.args[1]->scope.empty()) {
        const bool all = e.args[1]->scope == "ALL";
        const auto rows = subquery_rows(*e.args[1]);
        const auto collation = string_collation({{e.args[0].get(), ta}, {e.args[1].get(), tb}}, op);
        const auto x = side(*e.args[0], collation);
        bool saw_true = false, saw_false = false, saw_null = false;
        // Only a plain query's one value is its constant, and only where = or
        // != asks (observed).
        const bool varying = e.args[1]->query->set || e.args[1]->query->having || (op != "=" && op != "!=");
        for (const auto& row : rows) {
          const auto c3 = compare_sides(x, {e.args[1].get(), under(row[0], *e.args[1], tb, collation), tb, false, varying}, collation);
          if (!c3) {
            saw_null = true;
            continue;
          }
          const int r = *c3;
          bool holds = false;
          if (op == "=" || op == "<=>") holds = r == 0;
          if (op == "!=") holds = r != 0;
          if (op == "<") holds = r < 0;
          if (op == "<=") holds = r <= 0;
          if (op == ">") holds = r > 0;
          if (op == ">=") holds = r >= 0;
          (holds ? saw_true : saw_false) = true;
        }
        if (all ? saw_false : saw_true) return int64_t{all ? 0 : 1};
        if (saw_null) return {};
        return int64_t{all ? 1 : 0};
      }
      auto a = value(*e.args[0]);
      auto b = value(*e.args[1]);
      if (comparison(op)) {
        if (op == "<=>") {
          if (is_null(a) || is_null(b)) return int64_t{is_null(a) && is_null(b) ? 1 : 0};
        }
        // A constant is converted once for the statement (observed: WHERE
        // a > '1x' over three rows warns once, where a + '1x' warns thrice).
        const auto once = [&](const Expr& arg) { return !is_null(a) && !is_null(b) && read_before(arg); };
        const bool quiet_a = once(*e.args[0]), quiet_b = once(*e.args[1]);
        const auto collation = string_collation({{e.args[0].get(), ta}, {e.args[1].get(), tb}}, op);
        const auto c3 = compare_sides({e.args[0].get(), under(a, *e.args[0], ta, collation), ta, quiet_a},
                                      {e.args[1].get(), under(b, *e.args[1], tb, collation), tb, quiet_b}, collation);
        if (!c3) return {};
        const int r = *c3;
        bool result = false;
        if (op == "=" || op == "<=>") result = r == 0;
        if (op == "!=") result = r != 0;
        if (op == "<") result = r < 0;
        if (op == "<=") result = r <= 0;
        if (op == ">") result = r > 0;
        if (op == ">=") result = r >= 0;
        return int64_t{result ? 1 : 0};
      }
      // DIV is worked in DECIMAL whatever its operands are (observed:
      // '9007199254740993' DIV 1 keeps every digit).
      const auto exact = [&](const Value& v, const ResultType& t) -> Decimal {
        if (const auto* d = std::get_if<double>(&v)) return held(leading(format_double(*d), true), nullptr);
        const auto* text = std::get_if<std::string>(&v);
        if (!text || t.number_string) return as_decimal(v);
        return held(leading(*text, true), text);
      };
      // The left string is read, and warned of, before the right one's NULL.
      if (op == "DIV" && is_null(b) && !is_null(a) && !is_temporal_type(ta)) exact(a, ta);
      if (is_null(a) || is_null(b)) return {};
      // A DATE, TIME or DATETIME is reckoned with as its number.
      a = temporal_number(a, ta);
      b = temporal_number(b, tb);
      if (bitwise(op)) {
        const uint64_t x = bit_operand(a, ta), y = bit_operand(b, tb);
        if (op == "&") return x & y;
        if (op == "|") return x | y;
        if (op == "^") return x ^ y;
        if (op == "<<") return y >= 64 ? uint64_t{0} : x << y;
        return y >= 64 ? uint64_t{0} : x >> y;
      }
      const auto t = type(e);
      const auto da = domain_of(ta), db = domain_of(tb);
      if (op == "DIV") {
        const char* range = t.is_unsigned() ? "BIGINT UNSIGNED" : "BIGINT";
        Int q = 0;
        // What the DECIMAL was that no integer holds (observed).
        std::optional<std::string> digits;
        const auto beyond = [&]() {
          if (digits) _warnings.push_back({"Warning", er_truncated_wrong_value, "Truncated incorrect DECIMAL value: '" + *digits + "'"});
          return out_of_range(range);
        };
        if (da != Domain::integer || db != Domain::integer) {
          // The left first: its warning comes first.
          const auto x = exact(a, ta);
          const auto y = exact(b, tb);
          std::optional<Decimal> quotient;
          try {
            quotient = Decimal::divide(x, y, 0);
          } catch (const std::overflow_error&) {
            throw out_of_range(range);
          }
          if (!quotient) return division_by_zero();
          digits = quotient->truncated(0).to_string();
          const bool negative = digits->front() == '-';
          const auto magnitude = parse_uint(std::string_view(*digits).substr(negative ? 1 : 0));
          if (!magnitude) throw beyond();
          q = negative ? -static_cast<Int>(*magnitude) : static_cast<Int>(*magnitude);
        } else {
          const Int y = as_int(b);
          if (y == 0) return division_by_zero();
          q = as_int(a) / y;
        }
        if (t.is_unsigned()) {
          if (q < 0 || q > std::numeric_limits<uint64_t>::max()) throw beyond();
          return static_cast<uint64_t>(q);
        }
        if (q < std::numeric_limits<int64_t>::min() || q > std::numeric_limits<int64_t>::max()) throw beyond();
        return static_cast<int64_t>(q);
      }
      if (t.field_type == f::double_) {
        const double x = to_double(a, ta), y = to_double(b, tb);
        double r = 0;
        if (op == "+") r = x + y;
        if (op == "-") r = x - y;
        if (op == "*") r = x * y;
        if (op == "/" || op == "%") {
          if (y == 0) return division_by_zero();
          r = op == "/" ? x / y : std::fmod(x, y);
        }
        if (!std::isfinite(r)) throw out_of_range("DOUBLE");
        return r;
      }
      if (t.field_type == f::newdecimal) {
        const auto x = as_decimal(a), y = as_decimal(b);
        try {
          if (op == "+") return x + y;
          if (op == "-") return x - y;
          if (op == "*") return x * y;
          if (op == "/") {
            const auto q = Decimal::divide(x, y, _settings.div_precision_increment);
            if (!q) return division_by_zero();
            return *q;
          }
          const auto r = Decimal::remainder(x, y);
          if (!r) return division_by_zero();
          return *r;
        } catch (const std::overflow_error&) {
          throw out_of_range("DECIMAL");
        }
      }
      const Int x = as_int(a), y = as_int(b);
      Int r = 0;
      if (op == "+") r = x + y;
      if (op == "-") r = x - y;
      if (op == "*") {
        // Past 2^127 an __int128 product overflows; past 2^64 the result does anyway.
        const auto mag = [](Int v) { return v < 0 ? -v : v; };
        if (x != 0 && mag(y) > (Int(1) << 100) / mag(x)) throw out_of_range(t.is_unsigned() ? "BIGINT UNSIGNED" : "BIGINT");
        r = x * y;
      }
      if (op == "%") {
        if (y == 0) return division_by_zero();
        r = x % y;
      }
      if (t.is_unsigned()) {
        if (r < 0 || r > std::numeric_limits<uint64_t>::max()) throw out_of_range("BIGINT UNSIGNED");
        return static_cast<uint64_t>(r);
      }
      if (r < std::numeric_limits<int64_t>::min() || r > std::numeric_limits<int64_t>::max()) throw out_of_range("BIGINT");
      return static_cast<int64_t>(r);
    }
    case ExprKind::is: {
      const auto t = type(*e.args[0]);
      const bool null = e.value == "NULL" || e.value == "UNKNOWN";
      const auto v = null ? given(*e.args[0]) : value(*e.args[0]);
      bool result = false;
      if (null) {
        result = is_null(v);
      } else {
        const auto b = truth(v, t);
        result = b && (*b == (e.value == "TRUE"));
      }
      return int64_t{(result != e.negated) ? 1 : 0};
    }
    case ExprKind::in: {
      if (arity(*e.args[0]) > 1) return row_value(e);
      const auto ta = type(*e.args[0]);
      std::vector<Operand> operands;
      for (const auto& arg : e.args) operands.push_back({arg.get(), type(*arg)});
      const auto collation = string_collation(operands, " IN ");
      const auto a = side(*e.args[0], collation);
      // IN ( query ): each row's value, NULL as unknown. A query of no table
      // is its constant, and compared as = has it (observed).
      if (e.args.size() == 2 && e.args[1]->kind == ExprKind::subquery) {
        const auto rows = subquery_rows(*e.args[1]);
        const auto tb = operands[1].type;
        if (rows.empty()) return int64_t{e.negated ? 1 : 0};
        if (is_null(a.value)) return {};
        bool saw_null = false;
        const bool varying = e.args[1]->query->set || e.args[1]->query->having;
        const bool quiet = !varying && read_before(*e.args[1]);
        for (const auto& row : rows) {
          const auto r = compare_sides(a, {e.args[1].get(), under(row[0], *e.args[1], tb, collation), tb, quiet, varying}, collation);
          if (!r) {
            saw_null = true;
          } else if (*r == 0) {
            return int64_t{e.negated ? 0 : 1};
          }
        }
        if (saw_null) return {};
        return int64_t{e.negated ? 1 : 0};
      }
      if (is_null(a.value)) return {};
      // One element is compared as = has it; of more, only an integer column
      // beside constant strings alone is (observed).
      const bool as_equal = e.args.size() == 2 || (domain_of(ta) == Domain::integer && stands(*a.expr) == Stands::field &&
                                                   std::all_of(operands.begin() + 1, operands.end(), [&](const Operand& o) {
                                                     return is_string(o.type) && !o.type.number_string && stands(*o.expr) == Stands::constant;
                                                   }));
      bool saw_null = false;
      for (size_t i = 1; i < e.args.size(); ++i) {
        const auto own = reread(*e.args[0], {operands[i].type});
        const Side x = own ? Side{a.expr, own->value, own->type} : a;
        auto b = side(*e.args[i], collation);
        b.quiet = !is_null(b.value) && read_before(*e.args[i]);
        const auto r = as_equal ? compare_sides(x, b, collation) : compare_values(x.value, x.type, b.value, b.type, collation, false, b.quiet);
        if (!r) {
          saw_null = true;
        } else if (*r == 0) {
          return int64_t{e.negated ? 0 : 1};
        }
      }
      if (saw_null) return {};
      return int64_t{e.negated ? 1 : 0};
    }
    case ExprKind::between: {
      const auto collation =
          string_collation({{e.args[0].get(), type(*e.args[0])}, {e.args[1].get(), type(*e.args[1])}, {e.args[2].get(), type(*e.args[2])}}, "between");
      auto a = side(*e.args[0], collation);
      auto l = side(*e.args[1], collation), h = side(*e.args[2], collation);
      // Both ends are compared as one type (observed).
      if (auto own = reread(*e.args[0], {l.type, h.type})) {
        a.value = std::move(own->value);
        a.type = own->type;
      }
      const auto once = [&](Side& end) { end.quiet = end.expr->kind == ExprKind::string && !_converted.insert(end.expr).second; };
      // Between one constant and itself is = (observed beside a DECIMAL, where
      // any other string makes DOUBLEs of all three, and beside a DOUBLE of
      // fixed decimals, which only = compares with room for them).
      const auto once_written = [&](ExprKind kind) { return l.expr->kind == kind && h.expr->kind == kind && l.expr->value == h.expr->value; };
      const auto own = a.type.field_type == f::null ? Domain::integer : domain_of(a.type);
      if (!e.negated && ((own == Domain::decimal && once_written(ExprKind::string)) || (own == Domain::real && once_written(ExprKind::decimal)))) {
        if (is_null(a.value)) return {};
        once(l);
        const auto equal = compare_sides(a, l, collation);
        return boolean(equal ? std::optional<bool>(*equal == 0) : std::nullopt);
      }
      // Beside an integer column a constant is taken as an integer when both
      // ends are whole; else one string or DOUBLE makes DOUBLEs of all three.
      // An end with text left over is taken only beside another string
      // (observed).
      // Beside a date or time each end is compared as = has it.
      const bool temporal = is_temporal_type(a.type) || is_temporal_type(l.type) || is_temporal_type(h.type);
      const bool beside_integer = !temporal && domain_of(a.type) == Domain::integer;
      if (beside_integer && !is_null(a.value) && stands(*a.expr) == Stands::field) once(l), once(h);
      const auto before = _warnings.size();
      auto taken_low = beside_integer ? taken_beside(l, a) : std::nullopt;
      auto taken_high = beside_integer ? taken_beside(h, a) : std::nullopt;
      if (taken_low && taken_low->rest && !is_string(h.type)) taken_low.reset();
      if (taken_high && taken_high->rest && !is_string(l.type)) taken_high.reset();
      const auto is_real = [](const Side& s) { return s.type.field_type != f::null && domain_of(s.type) == Domain::real; };
      const auto whole = [](const Side& s, const std::optional<Typed>& taken) {
        if (taken) return true;
        if (const auto* d = std::get_if<Decimal>(&s.value)) return compare(*d, d->truncated(0)) == 0;
        return !std::holds_alternative<std::string>(s.value) && !std::holds_alternative<double>(s.value);
      };
      const bool exact = temporal || (!is_real(l) && !is_real(h)) || (beside_integer && whole(l, taken_low) && whole(h, taken_high));
      if (!exact) {
        _warnings.erase(_warnings.begin() + static_cast<std::ptrdiff_t>(before), _warnings.end());
        if (!collation && !is_null(a.value) && !is_real(a)) {
          a.value = real(a.value, a.type);
          a.type = double_type(double_length, true);
        }
      }
      const auto beside = [&](const Side& end, const std::optional<Typed>& taken) {
        if (exact && taken) return compare_values(a.value, a.type, taken->value, taken->type, std::nullopt);
        // With none of the room = leaves computed DOUBLEs (observed).
        return compare_values(a.value, a.type, end.value, end.type, collation, false, end.quiet);
      };
      const auto low = beside(l, taken_low);
      const auto high = beside(h, taken_high);
      // a >= low AND a <= high, with NULL as unknown.
      const std::optional<bool> x = low ? std::optional<bool>(*low >= 0) : std::nullopt;
      const std::optional<bool> y = high ? std::optional<bool>(*high <= 0) : std::nullopt;
      std::optional<bool> r;
      if ((x && !*x) || (y && !*y))
        r = false;
      else if (x && y)
        r = true;
      if (r && e.negated) r = !*r;
      return boolean(r);
    }
    case ExprKind::like: {
      const auto ta = type(*e.args[0]);
      const auto tb = type(*e.args[1]);
      // The escape: one character, or none when empty; '\' when not given.
      std::string escape = "\\";
      if (e.args.size() > 2) {
        const auto text = to_text(given(*e.args[2]), type(*e.args[2]));
        if (!text || characters(*text) > 1) throw SqlError(er_wrong_arguments, "HY000", "Incorrect arguments to ESCAPE");
        escape = *text;
      }
      const auto operand = [&](const Expr& x, const ResultType& t) -> Value {
        if (!is_number_type(t)) return given(x);
        const auto text = text_of(x);
        return text ? Value(*text) : Value{};
      };
      const auto a = operand(*e.args[0], ta);
      const auto b = operand(*e.args[1], tb);
      if (is_null(a) || is_null(b)) return {};
      // Two strings match under the pair's collation; a number by its text,
      // under the other side's.
      auto collation = string_collation({{e.args[0].get(), ta}, {e.args[1].get(), tb}}, "like");
      if (!collation) collation = is_string(ta) ? ta.collation : is_string(tb) ? tb.collation : _settings.result_collation;
      const auto* c = collation_by_id(*collation);
      if (!c) not_yet("LIKE under this collation");
      // A number's text is ASCII, the same in every set.
      const auto held = [&](const Value& v, const Expr& x, const ResultType& t) { return *to_text(is_number_type(t) ? v : under(v, x, t, collation), t); };
      const bool matches = c->like(held(a, *e.args[0], ta), held(b, *e.args[1], tb), escape);
      return int64_t{matches != e.negated ? 1 : 0};
    }
    case ExprKind::collate: {
      type(e);
      if (!is_number_type(type(*e.args[0])) || e.args[0]->kind == ExprKind::placeholder) {
        const auto v = value(*e.args[0]);
        if (is_null(v) || std::holds_alternative<std::string>(v)) return v;
        return *to_text(v, type(*e.args[0]));
      }
      const auto text = text_of(*e.args[0]);
      if (!text) return {};
      return *text;
    }
    case ExprKind::case_when:
      return flow_value(e);
    case ExprKind::call: {
      if (e.value == "CAST" || e.value == "TEMPORAL") return cast_value(e);
      if (time_function(e)) return time_function_value(e);
      if (date_function(e)) return date_function_value(e);
      if (interval_function(e)) return interval_function_value(e);
      if (format_function(e)) return format_function_value(e);
      if (time_arithmetic(e)) return time_arithmetic_value(e);
      if (is_flow_control(e)) return flow_value(e);
      if (string_function(e)) return string_function_value(e);
      if (number_function(e)) return number_function_value(e);
      type(e);
      if (is_aggregate(e)) return _settings.aggregates->aggregate_value(e);
      if (inserted(e)) return _settings.columns->inserted_value(e.args[0]->path.back());
      if (is_values(e)) return {};
      ResultType t;
      Value v;
      _settings.variables->session_function(e.value, t, v);
      return v;
    }
    case ExprKind::user_variable:
      if (!_settings.variables) not_yet("variables");
      return _settings.variables->user_value(e.value);
    case ExprKind::system_variable:
      if (!_settings.variables) not_yet("variables");
      return _settings.variables->system_value(e.scope, e.value);
    case ExprKind::placeholder: {
      const auto& p = parameter(e);
      return p.unread() ? read_parameter(e, p.type) : p.value;
    }
    case ExprKind::column:
      type(e);
      if (_settings.columns && _settings.columns->find_column(e.path)) return _settings.columns->column_value(e.path);
      return _settings.outer->column_value(e.path);
    case ExprKind::subquery: {
      const auto rows = subquery_rows(e);
      if (e.value == "EXISTS") return int64_t{rows.empty() ? 0 : 1};
      type(e);
      if (rows.empty()) return {};
      if (rows.size() > 1) throw SqlError(1242, "21000", "Subquery returns more than 1 row");
      return rows[0][0];
    }
    default:
      type(e);
      not_yet("this expression");
  }
}

Evaluator::Merged Evaluator::merged(const std::vector<Operand>& operands, const std::string& operation) const {
  Merged out;
  out.derivation = {binary_collation, coercible_coercibility};
  ResultType& t = out.type;
  // NULL takes no part; a column counts as an expression over it.
  std::vector<ResultType> types;
  std::vector<Derivation> strings;
  std::vector<const Expr*> exprs;
  bool any_real = false, any_decimal = false, any_temporal = false, all_temporal = true;
  for (const auto& o : operands) {
    if (o.type.field_type == f::null) continue;
    types.push_back(o.expr->kind == ExprKind::column ? column_as_expression(o.type) : o.type);
    const auto& a = types.back();
    if (is_string(a)) {
      strings.push_back(derivation(*o.expr, o.type));
      exprs.push_back(o.expr);
    }
    any_temporal = any_temporal || is_temporal_type(a);
    all_temporal = all_temporal && is_temporal_type(a);
    any_real = any_real || a.field_type == f::double_ || a.field_type == f::float_;
    any_decimal = any_decimal || a.field_type == f::newdecimal;
  }
  if (types.empty()) {
    t.field_type = f::null;
    t.collation = binary_collation;
    t.flags = c::binary | c::num;
    return out;
  }
  if (all_temporal) {
    // Dates and times alone make the type a set operation's column takes.
    const auto joined = joined_type(types, _settings.result_collation);
    t = temporal_result_type(temporal_kind_of(joined), joined.decimals, false);
    t.field_type = joined.field_type;
    t.told_as = joined.field_type;
    return out;
  }
  // One beside a number makes a string, in the connection's character set.
  if (any_temporal) {
    if (strings.empty()) strings.push_back({_settings.result_collation, coercible_coercibility});
    exprs.resize(strings.size());
  }
  if (!strings.empty()) {
    // A string as long as the longest operand's text: in characters, or in
    // bytes for a binary string. A DOUBLE's text is 22 long, a FLOAT's its
    // type's length (observed).
    out.derivation = aggregate_collations(strings, operation, true, [&](size_t i) { return exprs[i] ? text_operand(*exprs[i]) : TextOperand{}; });
    const bool binary = out.derivation.first == binary_collation;
    bool blob = false, all_char = !any_temporal;
    uint64_t longest = 0;
    // The largest kind of BLOB among them (observed: LONG_BLOB over a
    // LONGTEXT).
    uint8_t blob_type = f::blob;
    const auto blob_rank = [](uint8_t type) { return type == f::long_blob ? 2 : type == f::medium_blob ? 1 : 0; };
    for (const auto& a : types)
      if (is_string(a) && is_blob(a.field_type)) {
        blob = true;
        if (blob_rank(a.field_type) > blob_rank(blob_type)) blob_type = a.field_type;
      }
    for (const auto& a : types) {
      uint64_t n = a.length;
      if (is_string(a)) {
        all_char = all_char && a.field_type == f::string;
        // A BLOB's length is as it is; another string's, in characters.
        if (!binary && !is_blob(a.field_type) && a.collation != binary_collation) n = a.length / widest_character(a.collation);
      } else if (a.field_type == f::double_) {
        n = 22;
      }
      longest = std::max(longest, n);
    }
    t.field_type = blob ? blob_type : all_char ? f::string : f::var_string;
    t.collation = binary ? binary_collation : out.derivation.first;
    t.length = static_cast<uint32_t>(std::min<uint64_t>(binary || blob ? longest : longest * widest_character(out.derivation.first), UINT32_MAX));
    t.decimals = any_decimals;
    t.flags = static_cast<uint16_t>(binary || is_bin(out.derivation.first) ? c::binary : 0);
    return out;
  }
  if (any_real) {
    t = double_type(double_length, false);
    // FLOATs stay a FLOAT but beside an INT, a DECIMAL or a DOUBLE, with the
    // most decimals and room for the most digits before them (observed).
    const bool single = std::none_of(types.begin(), types.end(), [](const ResultType& a) {
      return a.field_type == f::double_ || a.field_type == f::newdecimal || a.field_type == f::long_;
    });
    int decimals = 0;
    uint32_t whole = 0;
    for (const auto& a : types) {
      decimals = std::max(decimals, real_decimals(a));
      whole = std::max(whole, whole_length(a));
    }
    t = double_type_of(whole, decimals, false);
    if (!single) return out;
    t.field_type = f::float_;
    t.whole_float = true;
    return out;
  }
  if (any_decimal) {
    // Room for the most digits either side of the point.
    int whole = 0, scale = 0;
    for (const auto& a : types) {
      if (a.field_type == f::newdecimal) {
        // Of 31 decimals, the mark of a number whose decimals are not fixed,
        // every digit counts as a whole one (observed).
        whole = std::max(whole, a.decimals == any_decimals ? a.precision : a.precision - a.decimals);
        scale = std::max(scale, static_cast<int>(a.decimals));
      } else {
        whole = std::max(whole, a.precision);
      }
    }
    t = decimal_type(std::min(whole + scale, static_cast<int>(decimal_max_precision)), scale, false);
    return out;
  }
  // Integers: the widest type, one wider where an unsigned type at least as
  // wide as every signed one meets a signed one, DECIMAL past BIGINT.
  static constexpr std::array<uint8_t, 5> by_width = {f::tiny, f::short_, f::int24, f::long_, f::longlong};
  const auto width = [](uint8_t type) { return static_cast<int>(std::find(by_width.begin(), by_width.end(), type) - by_width.begin()); };
  // A YEAR counts only for its length, unless all are (observed).
  int widest_signed = -1, widest_unsigned = -1, precision = 0;
  uint32_t length = 0;
  for (const auto& a : types) {
    if (a.field_type == f::year) {
      precision = std::max(precision, a.precision);
      length = std::max(length, a.length);
      continue;
    }
    auto& widest = a.is_unsigned() ? widest_unsigned : widest_signed;
    widest = std::max(widest, std::min(width(a.field_type), 4));
    precision = std::max(precision, a.precision);
    length = std::max(length, a.length);
  }
  if (widest_signed < 0 && widest_unsigned < 0) {
    t = integer_type(precision, true, false);
    t.field_type = f::year;
    t.length = length;
    return out;
  }
  int result_width = std::max(widest_signed, widest_unsigned);
  if (widest_signed >= 0 && widest_unsigned >= widest_signed) {
    if (widest_unsigned == 4) {
      t = decimal_type(precision, 0, false);
      return out;
    }
    result_width = widest_unsigned + 1;
  }
  t = integer_type(precision, widest_signed < 0, false);
  t.field_type = by_width[static_cast<size_t>(result_width)];
  t.length = length;
  return out;
}

std::optional<uint16_t> Evaluator::case_collation(const Expr& e) const {
  std::vector<Derivation> strings;
  std::vector<const Expr*> exprs;
  bool all_strings = true;
  const auto add = [&](const Expr& x) {
    const auto t = type(x);
    if (t.field_type == f::null) return;
    if (!is_string(t)) {
      all_strings = false;
      return;
    }
    strings.push_back(derivation(x, t));
    exprs.push_back(&x);
  };
  add(*e.operand);
  for (size_t i = 0; i + 1 < e.args.size(); i += 2) add(*e.args[i]);
  if (!all_strings || strings.empty()) return std::nullopt;
  const auto chosen = aggregate_collations(strings, "case", false, [&](size_t i) { return text_operand(*exprs[i]); });
  if (!collation_by_id(chosen.first)) not_yet("comparing strings under " + collation_text(chosen.first));
  return chosen.first;
}

Evaluator::Merged Evaluator::flow_type(const Expr& e) const {
  auto& known = (*_known)[&e].merged;
  if (!known) known = flow_typed(e);
  return *known;
}

Evaluator::Merged Evaluator::flow_typed(const Expr& e) const {
  const auto operand = [&](const sql::ExprPtr& a) { return Operand{a.get(), type(*a)}; };
  const auto is_not_null = [](const ResultType& t) { return (t.flags & c::not_null) != 0; };
  // IF and CASE show a DECIMAL at the chosen value's own scale (observed).
  const auto own_scale = [](Merged m) {
    if (m.type.field_type == f::newdecimal) m.type.own_scale = true;
    return m;
  };
  if (e.kind == ExprKind::case_when) {
    if (e.operand) {
      case_collation(e);
    } else {
      for (size_t i = 0; i + 1 < e.args.size(); i += 2) type(*e.args[i]);
    }
    std::vector<Operand> results;
    for (size_t i = 1; i < e.args.size(); i += 2) results.push_back(operand(e.args[i]));
    if (e.otherwise) results.push_back(operand(e.otherwise));
    // NULL when nothing matches and there is no ELSE.
    bool not_null = e.otherwise != nullptr;
    for (const auto& r : results) not_null = not_null && is_not_null(r.type);
    auto m = merged(results, "case");
    if (not_null) m.type.flags = static_cast<uint16_t>(m.type.flags | c::not_null);
    return own_scale(m);
  }
  const auto& name = e.value;
  if ((name == "IFNULL" || name == "NULLIF") && e.args.size() != 2)
    throw SqlError(1582, "42000", "Incorrect parameter count in the call to native function '" + name + "'");
  std::vector<Operand> args;
  for (const auto& a : e.args) args.push_back(operand(a));
  if (name == "NULLIF") {
    // The first argument, NULL when the two are equal.
    string_collation(args, "nullif");
    const auto& first = args[0];
    Merged m;
    Evaluator scratch(_settings, _known);
    if (scratch.nullif_integer(*e.args[0], *e.args[1])) {
      m.type = integer_type(21, args[1].type.is_unsigned(), false);
      m.type.length = 22;
      m.derivation = {binary_collation, coercible_coercibility};
      return m;
    }
    m.type = first.expr->kind == ExprKind::column ? column_as_expression(first.type) : first.type;
    m.type.flags = static_cast<uint16_t>(m.type.flags & ~c::not_null);
    if (is_temporal_type(first.type)) m.type.told_as = f::var_string;
    m.derivation = is_string(first.type) ? derivation(*first.expr, first.type) : Derivation{binary_collation, coercible_coercibility};
    return m;
  }
  if (name == "IF") {
    type(*e.args[0]);
    auto m = merged({args[1], args[2]}, "if");
    if (is_not_null(args[1].type) && is_not_null(args[2].type)) m.type.flags = static_cast<uint16_t>(m.type.flags | c::not_null);
    return own_scale(m);
  }
  // IFNULL and COALESCE: NULL only when every argument may be.
  auto m = merged(args, name == "IFNULL" ? "ifnull" : "coalesce");
  if (std::any_of(args.begin(), args.end(), [&](const Operand& a) { return is_not_null(a.type); }))
    m.type.flags = static_cast<uint16_t>(m.type.flags | c::not_null);
  return m;
}

Value Evaluator::converted(const Value& v, const ResultType& from, const ResultType& to) {
  if (is_null(v)) return v;
  if (is_string(to)) {
    if (std::holds_alternative<std::string>(v)) return v;
    return *to_text(v, from);
  }
  if (to.field_type == f::double_ || to.field_type == f::float_) return real(v, from);
  if (to.field_type == f::newdecimal) return as_decimal(v);
  if (is_temporal_type(to) && is_temporal_type(from) && (temporal_kind_of(to) != temporal_kind_of(from) || to.decimals != from.decimals))
    return temporal_value(v, from, temporal_kind_of(to), to.decimals);
  return v;
}

const Expr* Evaluator::chosen(const Expr& e) {
  if (e.kind == ExprKind::case_when) {
    std::optional<uint16_t> collation;
    Value subject;
    ResultType subject_type;
    if (e.operand) {
      collation = case_collation(e);
      subject_type = type(*e.operand);
      subject = under(value(*e.operand), *e.operand, subject_type, collation);
    }
    for (size_t i = 0; i + 1 < e.args.size(); i += 2) {
      const auto& when = *e.args[i];
      bool hit = false;
      if (e.operand) {
        const auto when_type = type(when);
        const auto own = reread(*e.operand, {when_type});
        const auto order =
            compare_values(own ? own->value : subject, own ? own->type : subject_type, under(value(when), when, when_type, collation), when_type, collation);
        hit = order && *order == 0;
      } else {
        const auto b = truth(value(when), type(when));
        hit = b && *b;
      }
      if (hit) return e.args[i + 1].get();
    }
    return e.otherwise.get();
  }
  if (e.value == "IF") {
    const auto b = truth(value(*e.args[0]), type(*e.args[0]));
    return (b && *b ? e.args[1] : e.args[2]).get();
  }
  return is_null(nullif_value(e)) ? nullptr : e.args[0].get();
}

Value Evaluator::nullif_value(const Expr& e) {
  const auto ta = type(*e.args[0]), tb = type(*e.args[1]);
  const auto a = value(*e.args[0]);
  if (is_null(a)) return {};
  const auto collation = string_collation({{e.args[0].get(), ta}, {e.args[1].get(), tb}}, "nullif");
  auto other = side(*e.args[1], collation);
  const bool compared = !is_null(other.value);
  const Side first{e.args[0].get(), under(a, *e.args[0], ta, collation), ta, compared && read_before(*e.args[0])};
  other.quiet = compared && read_before(*e.args[1]);
  const auto order = compare_sides(first, other, collation);
  if (order && *order == 0) return {};
  const auto whole = nullif_integer(*e.args[0], *e.args[1]);
  return whole ? whole->value : a;
}

Value Evaluator::flow_value(const Expr& e) {
  const auto to = flow_type(e).type;
  // An argument as the result's type, a string as its character set holds it.
  const auto result = [&](const Expr& x) -> Value {
    const auto from = type(x);
    if (is_string(to) && is_number_type(from) && x.kind != ExprKind::placeholder) {
      const auto text = text_of(x);
      return text ? Value(*text) : Value{};
    }
    auto v = value(x);
    if (is_string(to)) v = under(std::move(v), x, from, to.collation);
    return converted(v, from, to);
  };
  if (e.kind == ExprKind::case_when || e.value == "IF") {
    const auto* taken = chosen(e);
    return taken ? result(*taken) : Value{};
  }
  if (e.value == "NULLIF") return nullif_value(e);
  for (const auto& a : e.args) {
    auto v = result(*a);
    if (!is_null(v)) return v;
  }
  return {};
}

std::string ColumnSource::written(const std::vector<std::string>& path) const {
  std::string out;
  for (size_t i = 0; i < path.size(); ++i) out += (i ? ".`" : "`") + path[i] + "`";
  return out;
}

namespace {

// (1 in (1,2)), (1 not in (1,2)) (observed).
std::string in_text(const ColumnSource* c, uint16_t set, const Expr& e, bool negated) {
  std::string out = "(" + mysql_text(*e.args[0], c, set) + (negated ? " not in (" : " in (");
  for (size_t i = 1; i < e.args.size(); ++i) out += (i > 1 ? "," : "") + mysql_text(*e.args[i], c, set);
  return out + "))";
}

// (2 between 1 and 3), (2 not between 1 and 3) (observed).
std::string between_text(const ColumnSource* c, uint16_t set, const Expr& e, bool negated) {
  return "(" + mysql_text(*e.args[0], c, set) + (negated ? " not between " : " between ") + mysql_text(*e.args[1], c, set) + " and " +
         mysql_text(*e.args[2], c, set) + ")";
}

// NOT of an expression as MySQL writes it once it has folded the negation
// in (observed): a comparison inverted, AND and OR by De Morgan, IN and
// BETWEEN as NOT IN and NOT BETWEEN, a value that is not a condition as its
// comparison (0 = x), anything else as not(x).
std::string negated_text(const ColumnSource* c, uint16_t set, const Expr& a) {
  if (a.kind == ExprKind::binary) {
    static const std::vector<std::pair<std::string, std::string>> inverse = {{"=", "<>"}, {"!=", "="}, {"<", ">="}, {"<=", ">"}, {">", "<="}, {">=", "<"}};
    for (const auto& [op, inverted] : inverse)
      if (a.value == op) return "(" + mysql_text(*a.args[0], c, set) + " " + inverted + " " + mysql_text(*a.args[1], c, set) + ")";
    if (a.value == "AND" || a.value == "OR")
      return "(" + negated_text(c, set, *a.args[0]) + (a.value == "AND" ? " or " : " and ") + negated_text(c, set, *a.args[1]) + ")";
  }
  if (a.kind == ExprKind::in) return in_text(c, set, a, !a.negated);
  if (a.kind == ExprKind::between) return between_text(c, set, a, !a.negated);
  const bool condition = a.kind == ExprKind::is || a.kind == ExprKind::like || (a.kind == ExprKind::binary && (logical(a.value) || comparison(a.value))) ||
                         (a.kind == ExprKind::unary && a.value == "NOT");
  if (!condition) return "(0 = " + mysql_text(a, c, set) + ")";
  return "(not(" + mysql_text(a, c, set) + "))";
}

// cast(1 as decimal(10,0)), cast(1 as char(3) charset latin1), BINARY as
// char charset binary, FLOAT past 24 bits a double, and convert(x using
// latin1) (observed). args[1] and args[2] are the length and scale written.
std::string cast_text(const ColumnSource* c, uint16_t set, const Expr& e) {
  const auto operand = mysql_text(*e.args[0], c, set);
  if (e.transcodes) return "convert(" + operand + " using " + named_set(e.charset).charset + ")";
  const auto given = [&](size_t i) { return e.args.size() > i ? std::string(significant(e.args[i]->value)) : std::string(); };
  const auto length = given(1);
  std::string to = lower_text(e.scope);
  if (e.scope == "DECIMAL") {
    to += "(" + (length.empty() ? "10" : length) + "," + (given(2).empty() ? "0" : given(2)) + ")";
  } else if (e.scope == "CHAR" || e.scope == "BINARY") {
    to = "char" + (length.empty() ? "" : "(" + length + ")") + " charset ";
    if (e.scope == "BINARY")
      to += "binary";
    else if (!e.charset.empty())
      to += e.charset == "national" ? "utf8mb3" : named_set(e.charset).charset;
    else if (const auto* own = find_collation(set))
      to += own->charset;
  } else if (e.scope == "FLOAT") {
    if (const auto bits = parse_uint(length); bits && *bits > 24) to = "double";
  } else if (!length.empty()) {
    to += "(" + length + ")";
  }
  return "cast(" + operand + " as " + to + ")";
}

// 'it\'s', _latin1'a' with an introducer, but N'a' and _latin1 x'61' as 'a'.
// With an introducer the bytes are those sent, each that is no utf8mb4 a
// question mark (observed).
std::string string_text(const Expr& e) {
  const bool marked = !e.charset.empty() && !e.path.empty() && e.scope != "N";
  std::string out = marked ? "_" + e.charset + "'" : "'";
  const bool narrow = marked && (e.charset == "latin1" || e.charset == "ascii");
  for (const char ch : narrow ? converted("binary", "utf8mb4", own_bytes(e.charset, e.value)) : e.value) {
    if (ch == '\n')
      out += "\\n";
    else if (ch == '\r')
      out += "\\r";
    else if (ch == '\0')
      out += "\\0";
    else if (ch == '\x1a')
      out += "\\Z";
    else if (ch == '\\' || ch == '\'')
      out += std::string("\\") + ch;
    else
      out.push_back(ch);
  }
  return out + "'";
}

// 0x0a, and X'' for none, a bit literal too (observed).
std::string bytes_text(const std::string& bytes) {
  if (bytes.empty()) return "X''";
  static constexpr char digits[] = "0123456789abcdef";
  std::string out = "0x";
  for (const char ch : bytes) {
    const auto b = static_cast<uint8_t>(ch);
    out.push_back(digits[b >> 4]);
    out.push_back(digits[b & 0xf]);
  }
  return out;
}

}  // namespace

std::string mysql_text(const Expr& e, const ColumnSource* c, uint16_t set) {
  switch (e.kind) {
    case ExprKind::column:
      // `db`.`table`.`column`, the table by its alias (observed).
      return c ? c->written(e.path) : sql::to_string(e);
    case ExprKind::null:
      return "NULL";
    case ExprKind::boolean:
      return e.value == "TRUE" ? "true" : "false";
    case ExprKind::integer:
    case ExprKind::decimal: {
      // As it is held (observed): 65 nines past 81 whole digits.
      const auto held = written_literal(e.value);
      const std::string text(significant(held.text));
      return text.starts_with('.') ? "0" + text : text;
    }
    case ExprKind::floating:
      return e.value;
    case ExprKind::string:
      return string_text(e);
    case ExprKind::hex:
    case ExprKind::bits:
      return bytes_text(e.value);
    case ExprKind::collate:
      return "(" + mysql_text(*e.args[0], c, set) + " collate " + lower_text(e.value) + ")";
    case ExprKind::unary: {
      if (e.value == "-") return "-(" + mysql_text(*e.args[0], c, set) + ")";
      if (e.value == "NOT") return negated_text(c, set, *e.args[0]);
      return e.value + "(" + mysql_text(*e.args[0], c, set) + ")";
    }
    case ExprKind::is:
      // (NULL is null), as MySQL writes it (observed).
      return "(" + mysql_text(*e.args[0], c, set) + " is " + (e.negated ? "not " : "") + lower_text(e.value) + ")";
    case ExprKind::in:
      return in_text(c, set, e, e.negated);
    case ExprKind::between:
      return between_text(c, set, e, e.negated);
    case ExprKind::like: {
      // ('a' like 'a' escape '|'); NOT LIKE as not(...) (observed).
      const std::string text = "(" + mysql_text(*e.args[0], c, set) + " like " + mysql_text(*e.args[1], c, set) +
                               (e.args.size() > 2 ? " escape " + mysql_text(*e.args[2], c, set) : "") + ")";
      return e.negated ? "(not(" + text + "))" : text;
    }
    case ExprKind::case_when: {
      // (case 1 when 1 then 1 else 3 end) (observed).
      std::string out = "(case ";
      if (e.operand) out += mysql_text(*e.operand, c, set) + " ";
      for (size_t i = 0; i + 1 < e.args.size(); i += 2) out += "when " + mysql_text(*e.args[i], c, set) + " then " + mysql_text(*e.args[i + 1], c, set) + " ";
      if (e.otherwise) out += "else " + mysql_text(*e.otherwise, c, set) + " ";
      return out + "end)";
    }
    case ExprKind::binary: {
      std::string op = e.value;
      if (op == "!=") op = "<>";
      if (op == "AND") op = "and";
      if (op == "OR") op = "or";
      if (op == "XOR") op = "xor";
      return "(" + mysql_text(*e.args[0], c, set) + " " + op + " " + mysql_text(*e.args[1], c, set) + ")";
    }
    case ExprKind::call: {
      if (e.value == "CAST") return cast_text(c, set, e);
      // abs(-(9223372036854775808)): the name in lower case.
      std::string out = lower_text(e.value) + "(";
      for (size_t i = 0; i < e.args.size(); ++i) out += (i ? "," : "") + mysql_text(*e.args[i], c, set);
      return out + ")";
    }
    default:
      return sql::to_string(e);
  }
}

namespace {

// A name without its leading blanks and control characters, cut to at most
// `longest` bytes, a character whole.
std::string trimmed_name(const std::string& name, size_t longest) {
  size_t begin = 0;
  while (begin < name.size() && (static_cast<uint8_t>(name[begin]) <= 0x20 || name[begin] == 0x7f)) ++begin;
  std::string out = name.substr(begin);
  if (out.size() > longest) {
    size_t end = longest;
    while (end > 0 && (static_cast<uint8_t>(out[end]) & 0xc0) == 0x80) --end;
    out.resize(end);
  }
  return out;
}

constexpr size_t longest_alias = 256;
constexpr size_t longest_generated_name = 255;

}  // namespace

std::string alias_name(const std::string& alias) { return trimmed_name(alias, longest_alias); }

std::optional<Warning> alias_warning(const std::string& alias) {
  const auto kept = alias_name(alias);
  if (kept.size() == alias.size()) return std::nullopt;
  if (kept.empty()) return Warning{"Warning", 1474, "Name '" + alias + "' has become ''"};
  return Warning{"Warning", 1466, "Leading spaces are removed from name '" + alias + "'"};
}

std::string held_name(const std::string& client, const std::string& name) {
  return client == "utf8mb3" || client == "binary" ? name : converted(client, "utf8mb3", name);
}

std::string column_name(const sql::SelectItem& item, const std::string& client, const std::string& connection) {
  if (item.has_alias) return held_name(client, alias_name(item.alias));
  if (item.star) return "*";
  // A generated name is cut as it is held. A literal alone is named by itself,
  // in its own set; x'..' and b'..' by the text, as any other item.
  if (item.expr && item.expr->kind == ExprKind::string && !item.expr->path.empty()) {
    const auto& e = *item.expr;
    const std::string own = e.charset.empty() ? connection : introduced(e.charset).charset;
    // What begins it and is no character goes (observed: an ascii literal's
    // leading bytes past 7F).
    size_t begin = 0;
    const auto& text = e.path.front();
    while (begin < text.size()) {
      const auto [c, length] = utf8::decode_held(text, begin);
      if (length == 0 || !utf8::is_stand_in(c)) break;
      begin += length;
    }
    return trimmed_name(held_name(own == "binary" ? "ascii" : own, text.substr(begin)), longest_generated_name);
  }
  return trimmed_name(held_name(client, item.text), longest_generated_name);
}

}  // namespace kvasir::exec

namespace kvasir::exec {

namespace {

// The columns a subquery sees beyond its own: the enclosing query's, then
// those it sees beyond its own.
class Scope : public ColumnSource {
 public:
  Scope(const ColumnSource* near, const ColumnSource* far) : _near(near), _far(far) {}
  std::optional<Found> find_column(const std::vector<std::string>& path) const override {
    if (_near)
      if (auto found = _near->find_column(path)) return found;
    if (_far) return _far->find_column(path);
    return std::nullopt;
  }
  Value column_value(const std::vector<std::string>& path) const override {
    if (_near && _near->find_column(path)) return _near->column_value(path);
    return _far->column_value(path);
  }

 private:
  const ColumnSource* _near;
  const ColumnSource* _far;
};

}  // namespace

ResultType Evaluator::subquery_type(const Expr& e) const {
  if (!_settings.queries) not_yet("subqueries here");
  if (e.value == "EXISTS") return boolean_type(true);
  const auto& columns = subquery_columns(e);
  if (columns.size() != 1) throw SqlError(1241, "21000", "Operand should contain 1 column(s)");
  auto t = columns[0].type;
  // Its column as an expression (observed: a number BINARY, a string with
  // decimals 31, a table's column as well).
  t.length = expression_length(t);
  if (t.flags & c::num) t.flags = static_cast<uint16_t>(t.flags | c::binary);
  if (is_string(t) || (t.field_type == f::null && t.told_as)) t.decimals = any_decimals;
  // Read as text, with no zeros and a FLOAT whole (observed).
  t.zero_fill = 0;
  t.whole_float = t.field_type == f::float_;
  t.flags = static_cast<uint16_t>(t.flags & ~(c::zerofill | c::primary_key | c::unique_key | c::multiple_key | c::part_key | c::no_default_value));
  // Only a query with no FROM, WHERE or HAVING must give a row (observed:
  // (SELECT 1) is NOT NULL, (SELECT 1 FROM DUAL WHERE FALSE) is not).
  const auto& q = *e.query;
  if (q.set || !q.from.empty() || q.where || q.having || q.limit) t.flags = static_cast<uint16_t>(t.flags & ~c::not_null);
  // A date read from a table is told as text (observed); (SELECT CURDATE())
  // is the date itself.
  if (is_temporal_type(t) && !t.told_as && !q.from.empty()) t.told_as = t.field_type;
  return t;
}

const std::vector<QueryColumn>& Evaluator::subquery_columns(const Expr& e) const {
  if (const auto found = _known->find(&e); found != _known->end() && found->second.columns) return *found->second.columns;
  const Scope scope(_settings.columns, _settings.outer);
  auto columns = _settings.queries->query_columns(*e.query, &scope);
  return (*_known)[&e].columns.emplace(std::move(columns));
}

TextOperand Evaluator::text_operand(const Expr& e) const {
  if (e.kind == ExprKind::subquery && e.value.empty() && _settings.queries) {
    auto out = subquery_columns(e).at(0).text.told();
    // Only a query that must give its one row is the constant it selects.
    const auto& q = *e.query;
    if (q.set || !q.from.empty() || q.where || q.having || q.limit) out.constant.reset();
    return out;
  }
  TextOperand out;
  out.derivation = text_derivation(e);
  if (e.kind == ExprKind::column) {
    const auto found = found_column(e.path);
    const auto text = found && found->text ? found->text() : TextOperand{};
    out.constant = text.constant;
    out.ascii = ascii_only(e);
    out.field = !found || !found->text || text.field;
    return out;
  }
  if (is_aggregate(e) && (e.value == "MIN" || e.value == "MAX") && e.args.size() == 1 && e.args[0]->kind == ExprKind::column) {
    const auto& rows = _settings.aggregates ? _settings.aggregates->row_evaluator() : *this;
    out.field = rows.text_operand(*e.args[0]).field;
  }
  if (const auto text = e.kind == ExprKind::placeholder ? std::optional(to_text(parameter(e).value, parameter(e).type)) : constant_text(e))
    out.constant = text->value_or("");
  out.ascii = ascii_only(e);
  out.parameter = e.kind == ExprKind::placeholder;
  return out;
}

std::vector<std::vector<Value>> Evaluator::subquery_rows(const Expr& e) {
  if (!_settings.queries) not_yet("subqueries here");
  const Scope scope(_settings.columns, _settings.outer);
  return _settings.queries->query_rows(*e.query, &scope);
}

}  // namespace kvasir::exec

namespace kvasir::exec {

size_t Evaluator::arity(const Expr& e) const {
  if (e.kind == ExprKind::row) return e.args.size();
  if (e.kind == ExprKind::subquery && e.value.empty() && e.scope.empty() && _settings.queries) return subquery_columns(e).size();
  return 1;
}

ResultType Evaluator::row_type(const Expr& e) const {
  const auto& left = *e.args[0];
  const size_t n = arity(left);
  const auto columns = [&](size_t count) { return SqlError(1241, "21000", "Operand should contain " + std::to_string(count) + " column(s)"); };
  // The elements' types, flattened; NULL possible when any may be, or a
  // subquery side may give no row.
  bool not_null_all = true;
  const std::function<void(const Expr&)> visit = [&](const Expr& x) {
    if (x.kind == ExprKind::row) {
      for (const auto& a : x.args) visit(*a);
    } else if (x.kind == ExprKind::subquery) {
      const auto& q = *x.query;
      if (q.set || !q.from.empty() || q.where || q.having || q.limit) not_null_all = false;
      for (const auto& column : subquery_columns(x))
        if (!(column.type.flags & c::not_null)) not_null_all = false;
    } else {
      if (!(type(x).flags & c::not_null)) not_null_all = false;
    }
  };
  if (e.kind == ExprKind::in) {
    for (size_t i = 1; i < e.args.size(); ++i)
      if (arity(*e.args[i]) != n) throw columns(n);
    for (const auto& a : e.args) visit(*a);
    if (e.args.size() == 2 && e.args[1]->kind == ExprKind::subquery) not_null_all = false;
    return boolean_type(not_null_all);
  }
  if (!e.args[1]->scope.empty()) throw columns(1);
  if (arity(*e.args[1]) != n) throw columns(n);
  visit(left);
  visit(*e.args[1]);
  return boolean_type(e.value == "<=>" || not_null_all);
}

Evaluator::RowSide Evaluator::row_side(const Expr& e) {
  RowSide side;
  const std::function<void(const Expr&)> visit = [&](const Expr& x) {
    if (x.kind == ExprKind::row) {
      for (const auto& a : x.args) visit(*a);
      return;
    }
    if (x.kind == ExprKind::subquery) {
      const auto& columns = subquery_columns(x);
      const auto rows = subquery_rows(x);
      if (rows.size() > 1) throw SqlError(1242, "21000", "Subquery returns more than 1 row");
      if (rows.empty()) side.empty = true;
      for (size_t i = 0; i < columns.size(); ++i) {
        side.values.push_back(rows.empty() ? Value{} : rows[0][i]);
        side.types.push_back(columns[i].type);
        side.operands.push_back(columns[i].text);
        side.exprs.push_back(&x);
      }
      return;
    }
    side.types.push_back(type(x));
    side.values.push_back(value(x));
    side.operands.push_back(text_operand(x));
    side.exprs.push_back(&x);
  };
  visit(e);
  return side;
}

std::optional<int> Evaluator::compare_elements(const RowSide& a, const RowSide& b, size_t i, const std::string& op) {
  if (!is_string(a.types[i]) || !is_string(b.types[i]))
    return compare_sides({a.exprs[i], a.values[i], a.types[i]}, {b.exprs[i], b.values[i], b.types[i]}, std::nullopt);
  const auto operand = [&](size_t side) {
    auto out = side == 0 ? a.operands[i] : b.operands[i];
    // A list of rows converts even a constant as its value comes (observed).
    if (op == " IN ") out.constant.reset();
    return out;
  };
  const auto chosen = aggregate_collations({a.operands[i].told().derivation, b.operands[i].told().derivation}, op, false, operand).first;
  if (!collation_by_id(chosen)) not_yet("comparing strings under " + collation_text(chosen));
  const auto converted_to = [&](const RowSide& side) {
    const auto* info = find_collation(side.operands[i].derivation.first);
    return under(side.values[i], info ? info->charset : std::string("binary"), chosen);
  };
  return compare_values(converted_to(a), a.types[i], converted_to(b), b.types[i], chosen);
}

std::optional<bool> Evaluator::rows_equal(const RowSide& a, const RowSide& b, const std::string& op) {
  if (a.empty || b.empty) return std::nullopt;
  bool unknown = false;
  for (size_t i = 0; i < a.values.size() && i < b.values.size(); ++i) {
    const auto c3 = compare_elements(a, b, i, op);
    if (!c3) {
      unknown = true;
    } else if (*c3 != 0) {
      return false;
    }
  }
  if (unknown) return std::nullopt;
  return true;
}

Value Evaluator::row_value(const Expr& e) {
  row_type(e);
  const auto left = row_side(*e.args[0]);
  if (e.kind == ExprKind::in) {
    // Any row equal: 1; else any unknown: NULL; else 0.
    bool unknown = false;
    const auto settle = [&](const std::optional<bool>& eq) {
      if (!eq) unknown = true;
      return eq && *eq;
    };
    if (e.args.size() == 2 && e.args[1]->kind == ExprKind::subquery) {
      RowSide right;
      for (const auto& column : subquery_columns(*e.args[1])) {
        right.types.push_back(column.type);
        right.operands.push_back(column.text);
        right.exprs.push_back(e.args[1].get());
      }
      const auto rows = subquery_rows(*e.args[1]);
      if (rows.empty()) return int64_t{e.negated ? 1 : 0};
      for (const auto& row : rows) {
        right.values = row;
        if (settle(rows_equal(left, right, " IN "))) return int64_t{e.negated ? 0 : 1};
      }
    } else {
      for (size_t i = 1; i < e.args.size(); ++i)
        if (settle(rows_equal(left, row_side(*e.args[i]), " IN "))) return int64_t{e.negated ? 0 : 1};
    }
    if (unknown) return {};
    return int64_t{e.negated ? 1 : 0};
  }
  const auto& op = e.value;
  const auto right = row_side(*e.args[1]);
  if (op == "<=>") {
    if (left.empty || right.empty) return int64_t{left.empty && right.empty ? 1 : 0};
    for (size_t i = 0; i < left.values.size(); ++i) {
      const bool ln = is_null(left.values[i]), rn = is_null(right.values[i]);
      if (ln || rn) {
        if (ln != rn) return int64_t{0};
        continue;
      }
      const auto c3 = compare_elements(left, right, i, op);
      if (c3 && *c3 != 0) return int64_t{0};
    }
    return int64_t{1};
  }
  if (op == "=" || op == "!=") {
    const auto eq = rows_equal(left, right, op);
    if (!eq) return {};
    return int64_t{(*eq == (op == "=")) ? 1 : 0};
  }
  // Ordering: the first pair that differs decides; an unknown pair before it
  // makes it unknown.
  if (left.empty || right.empty) return {};
  for (size_t i = 0; i < left.values.size(); ++i) {
    const auto c3 = compare_elements(left, right, i, op);
    if (!c3) return {};
    if (*c3 == 0) continue;
    const bool holds = (op == "<" || op == "<=") ? *c3 < 0 : *c3 > 0;
    return int64_t{holds ? 1 : 0};
  }
  return int64_t{(op == "<=" || op == ">=") ? 1 : 0};
}

}  // namespace kvasir::exec
