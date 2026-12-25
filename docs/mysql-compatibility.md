# Compatibility with MySQL 8.4

What of MySQL 8.4 a Kvasir node covers, what it does not, and where its answers
are known to differ. The specification is the MySQL 8.4 Reference Manual and the
MySQL client/server protocol. Coverage is checked by the tests and by the
differential gate in `kvasir/test/differential/`, which replays statements and
compares every column's type, length, flags, value and error with the recorded
answers of a MySQL 8.4.13 server.

A statement that is not covered is refused, either as not supported (1235) or as
a syntax error (1064).

## SQL covered

- **Queries.** SELECT with inner and outer joins, derived tables, subqueries,
  grouping, and UNION, INTERSECT and EXCEPT.
- **Changes.** INSERT, with IGNORE, ON DUPLICATE KEY UPDATE and SELECT; REPLACE;
  UPDATE and DELETE over one table or several.
- **Definitions.** Creating and dropping databases and tables, with primary,
  unique and secondary keys, and changing a database's character set and
  collation.
- **Descriptions.** SHOW DATABASES, SHOW TABLES, SHOW CREATE DATABASE and SHOW
  CREATE TABLE.
- **Transactions.** READ COMMITTED, REPEATABLE READ and SERIALIZABLE, row locks,
  locking reads, the lock wait timeout and deadlock detection. READ UNCOMMITTED
  is served as READ COMMITTED. SET TRANSACTION, for the session or the next
  transaction alone, and READ ONLY transactions, which refuse writes (1792).
  START TRANSACTION WITH CONSISTENT SNAPSHOT. SAVEPOINT, ROLLBACK TO and
  RELEASE SAVEPOINT, which keep the locks MySQL keeps.
- **Prepared statements**, through the protocol's commands and as SQL: PREPARE,
  EXECUTE ... USING and DEALLOCATE PREPARE.
- **Types.** The integer, decimal, floating-point, character, binary, text, blob
  and temporal types.
- **Functions.** The aggregate, flow control, string and date functions, and the
  basic arithmetic ones.
- **Character sets.** utf8mb4, utf8mb3 (and its older name utf8, with MySQL's
  warnings), latin1, ascii and binary, for columns, tables and databases, for
  what a session sends and is sent (SET NAMES, SET CHARACTER SET, the handshake
  and the character set variables), and before a literal (`_latin1'...'`,
  `N'...'`). Text is converted between them, with MySQL's warnings where a set
  lacks a character.
- **Collations.** utf8mb4_0900_ai_ci and utf8mb4_0900_as_cs, from Unicode's UCA
  9.0.0 table with every character weighed; utf8mb4_unicode_ci and
  utf8mb3_unicode_ci, from the UCA 4.0.0 table; the general_ci collations;
  latin1_swedish_ci; and the binary ones. Language tailorings are not built.
- **information_schema.** SCHEMATA, TABLES and COLUMNS.

## SQL not covered

- ALTER TABLE, CREATE INDEX and temporary tables.
- A database's ENCRYPTION 'Y' and READ ONLY = 1.
- SHOW CREATE TABLE of one of information_schema's views.
- Foreign keys, CHECK constraints, generated columns and partitioning.
- Common table expressions, window functions, GROUP_CONCAT, the JSON aggregates,
  WITH ROLLUP and regular expressions.
- Views, stored programs and triggers.
- UPDATE IGNORE and EXPLAIN.
- COMMIT's and ROLLBACK's AND CHAIN and RELEASE.
- Storing under a non-strict sql_mode: a value that does not fit its column is
  refused as under STRICT_TRANS_TABLES, where MySQL stores what it can and
  warns. INSERT IGNORE does that.
- CAST(x AS YEAR).
- Index hints (USE, IGNORE and FORCE INDEX) and SQL_BIG_RESULT.
- Users, roles and grants. Accounts come from the node's settings.
- Full-text and spatial indexes.
- The BIT, ENUM, SET, JSON, VECTOR and spatial types.
- Every other character set, and time zones other than UTC and numeric offsets.

## Protocol

Protocol version 10, for clients of the 4.1 protocol.

- **Covered.** The TLS upgrade, sign-in with caching_sha2_password, text queries,
  prepared statements with binary rows and long data, choosing a database, ping,
  statistics and connection reset.
- **Not covered.** Cursors, several statements in one query, changing user on an
  open connection, compression, replication, the X Protocol and Unix sockets.

`max_allowed_packet` is set when a node starts (`--max-allowed-packet`), from
1024 bytes to 1 GiB, 64 MiB by default, and bounds what MySQL's does: a command,
each parameter sent as long data, and the results of the string functions and
CAST. A start value out of that range is refused, where MySQL adjusts it. SET
GLOBAL does not change it yet.

Sign-in happens only over TLS 1.2 or later. The exchange that sends a password
under an RSA key is refused, and so are certificates, key exchange and signatures
that use RSA. Stored credentials are Argon2id hashes, not MySQL's format.

Key exchange is post-quantum first: a node offers Dannan's Suite, the hybrid
X25519MLKEM768, before anything else, and a client that offers it agrees it, asked
for its share if it sent only a classical one (0.2.0 did not ask).
Today's MySQL clients offer only classical groups (X25519, P-256, P-384) and check
only classical certificates (ECDSA or Ed25519), so the node also takes these,
each under a named Relaxation that is WARNed at every handshake using it:

| Relaxation | What it lets through | Refused by |
|---|---|---|
| `mysql.groups` | a classical key exchange group | `--tls-relaxations-mysql-groups-refuse` |
| `mysql.certificate` | the node's own classical certificate | `--tls-relaxations-mysql-certificate-refuse` |

With `mysql.groups` refused the node serves post-quantum key exchange only, and
a client offering only classical groups fails its handshake. With
`mysql.certificate` refused, a node whose certificate is classical does not
start; give it an ML-DSA certificate. RSA is refused in either case.

## Known differences

- Subqueries: MySQL's optimizer changes some result columns' flags by its
  plan (a semijoin's outer key flags; an outer column read by a correlated
  aggregate loses NOT_NULL); the gate selects columns without key flags
  there.
- Temporal: time_zone SYSTEM is UTC; named zones are 1298; a TIME cast to
  DATE or DATETIME is refused, and so is one COALESCE, IF or CASE chooses
  beside a date; GREATEST and LEAST over mixed temporal types are not yet
  typed as MySQL types them. Not yet: CONVERT_TZ,
  PERIOD_ADD, PERIOD_DIFF, GET_FORMAT, TIMESTAMP(expr, time), lc_time_names
  other than en_US.
- Joins (kept by the fixed-plan ruling): where MySQL's optimizer reads
  another table first, key flags of a sorted join may differ; a one-row
  table MySQL reads as a constant may differ; with no ORDER BY the row
  order is the plan's.
- Not yet checked on the reference server: LPAD or RPAD with a NULL length.
- ZEROFILL's zeros, read as text from a derived table's expression: kept for
  NULLIF and lost for IF and an ungrouped MAX. MySQL keeps them where it
  merges the derived table or the expression is a MAX, else loses them.
- NULLIF evaluates its first argument once for its value, so a warning in it
  is given once; MySQL evaluates it twice.
- A handshake asking for a character set Kvasir does not convert leaves
  utf8mb4; character set and collation variables refuse one (1235), and
  collation ids (1232).
- REPEAT of a utf8mb3 system variable past 16 MB is a LONG_BLOB (MySQL: a
  MEDIUM_BLOB).
- A constant string read as an integer ('2x') warns once; MySQL twice.
- AND and OR do not read their right where the left decides, and so not a
  subquery there. MySQL reads one that names no outer column before any row,
  so one of two rows is error 1242 there even when no row needs it.
- A number selected beside `IN (SELECT ...)` keeps its BINARY flag; MySQL drops
  it where it runs the subquery as a semijoin.
- NULLIF over a date or time is computed with as that date or time:
  `NULLIF(dt, 1) + 0` is a LONGLONG, in MySQL a DOUBLE of the same value.
- A parameter whose text is not wholly a number warns (1292) each time it is
  read, once a row. How often MySQL warns follows its plan: once for `d = ?`
  in WHERE, more than once a row for `i = ?`.
- INSERT's SELECT that is a set operation reads '7x' in an integer parameter
  as 7 with warning 1292; MySQL warns of nothing. Refused in a DECIMAL one
  (1366), the error names column `?`; MySQL names the operation's column.
- HEX of a computed DOUBLE past a BIGINT's range, `HEX(-1e30)` say, is the
  nearest BIGINT's; MySQL refuses it (1690).
- A FLOAT inside CONCAT turns to exponent notation later than MySQL's.
- Arithmetic on a bare NULL literal is DOUBLE 23/31; MySQL's lengths are
  smaller.
- A statement that waited for a lock releases and retakes its earlier
  locks; MySQL keeps them.
- A row compared with a row of constants reads a quoted number beside a BIGINT
  as a DOUBLE, so past 2^53 `(b, 1) = ('9007199254740993', 1)` also matches
  the neighbour; MySQL compares that exactly.
- Locking reads lock the rows WHERE keeps; only a single-column integer
  primary key's bounds narrow a range lock.
- DROP TABLE, TRUNCATE TABLE and DROP DATABASE do not wait for the
  transactions using a table; MySQL's wait on a metadata lock, up to
  lock_wait_timeout. Instead a transaction that wrote the table, or locked rows of it, is refused at its
  commit and rolled back whole (1213), and one whose snapshot is older than a
  table made since cannot read it (1412, as MySQL). MySQL has no error for such
  a commit, since its DROP waits; 1412 there would say the transaction is still
  open.
- SET GLOBAL TRANSACTION, as every SET GLOBAL, is refused (1235).
- FOR UPDATE on an information_schema view is read; MySQL refuses it (1142).
- ON DUPLICATE KEY UPDATE naming a column of INSERT ... SELECT's source reads
  the row being inserted. Under a bracketed SELECT with its own ORDER BY and
  another outside, MySQL can read the last row it sorted instead.
- GROUP_CONCAT, the JSON aggregates and WITH ROLLUP are refused (1235).
- An engine other than InnoDB is unknown. Column names compare
  case-insensitively in ASCII only.
- A reply's status flags are autocommit, in-transaction, in a READ ONLY
  transaction and a dropped database; MySQL also flags a statement that used no index.
- COM_STATISTICS: slow queries, opens and table counts are 0.
- SHOW DATABASES lists no mysql, performance_schema or sys.
- An alias holding a character past the BMP is accepted (MySQL: 3854); a
  name holding one becomes `?` in MySQL with warnings 1300 and 3854.
- DISTINCT over a table that WHERE makes one row by its key shows a DECIMAL's
  first 30 decimals, as over any other; MySQL shows them all there.
- information_schema: only SCHEMATA, TABLES and COLUMNS; TABLES lists none
  of its own views.
- Cursors (COM_STMT_FETCH) are refused.
- EXECUTE refuses a LIMIT's parameter that is not a whole number every time.
  MySQL stops checking it once another parameter's type has changed, and then
  takes -1 as no limit.
- A parameter before IN, ANY or ALL of a subquery takes the type of the
  subquery's column wherever it stands. MySQL does so only for a plain query
  as a term of WHERE or ON; elsewhere, such as in a select item, HAVING, or
  under OR or NOT, its parameter is a string.
- A prepared statement's parameter that met a DATETIME and then a TIME, or the
  reverse, takes the later value's own type. MySQL keeps the earlier type and
  loses the date.
- A value that cannot be read as the date or time its parameter keeps answers
  NULL. MySQL sends its text inside a binary date, which no client can read.
- A constant in a derived table MySQL merges into the outer query, selected
  beside an aggregate with no GROUP BY, is refused with 1140. MySQL takes it
  for the constant it is, and gives its value even when no row is found.
- IFNULL and COALESCE of a derived table's NULL and a DATETIME show the DATETIME
  with the digits it has. MySQL shows 31 zeros after the point.
