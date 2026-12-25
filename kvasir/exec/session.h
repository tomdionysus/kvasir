//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "dannan/contract/time_source.h"
#include "kvasir/catalog/catalog.h"
#include "kvasir/exec/expression.h"
#include "kvasir/exec/information_schema.h"
#include "kvasir/exec/literal.h"
#include "kvasir/exec/process_list.h"
#include "kvasir/exec/variables.h"
#include "kvasir/protocol/statements.h"
#include "kvasir/sql/ast.h"
#include "kvasir/sql/parser.h"
#include "kvasir/txn/commits.h"
#include "kvasir/txn/store.h"

// A client's session: its variables, user variables, current database and
// transaction, and the statements run against them. Databases and tables are
// the node's catalog's, and rows the node's store's, shared with every other
// session. SELECT runs over no table (a select list, WHERE, LIMIT) or over
// one table's rows (WHERE, ORDER BY, LIMIT); INSERT adds rows; SET sets
// variables; USE, CREATE and DROP DATABASE, SHOW DATABASES, CREATE and DROP
// TABLE and SHOW TABLES work on the catalog. Transactions are the store's:
// BEGIN or autocommit = 0 opens one, COMMIT and ROLLBACK end it, and with
// autocommit each statement is one; DDL commits first; a failed statement
// undoes only itself. REPEATABLE READ (a snapshot at the first read) and
// READ COMMITTED (a snapshot each statement) are served, READ UNCOMMITTED
// as READ COMMITTED; SERIALIZABLE as REPEATABLE READ with every plain
// SELECT in a transaction read FOR SHARE, its rows and key range locked. Not
// thread-safe: one connection's strand owns it (the catalog and store are
// safe from any thread).
namespace kvasir::exec {

// A FROM clause of joined tables (session.cpp).
struct JoinFrom;

struct Column {
  Column() = default;
  Column(std::string column_name, ResultType column_type, TextOperand column_text = {})
      : name(std::move(column_name)), type(column_type), text(std::move(column_text)) {}

  std::string name;
  ResultType type;
  // As a string beside others sees it (a set operation's, a subquery's):
  // set for a SELECT's columns.
  TextOperand text;
  // A table's column: its database, the table as named in the statement
  // (its alias, if any), the table's own name and the column's.
  std::string schema;
  std::string table;
  std::string original_table;
  std::string original_name;
};

struct ResultSet {
  std::vector<Column> columns;
  // Each value as the text protocol carries it; nothing for NULL.
  std::vector<std::vector<std::optional<std::string>>> rows;
};

// What a statement produced: rows, or an OK's counts and its info text
// ("Records: 2  Duplicates: 0  Warnings: 0" after a multi-row INSERT).
struct Outcome {
  std::optional<ResultSet> result;
  uint64_t affected_rows = 0;
  uint64_t last_insert_id = 0;
  std::string info;
  // Status flags of this reply alone, beside the session's own.
  uint16_t status = 0;
};

// A statement met a lock another transaction holds. It has been undone, and
// may be run again once that transaction lets its locks go (Session::
// wait_for_lock); nothing of it shows in the diagnostics.
class LockWaitNeeded : public std::exception {
 public:
  enum class For { row, definition };
  LockWaitNeeded(uint64_t waiter, uint64_t holder, For what = For::row) : _waiter(waiter), _holder(holder), _what(what) {}
  const char* what() const noexcept override { return "a lock wait is needed"; }
  uint64_t waiter() const noexcept { return _waiter; }
  uint64_t holder() const noexcept { return _holder; }
  For what_for() const noexcept { return _what; }

 private:
  uint64_t _waiter;
  uint64_t _holder;
  For _what;
};

// A statement's commit is to be decided before the client is answered: it is
// taken with Session::take_commit(), and its answer given to
// Session::commit_answered(). Nothing else runs in the session between.
class CommitNeeded : public std::exception {
 public:
  const char* what() const noexcept override { return "a commit is to be decided"; }
};

inline constexpr uint16_t er_error_during_commit = 1180;
inline constexpr uint16_t er_lock_wait_timeout = 1205;
inline constexpr uint16_t er_lock_deadlock = 1213;

// A prepared statement as COM_STMT_PREPARE answers it: its id, and each
// parameter's definition (named "?") and each result column's, typed before
// any value is bound, as the client is told them.
struct Prepared {
  uint32_t id = 0;
  std::vector<Column> params;
  std::vector<Column> columns;
};

// The most prepared statements a session holds (MySQL's
// max_prepared_stmt_count default, which MySQL counts across the server).
inline constexpr size_t max_prepared_statements = 16382;

struct SessionInfo {
  std::string user;
  std::string host;
  uint32_t connection_id = 0;
  // The collation the client asked for in its handshake; 0 for none.
  uint16_t client_collation = 0;
};

class Session : private VariableSource {
 public:
  // `registry`, `catalog`, `rows`, `clock` and `processes` are the node's, and
  // outlive the session. `clock` is the wall clock NOW() and its kin read.
  Session(const VariableRegistry& registry, catalog::Catalog& catalog, txn::Store& rows, const dannan::contract::WallClock& clock, const ProcessList& processes,
          SessionInfo info);
  // A session that ends rolls back its transaction, freeing its locks.
  ~Session();
  Session(Session&&) = default;
  Session& operator=(Session&&) = delete;

  // Reads one statement as the client sent it, in character_set_client. Throws
  // SqlError, recorded as an error is: a syntax error (1064; a second statement
  // is one too), 1065 for no statement, 1300 for a utf8mb3 client's name past
  // the BMP. What its literals warn of waits for prepare() or execute().
  sql::Statement parse(std::string_view sent, bool placeholders = false);
  // A name the client sent by itself (COM_INIT_DB's), from its bytes.
  std::string from_client_bytes(std::string_view sent) const;
  // A message, or an OK's info, as the client reads it: in
  // character_set_results.
  std::string for_client(std::string_view text) const;

  // Prepares one statement, parsed with placeholders: refuses what MySQL
  // refuses at prepare (a table that is not there), and types its
  // parameters and its result without running it. Throws SqlError: 1461
  // past max_prepared_statements, and the statement's own refusals, which
  // are its diagnostics as a statement's are.
  Prepared prepare(sql::Statement statement);
  // A prepared statement's parameters' types as prepared. Throws SqlError
  // 1243, naming `command`, for an id not prepared.
  const std::vector<ResultType>& parameter_types(uint32_t id, const std::string& command) const;
  // The values a COM_STMT_EXECUTE bound, as the statement reads them
  // (observed): an integer LONGLONG, a FLOAT or DOUBLE DOUBLE, a DECIMAL
  // NEWDECIMAL, a date or time its own, anything else a string in the
  // connection's collation; each kept as the type an earlier execute gave its
  // parameter while that holds it, as EXECUTE's are.
  std::vector<Parameter> bind(uint32_t id, const std::vector<protocol::BoundValue>& values);
  // Runs a prepared statement with its parameters, as execute() runs one, but
  // for a FLOAT, whose text is the whole float a binary row sends.
  // Throws SqlError 1243 for an id not prepared.
  Outcome execute_prepared(uint32_t id, const std::vector<Parameter>& parameters);
  // What an execute runs: its prepared statement, which stands until that is
  // closed, and the text with the values put in, as MySQL 8.4.13's process list
  // shows it (observed). By id with the values bound; or by an EXECUTE, nothing
  // for any other statement, for a name not prepared, or for a number of values
  // that is not its own.
  struct Execution {
    const sql::Statement& statement;
    std::string text;
  };
  std::optional<Execution> execution(uint32_t id, const std::vector<Parameter>& parameters) const;
  std::optional<Execution> execution(const sql::Statement& execute) const;
  // Forgets a prepared statement; nothing for one not prepared.
  void close_prepared(uint32_t id);

  // Runs one statement. Throws SqlError; its warnings, and only its, are
  // then in warnings(). Throws LockWaitNeeded for a statement that must wait,
  // and CommitNeeded for one whose commit is to be decided.
  Outcome execute(const sql::Statement& statement);

  // After CommitNeeded, once: the transaction to commit. A session that ends
  // with it untaken rolls it back.
  std::unique_ptr<txn::Transaction> take_commit() { return std::move(_deciding); }
  // How that commit ended. Committed: the statement's outcome, or its own
  // SqlError thrown; or nothing, for one that commits before it does anything
  // (BEGIN, DDL), which is to be run again. Throws SqlError, recorded: 1213
  // refused, the transaction rolled back whole; 1180 when it cannot be told.
  std::optional<Outcome> commit_answered(txn::Commits::Answer answer);

  // After LockWaitNeeded: waits for the holder, `wake` being called once on
  // the thread that frees it (it must only post). False for a deadlock: this
  // session's transaction is rolled back whole, its error (1213) recorded.
  bool wait_for_lock(const LockWaitNeeded& wait, std::function<void()> wake);
  // The wait is given up: its error (1205) recorded; the transaction goes on.
  void give_up_waiting(const LockWaitNeeded& wait);
  // How long that wait may last, in seconds: innodb_lock_wait_timeout for a
  // row's lock, lock_wait_timeout for a definition's.
  uint64_t lock_wait_timeout(const LockWaitNeeded& wait) const;

  // COM_RESET_CONNECTION: variables back to their defaults, user variables
  // gone, any transaction rolled back, no current database. Who is signed in
  // is kept.
  void reset();

  // A statement that failed before it reached the session (a syntax error,
  // an empty query): it fills the diagnostics area as an error does.
  void record_error(uint16_t code, const std::string& message);

  const std::vector<Warning>& warnings() const noexcept { return _warnings; }
  // SERVER_STATUS_IN_TRANS, SERVER_STATUS_IN_TRANS_READONLY and
  // SERVER_STATUS_AUTOCOMMIT as they stand.
  uint16_t status_flags() const;
  const std::optional<std::string>& database() const noexcept { return _database; }
  bool in_transaction() const noexcept { return _in_transaction; }
  // How the session has a statement's text, already held in UTF-8, read: by
  // its sql_mode and character sets. Forgets what the literals of a text read
  // before warned of; the session must outlive the options.
  sql::ParserOptions parser_options();
  SessionVariables& variables() noexcept { return _variables; }
  const SessionInfo& info() const noexcept { return _info; }

 private:
  ResultType system_type(const std::string& scope, const std::string& name) const override;
  Value system_value(const std::string& scope, const std::string& name) const override;
  ResultType user_type(const std::string& name) const override;
  Value user_value(const std::string& name) const override;
  bool session_function(const std::string& name, ResultType& type, Value& value) const override;
  [[noreturn]] void refuse_text(const SqlError& e);
  // Throws SqlError 1300 for a name a utf8mb3 client may not send.
  void refuse_wide_names(std::string_view text, const sql::LexerOptions& options) const;
  // A result as it goes to the client: names and values in its bytes, types as
  // it is told them.
  void send_columns(ResultSet& result) const;
  // execute(), a FLOAT's text left as the whole float.
  Outcome execute_whole(const sql::Statement& statement);
  std::string item_name(const sql::SelectItem& item) const;
  Outcome show_warnings(const sql::Statement& statement);
  // One statement in `text`, held in UTF-8, as parse() reads it, its refusal
  // not recorded.
  sql::Statement parse_text(const std::string& text, bool placeholders);
  // prepare() without its diagnostics: the statement kept, with the database
  // current now.
  Prepared add_prepared(sql::Statement statement);
  // PREPARE, EXECUTE and DEALLOCATE PREPARE as SQL.
  void prepare_named(const sql::Statement& statement);
  Outcome execute_named(const sql::Statement& statement);
  // The values an EXECUTE's USING gives, each of its own type.
  std::vector<Parameter> given_values(const sql::Statement& statement) const;
  void deallocate_named(const sql::Statement& statement);
  // A user variable's value as text in the connection's character set.
  std::string connection_text(const Value& value, const ResultType& type) const;

  EvalSettings eval_settings() const;
  Outcome run(const sql::Statement& statement);
  Outcome select(const sql::Select& select);
  void set(const std::vector<sql::Assignment>& assignments);
  // Ends the open transaction, committed. One that wrote something is only
  // handed over here (_deciding): the statement ends in CommitNeeded.
  void commit();
  // The same for a statement that goes on only after it: throws CommitNeeded.
  void commit_first();
  // Commits _transaction at once if it wrote nothing (false: refused), or
  // hands it over.
  bool hand_over();
  // A DDL statement's change of the catalog, in a transaction of its own that
  // is handed over when it wrote something, and dropped when it throws.
  Outcome define(const std::function<Outcome(txn::Transaction&)>& change);
  Outcome create_database(const sql::Statement& statement);
  Outcome alter_database(const sql::Statement& statement);
  Outcome drop_database(const sql::Statement& statement);
  Outcome show_databases(const sql::Statement& statement);
  Outcome create_table(const sql::Statement& statement);
  Outcome drop_table(const sql::Statement& statement);
  Outcome truncate_table(const sql::Statement& statement);
  Outcome show_tables(const sql::Statement& statement);
  Outcome show_processlist(const sql::Statement& statement);
  Outcome show_create_database(const sql::Statement& statement);
  Outcome show_create_table(const sql::Statement& statement);
  // SHOW CREATE's one row: what is named, and the statement that makes it.
  Outcome created_by(const std::string& what, std::string name, std::string text) const;
  Outcome select_from_table(const sql::Select& select);
  // A derived table, `(query) AS alias`: its query run and read as a view
  // (1248 without an alias).
  View derived_view(const sql::TableRef& from);
  // A set operation (UNION, INTERSECT, EXCEPT) or a parenthesised query with
  // its own ORDER BY or LIMIT outside it.
  Outcome select_set(const sql::Select& query);
  // A SELECT over a join of tables.
  Outcome select_joined(const sql::Select& select);
  // A SELECT with GROUP BY, HAVING or an aggregate, over `table`, or over
  // `join`'s tables (neither for a SELECT without FROM: one row).
  Outcome select_groups(const sql::Select& select, const catalog::Table* table, const std::string& database, JoinFrom* join = nullptr);
  Outcome insert(const sql::Statement& statement);
  // UPDATE and DELETE.
  Outcome change_rows(const sql::Statement& statement);
  // Multiple-table UPDATE and DELETE.
  Outcome change_joined(const sql::Statement& statement);
  // A SET's value stored in `row`'s column `index` (DEFAULT, NULL, the
  // value as the column stores it, AUTO_INCREMENT noted); `number` is the
  // row's, for warnings.
  void assign(const catalog::Table& table, size_t index, const sql::Expr& value, txn::Row& row, Evaluator& evaluator, uint64_t number);
  // The transaction a statement runs in: the open one, else a new one, which
  // autocommit commits when the statement ends.
  txn::Transaction& transaction();
  // Ends the statement's transaction as autocommit says: committed when no
  // explicit transaction is open, or kept.
  void end_statement(bool failed);
  // Fixes the characteristics of the transaction opening.
  void open_characteristics();
  // Those of the transaction under way, or of the next one to open.
  std::string isolation() const;
  bool read_only() const;
  // 1792 in a READ ONLY transaction: for a statement that writes; for a SELECT
  // or a joined change over a base table of `from`; for an UPDATE or DELETE.
  void refuse_read_only() const;
  void refuse_read_only(const std::vector<sql::TableRef>& from) const;
  void refuse_read_only(const sql::Change& change) const;
  bool names_base_table(const sql::TableRef& ref) const;
  // DDL commits what came before it, and is then refused when the session's
  // transactions are READ ONLY.
  void begin_definition();
  void rollback();
  // 1412 when the table is newer than the snapshot `t` reads at.
  void refuse_newer(const txn::Transaction& t, const catalog::Table& table) const;
  // A statement that reads takes its snapshot as the isolation level says.
  void begin_reading(txn::Transaction& t);
  // INSERT ... SELECT's source is being read: inside the INSERT's statement,
  // which alone ends it, and as FOR SHARE unless under READ COMMITTED.
  bool _insert_source = false;
  // The statement's start, microseconds since the Unix epoch, from the
  // session's wall clock.
  int64_t _statement_us = 0;
  // The statement's time as a DATETIME or TIMESTAMP column holds it: in the
  // session's zone, cut to the column's fraction digits.
  std::string clock_text(const catalog::Column& column) const;
  // The session's time_zone as seconds east of UTC.
  int32_t zone_seconds() const;
  // A row an UPDATE changed: its ON UPDATE columns it did not `set` take the
  // statement's time.
  void stamp(const catalog::Table& table, const txn::Row& before, txn::Row& after, const std::vector<bool>& set) const;
  // The SELECT's locking clause for the table it reads, by the name the
  // statement gives it: nothing for none; 3568 for an OF naming another
  // table, 3569 for two clauses over it (observed on MySQL 8.4.13).
  const sql::Select::Locking* locking_clause(const sql::Select& select, const std::string& qualifier) const;
  // The same for each of a join's tables, by their names.
  std::vector<const sql::Select::Locking*> locking_clauses(const sql::Select& select, const std::vector<std::string>& qualifiers) const;
  // A join's tables read: a table under a locking clause as a locking read
  // reads it (the latest rows, less those SKIP LOCKED passes over), the
  // others from the snapshot. True when any table is locked.
  bool read_join(JoinFrom& from, const std::vector<const sql::Select::Locking*>& clauses, txn::Transaction& t);
  // The rows each locked table gave `kept` joined rows locked, and its key
  // range (from WHERE) as a locking read locks it; a row held elsewhere
  // makes the statement wait, or with NOWAIT is 3572.
  void lock_join(JoinFrom& from, const std::vector<const sql::Select::Locking*>& clauses, txn::Transaction& t,
                 const std::vector<const std::vector<const txn::Row*>*>& kept, const sql::Expr* where);
  // A locking read's rows (SELECT ... FOR UPDATE / FOR SHARE): the rows as
  // UPDATE reads them, the latest committed and the transaction's own, less
  // those SKIP LOCKED passes over; the rows `passes` keeps locked in the
  // clause's mode, and the table's keys locked from others' inserts as
  // InnoDB's next-key locks keep them, but under READ COMMITTED or SKIP
  // LOCKED. A row held elsewhere makes the statement wait (LockWaitNeeded),
  // or, with NOWAIT, is 3572.
  std::vector<txn::Row> locked_rows(const sql::Select::Locking& clause, txn::Transaction& t, const catalog::Table& table, const txn::Store::KeyRange& range,
                                    const std::function<bool(const txn::Row&)>& passes);
  // The database a [schema.]name refers to: the one named, else the current
  // one (1046 when there is none).
  std::string database_of(const std::vector<std::string>& name) const;
  // MySQL's checks on a database name: 1059, 1102, and 1044 for
  // information_schema.
  void check_database_name(const std::string& name) const;
  // character_set_database and collation_database: the current database's
  // defaults, else the server's.
  void follow_database();
  // The handshake's collation, if a session can speak it, as SET NAMES.
  void take_client_collation();
  // 1044 for anything that would change information_schema.
  void refuse_information_schema(const std::string& database) const;
  // LIMIT's and OFFSET's count: a literal, or a bound parameter (1210 for
  // one that is not a count).
  uint64_t limit_of(const sql::Expr& e) const;
  // The table a [schema.]name names: 1046, 1049 or 1146 when there is none.
  std::optional<catalog::Table> named_table(const std::vector<std::string>& name) const;
  // The types of the parameters of a statement that is not a SELECT, settled
  // into `_typing`: 1046, 1049, 1146 or 1054 for what it names that is not
  // there.
  void settle_parameters(const sql::Statement& statement);
  // The columns an INSERT gives, by index: 1054 or 1110 for one that is not
  // there or is named twice, 1136 for a row of VALUES of another count.
  std::vector<size_t> columns_given(const sql::Insert& in, const catalog::Table& table) const;
  // The collation results are reported in: character_set_results' default,
  // or the one SET NAMES ... COLLATE named; nothing when it is NULL.
  std::optional<uint16_t> results_collation() const;

  struct UserVariable {
    Value value;
    ResultType type;
  };

  const VariableRegistry& _registry;
  catalog::Catalog& _catalog;
  txn::Store& _rows;
  const dannan::contract::WallClock& _clock;
  const ProcessList& _processes;
  // The transaction under way, if any: an explicit one, or a statement's.
  std::unique_ptr<txn::Transaction> _transaction;
  // Between CommitNeeded and commit_answered(): the transaction handed over,
  // until it is taken, and how its statement ended, nothing for one that is to
  // be run again.
  std::unique_ptr<txn::Transaction> _deciding;
  std::variant<std::monostate, Outcome, SqlError> _kept;
  // The database whose drop, or new defaults, the commit awaited brings.
  struct Redefined {
    std::string name;
    bool dropped = false;
  };
  std::optional<Redefined> _redefined;
  // LAST_INSERT_ID(): the first value the last INSERT that made one made.
  uint64_t _last_insert_id = 0;
  // The transaction id a lock wait is registered for, if one is.
  std::optional<uint64_t> _waiting;
  SessionInfo _info;
  SessionVariables _variables;
  std::map<std::string, UserVariable> _user;
  std::optional<std::string> _database;
  // The prepared statements, by id: each statement, its parameters' types as
  // prepared and as the last EXECUTE left them, which of them are a LIMIT's
  // count, and the database current when it was prepared.
  struct PreparedStatement {
    sql::Statement statement;
    std::vector<ResultType> params;
    std::vector<ResultType> types;
    std::vector<bool> counts;
    std::optional<std::string> database;
  };
  std::map<uint32_t, PreparedStatement> _prepared;
  // The ids of those PREPARE named, by the name in lower case.
  std::map<std::string, uint32_t> _named;
  // Runs one with its parameters, in its own database, through run() or
  // execute().
  Outcome run_prepared(const PreparedStatement& prepared, const std::vector<Parameter>& parameters, Outcome (Session::*runs)(const sql::Statement&));
  // The one of that name; throws SqlError 1243, naming `command`.
  PreparedStatement& named(const std::string& name, const char* command);
  uint32_t _next_prepared = 1;
  // While a prepared statement runs: its parameters.
  const std::vector<Parameter>* _parameters = nullptr;
  // While a statement is prepared: SELECT types its result and stops before
  // reading any row.
  bool _describing = false;
  // With it, where its parameters' types are settled.
  ParameterTyping* _typing = nullptr;
  // While INSERT's SELECT is described or run: the types of the columns its
  // items go to, and whether a set operation joins them first. Nothing nested
  // in it has them.
  struct Carried;
  struct Into {
    std::vector<ResultType> columns;
    bool ignore = false;
    bool joined = false;
    Carried* carried = nullptr;
  };
  const Into* _into = nullptr;
  // What ON DUPLICATE KEY UPDATE reads of INSERT's SELECT. `scope` is called
  // once, the SELECT's items typed, with its tables' columns, or with none
  // when they cannot be named (GROUP BY, an aggregate, a set operation, no
  // FROM); it leaves the names its values read in `paths`, whose values each
  // row of the result then has in `rows`.
  struct Carried {
    std::function<void(const ColumnSource*)> scope;
    bool scoped = false;
    std::vector<std::vector<std::string>> paths;
    std::vector<std::vector<Value>> rows;
  };
  // Calls the scope of the INSERT the SELECT at hand feeds, if any. Throws
  // SqlError 1136 for a `width` other than the INSERT's.
  void carry_scope(const ColumnSource* columns, size_t width) const;
  // What it carries of the row `columns` stands at, and a result row's kept.
  std::vector<Value> carried_values(const ColumnSource& columns) const;
  void carry(std::vector<Value> values) const;
  // Settles the parameters of the select item at `position` by its column.
  void settle_item(const Evaluator& evaluator, const sql::Expr& item, size_t position) const;
  // A select item's type and value. Going to a column, a parameter's text its
  // numeric type has not read stays text, for the column to take or refuse; a
  // set operation joins it as its own type first, and a DECIMAL refuses it.
  ResultType item_type(Evaluator& evaluator, const sql::Expr& item, size_t position) const;
  Value item_value(Evaluator& evaluator, const sql::Expr& item) const;
  // INSERT's SELECT, described or run, its items going to the columns `given`
  // (1136 for another count), with what its ON DUPLICATE KEY UPDATE reads.
  ResultSet insert_source(const sql::Insert& in, const catalog::Table& table, const std::vector<size_t>& given, Carried& carried);
  // Whether the SELECT at hand is to fill each column's `text`: a set
  // operation's part, INSERT ... SELECT's source, a subquery being typed.
  bool _wants_text = false;
  // While a SELECT reads an information_schema view: the view.
  const View* _view = nullptr;
  // Subqueries, run for the evaluator inside the statement at hand: nested,
  // they neither end the statement's transaction nor take a new snapshot;
  // the enclosing query's columns stand behind theirs.
  class Queries : public QuerySource {
   public:
    explicit Queries(Session& session) : _session(session) {}
    std::vector<QueryColumn> query_columns(const sql::Select& query, const ColumnSource* outer) override;
    std::vector<std::vector<Value>> query_rows(const sql::Select& query, const ColumnSource* outer) override;

   private:
    Session& _session;
  };
  mutable Queries _queries{*this};
  const ColumnSource* _outer = nullptr;
  int _nested = 0;
  // A subquery's result, run nested; or, to `describe` it, its columns
  // alone, their `text` filled.
  Outcome nested_select(const sql::Select& query, const ColumnSource* outer, bool describe);
  // A query's result with its columns' `text` filled.
  ResultSet select_with_text(const sql::Select& query);
  // A select item as a result column's `text`, or its refusal there; nothing
  // when not wanted.
  TextOperand item_text(const Evaluator& evaluator, const sql::Expr& item) const;
  // The collation SET NAMES ... COLLATE named, which results are reported in
  // while character_set_results is its character set; empty otherwise.
  std::string _results_collation;
  // What the literals of the statement last parsed warned of, until it runs.
  LiteralWarnings _literals;
  bool _in_transaction = false;
  // The transaction's savepoints, oldest first: each one's name as names
  // compare, and its place in the store's transaction, none where the session
  // had not used a table yet and so had none.
  struct Savepoint {
    std::string name;
    std::optional<size_t> place;
  };
  std::vector<Savepoint> _savepoints;
  void set_savepoint(const std::string& name);
  void rollback_to(const std::string& name);
  void release_savepoint(const std::string& name);
  // Throws SqlError 1305 when there is none of the name.
  std::vector<Savepoint>::iterator find_savepoint(const std::string& name);
  // The savepoints from `first` on dropped, and what the store kept for them
  // once none needs it.
  void drop_savepoints(std::vector<Savepoint>::iterator first);
  // A transaction's isolation level and access mode, where they are not the
  // session's variables'.
  struct Characteristics {
    std::optional<std::string> isolation;
    std::optional<bool> read_only;
  };
  // What SET TRANSACTION gave the next transaction, until one opens or a
  // COMMIT or ROLLBACK passes.
  Characteristics _next;
  // The transaction under way's, fixed as it opens; empty when there is none.
  Characteristics _current;
  std::vector<Warning> _warnings;
  // The diagnostics of the statement before the one running: what SHOW
  // WARNINGS lists and @@warning_count counts.
  std::vector<Warning> _previous;
  // Where the statement running names information_schema.PROCESSLIST: warned of
  // once each, however often it is read there.
  std::set<const sql::TableRef*> _process_lists;
  // ROW_COUNT() and FOUND_ROWS(): of the statement before.
  int64_t _row_count = -1;
  uint64_t _found_rows = 0;
};

inline constexpr uint16_t er_no_db_error = 1046;
inline constexpr uint16_t er_bad_db_error = 1049;
inline constexpr uint16_t er_no_tables_used = 1096;

}  // namespace kvasir::exec
