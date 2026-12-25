//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/sql/parser.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "kvasir/sql/keywords.h"

namespace kvasir::sql {

namespace {

// Reserved words that are also functions, called with parentheses.
constexpr std::array<std::string_view, 27> reserved_functions = {
    "CHAR",         "CONVERT", "CUME_DIST",  "DATABASE", "DENSE_RANK", "FIRST_VALUE", "GROUPING", "IF",        "INSERT",
    "INTERVAL",     "LAG",     "LAST_VALUE", "LEAD",     "LEFT",       "MATCH",       "MOD",      "NTH_VALUE", "NTILE",
    "PERCENT_RANK", "RANK",    "REPEAT",     "REPLACE",  "RIGHT",      "ROW_NUMBER",  "SCHEMA",   "VALUES",    "ROW",
};

// Reserved words that are functions with or without parentheses.
constexpr std::array<std::string_view, 9> niladic_functions = {
    "CURRENT_DATE", "CURRENT_TIME", "CURRENT_TIMESTAMP", "CURRENT_USER", "LOCALTIME", "LOCALTIMESTAMP", "UTC_DATE", "UTC_TIME", "UTC_TIMESTAMP",
};

constexpr std::array<std::string_view, 5> set_scopes = {"GLOBAL", "SESSION", "LOCAL", "PERSIST", "PERSIST_ONLY"};
constexpr std::array<std::string_view, 3> variable_scopes = {"GLOBAL", "SESSION", "LOCAL"};
// Words SET takes as a value without their being an expression.
constexpr std::array<std::string_view, 5> set_keywords = {"ON", "ALL", "BINARY", "ROW", "SYSTEM"};

template <size_t N>
bool one_of(std::string_view word, const std::array<std::string_view, N>& words) noexcept {
  for (const auto w : words)
    if (same_word(word, w)) return true;
  return false;
}

ExprPtr node(ExprKind kind, size_t offset, std::string value = {}) {
  auto e = std::make_unique<Expr>();
  e->kind = kind;
  e->offset = offset;
  e->value = std::move(value);
  return e;
}

ExprPtr binary(std::string op, ExprPtr left, ExprPtr right) {
  auto e = node(ExprKind::binary, left->offset, std::move(op));
  e->args.push_back(std::move(left));
  e->args.push_back(std::move(right));
  return e;
}

ExprPtr unary(std::string op, size_t offset, ExprPtr operand) {
  auto e = node(ExprKind::unary, offset, std::move(op));
  e->args.push_back(std::move(operand));
  return e;
}

class Parser {
 public:
  Parser(std::string_view text, const ParserOptions& options) : _text(text), _options(options), _lexer(text, options.lexer) {}

  std::vector<Statement> statements() {
    if (peek().kind == TokenKind::end) throw EmptyQuery();
    std::vector<Statement> out;
    for (;;) {
      const size_t start = peek().offset;
      _placeholders.clear();
      auto statement = parse_statement();
      statement.offset = start;
      statement.length = _last_end - start;
      if (_options.placeholders) statement.text = _text;
      statement.placeholders = std::move(_placeholders);
      out.push_back(std::move(statement));
      if (symbol(";")) {
        take();
        if (peek().kind == TokenKind::end) break;
        continue;
      }
      if (peek().kind == TokenKind::end) break;
      fail(peek());
    }
    return out;
  }

 private:
  // Counts nesting while it lives.
  class Depth {
   public:
    explicit Depth(Parser& parser) : _parser(parser) {
      if (++_parser._depth > _parser._options.max_depth) _parser.fail(_parser.peek());
    }
    ~Depth() { --_parser._depth; }
    Depth(const Depth&) = delete;
    Depth& operator=(const Depth&) = delete;

   private:
    Parser& _parser;
  };

  const Token& peek(size_t n = 0) {
    while (_ahead.size() <= n) _ahead.push_back(_lexer.next());
    return _ahead[n];
  }
  Token take() {
    peek();
    Token token = std::move(_ahead.front());
    _ahead.pop_front();
    if (token.kind != TokenKind::end) _last_end = token.offset + token.length;
    return token;
  }
  [[noreturn]] void fail(const Token& token) const { throw SyntaxError(_text, token.offset, token.line); }

  bool symbol(std::string_view s, size_t n = 0) { return peek(n).kind == TokenKind::symbol && peek(n).value == s; }
  bool word(std::string_view w, size_t n = 0) { return peek(n).kind == TokenKind::word && same_word(peek(n).value, w); }
  bool name_token(size_t n = 0) { return peek(n).kind == TokenKind::quoted_identifier || (peek(n).kind == TokenKind::word && !is_reserved(peek(n).value)); }
  bool statement_ends(size_t n = 0) { return peek(n).kind == TokenKind::end || symbol(";", n); }

  void expect_symbol(std::string_view s) {
    if (!symbol(s)) fail(peek());
    take();
  }
  void expect_word(std::string_view w) {
    if (!word(w)) fail(peek());
    take();
  }
  bool accept_word(std::string_view w) {
    if (!word(w)) return false;
    take();
    return true;
  }

  // An unreserved word or a quoted identifier.
  std::string name() {
    if (!name_token()) fail(peek());
    return take().value;
  }
  // After a qualifier's dot any word is a name.
  std::string name_after_dot() {
    if (peek().kind != TokenKind::word && peek().kind != TokenKind::quoted_identifier) fail(peek());
    return take().value;
  }
  // A character set or collation: a name or a string, or BINARY, a reserved
  // word, for the binary character set.
  std::string charset_name() {
    if (peek().kind == TokenKind::string || name_token()) return take().value;
    if (word("BINARY")) {
      take();
      return "binary";
    }
    fail(peek());
  }

  // CHARACTER SET, CHAR SET or CHARSET.
  bool accept_character_set() {
    if (accept_word("CHARSET")) return true;
    if (!accept_word("CHARACTER") && !accept_word("CHAR")) return false;
    expect_word("SET");
    return true;
  }

  std::string user_variable() {
    if (symbol("@@")) {
      // `@@x` is an `@` with another where its name should be (observed).
      auto second = peek();
      ++second.offset;
      fail(second);
    }
    if (peek().kind != TokenKind::user_variable) fail(peek());
    return take().value;
  }

  Statement parse_statement() {
    Statement s;
    if (word("SELECT") || symbol("(")) {
      s.kind = Statement::Kind::select;
      s.select = parse_query();
    } else if (word("SET")) {
      s.kind = Statement::Kind::set;
      take();
      const size_t scoped = peek().kind == TokenKind::word && one_of(peek().value, set_scopes) ? 1 : 0;
      if (word("TRANSACTION", scoped) && !symbol("=", scoped + 1) && !symbol(":=", scoped + 1)) {
        parse_set_transaction(s.assignments);
      } else {
        do s.assignments.push_back(parse_assignment());
        while (symbol(",") && (take(), true));
      }
    } else if (word("USE")) {
      s.kind = Statement::Kind::use;
      take();
      s.database = name();
    } else if (word("BEGIN")) {
      s.kind = Statement::Kind::begin;
      take();
      accept_word("WORK");
    } else if (word("START")) {
      s.kind = Statement::Kind::begin;
      take();
      expect_word("TRANSACTION");
      parse_characteristics(s);
    } else if (word("COMMIT")) {
      s.kind = Statement::Kind::commit;
      take();
      if (peek().kind == TokenKind::hint) s.hint = take().value;
      accept_word("WORK");
    } else if (word("INSERT")) {
      take();
      s.kind = Statement::Kind::insert;
      parse_insert(s);
    } else if (word("REPLACE")) {
      take();
      s.kind = Statement::Kind::insert;
      s.insert.replace = true;
      parse_insert(s);
    } else if (word("UPDATE")) {
      take();
      s.kind = Statement::Kind::update;
      parse_update(s);
    } else if (word("DELETE")) {
      take();
      s.kind = Statement::Kind::delete_;
      parse_delete(s);
    } else if (word("CREATE") && (word("TABLE", 1) || word("TEMPORARY", 1))) {
      take();
      s.kind = Statement::Kind::create_table;
      if (accept_word("TEMPORARY")) {
        unsupported(s, "CREATE TEMPORARY TABLE");
      } else {
        take();  // TABLE
        parse_create_table(s);
      }
    } else if (word("CREATE")) {
      take();
      if (!accept_word("DATABASE")) expect_word("SCHEMA");
      s.kind = Statement::Kind::create_database;
      if (accept_word("IF")) {
        expect_word("NOT");
        expect_word("EXISTS");
        s.if_exists = true;
      }
      s.database = name();
      parse_database_options(s);
    } else if (word("ALTER") && (word("DATABASE", 1) || word("SCHEMA", 1))) {
      take();
      take();
      s.kind = Statement::Kind::alter_database;
      // Any unreserved word is the name, CHARSET and ENCRYPTION too.
      if (name_token()) {
        s.database = name();
      } else {
        s.unnamed = true;
      }
      if (statement_ends()) fail(peek());
      parse_database_options(s);
    } else if (word("DROP") && (word("TABLE", 1) || word("TABLES", 1) || word("TEMPORARY", 1))) {
      take();
      s.kind = Statement::Kind::drop_table;
      if (accept_word("TEMPORARY")) {
        unsupported(s, "DROP TEMPORARY TABLE");
      } else {
        take();  // TABLE or TABLES
        if (accept_word("IF")) {
          expect_word("EXISTS");
          s.if_exists = true;
        }
        do s.tables.push_back(table_name());
        while (symbol(",") && (take(), true));
        if (!accept_word("RESTRICT")) accept_word("CASCADE");
      }
    } else if (word("TRUNCATE")) {
      take();
      s.kind = Statement::Kind::truncate_table;
      accept_word("TABLE");
      s.tables.push_back(table_name());
    } else if (word("PREPARE")) {
      take();
      s.kind = Statement::Kind::prepare;
      s.prepared_name = name();
      expect_word("FROM");
      if (peek().kind == TokenKind::string) {
        s.prepared_text = take().value;
      } else {
        s.prepared_variable = user_variable();
      }
    } else if (word("EXECUTE")) {
      take();
      s.kind = Statement::Kind::execute;
      s.prepared_name = name();
      if (accept_word("USING")) {
        do s.using_variables.push_back(user_variable());
        while (symbol(",") && (take(), true));
      }
    } else if (word("DEALLOCATE") || (word("DROP") && word("PREPARE", 1))) {
      take();
      expect_word("PREPARE");
      s.kind = Statement::Kind::deallocate;
      s.prepared_name = name();
    } else if (word("DROP")) {
      take();
      if (!accept_word("DATABASE")) expect_word("SCHEMA");
      s.kind = Statement::Kind::drop_database;
      if (accept_word("IF")) {
        expect_word("EXISTS");
        s.if_exists = true;
      }
      s.database = name();
    } else if (word("SHOW") && (word("PROCESSLIST", 1) || (word("FULL", 1) && word("PROCESSLIST", 2)))) {
      take();
      s.kind = Statement::Kind::show_processlist;
      s.full = accept_word("FULL");
      take();
    } else if (word("SHOW") && (word("TABLES", 1) || word("FULL", 1))) {
      take();
      s.kind = Statement::Kind::show_tables;
      s.full = accept_word("FULL");
      expect_word("TABLES");
      if (accept_word("FROM") || accept_word("IN")) s.database = name();
      if (accept_word("LIKE")) {
        if (peek().kind != TokenKind::string) fail(peek());
        s.like = take().value;
      } else if (word("WHERE")) {
        unsupported(s, "SHOW TABLES ... WHERE");
      }
    } else if (word("SHOW") && (word("DATABASES", 1) || word("SCHEMAS", 1))) {
      take();
      take();
      s.kind = Statement::Kind::show_databases;
      if (accept_word("LIKE")) {
        if (peek().kind != TokenKind::string) fail(peek());
        s.like = take().value;
      }
    } else if (word("SHOW") && word("CREATE", 1)) {
      take();
      take();
      if (accept_word("TABLE")) {
        s.kind = Statement::Kind::show_create_table;
        s.tables.push_back(table_name());
      } else {
        if (!accept_word("DATABASE")) expect_word("SCHEMA");
        s.kind = Statement::Kind::show_create_database;
        if (accept_word("IF")) {
          expect_word("NOT");
          expect_word("EXISTS");
          s.if_exists = true;
        }
        s.database = name();
      }
    } else if (word("SHOW")) {
      s.kind = Statement::Kind::show_warnings;
      take();
      if (accept_word("COUNT")) {
        expect_symbol("(");
        expect_symbol("*");
        expect_symbol(")");
        s.count_only = true;
      }
      if (accept_word("ERRORS")) {
        s.errors_only = true;
      } else {
        expect_word("WARNINGS");
      }
      if (!s.count_only && accept_word("LIMIT")) {
        auto first = limit_value();
        if (symbol(",")) {
          take();
          s.select.offset = std::move(first);
          s.select.limit = limit_value();
        } else {
          s.select.limit = std::move(first);
        }
      }
    } else if (word("ROLLBACK")) {
      s.kind = Statement::Kind::rollback;
      take();
      accept_word("WORK");
      if (accept_word("TO")) {
        s.kind = Statement::Kind::rollback_to;
        accept_word("SAVEPOINT");
        s.savepoint_name = name();
      }
    } else if (word("SAVEPOINT")) {
      s.kind = Statement::Kind::savepoint;
      take();
      s.savepoint_name = name();
    } else if (word("RELEASE")) {
      s.kind = Statement::Kind::release_savepoint;
      take();
      expect_word("SAVEPOINT");
      s.savepoint_name = name();
    } else {
      fail(peek());
    }
    return s;
  }

  // [DEFAULT] CHARACTER SET [=] name, [DEFAULT] COLLATE [=] name and [DEFAULT]
  // ENCRYPTION [=] 'Y' | 'N', in any order and number; ALTER DATABASE's READ
  // ONLY [=] DEFAULT | 0 | 1 too.
  void parse_database_options(Statement& s) {
    using Option = DatabaseOption::Kind;
    while (!statement_ends()) {
      const bool given_default = accept_word("DEFAULT");
      if (accept_character_set()) {
        accept_equals();
        s.database_options.push_back({Option::charset, charset_name()});
      } else if (accept_word("COLLATE")) {
        accept_equals();
        s.database_options.push_back({Option::collation, charset_name()});
      } else if (accept_word("ENCRYPTION")) {
        accept_equals();
        if (peek().kind != TokenKind::string) fail(peek());
        s.database_options.push_back({Option::encryption, take().value});
      } else if (!given_default && s.kind == Statement::Kind::alter_database && accept_word("READ")) {
        expect_word("ONLY");
        accept_equals();
        s.database_options.push_back({Option::read_only, read_only_value()});
      } else {
        fail(peek());
      }
    }
  }

  std::string read_only_value() {
    if (accept_word("DEFAULT")) return "0";
    if (peek().kind != TokenKind::integer) fail(peek());
    const auto& digits = peek().value;
    const auto first = std::min(digits.find_first_not_of('0'), digits.size());
    const std::string value = first == digits.size() ? "0" : digits.substr(first);
    if (value != "0" && value != "1") fail(peek());
    take();
    return value;
  }

  // Marks the statement as valid MySQL Kvasir does not yet carry out, and
  // passes over the rest of it.
  void unsupported(Statement& s, std::string what) {
    s.unsupported = std::move(what);
    int depth = 0;
    while (peek().kind != TokenKind::end && !(depth <= 0 && symbol(";"))) {
      if (symbol("(")) ++depth;
      if (symbol(")")) --depth;
      take();
    }
  }

  // [schema.]table
  std::vector<std::string> table_name() {
    std::vector<std::string> out{name()};
    if (symbol(".")) {
      take();
      out.push_back(name_after_dot());
    }
    return out;
  }

  uint64_t number() {
    if (peek().kind != TokenKind::integer) fail(peek());
    const auto text = take().value;
    uint64_t v = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), v);
    return r.ec == std::errc() ? v : UINT64_MAX;
  }

  std::string quoted_string() {
    if (peek().kind != TokenKind::string) fail(peek());
    return take().value;
  }

  void accept_equals() {
    if (symbol("=")) take();
  }

  // INSERT after INSERT: [LOW_PRIORITY | HIGH_PRIORITY] [IGNORE] [INTO]
  // table, then [(columns)] VALUES | VALUE (row), ..., or SET column = value,
  // .... REPLACE after REPLACE the same, without HIGH_PRIORITY or IGNORE.
  void parse_insert(Statement& s) {
    auto& in = s.insert;
    const std::string verb = in.replace ? "REPLACE" : "INSERT";
    if (word("DELAYED")) return unsupported(s, verb + " DELAYED");
    if (!accept_word("LOW_PRIORITY") && !in.replace) accept_word("HIGH_PRIORITY");
    if (in.replace && word("IGNORE")) fail(peek());
    if (!in.replace) in.ignore = accept_word("IGNORE");
    accept_word("INTO");
    in.table = table_name();
    if (word("PARTITION")) return unsupported(s, "INSERT ... PARTITION");
    if (accept_word("SET")) {
      in.has_columns = true;
      in.rows.emplace_back();
      do {
        in.columns.push_back(name());
        if (!symbol("=") && !symbol(":=")) fail(peek());
        take();
        in.rows.back().push_back(insert_value());
      } while (symbol(",") && (take(), true));
    } else {
      if (symbol("(") && !word("SELECT", 1) && !symbol("(", 1)) {
        take();
        in.has_columns = true;
        if (!symbol(")")) {
          do in.columns.push_back(name());
          while (symbol(",") && (take(), true));
        }
        expect_symbol(")");
      }
      if (word("TABLE")) return unsupported(s, verb + " ... TABLE");
      if (word("SELECT") || symbol("(")) {
        in.select = std::make_unique<Select>(parse_query());
      } else {
        if (!accept_word("VALUES")) expect_word("VALUE");
        do {
          expect_symbol("(");
          in.rows.emplace_back();
          if (!symbol(")")) {
            do in.rows.back().push_back(insert_value());
            while (symbol(",") && (take(), true));
          }
          expect_symbol(")");
        } while (symbol(",") && (take(), true));
      }
    }
    if (in.replace) return;
    if (accept_word("AS")) {
      in.row_alias = name();
      if (symbol("(")) {
        take();
        do in.row_alias_columns.push_back(name());
        while (symbol(",") && (take(), true));
        expect_symbol(")");
      }
    }
    if (accept_word("ON")) {
      expect_word("DUPLICATE");
      expect_word("KEY");
      expect_word("UPDATE");
      do {
        std::vector<std::string> column{name()};
        while (symbol(".") && column.size() < 3) {
          take();
          column.push_back(name_after_dot());
        }
        if (!symbol("=") && !symbol(":=")) fail(peek());
        take();
        in.on_duplicate.emplace_back(std::move(column), insert_value());
      } while (symbol(",") && (take(), true));
    }
  }

  // UPDATE after UPDATE: [LOW_PRIORITY] table [[AS] alias] SET ... then
  // WHERE, ORDER BY and LIMIT.
  void parse_update(Statement& s) {
    auto& c = s.change;
    accept_word("LOW_PRIORITY");
    if (word("IGNORE")) return unsupported(s, "UPDATE IGNORE");
    // One table, or table references (multiple-table UPDATE).
    std::vector<TableRef> refs;
    do refs.push_back(parse_reference());
    while (symbol(",") && (take(), true));
    if (refs.size() == 1 && !refs[0].is_join())
      c.table = std::move(refs[0]);
    else
      c.from = std::move(refs);
    expect_word("SET");
    do {
      std::vector<std::string> column{name()};
      while (symbol(".") && column.size() < 3) {
        take();
        column.push_back(name_after_dot());
      }
      if (!symbol("=") && !symbol(":=")) fail(peek());
      take();
      c.set.emplace_back(std::move(column), insert_value());
    } while (symbol(",") && (take(), true));
    parse_change_tail(c);
  }

  // DELETE after DELETE: [LOW_PRIORITY] [QUICK] FROM table [[AS] alias],
  // then WHERE, ORDER BY and LIMIT.
  void parse_delete(Statement& s) {
    auto& c = s.change;
    for (bool more = true; more;) more = accept_word("LOW_PRIORITY") || accept_word("QUICK");
    if (word("IGNORE")) return unsupported(s, "DELETE IGNORE");
    // DELETE targets FROM references [WHERE]: the tables to delete from
    // named before FROM.
    if (!word("FROM")) {
      do c.targets.push_back(parse_target());
      while (symbol(",") && (take(), true));
      expect_word("FROM");
      parse_multiple_delete(c);
      return;
    }
    take();  // FROM
    // DELETE FROM targets USING references [WHERE]: a target list, or one
    // target with `.*`, before USING.
    size_t k = 1;
    while (symbol(".", k) && !symbol("*", k + 1)) k += 2;
    if (symbol(",", k) || word("USING", k) || symbol(".", k)) {
      do c.targets.push_back(parse_target());
      while (symbol(",") && (take(), true));
      expect_word("USING");
      parse_multiple_delete(c);
      return;
    }
    c.table = parse_table();
    parse_change_tail(c);
  }

  // A table a multiple-table DELETE deletes from: [schema.]name[.*].
  std::vector<std::string> parse_target() {
    std::vector<std::string> target{name()};
    while (symbol(".")) {
      take();
      if (symbol("*")) {
        take();
        break;
      }
      target.push_back(name_after_dot());
    }
    return target;
  }

  // A multiple-table DELETE's references and WHERE; it takes no ORDER BY or
  // LIMIT (observed: 1064).
  void parse_multiple_delete(Change& c) {
    do c.from.push_back(parse_reference());
    while (symbol(",") && (take(), true));
    if (accept_word("WHERE")) c.where = expression();
  }

  void parse_change_tail(Change& c) {
    if (accept_word("WHERE")) c.where = expression();
    if (accept_word("ORDER")) {
      expect_word("BY");
      do {
        OrderItem item;
        item.expr = expression();
        if (accept_word("DESC")) {
          item.descending = true;
        } else {
          accept_word("ASC");
        }
        c.order.push_back(std::move(item));
      } while (symbol(",") && (take(), true));
    }
    if (accept_word("LIMIT")) c.limit = limit_value();
  }

  // A value in INSERT or UPDATE: an expression, or DEFAULT (DEFAULT(column)
  // is a function).
  ExprPtr insert_value() {
    if (word("DEFAULT") && !symbol("(", 1)) return node(ExprKind::default_value, take().offset, "DEFAULT");
    return expression();
  }

  // CREATE TABLE after TABLE: the manual's create_definition list and
  // table_options, as far as Kvasir carries them out.
  void parse_create_table(Statement& s) {
    auto& t = s.create_table;
    if (accept_word("IF")) {
      expect_word("NOT");
      expect_word("EXISTS");
      t.if_not_exists = true;
    }
    t.name = table_name();
    if (word("LIKE") || (symbol("(") && word("LIKE", 1))) return unsupported(s, "CREATE TABLE ... LIKE");
    if (word("AS") || word("SELECT") || word("IGNORE") || word("REPLACE") || (symbol("(") && word("SELECT", 1)))
      return unsupported(s, "CREATE TABLE ... SELECT");
    expect_symbol("(");
    do {
      table_element(s);
      if (!s.unsupported.empty()) return;
    } while (symbol(",") && (take(), true));
    expect_symbol(")");
    table_options(s);
  }

  void table_element(Statement& s) {
    auto& t = s.create_table;
    std::string constraint;
    bool named_constraint = false;
    if (accept_word("CONSTRAINT")) {
      named_constraint = true;
      if (name_token()) constraint = take().value;
      if (!word("PRIMARY") && !word("UNIQUE") && !word("FOREIGN") && !word("CHECK")) fail(peek());
    }
    if (word("CHECK")) return unsupported(s, "CHECK");
    if (word("FOREIGN")) return unsupported(s, "FOREIGN KEY");
    if (word("FULLTEXT")) return unsupported(s, "FULLTEXT");
    if (word("SPATIAL")) return unsupported(s, "SPATIAL");
    KeySpec key;
    key.position = t.columns.size();
    if (accept_word("PRIMARY")) {
      expect_word("KEY");
      key.kind = KeySpec::Kind::primary;
    } else if (accept_word("UNIQUE")) {
      if (!accept_word("INDEX")) accept_word("KEY");
      key.kind = KeySpec::Kind::unique;
      key.name = constraint;
    } else if (!named_constraint && (accept_word("INDEX") || accept_word("KEY"))) {
      key.kind = KeySpec::Kind::index;
    } else {
      return column_definition(s);
    }
    if (name_token()) {
      const auto n = take().value;
      if (key.kind != KeySpec::Kind::primary) key.name = n;
    }
    index_type();
    expect_symbol("(");
    do {
      if (symbol("(")) return unsupported(s, "functional key parts");
      KeyPart part;
      part.column = name();
      if (symbol("(")) {
        take();
        part.prefix = number();
        expect_symbol(")");
      }
      if (accept_word("DESC")) {
        part.descending = true;
      } else {
        accept_word("ASC");
      }
      key.parts.push_back(std::move(part));
    } while (symbol(",") && (take(), true));
    expect_symbol(")");
    while (!symbol(",") && !symbol(")")) {
      if (accept_word("COMMENT")) {
        key.comment = quoted_string();
      } else if (word("USING") || word("TYPE")) {
        index_type();
      } else if (word("KEY_BLOCK_SIZE") || word("VISIBLE") || word("INVISIBLE") || word("WITH") || word("ENGINE_ATTRIBUTE") ||
                 word("SECONDARY_ENGINE_ATTRIBUTE")) {
        return unsupported(s, "index option " + upper(peek().value));
      } else {
        fail(peek());
      }
    }
    t.keys.push_back(std::move(key));
  }

  // USING BTREE or HASH: InnoDB's indexes are B-trees whichever is named.
  void index_type() {
    if (!accept_word("USING") && !accept_word("TYPE")) return;
    if (!accept_word("BTREE")) expect_word("HASH");
  }

  void column_definition(Statement& s) {
    ColumnSpec c;
    c.name = name();
    data_type(s, c);
    if (!s.unsupported.empty()) return;
    while (!symbol(",") && !symbol(")")) {
      if (accept_word("NOT")) {
        expect_word("NULL");
        c.nullable = false;
      } else if (accept_word("NULL")) {
        c.nullable = true;
      } else if (accept_word("DEFAULT")) {
        if (symbol("(")) return unsupported(s, "DEFAULT (expression)");
        c.default_value = default_value();
      } else if (accept_word("AUTO_INCREMENT")) {
        c.auto_increment = true;
      } else if (accept_word("UNIQUE")) {
        accept_word("KEY");
        c.unique = true;
      } else if (accept_word("PRIMARY")) {
        expect_word("KEY");
        c.primary = true;
      } else if (accept_word("KEY")) {
        c.primary = true;
      } else if (accept_word("COMMENT")) {
        c.comment = quoted_string();
      } else if (word("COLLATE")) {
        if (!c.type.collation.empty()) throw SyntaxError(_text, peek().offset, peek().line, "Multiple COLLATE clauses");
        take();
        c.type.collation = charset_name();
      } else if (accept_word("SERIAL")) {
        expect_word("DEFAULT");
        expect_word("VALUE");
        c.nullable = false;
        c.auto_increment = true;
        c.unique = true;
      } else if (word("CHECK") || word("CONSTRAINT")) {
        return unsupported(s, "CHECK");
      } else if (word("REFERENCES")) {
        return unsupported(s, "REFERENCES");
      } else if (word("AS") || word("GENERATED")) {
        return unsupported(s, "generated columns");
      } else if (word("ON") && word("UPDATE", 1)) {
        // ON UPDATE CURRENT_TIMESTAMP[(n)], or NOW, LOCALTIME and
        // LOCALTIMESTAMP: the call, read as a DEFAULT's is.
        take();
        take();
        if (peek().kind != TokenKind::word || !(one_of(peek().value, niladic_functions) || word("NOW"))) fail(peek());
        c.on_update = default_value();
      } else if (word("VISIBLE") || word("INVISIBLE") || word("COLUMN_FORMAT") || word("STORAGE") || word("ENGINE_ATTRIBUTE") ||
                 word("SECONDARY_ENGINE_ATTRIBUTE") || word("SRID")) {
        return unsupported(s, "column attribute " + upper(peek().value));
      } else {
        fail(peek());
      }
    }
    s.create_table.columns.push_back(std::move(c));
  }

  // DEFAULT's value: a literal, signed or not, NULL, TRUE or FALSE, or one of
  // the time functions (which only a temporal column takes).
  ExprPtr default_value() {
    std::vector<Token> signs;
    while (symbol("-") || symbol("+")) signs.push_back(take());
    const auto kind = peek().kind;
    const bool literal = kind == TokenKind::integer || kind == TokenKind::decimal || kind == TokenKind::floating || kind == TokenKind::string ||
                         kind == TokenKind::national_string || kind == TokenKind::hex || kind == TokenKind::bits ||
                         (kind == TokenKind::word && (word("NULL") || word("TRUE") || word("FALSE") || peek().value.starts_with("_")));
    ExprPtr e;
    if (literal) {
      e = primary();
    } else if (signs.empty() && kind == TokenKind::word && (one_of(peek().value, niladic_functions) || word("NOW"))) {
      e = node(ExprKind::call, peek().offset, upper(take().value));
      if (symbol("(")) {
        take();
        if (!symbol(")")) e->args.push_back(primary());
        expect_symbol(")");
      }
      return e;
    } else {
      fail(peek());
    }
    for (auto it = signs.rbegin(); it != signs.rend(); ++it)
      if (it->value == "-") e = unary("-", it->offset, std::move(e));
    return e;
  }

  std::optional<uint64_t> length() {
    if (!symbol("(")) return std::nullopt;
    take();
    const auto n = number();
    expect_symbol(")");
    return n;
  }

  // (M), (M,D) or nothing.
  void precision(DataType& t, bool scale_required = false) {
    if (!symbol("(")) return;
    take();
    t.length = number();
    if (scale_required || symbol(",")) {
      expect_symbol(",");
      t.scale = number();
    }
    expect_symbol(")");
  }

  void numeric_attributes(DataType& t) {
    for (;;) {
      if (accept_word("UNSIGNED")) {
        t.is_unsigned = true;
      } else if (accept_word("SIGNED")) {
      } else if (accept_word("ZEROFILL")) {
        t.zerofill = true;
      } else {
        return;
      }
    }
  }

  // One character set, which NATIONAL has given already, and one BINARY, in
  // either order.
  void string_attributes(DataType& t) {
    using From = DataType::CharsetFrom;
    t.binary_attribute = accept_word("BINARY");
    if (t.charset_from != From::national) {
      if (accept_character_set()) {
        t.charset = charset_name();
      } else if (accept_word("ASCII")) {
        t.charset = "latin1";
        t.charset_from = From::ascii;
        t.binary_first = t.binary_attribute;
      } else if (accept_word("UNICODE")) {
        t.charset = "ucs2";
        t.charset_from = From::unicode;
        t.binary_first = t.binary_attribute;
      }
    }
    if (!t.binary_attribute) t.binary_attribute = accept_word("BINARY");
  }

  // The manual's data types; the ones Kvasir does not yet hold are marked.
  void data_type(Statement& s, ColumnSpec& c) {
    if (peek().kind != TokenKind::word) fail(peek());
    auto& t = c.type;
    const std::string w = upper(peek().value);
    const auto integer = [&](const char* type_name) {
      take();
      t.name = type_name;
      t.length = length();
      numeric_attributes(t);
    };
    if (w == "TINYINT" || w == "INT1") return integer("TINYINT");
    if (w == "SMALLINT" || w == "INT2") return integer("SMALLINT");
    if (w == "MEDIUMINT" || w == "INT3" || w == "MIDDLEINT") return integer("MEDIUMINT");
    if (w == "INT" || w == "INTEGER" || w == "INT4") return integer("INT");
    if (w == "BIGINT" || w == "INT8") return integer("BIGINT");
    if (w == "BOOL" || w == "BOOLEAN") {
      take();
      t.name = "BOOL";
      return;
    }
    if (w == "SERIAL") {
      take();
      t.name = "BIGINT";
      t.is_unsigned = true;
      c.nullable = false;
      c.auto_increment = true;
      c.unique = true;
      return;
    }
    if (w == "DECIMAL" || w == "DEC" || w == "NUMERIC" || w == "FIXED") {
      take();
      t.name = "DECIMAL";
      precision(t);
      numeric_attributes(t);
      return;
    }
    if (w == "FLOAT" || w == "FLOAT4") {
      take();
      t.name = "FLOAT";
      precision(t);
      numeric_attributes(t);
      return;
    }
    if (w == "DOUBLE" || w == "FLOAT8" || w == "REAL") {
      take();
      if (w == "DOUBLE") accept_word("PRECISION");
      t.name = "DOUBLE";
      precision(t, true);
      numeric_attributes(t);
      return;
    }
    const auto text = [&](const char* type_name, bool length_required) {
      t.name = type_name;
      if (length_required && !symbol("(")) fail(peek());
      t.length = length();
      string_attributes(t);
    };
    if (w == "NATIONAL" || w == "NCHAR" || w == "NVARCHAR") {
      take();
      t.charset = "utf8mb3";
      t.charset_from = DataType::CharsetFrom::national;
      if (w == "NVARCHAR") return text("VARCHAR", true);
      if (w == "NATIONAL") {
        if (accept_word("VARCHAR")) return text("VARCHAR", true);
        if (!accept_word("CHAR")) expect_word("CHARACTER");
      }
      if (accept_word("VARCHAR") || accept_word("VARYING")) return text("VARCHAR", true);
      return text("CHAR", false);
    }
    if (w == "CHAR" || w == "CHARACTER") {
      take();
      if (accept_word("VARYING")) return text("VARCHAR", true);
      return text("CHAR", false);
    }
    if (w == "VARCHAR" || w == "VARCHARACTER") {
      take();
      return text("VARCHAR", true);
    }
    if (w == "BINARY" || w == "VARBINARY") {
      take();
      t.name = w;
      if (w == "VARBINARY" && !symbol("(")) fail(peek());
      t.length = length();
      return;
    }
    if (w == "TEXT" || w == "BLOB") {
      take();
      t.name = w;
      t.length = length();
      if (w == "TEXT") string_attributes(t);
      return;
    }
    if (w == "TINYTEXT" || w == "MEDIUMTEXT" || w == "LONGTEXT") {
      take();
      t.name = w;
      string_attributes(t);
      return;
    }
    if (w == "TINYBLOB" || w == "MEDIUMBLOB" || w == "LONGBLOB") {
      take();
      t.name = w;
      return;
    }
    if (w == "LONG") {
      take();
      if (accept_word("VARBINARY")) {
        t.name = "MEDIUMBLOB";
        return;
      }
      accept_word("VARCHAR");
      t.name = "MEDIUMTEXT";
      string_attributes(t);
      return;
    }
    // DATE, YEAR[(4)], and TIME, DATETIME and TIMESTAMP with their
    // fractional seconds' digits.
    if (w == "DATE" || w == "TIME" || w == "DATETIME" || w == "TIMESTAMP" || w == "YEAR") {
      take();
      t.name = w;
      if (w != "DATE") t.length = length();
      return;
    }
    static constexpr std::array<std::string_view, 14> later = {"BIT",
                                                               "ENUM",
                                                               "SET",
                                                               "JSON",
                                                               "GEOMETRY",
                                                               "POINT",
                                                               "LINESTRING",
                                                               "POLYGON",
                                                               "MULTIPOINT",
                                                               "MULTILINESTRING",
                                                               "MULTIPOLYGON",
                                                               "GEOMETRYCOLLECTION",
                                                               "GEOMCOLLECTION",
                                                               "VECTOR"};
    if (one_of(w, later)) return unsupported(s, "the " + w + " type");
    fail(peek());
  }

  // CREATE TABLE's table_options, with or without commas between them.
  void table_options(Statement& s) {
    auto& t = s.create_table;
    static constexpr std::array<std::string_view, 25> later = {"ROW_FORMAT",
                                                               "AVG_ROW_LENGTH",
                                                               "CHECKSUM",
                                                               "COMPRESSION",
                                                               "CONNECTION",
                                                               "DATA",
                                                               "INDEX",
                                                               "DELAY_KEY_WRITE",
                                                               "ENCRYPTION",
                                                               "INSERT_METHOD",
                                                               "KEY_BLOCK_SIZE",
                                                               "MAX_ROWS",
                                                               "MIN_ROWS",
                                                               "PACK_KEYS",
                                                               "PASSWORD",
                                                               "STATS_AUTO_RECALC",
                                                               "STATS_PERSISTENT",
                                                               "STATS_SAMPLE_PAGES",
                                                               "TABLESPACE",
                                                               "UNION",
                                                               "ENGINE_ATTRIBUTE",
                                                               "SECONDARY_ENGINE",
                                                               "SECONDARY_ENGINE_ATTRIBUTE",
                                                               "AUTOEXTEND_SIZE",
                                                               "START"};
    while (!statement_ends()) {
      if (symbol(",")) take();
      if (accept_word("ENGINE") || accept_word("TYPE")) {
        accept_equals();
        if (peek().kind != TokenKind::string && !name_token()) fail(peek());
        t.engine = take().value;
        continue;
      }
      if (word("AS") || word("SELECT") || word("IGNORE") || word("REPLACE") || (symbol("(") && word("SELECT", 1)))
        return unsupported(s, "CREATE TABLE ... SELECT");
      if (word("PARTITION")) return unsupported(s, "PARTITION BY");
      if (accept_word("AUTO_INCREMENT")) {
        accept_equals();
        t.auto_increment = number();
        continue;
      }
      if (accept_word("COMMENT")) {
        accept_equals();
        t.comment = quoted_string();
        continue;
      }
      const bool given_default = accept_word("DEFAULT");
      if (accept_character_set()) {
        accept_equals();
        t.charset_options.push_back({DatabaseOption::Kind::charset, charset_name()});
      } else if (accept_word("COLLATE")) {
        accept_equals();
        t.charset_options.push_back({DatabaseOption::Kind::collation, charset_name()});
      } else if (!given_default && peek().kind == TokenKind::word && one_of(peek().value, later)) {
        return unsupported(s, "table option " + upper(peek().value));
      } else {
        fail(peek());
      }
    }
  }

  // SET [scope] TRANSACTION, as assignments to the variables that hold what it
  // names.
  void parse_set_transaction(std::vector<Assignment>& out) {
    std::string scope;
    if (!word("TRANSACTION")) scope = upper(take().value);
    take();
    bool level = false, access = false;
    do {
      const auto offset = peek().offset;
      std::string value;
      const bool isolation = !level && accept_word("ISOLATION");
      if (isolation) {
        expect_word("LEVEL");
        level = true;
        if (accept_word("SERIALIZABLE")) {
          value = "SERIALIZABLE";
        } else if (accept_word("REPEATABLE")) {
          expect_word("READ");
          value = "REPEATABLE-READ";
        } else {
          expect_word("READ");
          const bool committed = accept_word("COMMITTED");
          if (!committed) expect_word("UNCOMMITTED");
          value = committed ? "READ-COMMITTED" : "READ-UNCOMMITTED";
        }
      } else if (!access && accept_word("READ")) {
        access = true;
        const bool only = accept_word("ONLY");
        if (!only) expect_word("WRITE");
        value = only ? "ON" : "OFF";
      } else {
        fail(peek());
      }
      Assignment a;
      a.scope = scope;
      a.name = isolation ? "transaction_isolation" : "transaction_read_only";
      a.next_transaction = scope.empty();
      a.value = node(ExprKind::keyword_value, offset, std::move(value));
      out.push_back(std::move(a));
    } while (!(level && access) && symbol(",") && (take(), true));
  }

  void parse_characteristics(Statement& s) {
    if (statement_ends()) return;
    bool conflicting = false;
    do {
      if (accept_word("WITH")) {
        expect_word("CONSISTENT");
        expect_word("SNAPSHOT");
        s.consistent_snapshot = true;
      } else if (accept_word("READ")) {
        const bool only = accept_word("ONLY");
        if (!only) expect_word("WRITE");
        conflicting = conflicting || s.read_only == !only;
        s.read_only = only;
      } else {
        fail(peek());
      }
    } while (symbol(",") && (take(), true));
    // Refused where the statement ends (observed).
    if (conflicting) fail(peek());
  }

  Select parse_select() {
    Select select;
    take();  // SELECT
    if (peek().kind == TokenKind::hint) select.hint = take().value;
    if (accept_word("DISTINCT") || accept_word("DISTINCTROW")) {
      select.distinct = true;
    } else {
      accept_word("ALL");
    }
    do select.items.push_back(parse_item());
    while (symbol(",") && (take(), true));

    if (accept_word("FROM")) {
      if (accept_word("DUAL")) {
        select.from_dual = true;
      } else {
        do select.from.push_back(parse_reference());
        while (symbol(",") && (take(), true));
      }
    }
    if (accept_word("WHERE")) select.where = expression();
    if (accept_word("GROUP")) {
      expect_word("BY");
      do select.group_by.push_back(expression());
      while (symbol(",") && (take(), true));
      if (word("WITH") && word("ROLLUP", 1)) {
        take();
        take();
        select.with_rollup = true;
      }
    }
    if (accept_word("HAVING")) select.having = expression();
    order_and_limit(select);
    // FOR UPDATE | FOR SHARE [OF table, ...] [NOWAIT | SKIP LOCKED], any
    // number; LOCK IN SHARE MODE takes neither.
    for (;;) {
      Select::Locking l;
      if (word("FOR") && (word("UPDATE", 1) || word("SHARE", 1))) {
        take();
        l.exclusive = word("UPDATE");
        take();
        if (accept_word("OF")) {
          do l.of.push_back(name());
          while (symbol(",") && (take(), true));
        }
        if (accept_word("NOWAIT")) {
          l.wait = Select::Locking::Wait::nowait;
        } else if (word("SKIP") && word("LOCKED", 1)) {
          take();
          take();
          l.wait = Select::Locking::Wait::skip_locked;
        }
      } else if (word("LOCK") && word("IN", 1)) {
        take();
        take();
        expect_word("SHARE");
        expect_word("MODE");
      } else {
        break;
      }
      select.locking.push_back(std::move(l));
    }
    return select;
  }

  // [ORDER BY item [ASC | DESC], ...] [LIMIT [offset,] count | LIMIT count
  // OFFSET offset].
  void order_and_limit(Select& select) {
    if (accept_word("ORDER")) {
      expect_word("BY");
      do {
        OrderItem item;
        item.expr = expression();
        if (accept_word("DESC")) {
          item.descending = true;
        } else {
          accept_word("ASC");
        }
        select.order.push_back(std::move(item));
      } while (symbol(",") && (take(), true));
    }
    if (accept_word("LIMIT")) {
      auto first = limit_value();
      if (symbol(",")) {
        take();
        select.offset = std::move(first);
        select.limit = limit_value();
      } else {
        select.limit = std::move(first);
        if (accept_word("OFFSET")) select.offset = limit_value();
      }
    }
  }

  // A query (the manual's "Set Operations"): SELECTs and parenthesised
  // queries joined by UNION, EXCEPT and INTERSECT (INTERSECT binding first,
  // the rest left to right), then ORDER BY and LIMIT over the whole. A
  // SELECT that is not the last may have neither (observed: 1064 at the
  // operator after it); the last one's are the whole query's.
  Select parse_query() {
    struct Part {
      Select select;
      bool parenthesised = false;
    };
    using Op = Select::SetOperation::Op;
    std::vector<Part> parts;
    std::vector<std::pair<Op, bool>> ops;
    const auto primary = [&] {
      Part p;
      if (symbol("(")) {
        take();
        p.select = parse_query();
        expect_symbol(")");
        p.parenthesised = true;
      } else if (word("SELECT")) {
        p.select = parse_select();
      } else {
        fail(peek());
      }
      parts.push_back(std::move(p));
    };
    primary();
    while (word("UNION") || word("EXCEPT") || word("INTERSECT")) {
      const auto& last = parts.back();
      if (!last.parenthesised && (!last.select.order.empty() || last.select.limit)) fail(peek());
      const auto op = upper(take().value);
      bool all = false;
      if (accept_word("ALL")) {
        all = true;
      } else {
        accept_word("DISTINCT");
      }
      ops.emplace_back(op == "UNION" ? Op::union_ : op == "EXCEPT" ? Op::except : Op::intersect, all);
      primary();
    }
    if (ops.empty()) {
      auto only = std::move(parts.front());
      if (!only.parenthesised || !(word("ORDER") || word("LIMIT"))) return std::move(only.select);
      Select whole;
      whole.set = std::make_shared<Select::SetOperation>();
      whole.set->left = std::move(only.select);
      order_and_limit(whole);
      return whole;
    }
    // The whole query's ORDER BY and LIMIT: the last SELECT's, or written
    // after the last parenthesised part.
    Select whole;
    if (!parts.back().parenthesised) {
      auto& last = parts.back().select;
      whole.order = std::move(last.order);
      whole.limit = std::move(last.limit);
      whole.offset = std::move(last.offset);
      last.order.clear();
    } else {
      order_and_limit(whole);
    }
    const auto joined = [](Op op, bool all, Select left, Select right) {
      Select s;
      s.set = std::make_shared<Select::SetOperation>();
      s.set->op = op;
      s.set->all = all;
      s.set->left = std::move(left);
      s.set->right = std::move(right);
      return s;
    };
    // INTERSECT first, then UNION and EXCEPT left to right.
    std::vector<Select> terms;
    std::vector<std::pair<Op, bool>> term_ops;
    terms.push_back(std::move(parts[0].select));
    for (size_t i = 0; i < ops.size(); ++i) {
      if (ops[i].first == Op::intersect) {
        terms.back() = joined(Op::intersect, ops[i].second, std::move(terms.back()), std::move(parts[i + 1].select));
      } else {
        term_ops.push_back(ops[i]);
        terms.push_back(std::move(parts[i + 1].select));
      }
    }
    Select tree = std::move(terms[0]);
    for (size_t i = 0; i < term_ops.size(); ++i) tree = joined(term_ops[i].first, term_ops[i].second, std::move(tree), std::move(terms[i + 1]));
    whole.set = std::move(tree.set);
    return whole;
  }

  // ( query ): a parenthesised query as a whole, its own ORDER BY and LIMIT
  // inside.
  Select parse_query_in_parentheses() {
    expect_symbol("(");
    auto query = parse_query();
    expect_symbol(")");
    return query;
  }

  ExprPtr limit_value() {
    const auto kind = peek().kind;
    const auto offset = peek().offset;
    if (kind == TokenKind::integer) return node(ExprKind::integer, offset, take().value);
    if (kind == TokenKind::placeholder) return placeholder();
    fail(peek());
  }

  // A prepared statement's parameter; a syntax error anywhere else.
  ExprPtr placeholder() {
    if (!_options.placeholders) fail(peek());
    const auto offset = take().offset;
    _placeholders.push_back(offset);
    return node(ExprKind::placeholder, offset, std::to_string(_placeholders.size() - 1));
  }

  SelectItem parse_item() {
    SelectItem item;
    const size_t start = peek().offset;
    if (symbol("*")) {
      take();
      item.star = true;
      item.text = "*";
      return item;
    }
    // name.*, name.name.*
    for (size_t i = 0; (peek(i).kind == TokenKind::word || peek(i).kind == TokenKind::quoted_identifier) && symbol(".", i + 1); i += 2) {
      if (!symbol("*", i + 2)) continue;
      if (!name_token(0)) fail(peek());
      for (size_t k = 0; k <= i; k += 2) {
        item.star_path.push_back(take().value);
        take();  // .
      }
      take();  // *
      item.star = true;
      item.text = std::string(_text.substr(start, _last_end - start));
      return item;
    }
    item.expr = expression();
    item.text = std::string(_text.substr(start, _last_end - start));
    if (accept_word("AS")) {
      if (peek().kind != TokenKind::string && !name_token()) fail(peek());
      item.has_alias = true;
      item.alias = take().value;
    } else if (peek().kind == TokenKind::string || name_token()) {
      item.has_alias = true;
      item.alias = take().value;
    }
    return item;
  }

  // A table reference, joins and all (the manual's "JOIN Clause"): joins
  // bind left to right and tighter than a comma; INNER and CROSS JOIN and
  // STRAIGHT_JOIN may go without ON; LEFT and RIGHT [OUTER] JOIN need ON or
  // USING, and their right side may itself be a join waiting on it; NATURAL
  // takes neither.
  TableRef parse_reference() {
    auto ref = parse_factor();
    while (joins_next()) ref = parse_join(std::move(ref));
    return ref;
  }

  bool joins_next() { return word("JOIN") || word("INNER") || word("CROSS") || word("STRAIGHT_JOIN") || word("LEFT") || word("RIGHT") || word("NATURAL"); }

  TableRef parse_join(TableRef left) {
    using Join = TableRef::Join;
    TableRef join;
    if (accept_word("NATURAL")) {
      join.natural = true;
      join.join = Join::inner;
      if (accept_word("LEFT")) {
        join.join = Join::left;
        accept_word("OUTER");
      } else if (accept_word("RIGHT")) {
        join.join = Join::right;
        accept_word("OUTER");
      } else {
        accept_word("INNER");
      }
      expect_word("JOIN");
    } else if (accept_word("STRAIGHT_JOIN")) {
      join.join = Join::straight;
    } else if (word("LEFT") || word("RIGHT")) {
      join.join = word("LEFT") ? Join::left : Join::right;
      take();
      accept_word("OUTER");
      expect_word("JOIN");
    } else {
      join.join = Join::inner;
      if (accept_word("CROSS")) {
        join.join = Join::cross;
      } else {
        accept_word("INNER");
      }
      expect_word("JOIN");
    }
    join.left = std::make_unique<TableRef>(std::move(left));
    auto right = parse_factor();
    const bool outer = join.join == Join::left || join.join == Join::right;
    // An outer join's right side runs on through joins until its own ON.
    if (outer && !join.natural)
      while (joins_next()) right = parse_join(std::move(right));
    join.right = std::make_unique<TableRef>(std::move(right));
    if (join.natural) return join;
    if (accept_word("ON")) {
      join.on = expression();
    } else if (accept_word("USING")) {
      join.has_using = true;
      expect_symbol("(");
      do join.using_columns.push_back(name());
      while (symbol(",") && (take(), true));
      expect_symbol(")");
    } else if (outer) {
      fail(peek());
    }
    return join;
  }

  // A table, or table references in parentheses (a comma list in them is a
  // chain of comma joins).
  TableRef parse_factor() {
    if (!symbol("(")) return parse_table();
    // A derived table: ( query ) [AS] alias.
    if (word("SELECT", 1) || (symbol("(", 1) && word("SELECT", 2))) {
      TableRef derived;
      derived.derived = std::make_shared<Select>(parse_query_in_parentheses());
      if (accept_word("AS")) {
        derived.alias = name();
      } else if (name_token()) {
        derived.alias = take().value;
      }
      return derived;
    }
    take();
    auto ref = parse_reference();
    while (symbol(",")) {
      take();
      TableRef comma;
      comma.join = TableRef::Join::comma;
      comma.left = std::make_unique<TableRef>(std::move(ref));
      comma.right = std::make_unique<TableRef>(parse_reference());
      ref = std::move(comma);
    }
    expect_symbol(")");
    return ref;
  }

  TableRef parse_table() {
    TableRef table;
    table.name.push_back(name());
    if (symbol(".")) {
      take();
      table.name.push_back(name_after_dot());
    }
    if (accept_word("AS")) {
      table.alias = name();
    } else if (name_token()) {
      table.alias = take().value;
    }
    return table;
  }

  Assignment parse_assignment() {
    Assignment a;
    const bool assigns = symbol("=", 1) || symbol(":=", 1);
    if (word("NAMES") && !assigns) {
      take();
      a.target = Assignment::Target::names;
      if (accept_word("DEFAULT")) {
        a.use_default = true;
      } else {
        a.charset = charset_name();
        if (accept_word("COLLATE")) a.collation = charset_name();
      }
      return a;
    }
    if (word("CHARACTER") || word("CHAR") || (word("CHARSET") && !assigns)) {
      // CHARACTER and CHAR are reserved, so SET must follow.
      accept_character_set();
      a.target = Assignment::Target::character_set;
      if (accept_word("DEFAULT")) {
        a.use_default = true;
      } else {
        a.charset = charset_name();
      }
      return a;
    }
    if (peek().kind == TokenKind::user_variable) {
      a.target = Assignment::Target::user_variable;
      a.name = take().value;
    } else {
      a.target = Assignment::Target::system_variable;
      if (peek().kind == TokenKind::word && one_of(peek().value, set_scopes) &&
          (peek(1).kind == TokenKind::word || peek(1).kind == TokenKind::quoted_identifier)) {
        a.scope = upper(take().value);
        a.name = name();
      } else if (symbol("@@")) {
        take();
        if (peek().kind == TokenKind::word && one_of(peek().value, variable_scopes) && symbol(".", 1)) {
          a.scope = upper(take().value);
          take();
        }
        a.name = name_after_dot();
        a.next_transaction = a.scope.empty();
      } else {
        a.name = name();
      }
    }
    if (!symbol("=") && !symbol(":=")) fail(peek());
    take();
    a.value = set_value();
    return a;
  }

  ExprPtr set_value() {
    const auto& t = peek();
    if (word("DEFAULT")) return node(ExprKind::default_value, take().offset, "DEFAULT");
    if (t.kind == TokenKind::word && one_of(t.value, set_keywords) && (symbol(",", 1) || statement_ends(1))) {
      const auto offset = t.offset;
      return node(ExprKind::keyword_value, offset, upper(take().value));
    }
    return expression();
  }

  // Expressions, lowest precedence first.

  ExprPtr expression() {
    Depth depth(*this);
    return assignment();
  }

  ExprPtr assignment() {
    auto left = or_expr();
    if (symbol(":=") && left->kind == ExprKind::user_variable) {
      take();
      Depth depth(*this);
      auto e = node(ExprKind::assign, left->offset);
      e->args.push_back(std::move(left));
      e->args.push_back(assignment());
      return e;
    }
    return left;
  }

  ExprPtr or_expr() {
    auto left = xor_expr();
    for (;;) {
      if (word("OR")) {
        take();
        left = binary("OR", std::move(left), xor_expr());
      } else if (symbol("||")) {
        synonym_ahead();
        take();
        if (_options.pipes_as_concat) {
          auto e = node(ExprKind::call, left->offset, "CONCAT");
          e->args.push_back(std::move(left));
          e->args.push_back(xor_expr());
          left = std::move(e);
        } else {
          left = binary("OR", std::move(left), xor_expr());
        }
      } else {
        return left;
      }
    }
  }

  ExprPtr xor_expr() {
    auto left = and_expr();
    while (word("XOR")) {
      take();
      left = binary("XOR", std::move(left), and_expr());
    }
    return left;
  }

  ExprPtr and_expr() {
    auto left = not_expr();
    while (word("AND") || symbol("&&")) {
      synonym_ahead();
      take();
      left = binary("AND", std::move(left), not_expr());
    }
    return left;
  }

  ExprPtr not_expr() {
    if (word("NOT")) {
      const auto offset = take().offset;
      Depth depth(*this);
      return unary("NOT", offset, not_expr());
    }
    return bool_primary();
  }

  ExprPtr bool_primary() {
    auto left = predicate();
    for (;;) {
      std::string op;
      if (peek().kind == TokenKind::symbol) {
        const auto& v = peek().value;
        if (v == "=" || v == "<=>" || v == "<" || v == "<=" || v == ">" || v == ">=" || v == "!=") op = v;
        if (v == "<>") op = "!=";
      }
      if (!op.empty()) {
        take();
        // A comparison with ANY, SOME or ALL ( query ).
        if ((word("ANY") || word("SOME") || word("ALL")) && symbol("(", 1)) {
          const auto quantifier = upper(take().value);
          auto sub = subquery_in_parentheses();
          sub->scope = quantifier == "ALL" ? "ALL" : "ANY";
          left = binary(op, std::move(left), std::move(sub));
          continue;
        }
        left = binary(op, std::move(left), predicate());
        continue;
      }
      if (word("IS")) {
        take();
        auto e = node(ExprKind::is, left->offset);
        e->negated = accept_word("NOT");
        if (!word("NULL") && !word("TRUE") && !word("FALSE") && !word("UNKNOWN")) fail(peek());
        e->value = upper(take().value);
        e->args.push_back(std::move(left));
        left = std::move(e);
        continue;
      }
      return left;
    }
  }

  ExprPtr predicate() {
    auto left = bit_or();
    bool negated = false;
    if (word("NOT") && (word("IN", 1) || word("BETWEEN", 1) || word("LIKE", 1) || word("REGEXP", 1) || word("RLIKE", 1))) {
      take();
      negated = true;
    }
    if (word("IN")) {
      take();
      auto e = node(ExprKind::in, left->offset);
      e->negated = negated;
      e->args.push_back(std::move(left));
      // IN ( query ).
      if (starts_query(1)) {
        e->args.push_back(subquery_in_parentheses());
        return e;
      }
      expect_symbol("(");
      do e->args.push_back(expression());
      while (symbol(",") && (take(), true));
      expect_symbol(")");
      return e;
    }
    if (word("BETWEEN")) {
      take();
      auto e = node(ExprKind::between, left->offset);
      e->negated = negated;
      e->args.push_back(std::move(left));
      e->args.push_back(bit_or());
      expect_word("AND");
      Depth depth(*this);
      e->args.push_back(predicate());
      return e;
    }
    if (word("LIKE")) {
      take();
      auto e = node(ExprKind::like, left->offset);
      e->negated = negated;
      e->args.push_back(std::move(left));
      e->args.push_back(unary_expr());
      if (accept_word("ESCAPE")) e->args.push_back(unary_expr());
      return e;
    }
    if (word("REGEXP") || word("RLIKE")) {
      take();
      auto e = node(ExprKind::regexp, left->offset);
      e->negated = negated;
      e->args.push_back(std::move(left));
      e->args.push_back(bit_or());
      return e;
    }
    if (negated) fail(peek());
    return left;
  }

  ExprPtr bit_or() {
    auto left = bit_and();
    while (symbol("|")) {
      take();
      left = binary("|", std::move(left), bit_and());
    }
    return left;
  }

  ExprPtr bit_and() {
    auto left = shift();
    while (symbol("&")) {
      take();
      left = binary("&", std::move(left), shift());
    }
    return left;
  }

  ExprPtr shift() {
    auto left = additive();
    while (symbol("<<") || symbol(">>")) {
      auto op = take().value;
      left = binary(op, std::move(left), additive());
    }
    return left;
  }

  ExprPtr additive() {
    auto left = multiplicative();
    while (symbol("+") || symbol("-")) {
      auto op = take().value;
      // d + INTERVAL n unit and d - INTERVAL n unit are DATE_ADD and DATE_SUB.
      if (interval_ahead()) {
        auto e = node(ExprKind::call, left->offset, op == "+" ? "DATE_ADD" : "DATE_SUB");
        e->args.push_back(std::move(left));
        interval(*e);
        left = std::move(e);
        continue;
      }
      left = binary(op, std::move(left), multiplicative());
    }
    return left;
  }

  // INTERVAL not followed by '(' (which is the function INTERVAL(n, ...)).
  bool interval_ahead() { return word("INTERVAL") && !symbol("(", 1); }

  // The units of the manual's "Temporal Intervals".
  static constexpr std::array<std::string_view, 20> interval_units = {"MICROSECOND",
                                                                      "SECOND",
                                                                      "MINUTE",
                                                                      "HOUR",
                                                                      "DAY",
                                                                      "WEEK",
                                                                      "MONTH",
                                                                      "QUARTER",
                                                                      "YEAR",
                                                                      "SECOND_MICROSECOND",
                                                                      "MINUTE_MICROSECOND",
                                                                      "MINUTE_SECOND",
                                                                      "HOUR_MICROSECOND",
                                                                      "HOUR_SECOND",
                                                                      "HOUR_MINUTE",
                                                                      "DAY_MICROSECOND",
                                                                      "DAY_SECOND",
                                                                      "DAY_MINUTE",
                                                                      "DAY_HOUR",
                                                                      "YEAR_MONTH"};

  // A unit; `simple` allows only the first nine, and their SQL_TSI_ names
  // (TIMESTAMPADD and TIMESTAMPDIFF).
  std::string interval_unit(bool simple) {
    if (peek().kind != TokenKind::word) fail(peek());
    auto unit = upper(peek().value);
    if (simple && unit.starts_with("SQL_TSI_")) unit = unit.substr(8);
    const auto end = simple ? interval_units.begin() + 9 : interval_units.end();
    if (std::find(interval_units.begin(), end, unit) == end) fail(peek());
    take();
    return unit;
  }

  // INTERVAL expr unit: the amount appended to `call`'s arguments, the unit
  // its `scope`.
  void interval(Expr& call) {
    expect_word("INTERVAL");
    call.args.push_back(expression());
    call.scope = interval_unit(false);
  }

  ExprPtr multiplicative() {
    auto left = bit_xor();
    for (;;) {
      std::string op;
      if (symbol("*") || symbol("/") || symbol("%")) op = peek().value;
      if (word("DIV")) op = "DIV";
      if (word("MOD")) op = "%";
      if (op.empty()) return left;
      take();
      left = binary(op, std::move(left), bit_xor());
    }
  }

  ExprPtr bit_xor() {
    auto left = unary_expr();
    while (symbol("^")) {
      take();
      left = binary("^", std::move(left), unary_expr());
    }
    return left;
  }

  ExprPtr unary_expr() {
    Depth depth(*this);
    if (symbol("-") || symbol("~")) {
      const auto t = take();
      return unary(t.value, t.offset, unary_expr());
    }
    if (symbol("+")) {
      take();
      return unary_expr();
    }
    if (symbol("!")) {
      synonym_ahead();
      const auto offset = take().offset;
      return unary("NOT", offset, unary_expr());
    }
    // BINARY x is CAST(x AS BINARY), shown to the caller as it is deprecated.
    if (word("BINARY")) {
      auto call = node(ExprKind::call, take().offset, "CAST");
      call->args.push_back(unary_expr());
      call->scope = "BINARY";
      call->path = {std::string(_text.substr(call->offset, _last_end - call->offset))};
      // MySQL has told of a `||` after it by now, though not of a `&&`
      // (observed).
      if (symbol("||")) synonym_ahead();
      seen(*call);
      return call;
    }
    auto e = primary();
    while (word("COLLATE")) {
      take();
      // A collation is named, never BINARY (observed: a syntax error).
      if (word("BINARY")) fail(peek());
      auto c = node(ExprKind::collate, e->offset, charset_name());
      c->args.push_back(std::move(e));
      e = std::move(c);
    }
    return e;
  }

  // A string and the strings after it, joined.
  ExprPtr strings(size_t offset, std::string charset) {
    auto e = node(ExprKind::string, offset);
    e->charset = std::move(charset);
    while (peek().kind == TokenKind::string || peek().kind == TokenKind::national_string) {
      if (peek().kind == TokenKind::national_string) {
        if (!e->value.empty() || e->charset.size()) fail(peek());
        e->charset = "national";
      }
      e->path.push_back(take().value);
      e->value += e->path.back();
    }
    seen(*e);
    return e;
  }

  // Shows the caller a literal, a cast that names a character set, or BINARY x.
  void seen(Expr& e) const {
    if (_options.literal) _options.literal(e);
  }

  // Tells the caller, once, of the next token if it is a deprecated synonym.
  void synonym_ahead() {
    const auto& next = peek();
    if (!_options.synonym || next.kind != TokenKind::symbol || next.offset < _synonyms_told) return;
    if (next.value != "&&" && next.value != "!" && (next.value != "||" || _options.pipes_as_concat)) return;
    _synonyms_told = next.offset + 1;
    _options.synonym(next.value);
  }

  ExprPtr primary() {
    // Copied, not referred to: take() frees the token peek() returned, and a
    // call's arguments may be evaluated in any order.
    const auto kind = peek().kind;
    const auto offset = peek().offset;
    switch (kind) {
      case TokenKind::integer:
        return node(ExprKind::integer, offset, take().value);
      case TokenKind::decimal:
        return node(ExprKind::decimal, offset, take().value);
      case TokenKind::floating:
        return node(ExprKind::floating, offset, take().value);
      case TokenKind::hex:
        return node(ExprKind::hex, offset, take().value);
      case TokenKind::bits:
        return node(ExprKind::bits, offset, take().value);
      case TokenKind::placeholder:
        return placeholder();
      case TokenKind::string:
      case TokenKind::national_string:
        return strings(offset, "");
      case TokenKind::user_variable:
        return node(ExprKind::user_variable, offset, take().value);
      case TokenKind::quoted_identifier:
        return column();
      case TokenKind::word:
        return word_primary();
      case TokenKind::symbol:
        if (symbol("@@")) return system_variable();
        if (starts_query(1)) return subquery_in_parentheses();
        if (symbol("(")) return parenthesised();
        break;
      default:
        break;
    }
    fail(peek());
  }

  ExprPtr word_primary() {
    const Token& t = peek();
    const auto offset = t.offset;
    if (word("NULL")) return node(ExprKind::null, take().offset, "NULL");
    if (word("TRUE") || word("FALSE")) return node(ExprKind::boolean, offset, upper(take().value));
    if (t.value.size() > 1 && t.value[0] == '_' && peek(1).kind == TokenKind::string) {
      auto charset = take().value.substr(1);
      return strings(offset, std::move(charset));
    }
    // An introducer before x'..', 0x.. or b'..': the bytes are the string's,
    // which has no pieces as written and is joined to nothing after it.
    if (t.value.size() > 1 && t.value[0] == '_' && (peek(1).kind == TokenKind::hex || peek(1).kind == TokenKind::bits)) {
      auto charset = take().value.substr(1);
      auto e = node(ExprKind::string, offset, take().value);
      e->charset = std::move(charset);
      seen(*e);
      return e;
    }
    if (word("CASE")) return case_when();
    // EXISTS ( query ).
    if (word("EXISTS") && starts_query(2)) {
      take();
      auto e = subquery_in_parentheses();
      e->offset = offset;
      e->value = "EXISTS";
      return e;
    }
    // INTERVAL n unit + d, as d + INTERVAL n unit.
    if (interval_ahead()) {
      auto e = node(ExprKind::call, offset, "DATE_ADD");
      Expr amount;
      interval(amount);
      if (!symbol("+")) fail(peek());
      take();
      e->args.push_back(multiplicative());
      e->args.push_back(std::move(amount.args[0]));
      e->scope = amount.scope;
      return e;
    }
    // DATE 'str', TIME 'str' and TIMESTAMP 'str' (the manual's "Date and Time
    // Literals"): a TEMPORAL call, `scope` DATE, TIME or DATETIME.
    if ((word("DATE") || word("TIME") || word("TIMESTAMP")) && peek(1).kind == TokenKind::string) {
      auto e = node(ExprKind::call, offset, "TEMPORAL");
      const auto kind = upper(take().value);
      e->scope = kind == "TIMESTAMP" ? "DATETIME" : kind;
      const auto at = peek().offset;
      e->args.push_back(node(ExprKind::string, at, take().value));
      return e;
    }
    if (word("ROW") && symbol("(", 1)) {
      take();
      take();
      auto e = node(ExprKind::row, offset);
      do e->args.push_back(expression());
      while (symbol(",") && (take(), true));
      expect_symbol(")");
      return e;
    }
    if (one_of(t.value, niladic_functions)) {
      auto e = node(ExprKind::call, offset, upper(take().value));
      if (symbol("(")) call_arguments(*e);
      return e;
    }
    if (symbol("(", 1)) {
      if (is_reserved(t.value) && !one_of(t.value, reserved_functions)) fail(t);
      auto e = node(ExprKind::call, offset, upper(take().value));
      call_arguments(*e);
      return e;
    }
    if (is_reserved(t.value)) fail(t);
    return column();
  }

  // A CAST's type (the manual's "Cast Functions and Operators"): BINARY[(n)],
  // CHAR[(n)] [CHARACTER SET cs], SIGNED or UNSIGNED [INTEGER | INT],
  // DECIMAL[(m[,d])], DOUBLE, REAL, FLOAT[(p)], DATE, TIME[(fsp)],
  // DATETIME[(fsp)], YEAR, JSON. Anything else is a syntax error (observed:
  // CAST(1 AS INT) is 1064 near INT).
  void cast_type(Expr& call) {
    const auto number = [&] {
      if (peek().kind != TokenKind::integer) fail(peek());
      const auto at = peek().offset;
      call.args.push_back(node(ExprKind::integer, at, take().value));
    };
    const auto length = [&](bool scale) {
      if (!symbol("(")) return;
      take();
      number();
      if (scale && symbol(",")) {
        take();
        number();
      }
      expect_symbol(")");
    };
    if (word("SIGNED") || word("UNSIGNED")) {
      call.scope = upper(take().value);
      if (!accept_word("INTEGER")) accept_word("INT");
    } else if (accept_word("CHAR") || accept_word("CHARACTER")) {
      call.scope = "CHAR";
      length(false);
      if (accept_character_set()) call.charset = charset_name();
    } else if (accept_word("NCHAR")) {
      call.scope = "CHAR";
      call.charset = "national";
      length(false);
    } else if (accept_word("BINARY")) {
      call.scope = "BINARY";
      length(false);
    } else if (accept_word("DECIMAL") || accept_word("DEC") || accept_word("NUMERIC") || accept_word("FIXED")) {
      call.scope = "DECIMAL";
      length(true);
    } else if (accept_word("DOUBLE")) {
      call.scope = "DOUBLE";
      accept_word("PRECISION");
    } else if (accept_word("REAL")) {
      call.scope = "DOUBLE";
    } else if (accept_word("FLOAT")) {
      call.scope = "FLOAT";
      length(false);
    } else if (word("DATE") || word("YEAR") || word("JSON")) {
      call.scope = upper(take().value);
    } else if (word("TIME") || word("DATETIME")) {
      call.scope = upper(take().value);
      length(false);
    } else {
      fail(peek());
    }
  }

  void call_arguments(Expr& call) {
    expect_symbol("(");
    // The grammar's own: IF takes three arguments, COALESCE one or more.
    if (call.value == "IF") {
      for (int i = 0; i < 3; ++i) {
        if (i) expect_symbol(",");
        call.args.push_back(expression());
      }
      expect_symbol(")");
      return;
    }
    // SUBSTRING (SUBSTR, MID): (str, pos[, len]) or (str FROM pos [FOR len]).
    if (call.value == "SUBSTRING" || call.value == "SUBSTR" || call.value == "MID") {
      call.args.push_back(expression());
      if (accept_word("FROM")) {
        call.args.push_back(expression());
        if (accept_word("FOR")) call.args.push_back(expression());
      } else {
        expect_symbol(",");
        call.args.push_back(expression());
        if (symbol(",")) {
          take();
          call.args.push_back(expression());
        }
      }
      expect_symbol(")");
      return;
    }
    // Arguments the grammar fixes: LEFT, RIGHT and REPEAT two, REPLACE three.
    if (call.value == "LEFT" || call.value == "RIGHT" || call.value == "REPEAT" || call.value == "REPLACE") {
      const int count = call.value == "REPLACE" ? 3 : 2;
      for (int i = 0; i < count; ++i) {
        if (i) expect_symbol(",");
        call.args.push_back(expression());
      }
      expect_symbol(")");
      return;
    }
    // COLLATION and CHARSET one; COERCIBILITY takes any list, but no `*`.
    if (call.value == "COLLATION" || call.value == "CHARSET") {
      call.args.push_back(expression());
      expect_symbol(")");
      return;
    }
    if (call.value == "COERCIBILITY" && symbol("*")) fail(peek());
    // TRIM([{BOTH | LEADING | TRAILING} [remstr] FROM] str) or TRIM([remstr
    // FROM] str): args are str then remstr, `scope` the side.
    if (call.value == "TRIM") {
      if (word("BOTH") || word("LEADING") || word("TRAILING")) {
        call.scope = upper(take().value);
        if (!accept_word("FROM")) {
          auto remstr = expression();
          if (!accept_word("FROM")) fail(peek());
          call.args.push_back(expression());
          call.args.push_back(std::move(remstr));
        } else {
          call.args.push_back(expression());
        }
      } else {
        auto first = expression();
        if (accept_word("FROM")) {
          call.args.push_back(expression());
          call.args.push_back(std::move(first));
        } else {
          call.args.push_back(std::move(first));
        }
      }
      expect_symbol(")");
      return;
    }
    // CAST(expr AS type), CONVERT(expr, type) and CONVERT(expr USING
    // charset): `scope` the type, `charset` its character set, args[1] and
    // args[2] its length and scale as written, `path` the call as written
    // (a warning names it so).
    if (call.value == "CAST" || call.value == "CONVERT") {
      const bool cast = call.value == "CAST";
      call.value = "CAST";
      call.args.push_back(expression());
      if (!cast && accept_word("USING")) {
        call.scope = "CHAR";
        call.charset = charset_name();
        call.transcodes = true;
      } else {
        if (cast)
          expect_word("AS");
        else
          expect_symbol(",");
        cast_type(call);
      }
      expect_symbol(")");
      call.path = {std::string(_text.substr(call.offset, _last_end - call.offset))};
      if (!call.charset.empty()) seen(call);
      return;
    }
    // DATE_ADD(d, INTERVAL n unit) and DATE_SUB; ADDDATE and SUBDATE the
    // same, or (d, n) for n days: DATE_ADD or DATE_SUB, args d and n,
    // `scope` the unit.
    if (call.value == "DATE_ADD" || call.value == "DATE_SUB" || call.value == "ADDDATE" || call.value == "SUBDATE") {
      const bool days = call.value == "ADDDATE" || call.value == "SUBDATE";
      call.value = call.value == "DATE_ADD" || call.value == "ADDDATE" ? "DATE_ADD" : "DATE_SUB";
      call.args.push_back(expression());
      expect_symbol(",");
      if (!days || interval_ahead()) {
        interval(call);
      } else {
        call.args.push_back(expression());
        call.scope = "DAY";
      }
      expect_symbol(")");
      return;
    }
    // TIMESTAMPADD(unit, n, d) as DATE_ADD(d, INTERVAL n unit);
    // TIMESTAMPDIFF(unit, a, b), `scope` the unit.
    if (call.value == "TIMESTAMPADD" || call.value == "TIMESTAMPDIFF") {
      const bool add = call.value == "TIMESTAMPADD";
      call.scope = interval_unit(true);
      expect_symbol(",");
      call.args.push_back(expression());
      expect_symbol(",");
      call.args.push_back(expression());
      expect_symbol(")");
      if (add) {
        call.value = "DATE_ADD";
        std::swap(call.args[0], call.args[1]);
      }
      return;
    }
    // WEEK(d[, mode]): the grammar's own (observed: a third argument is a
    // syntax error at its comma).
    if (call.value == "WEEK") {
      call.args.push_back(expression());
      if (symbol(",")) {
        take();
        call.args.push_back(expression());
      }
      expect_symbol(")");
      return;
    }
    // EXTRACT(unit FROM d), `scope` the unit.
    if (call.value == "EXTRACT") {
      call.scope = interval_unit(false);
      expect_word("FROM");
      call.args.push_back(expression());
      expect_symbol(")");
      return;
    }
    // POSITION(substr IN str), as LOCATE(substr, str).
    if (call.value == "POSITION") {
      call.args.push_back(bit_or());
      if (!accept_word("IN")) fail(peek());
      call.args.push_back(expression());
      expect_symbol(")");
      return;
    }
    if (call.value == "REVERSE" && symbol(")")) fail(peek());
    // MOD(a, b) is a % b.
    if (call.value == "MOD") {
      call.args.push_back(expression());
      expect_symbol(",");
      call.args.push_back(expression());
      expect_symbol(")");
      call.kind = ExprKind::binary;
      call.value = "%";
      return;
    }
    if (call.value == "COALESCE" && symbol(")")) fail(peek());
    if (symbol(")")) {
      take();
      return;
    }
    // DISTINCT only where MySQL's grammar has it (observed: VARIANCE(DISTINCT
    // 1) is a syntax error near DISTINCT).
    if (word("DISTINCT")) {
      static constexpr std::array<std::string_view, 6> with_distinct = {"COUNT", "SUM", "AVG", "MIN", "MAX", "GROUP_CONCAT"};
      if (std::find(with_distinct.begin(), with_distinct.end(), call.value) == with_distinct.end()) fail(peek());
      take();
      call.distinct = true;
    }
    if (!call.distinct && symbol("*") && symbol(")", 1)) {
      take();
      take();
      call.star = true;
      return;
    }
    do call.args.push_back(expression());
    while (symbol(",") && (take(), true));
    expect_symbol(")");
  }

  ExprPtr column() {
    auto e = node(ExprKind::column, peek().offset);
    e->path.push_back(take().value);
    while (e->path.size() < 3 && symbol(".")) {
      take();
      e->path.push_back(name_after_dot());
    }
    return e;
  }

  ExprPtr system_variable() {
    auto e = node(ExprKind::system_variable, take().offset);
    if (peek().kind == TokenKind::word && one_of(peek().value, variable_scopes) && symbol(".", 1)) {
      e->scope = upper(take().value);
      take();
    }
    e->value = name_after_dot();
    return e;
  }

  // Whether the token at `n - 1` is a '(' that opens a query: SELECT after
  // it. A '(' after it opens an expression (observed: a IN ((SELECT 1), 2)
  // is a list), whose own '(' may then open a query.
  bool starts_query(size_t n) { return symbol("(", n - 1) && word("SELECT", n); }

  // ( query ) as an expression: a subquery.
  ExprPtr subquery_in_parentheses() {
    auto e = node(ExprKind::subquery, peek().offset);
    e->query = std::make_shared<Select>(parse_query_in_parentheses());
    return e;
  }

  ExprPtr parenthesised() {
    const auto offset = take().offset;
    auto first = expression();
    if (!symbol(",")) {
      expect_symbol(")");
      return first;
    }
    auto e = node(ExprKind::row, offset);
    e->args.push_back(std::move(first));
    while (symbol(",")) {
      take();
      e->args.push_back(expression());
    }
    expect_symbol(")");
    return e;
  }

  ExprPtr case_when() {
    auto e = node(ExprKind::case_when, take().offset);
    if (!word("WHEN")) e->operand = expression();
    if (!word("WHEN")) fail(peek());
    while (accept_word("WHEN")) {
      e->args.push_back(expression());
      expect_word("THEN");
      e->args.push_back(expression());
    }
    if (accept_word("ELSE")) e->otherwise = expression();
    expect_word("END");
    return e;
  }

  std::string_view _text;
  const ParserOptions& _options;
  Lexer _lexer;
  std::deque<Token> _ahead;
  size_t _synonyms_told = 0;  // where the text not yet looked at for synonyms begins
  size_t _last_end = 0;
  size_t _depth = 0;
  std::vector<size_t> _placeholders;  // where each stands, in the statement being read
};

std::string quote(std::string_view value) {
  std::string out = "'";
  for (const char c : value) {
    if (c == '\'')
      out += "''";
    else
      out.push_back(c);
  }
  return out + "'";
}

std::string hex_text(std::string_view bytes) {
  static constexpr char digits[] = "0123456789ABCDEF";
  std::string out = "X'";
  for (const char c : bytes) {
    const auto b = static_cast<uint8_t>(c);
    out.push_back(digits[b >> 4]);
    out.push_back(digits[b & 0xf]);
  }
  return out + "'";
}

}  // namespace

std::string to_string(const TableRef& ref) {
  if (!ref.is_join()) {
    std::string out;
    for (size_t i = 0; i < ref.name.size(); ++i) out += (i ? "." : "") + ref.name[i];
    return ref.alias.empty() ? out : out + " AS " + ref.alias;
  }
  static constexpr const char* names[] = {"", "COMMA", "JOIN", "CROSS", "STRAIGHT_JOIN", "LEFT", "RIGHT"};
  std::string out =
      "(" + std::string(ref.natural ? "NATURAL_" : "") + names[static_cast<size_t>(ref.join)] + " " + to_string(*ref.left) + " " + to_string(*ref.right);
  if (ref.on) out += " ON " + to_string(*ref.on);
  if (ref.has_using) {
    out += " USING (";
    for (size_t i = 0; i < ref.using_columns.size(); ++i) out += (i ? " " : "") + ref.using_columns[i];
    out += ")";
  }
  return out + ")";
}

std::string to_string(const Expr& e) {
  const auto args = [&](size_t from) {
    std::string out;
    for (size_t i = from; i < e.args.size(); ++i) out += " " + to_string(*e.args[i]);
    return out;
  };
  const auto negatable = [&](const char* name) { return std::string(e.negated ? "NOT_" : "") + name; };
  switch (e.kind) {
    case ExprKind::null:
      return "NULL";
    case ExprKind::boolean:
    case ExprKind::integer:
    case ExprKind::decimal:
    case ExprKind::floating:
    case ExprKind::keyword_value:
      return e.value;
    case ExprKind::string:
      if (e.charset == "national") return "N" + quote(e.value);
      return (e.charset.empty() ? "" : "_" + e.charset) + quote(e.value);
    case ExprKind::hex:
    case ExprKind::bits:
      return hex_text(e.value);
    case ExprKind::column: {
      std::string out;
      for (size_t i = 0; i < e.path.size(); ++i) out += (i ? "." : "") + e.path[i];
      return out;
    }
    case ExprKind::user_variable:
      return "@" + e.value;
    case ExprKind::system_variable:
      return "@@" + (e.scope.empty() ? "" : e.scope + ".") + e.value;
    case ExprKind::placeholder:
      return "?";
    case ExprKind::default_value:
      return "DEFAULT";
    case ExprKind::unary:
    case ExprKind::binary:
      return "(" + e.value + args(0) + ")";
    case ExprKind::is:
      return std::string("(") + (e.negated ? "IS_NOT" : "IS") + args(0) + " " + e.value + ")";
    case ExprKind::in:
      return "(" + negatable("IN") + args(0) + ")";
    case ExprKind::between:
      return "(" + negatable("BETWEEN") + args(0) + ")";
    case ExprKind::like:
      return "(" + negatable("LIKE") + args(0) + ")";
    case ExprKind::regexp:
      return "(" + negatable("REGEXP") + args(0) + ")";
    case ExprKind::call:
      // (CAST x AS DECIMAL 5 2 CHARSET binary)
      if (e.value == "CAST") return "(CAST " + to_string(*e.args[0]) + " AS " + e.scope + args(1) + (e.charset.empty() ? "" : " CHARSET " + e.charset) + ")";
      // (DATETIME '2024-01-01 00:00:00')
      if (e.value == "TEMPORAL") return "(" + e.scope + " " + to_string(*e.args[0]) + ")";
      return "(" + e.value + (e.scope.empty() ? "" : " " + e.scope) + (e.distinct ? " DISTINCT" : "") + (e.star ? " *" : "") + args(0) + ")";
    case ExprKind::case_when: {
      std::string out = "(CASE";
      if (e.operand) out += " " + to_string(*e.operand);
      for (size_t i = 0; i + 1 < e.args.size(); i += 2) out += " (WHEN " + to_string(*e.args[i]) + " " + to_string(*e.args[i + 1]) + ")";
      if (e.otherwise) out += " (ELSE " + to_string(*e.otherwise) + ")";
      return out + ")";
    }
    case ExprKind::row:
      return "(ROW" + args(0) + ")";
    case ExprKind::collate:
      return "(COLLATE" + args(0) + " " + e.value + ")";
    case ExprKind::assign:
      return "(:=" + args(0) + ")";
    case ExprKind::subquery:
      // (SUBQUERY), (EXISTS SUBQUERY), (ANY SUBQUERY), (ALL SUBQUERY)
      return std::string("(") + (e.value.empty() ? "" : e.value + " ") + (e.scope.empty() ? "" : e.scope + " ") + "SUBQUERY)";
  }
  return "?";
}

std::vector<Statement> parse(std::string_view text, const ParserOptions& options) { return Parser(text, options).statements(); }

}  // namespace kvasir::sql
