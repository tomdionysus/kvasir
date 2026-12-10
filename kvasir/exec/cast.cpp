//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// CAST and CONVERT, typed and evaluated as MySQL 8.4.13 does (the manual's
// "Cast Functions and Operators", as observed).

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>

#include "kvasir/exec/charset.h"
#include "kvasir/exec/expression.h"
#include "kvasir/exec/literal.h"
#include "kvasir/exec/temporal.h"
#include "kvasir/exec/variables.h"
#include "kvasir/protocol/types.h"
#include "kvasir/sql/keywords.h"

namespace kvasir::exec {

namespace {

namespace f = protocol::field_type;
namespace c = protocol::column_flag;
using sql::Expr;
using sql::ExprKind;

constexpr uint16_t binary_collation = protocol::collation::binary;
// utf8mb4's default collation, utf8mb4_0900_ai_ci.
constexpr uint16_t utf8mb4_collation = 255;
constexpr uint8_t any_decimals = protocol::not_fixed_decimals;
// DECIMAL's limits, and its type's when CAST names no precision.
constexpr uint64_t max_precision = 65;
constexpr uint64_t max_scale = 30;
constexpr uint64_t default_precision = 10;

[[noreturn]] void not_yet(const std::string& what) {
  throw SqlError(er_not_supported_yet, "42000", "This version of Kvasir doesn't yet support '" + what + "'");
}

// The length or scale written at args[i], or nothing.
std::optional<uint64_t> written(const Expr& e, size_t i) {
  if (e.args.size() <= i) return std::nullopt;
  uint64_t v = 0;
  const auto& text = e.args[i]->value;
  for (const char ch : text) {
    if (v > (std::numeric_limits<uint64_t>::max() - 9) / 10) return std::numeric_limits<uint64_t>::max();
    v = v * 10 + static_cast<uint64_t>(ch - '0');
  }
  return v;
}

bool continuation(char ch) { return (static_cast<uint8_t>(ch) & 0xC0) == 0x80; }

uint64_t utf8_characters(const std::string& s) {
  uint64_t n = 0;
  for (const char ch : s) n += continuation(ch) ? 0 : 1;
  return n;
}

// The bytes the first `n` characters of UTF-8 text take.
size_t utf8_prefix(const std::string& s, uint64_t n) {
  size_t at = 0;
  for (uint64_t k = 0; k < n && at < s.size(); ++k) {
    ++at;
    while (at < s.size() && continuation(s[at])) ++at;
  }
  return at;
}

// A string's leading number as CAST reads it: blanks, a sign, digits and
// (for a DECIMAL) a fraction; `rest` whether anything but blanks follows.
struct Leading {
  bool negative = false;
  std::string digits;
  std::string fraction;
  int exponent = 0;
  bool rest = false;

  // As a DECIMAL literal writes it: the exponent applied.
  std::string decimal() const {
    const auto all = digits + fraction;
    const auto point = static_cast<long>(digits.size()) + exponent;
    std::string out;
    if (all.empty()) {
      out = "0";
    } else if (point <= 0) {
      out = "0." + std::string(static_cast<size_t>(-point), '0') + all;
    } else if (static_cast<size_t>(point) >= all.size()) {
      out = all + std::string(static_cast<size_t>(point) - all.size(), '0');
    } else {
      out = all.substr(0, static_cast<size_t>(point)) + "." + all.substr(static_cast<size_t>(point));
    }
    return (negative ? "-" : "") + out;
  }
};

// A number's text read as far as it goes; with `fraction`, a point, digits
// and an exponent too (observed: '1.5e2' as DECIMAL is 150).
Leading leading(const std::string& s, bool fraction) {
  Leading out;
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n')) ++i;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) out.negative = s[i++] == '-';
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) out.digits.push_back(s[i++]);
  if (fraction && i < s.size() && s[i] == '.') {
    ++i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) out.fraction.push_back(s[i++]);
  }
  const bool any = !out.digits.empty() || !out.fraction.empty();
  if (fraction && any && i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    size_t k = i + 1;
    const bool minus = k < s.size() && s[k] == '-';
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
    if (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) {
      int e = 0;
      // Past 100 digits either way the value is out of any DECIMAL's range.
      while (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) e = std::min(e * 10 + (s[k++] - '0'), 200);
      out.exponent = minus ? -e : e;
      i = k;
    }
  }
  while (i < s.size() && s[i] == ' ') ++i;
  out.rest = i != s.size() || !any;
  return out;
}

temporal::Kind kind_of(const ResultType& t) {
  if (t.field_type == f::date) return temporal::Kind::date;
  if (t.field_type == f::time) return temporal::Kind::time;
  return temporal::Kind::datetime;
}

temporal::Kind kind_named(const std::string& name) {
  if (name == "DATE") return temporal::Kind::date;
  if (name == "TIME") return temporal::Kind::time;
  return temporal::Kind::datetime;
}

// A DATE, TIME or DATETIME result as MySQL reports it: binary, BINARY (no
// NUM), 10 or 19 long and a point and the fraction's digits more; the
// digits it carries into arithmetic (observed: DATE + 0 is 10 long, TIME +
// 0 9, DATETIME + 0 16).
ResultType temporal_type(temporal::Kind kind, int fsp, bool not_null) {
  ResultType t;
  t.collation = binary_collation;
  t.decimals = static_cast<uint8_t>(fsp);
  const uint32_t fraction = fsp > 0 ? static_cast<uint32_t>(fsp) + 1 : 0;
  switch (kind) {
    case temporal::Kind::date:
      t.field_type = f::date;
      t.length = 10;
      t.precision = 8;
      break;
    case temporal::Kind::time:
      t.field_type = f::time;
      t.length = 10 + fraction;
      t.precision = 7 + fsp;
      break;
    case temporal::Kind::datetime:
      t.field_type = f::datetime;
      t.length = 19 + fraction;
      t.precision = 14 + fsp;
      break;
  }
  t.flags = static_cast<uint16_t>(c::binary | (not_null ? c::not_null : 0));
  return t;
}

// The fraction digits a temporal literal writes, at most 6.
int literal_fsp(const std::string& s) {
  const auto point = s.rfind('.');
  if (point == std::string::npos) return 0;
  int n = 0;
  for (size_t i = point + 1; i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])); ++i) ++n;
  return std::min(n, 6);
}

const char* type_word(temporal::Kind kind, bool upper) {
  switch (kind) {
    case temporal::Kind::date:
      return upper ? "DATE" : "date";
    case temporal::Kind::time:
      return upper ? "TIME" : "time";
    case temporal::Kind::datetime:
      return upper ? "DATETIME" : "datetime";
  }
  return "";
}

// A type's view as a number: a temporal type as the integer or DECIMAL its
// value becomes.
ResultType as_number_type(ResultType t) {
  if (!is_temporal_type(t)) return t;
  t.field_type = t.decimals ? f::newdecimal : f::longlong;
  t.flags = static_cast<uint16_t>(t.flags | c::num);
  return t;
}

}  // namespace

std::string number_text(const Value& v) {
  if (const auto* i = std::get_if<int64_t>(&v)) return std::to_string(*i);
  if (const auto* u = std::get_if<uint64_t>(&v)) return std::to_string(*u);
  if (const auto* d = std::get_if<Decimal>(&v)) return d->to_string();
  if (const auto* r = std::get_if<double>(&v)) {
    char buffer[400];
    std::snprintf(buffer, sizeof buffer, "%.6f", *r);
    return buffer;
  }
  uint64_t out = 0;
  if (const auto* s = std::get_if<std::string>(&v))
    for (const char ch : *s) out = (out << 8) | static_cast<uint8_t>(ch);
  return std::to_string(out);
}

temporal::Kind temporal_kind_of(const ResultType& t) { return kind_of(t); }

ResultType temporal_result_type(temporal::Kind kind, int fsp, bool not_null) { return temporal_type(kind, fsp, not_null); }

bool is_temporal_type(const ResultType& t) {
  return t.field_type == f::date || t.field_type == f::time || t.field_type == f::datetime || t.field_type == f::timestamp;
}

Value temporal_number(const Value& v, const ResultType& t) {
  const auto* s = std::get_if<std::string>(&v);
  if (!s || !is_temporal_type(t)) return v;
  const auto kind = kind_of(t);
  const auto n = temporal::number_text(temporal::parse_text(*s, kind), kind, t.decimals);
  if (t.decimals) return *Decimal::parse(n);
  return static_cast<int64_t>(std::stoll(n));
}

std::optional<int> Evaluator::compare_temporal(const Value& x, const ResultType& tx, const Value& y, const ResultType& ty) {
  const bool temporal_x = is_temporal_type(tx), temporal_y = is_temporal_type(ty);
  const auto& sx = std::get<std::string>(temporal_x ? x : y);
  const auto& kx = temporal_x ? tx : ty;
  const auto& other = temporal_x ? y : x;
  const auto& to = temporal_x ? ty : tx;
  const int sign = temporal_x ? 1 : -1;
  const auto order = [](int64_t a, int64_t b) { return a < b ? -1 : a > b ? 1 : 0; };
  const auto kind = kind_of(kx);
  const auto moment = temporal::parse_text(sx, kind);
  if (temporal_x && temporal_y) {
    const auto ky = kind_of(ty);
    if ((kind == temporal::Kind::time) != (ky == temporal::Kind::time)) return std::nullopt;
    const auto my = temporal::parse_text(std::get<std::string>(y), ky);
    return order(temporal::ordinal(moment, kind), temporal::ordinal(my, ky));
  }
  const auto* so = std::get_if<std::string>(&other);
  if (!so || to.number_string || !is_string_type(to)) return std::nullopt;
  // A TIME beside a string compares as strings (observed: TIME '10:00:00' >
  // '9:00:00' is 0).
  if (kind == temporal::Kind::time) {
    const int c = sx.compare(*so);
    return sign * (c < 0 ? -1 : c > 0 ? 1 : 0);
  }
  // A DATE or DATETIME beside a string reads the string as one; one it
  // cannot read is an error (observed: 1292, then 1525).
  const auto read = temporal::read_datetime(*so, 6);
  if (!read.moment) {
    _warnings.push_back({"Warning", er_truncated_wrong_value, std::string("Truncated incorrect ") + type_word(kind, false) + " value: '" + *so + "'"});
    throw SqlError(1525, "HY000", std::string("Incorrect ") + type_word(kind, true) + " value: '" + *so + "'", _warnings);
  }
  return sign * order(temporal::ordinal(moment, kind), temporal::ordinal(*read.moment, temporal::Kind::datetime));
}

std::optional<int> Evaluator::compare_as_numbers(const Value& x, const ResultType& tx, const Value& y, const ResultType& ty, bool quiet_x, bool quiet_y) {
  return compare_values(temporal_number(x, tx), as_number_type(tx), temporal_number(y, ty), as_number_type(ty), std::nullopt, quiet_x, quiet_y);
}

namespace {

// NOW() and its kin: what each gives, whether in UTC, and the name a
// precision past 6 is refused under (observed: 'now', 'curtime').
struct TimeFunction {
  std::string_view name;
  temporal::Kind kind;
  bool utc;
  bool current;  // SYSDATE: the time as it is, not the statement's
  std::string_view refused_as;
};

constexpr TimeFunction time_functions[] = {
    {"NOW", temporal::Kind::datetime, false, false, "now"},          {"CURRENT_TIMESTAMP", temporal::Kind::datetime, false, false, "now"},
    {"LOCALTIME", temporal::Kind::datetime, false, false, "now"},    {"LOCALTIMESTAMP", temporal::Kind::datetime, false, false, "now"},
    {"SYSDATE", temporal::Kind::datetime, false, true, "sysdate"},   {"CURDATE", temporal::Kind::date, false, false, "curdate"},
    {"CURRENT_DATE", temporal::Kind::date, false, false, "curdate"}, {"CURTIME", temporal::Kind::time, false, false, "curtime"},
    {"CURRENT_TIME", temporal::Kind::time, false, false, "curtime"}, {"UTC_DATE", temporal::Kind::date, true, false, "utc_date"},
    {"UTC_TIME", temporal::Kind::time, true, false, "utc_time"},     {"UTC_TIMESTAMP", temporal::Kind::datetime, true, false, "utc_timestamp"},
};

const TimeFunction* time_function_named(const std::string& name) {
  for (const auto& f : time_functions)
    if (f.name == name) return &f;
  return nullptr;
}

}  // namespace

std::optional<ResultType> Evaluator::time_function(const Expr& e) const {
  const auto* f = time_function_named(e.value);
  if (!f) return std::nullopt;
  int fsp = 0;
  if (f->kind != temporal::Kind::date && e.args.size() == 1 && e.args[0]->kind == ExprKind::integer) {
    const auto n = written(e, 0).value_or(0);
    if (n > 6) throw SqlError(1426, "42000", "Too-big precision " + std::to_string(n) + " specified for '" + std::string(f->refused_as) + "'. Maximum is 6.");
    fsp = static_cast<int>(n);
  } else if (!e.args.empty()) {
    throw SqlError(1582, "42000", "Incorrect parameter count in the call to native function '" + e.value + "'");
  }
  auto t = temporal_type(f->kind, fsp, true);
  // A TIME from the clock is 8 long, a literal's 10 (observed).
  if (f->kind == temporal::Kind::time) t.length -= 2;
  return t;
}

Value Evaluator::time_function_value(const Expr& e) {
  const auto t = *time_function(e);
  const auto* f = time_function_named(e.value);
  const int64_t now = f->current && _settings.clock_us ? _settings.clock_us() : _settings.statement_us;
  auto m = temporal::from_unix_us(now + (f->utc ? 0 : static_cast<int64_t>(_settings.zone_seconds) * 1000000));
  // The clock's fraction cut to the digits asked, not rounded (observed:
  // NOW() never runs ahead of the clock).
  uint32_t step = 1;
  for (int i = t.decimals; i < 6; ++i) step *= 10;
  m.micro -= m.micro % step;
  if (f->kind == temporal::Kind::date) m.hour = m.minute = m.second = m.micro = 0;
  if (f->kind == temporal::Kind::time) m.year = m.month = m.day = 0;
  return temporal::text(m, f->kind, t.decimals);
}

ResultType Evaluator::cast_type(const Expr& e) const {
  if (e.value == "TEMPORAL") {
    // A literal must be a value of its type (1525).
    const auto kind = kind_named(e.scope);
    const auto& s = e.args[0]->value;
    const int fsp = literal_fsp(s);
    const auto read = kind == temporal::Kind::time ? temporal::read_time(s, fsp) : temporal::read_datetime(s, fsp);
    if (!read.moment || read.truncated || read.clamped)
      throw SqlError(1525, "HY000", std::string("Incorrect ") + type_word(kind, true) + " value: '" + s + "'");
    return temporal_type(kind, fsp, true);
  }
  const auto from = type(*e.args[0]);
  const bool nn = (from.flags & c::not_null) != 0;
  const auto& to = e.scope;
  if (to == "DATE" || to == "TIME" || to == "DATETIME") {
    const auto fsp = written(e, 1).value_or(0);
    if (fsp > 6) throw SqlError(1426, "42000", "Too-big precision " + std::to_string(fsp) + " specified for 'CAST'. Maximum is 6.");
    return temporal_type(kind_named(to), static_cast<int>(fsp), false);
  }
  if (to == "SIGNED" || to == "UNSIGNED") {
    // 21 long either way; UNSIGNED carries 21 digits into arithmetic,
    // SIGNED 20 (observed: CAST(1 AS UNSIGNED) + 1 is 22 long, CAST('7' AS
    // SIGNED) * 2 too).
    const bool to_unsigned = to == "UNSIGNED";
    auto t = integer_type(to_unsigned ? 21 : 20, to_unsigned, nn);
    t.length = 21;
    return t;
  }
  if (to == "DECIMAL") {
    const auto precision = written(e, 1).value_or(default_precision);
    const auto scale = written(e, 2).value_or(0);
    const auto name = mysql_text(*e.args[0], _settings.columns);
    if (precision > max_precision)
      throw SqlError(1426, "42000", "Too-big precision " + std::to_string(precision) + " specified for '" + name + "'. Maximum is 65.");
    if (scale > max_scale) throw SqlError(1425, "42000", "Too big scale " + std::to_string(scale) + " specified for column '" + name + "'. Maximum is 30.");
    if (scale > precision) throw SqlError(1427, "42000", "For float(M,D), double(M,D) or decimal(M,D), M must be >= D (column '').");
    return decimal_type(static_cast<int>(precision), static_cast<int>(scale), nn);
  }
  if (to == "DOUBLE" || to == "FLOAT") {
    auto t = double_type(23, nn);
    // FLOAT(p) is a DOUBLE past 24 bits of precision; past 53 it is refused,
    // naming the CAST (observed).
    const auto bits = written(e, 1).value_or(0);
    if (bits > 53) throw SqlError(1426, "42000", "Too-big precision " + std::to_string(bits) + " specified for 'CAST'. Maximum is 53.");
    if (to == "FLOAT" && bits <= 24) t.field_type = f::float_;
    return t;
  }
  if (to == "CHAR" || to == "BINARY") {
    const bool binary = to == "BINARY" || sql::same_word(e.charset, "binary");
    // As long as asked, or as the operand's text is: in characters, or as
    // BINARY in its bytes (observed: 'abc' as BINARY is 12 long).
    uint64_t length = 0;
    if (const auto n = written(e, 1)) {
      length = *n;
    } else if (binary && is_string_type(from)) {
      length = from.length;
    } else if (is_string_type(from) && from.collation != binary_collation) {
      length = from.length / widest_character(from.collation);
    } else if (from.field_type == f::double_ || from.field_type == f::float_) {
      // A DOUBLE's text, as a string result counts it (observed: 22).
      length = 22;
    } else {
      length = from.length;
    }
    ResultType t;
    t.field_type = f::var_string;
    t.decimals = any_decimals;
    if (binary) {
      t.collation = binary_collation;
      t.length = static_cast<uint32_t>(std::min<uint64_t>(length, std::numeric_limits<uint32_t>::max()));
      t.flags = c::binary;
      return t;
    }
    t.collation = e.charset.empty() ? _settings.result_collation : named_set(e.charset).id;
    const uint64_t bytes = e.charset.empty() ? _settings.result_max_bytes : widest_character(t.collation);
    t.length = static_cast<uint32_t>(std::min<uint64_t>(length * bytes, std::numeric_limits<uint32_t>::max()));
    if (e.charset.empty() && _settings.result_collation_binary) t.flags = c::binary;
    return t;
  }
  not_yet("CAST AS " + to);
}

Value Evaluator::cast_value(const Expr& e) {
  const auto t = cast_type(e);
  if (e.value == "TEMPORAL") {
    const auto kind = kind_named(e.scope);
    const auto& s = e.args[0]->value;
    auto m = *(kind == temporal::Kind::time ? temporal::read_time(s, t.decimals) : temporal::read_datetime(s, t.decimals)).moment;
    if (kind == temporal::Kind::date) temporal::round(m, kind, 0);
    return temporal::text(m, kind, t.decimals);
  }
  const auto from = type(*e.args[0]);
  const auto v = value(*e.args[0]);
  if (is_null(v)) return v;
  const auto& to = e.scope;
  const auto* text = std::get_if<std::string>(&v);
  const bool string = text && !from.number_string;
  if (to == "DATE" || to == "TIME" || to == "DATETIME") {
    const auto kind = kind_named(to);
    const int fsp = t.decimals;
    const bool time = kind == temporal::Kind::time;
    // What MySQL says of a value it cannot take (observed): NULL with 1292.
    const auto incorrect = [&](const std::string& shown) -> Value {
      _warnings.push_back(
          {"Warning", er_truncated_wrong_value, time ? "Truncated incorrect time value: '" + shown + "'" : "Incorrect datetime value: '" + shown + "'"});
      return {};
    };
    if (is_temporal_type(from)) {
      const auto from_kind = kind_of(from);
      auto m = temporal::parse_text(*text, from_kind);
      // A TIME as a date takes today's date, which waits for the clock.
      if (from_kind == temporal::Kind::time && !time) not_yet("CAST of a TIME AS " + to);
      if (time) m.year = m.month = m.day = 0;
      temporal::round(m, kind, fsp);
      return temporal::text(m, kind, fsp);
    }
    if (string) {
      const auto read = time ? temporal::read_time(*text, fsp) : temporal::read_datetime(*text, kind == temporal::Kind::date ? -1 : fsp);
      if (!read.moment) return incorrect(*text);
      // Truncation first, then each superfluous delimiter (observed).
      if (read.truncated || read.clamped)
        _warnings.push_back(
            {"Warning", er_truncated_wrong_value, std::string("Truncated incorrect ") + (time ? "time" : "datetime") + " value: '" + *text + "'"});
      for (const auto at : read.superfluous)
        _warnings.push_back({"Warning", 4096,
                             "Delimiter '" + std::string(1, (*text)[at]) + "' in position " + std::to_string(at) + " in datetime value '" + *text +
                                 "' at row 1 is superfluous and is deprecated. Please remove."});
      auto m = *read.moment;
      if (kind == temporal::Kind::date) temporal::round(m, kind, 0);
      return temporal::text(m, kind, fsp);
    }
    // A number: its integer part and its fraction's microseconds.
    const auto m = temporal::from_number(number_text(v), kind, fsp);
    if (!m) return incorrect(*to_text(v, from));
    auto out = *m;
    if (kind == temporal::Kind::date) temporal::round(out, kind, 0);
    return temporal::text(out, kind, fsp);
  }
  if (to == "SIGNED" || to == "UNSIGNED") {
    const bool to_unsigned = to == "UNSIGNED";
    // A number rounds half away from zero; a string is read up to what is
    // not a digit (observed: '-2.5' is -2, warning 1292).
    if (string) {
      // Past 64 bits a positive number is 2^64 - 1 and a negative one -2^63,
      // with warning 1292; a positive number then keeps its 64 bits as
      // SIGNED, and a negative one as UNSIGNED warns 1105 (observed:
      // '99999999999999999999' is -1, '-1' is 2^64 - 1).
      const auto n = leading(*text, false);
      uint64_t magnitude = 0;
      bool over = false;
      for (const char ch : n.digits) {
        const auto digit = static_cast<uint64_t>(ch - '0');
        if (magnitude > (std::numeric_limits<uint64_t>::max() - digit) / 10) {
          over = true;
          break;
        }
        magnitude = magnitude * 10 + digit;
      }
      constexpr uint64_t past_signed = static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1;
      if (n.negative && magnitude > past_signed) over = true;
      if (n.rest || over) _warnings.push_back({"Warning", er_truncated_wrong_value, "Truncated incorrect INTEGER value: '" + *text + "'"});
      uint64_t bits = 0;
      if (n.negative) {
        bits = over ? past_signed : 0 - magnitude;
      } else {
        bits = over ? std::numeric_limits<uint64_t>::max() : magnitude;
      }
      if (to_unsigned) {
        if (n.negative && magnitude != 0) _warnings.push_back({"Warning", 1105, "Cast to unsigned converted negative integer to its positive complement"});
        return bits;
      }
      return static_cast<int64_t>(bits);
    }
    // Wrapped, as MySQL keeps the 64 bits (observed: 2^64 - 1 is -1 as
    // SIGNED, -1 is 2^64 - 1 as UNSIGNED).
    const auto bits = [&](const Value& n) -> uint64_t {
      if (const auto* i = std::get_if<int64_t>(&n)) return static_cast<uint64_t>(*i);
      if (const auto* u = std::get_if<uint64_t>(&n)) return *u;
      if (const auto* d = std::get_if<Decimal>(&n)) {
        const auto r = d->rounded(0);
        if (r.negative()) return static_cast<uint64_t>(r.to_int().value_or(std::numeric_limits<int64_t>::min()));
        return compare(r, Decimal::from_uint(std::numeric_limits<uint64_t>::max())) > 0 ? std::numeric_limits<uint64_t>::max() : std::stoull(r.to_string());
      }
      if (const auto* r = std::get_if<double>(&n)) {
        // A DOUBLE is clamped to the type's range (observed: 1e30 as SIGNED
        // is 2^63 - 1).
        const double x = std::round(*r);
        if (x <= -9223372036854775808.0) return static_cast<uint64_t>(std::numeric_limits<int64_t>::min());
        if (x < 0) return static_cast<uint64_t>(static_cast<int64_t>(x));
        if (!to_unsigned && x >= 9223372036854775807.0) return static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
        if (x >= 18446744073709551615.0) return std::numeric_limits<uint64_t>::max();
        return static_cast<uint64_t>(x);
      }
      // A hex or bit literal: its bytes, big-endian.
      uint64_t out = 0;
      for (const char ch : std::get<std::string>(n)) out = (out << 8) | static_cast<uint8_t>(ch);
      return out;
    };
    const auto b = bits(v);
    if (to_unsigned) return b;
    return static_cast<int64_t>(b);
  }
  if (to == "DECIMAL") {
    const auto precision = static_cast<int>(t.precision);
    const int scale = t.decimals;
    std::optional<Decimal> d;
    if (string) {
      const auto n = leading(*text, true);
      if (n.rest) _warnings.push_back({"Warning", er_truncated_wrong_value, "Truncated incorrect DECIMAL value: '" + *text + "'"});
      d = Decimal::parse(n.decimal());
    } else if (const auto* r = std::get_if<double>(&v)) {
      char buffer[400];
      std::snprintf(buffer, sizeof buffer, "%.*f", scale + 1, *r);
      d = Decimal::parse(buffer);
    } else if (const auto* x = std::get_if<Decimal>(&v)) {
      d = *x;
    } else if (const auto* i = std::get_if<int64_t>(&v)) {
      d = Decimal::from_int(*i);
    } else if (const auto* u = std::get_if<uint64_t>(&v)) {
      d = Decimal::from_uint(*u);
    } else {
      uint64_t out = 0;
      for (const char ch : std::get<std::string>(v)) out = (out << 8) | static_cast<uint8_t>(ch);
      d = Decimal::from_uint(out);
    }
    // Past the precision, the largest it holds, warning 1264 naming the
    // CAST as written (observed).
    const std::string nines = std::string(static_cast<size_t>(precision - scale), '9') + (scale ? "." + std::string(static_cast<size_t>(scale), '9') : "");
    const auto largest = *Decimal::parse(nines.empty() ? "0" : nines);
    const auto rounded = d ? d->rounded(scale) : largest;
    const bool negative = d && d->negative();
    const auto magnitude = negative ? rounded.negated() : rounded;
    if (!d || compare(magnitude, largest) > 0) {
      _warnings.push_back({"Warning", 1264, "Out of range value for column '" + e.path.at(0) + "' at row 1"});
      return negative ? largest.negated() : largest;
    }
    return rounded;
  }
  if (to == "DOUBLE" || to == "FLOAT") {
    const double r = real(v, from);
    if (t.field_type == f::float_) return static_cast<double>(static_cast<float>(r));
    return r;
  }
  // CHAR and BINARY: the operand's text, cut to the length asked with
  // warning 1292 (observed: "Truncated incorrect CHAR(2) value: '123'"). As
  // binary, text is its own set's bytes.
  std::string out = text ? *text : *to_text(v, from);
  const std::string held = text ? text_charset(*e.args[0]) : "ascii";
  const auto* info = find_collation(t.collation);
  const std::string wanted = info ? info->charset : "binary";
  if (wanted == "binary") {
    out = own_bytes(held, out);
  } else if (held != wanted && held != "binary") {
    out = exec::converted(held, wanted, out);
  } else if (held == "binary" || held == "ascii") {
    // Bytes are read in the set, those not of it with 1300: ascii keeps them,
    // UTF-8 has no string at all then (observed).
    const auto bytes = own_bytes(held, out);
    const auto at = invalid_at(wanted, bytes);
    if (at != bytes.size())
      _warnings.push_back({"Warning", 1300, "Invalid " + wanted + " character string: '" + invalid_bytes(std::string_view(bytes).substr(at)) + "'"});
    if (at != bytes.size() && wanted != "ascii") return {};
    out = from_charset(wanted, bytes);
  }
  if (const auto n = written(e, 1)) {
    const bool binary = t.collation == binary_collation;
    const size_t keep = binary ? std::min<uint64_t>(*n, out.size()) : utf8_prefix(out, *n);
    if (keep < out.size() || (!binary && utf8_characters(out) > *n)) {
      _warnings.push_back(
          {"Warning", er_truncated_wrong_value,
           "Truncated incorrect " + std::string(binary && to == "BINARY" ? "BINARY" : "CHAR") + "(" + std::to_string(*n) + ") value: '" + out + "'"});
      out.resize(keep);
    }
  }
  return out;
}

}  // namespace kvasir::exec
