# Syntax gaps - what MySQL 8.4 answers

Observed on the 8.4.13 reference server, 2026-12-11. The probes and their
whole output are in the ignored `build/capture/show-create.*` and
`build/capture/syntax2.*`.

## The BINARY operator

- `BINARY expr` is CAST(expr AS BINARY): VAR_STRING, collation binary, with
  the value's own length; NULL stays NULL. `BINARY 'a' = 'A'` is
  `(BINARY 'a') = 'A'`, 0. The column is named as it was written.
- `BINARY 'ab' 'c'` joins the literals first: `abc`.
- Each use warns, 1287: `'BINARY expr' is deprecated and will be removed in a
  future release. Please use CAST instead`.

## SHOW CREATE DATABASE

- Columns `Database` (length 256) and `Create Database` (4096), VAR_STRING,
  NOT_NULL. SHOW CREATE SCHEMA is the same.
- ``CREATE DATABASE `d` /*!40100 DEFAULT CHARACTER SET utf8mb4 COLLATE
  utf8mb4_0900_ai_ci */ /*!80016 DEFAULT ENCRYPTION='N' */``, on one line. A
  latin1 database in its default collation has no COLLATE; utf8mb4 states it
  even when it is the default.
- With IF NOT EXISTS, `/*!32312 IF NOT EXISTS*/ ` stands before the name.
- A backtick in a name is doubled in the statement, not in `Database`.
- None of that name: 1049 `Unknown database 'nope'`.

## SHOW CREATE TABLE

- Columns `Table` (256) and `Create Table` (4096), VAR_STRING, NOT_NULL.
- One line per column, two spaces in, then the keys (primary, unique with no
  nullable column, other unique, the rest, each in the order written),
  then `) ENGINE=InnoDB AUTO_INCREMENT=3 DEFAULT CHARSET=utf8mb4
  COLLATE=utf8mb4_0900_ai_ci COMMENT='tc'`.
- A column: type, CHARACTER SET and COLLATE, NOT NULL, DEFAULT, ON UPDATE,
  AUTO_INCREMENT, COMMENT. A nullable column says `DEFAULT NULL`, except TEXT
  and BLOB, which say nothing; a nullable TIMESTAMP says `NULL DEFAULT NULL`.
  A number's default is quoted in the column's form (`'1.50'`).
- A character column in the table's collation, none stated, has neither
  clause when that is the character set's default, and COLLATE alone when it
  is not (table utf8mb4_bin: `varchar(3) COLLATE utf8mb4_bin`). One whose
  collation differs from the table's has both.
- AUTO_INCREMENT is the next value, after two rows 3. It is absent while that
  is 1 (a new table, or one made with AUTO_INCREMENT=1), and from a table with
  no such column even when the option was given. A table made with
  AUTO_INCREMENT=10 states 10 while empty. Deleting the rows leaves it, and so
  does a rollback: the values an undone INSERT took are not given again.
- The table's COLLATE is stated as for databases.
- A quoted text doubles `'` and escapes a backslash, a newline, a carriage
  return and a NUL; a tab, 1A and `"` stand as they are. A binary column's
  default is in hexadecimal (`0xFF000000`) when its bytes are not utf8mb3
  text, a four-byte character included.
- A unique key with a prefix part, no column nullable, stands after the whole
  ones and before those with a nullable column.
- None of that name: 1146, or 1109 for information_schema, whose name SHOW
  CREATE DATABASE repeats in the case it was written. A view (information_schema's) answers other
  columns: `View`, `Create View`, `character_set_client`,
  `collation_connection`.

Error 1109 for an unknown information_schema table gives its name with the
ASCII letters in upper case, whatever was typed (`Nopé` is `NOPé`), in a
SELECT as in SHOW CREATE TABLE.

## ALTER DATABASE, and the options CREATE DATABASE shares

- `ALTER DATABASE|SCHEMA [name] option...`, one row affected. With no name it
  alters the session's database (1046 when there is none).
  @@character_set_database and @@collation_database follow when it is the
  session's, named or not. It commits the transaction. Its tables keep theirs.
- None of that name: 3503, SQLSTATE 42Y07, `Database 'nope' doesn't exist`,
  after the options are checked. information_schema: 1044. An empty name: 1102.
- No option at all is a syntax error (CREATE DATABASE needs none), and so is
  DEFAULT as a set's or a collation's name.
- Options are read left to right, in both statements. CHARACTER SET after a
  set already chosen, by a CHARACTER SET or a COLLATE, must be the same: 1302
  HY000 `Conflicting declarations: 'CHARACTER SET utf8mb4' and 'CHARACTER SET
  latin1'` (the earlier first). COLLATE of another set is 1253; a second
  COLLATE of the same set replaces the first. Kvasir's CREATE DATABASE keeps
  only the last of each and has no 1302.
- CHARACTER SET alone takes the set's default collation, whatever the
  database had.
- `[DEFAULT] ENCRYPTION [=] 'N'`, any case, in both; `'X'` is 1525 HY000
  `Incorrect argument (should be Y or N) value: 'X'`. SHOW CREATE DATABASE
  writes it, so without it a dump cannot be read back. Kvasir has no
  encryption at rest: 'Y' is to be refused, 1235.
- `READ ONLY [=] 0 | 1 | DEFAULT`, in ALTER only, and DEFAULT does not stand
  before it (1064). 1 and then 0 is 1302. 1 is to be refused, 1235.
- Warnings, both: 1287 for utf8mb3, 3719 for utf8, 3778 for a utf8mb3
  collation, in the order written, before IF NOT EXISTS's note 1007.

Order and detail (probed 2026-12-11, second round):

- MySQL reads the options while it parses: their errors (1273, 1115, 1253,
  1302, 1525) come before the name is looked at (1046, 1102, 1044, 3503),
  and do not commit the open transaction. Any later error, and success, does.
- CHARACTER SET after a COLLATE of the same set keeps that collation.
- 1302 and 1253 name sets and collations by their own names: utf8 is
  utf8mb3, letters in lower case. 1253's collation too (`utf8_bin` is
  'utf8mb3_bin', its warning 3778 first).
- Any unreserved word after DATABASE is the name: `ALTER DATABASE charset
  latin1` and `ALTER DATABASE encryption 'N'` are 1064 at the second word.
- CHAR SET is CHARACTER SET, in both statements. ENCRYPTION takes a string
  in either quote, no introducer; the last of several wins. READ ONLY takes
  an integer token of 0 or 1 (`00` too), not a string; 0 and 1 together are
  `Conflicting declarations: 'READ ONLY=0' and 'READ ONLY=1'`, in that order
  whichever came first; DEFAULT is 0. A comma between options is 1064.
- Both statements run in START TRANSACTION READ ONLY, committing it.

The shape chosen for Kvasir:

- `sql::Statement` holds `database_options`, a list of {charset, collation,
  encryption, read_only} and a value, in the order written, in place of
  `charset` and `collation`; and a mark for ALTER DATABASE without a name
  (an empty quoted name is 1102, so emptiness cannot say it).
- One function in the session reads the list left to right for both
  statements, warning as it goes, before `implicit_commit()`.
- `Catalog::alter_database(Database)`: false when none of that name exists;
  its tables unchanged. An alter with no collation in it only checks the
  name. `follow_database()` when it is the session's own.
- ENCRYPTION 'Y' at the end of the list and READ ONLY = 1 are 1235, after
  the name is found.
- A character set Kvasir does not convert is 1235 as soon as it is read.
- Not followed: MySQL gives a wrong option's error before that of a syntax
  error further on (`ENCRYPTION 'x' READ ONLY` is 1525); Kvasir parses the
  whole statement first, so it says 1064.
- CHAR SET is taken wherever CHARACTER SET is: columns, tables, CAST and SET.

## PREPARE, EXECUTE, DEALLOCATE PREPARE

- `PREPARE p FROM 'text'` or `FROM @v`. A NULL variable is read as the text
  `NULL`, a syntax error (1064); an empty text is 1065.
- A PREPARE drops a statement of the same name first, so when it fails the
  old one is gone.
- Two statements in the text: 1064 near the second.
- 1295 `This command is not supported in the prepared statement protocol yet`
  for PREPARE, USE and BEGIN. SET is accepted, and so is DROP SCHEMA.
- `EXECUTE p USING @a, @b`; another count of variables is 1210 `Incorrect
  arguments to EXECUTE`.
- No statement of that name: 1243 `Unknown prepared statement handler (p)
  given to EXECUTE`, or `given to DEALLOCATE PREPARE`, which DROP PREPARE
  also says.

Second round, 2026-12-11:

- Names are compared without case (`p` is `P`) and may be quoted. The text
  is a string literal or a user variable only; a number's variable is read
  as its digits.
- The text is checked as a statement is at the protocol's prepare (1054,
  1146, 1064); one trailing `;` is allowed. A text of only a comment is 1295.
- Also 1295: EXECUTE, DEALLOCATE PREPARE, START TRANSACTION, SHOW WARNINGS,
  SHOW ERRORS, SHOW COUNT(*) and ALTER DATABASE (but a wrong option in it
  is its own error, 1273). COMMIT, ROLLBACK, SET, the other SHOWs, CREATE
  and DROP of databases and tables are accepted.
- USING takes user variables only (`USING 1` is 1064); one never set is
  NULL. None given where some are needed is 1210 too.
- sql_mode is the one at PREPARE: `SELECT "t"` prepared before ANSI_QUOTES
  is still a string. So is the database: `SELECT DATABASE()` prepared in
  another answers with that one.
- LIMIT ? with -1 is 1690 `unsigned integer value is out of range in
  'EXECUTE'`; with a string 1210.
- `SELECT ? + 1` with @d = 1.50 answers 2.5 with 30 decimals: the
  parameter's type is the one inferred at PREPARE.
- DROP PREPARE says DEALLOCATE PREPARE in its 1243.

Third round, 2026-12-11:

- The database is the one current at PREPARE for the tables too: `SELECT
  COUNT(*) FROM t` prepared in kv_p runs there from another database, and
  the session's current database is not changed by it.
- Strictness is the sql_mode's at EXECUTE (1406 though prepared under ''),
  while how the text is read is the sql_mode's at PREPARE.
- A DECIMAL variable bound to a bare `?` keeps its scale (1.50); in `? + 1`
  it answers with 30 decimals.
- Deprecation warnings of the text (1287 for `||`) are PREPARE's.

The type a parameter has, `SELECT ?` with every pair of values (2026-12-11):

- A statement keeps each parameter's type from one EXECUTE to the next. The
  order is string, integer, DECIMAL, DOUBLE. A value of a later class than
  the type kept, or an integer of the other signedness where an integer is
  kept, has the statement prepared again; any other value is converted to
  the type kept.
- So after a DOUBLE everything is DOUBLE, and 'abc' then answers 0; after an
  integer a string is read as an integer ('3x' is 3); NULL changes nothing.
- A DECIMAL kept does not change a value's text: 7 shows as 7, and a string
  comes through as it is ('3x', typed NEWDECIMAL).
- Prepared again, every parameter takes its new value's type, not only the
  one that asked for it (three integers, then 'abc', 1.50, 'abc': the first
  answers 'abc').
- Prepared again, a NULL's parameter goes back to the type inferred for its
  place (`SELECT ?, ?`: 7, NULL, then NULL, 2.5: the first is VAR_STRING).
- A string's length is 65532 as inferred at PREPARE (and after a NULL), and
  262140 when a string's value typed it on being prepared again.
- `? + 1` is LONGLONG with '3x' first (4), NEWDECIMAL(68,30) after 1.50, and
  DOUBLE after 2.5e0.
- The first type is the one inferred at PREPARE: `SELECT ? AS x, a = ?` given
  a string for the first answers as the statement was last typed.
- The protocol's parameters keep their types too: the last section.

What a string is to a type kept (2026-12-11, every case on a fresh statement;
the probes are `build/matrix2.*` and `build/edges.out`). This replaces "any
other value is converted to the type kept" above, for strings:

- Integer kept: a string that is a whole number of it (blanks round it and a
  `+` allowed, up to 2^63-1 signed, 2^64-1 unsigned) becomes the integer. A
  negative one, and any other complete number ('2.7', '2.0', '1e3', 2^64), has
  the statement prepared again with DECIMAL for it. '1e400' is the largest
  DECIMAL.
- DECIMAL kept: a complete number becomes the DECIMAL ('1e3' shows 1000).
- DOUBLE kept: a complete number, or an empty string, becomes the DOUBLE.
- Any other string stays the text it is under the type kept. A use as text
  (CONCAT, LENGTH, a bare `?` under DECIMAL, a column INSERT or UPDATE writes)
  reads it whole; a use as a number reads its front, and warns each time:
  1292 `Truncated incorrect INTEGER value: ' 12x'`, or DECIMAL or DOUBLE by the
  type kept. An empty string warns under INTEGER, not under DOUBLE. A bare `?`
  under INTEGER is a use as a number (-5 for '-5x').
- INSERT and UPDATE store the text itself: 1366 for 'abc' in an INT, 1265 for
  ' 12x', as the same string written there.

Edges (2026-12-11):

- The text is one string token: `'SELECT' ' 1'` is 1064 at the second string,
  and N'...' and _utf8mb4'...' are 1064 at themselves.
- `prepare` and `execute` are names a statement may have; `select` is not.
- EXECUTE's USING takes user variables alone: `@@sql_mode` is 1064 near
  '@sql_mode', a trailing comma 1064 near ''.
- LIMIT ? takes NULL (no rows) and an integer not below 0, has no part in
  typing the other parameters, and is refused before they are typed. (Once
  another's type has changed MySQL checks it no more: '3' and 1.5 are taken
  and -1 is no limit. Kvasir goes on refusing.) A DECIMAL, a DOUBLE or a
  string is 1210 "Incorrect arguments to EXECUTE". The protocol's LIMIT ?
  reads a string as a number, so the two differ there.
- Prepared with no database current, DATABASE() is NULL in every EXECUTE,
  whatever USE said since.

Shape chosen:

- The parser gives `Kind::prepare` (name; text or user variable),
  `Kind::execute` (name; user variables) and `Kind::deallocate` (name).
- The session keeps the names beside the protocol's ids (a map from the name,
  compared without case, to an id), so both kinds count to
  max_prepared_stmt_count, and both share `prepare`, `execute_prepared` and
  `close_prepared`. COM_RESET_CONNECTION clears both.
- A prepared statement keeps the database current at its PREPARE. To check:
  the protocol's prepared statements should do the same.
- PREPARE drops a statement of the same name first, whether or not the new
  one is good (observed: 1243 after a failed PREPARE).
- `PreparedStatement` keeps the inferred types, the types in force and the
  database. One function, given the values' types, either converts each value
  to the type in force or, when one is of a later class, replaces them all;
  EXECUTE uses it first, the protocol's execute once probed.
- 1295 is the session's to raise, after the text is parsed and before the
  prepare's own checks, for the kinds listed above.
- EXECUTE answers in the text protocol, as any statement sent as a query; a
  lock wait runs the EXECUTE again from its text, as it does any query.

Where the code goes:

- `sql/ast.h`: `Statement::Kind` prepare, execute, deallocate; the
  statement's name (as written, for 1243), its text or its user variable,
  and USING's variables.
- `sql/parser.cpp`, `parse_statement()`: the three branches, DROP PREPARE
  before the DROP DATABASE one. The text is one string token. An EXECUTE in
  a prepared text must parse, as 1295 comes after the parse.
- `exec/session.h`, `PreparedStatement`: the inferred types, the types in
  force, the database at PREPARE. `_named`, a map from the lower-case name
  to the id; cleared with `_prepared` in `reset()`.
- `exec/session.cpp`: `run()` dispatches the three. `prepare()` and
  `execute_prepared()` each move `_warnings` to `_previous` and
  `execute()` does so too, so the work inside them is split from that step
  for the SQL forms to share: the diagnostics must move once. PREPARE's
  text goes through `parse(text, true)`, which converts from the client's
  character set: a literal's text is already converted, so that step is
  split off too. `_database` is swapped for the statement's while it runs,
  by a guard that also restores it on a throw, and not when the statement
  itself changed it (DROP DATABASE of the session's own).
- `limit_of()` is the protocol's; `typed_parameters()` refuses what EXECUTE
  gives a LIMIT, before any type is changed.
- `exec/expression.cpp`, `Evaluator::value()` at `placeholder`: a string
  under a numeric type is read from its front with the 1292 of that type.
  Text uses read `parameter(e).value` itself: the argument-as-text helper
  in `functions.cpp` (about line 406), the SELECT list under DECIMAL, and
  the columns INSERT and UPDATE write, with a string's type.

- A variable's string of any character set is given as text in the
  connection's set and collation, VAR_STRING 65532 (probed: `X'41'` is 'A',
  `_latin1 X'E9'` is the same letter in utf8mb4, a utf8mb4_bin string reports
  the connection's collation). Under a kept integer COLLATION(?) is `binary`,
  and 'A' reads 0, HEX(?) too.

The re-typing rule, as one function:

- Each value is met against its parameter's type in force. A string that
  converts whole to that type counts as that type ('2.7' under an integer
  counts as DECIMAL); any other string as a string.
- When a value's class is later than the type in force (string, integer,
  DECIMAL, DOUBLE, in that order), or an integer's signedness differs, every
  parameter is typed again: a number by its own type, NULL by its inferred
  type, a string by the type in force if that is a string (65532 stays
  65532), else a string of length 262140.
- Otherwise the types stay and each value is converted to its own.

How a string held under a numeric type is read:

- `Parameter` gains a flag: the value was given as a string.
- `Evaluator::value()` reads it by the type, with that type's 1292: an
  integer's leading digits, DECIMAL's and DOUBLE's leading number, with
  `leading()` of `cast.cpp`, which leaves its anonymous namespace for this and
  for the test whether a string is a whole number. `HEX(?)`, arithmetic,
  comparison and `SET @o = ?` use `value()`.
- A second reader gives the text as given: for a function's text arguments,
  LIKE, IS NULL, and what INSERT and UPDATE store from a bare `?` (with a
  string's type). A bare `?` in a SELECT list under DECIMAL shows that text
  too; under an integer or DOUBLE it shows `value()`.
- The sites: `to_text(evaluator.value(...))` in `session.cpp` where a row is
  sent (a table's SELECT, a join's, a SELECT without FROM, the grouped one);
  `stored_text(...)`'s callers (INSERT, ON DUPLICATE KEY UPDATE, `assign()`)
  and `ddl.cpp`'s.

- CAST(? AS CHAR) and LIKE read the text given ('12x' under an integer is
  '12x' and is LIKE '12%'); IS NULL reads no number and so warns of nothing.
- A PREPARE text of blanks, or of one `;`, is 1065; one of a comment 1295.

The split of the session's functions (chosen 2026-12-11):

- `leading()` and the integer read of CAST AS SIGNED go to
  `exec/number_text.h` and `.cpp`; `cast.cpp` uses them from there.
- `Evaluator`: `given(e)` (the text as given, else `value(e)`), `shown(e)` (a
  select item: `given` under DECIMAL), `stored(e)` (value and type for a
  column: `given` with a string's type).
- `parse_text(text, placeholders)` reads text already converted and throws
  without recording; `parse()` converts, calls it and records.
- `prepare()` keeps the diagnostics and calls `add_prepared(statement)`;
  PREPARE, run inside `execute()`, calls `add_prepared` itself.
- `run_named()` (EXECUTE): finds the name, counts USING, types the values
  (`typed_parameters`), swaps `_database` and calls `run()`; `execute()`
  around it sends the columns and keeps the diagnostics, once. After a DROP
  DATABASE of the session's own database, that is gone too.

## GROUP_FLAG and a number cast to BINARY

Probed on MySQL 8.4.13, 2026-12-11.

- GROUP_FLAG (bit 32768, shown as NUM) is set on a nullable column or
  expression that a temporary table groups by: `GROUP BY UPPER(a)`,
  `GROUP BY CAST(a AS BINARY)`, and one table's `SELECT DISTINCT UPPER(a)`.
  Not on an expression that is only made of grouped columns
  (`CAST(a AS BINARY)` under `GROUP BY a`), nor on MAX, with a DISTINCT
  aggregate, or when DISTINCT's list holds a whole key.
- SELECT DISTINCT over a join sets it on neither columns nor expressions;
  GROUP BY over a join does.
- A DOUBLE or FLOAT cast to BINARY is as long as the number's own type
  (`1e0` 3, a DOUBLE column 22, `-d` and `'1'+0` 23, a FLOAT column 12); cast
  to CHAR it counts 22 characters (a FLOAT column 12).
- Not followed: a DISTINCT or GROUP BY whose row WHERE fixes by its key
  (`WHERE n = 1`) sets no GROUP_FLAG; Kvasir's DISTINCT does not look.

## The protocol's prepared statements keep their types too

Probed on 8.4.13 with `build/stmt_probe.py` (a wire client for the reference
server alone; its answers are in `build/stmt_probe1.out` and
`stmt_probe2.out`). COM_STMT_EXECUTE follows EXECUTE's rule, so `bind()` goes
through `typed_parameters()`:

- A type is kept until a value of a wider class or, for an integer, of the
  other signedness; then every parameter takes its value's type, NULL the one
  inferred at the prepare. 1, 'x', 1 is LONGLONG three times, 'x' being 0 with
  1292 "Truncated incorrect INTEGER value"; '1.5' there makes it a DECIMAL.
- The order of classes is string, integer, DECIMAL, DOUBLE, then the dates and
  times (`build/stmt_probe3.out`): DATE and TIME replace each other, DATETIME
  replaces DATE and is kept over DATE and TIME, TIME is kept over DATETIME,
  each losing what it cannot hold. Kvasir keeps a DATETIME over a DATE, at
  midnight, and otherwise gives a date or time its own type. Under a kept TIME
  1 is 00:00:01, and 'x' 1292 "Truncated incorrect time value: 'x'". Under a kept DATE a 1, a 1.5
  or an 'x' is 1292 "Incorrect datetime value: 'x'", and 20260102 is the date.
- A blob is a string. A typed NULL is NULL.
- LIMIT ? takes a string here ('1x' is 1, no warning); 1.5 and a DECIMAL are
  1210, and -1 is 1690 "signed integer value is out of range in
  'mysqld_stmt_execute'". It too goes unchecked once another type has changed:
  Kvasir goes on refusing, as under EXECUTE.
- MySQL sends text in a DATE column's binary row for a value it could not read
  as one. Kvasir answers NULL there: a client could not read the other.
- A statement runs in the database current at its prepare, and what EXECUTE's
  PREPARE refuses with 1295 the protocol's does too.
- A parameter beside an operand takes that operand's type at the prepare: an
  integer column of any table of a join, or of a derived table (through `*`, a
  renamed column, an expression or a UNION), makes it an integer; a DECIMAL
  one a DECIMAL; a string one a DOUBLE in arithmetic.
