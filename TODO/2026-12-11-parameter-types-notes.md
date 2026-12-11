# The type of a parameter at the prepare - what MySQL 8.4 answers

Observed on the 8.4.13 reference server, 2026-12-11, from the parameter
definitions COM_STMT_PREPARE sends. The probes are `build/param_matrix.py` and
`build/param_mixed.py` (22 places by 49 neighbours, and the mixed cases);
their answers `build/param_matrix.out`, grouped in `.short`, and
`build/param_mixed.out`, all ignored by git.

## The rule

- An operator or function that types its operands together gives a parameter
  the type of its **first operand, left to right, whose type is known**. The
  others do not count: `? IN (i, d)` and `COALESCE(i, d, ?)` are integers,
  `? IN (s, i)` a string, `? BETWEEN dt AND s` a DATE.
- An expression made only of parameters has no type yet, and takes its
  parent's: `(? + ?) + d`, `-? = d`, `ABS(?) = d`, `COALESCE(?, ?) + d` and
  `IF(i, ?, ?) + d` are DECIMAL; `(? + ?) = i` integers. One typed inside is
  settled there: in `(? + 1) + 1.5` and `d + (? + i)` the `?` is an integer.
- It does not pass into a subquery (`(SELECT ?) + i` is a string), nor through
  what types its own operands: CONCAT, a comparison (`(? = ?) = d`), AND, IS
  NULL.
- With nothing known anywhere, the place's own default holds (below).

## The type given, by the known operand's

| Known operand | Parameter |
|---|---|
| any integer, TRUE, COUNT, LENGTH, a comparison | LONGLONG 21, signed or unsigned as it is |
| DECIMAL, SUM or AVG of an integer, `i / 2` | NEWDECIMAL 67, 30 decimals |
| FLOAT, DOUBLE | DOUBLE 23, 31 |
| VARCHAR, CHAR, ENUM, a string | VAR_STRING 65532, in the operand's collation |
| a latin1 column | VAR_STRING 262140, reported in the connection's collation |
| TEXT | BLOB type, 4294967295, connection's collation |
| VARBINARY, NULL, X'41' | VAR_STRING 65535, binary |
| BLOB | BLOB type, 4294967295, binary |
| DATE, CURDATE() | DATE 40, 0 decimals |
| DATETIME, TIMESTAMP, NOW() | DATETIME 104, 6 decimals |
| TIME | TIME 68, 6 decimals |
| YEAR | YEAR 4, unsigned |
| BIT | BIT 64, unsigned |
| JSON | JSON 4294967292 |

A user variable never set (`@u`) is not a known type: the place's default.

## The places

- Operands typed together: `+ - * / % DIV`, MOD(), the comparisons and `<=>`,
  BETWEEN, IN, `| & ^`, COALESCE, IFNULL, NULLIF, GREATEST, LEAST, INTERVAL(),
  FIELD, STRCMP. IF types its second and third together. CASE types its value
  with the WHENs, and its THENs with ELSE. A row compares item by item.
- Default when none is known: DOUBLE for `+ - * / %`, unary minus, ABS, SUM,
  AVG, POW, SQRT, FLOOR, CEILING, SIGN, RAND; LONGLONG for DIV; binary string
  for `| & ^ ~` and the left of `<<`; a string for the rest.
- A fixed type whatever stands beside it:
  - integer: AND, OR, XOR, NOT, IF's condition, WHERE ?, the right of `<<`,
    LEFT, SUBSTRING, REPEAT, LPAD and LOCATE's numbers, ROUND and TRUNCATE's
    second, CHAR, ELT's first, CAST AS SIGNED and UNSIGNED, INTERVAL ? DAY.
    LIMIT is unsigned.
  - DECIMAL: ROUND, TRUNCATE and FORMAT's first, FROM_UNIXTIME, CAST AS
    DECIMAL, INTERVAL ? SECOND.
  - string: CONCAT, LIKE (binary beside a binary operand), REGEXP, LENGTH,
    UPPER, REPLACE, HEX, MAX, COUNT, GROUP_CONCAT, IS NULL, SET @z, DO, a
    searched CASE's WHEN. BINARY ? and CAST AS BINARY are binary.
  - DATETIME: DATEDIFF, YEAR, DATE_FORMAT, TIMESTAMPDIFF, UNIX_TIMESTAMP, CAST
    AS DATETIME and AS TIME. DATE: CAST AS DATE, `? + INTERVAL 1 DAY`.
- INSERT's, REPLACE's, ON DUPLICATE KEY UPDATE's, INSERT ... SELECT's and
  UPDATE's value is of its column's type by the table above; an expression
  there is typed by its own operands (`VALUES (? + 1)` into a DECIMAL is an
  integer).
- It holds in WHERE, ON, HAVING (an alias too), ORDER BY, subqueries (the
  outer query's columns too), derived tables and each part of a UNION. A bare
  `SELECT ?` in a UNION is a string.
- `? IN (SELECT d ...)`, `? = ANY`, `? > ALL` and `(?, 1) IN (SELECT d, i ...)`
  are DECIMAL as a term of WHERE or ON, for a plain query; a string in a select
  item, HAVING, ORDER BY, under OR or NOT, or for a UNION or an aggregate's
  query. `? = (SELECT d ...)` is DECIMAL everywhere. Kvasir takes the
  subquery's type everywhere (ACTIVE.md, Decisions).

## The shape for Kvasir (decided 2026-12-11)

- **Settled inside `Evaluator::type()`, not by a second walk of the
  statement.** Every expression of a described SELECT is typed through it,
  with the right columns in scope: nested, correlated and derived queries, ON,
  HAVING and its aliases, ORDER BY. `infer_parameters()` builds its own
  sources instead, and would have to copy all of that. So `EvalSettings` gets
  a table of parameter slots, set only while a statement is prepared, and
  `type(e)` settles the parameters under `e`, from the top down, before it
  types it. The types go where `_parameters` points (`unbound` in
  `add_prepared()`), and are read from there when the SELECT is described.
  A slot is settled once.
- A public `settle(expr)` beside it: `select_groups()` types an aggregate's
  arguments alone (`rows.type(*arg)`), so it must settle the call first, or
  the `?` of SUM(?) is taken for a bare one.
- EXISTS is typed without its query (`subquery_type()`), so settling has to
  ask `query_columns()` for it.
- Types memoised in `Evaluator::_known` must not be asked for before the
  parameters under them are settled.
- INSERT, UPDATE and DELETE are not described at the prepare: a scope each
  (`TableColumns` for one table, `join_from()` for several, as at the execute)
  for SET's and VALUES' values and WHERE. A refusal there is left to the
  execute, as now; an unknown column in SET is still refused at the prepare.
- **LIMIT needs a mark of its own.** `typed_parameters()` takes an unsigned
  inferred type for a LIMIT's; beside a BIGINT UNSIGNED a parameter is
  unsigned too. `PreparedStatement` keeps which parameters are LIMITs.
- A string parameter is told to the client in its neighbour's collation and
  length, and runs as `string_parameter()` (or binary), since its
  coercibility is a literal's whichever it is.
- A DATE's, DATETIME's and TIME's text conversion at the execute is
  `as_temporal()`, already there.
- Kvasir has YEAR columns, and no BIT, JSON or ENUM ones.
- EXECUTE needs no new rule: `typed_parameters()` starts from these types.
- INSERT ... SELECT with parameters, refused at the prepare (1235) for want of
  this, can follow once SELECT's are settled.

## The code (planned 2026-12-11)

- `struct ParameterTyping` in `expression.h`: the parameters (the session's
  `unbound`), and for each whether it is settled and the type the client is
  told. `EvalSettings::typing` points to it, set by `eval_settings()` from a
  session member that only `add_prepared()` fills.
- `Evaluator::settle(e, condition)` public, in a new
  `kvasir/exec/parameter_type.cpp`; `type()` calls it first. `condition` is for
  a WHERE, ON or HAVING, whose bare `?` is an integer: the session calls it so
  before it types one. `Known` gets `settled`, so each expression is settled
  once.
- One recursive function over (expression, parent's type if any): a
  placeholder takes it, or a string. `group(operands, parent, default)` finds
  the first operand that is not open and gives its type to all; else the
  parent's; else the default. An expression is open when it is a placeholder,
  a user variable with no value, or one that passes its parent's type down
  with every operand open.
- `neighbour(ResultType)`: the table above as two types, told and run. Told
  length of a string: 65535 bytes in whole characters of its set; `reported()`
  then gives 65532 and 262140. YEAR runs as an unsigned integer.
- `info`'s order of types must not matter: a slot once settled stays.

### Where the session calls it (read 2026-12-11, before any code)

- `type()` settles before its shortcut for leaves: a bare `?` is a leaf.
- With `condition`: the WHERE of `select_from_table`, `select_joined`,
  `select_groups`, `change_rows` and `change_joined`; the ON in `join_from`;
  HAVING. A SELECT without FROM never types its WHERE while describing: it
  must settle it.
- `select_groups` types an aggregate's arguments alone, before the call: it
  must settle the whole call first, over the rows, or SUM(?) is a string.
  It also types WHERE, then GROUP BY, before the select items.
- `EXISTS` returns a boolean without typing its query: settling asks for its
  columns. ORDER BY and HAVING through an alias reach an expression already
  settled.
- `add_prepared()` fills `params` before the SELECT is described: after it,
  from the told types. A LIMIT's `?` is known today by its unsigned type;
  beside an unsigned column that is no longer so, and the statement keeps a
  mark for each (`AnUnsignedParameterIsNotALimit`).
- INSERT, UPDATE and DELETE are not run at the prepare: an evaluator over
  `TableColumns`, `join_from` or `UpsertColumns` settles their values, SET, ON
  DUPLICATE KEY UPDATE and WHERE. A bare `?` given to a column takes the
  column's type. An error met there is left to the execute, but for a table or
  a SET column that is not there, refused at the prepare as now.

### What each operator gives and passes down

- Passing the parent's type down, with the default when there is none: unary
  minus, ABS, FLOOR, CEILING, + - * / % (DOUBLE); COALESCE, IFNULL, NULLIF,
  IF's and CASE's results (string).
- By their own operands alone: comparisons, IN, BETWEEN, STRCMP, TIMEDIFF, a
  CASE's operand with its WHENs (first known, else string); DIV (else
  integer); `| & ^` (else binary 65535).
- Fixed: SIGN, SQRT, POW DOUBLE; ROUND and TRUNCATE DECIMAL, then integer;
  `~` binary; `<< >>` binary, then integer; AND, OR, XOR, NOT, IS TRUE, IF's
  condition integer; IS NULL, LIKE, its ESCAPE, a searched CASE's WHEN string
  (LIKE beside a binary operand, binary). `@z := ?` a string.
- Rows compare element by element. A type does not pass into a subquery.

## Settled by a third probe (`build/param_more.py`, `.out`)

- SUM and AVG give DOUBLE whatever their parent is; MAX, MIN and COUNT a
  string. `SUM(i) > ?` is a DECIMAL, `COUNT(?) = ?` a string and an integer.
- Pass their parent's type down: unary minus, ABS, FLOOR (`FLOOR(?) = 1.5` is
  DECIMAL), COALESCE, IFNULL, NULLIF, IF's and CASE's results, + - * / %. Do
  not: SQRT, POW (DOUBLE), ROUND (DECIMAL), `| ~` (binary), DIV (integer).
- `SELECT EXISTS(SELECT 1 FROM t WHERE d = ?)` is DECIMAL; `SELECT 1 WHERE ?`
  an integer; `HAVING i > ?` an integer; MOD(?, ?) DOUBLE.
- `bu = ?` (BIGINT UNSIGNED) is an unsigned parameter. A signed 5 makes it
  signed, as the known rule for the other signedness says: `bu + ?` is 22
  long at the prepare and 21 after. 'x' there reads 0 with "INTEGER value".
- COALESCE(NULL, ?): binary 65535, kept as such for 'ab'; after a 1 it is an
  integer, and 'ab' then 0 with 1292.

## The functions (`build/param_fns.out`, `build/param_last.out`)

- `HAVING ?`, `ON ?` and `? IS TRUE` are integers. A fixed type passes down as
  a parent's does: `NOT (? + ?)`, `WHERE -?` and `LEFT('a', ? + ?)` integers,
  `CONCAT(? + ?, 'a')` and `MAX(? + ?)` strings.
- DATETIME: every date part, LAST_DAY, TO_DAYS, TO_SECONDS, WEEK's and
  YEARWEEK's first (the mode an integer), TIME_FORMAT's first, EXTRACT, TIME(?),
  CAST AS TIME. DATE: DATE(?). TIME: ADDTIME, SUBTIME, TIME_TO_SEC.
- TIMEDIFF types its two together, a string when neither is known.
- FROM_DAYS, MAKEDATE integers; MAKETIME two integers and a DECIMAL;
  SEC_TO_TIME and FROM_UNIXTIME DECIMAL; STR_TO_DATE strings.
- DATE_ADD's first: DATETIME for a unit with a time in it, else DATE. Its
  count: DECIMAL for SECOND, a string for a compound unit, else an integer.
- STRCMP types its two together. CEILING and FLOOR pass their parent's down;
  SIGN is DOUBLE. STD, VARIANCE and kin DECIMAL; BIT_AND, BIT_OR and BIT_XOR a
  binary string of 511.
- CAST AS CHAR CHARACTER SET latin1 is 262140 long, as beside a latin1 column.
  `? COLLATE utf8mb4_bin` is a string flagged BINARY.

## At the execute (probed 2026-12-11, `build/param_exec.py`)

The rule of `TODO/2026-12-11-syntax-gaps-notes.md` holds from each type:

- DECIMAL beside `d`: '1.5x' reads 1.5 with 1292 "Truncated incorrect DECIMAL
  value: '1.5x'" (`d = ?` is 1, `d + ?` 3.000... with 30 decimals); 1 stays a
  DECIMAL; a DOUBLE value makes it a DOUBLE, kept after.
- DOUBLE beside `r`: the same with "DOUBLE value". A string beside `s`: 1.5
  is a DECIMAL there, and `s = 1.5` compares as DOUBLEs.
- DATE beside `dt`: '2026-01-02' and 20260102 are the date; 'x' and 5 are NULL
  with 1292 "Incorrect datetime value: 'x'", so IFNULL(?, dt) gives `dt`;
  '2026-01-02 03:00:00' is not equal to the date, so its time is not lost.
- DATETIME beside `dm`: '2026-01-02' is midnight, 1 is NULL with the same
  1292. TIME beside `tm`: '03:04:05.5' is the time, 30405 is 03:04:05.
- IFNULL(?, d) has the parameter's 30 decimals; IFNULL(?, i) of 'x' is 0 with
  "Truncated incorrect INTEGER value".
- COALESCE(NULL, d, ?): the NULL counts as a known operand, so the parameter
  is a binary string and the column a string (250, 1048560).

## A DATE's parameter given a time (probed 2026-12-11, `build/fresh.out`)

Each value on a fresh prepare beside a DATE, DATETIME and TIME column, with a
DECIMAL's parameter beside it to show when every type is taken again:

- Kept DATE: a value that is a whole date and time ('2026-01-02 03:00:00',
  '20260102030000', the numbers of 14 digits, midnight included) is a DATETIME
  and every parameter takes its value's type, for good; so `dt = ?` is 0
  with 03:00. A date alone, text or number, leaves it a DATE; so does one that
  cannot be read whole ('x', 5, '2026-01-02x', '2026-01-02 03:00:00x'), with
  1292.
- When another parameter has the types taken again, a text that is a date is a
  DATE, though its parameter was a DATETIME.
- Kept DATETIME or TIME: no value of a text or number changes it.

## What a comparison reads, and dates merged (probed 2026-12-11, `build/if.out`)

- An integer's parameter compared with a DECIMAL or a DOUBLE in IN, BETWEEN or
  CASE is read again from its text as that: '1.5' IN (7, 1.50) is 1. IN and
  CASE read it for each item, BETWEEN once for both ends. Decided: read again
  at the comparison (`Evaluator::reread`), as the type a client is told of
  stays the integer's.
- IFNULL, COALESCE, IF and CASE over dates alone take the type a set
  operation's column does, so `merged()` asks `joined_type()` and the rule is
  written once. A date beside a number or a YEAR is a string.
- Decided: how often a parameter's text warns is left as once for each read.
  MySQL's count follows its plan (once for `d = ?` in WHERE, five times over
  three rows for `i = ?`); the gate's statement reads one row, where both warn
  once, and the difference is in `docs/mysql-compatibility.md`.

## How a date held as text is told (probed 2026-12-11)

- IFNULL, COALESCE, IF and CASE over dates: the date's type, in the
  connection's character set, its length in that set's bytes, without BINARY
  (DATE|255|40|0|). NULLIF over a date: a VAR_STRING of the same length, 31
  decimals. A scalar subquery with a FROM: as IFNULL; (SELECT CURDATE()) is
  DATE|63|10|0|BINARY. MAX of one is as its argument.
- Through a temporary table (GROUP BY, DISTINCT, a derived table that is not
  merged) it is DATE|63|10|0|BINARY; NULLIF's is a VAR_STRING with 0 decimals.
- A merged derived table's column keeps it; over one, CONCAT(a, 'x') is 11
  characters and IFNULL(a, a) a DATE of 40.
- Under latin1 results it is latin1 (8), length 10, a derived DATE as well.
- Arithmetic reads the date: IFNULL(dt, dt) + 0 is a LONGLONG of 10. NULLIF(dt,
  1) + 0 is 20260102 as a DOUBLE in MySQL, a LONGLONG here (known difference).
- Decided: the told form is carried beside the type (`ResultType::told_as`)
  and applied as the columns are sent, since computing over it needs the
  date's own type and length.
- AND and OR stop at a left that decides; but a right that is a constant is
  read beside a left that is not (`i = 8 AND 1/0 = 1` warns, `0 AND 1/0` does
  not). Decided: a subquery on the right is not read when the left decides.
  MySQL does so for a correlated one; an uncorrelated one it reads early, so
  one of two rows is 1242 there even when no row needs it (known difference).
- MIN and MAX of any date or time, a column or an expression: told as IFNULL
  of one is; through GROUP BY's temporary table, as the date itself.
- ORDER BY over a derived table makes no temporary table's fields of its
  expressions (CONCAT keeps 31 decimals, a number BINARY), as it does over an
  information_schema view.

## INSERT ... SELECT, and what a column types (probed 2026-12-11)

`build/param_inssel.py` and `build/param_inssel2.py`, with their `.out`.

- The column's type goes to a bare parameter and into an expression with none
  of its own (`-?`, `ABS(?)`, `? + ?`, IFNULL, IF, CASE), alike in VALUES,
  SELECT and UPDATE. "An expression there is typed by its own operands" above
  holds only where one of them has a type.
- A SELECT's items take their columns' in every part of a set operation, after
  `*` is expanded; not in a subquery, a derived table or an aggregate.
- The columns (1054, 1110), the count (1136), the source and ON DUPLICATE KEY
  UPDATE's names are checked at the prepare, VALUES' too.
- Code: `Session::_into` holds the columns' types while the source is
  described; each item is settled into its own before it is typed
  (`settle_item`), since only there is its place known once `*` is expanded.

### Text in a parameter typed as a number (probed 2026-12-11)

`build/inssel3.out` to `build/inssel8.out`, `build/datenote.out`.

- Text the parameter's type holds whole is converted ('1.0' after a DOUBLE is
  stored `1` in a VARCHAR). Any other stays text for the column, through
  VALUES and through a SELECT's bare `?` alike, with FROM, DISTINCT or GROUP
  BY: '7x' into an INT is 1265, 'é' 1366, too long a text 1406. `ABS(?)` reads
  it as a number (1292).
- 1366 for an INT or DECIMAL column shows a parameter's bytes outside
  printable ASCII as `\xHH`, all of them; a literal's or a user variable's as
  they are, and 1292 for a date column too.
- A set operation takes the parameter by its own type first: '1.0' after a
  whole number is 1.000000000000000000000000000000 (1406 in a VARCHAR(9), one
  row with `UNION SELECT 1`); '7x' where it is a DECIMAL is 1366 "Incorrect
  decimal value: '7x' for column '?' at row 1", and where it is an integer 7,
  without a warning; with IGNORE 7 too.
- Any set operation shows a DECIMAL parameter or variable at 30 decimals
  (`SELECT @h UNION SELECT 1`), where alone it has its value's own.
- The note 1292 for a DATETIME stored in a DATE words it in whole seconds,
  rounded; a string or number keeps its text.

### ON DUPLICATE KEY UPDATE over a SELECT (probed 2026-12-11, not yet done)

- It may name any column of the source's tables, selected or not (`w`, `z.w`,
  `m.s`), a derived table's too, but not the SELECT's aliases (1054).
- A name both the target and the source have is ambiguous (1052), even where
  it is the target's own: `s = s`, `n.v` when the source is also `n`.
- From a source with GROUP BY, an aggregate or a set operation, none can be
  named (1054), and a name the target has is then its own. DISTINCT, and HAVING
  with neither, allow it (an earlier note here said DISTINCT did not): under
  DISTINCT a column not selected is the first row's met, and does not itself
  make rows distinct (`build/upsert-source3.out`).
- The assignment's left side is always the target's: `s = 5` where the source
  has `s` too is taken, `w = 5` and `m.s = 5` are 1054.
- Over a join, a bare name two of its tables have is 1052, unless USING merged
  it; an outer join's missing side is NULL. A correlated subquery in the value
  may read the source (`build/upsert-source2.out`).
- The source's own errors come first (1136, 1054 in its WHERE); PREPARE gives
  1052 and 1054.

### A FLOAT between queries (probed 2026-12-11, a defect here)

- MySQL keeps the whole float through INSERT ... SELECT (a column, COALESCE,
  MAX), derived tables, scalar subqueries and UNION ALL: 16777217 in a FLOAT
  arrives as 16777216, 0.1 in a DOUBLE as 0.10000000149011612, though both are
  shown in six digits (`build/float-copy.out`). Here they arrive as shown.
