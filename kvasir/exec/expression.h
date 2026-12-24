//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "kvasir/exec/temporal.h"
#include "kvasir/exec/value.h"
#include "kvasir/exec/variables.h"
#include "kvasir/protocol/types.h"
#include "kvasir/sql/ast.h"

// Typing and evaluating expressions with no table under them: literals,
// arithmetic, comparisons, logic and bit operations, with MySQL 8.4's result
// types and its rules for NULL, overflow and division by zero, as observed on
// MySQL 8.4.13.
//
// Strings compare under the collation MySQL derives for the pair (the
// manual's "Collation Coercibility in Expressions", as observed): a literal
// has collation_connection's at coercibility 4, a user variable the one it
// was set with at 2, a system variable or session function
// utf8mb3_general_ci at 3, a COLLATE clause its own at 0. The lower
// coercibility wins; on a tie a binary string wins, then a _bin collation
// beside another (never between two COLLATE clauses), and anything else is
// an illegal mix: error 1267 for two strings, 1270 for three, 1271 for more.
// So is a constant the chosen character set lacks a character of; any other
// operand is converted as its value comes, and refused then (3854). A
// collation Kvasir cannot yet compare under (collation.h) is refused.
//
// LIKE matches under the same collation (Collation::like).
//
// A table's column is read through a ColumnSource and holds its own
// collation at coercibility 2.
//
// An aggregate is read from an AggregateSource; anywhere else it is error
// 1111.
//
// The flow control functions (IFNULL, COALESCE, NULLIF, IF, CASE) type their
// result by aggregating their operands' types as MySQL does (observed).
//
// Not yet: REGEXP, functions other than the aggregates (aggregate.h), the
// flow control functions and the session's, each refused with its MySQL
// error. A placeholder is a prepared statement's bound parameter: its type
// and value are the binding's, and a string one compares as a literal does.
// Known difference: arithmetic on a bare NULL literal is typed DOUBLE with
// length 23 and 31 decimals, where MySQL reports smaller lengths; its value
// is NULL either way.
namespace kvasir::exec {

// Where variables are read from: a session's.
class VariableSource {
 public:
  virtual ~VariableSource() = default;
  // @@[scope.]name. Each throws SqlError for a name or scope not known.
  virtual ResultType system_type(const std::string& scope, const std::string& name) const = 0;
  virtual Value system_value(const std::string& scope, const std::string& name) const = 0;
  // @name: NULL with its type when never set.
  virtual ResultType user_type(const std::string& name) const = 0;
  virtual Value user_value(const std::string& name) const = 0;
  // A function of the session with no arguments (DATABASE(), USER(),
  // CONNECTION_ID(), ...): its type and value, or false for a name it does
  // not have.
  virtual bool session_function(const std::string& name, ResultType& type, Value& value) const = 0;
};

// What choosing a collation asks of a string: the collation it holds and how
// strongly, a constant's text, and whether it can only be ASCII.
struct TextOperand {
  std::pair<uint16_t, int> derivation{0, 0};
  std::optional<std::string> constant;
  bool ascii = false;
  // A bound parameter, whose refusal is an error of its own (3988).
  bool parameter = false;
  // A column held in a table's field, not an expression a merged derived
  // table stands for: a MIN or MAX of one stays as coercible (observed).
  bool field = false;
  // Why none of this could be told: thrown by whatever needs it, as a
  // column's type is wanted far more often than its text.
  std::optional<SqlError> refused = std::nullopt;

  // Itself, or the refusal thrown.
  const TextOperand& told() const {
    if (refused) throw *refused;
    return *this;
  }
};

// Where columns are read from: the row of the table a statement runs over.
class ColumnSource {
 public:
  virtual ~ColumnSource() = default;
  struct Found {
    // As a result column reports it.
    ResultType type;
    // The collation it compares under.
    uint16_t collation = 0;
    // What a derived table's column or a select item's alias stands for, as a
    // string beside others sees it; empty for a table's own column, which is
    // implicit. Read while its statement runs, never kept.
    std::function<TextOperand()> text = nullptr;
  };
  // The column a [[schema.]table.]column path names, or nothing for none.
  virtual std::optional<Found> find_column(const std::vector<std::string>& path) const = 0;
  // Its value in the row at hand.
  virtual Value column_value(const std::vector<std::string>& path) const = 0;
  // The column as an error message names it: by default its path as
  // written, each name backquoted (observed: a HAVING alias is `x`).
  virtual std::string written(const std::vector<std::string>& path) const;
  // VALUES(column) in ON DUPLICATE KEY UPDATE: the column of the row being
  // inserted, and its value; nothing anywhere else.
  virtual std::optional<Found> inserted_column(const std::string&) const { return std::nullopt; }
  virtual Value inserted_value(const std::string&) const { return {}; }
};

// A query's result column: its type, and itself as a string beside others
// sees it.
struct QueryColumn {
  ResultType type;
  TextOperand text;
};

// Where subqueries are run (the session): a query's result columns, and its
// rows as values, the outer query's columns reachable behind its own
// (`outer`, for a correlated subquery; nothing for none). Throws SqlError as
// a statement would.
class QuerySource {
 public:
  virtual ~QuerySource() = default;
  virtual std::vector<QueryColumn> query_columns(const sql::Select& query, const ColumnSource* outer) = 0;
  virtual std::vector<std::vector<Value>> query_rows(const sql::Select& query, const ColumnSource* outer) = 0;
};

class Evaluator;

// Where aggregates are read from: the group at hand's, each call by its
// node in the statement.
class AggregateSource {
 public:
  virtual ~AggregateSource() = default;
  // The call's type and its value over the group, or nothing for a call it
  // did not collect.
  virtual std::optional<ResultType> aggregate_type(const sql::Expr& call) const = 0;
  virtual Value aggregate_value(const sql::Expr& call) const = 0;
  // What reads the rows the calls' arguments are over: an argument's
  // collation is asked of it, which has typed the argument already.
  virtual const Evaluator& row_evaluator() const = 0;
};

// Whether a call's name is an aggregate (the manual's "Aggregate Function
// Descriptions").
bool is_aggregate(const sql::Expr& e);

// A prepared statement's parameter as bound: the type it is read as, and its
// value.
struct Parameter {
  ResultType type;
  Value value;
  // Given as a string, whatever it is read as.
  bool string = false;

  // Given as a string that its numeric type could not take whole: `value` is
  // that text, read as a number where it is used as one.
  bool unread() const noexcept;
};

// A statement's parameters while it is prepared: each takes its type from
// where it stands, once, the first time an expression over it is typed
// (parameter_type.cpp).
struct ParameterTyping {
  // As the client is told it, and as the statement is typed with it.
  struct Type {
    ResultType told;
    ResultType run;
  };
  explicit ParameterTyping(std::vector<Parameter>& of) : parameters(of), told(of.size()) {}
  // Parameter `number` given its type, unless it has one.
  void settle(size_t number, const Type& type);

  std::vector<Parameter>& parameters;
  // Nothing for one not settled.
  std::vector<std::optional<ResultType>> told;
};

struct EvalSettings {
  // Set while a statement is prepared: where its parameters' types go.
  ParameterTyping* typing = nullptr;
  // A prepared statement's bound parameters, by placeholder number; without
  // them a placeholder is not supported.
  const std::vector<Parameter>* parameters = nullptr;
  // Variables; without them a variable is not supported.
  const VariableSource* variables = nullptr;
  // A table's columns; without them a column name is unknown.
  const ColumnSource* columns = nullptr;
  // The group's aggregates; without them an aggregate is error 1111.
  const AggregateSource* aggregates = nullptr;
  // Where subqueries run; without it a subquery is not supported.
  QuerySource* queries = nullptr;
  // An enclosing query's columns, for a correlated subquery: a column the
  // statement's own do not name is looked up there.
  const ColumnSource* outer = nullptr;
  // div_precision_increment.
  int div_precision_increment = 4;
  // max_allowed_packet: a string result past it is NULL with warning 1301.
  uint64_t max_allowed_packet = default_max_allowed_packet;
  // The connection's collation: a string literal's own, and a number's as
  // text. Types are each expression's own; what is reported to the client
  // is `reported()`'s.
  uint16_t result_collation = 255;
  // Its widest character, in bytes.
  uint32_t result_max_bytes = 4;
  // Whether it is a _bin collation, whose string results MySQL flags BINARY
  // (observed).
  bool result_collation_binary = false;
  // The statement's time, microseconds since the Unix epoch in UTC: what
  // NOW() and its kin read, the same for the statement's length.
  int64_t statement_us = 0;
  // The session's time zone, as seconds east of UTC.
  int32_t zone_seconds = 0;
  // The time as it is now, for SYSDATE(); none reads the statement's.
  std::function<int64_t()> clock_us;
};

// A value as the bit operators and BIT_AND, BIT_OR and BIT_XOR take it, a
// negative as its two's complement (observed): a DECIMAL rounded half away
// from zero, a DOUBLE half to even, a string by its integer prefix, a hex or
// bit literal as its bytes, big-endian.
uint64_t bit_operand(const Value& v, const ResultType& from);

struct Leading;

class Evaluator {
 public:
  explicit Evaluator(EvalSettings settings = {});

  // The column an expression's value fills. Throws SqlError for what cannot
  // be typed (not yet supported, unknown columns).
  ResultType type(const sql::Expr& expr) const;
  // While a statement is prepared, the types of an expression's parameters
  // settled, as type() does before anything else; nothing otherwise. A
  // `condition` (WHERE, ON, HAVING) has an integer for a bare one, and is
  // settled so before it is typed.
  void settle(const sql::Expr& expr, bool condition = false) const;
  // The same for a value given to a column: a parameter that nothing beside
  // it types takes the column's.
  void settle_into(const sql::Expr& expr, const ResultType& column) const;
  // Its value. Throws SqlError (an overflow, as 1690); a division by zero is
  // NULL with warning 1365, and a string read as a number with text left over
  // gives warning 1292.
  Value value(const sql::Expr& expr);
  // The value as a use as text reads it: a parameter's text whole where its
  // numeric type could not take it, with no warning; else value()'s.
  Value given(const sql::Expr& expr);
  // Its text as a use as text reads it, or nothing for NULL: of IF, CASE and
  // NULLIF giving a number, the text of the argument taken (observed:
  // CONCAT(IF(1, 1, 1.5)) is 1, and a ZEROFILL column's keeps its zeros).
  std::optional<std::string> text_of(const sql::Expr& expr);
  // The value a select item shows: a DECIMAL parameter's text as given.
  Value shown(const sql::Expr& expr);
  // The value a column is to store, and the type it is stored from: an unread
  // parameter's text is a string's.
  std::pair<Value, ResultType> stored(const sql::Expr& expr);
  // An unread parameter's text as a value of type `as`.
  Value read_parameter(const sql::Expr& expr, const ResultType& as);
  // A value with the type it is of.
  struct Typed {
    Value value;
    ResultType type;
    // Text after the number was left out.
    bool rest = false;
  };
  // An unread integer parameter compared with a DECIMAL or a DOUBLE: its text
  // read again as that (observed: '1.5' IN (1, 1.5) is 1); none when its own
  // value serves.
  std::optional<Typed> reread(const sql::Expr& expr, const std::vector<ResultType>& beside);

  // A value read as a DOUBLE: a string by its longest numeric prefix, with
  // warning 1292 when anything but trailing space is left.
  double real(const Value& v, const ResultType& t);
  // A number's text as a DECIMAL of every digit arithmetic carries, MySQL's
  // warnings given of what it cannot hold; `text` the string it was read from.
  Decimal held(const Leading& number, const std::string* text);
  // A value as a condition: nothing for NULL; a string read as real() reads
  // it.
  std::optional<bool> truth(const Value& v, const ResultType& t);

  // A select item as a string beside others sees it.
  TextOperand text_operand(const sql::Expr& expr) const;
  // What an expression's values sort and are told apart under: a string's
  // collation, 0 for anything else. 1235 for one Kvasir cannot compare under.
  uint16_t compared_under(const sql::Expr& expr) const;
  // The collation and coercibility a string function finds an argument at: a
  // string's own, a number's the connection's at NUMERIC coercibility, NULL's
  // binary at IGNORABLE.
  std::pair<uint16_t, int> text_derivation(const sql::Expr& expr) const;
  // The character set an expression's value is in as a column stores it or a
  // cast reads it: a literal's as its introducer says.
  std::string text_charset(const sql::Expr& expr) const;
  // Strings' collations aggregated as MySQL does for `operation`, which
  // gives a string (a set operation's columns), or an illegal mix.
  std::pair<uint16_t, int> aggregated_collation(const std::vector<TextOperand>& strings, const std::string& operation) const;
  // A string in `charset` as `collation` compares it: beside binary its own
  // set's bytes, binary bytes as text of the collation's set, and anything
  // that set lacks error 3854. No collation, or no string, leaves it as it is.
  Value under(Value v, const std::string& charset, std::optional<uint16_t> collation) const;

  const std::vector<Warning>& warnings() const noexcept { return _warnings; }
  void clear_warnings() { _warnings.clear(); }
  void add_warnings(const std::vector<Warning>& more) { _warnings.insert(_warnings.end(), more.begin(), more.end()); }

 private:
  struct Operand {
    const sql::Expr* expr;
    ResultType type;
  };
  using Derivation = std::pair<uint16_t, int>;
  // The collation operands compare under, aggregated as MySQL does, or
  // nothing when they compare as numbers. Throws SqlError: an illegal mix
  // for collations that cannot be reconciled, 1235 for one Kvasir cannot yet
  // compare under. `operation` names the operation in the illegal mix.
  std::optional<uint16_t> string_collation(const std::vector<Operand>& operands, const std::string& operation) const;
  // Strings' collations aggregated (the lower coercibility wins; on a tie a
  // binary string, then the wider character set, then a _bin collation), or
  // an illegal mix. `operand` gives the string at a place, and is asked only
  // when a set narrower than the string's was chosen: a constant must fit,
  // and where the operation `gives_string` anything else must be ASCII.
  Derivation aggregate_collations(const std::vector<Derivation>& strings, const std::string& operation, bool gives_string,
                                  const std::function<TextOperand(size_t)>& operand) const;
  // The same over expressions, each a string, a number or NULL.
  Derivation aggregate_texts(const std::vector<const sql::Expr*>& texts, const std::string& operation, bool gives_string) const;
  // Whether an expression's text can only be ASCII.
  bool ascii_only(const sql::Expr& e) const;
  // The same for an operand, in its own character set.
  Value under(Value v, const sql::Expr& e, const ResultType& t, std::optional<uint16_t> collation) const;
  // -1, 0 or 1, or nothing when either is NULL; two strings compare under
  // `collation`. A quiet operand read as a number gives no warning.
  std::optional<int> compare_values(const Value& x, const ResultType& tx, const Value& y, const ResultType& ty, std::optional<uint16_t> collation,
                                    bool quiet_x = false, bool quiet_y = false);
  // How an operand stands in a comparison, by which MySQL chooses what a
  // quoted number beside it is read as: the same throughout the statement, a
  // table's column, or anything else.
  enum class Stands : uint8_t { constant, field, varying };
  Stands stands(const sql::Expr& e) const;
  Stands stands_afresh(const sql::Expr& e) const;
  // One side of a comparison; a quiet one has given its warnings already, and
  // a varying one is no constant, however its expression stands: a row of a
  // query whose value differs from row to row.
  struct Side {
    const sql::Expr* expr;
    Value value;
    ResultType type;
    bool quiet = false;
    bool varying = false;
  };
  // Whether a string that is the same throughout the statement has been read
  // as a number before: it warns once for them all (observed).
  bool read_before(const sql::Expr& e);
  // NULLIF's constant string, beside a BIGINT column that takes it as an
  // integer: that integer, which is NULLIF's value and type (observed).
  std::optional<Typed> nullif_integer(const sql::Expr& first, const sql::Expr& second);
  // An operand as a side, a string as `collation` compares it.
  Side side(const sql::Expr& e, std::optional<uint16_t> collation);
  // A constant as the other side's exact type (observed): a string beside a
  // DECIMAL as a DECIMAL; a string or a DOUBLE beside an integer column as the
  // nearest integer, when that is in the column's range and the same DOUBLE.
  // Nothing when the two compare as they are.
  std::optional<Typed> taken_beside(const Side& constant, const Side& other);
  // Two numbers, one a DOUBLE and both of fixed decimals, as =, < and > compare
  // them: equal when nearer than half of the last place either has (observed).
  std::optional<int> compare_fixed(std::optional<int> order, const Value& x, const ResultType& tx, const Value& y, const ResultType& ty) const;
  // Two sides as =, < and > compare them.
  std::optional<int> compare_sides(const Side& x, const Side& y, std::optional<uint16_t> collation);

  // The flow control functions (IFNULL, COALESCE, NULLIF, IF and CASE):
  // the type several operands give together, NULL aside, and the collation
  // a string result holds.
  struct Merged {
    ResultType type;
    Derivation derivation;
  };
  // What typing has found of one expression. A call's type and its collation
  // both ask its arguments for theirs, so without this each level of nesting
  // would double the work. An expression's type never changes while its
  // evaluator lives, and both live for one statement.
  struct Known {
    std::optional<ResultType> type;
    std::optional<Merged> merged;
    std::optional<Derivation> derivation;
    // A subquery's: asked for once, as each asking types its whole query.
    std::optional<std::vector<QueryColumn>> columns;
    std::optional<Stands> stands;
    // The parameters under it have their types.
    bool settled = false;
  };
  using KnownByExpr = std::unordered_map<const sql::Expr*, Known>;
  // One that reads a constant while typing, sharing what is known.
  Evaluator(EvalSettings settings, std::shared_ptr<KnownByExpr> known);
  // type() worked out afresh.
  ResultType typed(const sql::Expr& e) const;

  // The types of parameters (parameter_type.cpp).
  bool open(const sql::Expr& e) const;
  void settle_as(const sql::Expr& e, const ParameterTyping::Type* given) const;
  void settle_together(const std::vector<const sql::Expr*>& operands, const ParameterTyping::Type* parent, const ParameterTyping::Type& otherwise) const;
  void settle_compared(const std::vector<const sql::Expr*>& operands) const;

  Merged merged(const std::vector<Operand>& operands, const std::string& operation) const;
  Merged flow_type(const sql::Expr& e) const;
  Merged flow_typed(const sql::Expr& e) const;
  // The collation a CASE's operand compares with its WHEN values under:
  // theirs aggregated when all are strings, else nothing (as numbers).
  std::optional<uint16_t> case_collation(const sql::Expr& e) const;
  // The argument IF, CASE or NULLIF takes, or none for NULL. Only what is
  // needed is evaluated.
  const sql::Expr* chosen(const sql::Expr& e);
  // NULLIF's first argument, or NULL when the two are equal. Evaluated once:
  // MySQL's twice would double the work at each level of a nest.
  Value nullif_value(const sql::Expr& e);
  Value flow_value(const sql::Expr& e);
  // A placeholder's bound parameter.
  const Parameter& parameter(const sql::Expr& e) const;
  // A value of one type as another's, as a merged result shows it.
  Value converted(const Value& v, const ResultType& from, const ResultType& to);

  // The string functions (functions.cpp): a call's type and the collation
  // its result holds, or nothing for a name that is not one of them.
  std::optional<Merged> string_function(const sql::Expr& e) const;
  std::optional<Merged> string_function_typed(const sql::Expr& e) const;
  // HEX of its argument: a string's own bytes, a number's 64 bits.
  Value hex_value(const sql::Expr& x);
  Value string_function_value(const sql::Expr& e);
  // VALUES(column) as ON DUPLICATE KEY UPDATE reads it: the inserted row's
  // column, or nothing when `e` is not that or the statement has none.
  std::optional<ColumnSource::Found> inserted(const sql::Expr& e) const;
  // text_derivation as COLLATION() and COERCIBILITY() tell it: a number's
  // collation is binary. 1241 for a row.
  Derivation held_derivation(const sql::Expr& e) const;
  // An argument read as an integer (a position, a length): a number
  // rounded, a string by its leading digits with warning 1292 for what is
  // left; nothing for NULL.
  std::optional<int64_t> integer_argument(const sql::Expr& e);
  // A constant argument read as an integer when typing (nothing inside for
  // NULL), or nothing for one that is not a constant.
  std::optional<std::optional<int64_t>> constant_integer(const sql::Expr& e) const;
  // A constant argument's text when typing, string functions over
  // constants folded (nothing inside for NULL), or nothing for one that is
  // not a constant.
  std::optional<std::optional<std::string>> constant_text(const sql::Expr& e) const;
  // The column a path names, here or in an enclosing query.
  std::optional<ColumnSource::Found> found_column(const std::vector<std::string>& path) const;

  // The mathematical functions (functions.cpp): ABS, SIGN, FLOOR, CEILING,
  // ROUND and TRUNCATE; nothing for a name that is not one of them.
  std::optional<ResultType> number_function(const sql::Expr& e) const;
  Value number_function_value(const sql::Expr& e);
  // CAST and CONVERT (cast.cpp): the type a call converts to (1425, 1426,
  // 1427 for a DECIMAL it cannot be), and its value converted.
  ResultType cast_type(const sql::Expr& e) const;
  Value cast_value(const sql::Expr& e);
  // A value that is not NULL, of the type `from`, as a date or time: NULL with
  // 1292 for one MySQL does not take.
  Value temporal_value(const Value& v, const ResultType& from, temporal::Kind kind, int fsp);
  // NOW() and its kin (cast.cpp): their type, or nothing for a name that is
  // not one of them; and their value from the statement's time.
  std::optional<ResultType> time_function(const sql::Expr& e) const;
  Value time_function_value(const sql::Expr& e);
  // The date and time functions over a value (date_functions.cpp): YEAR,
  // MONTH, DAY and their kin, DATE(), TIME(), LAST_DAY, DATEDIFF, TO_DAYS,
  // DAYNAME, MONTHNAME; nothing for a name that is not one of them.
  std::optional<ResultType> date_function(const sql::Expr& e) const;
  Value date_function_value(const sql::Expr& e);
  // An argument as a date and time (a TIME on the statement's date), or
  // nothing: NULL, or a value that is no date (1292). `has_time` is told
  // whether a string or number had a time part.
  std::optional<temporal::Moment> datetime_argument(const sql::Expr& arg, bool* has_time = nullptr);
  // An argument as a time (a date's time; a date and time string's day kept
  // when `keep_date`), or nothing: NULL, or a value that is no time (1292).
  std::optional<temporal::Moment> time_argument(const sql::Expr& arg, bool keep_date = false);
  // Date arithmetic (interval.cpp): DATE_ADD and DATE_SUB (ADDDATE,
  // SUBDATE, TIMESTAMPADD, + INTERVAL and - INTERVAL as the parser gives
  // them), TIMESTAMPDIFF and EXTRACT; nothing for a name that is not one.
  std::optional<ResultType> interval_function(const sql::Expr& e) const;
  Value interval_function_value(const sql::Expr& e);
  // A subquery's type (1241 for more than one column; NULL possible unless
  // it must give a row), and its rows run against this evaluator's columns.
  ResultType subquery_type(const sql::Expr& e) const;
  const std::vector<QueryColumn>& subquery_columns(const sql::Expr& e) const;
  std::vector<std::vector<Value>> subquery_rows(const sql::Expr& e);
  // Rows (the manual's "Row Constructor Expression Optimization"): how many
  // columns an operand holds (a row's elements, a subquery's columns, else
  // 1); a row comparison's or IN's type, and value.
  size_t arity(const sql::Expr& e) const;
  ResultType row_type(const sql::Expr& e) const;
  Value row_value(const sql::Expr& e);
  struct RowSide {
    std::vector<Value> values;
    std::vector<ResultType> types;
    // Each as a string beside another sees it.
    std::vector<TextOperand> operands;
    std::vector<const sql::Expr*> exprs;
    // A row subquery that gave no row.
    bool empty = false;
  };
  RowSide row_side(const sql::Expr& e);
  // Two rows' elements at a place, compared.
  std::optional<int> compare_elements(const RowSide& a, const RowSide& b, size_t i, const std::string& op);
  // Whether two rows' elements are equal: NULL when no pair differs and one
  // is unknown.
  std::optional<bool> rows_equal(const RowSide& a, const RowSide& b, const std::string& op);
  // DATE_FORMAT, TIME_FORMAT, WEEK, YEARWEEK and WEEKOFYEAR (format.cpp);
  // nothing for a name that is not one of them.
  std::optional<ResultType> format_function(const sql::Expr& e) const;
  Value format_function_value(const sql::Expr& e);
  Value str_to_date(const sql::Expr& e);
  // ADDTIME, SUBTIME, TIMEDIFF, MAKEDATE, MAKETIME, SEC_TO_TIME,
  // TIME_TO_SEC, FROM_DAYS, TO_SECONDS, UNIX_TIMESTAMP and FROM_UNIXTIME
  // (time_arithmetic.cpp); nothing for a name that is not one of them.
  std::optional<ResultType> time_arithmetic(const sql::Expr& e) const;
  Value time_arithmetic_value(const sql::Expr& e);
  // An argument as a date, a date and time or a time, with which, by its
  // type or a string's form; nothing for NULL or what is neither (1292).
  std::optional<std::pair<temporal::Moment, temporal::Kind>> temporal_operand(const sql::Expr& arg);
  Value timestamp_difference(const sql::Expr& e, std::string_view unit);
  Value extracted(const sql::Expr& e, std::string_view unit);
  // Two values one of which is temporal (cast.cpp): as moments when both
  // are DATEs and DATETIMEs or both TIMEs; a DATE or DATETIME beside a
  // string with the string read as one (1525 when it cannot be); a TIME
  // beside a string as strings; nothing when they compare as numbers.
  std::optional<int> compare_temporal(const Value& x, const ResultType& tx, const Value& y, const ResultType& ty);
  // Two values as numbers, a temporal one as the number it is.
  std::optional<int> compare_as_numbers(const Value& x, const ResultType& tx, const Value& y, const ResultType& ty, bool quiet_x, bool quiet_y);
  // A string operand's collation and coercibility.
  std::pair<uint16_t, int> derivation(const sql::Expr& e, const ResultType& t) const;
  // The character set an operand's value is in.
  std::string charset_of(const sql::Expr& e, const ResultType& t) const;
  // A string result of `name` past max_allowed_packet: NULL, with warning 1301.
  Value past_packet(const std::string& name);
  // A COLLATE clause's collation, checked against its operand's character
  // set (1253, 1273).
  uint16_t explicit_collation(const sql::Expr& collate) const;

  EvalSettings _settings;
  std::shared_ptr<KnownByExpr> _known;
  std::vector<Warning> _warnings;
  // The literals a comparison has read as numbers: MySQL converts a
  // constant operand once for the statement, so warns for it once.
  std::set<const sql::Expr*> _converted;
};

// Computed result types, as MySQL reports them: a BIGINT of `precision`
// digits, a DECIMAL, a DOUBLE of `length`.
ResultType integer_type(int precision, bool is_unsigned, bool not_null);
ResultType decimal_type(int precision, int decimals, bool not_null);
// The digits an expression is counted with by what is made of it: a literal's
// all, any other's no more than a DECIMAL column has (observed).
int counted_precision(const sql::Expr& e, const ResultType& type);
// The whole part MySQL gives a DOUBLE computed with no regard to its
// operand's.
inline constexpr uint32_t double_whole = 17;
// A DOUBLE of fixed decimals, or the plain one past those MySQL fixes.
ResultType double_type_of(uint32_t whole, int decimals, bool not_null);
// What an operand gives a DOUBLE computed from it: its decimals (those of a
// string or a plain DOUBLE are not fixed), and the length before them.
int real_decimals(const ResultType& t);
uint32_t whole_length(const ResultType& t);
ResultType double_type(uint32_t length, bool not_null);
// Whether a type is a string's (any character set, binary included).
bool is_string_type(const ResultType& t);
// Whether it is a number's: no string's, date's or time's, nor NULL.
bool is_number_type(const ResultType& t);
// Whether a collation is a character set's _bin one, whose string results
// MySQL flags BINARY.
bool is_bin_collation(uint16_t collation);

// How strongly an operand holds its collation (the manual's "Collation
// Coercibility in Expressions"): the lower wins.
inline constexpr int explicit_coercibility = 0, implicit_coercibility = 2, sysconst_coercibility = 3, coercible_coercibility = 4, numeric_coercibility = 5,
                     ignorable_coercibility = 6;
// What system variables, session functions and the names of collations
// compare under (observed).
inline constexpr uint16_t utf8mb3_general_ci = 33;
// A table column's type as an expression over it reports it (MIN, MAX,
// NULLIF, IFNULL): an integer as long as its type's digits, a TEXT's length
// counted in characters once more, and no key, ZEROFILL, BLOB or NOT NULL
// flags; ZEROFILL's width is kept for what reads its text.
ResultType column_as_expression(const ResultType& column);
// A type's length where an expression reads it (its text, ABS, a scalar
// subquery): an integer column shown narrower than its type's digits,
// INT(6) ZEROFILL say, counts those digits (observed).
uint32_t expression_length(const ResultType& t);
// A date or time held as text as a client is told it, under the connection's
// collation (observed: IFNULL over DATEs is a DATE of 40 under utf8mb4,
// without BINARY; NULLIF a VAR_STRING), or a derived table's NULL as an empty
// binary string; any other type as it is.
ResultType told(const ResultType& type, uint16_t collation);
// Whether an expression names a column anywhere in it, a subquery counted as
// one: it may read the outer row.
bool mentions_column(const sql::Expr& e);

// A DATE, TIME or DATETIME type (cast.cpp).
bool is_temporal_type(const ResultType& t);
// Which a temporal type is; and such a result as MySQL reports it.
temporal::Kind temporal_kind_of(const ResultType& t);
ResultType temporal_result_type(temporal::Kind kind, int fsp, bool not_null);
// A set operation's result column (joined_type.cpp): its parts' types
// joined as a temporary table's field (observed:
// TODO/2026-11-24-set-operations-notes.md), a string result under
// `collation`.
ResultType joined_type(const std::vector<ResultType>& parts, uint16_t collation);

// The fraction digits an argument brings to a temporal result: a temporal
// type's own, a string constant's written ones (observed: TIME('...56.5')
// has 1), a number's decimals, at most 6; none for NULL.
int fraction_digits(const sql::Expr& arg, const ResultType& t);
// A number's text as a date or time reads it: [-]digits[.digits], a DOUBLE
// to 6 places, a hex or bit literal as its bytes' integer.
std::string number_text(const Value& v);
// A temporal type's value as the number it is in a numeric context:
// 20240229, 123456, 20240229123456 (a DECIMAL with its fraction); any
// other value as it is.
Value temporal_number(const Value& v, const ResultType& t);

// A parameter's types (parameter_type.cpp): a string of 16383 characters of
// the connection's character set (observed: 65532 under utf8mb4), a BIGINT, a
// DOUBLE, and a DECIMAL shown as its own digits (observed: 1.25 shows as
// 1.25).
ResultType string_parameter(const EvalSettings& settings);
ResultType longlong_parameter(bool is_unsigned);
ResultType double_parameter();
ResultType decimal_parameter();

// The widest character of a collation's character set, in bytes.
uint32_t widest_character(uint16_t collation);

// What a result column reports (observed on MySQL 8.4.13): a string is
// converted from its own type to `results`, the collation of the client's
// character_set_results, its length its characters times the results'
// widest character (a BLOB's length times it); a binary string is never
// converted, and nothing is when character_set_results is NULL (no
// `results`). Anything else is as it is.
ResultType reported(const ResultType& type, std::optional<uint16_t> results);

// The expression as MySQL writes it in an error message:
// (9223372036854775807 + 1), (-(9223372036854775808) - 1); a column as
// `columns` writes it, a CAST AS CHAR in the set of `collation`, the
// connection's.
std::string mysql_text(const sql::Expr& expr, const ColumnSource* columns = nullptr, uint16_t collation = protocol::collation::utf8mb4_0900_ai_ci);

// A result column's name, as MySQL gives it: the alias; else a string
// literal's value; else the item as written. Leading blanks and control
// characters go; a generated name keeps at most 255 bytes, an alias 256, a
// character whole (observed). It is held in utf8mb3, read from the client's
// character set, or a literal's from its own (the connection's, where no
// introducer names one).
std::string column_name(const sql::SelectItem& item, const std::string& client, const std::string& connection);
// A name as the client sent it, as utf8mb3 holds it: a question mark for a
// character that set lacks, but whole from a utf8mb3 client (observed).
std::string held_name(const std::string& client, const std::string& name);
// An alias as a result column's name holds it.
std::string alias_name(const std::string& alias);
// What MySQL warns of an alias it changed: 1466 (with its unchanged text) or,
// when nothing is left, 1474; nothing for one kept whole.
std::optional<Warning> alias_warning(const std::string& alias);

}  // namespace kvasir::exec
