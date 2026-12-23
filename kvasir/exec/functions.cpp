//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The string functions, typed and evaluated as MySQL 8.4.13 does (the
// manual's "String Functions and Operators", as observed).

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "kvasir/exec/casing.h"
#include "kvasir/exec/charset.h"
#include "kvasir/exec/collation.h"
#include "kvasir/exec/expression.h"
#include "kvasir/exec/variables.h"
#include "kvasir/protocol/types.h"

namespace kvasir::exec {

namespace {

namespace f = protocol::field_type;
namespace c = protocol::column_flag;
using sql::Expr;

constexpr uint16_t binary_collation = protocol::collation::binary;
// The longest a VARCHAR result can be, in bytes; longer is a BLOB.
constexpr uint64_t max_varchar_bytes = 65535;
constexpr uint64_t max_medium_blob_bytes = 16777215;
// The longest a string result is reported as: max_allowed_packet's default,
// whatever the node's is (observed).
constexpr uint64_t reported_packet = default_max_allowed_packet;
// The length of a DOUBLE's text, as a string result counts it (observed).
constexpr uint64_t double_text_length = 22;

[[noreturn]] void wrong_count(const std::string& name) {
  throw SqlError(1582, "42000", "Incorrect parameter count in the call to native function '" + name + "'");
}

size_t characters(std::string_view s) {
  size_t n = 0;
  for (const char ch : s)
    if ((static_cast<uint8_t>(ch) & 0xc0) != 0x80) ++n;
  return n;
}

bool is_length(const std::string& name) { return name == "LENGTH" || name == "OCTET_LENGTH" || name == "CHAR_LENGTH" || name == "CHARACTER_LENGTH"; }
bool is_substring(const std::string& name) { return name == "SUBSTRING" || name == "SUBSTR" || name == "MID"; }
bool is_left_right(const std::string& name) { return name == "LEFT" || name == "RIGHT"; }
bool is_locate(const std::string& name) { return name == "LOCATE" || name == "INSTR" || name == "POSITION"; }
bool is_collation_name(const std::string& name) { return name == "COLLATION" || name == "CHARSET"; }
bool is_trim(const std::string& name) { return name == "TRIM" || name == "LTRIM" || name == "RTRIM"; }
bool is_case(const std::string& name) { return name == "UPPER" || name == "UCASE" || name == "LOWER" || name == "LCASE"; }

// Where each character of `s` starts, then its end: each byte when `bytes`.
std::vector<size_t> character_starts(const std::string& s, bool bytes) {
  std::vector<size_t> starts;
  for (size_t i = 0; i < s.size(); ++i)
    if (bytes || (static_cast<uint8_t>(s[i]) & 0xc0) != 0x80) starts.push_back(i);
  starts.push_back(s.size());
  return starts;
}

// Whether an expression is a constant, whose value MySQL reads when typing
// it: literals and operators over them.
bool is_constant(const Expr& e) {
  switch (e.kind) {
    case sql::ExprKind::null:
    case sql::ExprKind::boolean:
    case sql::ExprKind::integer:
    case sql::ExprKind::decimal:
    case sql::ExprKind::floating:
    case sql::ExprKind::string:
    case sql::ExprKind::hex:
    case sql::ExprKind::bits:
      return true;
    case sql::ExprKind::unary:
    case sql::ExprKind::binary:
      return std::all_of(e.args.begin(), e.args.end(), [](const sql::ExprPtr& a) { return is_constant(*a); });
    default:
      return false;
  }
}

}  // namespace

std::optional<int64_t> Evaluator::integer_argument(const Expr& x) {
  constexpr int64_t most = std::numeric_limits<int64_t>::max(), least = std::numeric_limits<int64_t>::min();
  const auto t = type(x);
  const auto v = value(x);
  if (is_null(v)) return std::nullopt;
  if (const auto* i = std::get_if<int64_t>(&v)) return *i;
  if (const auto* u = std::get_if<uint64_t>(&v)) return *u > static_cast<uint64_t>(most) ? most : static_cast<int64_t>(*u);
  if (const auto* d = std::get_if<Decimal>(&v)) {
    const auto whole = d->rounded(0).to_int();
    return whole ? *whole : d->negative() ? least : most;
  }
  if (const auto* r = std::get_if<double>(&v)) {
    const double whole = std::nearbyint(*r);
    if (!(whole > -9223372036854775808.0)) return least;
    if (!(whole < 9223372036854775808.0)) return most;
    return static_cast<int64_t>(whole);
  }
  const auto& s = std::get<std::string>(v);
  if (t.number_string) {
    uint64_t out = 0;
    for (const char ch : s) out = (out << 8) | static_cast<uint8_t>(ch);
    return out > static_cast<uint64_t>(most) ? most : static_cast<int64_t>(out);
  }
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
  const bool negative = i < s.size() && s[i] == '-';
  if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
  uint64_t magnitude = 0;
  bool overflow = false;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    const auto digit = static_cast<uint64_t>(s[i] - '0');
    if (magnitude > (std::numeric_limits<uint64_t>::max() - digit) / 10) overflow = true;
    magnitude = overflow ? magnitude : magnitude * 10 + digit;
    ++i;
  }
  size_t rest = i;
  while (rest < s.size() && s[rest] == ' ') ++rest;
  if (rest != s.size()) _warnings.push_back({"Warning", er_truncated_wrong_value, "Truncated incorrect INTEGER value: '" + s + "'"});
  if (negative) return overflow || magnitude > static_cast<uint64_t>(most) ? least : -static_cast<int64_t>(magnitude);
  return overflow || magnitude > static_cast<uint64_t>(most) ? most : static_cast<int64_t>(magnitude);
}

std::optional<std::optional<int64_t>> Evaluator::constant_integer(const Expr& x) const {
  if (!is_constant(x)) return std::nullopt;
  Evaluator scratch(_settings, _known);
  return scratch.integer_argument(x);
}

namespace {

// A constant, or a pure string function over constants, which MySQL folds
// when typing (observed: STR_TO_DATE's type follows CONCAT('%Y-', '%m')).
bool foldable(const Expr& e) {
  if (is_constant(e)) return true;
  static constexpr std::array<std::string_view, 15> pure = {"CONCAT", "CONCAT_WS", "LOWER", "UPPER", "LCASE", "UCASE", "REPLACE", "SUBSTRING",
                                                            "SUBSTR", "LEFT",      "RIGHT", "TRIM",  "LTRIM", "RTRIM", "REPEAT"};
  if (e.kind != sql::ExprKind::call || std::find(pure.begin(), pure.end(), e.value) == pure.end()) return false;
  return std::all_of(e.args.begin(), e.args.end(), [](const sql::ExprPtr& a) { return foldable(*a); });
}

}  // namespace

std::optional<std::optional<std::string>> Evaluator::constant_text(const Expr& x) const {
  if (!foldable(x)) return std::nullopt;
  Evaluator scratch(_settings, _known);
  const auto t = scratch.type(x);
  const auto v = scratch.value(x);
  if (is_null(v)) return std::optional<std::string>{};
  return to_text(v, t);
}

Evaluator::Derivation Evaluator::text_derivation(const Expr& e) const {
  const auto t = type(e);
  if (t.field_type == f::null) return {binary_collation, ignorable_coercibility};
  if (is_string_type(t)) return derivation(e, t);
  return {_settings.result_collation, numeric_coercibility};
}

Evaluator::Derivation Evaluator::held_derivation(const Expr& e) const {
  if (arity(e) != 1) throw SqlError(1241, "21000", "Operand should contain 1 column(s)");
  const auto t = type(e);
  const bool string = is_string_type(t) && t.field_type != f::null;
  // A user variable is as coercible as a column whatever it holds (observed).
  if (e.kind == sql::ExprKind::user_variable) return {string ? t.collation : binary_collation, implicit_coercibility};
  if (string || t.field_type == f::null) return text_derivation(e);
  return {binary_collation, numeric_coercibility};
}

std::optional<Evaluator::Merged> Evaluator::string_function(const Expr& e) const {
  if (const auto found = _known->find(&e); found != _known->end() && found->second.merged) return found->second.merged;
  const auto m = string_function_typed(e);
  if (m) (*_known)[&e].merged = m;
  return m;
}

std::optional<Evaluator::Merged> Evaluator::string_function_typed(const Expr& e) const {
  if (e.kind != sql::ExprKind::call) return std::nullopt;
  const auto& name = e.value;
  // Each function and how many arguments it takes.
  struct Arity {
    std::string_view name;
    size_t least, most;
  };
  static constexpr size_t any = std::numeric_limits<size_t>::max();
  static constexpr std::array<Arity, 31> arities = {
      {{"CONCAT", 1, any},    {"CONCAT_WS", 2, any}, {"LENGTH", 1, 1},  {"OCTET_LENGTH", 1, 1}, {"CHAR_LENGTH", 1, 1}, {"CHARACTER_LENGTH", 1, 1},
       {"SUBSTRING", 2, 3},   {"SUBSTR", 2, 3},      {"MID", 2, 3},     {"LEFT", 2, 2},         {"RIGHT", 2, 2},       {"TRIM", 1, 2},
       {"LTRIM", 1, 1},       {"RTRIM", 1, 1},       {"REPLACE", 3, 3}, {"LOCATE", 2, 3},       {"INSTR", 2, 2},       {"POSITION", 2, 2},
       {"LPAD", 3, 3},        {"RPAD", 3, 3},        {"REPEAT", 2, 2},  {"REVERSE", 1, 1},      {"UPPER", 1, 1},       {"UCASE", 1, 1},
       {"LOWER", 1, 1},       {"LCASE", 1, 1},       {"STRCMP", 2, 2},  {"HEX", 1, 1},          {"COLLATION", 1, 1},   {"CHARSET", 1, 1},
       {"COERCIBILITY", 1, 1}}};
  const auto found = std::find_if(arities.begin(), arities.end(), [&](const Arity& a) { return a.name == name; });
  if (found == arities.end()) return std::nullopt;
  if (e.args.size() < found->least || e.args.size() > found->most) wrong_count(name);
  const bool concat = name == "CONCAT", concat_ws = name == "CONCAT_WS";
  const bool left_right = is_left_right(name);
  Merged m;
  if (name == "STRCMP") {
    // -1, 0 or 1: a signed integer of two characters, NULL when either
    // argument is. The two compare as strings under their collations
    // aggregated as a comparison's, 1267 when they cannot be.
    const auto collation = aggregate_texts({e.args[0].get(), e.args[1].get()}, "strcmp", false).first;
    if (!collation_by_id(collation))
      throw SqlError(er_not_supported_yet, "42000", "This version of Kvasir doesn't yet support 'comparing strings under this collation'");
    m.type = integer_type(1, false, !type(*e.args[0]).nullable() && !type(*e.args[1]).nullable());
    m.derivation = {binary_collation, numeric_coercibility};
    return m;
  }
  if (name == "COERCIBILITY") {
    held_derivation(*e.args[0]);
    m.type = integer_type(9, false, true);
    m.type.length = 10;
    m.derivation = {binary_collation, numeric_coercibility};
    return m;
  }
  if (is_collation_name(name)) {
    // A name of 64 characters, possibly NULL as MySQL tells it (observed).
    held_derivation(*e.args[0]);
    m.type.field_type = f::var_string;
    m.type.collation = _settings.result_collation;
    m.type.length = 64 * _settings.result_max_bytes;
    m.type.decimals = protocol::not_fixed_decimals;
    m.derivation = {utf8mb3_general_ci, coercible_coercibility};
    return m;
  }
  if (is_length(name)) {
    m.type = integer_type(9, false, !type(*e.args[0]).nullable());
    m.derivation = {binary_collation, numeric_coercibility};
    return m;
  }
  if (is_locate(name)) {
    const bool not_null = std::all_of(e.args.begin(), e.args.end(), [&](const sql::ExprPtr& a) { return !type(*a).nullable(); });
    m.type = integer_type(10, false, not_null);
    m.derivation = {binary_collation, numeric_coercibility};
    return m;
  }
  // The strings' collations aggregated: a number's is the connection's at
  // NUMERIC coercibility, NULL's binary at IGNORABLE.
  const size_t strings = concat || concat_ws ? e.args.size() : 1;
  std::vector<ResultType> types;
  std::vector<const Expr*> texts;
  for (size_t i = 0; i < strings; ++i) {
    types.push_back(type(*e.args[i]));
    texts.push_back(e.args[i].get());
  }
  // The others hold their first argument's collation.
  m.derivation = aggregate_texts(texts, concat ? "concat" : "concat_ws", true);
  // HEX's digits are in the connection's collation, whatever it is given.
  const bool hex = name == "HEX";
  if (hex) m.derivation = {_settings.result_collation, coercible_coercibility};
  // Numbers alone make a string as a literal is one (observed).
  if (m.derivation.second == numeric_coercibility) m.derivation.second = coercible_coercibility;
  const bool binary = m.derivation.first == binary_collation;
  // Each argument's text at its longest: characters, or bytes when the
  // result is binary; a BLOB's length as it is.
  const auto longest = [&](const ResultType& t) -> uint64_t {
    if (t.field_type == f::null) return 0;
    if (is_string_type(t)) {
      const bool blob = t.field_type == f::blob || t.field_type == f::tiny_blob || t.field_type == f::medium_blob || t.field_type == f::long_blob;
      return binary || blob || t.collation == binary_collation ? t.length : t.length / widest_character(t.collation);
    }
    if (t.field_type == f::double_) return double_text_length;
    // A derived table's date has its length in the connection's bytes.
    return expression_length(t) / widest_character(t.collation);
  };
  const auto constant = [&](size_t i) { return constant_integer(*e.args[i]); };
  // Past max_allowed_packet a length is as long as anything can be.
  constexpr uint64_t past_reported = reported_packet + 1;
  uint64_t total = 0;
  // A length or count that is not a constant: as long as anything can be,
  // reported as max_allowed_packet in characters (observed).
  bool unbounded = false;
  if (concat || concat_ws) {
    for (size_t i = concat_ws ? 1 : 0; i < types.size(); ++i) total += longest(types[i]);
    // CONCAT_WS: a separator between each two arguments, NULL or not.
    if (concat_ws) total += longest(types[0]) * (types.size() - 2);
  } else if (hex) {
    // Two digits for each byte the string's own set could need, a BLOB's or
    // TEXT's length counted as characters; a number's is its 64 bits
    // (observed).
    const auto& a = types[0];
    if (a.field_type == f::null) {
      total = 0;
    } else if (is_string_type(a)) {
      const bool blob = a.field_type == f::blob || a.field_type == f::tiny_blob || a.field_type == f::medium_blob || a.field_type == f::long_blob;
      total = uint64_t{a.length} * (blob ? widest_character(a.collation) : 1) * 2;
    } else {
      total = is_temporal_type(a) ? uint64_t{a.length} / widest_character(a.collation) * 2 : 16;
    }
  } else if (is_trim(name) || name == "REVERSE" || is_case(name)) {
    total = longest(types[0]);
  } else if (name == "REPLACE") {
    // The string's length times one less than the replacement's, at least
    // once (observed).
    const uint64_t replacement = longest(type(*e.args[2]));
    total = longest(types[0]) * std::max<uint64_t>(1, replacement > 0 ? replacement - 1 : 0);
  } else if (name == "LPAD" || name == "RPAD") {
    // The length asked for; a negative one reads as past any limit.
    const auto n = constant(1);
    if (!n || !*n) {
      unbounded = true;
    } else {
      total = **n < 0 ? past_reported : std::min(static_cast<uint64_t>(**n), past_reported);
    }
  } else if (name == "REPEAT") {
    // The string times the count; a negative count reads as past any limit.
    const auto n = constant(1);
    const uint64_t each = longest(types[0]);
    if (!n || !*n) {
      unbounded = true;
    } else if (**n < 0) {
      total = each == 0 ? 0 : past_reported;
    } else {
      const auto count = static_cast<uint64_t>(**n);
      total = each != 0 && count > past_reported / each ? past_reported : each * count;
    }
  } else {
    // A piece of the string: what a constant position or length takes
    // away (nothing more once one is NULL).
    total = longest(types[0]);
    const auto at_most = [&](int64_t n) { total = n <= 0 ? 0 : std::min(total, static_cast<uint64_t>(n)); };
    [&]() {
      if (left_right) {
        if (const auto n = constant(1); n && *n) at_most(**n);
        return;
      }
      if (const auto start = constant(1)) {
        if (!*start) return;
        const int64_t s = **start;
        const uint64_t from_end = 0 - static_cast<uint64_t>(s);
        if (s < 0) {
          total = from_end > total ? 0 : from_end;
        } else {
          total -= std::min(static_cast<uint64_t>(s) - 1, total);
        }
      }
      if (e.args.size() == 3)
        if (const auto n = constant(2); n && *n) at_most(**n);
    }();
  }
  // In the aggregated collation, its own character set's bytes.
  const uint64_t per_character = binary ? 1 : widest_character(m.derivation.first);
  const uint64_t bytes = std::min(total, past_reported) * per_character;
  ResultType& t = m.type;
  t.collation = binary ? binary_collation : m.derivation.first;
  t.decimals = protocol::not_fixed_decimals;
  t.flags = static_cast<uint16_t>(binary || is_bin_collation(m.derivation.first) ? c::binary : 0);
  if (unbounded) {
    t.field_type = f::long_blob;
    t.length = static_cast<uint32_t>(reported_packet);
  } else if (bytes > max_varchar_bytes) {
    // A BLOB, whose length is its bytes, at most max_allowed_packet's worth
    // of characters (observed: reported as max_allowed_packet under
    // utf8mb4 results, a quarter of it under NULL or binary results).
    t.field_type = bytes > max_medium_blob_bytes ? f::long_blob : f::medium_blob;
    t.length = static_cast<uint32_t>(std::min(bytes, reported_packet / per_character));
  } else {
    t.field_type = f::var_string;
    t.length = static_cast<uint32_t>(bytes);
  }
  // UPPER and LOWER of a LONG_BLOB keep its length, uncapped (observed:
  // UPPER of information_schema's DATA_TYPE is LONG_BLOB, 201326580 under
  // utf8mb4, as DATA_TYPE is; of a TEXT, the cap above holds).
  if (is_case(name) && types[0].field_type == f::long_blob && !binary) t.length = types[0].length;
  return m;
}

Value Evaluator::hex_value(const Expr& x) {
  const auto t = type(x);
  const auto v = value(x);
  if (is_null(v)) return {};
  static constexpr std::string_view digits = "0123456789ABCDEF";
  if (std::holds_alternative<std::string>(v)) {
    const auto held = to_text(v, t).value_or("");
    const auto bytes = is_string_type(t) ? own_bytes(charset_of(x, t), held) : held;
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const char ch : bytes) {
      out.push_back(digits[static_cast<uint8_t>(ch) >> 4]);
      out.push_back(digits[static_cast<uint8_t>(ch) & 0xf]);
    }
    return out;
  }
  // A number's 64 bits, a DECIMAL or DOUBLE rounded and held to a BIGINT's
  // range, with a warning that a constant DOUBLE does not give (observed).
  constexpr int64_t most = std::numeric_limits<int64_t>::max(), least = std::numeric_limits<int64_t>::min();
  uint64_t bits = 0;
  bool outside = false;
  if (const auto* i = std::get_if<int64_t>(&v)) {
    bits = static_cast<uint64_t>(*i);
  } else if (const auto* u = std::get_if<uint64_t>(&v)) {
    bits = *u;
  } else if (const auto* d = std::get_if<Decimal>(&v)) {
    const auto whole = d->rounded(0).to_int();
    outside = !whole;
    bits = static_cast<uint64_t>(whole ? *whole : d->negative() ? least : most);
  } else if (const auto* r = std::get_if<double>(&v)) {
    const double whole = std::nearbyint(*r);
    const bool below = !(whole > -9223372036854775808.0), above = !(whole < 9223372036854775808.0);
    outside = (below || above) && !is_constant(x);
    bits = static_cast<uint64_t>(below ? least : above ? most : static_cast<int64_t>(whole));
  }
  if (outside)
    _warnings.push_back(
        {"Warning", er_truncated_wrong_value,
         std::string("Truncated incorrect ") + (std::holds_alternative<Decimal>(v) ? "DECIMAL" : "INTEGER") + " value: '" + to_text(v, t).value_or("") + "'"});
  std::string out;
  do out.insert(out.begin(), digits[bits & 0xf]);
  while (bits >>= 4);
  return out;
}

Value Evaluator::past_packet(const std::string& name) {
  std::string lower;
  for (const char ch : name) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  _warnings.push_back(
      {"Warning", 1301, "Result of " + lower + "() was larger than max_allowed_packet (" + std::to_string(_settings.max_allowed_packet) + ") - truncated"});
  return {};
}

Value Evaluator::string_function_value(const Expr& e) {
  const auto& name = e.value;
  // An argument's text, or nothing for NULL.
  const auto text = [&](const Expr& a) -> std::optional<std::string> { return text_of(a); };
  // The same as another collation's character set holds it, or 3854.
  const auto text_under = [&](const Expr& a, uint16_t collation) -> std::optional<std::string> {
    const auto t = type(a);
    // A number's text is ASCII, the same in every set.
    return is_number_type(t) ? text_of(a) : to_text(under(given(a), a, t, collation), t);
  };
  if (is_length(name)) {
    const auto t = type(*e.args[0]);
    const auto s = text(*e.args[0]);
    if (!s) return {};
    // A string's bytes are its own character set's; a binary string's
    // characters are its bytes.
    if (name == "LENGTH" || name == "OCTET_LENGTH")
      return static_cast<int64_t>(is_string_type(t) ? own_bytes(charset_of(*e.args[0], t), *s).size() : s->size());
    if (is_string_type(t) && t.collation == binary_collation) return static_cast<int64_t>(s->size());
    return static_cast<int64_t>(characters(*s));
  }
  if (name == "HEX") return hex_value(*e.args[0]);
  // Told from the argument's type: it is never evaluated (observed).
  if (name == "COERCIBILITY") return static_cast<int64_t>(held_derivation(*e.args[0]).second);
  if (is_collation_name(name)) {
    const auto id = held_derivation(*e.args[0]).first;
    const auto* info = find_collation(id);
    if (!info) throw SqlError(er_not_supported_yet, "42000", "This version of Kvasir doesn't yet support 'naming this collation'");
    return std::string(name == "CHARSET" ? info->charset : info->name);
  }
  if (is_substring(name) || is_left_right(name)) {
    const bool bytes = string_function(e)->type.collation == binary_collation;
    const auto s = text(*e.args[0]);
    if (!s) return {};
    const auto n = integer_argument(*e.args[1]);
    if (!n) return {};
    std::optional<int64_t> length;
    if (e.args.size() == 3) {
      length = integer_argument(*e.args[2]);
      if (!length) return {};
    }
    // Where each character starts, and the end.
    std::vector<size_t> starts;
    for (size_t i = 0; i < s->size(); ++i)
      if (bytes || (static_cast<uint8_t>((*s)[i]) & 0xc0) != 0x80) starts.push_back(i);
    const auto count = static_cast<int64_t>(starts.size());
    starts.push_back(s->size());
    int64_t begin = 0, end = count;
    if (name == "LEFT") {
      end = *n <= 0 ? 0 : std::min(*n, count);
    } else if (name == "RIGHT") {
      begin = *n <= 0 ? count : count - std::min(*n, count);
    } else {
      // From 1, or from the end when negative; 0 or past either end is
      // nothing.
      if (*n == 0 || *n > count || *n < -count) return std::string();
      begin = *n > 0 ? *n - 1 : count + *n;
      if (length) end = *length <= 0 ? begin : *length >= count - begin ? count : begin + *length;
    }
    const auto from = starts[static_cast<size_t>(begin)];
    return s->substr(from, starts[static_cast<size_t>(end)] - from);
  }
  // A further argument, as the first one's character set holds it.
  const auto beside_first = [&](const Expr& a) { return text_under(a, text_derivation(*e.args[0]).first); };
  // Whether the result counts bytes rather than characters.
  const auto in_bytes = [&]() { return string_function(e)->type.collation == binary_collation; };
  // What max_allowed_packet counts: a string's bytes in the result's own set,
  // where a character of latin1 or ascii is one.
  const uint64_t limit = _settings.max_allowed_packet;
  const auto own_size = [](uint16_t collation, const std::string& s) -> uint64_t {
    return collation != binary_collation && widest_character(collation) == 1 ? characters(s) : s.size();
  };
  if (is_trim(name)) {
    // Whole runs of `remstr` (a space by default), matched byte for byte.
    const auto s = text(*e.args[0]);
    if (!s) return {};
    std::string remove = " ";
    if (e.args.size() == 2) {
      const auto r = beside_first(*e.args[1]);
      if (!r) return {};
      remove = *r;
    }
    if (remove.empty()) return *s;
    const bool leading = name != "RTRIM" && e.scope != "TRAILING", trailing = name != "LTRIM" && e.scope != "LEADING";
    size_t begin = 0, end = s->size();
    if (leading)
      while (end - begin >= remove.size() && s->compare(begin, remove.size(), remove) == 0) begin += remove.size();
    if (trailing)
      while (end - begin >= remove.size() && s->compare(end - remove.size(), remove.size(), remove) == 0) end -= remove.size();
    return s->substr(begin, end - begin);
  }
  if (name == "REPLACE") {
    const auto s = text(*e.args[0]);
    if (!s) return {};
    const auto from = beside_first(*e.args[1]);
    if (!from) return {};
    const auto to = beside_first(*e.args[2]);
    if (!to) return {};
    if (from->empty()) return *s;
    // Only a replacement that lengthens is checked (observed: a string already
    // past the limit is kept by one that does not).
    const auto collation = string_function(e)->derivation.first;
    const uint64_t added = own_size(collation, *to), removed = own_size(collation, *from);
    uint64_t size = added > removed ? own_size(collation, *s) : 0;
    std::string out;
    size_t at = 0;
    for (size_t found = s->find(*from); found != std::string::npos; found = s->find(*from, at)) {
      if (added > removed && (size += added - removed) > limit) return past_packet(name);
      out.append(*s, at, found - at);
      out += *to;
      at = found + from->size();
    }
    out.append(*s, at, std::string::npos);
    return out;
  }
  if (is_case(name)) {
    // By the argument's collation's mapping (casing.h); a binary string is
    // left as it is.
    const auto s = text(*e.args[0]);
    if (!s) return {};
    const auto casing = casing_of(string_function(e)->derivation.first);
    return name == "UPPER" || name == "UCASE" ? upper(*s, casing) : lower(*s, casing);
  }
  if (name == "REVERSE") {
    const auto s = text(*e.args[0]);
    if (!s) return {};
    const auto starts = character_starts(*s, in_bytes());
    std::string out;
    for (size_t i = starts.size() - 1; i > 0; --i) out.append(*s, starts[i - 1], starts[i] - starts[i - 1]);
    return out;
  }
  if (is_locate(name)) {
    // LOCATE(substr, str[, pos]), POSITION(substr IN str), INSTR(str, substr).
    const Expr& needle_expr = name == "INSTR" ? *e.args[1] : *e.args[0];
    const Expr& haystack_expr = name == "INSTR" ? *e.args[0] : *e.args[1];
    const auto searched = text_derivation(haystack_expr).first;
    auto needle = text_under(needle_expr, searched);
    auto haystack = text(haystack_expr);
    int64_t from = 1;
    if (e.args.size() == 3) {
      const auto n = integer_argument(*e.args[2]);
      if (!n) return {};
      from = *n;
    }
    if (!needle || !haystack) return {};
    if (from < 1) return int64_t{0};
    // Compared under the two strings' collation; byte for byte when either
    // is binary, or when their collations do not agree (observed: no
    // error).
    uint16_t collation = binary_collation;
    try {
      collation = aggregate_texts({&needle_expr, &haystack_expr}, "locate", false).first;
    } catch (const SqlError&) {
    }
    const Collation* compare = collation_by_id(collation);
    if (!compare) throw SqlError(er_not_supported_yet, "42000", "This version of Kvasir doesn't yet support 'comparing strings under this collation'");
    const bool bytes = collation == binary_collation;
    if (bytes) {
      const auto* info = find_collation(searched);
      const std::string charset = info ? info->charset : "binary";
      needle = own_bytes(charset, *needle);
      haystack = own_bytes(charset, *haystack);
    }
    const auto hay = character_starts(*haystack, bytes);
    const auto count = static_cast<int64_t>(hay.size()) - 1;
    if (needle->empty()) return from <= count + 1 ? from : int64_t{0};
    // From each character, a window of the needle's length in bytes, equal in
    // weights and not padded (observed): 'A' is not found in 'bá', and 'ß' is
    // in 'ass' where it expands. The bytes are the searched string's set's: in
    // latin1 and ascii a character is one, so 'e' is found in 'bé'.
    const bool single_byte = !bytes && widest_character(searched) == 1;
    const size_t width = single_byte ? character_starts(*needle, false).size() - 1 : needle->size();
    const auto wanted = compare->sort_key(*needle);
    for (int64_t i = from - 1; i < count; ++i) {
      const size_t begin = hay[static_cast<size_t>(i)];
      if (single_byte && static_cast<size_t>(i) + width >= hay.size()) break;
      const size_t limit = single_byte ? hay[static_cast<size_t>(i) + width] : begin + width;
      if (limit > haystack->size()) break;
      const size_t end = *std::prev(std::upper_bound(hay.begin(), hay.end(), limit));
      if (end != limit && !compare->overlooks_cut_character()) continue;
      if (compare->sort_key(std::string_view(*haystack).substr(begin, end - begin)) == wanted) return i + 1;
    }
    return int64_t{0};
  }
  if (name == "STRCMP") {
    const auto collation = aggregate_texts({e.args[0].get(), e.args[1].get()}, "strcmp", false).first;
    const auto a = text_under(*e.args[0], collation);
    if (!a) return {};
    const auto b = text_under(*e.args[1], collation);
    if (!b) return {};
    const int order = collation_by_id(collation)->compare(*a, *b);
    return int64_t{order < 0 ? -1 : order > 0 ? 1 : 0};
  }
  if (name == "LPAD" || name == "RPAD") {
    const auto s = text(*e.args[0]);
    if (!s) return {};
    const auto n = integer_argument(*e.args[1]);
    if (!n) return {};
    const auto pad = beside_first(*e.args[2]);
    if (!pad || *n < 0) return {};
    const bool bytes = in_bytes();
    const auto starts = character_starts(*s, bytes);
    const auto count = static_cast<int64_t>(starts.size()) - 1;
    if (*n <= count) return s->substr(0, starts[static_cast<size_t>(*n)]);
    // The string's bytes and, for each character to pad, the set's widest,
    // before an empty pad is looked at (observed).
    const auto collation = string_function(e)->derivation.first;
    const uint64_t widest = bytes ? 1 : widest_character(collation), size = own_size(collation, *s);
    if (size > limit || static_cast<uint64_t>(*n - count) > (limit - size) / widest) return past_packet(name);
    if (pad->empty()) return std::string();
    const auto pad_starts = character_starts(*pad, bytes);
    const auto pad_count = pad_starts.size() - 1;
    std::string fill;
    for (int64_t i = 0; i < *n - count; ++i) {
      const auto k = static_cast<size_t>(i) % pad_count;
      fill.append(*pad, pad_starts[k], pad_starts[k + 1] - pad_starts[k]);
    }
    return name == "LPAD" ? fill + *s : *s + fill;
  }
  if (name == "REPEAT") {
    const auto s = text(*e.args[0]);
    if (!s) return {};
    const auto n = integer_argument(*e.args[1]);
    if (!n) return {};
    if (*n <= 0 || s->empty()) return std::string();
    // Once is the string itself, never refused (observed).
    if (*n > 1 && static_cast<uint64_t>(*n) > limit / own_size(string_function(e)->derivation.first, *s)) return past_packet(name);
    std::string out;
    out.reserve(s->size() * static_cast<size_t>(*n));
    for (int64_t i = 0; i < *n; ++i) out += *s;
    return out;
  }
  // Checked as each argument is added: a NULL after the overflow is too late
  // to hide it (observed).
  std::string out;
  uint64_t size = 0;
  const auto joined = string_function(e)->derivation.first;
  const auto add = [&](const std::string& s) {
    size += own_size(joined, s);
    if (size > limit) return false;
    out += s;
    return true;
  };
  if (name == "CONCAT") {
    for (const auto& a : e.args) {
      const auto s = text_under(*a, joined);
      if (!s) return {};
      if (!add(*s)) return past_packet(name);
    }
    return out;
  }
  // CONCAT_WS: NULL for a NULL separator; NULL arguments are skipped.
  const auto separator = text_under(*e.args[0], joined);
  if (!separator) return {};
  bool first = true;
  for (size_t i = 1; i < e.args.size(); ++i) {
    const auto s = text_under(*e.args[i], joined);
    if (!s) continue;
    if ((!first && !add(*separator)) || !add(*s)) return past_packet(name);
    first = false;
  }
  return out;
}

namespace {

// A YEAR among them (observed).
bool is_integer_field(const ResultType& t) {
  return !t.number_string && is_number_type(t) && t.field_type != f::newdecimal && t.field_type != f::double_ && t.field_type != f::float_;
}

// A DECIMAL rounded (half away from zero) or truncated to a multiple of
// 10^k, k > 0; nothing past the digits arithmetic carries.
std::optional<Decimal> to_tens(const Decimal& x, int64_t k, bool round) {
  std::string digits = x.truncated(0).to_string();
  const bool negative = !digits.empty() && digits[0] == '-';
  if (negative) digits.erase(0, 1);
  if (k > static_cast<int64_t>(digits.size())) return Decimal::from_int(0);
  const auto keep_length = digits.size() - static_cast<size_t>(k);
  std::string keep = digits.substr(0, keep_length);
  if (round && digits[keep_length] >= '5') {
    // Add one to the kept digits.
    size_t i = keep.size();
    while (i > 0 && keep[i - 1] == '9') keep[--i] = '0';
    if (i == 0) {
      keep.insert(keep.begin(), '1');
    } else {
      ++keep[i - 1];
    }
  }
  if (keep.empty()) return Decimal::from_int(0);
  return Decimal::parse((negative ? "-" : "") + keep + std::string(static_cast<size_t>(k), '0'));
}

// No negative zero.
Decimal unsigned_zero(const Decimal& d) { return d.is_zero() && d.negative() ? d.negated() : d; }

}  // namespace

std::optional<ResultType> Evaluator::number_function(const Expr& e) const {
  if (e.kind != sql::ExprKind::call) return std::nullopt;
  const auto& name = e.value;
  size_t least = 1, most = 1;
  if (name == "ROUND") {
    most = 2;
  } else if (name == "TRUNCATE") {
    least = most = 2;
  } else if (name != "ABS" && name != "SIGN" && name != "FLOOR" && name != "CEILING" && name != "CEIL") {
    return std::nullopt;
  }
  if (e.args.size() < least || e.args.size() > most) wrong_count(name);
  const auto a = type(*e.args[0]);
  const bool not_null = std::all_of(e.args.begin(), e.args.end(), [&](const sql::ExprPtr& x) { return !type(*x).nullable(); });
  const bool integer = is_integer_field(a), decimal = a.field_type == f::newdecimal;
  // A BIGINT of 20 digits, whether signed or not (observed).
  const auto bigint = [&](bool is_unsigned) {
    auto t = integer_type(20, is_unsigned, not_null);
    t.length = 21;
    return t;
  };
  if (name == "SIGN") return integer_type(20, false, not_null);
  if (name == "ABS") {
    if (integer) {
      auto t = integer_type(a.precision, a.is_unsigned(), not_null);
      t.length = expression_length(a);
      return t;
    }
    if (decimal) return decimal_type(a.precision, a.decimals, not_null);
    // NULL and a hex literal: a DOUBLE of 17, no decimals, but none fixed of a
    // derived table's NULL (observed).
    if (a.field_type == f::null || a.number_string) {
      auto t = double_type_of(double_whole, real_decimals(a), not_null);
      if (a.number_string) t.flags = static_cast<uint16_t>(t.flags | c::unsigned_);
      return t;
    }
    return double_type_of(double_whole, real_decimals(a), not_null);
  }
  if (name == "FLOOR" || name == "CEILING" || name == "CEIL") {
    if (integer) return bigint(a.is_unsigned());
    if (decimal) {
      // A BIGINT while 18 digits hold the result (one more for a carry).
      const int digits = a.precision - a.decimals + 1;
      if (digits <= 18) return bigint(false);
      return decimal_type(std::min(digits, static_cast<int>(decimal_max_precision)), 0, not_null);
    }
    return double_type(23, not_null);
  }
  // ROUND and TRUNCATE.
  if (integer) return bigint(a.is_unsigned());
  if (!decimal) return double_type(23, not_null);
  const auto places = e.args.size() == 2 ? constant_integer(*e.args[1]) : std::optional<std::optional<int64_t>>(int64_t{0});
  // Decimals that are not a constant: the argument's own scale.
  if (!places) return decimal_type(a.precision, a.decimals, not_null);
  const int scale = *places ? static_cast<int>(std::clamp<int64_t>(**places, 0, std::min<int>(a.decimals, decimal_max_scale))) : 0;
  // ROUND keeps a digit for its carry, when it drops any or rounds to a whole
  // number (observed: ROUND(d) of a DECIMAL(5,0) has six).
  const bool drops = !*places || **places <= 0 || scale < a.decimals;
  // A literal counts every digit it carries, any other argument no more than
  // a DECIMAL has; the carry's digit comes on top of either (observed).
  const int whole = counted_precision(*e.args[0], a) - a.decimals + (name == "ROUND" && drops ? 1 : 0);
  return decimal_type(whole + scale, scale, not_null);
}

Value Evaluator::number_function_value(const Expr& e) {
  const auto t = *number_function(e);
  const auto& name = e.value;
  const auto at = type(*e.args[0]);
  const auto v = value(*e.args[0]);
  if (is_null(v)) return {};
  const auto* signed_ = std::get_if<int64_t>(&v);
  const auto* unsigned_ = std::get_if<uint64_t>(&v);
  const auto* exact = std::get_if<Decimal>(&v);
  const bool integer = is_integer_field(at);
  if (name == "SIGN") {
    if (signed_) return int64_t{*signed_ > 0 ? 1 : *signed_ < 0 ? -1 : 0};
    if (unsigned_) return int64_t{*unsigned_ > 0 ? 1 : 0};
    if (exact) return int64_t{exact->is_zero() ? 0 : exact->negative() ? -1 : 1};
    const double r = real(v, at);
    return int64_t{r > 0 ? 1 : r < 0 ? -1 : 0};
  }
  if (name == "ABS") {
    if (t.field_type == f::double_) return std::fabs(real(v, at));
    if (exact) return exact->negative() ? exact->negated() : *exact;
    if (signed_) {
      if (*signed_ == std::numeric_limits<int64_t>::min())
        throw SqlError(er_data_out_of_range, "22003", "BIGINT value is out of range in '" + mysql_text(e, _settings.columns, _settings.result_collation) + "'");
      return *signed_ < 0 ? -*signed_ : *signed_;
    }
    return v;
  }
  if (name == "FLOOR" || name == "CEILING" || name == "CEIL") {
    const bool floor = name == "FLOOR";
    if (t.field_type == f::double_) return floor ? std::floor(real(v, at)) : std::ceil(real(v, at));
    if (!exact) return v;
    auto whole = exact->truncated(0);
    if (!(whole == *exact)) {
      if (floor && exact->negative()) whole = whole - Decimal::from_int(1);
      if (!floor && !exact->negative()) whole = whole + Decimal::from_int(1);
    }
    whole = unsigned_zero(whole);
    if (t.field_type == f::newdecimal) return whole;
    return whole.to_int().value_or(0);
  }
  // ROUND and TRUNCATE.
  const bool round = name == "ROUND";
  int64_t places = 0;
  if (e.args.size() == 2) {
    const auto p = integer_argument(*e.args[1]);
    if (!p) return {};
    places = *p;
  }
  if (t.field_type == f::double_) {
    const double x = real(v, at);
    // Half to even, as MySQL's doubles round.
    const auto apply = [&](double y) { return round ? std::nearbyint(y) : std::trunc(y); };
    if (places > 308 || places < -308) return places > 0 ? x : 0.0;
    const double scale = std::pow(10.0, static_cast<double>(places < 0 ? -places : places));
    const double r = places >= 0 ? apply(x * scale) / scale : apply(x / scale) * scale;
    return std::isfinite(r) ? r : x;
  }
  if (integer) {
    if (places >= 0) return v;
    // To a multiple of 10^-places, half away from zero.
    if (places <= -20) return signed_ ? Value(int64_t{0}) : Value(uint64_t{0});
    uint64_t p = 1;
    for (int64_t i = 0; i < -places; ++i) p *= 10;
    // TRUNCATE moves toward zero and never overflows. MySQL divides a signed
    // value by 10^19 taken as signed, so TRUNCATE(b, -19) wraps as here.
    if (!round) {
      if (unsigned_) return *unsigned_ / p * p;
      const auto ip = static_cast<int64_t>(p);
      return *signed_ / ip * ip;
    }
    const bool negative = signed_ && *signed_ < 0;
    const uint64_t magnitude = unsigned_ ? *unsigned_ : negative ? uint64_t{0} - static_cast<uint64_t>(*signed_) : static_cast<uint64_t>(*signed_);
    uint64_t q = magnitude / p;
    if (magnitude % p >= p / 2) ++q;
    const uint64_t largest = unsigned_ ? std::numeric_limits<uint64_t>::max() : static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    if (q > largest / p)
      throw SqlError(er_data_out_of_range, "22003",
                     std::string(unsigned_ ? "BIGINT UNSIGNED" : "BIGINT") + " value is out of range in '" +
                         mysql_text(e, _settings.columns, _settings.result_collation) + "'");
    if (unsigned_) return q * p;
    const auto rounded = static_cast<int64_t>(q * p);
    return negative ? -rounded : rounded;
  }
  const Decimal x = exact ? *exact : Decimal::from_int(0);
  if (places < 0) {
    // NULL past them, and no error (observed).
    const auto tens = to_tens(x, -places, round);
    return tens ? unsigned_zero(*tens) : Value{};
  }
  const int scale = static_cast<int>(std::min<int64_t>(places, decimal_max_scale));
  return unsigned_zero(round ? x.rounded(scale) : x.truncated(scale));
}

}  // namespace kvasir::exec
