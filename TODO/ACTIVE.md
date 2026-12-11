# Kvasir - Active Work

Last updated: 2026-12-11, written for a session starting with no memory of
it. What landed, and how, is in `TODO/COMPLETED.md`; this file is the plan.

## Read, in this order

1. This file.
2. `TODO/2026-11-15-kvasir-design.md`: the design, the maintainer's rulings
   1 to 33 and what is still proposed.
3. `TODO/2026-11-20-commit-protocol.md`: the commit protocol for one range.
4. `TODO/2026-11-15-ack-levels-standard.md`: the four acknowledgement level
   names, a standard for the whole stack.
5. `TODO/COMPLETED.md`: what landed, with gate counts, newest first.
6. Before work that touches the cluster or another project: Mimir's design
   (`../mimir/TODO/2026-11-15-mimir-design.md`), the stack document
   (`../dagda/TODO/2026-11-03-stack.md`), Dannan's `docs/config.md`, its
   atomic commit design (`../dannan/TODO/2026-11-29-atomic-commit.md`) and
   Dagda's AcceptorStore design (`../dagda/TODO/2026-12-01-acceptor-store.md`).
7. The SQL notes: `TODO/2026-11-23-temporal-notes.md`,
   `TODO/2026-11-24-set-operations-notes.md`, `TODO/2026-11-24-subquery-notes.md`,
   `TODO/2026-12-10-character-sets-notes.md`,
   `TODO/2026-12-11-syntax-gaps-notes.md`,
   `TODO/2026-12-11-parameter-types-notes.md`.

## Resume here (2026-12-11)

- **No push to the forge** until the coordinator says so (its nodes are being
  measured, since 13:18Z on 2026-12-11). Commits stay local; GitHub still waits
  for a passed gate. Then bring the forge level: every branch, never forced.
- **The release run of 14:00Z, 2026-12-11** (a build machine; the mends of
  73603cd and the schedules; `build/merge-release.log`): 574 tests pass and 3
  fail, 4872 of 4877 statements. No claim is held. To mend, then run again:
  1. The overtaken proposer's schedule: **mended, not yet built or run.** A
     strict read carries the value, so it sends accepts and leaves its node a
     reserved ballot (Dannan 0.14.1, agreement.cpp:788: only a value-less read
     reserves nothing); node 0's commit then took one round, before the block.
     Node 2 now reads last, so the reservation is dead and node 0 prepares.
  2. The runs with a rule taken out: **mended, not yet built or run.**
     `Schedule` gives every failure, and each run names the one it expects.
  3. Statements (the reference server asked, 2026-12-11: `build/r2.out`,
     `r3.out`, `r4.out`). What MySQL does:
     - DIV's result has at most 21 digits (length 22), on either domain.
     - `a / b` has min(digits of a + decimals of b + increment, 65) digits,
       where Kvasir took a's whole digits and the clamped scale; the decimals
       of b count in full, past 30 too.
     - ROUND keeps the carry's digit when the result's scale, held to 30, is
       below the argument's decimals.
     - A derived table's DECIMAL column is held to 65 digits when it has
       decimals; a whole SUM, negated or not, keeps its 87 (length 88).
     - `GROUP BY ... WITH ROLLUP` is not supported (1235): that statement of
       session.sql goes, the code does not change; then record again.
  4. `ExecSessionTables.DoublesOfFixedDecimals` (exec_session_test.cpp:4424):
     `d / 3 = p / 3` is 1 here, and the test said 0. The reference server
     answers 1 (`build/r1.out`): the test is corrected, the code stands.
- **Step 4, SQL character sets, is done** for utf8mb4, utf8mb3, latin1,
  ascii and binary, in tables and sessions (COMPLETED.md); others by demand.
  Step 1 waits on Dannan 0.15.0, not tagged yet; it goes first when it lands.
  The syntax gaps (BINARY, SHOW CREATE, ALTER DATABASE, PREPARE as SQL) and
  INSERT ... SELECT with parameters are done and merged (COMPLETED.md). Next, in order:
  1. **Release 0.1.1 and its mends.**
     - 0.1.1 is tagged (394788f) and its packages are staged in
       `../tomcully-apt/incoming/kvasir/0.1.1/`. **Waits on the maintainer:
       sign and publish** (decided).
     - Its mends are on `develop` (177fbf6; GitHub and the forge), and every
       job of its hosted run passed. Its logs: the main checkout's
       `build/release-0.1.1`.
     - **`develop` is merged into this branch (10c3a92).** The first build
       stopped at `compare_elements`: a row side now carries its elements'
       expressions (`RowSide::exprs`). bdb0e8e built: 561 tests pass and 3
       fail, 4769 of 4794 statements (`build/merge-release.log`, 2026-12-11).
       Causes f to h are written since (bd63a9d), not built. The other
       failures are to be mended next.
       The eight causes are mended (1132bf8, with 47 statements and three unit
       tests more). That code, without those unit tests, built on node-c the
       same day: 563 tests pass and 2 fail, 4849 of 4858 statements. What is
       left is mended since (`build/m7.out` to `m10.out`), not yet built:
       a. A DECIMAL carries the words of nine digits its whole part was given
          where it was computed (`Decimal::text`): zeros pad its text only as
          far as the nine words go beside them. A difference, product or
          quotient below 1 takes none, and a sum keeps one for a carry that
          did not come. `x - 0` and `-x + 0` are differences, and keep
          81 decimals; `-x - 0` is a sum, and keeps 72.
       b. SUM and AVG are not held to 65 digits, but where a temporary table
          holds a SUM (GROUP BY, a window: 65 digits, 30 decimals). What is
          made of any expression but a literal counts 65 of its digits at the
          most (`counted_precision`); a quotient has 65 at the most, and ROUND
          and TRUNCATE 30 decimals.
       c. BETWEEN has no tolerance, but where both ends are one constant,
          which is `=`.
       Then: the release job again, and README's 4811 (twice) becomes 4858.
       Seen, not for this branch: DATE BETWEEN 'abc' AND 'abd' is 0 with
       warnings 1292 in MySQL, not 1525; r = IFNULL(NULL, '1x') does not warn.
       8. Statements to alter, not code: those using SQRT, GREATEST and FORMAT,
          which Kvasir has not, are split so the rest is still tested; one
          without ORDER BY gets one.
     - Rows beside rows of constants past 2^53 are left for later
       (docs/mysql-compatibility.md): MySQL's `(b, 1) = ('...993', 1)` is
       exact, its IN reads the string as a DOUBLE and answers with the
       neighbour alone. = ANY of a constant query was not probed there.
     - The rule of comparison, as the reference server answers: a constant
       beside a BIGINT column is taken as the nearest integer when that is in
       the column's range and the same DOUBLE, else all is DOUBLE; a DECIMAL
       column BETWEEN two strings is DOUBLE unless they are one string.
     - A cut literal's warning 1292 is never made an error by strict mode:
       MySQL cuts it as it reads the statement (`Warning::of_literal`).
  2. Done and merged (COMPLETED.md): the upsert over a SELECT's columns, SET
     TRANSACTION and READ ONLY, ZEROFILL as text, a transaction beside a DROP
     or CREATE, TRUNCATE TABLE, the utf8 names, savepoints. 0.1.0 has three of
     the defects they fixed: a transaction kept in part beside a DROP and
     CREATE, ROW_COUNT() after an error, and SET autocommit = 1 (a ROLLBACK
     after it undoes nothing). Left for later: FOR UPDATE on
     information_schema is 1142 in MySQL and not refused here
     (`build/set-transaction6.out`); the zeros of a derived table's
     expression (docs/mysql-compatibility.md).
     Never probe SET PERSIST or SET GLOBAL on the reference server: one did
     change it (put back 2026-12-11).
  3. **In progress, after the patch, branch `feature/collation-functions`** (the worktree, off
     `develop`): COLLATION(), CHARSET() and COERCIBILITY(), now 1235. The
     tests (parser, session, 216 recorded statements; README's count is 3883)
     were seen failing without the code. The code is committed at c69d0c7,
     on the forge: no warnings, 554 tests pass, and 3873 of 3883 statements
     (node-c, 2026-12-11; `build/tests2.log`). The other ten are step d.
     MySQL's answers are in `build/collation-fn.out` and `collation-fn2.out`
     to `collation-fn9.out` (each with its `.sql`). The rules:
     - The first two are VAR_STRING of 64 characters in the results' collation,
       held as utf8mb3_general_ci at coercibility 4, never NOT NULL, decimals
       31; the third BIGINT(10) NOT NULL.
     - COLLATION and CHARSET of a number, a time or NULL are `binary`.
     - Coercibility: 0 a COLLATE, 2 a column, CAST or a user variable (a
       number's or NULL's too, whose collation is `binary`), 3 a system
       variable of text or USER(), 4 a literal or a parameter, 5 a number or a
       time, 6 NULL; a function's is its strongest argument's. CONCAT(NULL,
       NULL) is 6, HEX and DATE_FORMAT 4, MAX(x) its argument's.
     - The argument is typed, never evaluated: no warnings, and a subquery of
       two rows is no error. A row is 1241.
     - COLLATION and CHARSET take exactly one expression in the grammar, so
       any other number is 1064 at the `)` or the `,`; DISTINCT and `*` are
       1064. COERCIBILITY with another number is 1582, with `*` 1064. All
       three stay names, and take a space before the parenthesis.
     - A parameter bound NULL first is 4 in the connection's collation; after
       an integer it stays 5 and `binary`.
     **A defect found with them**: a derived table's column keeps its
     expression's coercibility (0, 3 or 4 as well as 2), materialised or not,
     through nesting, joins, GROUP BY, subqueries and set operations (the
     parts' aggregated one). A string aggregate selected bare becomes 2, save
     a MIN or MAX of a plain column held in a materialised derived table's
     field, which keeps that column's. A HAVING alias is as coercible as its
     item. Kvasir reads all of these as 2. Steps, in order:
     a to c. (Done: the statements, the functions, the derived column.)
     d. Mend the ten, each probed (`collation-fn7.out`). All the edits are
        written (2026-12-11), with unit tests for the two older defects, and
        `session.sql` has the statements of fn7 to fn9, recorded (4323).
        The last run on a build machine: 558 of 559 tests, 4081 of 4083
        statements. The two left (`p19.out` to `p22.out`) and what the
        probes of them showed, all mended in the code (2026-12-11):
        - DIV is worked in DECIMAL whatever its operands are, where Kvasir
          used doubles: a string past 2^53 lost digits (in 0.1.0 too), the
          warning is 1292 of a DECIMAL, and an unsigned side makes the range
          BIGINT UNSIGNED's. Its length is the left's whole digits and the
          right's decimals; a string counts its characters, NULL none, a
          DOUBLE 21, at most 21.
        - A hex or bit literal's digits are its largest value's in all
          arithmetic, not its bytes.
        - A quotient of more than 81 whole digits is 1690; `Decimal::divide`
          gave it a negative scale (in 0.1.0 too).
        - What MySQL warns of for a number past 81 digits is its digits as
          written, without the exponent, 81 at most, then the whole string;
          a quotient no BIGINT holds is warned of before its 1690.
        - **CAST of such a number to a DECIMAL was wrong** (not in 0.1.0,
          which has no CAST): '-1e100' lost its sign and a fraction of more than 81
          digits gave the largest value. Mended: `hold_decimal`
          (`exec/number_text.cpp`), CAST's and DIV's one reading.
        **A defect a client can reach, in 0.1.0 too (seen failing, and by
        blame), mended**: `Decimal::parse` gives nothing past 81 digits and
        two callers dereference it unasked, which is undefined and may end the
        node: a literal of more than 81 digits (`Evaluator::value`, integer
        and decimal, `exec/expression.cpp`), and ROUND of 81 nines to a
        negative place (`exec/functions.cpp`, the helper that ends in
        `*Decimal::parse`). MySQL's answers are in `p23.out` to `p25.out`:
        - A literal is held in nine words of nine digits. The whole part takes
          ceil(digits / 9) words (a written 0 takes one, none written none)
          and the fraction is cut, not rounded, to the words left times nine:
          `0.` keeps 72 digits, `.6` 81, ten whole digits 63. The type follows:
          decimals the kept digits, precision the whole digits and those.
        - More than 81 whole digits is 65 nines, DECIMAL(65, 0), with warning
          1292 "Truncated incorrect DECIMAL value" of the first 81 characters,
          once a statement however many rows.
        - ROUND past 81 digits is NULL, no error.
        Next, in order:
        1. The run at bd01c7f: built, 558 of 559 tests, 4294 of 4323
           statements (`build/tests-bd01c7f.log`); no crash past 81 digits.
        2. Mend the 29, by cause:
           a. Eleven SHOW WARNINGS after a 1690: a statement that fails loses
              the warnings its evaluator gave before the error.
              Mended, not built (9ed203c, `WarningsOfAFailure`,
              `exec/session.cpp`).
           b. Settled: storing under a non-strict sql_mode is not supported
              (docs/mysql-compatibility.md), so those INSERTs run strict.
           c. Settled by the merge: a BIGINT or DECIMAL beside a quoted number
              (`compare_sides`, `taken_beside`, `stands`; `build/p35.out` to
              `p37.out`). Left: `b IN (SELECT '...' HAVING 1)` is compared as
              DOUBLE by MySQL and exactly here.
           d. Settled by the merge: ROUND and TRUNCATE's length.
           e. Mended, not built (`double_type_of`, `real_decimals` and
              `whole_length` in `exec/expression.cpp`; `build/zd.out` to
              `zd4.out`): a DOUBLE computed from operands of fixed decimals
              has decimals itself. Its text is rounded to them and its value
              stays whole, but for a set operation's column. 51 statements
              added (4811 with those of f to h) and a unit test,
              `AComputedDoubleIsRoundedOnlyAsText`, not seen failing first.
              README's "all 4811 match" is true only once the gate passes.
           f. Mended, not built (`build/h2.out`): an error writes a DECIMAL or integer
              literal as it is held (`written_literal(...).text`): 65 nines past
              81 whole digits, else its fraction cut, `.5` as 0.5, `0001.50` as
              1.50. `mysql_text`, `exec/expression.cpp`.
           g. Mended, not built (`build/h1.out`, `h3.out`): a DECIMAL sum has nine words of
              nine digits. Its whole part takes the larger operand's words, and
              one more where the two top words add past 999999998; both
              fractions are cut, not rounded, to the words left, then added;
              ten words is 1690. A zero has one whole word in an addition; a
              value below 1 has none. A subtraction (signs that differ) counts
              no word for a zero and carries none. `operator+`,
              `exec/decimal.cpp`. Left: `0.5` written with its 0 counts one
              (`.1..1 + 0.5` keeps 72), `F % 1` is padded with zeros past 72,
              GREATEST(F, 1) has 72 decimals.
           h. Mended, not built (`h2.out`): an error writes `_latin1'...'` with the bytes
              as sent, each that is no utf8mb4 as `?`; a warning converts them
              (`Ã©1`), as Kvasir does. `string_text`, `exec/expression.cpp`.
              Left: beside an unmarked string MySQL drops the introducer and
              converts; `_latin1 x'E9'` is written `_latin1'?'`.
           i. Mended, not built (`View::merged`; `build/gb2.out`, `gb3.out`): a
              derived table MySQL merges has its constants fixed whatever is
              grouped; one it holds (no FROM, LIMIT, DISTINCT, an aggregate)
              only where a column of it is grouped, so GROUP BY 1.5, 'x' or
              NULL is 1055. 27 statements added (4743).
           j. Settled: the CAST AS YEAR statement is out of `session.sql`.
           A wrong value is mended; a warning or a length only may go to
           `docs/mysql-compatibility.md` if it is not cheap.
        3. When all match, step e. The record's entry is drafted in
           `build/completed-entry.md`.
        4. At the merge tell the maintainer what 0.1.0 has of these: the
           overlong literal and ROUND (undefined, any signed-in client), DIV
           past 2^53, the quotient past 81 digits, GROUP BY and ORDER BY under a
           COLLATE, a variable set to NULL; and recommend a 0.1.1, whose merge
           to `main` is theirs to say.
        5. After the merge: ROUND of a BIGINT near its limits to a negative
           place multiplies past 64 bits (`exec/functions.cpp`); probe it.
           Arithmetic with a bare NULL is as long as its other operand, with
           its decimals (`build/p29.out`): a known difference until then.
        - **An older defect, on `develop`, not in 0.1.0** (no TIME there):
          TIME values sorted, and MIN and MAX chose, as text, so a negative
          one or one of 100 hours and more went wrong.
        - **An older defect, wrong rows**: GROUP BY, DISTINCT (an aggregate's
          too), HAVING through an alias, and ORDER BY tell an expression's
          strings apart by the connection's collation, not by its own
          (`a COLLATE utf8mb4_bin`). One Evaluator method in place of
          `key_collation` and `order_collation` (`exec/session.cpp`): a
          string's `text_derivation` collation, 0 for anything else, 1235 for
          one Kvasir cannot compare under. 0.1.0 has the defect.
        - **An older defect**: a user variable set to NULL keeps the type and
          collation it had; a new one is `binary`. One set to a string takes
          the collation the string holds (USER(): utf8mb3_general_ci), and is
          16777215 times its set's widest character long.
        - A string made of numbers alone (CONCAT(1, 2), IF(1, 1, NOW())) is 4
          in the connection's collation, not 5; DATE_ADD, DATE_SUB, ADDTIME,
          SUBTIME and FROM_UNIXTIME giving a string likewise. Only the
          session's own functions (USER() and its kin) are 3 in
          utf8mb3_general_ci. VALUES(a) in an upsert is the column's.
        - A derived column's collation is its item's (COLLATION('a') and
          USER(): utf8mb3_general_ci), not the one its type reports.
        - VALUES(column) outside ON DUPLICATE KEY UPDATE is NULL, typed as a
          NULL is; an unknown column 1054.
        - Grouped by constants only, or over a materialised derived table of
          at most one row, no temporary table: numbers keep BINARY. One row:
          no FROM, LIMIT 0 or 1, or an aggregate with no GROUP BY, never a set
          operation.
        - ONLY_FULL_GROUP_BY, under a GROUP BY only, holds a derived table's
          literal items as fixed, and every column of one with no FROM or with
          an aggregate over the whole; LIMIT 1 and a set operation do not
          count, and with no GROUP BY nothing does (`collation-fn9.out`).
        - GROUP BY repeating an item with COLLATE in full, not by its alias,
          does not set the item's GROUP_FLAG (COLLATE anywhere in it; the
          first group that matches decides). DISTINCT over one row goes
          through no temporary table either.
     e. clang-format;
        the gate (release and clang); the record, which names both defects as
        in 0.1.0; merge to `develop`, push, watch the hosted run, delete the
        branch. (`docs/mysql-compatibility.md` no longer lists the three.)
- A merged derived table's constant items are constants to the outer query
  (found 2026-12-11; `build/p15.out`, `p16.out`): `SELECT MAX(x), x FROM
  (SELECT 1 x FROM t) q` is no 1140, x stays NOT NULL and is 1 even of no rows,
  through nesting and joins (NULL where an outer join finds nothing). One that
  is materialised (no FROM, LIMIT) is 1140 as now. Kvasir refuses them all.
- Not in Kvasir's grammar (found 2026-12-11): `SELECT ... INTO @x`. It sets
  the variable's type as SET does, and INTO a NULL keeps the earlier one.
- The reference server once answered 1146 for `SHOW CREATE TABLE
  information_schema.nope`, and 1109 every other time: record again before
  believing a changed line.
- Probing a collation: a literal with an introducer (`_utf8mb4 0x...`) has
  the character set's default collation, not the connection's; state COLLATE
  on every operand. This misled the first LOCATE probes.
- **Release 0.1.0** (tag on `main`, 2026-11-20): one node, in memory,
  `ephemeral` only. A prototype until it has a durable store and has run on
  a cluster. 0.1.0 was never on apt; 0.1.1 is to be (Decisions).
- **`develop`** is ahead of `main` by the SQL writes, SERIALIZABLE, joins,
  temporal types, set operations, derived tables and subqueries, and since
  2026-12-07 links libdannan-dev 0.14.1 from the apt repository and drives
  its client tests with Debian's MariaDB client (step 1, done;
  COMPLETED.md), which found and fixed the OK packet's info encoding. Last
  gate: release and clang, **551 tests, 3667 of 3667** differential
  statements each (2026-12-11); ASan and TSan last at 449 tests, before step 4.
- **Dannan 0.15.0 to read ahead of its tag** (Dannan, 2026-12-11): atomic
  commit and node admission are on its `feature/crypto-ports` at ebdc4da, not
  to be pinned. TxnId begins with the begin stamp, and a hosted resolver is
  called for every part given, one whose lay never arrived included. Keep
  `AcceptorState::set_version` with a state (one stored before 0.15.0 is
  given its slot's `served` version once, durably, for every name of the slot,
  in one pass when 0.15.0 first opens the store and before it answers: never
  worked out again at a load, or a forgotten name can come back); a value that comes with `replaces` replaces
  what is held, and `replaces` is never stored. Call `txn_sweep()`, or dead
  owners' records are kept. `HlcClock::now()` can refuse (ClockOutOfBounds)
  past 5 s ahead of the machine's clock. From 42600fc a transaction's own
  record (a name under `agree::reserved_prefix()`) is not given to
  `on_register` or told as a repair; a value from a notice, a repair or
  `recover()` may be an intent, so check `agree::is_intent()` before taking it,
  and keep its version (its docs/guide/transactions.md). Design: its
  `TODO/2026-11-29-atomic-commit.md`; interface `dannan/agree/transaction.h`.
- **Waits on Dannan**: 0.15.0 on apt, which brings P0 crypto (step 3); it
  goes ahead of everything else the day it lands.
- **Lugh** 0.8.0 is on apt for arm64 and amd64, with lugh-dev and
  lugh-topics-dev (2026-12-11). Item 3 (`ApiClient::verify_app_password`),
  with Kvasir's contract as given 2026-12-07, comes after its P8.1, beside
  item 2.
- **Dagda**: link 0.8.5 or later, over fresh stores only, and never 0.8.4
  (on apt for amd64 by accident, the coordinator, 2026-12-11).
- Nothing in progress waits on the maintainer.
- **Dependency audit** (the coordinator's order, 2026-12-07, read only):
  the table is in "With the other sessions"; the plan below is corrected
  to it.

- **Dannan 0.9.0 to 0.14.2 can lose names on a slot move** where `char` is
  signed (x86-64, macOS): one holding a byte of 0x80 or more is committed as
  absent on the new set (the coordinator, 2026-12-11; found by reading, proof
  to come). Kvasir 0.1.1 cannot meet it: its node runs no agreement, and
  `RangeProposer` moves no slot. Ranges are not replicated, nor a member
  changed, on a Dannan without the mend. Kvasir's own code was searched for
  the same mistake and has none found.

## Next, in order

1. **Dannan 0.15.0** when it is on apt: step 3 below (P0 crypto). Dagda:
   Kvasir does not link it yet; step 5 says which version, and when.
2. (IoC: done 2026-12-10, COMPLETED.md.)
3. **P0 crypto**: a test that an RSA certificate on the MySQL listener is
   refused at start (Dannan's `Certificates` does it from 0.12.3, so step 1
   closes the gap). At Dannan 0.15.0: the Suite from the root
   (`crypto::openssl::StandardSuite`) into Node and run_node_program;
   custody v2 (`dannan-custody upgrade`); node-local keys HKDF-SHA384, any
   kept one re-derived with `derive_local_v1` (gone in 0.16.0) and
   re-sealed; TLS groups from the Suite, a classical certificate only under
   a named `crypto::Relaxation`; `steady_time_source()`,
   `system_wall_clock()` and the defaults that used them removed (Dannan
   b4f9240), and a clock left null in an options struct throws. Kvasir's IoC
   step has stopped using both. Dannan's `Entropy` port replaces Kvasir's,
   which has its shape. The MySQL listener names no TLS groups today, so
   OpenSSL's defaults apply (Debian 13's offer X25519MLKEM768); with the
   repin they are named and a test reads what a handshake agreed, and
   `docs/mysql-compatibility.md` and LLMS.yaml say so. 0.15.0 needs OpenSSL 3.5 or later (Dannan,
   2026-12-07): Kvasir's `find_package(OpenSSL 3.5)` and debian/control's
   `libssl-dev (>= 3.5)` move with it; Debian 13 has 3.5.10.
4. **SQL, while the store and cluster wait**: the list under "Resume here",
   other character sets by demand; then the recorded differences (a character past
   U+FFFF in a name; an intermediate DECIMAL past 65 digits); coverage's
   last lines.
5. **Step 2b: each node's state in Dagda.** Waits on Dagda's durable
   AcceptorStore, `dagda::agree::DurableStore`, next after Dagda 0.8.3 (the
   maintainer, 2026-12-10, relayed; it was planned for 0.11.0).
   The shape: `dagda::Context` from a `dagda::Node` over Kvasir's Dannan
   node; each range one register in Dannan's agreement with acceptors on the
   durable store; a commit one agreed change (`kvasir/txn/range_commit.h`,
   `range_proposer.h`); folding writes content-addressed objects at
   `persisted` and each range's manifest under "manifest/<range>" in the
   head space by the register map; never a manifest commit per transaction.
   Keeps a second (Dagda, from Dannan's code, 2026-12-10, not measured):
   Dannan serves one agreement request at a time per space, so a space
   keeps about once per sync of the state device, however the store
   batches; the planned 5,000 a second a node is not reachable in one space
   today. Several spaces each have their own queue, but share no sync until
   Dagda's DurableStore shares a log between them. Different slots at once
   is a Dannan 0.16.0 proposal, for the maintainer. Dagda will measure one
   space and eight. Kvasir's provisional answer to it: one space with its
   slots run at once; failing that, eight spaces over one shared log, and no
   shared log built for Kvasir before the figures.
   Dagda 0.8.2 is on apt for arm64 and amd64 (the coordinator,
   2026-12-11), so linking it no longer stops the amd64 builds. Link 0.8.5
   or later, and only over stores made fresh: 0.8.1 to 0.8.4 can delete live
   data on a store 0.5.0 wrote (the coordinator, 2026-12-11; Kvasir has no
   Dagda store, so it is not exposed).
6. **Commits across ranges** on Dannan 0.15.0's `transact()` (its item 26,
   design at `../dannan/TODO/2026-11-29-atomic-commit.md`, confirmed
   2026-12-10). Until then such a transaction is refused (1235).
   A retried operation must carry its first issue time, the proposing node's
   wall clock: 0.15.0's applied window refuses as too_old an id it may have
   dropped, and an issue time too far ahead (Dannan, 2026-12-11). Such an
   answer is an unknown outcome, never a failed commit.
7. **The cluster** at `decided` and `replicated`: ranges on Dannan's replica
   sets, moves by `transfer()`, the range map in slot registers; readiness,
   the node-program helper and keyed limits adopted here.
8. Backup and restore to a point in time: a restore of the whole cluster, or
   one under a new author, never one node put back beside live peers. A node
   restored from an older copy can lose acknowledged writes, its own and its
   peers' (Dagda ran every case, relayed 2026-12-11); the cure before its
   first start is an empty file `author-chain-broken` in each space's
   directory under `heads/`. Design it on Dagda 0.8.6, whose guard and sign
   tell the host its node was restored, and not before. Then
   `persisted` and held commits;
   range splits and merges; distributed query pieces; the Lugh plugin (on
   lugh-dev 0.8.0, and Lugh's dependants items 3 and 2, see below); a
   change feed; the Status/Admin dashboard, a Tir Admin
   plugin that also runs alone (`../tir-admin/docs/plugins.md`,
   `../tir-admin-ui/docs/using.md`), its API on Dannan's HTTP core with that
   core's CORS (0.16.0) and its own scope in the token.

## Decisions

The maintainer's, on the date given; relayed ones say who relayed them.

### Kvasir's own, not the maintainer's

- 2026-12-11: a computed DOUBLE's decimals are done in the collation branch, not
  listed as a difference: the text a client reads was wrong, not its length.
- **One mark says a result is a table's own column, `TextOperand::field`**
  (2026-12-11, the merge of 0.1.1's mend): develop's `Column::field` and
  `View::fields` went, as two marks of one fact could disagree.
- **A subquery that reads no table is a constant with WHERE, LIMIT, HAVING or
  UNION too** (2026-12-11), as MySQL answers; elsewhere in that merge
  develop's comparison stands, as it had passed its gate.
- **A fault a client can reach is mended where it is found** (2026-12-11), as
  a commit of its own on the branch in hand, before its gate: decimals past 81
  digits go in with the collation branch and do not wait for a step of theirs.
- **DIV is worked in DECIMAL for every operand but two integers** (2026-12-11),
  a DOUBLE by its shortest digits, as MySQL does; doubles lose digits past 2^53.
- **A derived table's NULL keeps its NULL type and is only told as a string**
  (2026-12-11), by `told_as`: retyped as a string it would have made
  IFNULL(x, 1) one, where MySQL answers a BIGINT.
- **A merged derived table's constants are a step of their own** (2026-12-11),
  not part of the collation branch: the value with no rows, NOT NULL, nesting
  and outer joins all turn on it. Kvasir refuses the query meanwhile, so no
  answer is wrong.
- **A derived table carries two facts, `one_row` and `constants`**
  (2026-12-11): the first says no temporary table is needed, the second which
  columns ONLY_FULL_GROUP_BY holds as fixed. MySQL answers them differently
  (LIMIT 1 is one row but fixes nothing), so one flag cannot serve both.
- **Collation 0 between two strings in ORDER BY means a date or a time**
  (2026-12-11), ordered by what it says: Kvasir writes temporal text in one
  form, and a binary string carries 63, so 0 is free to mean it.
- **One method says what values are compared under** (2026-12-11):
  `Evaluator::compared_under` replaces the session's two helpers for grouping
  and ordering, because an expression's own collation (COLLATE above all) must
  decide both. A collation Kvasir cannot compare under is refused with 1235
  rather than silently compared as bytes.
- **A found column tells what it stands for only when asked** (2026-12-11):
  `ColumnSource::Found` gives its text operand by a function. Working it out
  can refuse the strings under it, and most readers want only the type.
- **Savepoints keep MySQL's observed locks, not the manual's** (2026-12-11):
  ROLLBACK TO keeps every lock where the transaction had used a table before the
  savepoint, and ends the store's transaction, locks and snapshot, where it had
  not. The differential gate is against the server; keeping a lock too long is
  safe, and with nothing used before there is nothing left to protect.
- A collation of a character set Kvasir does not convert, with no character set
  given before it, is refused for a table with 1235 as it already was for a
  database: the two read their options with one function, so that MySQL's rules
  for them are kept once (2026-12-11).
- 2026-12-11: a commit refused because a table it wrote or locked rows of was
  dropped since answers 1213 (40001) with its own message. The transaction is
  rolled back whole, which 1213 tells a client and its driver to retry; 1412
  does not end a transaction. Rows only locked count too: a SERIALIZABLE
  transaction that read the old table could otherwise commit beside what came
  after the DROP. Statements of a node run on one thread (`node.cpp`), so no
  DDL runs inside another's statement; step 2b must keep that true by version.

- **NULLIF evaluates its first argument once for its value** (2026-12-11),
  and again only where the argument's own text is read. MySQL evaluates it
  twice always, which doubles the work at each level of a nest: SQL text is
  untrusted input, and forty NULLIFs in one another would never finish. The
  cost is a warning given once where MySQL gives it twice.
- **Reading a number as text is apart from showing it** (2026-12-11): one
  `Evaluator` method for CONCAT, CAST AS CHAR, LIKE and the rest, beside
  to_text, which shows results. MySQL's answers differ: a result shows IF(1,
  1, 1.5) in the merged type, CONCAT reads the argument taken; and ZEROFILL's
  zeros survive only some expressions, so they travel on the type, not in the
  value.
- **The statement's end, in one place, ends its transaction** (2026-12-11),
  whatever opened it: `execute_whole`, at the top level, answered, refused or
  waiting for a lock. Why: each kind of statement ending its own missed the
  one a subquery opened, and the next statement read an old snapshot.
- **The next transaction's characteristics are beside the session's
  variables, not in them** (2026-12-11): the transaction fixes its own as it
  opens, and a statement that waits for a lock and runs again gets them back.
  Why: @@transaction_isolation shows the session's only, and a retry must run
  as the statement first did.
- **A refused SET leaves its new user variables as NULL text** (2026-12-11),
  as MySQL does. Why: it is what a client sees in the column's type, and the
  rule is short.
- **The source SELECT keeps what ON DUPLICATE KEY UPDATE reads** (2026-12-11):
  the SELECT calls back once its tables are in scope, where the assignments are
  typed and the source's names they read noted, and once for each row it gives,
  keeping those names' values beside the row. Grouped, aggregate, set operation
  and FROM-less sources have no names in scope. Why: each row keeps its own
  values through WHERE, DISTINCT, ORDER BY and LIMIT, and nothing is added to
  the SELECT's columns for those to step around.
- **An upsert reads its own source row, where MySQL may not** (2026-12-11):
  `(SELECT a FROM s ORDER BY a) ORDER BY a DESC LIMIT 2` gives MySQL's id 2 the
  value of row 3 (`build/upsert-paren.out`). Kvasir gives row 2's. Why: what
  MySQL reads there is whatever row its sort left behind, not a rule.
- **A result holds a FLOAT whole** (2026-12-11), and only `execute` shortens it
  for text. Why: everything a result feeds (INSERT, a derived table, a
  subquery, a set operation, a binary row) reads the float itself.
- **A date held as text keeps its own type** (2026-12-11): what a client is
  told of it is carried beside the type (`ResultType::told_as`) and applied
  as the columns are sent, since computing over it needs the date's own type
  and length, and the rule then stands in one place.
- **AND and OR stop where the left decides** (2026-12-11), as MySQL. A
  subquery on the right is then not read, correlated or not: MySQL reads an
  uncorrelated one early, so its 1242 is not given here (documented in
  `docs/mysql-compatibility.md`).

- **A SELECT source's items are typed inside the SELECT** (2026-12-11), from
  the columns' types the session holds while it describes that source
  (`Session::_into`), cleared for anything nested. Why: only the SELECT knows
  an item's place once `*` is expanded.
- **A parameter's unread text stays text on its way through that SELECT**
  (2026-12-11), as through VALUES, so the column takes or refuses it (1265,
  1366, 1406); a set operation reads it by the parameter's own type first,
  and a DECIMAL refuses it (1366). Why: MySQL does (the parameter types
  notes). Reading '7x' there as an integer warns 1292 here, MySQL not.

### Standing orders relayed by the coordinating session (2026-12-07)

- **Up to date on Dannan and Dagda first.** The maintainer's order, relayed
  on 2026-12-07, with all other work paused; the pause ended for Kvasir on
  2026-12-10, when the maintainer said directly to continue development. The
  order of work stays: a new Dannan or Dagda release comes first when it
  lands. Dagda 0.8.2 (the stack's repin target; 0.8.1 was never packaged)
  joins when Kvasir links Dagda, which it does not yet. lugh-dev 0.8.0 is
  now a repin-only Lugh release.

- **P0, outranks everything**: all cryptography to post-quantum algorithms
  behind IoC ports, RSA/ECC and PQ implementations swappable unseen; the
  existing RSA and ECC code kept; no RSA in anything run or served.
- **Hosted CI runs on develop and main only, and passes** (the maintainer,
  relayed by the coordinator, 2026-12-10, corrected the same day: "There
  absolutely should be Github CI. But it should work properly."). No pull
  request, tag or feature branch trigger. A failure's cause is found and
  fixed; disabling the workflow is only a stopgap. develop on GitHub builds
  against published packages, so a repin goes there once the version is on
  apt. It is never a gate. Both workflows are on; develop's run for bdd83c0
  (2026-12-10) passed all nine jobs. Not settled: the coordinator's order keeps the full
  matrix to the Pis, and Kvasir's CI has it, kept at the maintainer's word of
  2026-12-07.
- **The stack is named the Tir stack** (the maintainer, relayed by Dannan,
  2026-12-10). No package, namespace or version changes.
- **IoC by plain code** (absolute; also the maintainer's global rule; done
  2026-12-10, and kept by `ioc_check_test.cpp`):
  constructor injection; one hand-wired composition root; no singletons,
  locators, function-static defaults, globals or factories; ports with real
  adapters and fakes for clock, timers, network, store, files, processes,
  environment; an IoC check test.
- **Linking**: stack dependencies are found with find_package against the
  apt -dev debs, never copied in or fetched. Sanitizer builds use sanitized
  debs (Dannan's in 0.16.0, with libsha1dc-dev; Dagda's, libdagda-asan-dev and
  libdagda-tsan-dev under /opt/dagda, with its first release on Dannan
  0.16.0, not 0.9.0: Dagda, 2026-12-07); until then they build the
  siblings from source. This supersedes "pin Dagda exactly, fetched as
  Dannan is" below.
- **LLMS.yaml** (the maintainer, 2026-12-10, relayed): the repository root
  carries one, following the LLMS.yaml project's `docs/specification.md`. It
  describes and gives no commands, secrets or private addresses; it changes
  in the same commit as what it describes, and is checked against that
  project's schema by hand, never in CMake, the suite or the scripts. It
  goes out with the next tagged release; no release is made for it. When
  that release stages packages, its `distribution` section (empty now)
  changes with it. Schema improvements found here are suggested to the
  LLMS.yaml session, with an example and who would use it; until reviewed,
  a field of Kvasir's own begins with `x-`.
  It refers and does not contain (the maintainer, 2026-12-10, relayed): one
  interface entry per contract, a conformance note of a sentence, and the
  detail in the document it points to; a missing document is planned, not
  written out there. The size limit is 1 MB.
  The format is 0.8.0 (0.7.0 when last checked): `project.manifest` is in, and the file passes that
  project's checker. Before the next tag: `project.version`, `project.checked_against`, and
  `manifest` and `provided_by` for each project that by then gives its own
  file's URL (none did on 2026-12-10).
  **No tag, patch releases included, until LLMS.yaml is updated and
  rationalised** (the maintainer, 2026-12-10, relayed: "Before any release,
  LLMS.yaml MUST be updated and rationalised. This goes in standing orders
  too."). Before each tag: read all of it against the code, documents and
  packages of that release; correct, add and remove; cut what repeats a
  document or what nobody would act on; check that every path and link
  resolves and that each project it names has a public repository; validate,
  commit, and say in the release report that it was done or needed no
  change. No gate is rerun for it. The coordinator is sent the file's path
  before the tag.
- **Questions to the maintainer** through the question tool only, with a
  recommendation first.
- **No dates or estimates.** Root causes, never masked; no brute-force
  debugging; basemind to spend fewer tokens.
- **Dagda runs the GC**; no client of Dagda runs its own collector.
- **Cluster priority** Dannan, Ilmarinen, Dagda, Manannan, Lir, Lugh; Tir ML
  holds one core per node; claim only what `-j` needs, a step at a time.
  Kvasir is not on the Ilmarinen mission's path.
- **arm64 only.**

### The maintainer's answers to the conflicts (2026-12-07, question tool)

- **Mirror to the forge: yes.** Every branch pushed to origin and to the
  forge (`git.tomcully.com`, remote "forge"): origin first, then
  `git push forge 'refs/heads/*:refs/heads/*'`, tags with `--tags`; never
  force, `--mirror`, or remote refs (Ilmarinen, which runs the forge). The
  token is `~/.claude/git.tomcully.com/kvasir.token`, read by the
  repository's credential helper; never printed.
- **Self-tag and stage debs: yes.** A minor or patch is tagged by Kvasir
  when its full gate passes, the tag reported to the coordinator and the
  debs staged to `tomcully-apt/incoming`; majors and `main`'s merges as
  the release ruling below. Supersedes "tags only at his word".
- **Hosted CI: kept.** The 2026-11-20 ruling stands for Kvasir; the
  stack's "no hosted CI" does not apply here.
- **The tests' MySQL client: Debian's MariaDB client** (libmariadb-dev by
  pkg-config, module `libmariadb`), replacing the ExternalProject build of Oracle's
  Connector/C++ and libmysqlclient. Why: dependencies are linked, never
  built from their sources.

### The forge after each commit (2026-12-10, question tool)

- `develop` and the feature branches are pushed to the forge after each
  commit, without waiting for a gate, so unfinished work is not only on one
  machine. Origin still waits for a passed gate. Never forced. This
  supersedes "origin first" in the mirror answer above, for branches.

### Release 0.1.1 (2026-12-11, question tool)

- The maintainer: release it once its gate passes (fast-forward `main`, push
  `main` and the tag to GitHub and the forge, never forced, stage both
  packages, not published); the release suite alone is this patch's gate; it
  also carries the mend of numbers past 81 digits, with its own commit and
  tests, so that no known client input can crash it.
- The maintainer, asked with the 2026-11-20 ruling in front of them: publish
  0.1.1. The maintainer signs and publishes the staged packages. The ruling
  (no package until a durable store and a tested cluster) ends for 0.1.x;
  Kvasir stays marked a prototype that keeps nothing on disk.
- Kvasir's own: the x86-64 package comes from a workflow started by hand, as
  Lir's and Lugh's do, since no build node is x86-64. The RSA gap stays out of
  the patch, because closing it needs a later Dannan.

### A test runs once (2026-12-11, the maintainer's order, relayed)

No loop over seeds, no repeated run, no soak. A race or fault is found by
reading and forced by a test, red without the mend and green with it; where it
cannot be forced, the missing seam is the work. `txn_commit_sim_test.cpp`'s
four tests of 40 seeds are now eight schedules, written down and run once, and
each is run once more with its rule taken out, where it must fail. It must
fail for that rule's reason, named in the test (2026-12-11, Kvasir's own): one
passed only because its set-up had failed. The four
names stay; twelve tests in all (the coordinator agreed, 2026-12-11).

### Timed fuzzing is once a release (2026-12-11, the coordinator's reading)

The hosted `fuzz` step is gone; the suite's `FuzzSmoke` still runs each
target's seeds once a build, and `tools/ci.sh fuzz` runs at a release. Why: the
maintainer's "Releases ONLY. Once per release ONLY." (2026-12-01, relayed) and
the order above. On 2026-12-07 the maintainer kept the hosted CI as a whole: to
be told of this, and their word goes first.

### Signed `char` is part of the gate (2026-12-11, the coordinator's)

A gate is not passed until the hosted x86-64 jobs pass and are read: the Pis'
`char` is unsigned, and two machines must order the same keys alike.

### clang joins a step's gate (2026-12-11, Kvasir's own)

- A step's gate is `tools/ci.sh release` and `tools/ci.sh clang`, both on a
  Pi, before origin is pushed. Why: warnings are errors in both, and clang
  has ones g++ lacks; b15c4cf passed the first and failed GitHub's clang job.

### The shape of the IoC step (2026-12-10, Kvasir's own)

- `main` in `tools/kvasir_node.cpp` is the composition root: it makes the
  clocks and the entropy, hands them to `server::Node` by reference, and
  starts the threads; `Node::run()` serves on the calling thread only.
- Kvasir's `server::Entropy` has the shape of Dannan 0.15.0's port, so that
  one replaces it at the repin. Back-off, statistics and the session's wall
  clock are required references: nothing is optional by absence.
- A connection takes what the node shares as one struct of references
  (`NodeServices`), since separate arguments would be about a dozen.
- The lock wait is Dannan's `TimeWait` on the injected clock, so
  `innodb_lock_wait_timeout` is tested by stepping time. Each wait has a
  number, so a wake or timeout already posted when its wait ended cannot end
  the next one. The connection holds the timeout weakly and the timeout holds
  the connection, so there is no cycle.
- `kvasir/test/ioc_check_test.cpp` enforces it. Exempt: the composition
  root, the `system_entropy` files, and the three table generators in
  `tools/`, which are not the service.

### Syntax gaps and prepared statements (2026-12-11, Kvasir's own)

- A derived table's columns are typed at the prepare by
  describing its query, not by reading its syntax, so `*`, unions and
  expressions come out as they run; a DECIMAL's and an expression's neighbour
  are item 1 of "Resume here", as they differed before that branch.
- A LIMIT's parameter that is not a whole number is
  refused at every EXECUTE (1210, or 1690 below 0). MySQL stops checking once
  another parameter's type has changed, and then reads -1 as no limit: what it
  takes would depend on the EXECUTEs before.
- A protocol parameter that met a DATETIME takes a TIME's
  own type, and the reverse. MySQL keeps the earlier type and loses the date.
- A value that cannot be read as the DATE a protocol
  parameter keeps is NULL in the row. MySQL sends its text inside a binary
  DATE, which no client can read.
- CREATE and ALTER DATABASE's options are checked before
  the open transaction is committed, as MySQL checks them while parsing; a
  refused statement then leaves the transaction to be rolled back.
- ENCRYPTION 'Y' and READ ONLY = 1 are refused (1235),
  as Kvasir does neither and must not seem to; ENCRYPTION 'N' is accepted, so
  that SHOW CREATE DATABASE's text can be run.
- A string a numeric parameter cannot hold whole stays
  text in the parameter and is read as a number where it is used, as MySQL
  does: converting it at EXECUTE would lose the text INSERT and CONCAT need.
- A parameter before IN, ANY or ALL of a subquery takes the subquery's column's
  type wherever it stands. MySQL does so only where its optimiser makes a join
  of the subquery (a term of WHERE or ON, one plain query), and gives a string
  elsewhere: the type would tell of a plan Kvasir does not make.
- Status flag 0x0020, no index used, is not sent until
  Kvasir reads through indexes. MySQL's answer tells which index its
  optimiser chose, so giving it would report what MySQL would have done.

### Strings in latin1 and ascii (2026-12-10, Kvasir's own)

- Every string stays UTF-8 inside Kvasir and becomes its set's bytes only
  where bytes show (LENGTH, a binary operand, a BLOB, a reply). Why: latin1
  and ascii map one to one onto characters, so nothing is lost, and no
  function has to know the set of what it is given.
- Choosing a collation refuses a constant the set lacks; any other operand is
  converted where values are compared. Why: that is the line MySQL draws
  between the illegal mix and 3854 (the notes).

A result column's `type` is in its own collation (only `reported()`, as the
result is sent, gives the client's), and `Column::text` adds how strongly it
holds it, a constant's text and whether it is ASCII. `text` is worked out only
where it is asked for (a set operation's parts, INSERT ... SELECT's source, a
subquery beside a string), because working it out runs a subquery item's
typing a second time.

### Sessions in latin1, ascii and utf8mb3 (2026-12-10, Kvasir's own)

- utf8mb3 joins the step. Why: no session speaks it yet, and SET NAMES utf8 and
  handshake id 33 are what older clients send.
- A statement's bytes are read in the client's set by one Session method, and
  names and values go out in `Session::execute`. Why: the server and the
  differential test then run the same code.
- An ascii client's byte past 7F is held as a stand-in, U+DC80 to U+DCFF. Why:
  MySQL gives such bytes back as sent, and no valid UTF-8 holds those code
  points. Columns refuse them, as MySQL does (1366).
- The details are under "Step (b)" in the notes.

### utf8mb4_unicode_ci's table (2026-12-10, Kvasir's own, under ruling 32)

- The weights come from Unicode's own allkeys.txt for UCA 4.0.0, the version
  the MySQL manual names for the `_unicode_ci` collations, compiled by the
  same generator as 9.0.0's. Nothing is taken from MySQL; the reference
  server's WEIGHT_STRING checks the result and any exceptions are recorded.

### Earlier rulings in force

- **Persistence is Dagda** (2026-11-20): catalog, rows and accounts in
  Dagda's store, memory a cache.
- **No single-node code** (2026-11-20): a leaderless cluster that may be
  one node.
- **ACID at every node**, levels by name; a store may offer a subset,
  refusing the rest by name; 0.1.0 offers `ephemeral` only.
- **Releases** (2026-11-20): docs rationalised, debs built, full tests with
  sanitizers and fuzzing, tag on `main`, merge, push. Minor or patch bumps
  only; versions in full x.y.z.
- **Branches** (2026-11-20, relayed): `feature/<name>`, gated, squash-merged
  to `develop`, pushed.
- **Sanitizers** (2026-11-20, relayed): ASan and TSan once before merging a
  feature with code changes, on a 15 GB build node, never node-d; also to
  hunt a bug.
- **Tests**: GoogleTest; from the MySQL 8.4 manual and the reference server,
  watched failing first; never deleted; no flaky tests. Coverage ~100%.
- **Three replicas by default** (2026-11-22).
- **Joins run a fixed plan** (2026-11-23, "Fixed plan, record gaps").
- **Hosted CI** (2026-11-20): green, checked after each push, on `develop`,
  `main` and pull requests; CodeQL on `main` and weekly. Kept (2026-12-07).
- **Settings** (2026-11-20): YAML the source; flags and variables override,
  named from the key.
- **A real MySQL client library in the tests only** (2026-11-20, 2026-11-21;
  source changed 2026-12-07): Debian's MariaDB Connector/C
  (libmariadb-dev), linked by pkg-config.
- **Nothing identifying in tracked files** (2026-11-20).
- **DNS** (2026-11-23, relayed): no project depends on Manannan or cluster
  DNS; the system resolver, or Dannan's DNS client.
- **Order of the SQL work** (2026-11-22, -23): the writes, then joins, then
  temporal types, then subqueries and UNION; then character sets.

## Crypto inventory (2026-12-07; its fixes are step 3 of "Next")

- Kvasir holds no cryptography of its own; all of it
  is Dannan's. caching_sha2_password (`kvasir/protocol/caching_sha2.*`):
  SHA-256 scramble and verifier, by MySQL's protocol, through
  `dannan/identity/crypto.h`. The RSA public-key exchange is never offered
  and a client's request for it is refused (`server/sign_in.cpp`).
  Accounts: Argon2id PHC stored passwords (`dannan/identity/password.h`).
  Nonces: `dannan::identity::random_bytes`. TLS: `dannan::listen` with the
  operator's `tls.cert` and `tls.key`; Kvasir does not check the key type,
  so an RSA certificate would be served. Tests make their certificate with
  `dannan/identity/certificate.h` and `signing.h`. The reference MySQL
  container and the test client libraries are external.

## Known differences from MySQL 8.4

Listed in `docs/mysql-compatibility.md`, which changes in the same commit as
what it describes. Each is to be closed, or kept by a decision.

## How work is done

- No builds or tests on the Mac. Every build runs on a build node under a
  claim-board claim with only the cores `-j` needs, `nice 19`, released
  between steps. Any node with free cores; never ASan on node-d. Addresses
  in `CLAUDE.local.md`.
- Send sources with `rsync -a --exclude .git --exclude 'build/' --exclude
  'build-ci/' --exclude 'build-deb/' --exclude CLAUDE.local.md --exclude
  basemind.toml`, then touch the changed files there (the clocks differ).
  `tools/ci.sh <step>` with `KVASIR_CI_JOBS=<cores>`; steps: check, release,
  clang, tidy, asan, tsan, coverage, fuzz, deb.
- Format with `clang-format -i` on a build node, then copy back.
- The differential gate is recorded on the Mac, where the reference server
  runs in Docker: `sh tools/record_mysql.sh kvasir/test/differential/session.sql
  > build/session.expected.new`, check additions only, copy it over.
  Probes: `cd build/mysql84 && sh probe.sh` with SQL on stdin.
- The tests' MySQL client is libmariadb-dev (installed on node-a
  2026-12-07, node-c 2026-12-10); install it on another node, with a board note, before
  building there.
- A shell hook blocks grep, sed, awk, head, tail and cat on code: basemind
  and the Read tool.
- Commit when a step's gate passes; no Claude attribution; push `develop`;
  check hosted CI.
- With every merge (the maintainer, 2026-12-10, relayed): whatever is on
  GitHub is on the forge too, never forced; then a branch whose tip is an
  ancestor of `develop` or `main` on both servers is deleted from both and
  here, by name, its name and tip recorded in COMPLETED.md first. Branches
  with an unmerged commit, a worktree or an open pull request stay. A
  squash-merged one is deleted after a check that its tree is its squash
  commit's ("Delete after a check", the maintainer, 2026-12-10, relayed).
- Before every tag, LLMS.yaml is updated and rationalised (Decisions).

## With the other sessions

### Dependency audit (2026-12-07; from the 0.14.1 tag's sources, Dannan's
### feature/crypto-ports plan, Dagda's and Lugh's plans; read only)

| Item | Plan assumed | Provided now | Verdict |
|---|---|---|---|
| RSA on the listener | Kvasir must refuse it | `Certificates` refuses RSA in the chain from 0.12.3 | CHANGED (closed by the repin) |
| steady_time_source gone | going | still in 0.14.1 and on crypto-ports; removed in 0.15.0 step 4 | MATCHES (later) |
| Suite, custody v2, HKDF-SHA384 | 0.15.0 | on feature/crypto-ports: StandardSuite, `dannan-custody upgrade`, `derive_local_v1` to 0.16.0 | MATCHES |
| TLS groups, Relaxation | not in plan | 0.15.0 step 3: classical only under a named Relaxation | MISSING from plan (added) |
| transact() | 0.15.0, item 26 | "then, still in 0.15.0"; design at 2026-11-29-atomic-commit.md | MATCHES; confirmed with conditions 2026-12-10 |
| Sanitized Dannan debs | after 0.15.0 | 0.16.0, with libsha1dc-dev (Dagda, 2026-12-07) | MATCHES |
| Named subcommands, default port, drain deadline, DNS PTR | asked | not in Dannan's plan | MISSING (unanswered) |
| libdagda-dev 0.8.0 on apt | on apt | tagged; the Pis carry 0.7.1 | CHANGED (check at 2b) |
| DurableStore | waits on answers | design revised to them; next after Dagda 0.8.3 (2026-12-10; was 0.11.0) | CHANGED (sooner) |
| lugh-dev 0.8.0 | after Lir 0.2.1 | 0.8.0 with lugh::client (and lugh-topics-dev); no gate until liblir-dev is staged | MATCHES |
| Lugh "B1" app-password verify | after P8.1 | Lugh's reconciled item 3 (`verify_app_password`); not in Lugh's ACTIVE | MISSING |
| Lugh "B3" principal events | after P8.1 | Lugh's item 2; "not scheduled, after P8.1" | MATCHES |

Lugh's own plan uses B1 to B3 for its IoC breaches; Kvasir's B1 to B4 are
the labels of Kvasir's answers in `../lugh/TODO/2026-11-20-dependants.md`.
This plan names them by Lugh's reconciled item numbers from now on.

- **Dagda**: libdagda-dev 0.8.0 tagged (the Pis carry 0.7.1). Its durable
  AcceptorStore (`dagda::agree::DurableStore`, next after Dagda 0.8.3) is designed to
  Kvasir's answers of 2026-12-07: a range's register value is the fold position plus the
  unfolded tail, folded at 4 MiB, never above 16 MiB; deltas 1 to 64 KiB,
  capped at 1 MiB (bigger write sets go to objects first); chains folded by
  the store; about 5,000 keeps a second per node at peak, group commit
  needed; 256 slots; no `value(since)`; one store per space under the
  state directory. Lugh's P8.6 waits on it too.
- **Dannan**: libdannan-dev 0.14.1 on apt; 0.15.0 (P0) carries
  `transact()`, atomic commit across registers (item 26). 0.15.0's
  adoption, for when Kvasir moves to it: Node and run_node_program take
  the crypto Suite built once in the root (`crypto::openssl::StandardSuite`);
  custody v2 (`dannan-custody upgrade`); node-local keys HKDF-SHA384
  (re-derive with `derive_local_v1`, open, re-seal); the clock from the
  root. Answered 2026-12-07: only base64, base64url, base32 and
  percent-decoding became lenient; utf8_length, the codec reader and PHC
  are unchanged; Argon2Limits bound stored costs in from_phc and
  verify_password. Asked earlier, unanswered: named subcommands, a default listener port, what a drain past
  its deadline does; PTR with forward confirmation in the DNS client.
- **Lugh**: lugh-dev 0.8.0 (find_package(lugh), lugh::client) after Lir
  0.2.1, for the Lugh plugin. Its reconciled item 3, app-password
  verification over the network (`ApiClient::verify_app_password`, for
  MySQL sign-in), is in no Lugh plan: to ask. Item 2, principal events,
  is unscheduled, after P8.1. @lugh/admin-ui is
  the dashboard's shell.
- **Recovering a node that lost its state** (Dannan, 2026-12-10): use
  `Agreement::recover()` from 0.15.0 only. In 0.14.x it can miss a register
  or let a forgotten promise be counted. It waits 11 s before it reads, so
  its deadline must be longer. Kvasir calls it nowhere yet; it belongs to
  step 2b.
- **Atomic commit, answered to Dannan 2026-12-10** (its corrected design, in
  `../dannan/build/wt-atomic/TODO/`): confirmed, and Dannan took all of
  these into the design for 0.15.0 the same day (nothing built there yet).
  How a range refuses a late lay is in
  `TODO/2026-11-20-commit-protocol.md`, "Across ranges".
  - A record keeps a lowest commit stamp, which a snapshot reader at S
    raises past S when it finds the record pending, so no snapshot sees one
    range before a commit and another after it. Without it, transactions
    across ranges stay refused.
  - Each range's own sticky proposer lays and resolves its intents; Dannan
    calls an asynchronous resolver and never proposes on a range itself,
    which would take the range over.
  - Only the node that uses the record need be in the record slot's set; the
    other parts' sets are not checked against it (four nodes with three
    copies have ranges with no node in common).
  - Values are optional in the record: new rows travel in the intents. At
    most 256 parts, which Kvasir counts before it lays any.
  - An abort before expiry, as its own call, for rulings 15 and 27 only. A
    commit that meets a live intent refuses itself (1213), never waits.
- **Mimir**: shares the level names; co-proposed the cross-range commit
  Dannan now owns.
- **The coordinating session** orders cluster time and relays the
  maintainer's words. Kvasir edits no sibling's tree.

## Waiting on the maintainer

- Two figures given to Dannan as proposals: a range splits at about 64 MiB
  of folded data; a range is unavailable to writes for at most about 1 s
  while it moves.
- The design's acknowledgement-level items marked Proposed.
- GitHub's refs/pull/1 and /2 still serve eight commits from before the
  history was rewritten to remove identifying data. A push cannot remove
  them; GitHub's support can, and only the maintainer can ask. The
  coordinator is raising it with the other rewritten projects (2026-12-10).
