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

- **Step 4, SQL character sets, is done** for utf8mb4, utf8mb3, latin1,
  ascii and binary, in tables and sessions (COMPLETED.md); others by demand.
  Step 1 waits on Dannan 0.15.0, not tagged yet; it goes first when it lands.
  The syntax gaps (BINARY, SHOW CREATE, ALTER DATABASE, PREPARE as SQL) and
  INSERT ... SELECT with parameters are done and merged (COMPLETED.md). Next, in order:
  1. **In progress, first: patch 0.1.1**, branch
     `fix/quoted-number-comparison` off the tag 0.1.0 (`main`), worktree
     `build/wt-0.1.1`: 65 statements added to its differential session and
     two unit tests. The coordinator asked for it
     (2026-12-11): a DELETE that can match the wrong row does not wait for a
     feature. Its steps:
     - Red tests on 0.1.0's code: BIGINT and DECIMAL columns beside a quoted
       number past 2^53, two neighbours that round to one double, in SELECT,
       UPDATE and DELETE; IN, BETWEEN, a join of a number and a string
       column, a key's lookup beside a full scan. The statements are p35 to
       p37's (`build/`), less what 0.1.0 does not parse.
       0.1.0 runs UPDATE and DELETE with a WHERE, so the fault stands there;
       it has no joins, subqueries, derived tables, CAST or row comparisons,
       so those tests fall away. Places to mend in its `exec/expression.cpp`:
       the comparison operators (line 780), IN (903), BETWEEN (922), NULLIF
       (1214); CASE x WHEN stays DOUBLE, as MySQL has it. A HAVING alias
       (`HavingColumns`, `exec/session.cpp` 1103) of anything but a plain
       column is not a field. Tests: `exec_session_test.cpp` beside
       `UpdateAndDelete` (1404), and `differential/session.sql` before its
       last DROP DATABASE.
     - Node-c, `/root/kvasir-work/kvasir-0.1.1`, warm (`sh build/pi.txt <ip>`
       in that worktree: sync, release build, suite; `build/release.log`).
       It fetches Dannan 0.9.2 from its tag and stays on it.
     - Gate passed 2026-12-11 on c409e6d (the mend cdb83bf, then the
       version), pushed to the forge: release suite 382 of 382, 1048 of 1048
       statements. Before it, 0.1.0 unchanged gave 380 of 380, and the new
       tests over its code 379 of 382. No clang or sanitizer build was run.
     - The rule, as the reference server answers: a constant beside a BIGINT
       column is taken as the nearest integer when that is in the column's
       range and the same DOUBLE, else all is DOUBLE; a DECIMAL column
       BETWEEN two strings is DOUBLE unless they are one string, which is =.
       41e1415 demands a whole number and takes a DECIMAL's ends: it needs
       the patch's form of `taken_beside` and BETWEEN.
     - Mended with it, proven red first: a string literal was marked as
       reported when the first row was NULL, so a strict UPDATE or DELETE by
       '12x' went ahead where MySQL gives 1292.
     - The maintainer's answers, 2026-12-11: release it (fast-forward
       `main` to the release commit, push `main` and the tag 0.1.1 to GitHub
       and the forge, never forced, and stage both packages in
       `tomcully-apt/incoming`); the release suite alone is the patch's gate;
       0.1.1 also carries the mend of the reads past 81 digits, as its own
       commit with tests.
     - Left, in order: (1) that mend, in the working tree of the patch's
       branch: literals (`exec/expression.cpp`), ROUND (`to_tens` in
       `exec/functions.cpp`), both written; and a third place found
       2026-12-11, `exact_decimal` in `exec/store.cpp`: 65 whole and 31
       fraction digits are 96, so a string such as 60 digits, a point and 22
       more, stored in any number column, reads a value never parsed. MySQL
       (observed): into a DECIMAL column, a string whose written whole part
       (leading zeros but one dropped) and fraction need more than nine words
       of nine digits is 1366, the same after a negative exponent that leaves
       a whole part; into an integer or DOUBLE column it is read, the rest
       cut. The tests demand exact answers at 81, 82 and 90 digits, so that
       none passes by chance; look for the same fault on develop and on this
       branch (`store.cpp` there too); (2) the gate
       again; (3) LLMS.yaml for that tree (Dannan 0.9.2, no
       compatibility document, no MySQL C client test, no simulation) with
       `project.version` 0.1.1, the README's statement count, the record
       entry and the release notes; (4) main, tag, pushes, both packages
       (`tools/ci.sh deb`, as root in a clean trixie), stage, hashes to the
       coordinator; (5) merge into develop, then into this branch.
     - 0.1.0 is not in the apt tree, staged or published.
     - The fix is a subset of 41e1415 (`exec/number_text`, `Stands`,
       `taken_beside`, `compare_sides`), so the merge into the feature
       branch keeps the feature branch's form.
     - Nothing uses 0.1.0 that was found: no package or process on the four
       build machines, and no sibling's plan links or runs it.
     - Hosted CI needs no change: 0.1.0's workflow builds Dannan from its
       tag, and develop's takes `libdannan-dev` with no version, so Dannan
       0.14.2 on apt breaks neither (checked 2026-12-11).
     - The mend, only that: 41e1415 on the feature branch, refitted to
       0.1.0 (which has no `hold_decimal`). Where MySQL compares as DOUBLE,
       so does Kvasir, and the notes say so.
     - The gate: the release build and whole suite with the differential
       test, once, on any free build machine.
     - The changelog says what could go wrong, from which version, and how to
       check for it; LLMS.yaml; the packages' version.
     - **`main` moves only at the maintainer's word, and tags are cut from
       `main`: ask once the gate passes**, and ask then whether 0.1.1 also
       carries the mend (1dc076d) of 0.1.0's undefined reads past 81 digits,
       which any signed-in client can reach.
     - Tag, stage the packages of both architectures, send the coordinator
       the sha256s and whether any project or live node uses 0.1.0; merge
       into `develop`.
  2. Done and merged (COMPLETED.md): the upsert over a SELECT's columns, SET
     TRANSACTION and READ ONLY, ZEROFILL as text, a transaction beside a DROP
     or CREATE, TRUNCATE TABLE, the utf8 names, savepoints. 0.1.0 has three of
     the defects they fixed: a transaction kept in part beside a DROP and
     CREATE, ROW_COUNT() after an error, and SET autocommit = 1 (a ROLLBACK
     after it undoes nothing). Left for later: FOR UPDATE on
     information_schema is 1142 in MySQL and not refused here
     (`build/set-transaction6.out`); a merged DOUBLE(M,D)'s decimals and the
     zeros of a derived table's expression (docs/mysql-compatibility.md).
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
              Mended in the tree, uncommitted, not built
              (`WarningsOfAFailure`, `exec/session.cpp`).
           b. INSERT of '-1e100' and its kin into a DECIMAL(10,2) under
              sql_mode '' is refused with 1264 (MySQL: clamped, warned); two
              SELECTs and their warnings after it fail for want of its rows.
           c. **A wrong answer, first** (found by reading `compare_values`, not
              yet seen failing; check 0.1.0 by blame): a BIGINT or DECIMAL
              beside a quoted number is compared as DOUBLE, so
              `WHERE id = '9007199254740992'` would match ...993. The missing
              1292 of a DECIMAL column beside a string past 81 digits is the
              same cause. MySQL's rules (`build/p35.out`, `p36.out`):
              - A DECIMAL that is not constant (a column or any expression)
                beside a constant string (a literal, a function of constants, a
                subquery with no table): DECIMAL, with DECIMAL's 1292, once a
                statement for each literal. DOUBLE still: a string column, a
                user variable, USER(), a subquery that reads a table, a DOUBLE
                literal, and two constants.
              - A BIGINT column itself (a table's, a derived table's, a HAVING
                alias of one, a group key) beside a constant string or DOUBLE
                that converts to an integer exactly ('+9', '9e15', '9.0',
                blanks either side): integers. One that does not (a fraction,
                out of range, text after it): DOUBLE, warned only for the text.
                DOUBLE for anything over the column (b + 0, -b, IFNULL(b),
                CAST, MAX) and for a variable or a subquery that reads a table.
              - Every comparison operator, either side first, NULLIF,
                = ANY, > ALL and IN of (SELECT 'lit'), rows and IN of rows,
                CASE WHEN: as above. CASE x WHEN '...': DOUBLE for both.
              - IN of one element: as `=`. Of more: a DECIMAL is DOUBLE; a
                BIGINT column exact only when every element is a constant
                string. `'...' IN (b, 1)`: DOUBLE.
              - BETWEEN: a DECIMAL with two strings is DECIMAL, with a string
                and a number DOUBLE; a BIGINT column exact when both bounds
                convert. `'...' BETWEEN b AND b`: DOUBLE.
              - The same in UPDATE, DELETE (text after the number is error
                1292), HAVING and over an index.
              `key_range` (`exec/session.cpp`) reads integer constants only, so
              a quoted one locks every key: wide, not wrong. A subquery of no
              table is constant even with WHERE or LIMIT; a HAVING alias of
              MAX(b) is DOUBLE; a string parameter beside either column is
              exact (`p37.out`). The statements are in `session.sql`
              (4425); the mend is written (`Evaluator::compare_sides`,
              `taken_beside`, `stands`) and waits for its first build. Seen
              failing (`build/tests-cmp-before.log`), a DELETE of the wrong row
              among it; 0.1.0 has it (blame: `compare_values` is 5d295da).
           d. The length of ROUND and TRUNCATE to a negative place of a DECIMAL
              wider than 65 digits is capped at 66 (MySQL: 83, 72, 82, 67).
           e. A DOUBLE of 0 decimals (`-x'01'`) in arithmetic, ABS and unary
              minus stays 17 long with 0 decimals; Kvasir gives 23 and 31. And
              `-x''`, `-b'0'`.
           f. A literal past 81 digits is written in an error as its 65 nines.
           g. `.666...` (81 digits) `+ 0` keeps 72: a sum's fraction has the
              words its whole part leaves of nine.
           h. `_latin1'...'` in an error shows the bytes as they were given.
           i. GROUP BY 99999999999999999999 is a constant, not a position left
              out: 1055 under ONLY_FULL_GROUP_BY.
           j. CAST AS YEAR is not supported: that statement leaves
              `session.sql`, as the gate holds what Kvasir claims.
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
  a cluster; no package is published.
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
  (2026-12-10) passed all nine jobs. Not settled: the coordinator's order keeps fuzzing
  and the full matrix to the Pis, and Kvasir's CI has both, kept at the
  maintainer's word of 2026-12-07.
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
