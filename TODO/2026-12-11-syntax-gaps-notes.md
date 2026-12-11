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
- None of that name: 1146. A view (information_schema's) answers other
  columns: `View`, `Create View`, `character_set_client`,
  `collation_connection`.

## ALTER DATABASE

- With no name it alters the session's database, and
  @@character_set_database follows.
- None of that name: 3503, SQLSTATE 42Y07, `Database 'nope' doesn't exist`.
- No option at all is a syntax error; a collation of another set is 1253.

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
