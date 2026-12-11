//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//
#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <unordered_map>

#include "kvasir/exec/expression.h"
#include "kvasir/protocol/types.h"

// The type a statement's parameter has once prepared, from where it stands
// (observed on MySQL 8.4.13: TODO/2026-12-11-parameter-types-notes.md). An
// operation that types its operands together gives a parameter the type of the
// first of them whose type is known; one made of parameters alone takes its
// parent's; and each place has a type for when nothing is known.
namespace kvasir::exec {

namespace f = protocol::field_type;
namespace c = protocol::column_flag;
using sql::Expr;
using sql::ExprKind;

ResultType string_parameter(const EvalSettings& e) {
  ResultType t;
  t.field_type = f::var_string;
  t.collation = e.result_collation;
  t.length = 16383 * e.result_max_bytes;
  t.decimals = protocol::not_fixed_decimals;
  t.flags = static_cast<uint16_t>(e.result_collation_binary ? c::binary : 0);
  return t;
}

ResultType longlong_parameter(bool is_unsigned) {
  ResultType t;
  t.field_type = f::longlong;
  t.collation = protocol::collation::binary;
  t.length = 21;
  t.precision = 20;
  t.flags = static_cast<uint16_t>(c::binary | c::num | (is_unsigned ? c::unsigned_ : 0));
  return t;
}

ResultType double_parameter() {
  auto t = double_type(23, false);
  t.flags = c::binary | c::num;
  return t;
}

ResultType decimal_parameter() {
  auto t = decimal_type(65, 30, false);
  t.flags = c::binary | c::num;
  t.own_scale = true;
  return t;
}

void ParameterTyping::settle(size_t number, const Type& type) {
  if (number >= told.size() || told[number]) return;
  told[number] = type.told;
  parameters[number].type = type.run;
}

namespace {

using Type = ParameterTyping::Type;

// A string's bytes at most, whatever its character set.
constexpr uint32_t string_bytes = 65535;
// BIT_AND, BIT_OR and BIT_XOR take a binary string no longer than this.
constexpr uint32_t bit_aggregate_bytes = 511;

// The types a place gives whatever stands beside it.
enum class Place : uint8_t { string, binary, bits, integer, decimal, real, date, datetime, time, year };

Type same(const ResultType& t) { return {t, t}; }

Type binary_string(uint32_t length) {
  ResultType t;
  t.field_type = f::var_string;
  t.collation = protocol::collation::binary;
  t.length = length;
  t.decimals = protocol::not_fixed_decimals;
  t.flags = c::binary;
  return same(t);
}

// A DATE, DATETIME or TIME: told as its text's length in the connection's
// character set, with no flags.
Type temporal_parameter(temporal::Kind kind, const EvalSettings& e) {
  const int fsp = kind == temporal::Kind::date ? 0 : 6;
  Type out = same(temporal_result_type(kind, fsp, false));
  const uint32_t characters = kind == temporal::Kind::date ? 10 : kind == temporal::Kind::time ? 17 : 26;
  out.told.collation = e.result_collation;
  out.told.length = characters * e.result_max_bytes;
  out.told.decimals = static_cast<uint8_t>(fsp);
  out.told.flags = 0;
  return out;
}

// Told as a YEAR, and run as the unsigned integer its values are.
Type year_parameter() {
  auto out = same(longlong_parameter(true));
  out.told.field_type = f::year;
  out.told.length = 4;
  return out;
}

Type at(Place place, const EvalSettings& e) {
  switch (place) {
    case Place::string:
      break;
    case Place::binary:
      return binary_string(string_bytes);
    case Place::bits:
      return binary_string(bit_aggregate_bytes);
    case Place::integer:
      return same(longlong_parameter(false));
    case Place::decimal:
      return same(decimal_parameter());
    case Place::real:
      return same(double_parameter());
    case Place::date:
      return temporal_parameter(temporal::Kind::date, e);
    case Place::datetime:
      return temporal_parameter(temporal::Kind::datetime, e);
    case Place::time:
      return temporal_parameter(temporal::Kind::time, e);
    case Place::year:
      return year_parameter();
  }
  return same(string_parameter(e));
}

bool is_blob(const ResultType& t) {
  return t.field_type == f::tiny_blob || t.field_type == f::blob || t.field_type == f::medium_blob || t.field_type == f::long_blob;
}

// What an operand of type `t` gives the parameters beside it. A string is told
// in the operand's collation, and runs as a literal in the connection's.
Type beside(const ResultType& t, const EvalSettings& e) {
  switch (t.field_type) {
    case f::tiny:
    case f::short_:
    case f::int24:
    case f::long_:
    case f::longlong:
      return same(longlong_parameter(t.is_unsigned()));
    case f::year:
      return year_parameter();
    case f::decimal:
    case f::newdecimal:
      return same(decimal_parameter());
    case f::float_:
    case f::double_:
      return same(double_parameter());
    case f::null:
      return binary_string(string_bytes);
    default:
      break;
  }
  if (is_temporal_type(t)) return temporal_parameter(temporal_kind_of(t), e);
  const bool binary = t.collation == protocol::collation::binary;
  Type out = binary ? binary_string(string_bytes) : same(string_parameter(e));
  if (!binary) {
    const uint32_t widest = widest_character(t.collation);
    out.told.collation = t.collation;
    out.told.length = string_bytes / widest * widest;
    out.told.flags = static_cast<uint16_t>(is_bin_collation(t.collation) ? c::binary : 0);
  }
  if (is_blob(t)) {
    out.told.field_type = f::long_blob;
    out.told.length = UINT32_MAX;
  }
  return out;
}

bool one_of(std::string_view name, std::initializer_list<std::string_view> names) { return std::find(names.begin(), names.end(), name) != names.end(); }

bool is_comparison(const std::string& op) { return one_of(op, {"=", "<=>", "!=", "<", "<=", ">", ">="}); }
bool is_arithmetic(const std::string& op) { return one_of(op, {"+", "-", "*", "/", "%"}); }

// The functions whose arguments' types are their own, argument by argument;
// the last is also any further one's. A name not here takes strings.
const std::vector<Place>* argument_places(const std::string& name) {
  using P = Place;
  static const std::unordered_map<std::string_view, std::vector<Place>> places = {
      {"SIGN", {P::real}},
      {"SQRT", {P::real}},
      {"POW", {P::real}},
      {"POWER", {P::real}},
      {"ROUND", {P::decimal, P::integer}},
      {"TRUNCATE", {P::decimal, P::integer}},
      {"SUM", {P::real}},
      {"AVG", {P::real}},
      {"BIT_AND", {P::bits}},
      {"BIT_OR", {P::bits}},
      {"BIT_XOR", {P::bits}},
      {"STD", {P::decimal}},
      {"STDDEV", {P::decimal}},
      {"STDDEV_POP", {P::decimal}},
      {"STDDEV_SAMP", {P::decimal}},
      {"VARIANCE", {P::decimal}},
      {"VAR_POP", {P::decimal}},
      {"VAR_SAMP", {P::decimal}},
      {"LOCATE", {P::string, P::string, P::integer}},
      {"LPAD", {P::string, P::integer, P::string}},
      {"RPAD", {P::string, P::integer, P::string}},
      {"LEFT", {P::string, P::integer}},
      {"RIGHT", {P::string, P::integer}},
      {"REPEAT", {P::string, P::integer}},
      {"SUBSTRING", {P::string, P::integer}},
      {"SUBSTR", {P::string, P::integer}},
      {"MID", {P::string, P::integer}},
      {"YEAR", {P::datetime}},
      {"MONTH", {P::datetime}},
      {"DAY", {P::datetime}},
      {"DAYOFMONTH", {P::datetime}},
      {"DAYOFWEEK", {P::datetime}},
      {"DAYOFYEAR", {P::datetime}},
      {"WEEKDAY", {P::datetime}},
      {"WEEKOFYEAR", {P::datetime}},
      {"QUARTER", {P::datetime}},
      {"HOUR", {P::datetime}},
      {"MINUTE", {P::datetime}},
      {"SECOND", {P::datetime}},
      {"MICROSECOND", {P::datetime}},
      {"LAST_DAY", {P::datetime}},
      {"TO_DAYS", {P::datetime}},
      {"TO_SECONDS", {P::datetime}},
      {"DATEDIFF", {P::datetime}},
      {"DAYNAME", {P::datetime}},
      {"MONTHNAME", {P::datetime}},
      {"TIME", {P::datetime}},
      {"EXTRACT", {P::datetime}},
      {"TIMESTAMPDIFF", {P::datetime}},
      {"UNIX_TIMESTAMP", {P::datetime}},
      {"TIMESTAMP", {P::datetime, P::time}},
      {"DATE_FORMAT", {P::datetime, P::string}},
      {"TIME_FORMAT", {P::datetime, P::string}},
      {"WEEK", {P::datetime, P::integer}},
      {"YEARWEEK", {P::datetime, P::integer}},
      {"DATE", {P::date}},
      {"TIME_TO_SEC", {P::time}},
      {"ADDTIME", {P::time}},
      {"SUBTIME", {P::time}},
      {"FROM_DAYS", {P::integer}},
      {"MAKEDATE", {P::integer}},
      {"MAKETIME", {P::integer, P::integer, P::decimal}},
      {"SEC_TO_TIME", {P::decimal}},
      {"FROM_UNIXTIME", {P::decimal, P::string}},
  };
  const auto it = places.find(name);
  return it == places.end() ? nullptr : &it->second;
}

// DATE_ADD's and DATE_SUB's unit: a DATE's when it has no time in it, its
// count a number but for a compound one.
Place dated(const std::string& unit) { return one_of(unit, {"DAY", "WEEK", "MONTH", "QUARTER", "YEAR", "YEAR_MONTH"}) ? Place::date : Place::datetime; }
Place counted(const std::string& unit) {
  if (unit == "SECOND") return Place::decimal;
  return unit.find('_') == std::string::npos ? Place::integer : Place::string;
}

Place cast_place(const Expr& e) {
  const auto& to = e.scope;
  if (to == "SIGNED" || to == "UNSIGNED") return Place::integer;
  if (to == "DECIMAL") return Place::decimal;
  if (to == "DOUBLE" || to == "FLOAT") return Place::real;
  if (to == "DATE") return Place::date;
  if (to == "DATETIME" || to == "TIME") return Place::datetime;
  if (to == "YEAR") return Place::year;
  return to == "BINARY" ? Place::binary : Place::string;
}

// The operands an operation types together and gives its parent's type to
// when none is known, and the place's own type; none for any other.
struct Passing {
  std::vector<const Expr*> operands;
  Place otherwise = Place::real;
};

Passing passing(const Expr& e) {
  Passing out;
  const auto all = [&] {
    for (const auto& a : e.args) out.operands.push_back(a.get());
  };
  if ((e.kind == ExprKind::unary && e.value == "-") || (e.kind == ExprKind::binary && is_arithmetic(e.value))) {
    all();
  } else if (e.kind == ExprKind::call) {
    if (one_of(e.value, {"ABS", "FLOOR", "CEILING", "CEIL", "MOD"})) {
      all();
    } else if (one_of(e.value, {"COALESCE", "IFNULL", "NULLIF"})) {
      out.otherwise = Place::string;
      all();
    } else if (e.value == "IF" && e.args.size() == 3) {
      out.otherwise = Place::string;
      out.operands = {e.args[1].get(), e.args[2].get()};
    }
  } else if (e.kind == ExprKind::case_when) {
    out.otherwise = Place::string;
    for (size_t i = 1; i < e.args.size(); i += 2) out.operands.push_back(e.args[i].get());
    if (e.otherwise) out.operands.push_back(e.otherwise.get());
  }
  return out;
}

}  // namespace

// Whether an expression has no type of its own yet: a parameter not settled, a
// user variable never set, or an operation over such alone.
bool Evaluator::open(const Expr& e) const {
  if (e.kind == ExprKind::placeholder) {
    const auto number = std::stoull(e.value);
    return number < _settings.typing->told.size() && !_settings.typing->told[number];
  }
  if (e.kind == ExprKind::user_variable) return _settings.variables && is_null(_settings.variables->user_value(e.value));
  const auto operands = passing(e).operands;
  return !operands.empty() && std::all_of(operands.begin(), operands.end(), [&](const Expr* x) { return open(*x); });
}

void Evaluator::settle(const Expr& e, bool condition) const {
  if (!_settings.typing) return;
  if (!condition) return settle_as(e, nullptr);
  const auto integer = at(Place::integer, _settings);
  settle_as(e, &integer);
}

void Evaluator::settle_into(const Expr& e, const ResultType& column) const {
  if (!_settings.typing) return;
  const auto given = beside(column, _settings);
  settle_as(e, &given);
}

void Evaluator::settle_together(const std::vector<const Expr*>& operands, const Type* parent, const Type& otherwise) const {
  Type given = parent ? *parent : otherwise;
  const auto known = std::find_if(operands.begin(), operands.end(), [&](const Expr* x) { return !open(*x); });
  if (known != operands.end()) given = beside(type(**known), _settings);
  for (const auto* x : operands) settle_as(*x, &given);
}

// Operands compared: a row's with the others' at its place, a subquery's
// columns being such places.
void Evaluator::settle_compared(const std::vector<const Expr*>& operands) const {
  const auto string = at(Place::string, _settings);
  const auto row = std::find_if(operands.begin(), operands.end(), [](const Expr* x) { return x->kind == ExprKind::row; });
  const auto query = std::find_if(operands.begin(), operands.end(), [](const Expr* x) { return x->kind == ExprKind::subquery && x->value != "EXISTS"; });
  if (row == operands.end()) {
    // IN's, ANY's and ALL's queries are typed by their column, not as a value.
    if (query == operands.end()) return settle_together(operands, nullptr, string);
    const auto& columns = subquery_columns(**query);
    const bool other_known = std::any_of(operands.begin(), query, [&](const Expr* x) { return !open(*x); });
    if (other_known || columns.size() != 1) {
      for (const auto* x : operands) settle_as(*x, nullptr);
      return;
    }
    const auto given = beside(columns[0].type, _settings);
    for (const auto* x : operands) settle_as(*x, &given);
    return;
  }
  for (size_t i = 0; i < (*row)->args.size(); ++i) {
    std::vector<const Expr*> places;
    for (const auto* x : operands)
      if (x->kind == ExprKind::row && i < x->args.size()) places.push_back(x->args[i].get());
    if (query != operands.end() && std::all_of(places.begin(), places.end(), [&](const Expr* x) { return open(*x); })) {
      const auto& columns = subquery_columns(**query);
      const auto given = i < columns.size() ? beside(columns[i].type, _settings) : string;
      for (const auto* x : places) settle_as(*x, &given);
    } else {
      settle_compared(places);
    }
  }
}

// An expression's parameters settled, from the top down: `given` is the type
// its parent has for it, if it has none of its own.
void Evaluator::settle_as(const Expr& e, const Type* given) const {
  auto& known = (*_known)[&e];
  if (known.settled) return;
  known.settled = true;
  const auto give = [&](const Expr& x, Place place) {
    const auto t = at(place, _settings);
    settle_as(x, &t);
  };
  if (const auto together = passing(e); !together.operands.empty()) {
    if (e.kind == ExprKind::call && e.value == "IF") give(*e.args[0], Place::integer);
    if (e.kind == ExprKind::case_when) {
      std::vector<const Expr*> whens;
      if (e.operand) whens.push_back(e.operand.get());
      for (size_t i = 0; i + 1 < e.args.size(); i += 2) {
        if (e.operand)
          whens.push_back(e.args[i].get());
        else
          give(*e.args[i], Place::string);
      }
      if (e.operand) settle_compared(whens);
    }
    return settle_together(together.operands, given, at(together.otherwise, _settings));
  }
  std::vector<const Expr*> args;
  for (const auto& a : e.args) args.push_back(a.get());
  switch (e.kind) {
    case ExprKind::placeholder:
      return _settings.typing->settle(std::stoull(e.value), given ? *given : at(Place::string, _settings));
    case ExprKind::unary:
      return give(*args[0], e.value == "NOT" ? Place::integer : Place::binary);
    case ExprKind::binary:
      if (is_comparison(e.value)) return settle_compared(args);
      if (e.value == "DIV") return settle_together(args, nullptr, at(Place::integer, _settings));
      if (one_of(e.value, {"&", "|", "^"})) return settle_together(args, nullptr, at(Place::binary, _settings));
      if (one_of(e.value, {"<<", ">>"})) {
        give(*args[0], Place::binary);
        return give(*args[1], Place::integer);
      }
      for (const auto* x : args) give(*x, Place::integer);
      return;
    case ExprKind::is:
      return give(*args[0], e.value == "NULL" ? Place::string : Place::integer);
    case ExprKind::in:
    case ExprKind::between:
      return settle_compared(args);
    case ExprKind::like: {
      // A string, or binary beside a binary operand other than NULL.
      auto place = Place::string;
      for (size_t i = 0; i < 2 && i < args.size(); ++i) {
        if (open(*args[i])) continue;
        const auto t = type(*args[i]);
        if (is_string_type(t) && t.collation == protocol::collation::binary && args[i]->kind != ExprKind::null) place = Place::binary;
      }
      for (size_t i = 0; i < args.size(); ++i) give(*args[i], i < 2 ? place : Place::string);
      return;
    }
    case ExprKind::collate: {
      give(*args[0], Place::string);
      // Told in the collation the clause names.
      if (args[0]->kind == ExprKind::placeholder) _settings.typing->told[std::stoull(args[0]->value)] = beside(type(e), _settings).told;
      return;
    }
    case ExprKind::subquery:
      // Its own parameters are settled as its columns are asked for.
      subquery_columns(e);
      return;
    case ExprKind::call:
      break;
    default:
      for (const auto* x : args) give(*x, Place::string);
      return;
  }
  if (e.value == "TEMPORAL") return;
  if (e.value == "CAST") {
    give(*args[0], cast_place(e));
    // Told in the character set cast to.
    if (e.scope == "CHAR" && !e.charset.empty() && args[0]->kind == ExprKind::placeholder)
      _settings.typing->told[std::stoull(args[0]->value)] = beside(type(e), _settings).told;
    return;
  }
  if (one_of(e.value, {"STRCMP", "TIMEDIFF"})) return settle_together(args, nullptr, at(Place::string, _settings));
  if (one_of(e.value, {"DATE_ADD", "DATE_SUB"}) && args.size() == 2) {
    give(*args[0], dated(e.scope));
    return give(*args[1], counted(e.scope));
  }
  const auto* places = argument_places(e.value);
  for (size_t i = 0; i < args.size(); ++i) give(*args[i], places ? (*places)[std::min(i, places->size() - 1)] : Place::string);
}

}  // namespace kvasir::exec
