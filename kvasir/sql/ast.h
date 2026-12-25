//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The syntax tree the parser builds: statements and their expressions, as
// written and not yet resolved against any catalog. One node type for
// expressions, its fields read by kind, so the tree is plain to walk and to
// print.
namespace kvasir::sql {

enum class ExprKind : uint8_t {
  null,             // NULL
  boolean,          // TRUE or FALSE; `value` is "TRUE" or "FALSE"
  integer,          // `value` as written
  decimal,          // `value` as written
  floating,         // `value` as written
  string,           // `value` unescaped and joined, `path` its parts (MySQL names a column by the first);
                    // `charset` an introducer's name, "national" for N'', whose `scope` is "N"
                    // once it is read
  hex,              // `value` is the bytes (0x.., X'..')
  bits,             // `value` is the bytes (0b.., B'..')
  column,           // `path`: [schema.][table.]column
  user_variable,    // @name; `value` is the name
  system_variable,  // @@[scope.]name; `scope` upper case or empty, `value` the name
  placeholder,      // ?, in a prepared statement; `value` its number, from 0
  default_value,    // DEFAULT, in SET
  keyword_value,    // ON, ALL, BINARY, ROW or SYSTEM as SET's value; `value` upper case
  unary,            // `value`: "-", "~", "NOT", "BINARY"; args[0]
  binary,           // `value`: an operator below; args[0], args[1]
  is,               // args[0] IS [NOT] `value` (NULL, TRUE, FALSE, UNKNOWN)
  in,               // args[0] [NOT] IN (args[1..])
  between,          // args[0] [NOT] BETWEEN args[1] AND args[2]
  like,             // args[0] [NOT] LIKE args[1] [ESCAPE args[2]]
  regexp,           // args[0] [NOT] REGEXP args[1]
  call,             // `value` the function's name in upper case; args; `distinct`; `star` for COUNT(*);
                    // TRIM's args are str then remstr if any, `scope` BOTH, LEADING, TRAILING or empty
  case_when,        // `operand` if any; args in pairs, WHEN then THEN; `otherwise` if any
  row,              // (a, b, ...) or ROW(a, b, ...)
  collate,          // args[0] COLLATE `value`
  assign,           // args[0] (a user variable) := args[1]
  subquery,         // ( `query` ): scalar or a row; `value` "EXISTS" for EXISTS ( query ). IN's
                    // args[1] when it is the only one; a comparison's args[1], `scope` ANY or ALL
};

// The binary operators, as `value` holds them: + - * / DIV % ^ & | << >>
// = <=> != < <= > >= AND OR XOR. Written forms are folded: && is AND, || is
// OR (or the CONCAT call under PIPES_AS_CONCAT), <> is !=, MOD is %, ! is NOT.

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;
struct Select;

struct Expr {
  ExprKind kind = ExprKind::null;
  // A subquery's query.
  std::shared_ptr<Select> query;
  std::string value;
  std::string charset;
  std::string scope;
  std::vector<std::string> path;
  std::vector<ExprPtr> args;
  ExprPtr operand;
  ExprPtr otherwise;
  bool negated = false;
  bool distinct = false;
  bool star = false;
  // CONVERT(x USING charset), where a CAST AS CHAR is otherwise the same.
  bool transcodes = false;
  // Where it begins in the statement's text.
  size_t offset = 0;
};

// An S-expression, for tests and logs: (+ 1 (* 2 3)), (IS_NOT a NULL),
// (COUNT DISTINCT a), @@SESSION.autocommit, 'it''s', X'0A'.
std::string to_string(const Expr& expr);

struct SelectItem {
  ExprPtr expr;
  // `*` or `t.*`: no expr, and `star_path` holds the qualifier.
  bool star = false;
  std::vector<std::string> star_path;
  bool has_alias = false;
  std::string alias;
  // The item as written: the column's name when it has no alias, as MySQL
  // names it.
  std::string text;
};

struct Select;

// A table, or a join of two references. A comma list in parentheses is a
// chain of `comma` joins; the FROM clause's own comma list is Select::from.
struct TableRef {
  std::vector<std::string> name;  // [schema.]table; empty for a join
  std::string alias;
  // A derived table: the query in parentheses, `name` empty, `alias` its
  // name (empty when none was written, which is 1248).
  std::shared_ptr<Select> derived;
  enum class Join : uint8_t { none, comma, inner, cross, straight, left, right };
  Join join = Join::none;
  // NATURAL: USING every column the two sides share.
  bool natural = false;
  std::unique_ptr<TableRef> left;
  std::unique_ptr<TableRef> right;
  ExprPtr on;
  bool has_using = false;
  std::vector<std::string> using_columns;

  bool is_join() const noexcept { return join != Join::none; }
};

// The join tree as an S-expression, for tests: a table is its path and
// alias (db.t AS a), a join (LEFT a b ON (= a.id b.id)) or (JOIN a b USING
// (id)).
std::string to_string(const TableRef& ref);

struct OrderItem {
  ExprPtr expr;
  bool descending = false;
};

struct Select {
  std::string hint;
  bool distinct = false;
  std::vector<SelectItem> items;
  bool from_dual = false;
  std::vector<TableRef> from;
  ExprPtr where;
  // GROUP BY's items, as written: a column, an expression or a position.
  std::vector<ExprPtr> group_by;
  bool with_rollup = false;
  ExprPtr having;
  std::vector<OrderItem> order;
  ExprPtr limit;
  ExprPtr offset;
  // FOR UPDATE, FOR SHARE or LOCK IN SHARE MODE: a locking read of the
  // tables it names (OF), or of all, with NOWAIT or SKIP LOCKED.
  struct Locking {
    bool exclusive = false;
    std::vector<std::string> of;
    enum class Wait : uint8_t { wait, nowait, skip_locked };
    Wait wait = Wait::wait;
  };
  std::vector<Locking> locking;
  // A set operation (UNION, INTERSECT, EXCEPT) or a parenthesised query:
  // when set, this Select is the whole query, its `order`, `limit` and
  // `offset` the whole result's and the rest of it unused.
  struct SetOperation;
  std::shared_ptr<SetOperation> set;
};

struct Select::SetOperation {
  // `none` for a parenthesised query with ORDER BY or LIMIT outside it:
  // `left` alone.
  enum class Op : uint8_t { none, union_, intersect, except };
  Op op = Op::none;
  // UNION ALL, INTERSECT ALL, EXCEPT ALL: duplicates kept.
  bool all = false;
  // Each a plain SELECT, a parenthesised query (its own ORDER BY and
  // LIMIT), or another set operation.
  Select left;
  Select right;
};

struct Assignment {
  enum class Target : uint8_t { user_variable, system_variable, names, character_set };
  Target target = Target::system_variable;
  // A system variable's scope as written (GLOBAL, SESSION, LOCAL, PERSIST,
  // PERSIST_ONLY), upper case, or empty for none.
  std::string scope;
  std::string name;
  ExprPtr value;
  // SET TRANSACTION, or @@name, with no scope: for transaction_isolation and
  // transaction_read_only, the next transaction's alone.
  bool next_transaction = false;
  // SET NAMES and SET CHARACTER SET: the character set and collation named,
  // or `use_default` for DEFAULT.
  std::string charset;
  std::string collation;
  bool use_default = false;
};

// One option of CREATE DATABASE or ALTER DATABASE, or a table's
// character set or collation.
struct DatabaseOption {
  enum class Kind : uint8_t { charset, collation, encryption, read_only };
  Kind kind = Kind::charset;
  // As written; READ ONLY's is "0" (DEFAULT too) or "1".
  std::string value;
};

// A column's data type as written: `name` the type's canonical upper-case
// name (INT for INTEGER, DECIMAL for NUMERIC, DEC and FIXED, DOUBLE for REAL
// and DOUBLE PRECISION, CHAR for NCHAR, VARCHAR for NVARCHAR, BOOL for
// BOOLEAN), with the numbers and attributes given.
struct DataType {
  std::string name;
  std::optional<uint64_t> length;  // (M), or M of (M,D)
  std::optional<uint64_t> scale;   // D of (M,D)
  bool is_unsigned = false;
  bool zerofill = false;
  // CHARACTER SET, or what stands for one: NATIONAL (utf8mb3), ASCII (latin1)
  // or UNICODE (ucs2).
  enum class CharsetFrom : uint8_t { named, national, ascii, unicode };
  std::string charset;
  CharsetFrom charset_from = CharsetFrom::named;
  // The BINARY attribute (the character set's _bin collation), and whether it
  // came ahead of ASCII or UNICODE; then COLLATE.
  bool binary_attribute = false;
  bool binary_first = false;
  std::string collation;
};

struct ColumnSpec {
  std::string name;
  DataType type;
  // NULL or NOT NULL, the last written; nothing when neither is.
  std::optional<bool> nullable;
  // DEFAULT: a literal, possibly signed, or NULL, or CURRENT_TIMESTAMP and
  // its kin.
  ExprPtr default_value;
  // ON UPDATE CURRENT_TIMESTAMP and its kin.
  ExprPtr on_update;
  bool auto_increment = false;
  bool primary = false;  // PRIMARY KEY, or KEY
  bool unique = false;   // UNIQUE [KEY]
  std::string comment;
};

struct KeyPart {
  std::string column;
  std::optional<uint64_t> prefix;
  bool descending = false;
};

struct KeySpec {
  enum class Kind : uint8_t { primary, unique, index };
  Kind kind = Kind::index;
  // The index's name, or the CONSTRAINT's, or empty for one MySQL names.
  std::string name;
  std::vector<KeyPart> parts;
  std::string comment;
  // How many columns were defined before it: a column's own PRIMARY KEY or
  // UNIQUE comes in that order among the keys, as MySQL names them.
  size_t position = 0;
};

struct CreateTable {
  std::vector<std::string> name;  // [schema.]table
  bool if_not_exists = false;
  std::vector<ColumnSpec> columns;
  std::vector<KeySpec> keys;
  std::string engine;
  // CHARACTER SET and COLLATE, in the order written.
  std::vector<DatabaseOption> charset_options;
  std::optional<uint64_t> auto_increment;
  std::string comment;
};

// INSERT [INTO] table [(columns)] VALUES (row), ... or INSERT ... SET
// column = value, ...: SET's columns are the column list and its values one
// row. DEFAULT in a row is ExprKind::default_value.
struct Insert {
  std::vector<std::string> table;  // [schema.]table
  std::vector<std::string> columns;
  // A column list was written, empty or not; without one every column is
  // given, in order.
  bool has_columns = false;
  std::vector<std::vector<ExprPtr>> rows;
  // INSERT IGNORE: a row's errors that can be ignored become warnings.
  bool ignore = false;
  // REPLACE: a row a key already holds is deleted for the new one.
  bool replace = false;
  // VALUES ... AS alias [(column, ...)]: the rows' name in ON DUPLICATE KEY
  // UPDATE, and its own names for their columns.
  std::string row_alias;
  std::vector<std::string> row_alias_columns;
  // ON DUPLICATE KEY UPDATE column = value, ...: the row a key already holds
  // is updated so instead.
  std::vector<std::pair<std::vector<std::string>, ExprPtr>> on_duplicate;
  // INSERT ... SELECT: the rows come from it, not from `rows`.
  std::unique_ptr<Select> select;
};

// UPDATE table [AS alias] SET column = value, ... and DELETE FROM table [AS
// alias], each with [WHERE] [ORDER BY] [LIMIT n]. DEFAULT as a value is
// ExprKind::default_value. The multiple-table forms (UPDATE references SET
// ..., DELETE targets FROM references, DELETE FROM targets USING
// references) have `from` instead of `table`, and DELETE's targets.
struct Change {
  TableRef table;
  std::vector<TableRef> from;
  // DELETE's tables to delete from: [schema.]name, as the references name
  // them (`name.*` read as `name`).
  std::vector<std::vector<std::string>> targets;
  bool multiple() const noexcept { return !from.empty(); }
  // UPDATE's assignments: [table.]column and its value, in the order written.
  std::vector<std::pair<std::vector<std::string>, ExprPtr>> set;
  ExprPtr where;
  std::vector<OrderItem> order;
  ExprPtr limit;
};

struct Statement {
  enum class Kind : uint8_t {
    select,
    set,
    use,
    begin,
    commit,
    rollback,
    savepoint,
    rollback_to,
    release_savepoint,
    show_warnings,
    create_database,
    alter_database,
    drop_database,
    show_databases,
    create_table,
    drop_table,
    truncate_table,
    show_tables,
    show_processlist,
    show_create_database,
    show_create_table,
    insert,
    update,
    delete_,
    prepare,
    execute,
    deallocate,
  };
  Kind kind = Kind::select;
  Select select;
  std::vector<Assignment> assignments;
  CreateTable create_table;
  Insert insert;
  Change change;
  // DROP TABLE's tables, or SHOW CREATE TABLE's one, each [schema.]table.
  std::vector<std::vector<std::string>> tables;
  // SHOW FULL TABLES, SHOW FULL PROCESSLIST.
  bool full = false;
  // Valid MySQL that Kvasir does not yet carry out, as its 1235 refusal names
  // it ("CREATE TABLE ... LIKE"); the rest of the statement is not read.
  std::string unsupported;
  // USE, CREATE, ALTER and DROP DATABASE and SHOW CREATE DATABASE: the
  // database named; SHOW TABLES FROM or IN: the one given, else empty.
  std::string database;
  // CREATE DATABASE IF NOT EXISTS, SHOW CREATE DATABASE IF NOT EXISTS, DROP
  // DATABASE IF EXISTS, DROP TABLE IF EXISTS.
  bool if_exists = false;
  // ALTER DATABASE without a name, which is the current database. (An empty
  // quoted name is a wrong one.)
  bool unnamed = false;
  // CREATE DATABASE's and ALTER DATABASE's options in the order written,
  // which decides what each means.
  std::vector<DatabaseOption> database_options;
  // SHOW DATABASES LIKE and SHOW TABLES LIKE: the pattern.
  std::optional<std::string> like;
  // START TRANSACTION READ ONLY (true) or READ WRITE (false); nothing when it
  // says neither.
  std::optional<bool> read_only;
  // START TRANSACTION WITH CONSISTENT SNAPSHOT.
  bool consistent_snapshot = false;
  // SAVEPOINT, ROLLBACK TO and RELEASE SAVEPOINT: its name as written.
  std::string savepoint_name;
  // PREPARE, EXECUTE and DEALLOCATE PREPARE: the prepared statement's name as
  // written; PREPARE's text, or the user variable that holds it; the user
  // variables EXECUTE's USING names.
  std::string prepared_name;
  std::optional<std::string> prepared_text;
  std::string prepared_variable;
  std::vector<std::string> using_variables;
  // COMMIT's optimizer hint, Kvasir's place for ack_level.
  std::string hint;
  // SHOW WARNINGS or SHOW ERRORS [LIMIT [offset,] count], or SHOW COUNT(*)
  // of either.
  bool errors_only = false;
  bool count_only = false;
  // Where it stands in the text sent.
  size_t offset = 0;
  size_t length = 0;
  // Read with placeholders: the text sent, and where in it each stands (a
  // prepared statement's parameters).
  std::string text;
  std::vector<size_t> placeholders;
};

}  // namespace kvasir::sql
