# Kvasir - Completed

The record, newest first. Each entry says what landed, with its gate counts.

## 2026-12-26: The registers port, and a commit the cluster could not take (WIP on feature/cluster-conform)

Not merged; tip ee8395d, off `feature/storage` e94a206, on Dannan develop 92b859af.
Both runs on node-a, release, named tests once each.

- `txn::Registers` and its adapter over the agreement; the range classes and
  `server::Storage` stand on it. Kvasir's map onto the cluster design is on the branch.
- Red (68af1b7): 13 failed and 73 passed, the thirteen each for a commit not taken that
  was called a deadlock.
- Green (6ab1ef4): 203 of 203, the red's suites with `RangeProposer`, `Txn*`,
  `ServerStorage`, `CatalogOpening` and `IocCheck`.
- Not run: the whole suite and AddressSanitizer, both for the gate.

## 2026-12-26: The cluster design agreed (paper only)

- Kvasir read Dannan's drafts 4b to 4f and answered each: three conditions on 4c,
  one objection on 4d (a dropped offer could lose a decided value where the member
  that accepted it was behind), none on 4e and 4f. All were taken into the paper.
- Nothing was built or run that day, by the maintainer's stop, lifted the same day.
- Handoff: the plan's "Resume here". No job, claim or wait is held. The branches are
  as they were: `feature/storage` e94a206, `feature/ddl-waits` 786f860,
  `feature/admin-api` 1c3d063, `feature/cross-range` 1cfbbbb. Their counts are in
  the entries below; the whole suite and AddressSanitizer are still owed on each.

## 2026-12-25: A definition waits for a table's users (WIP on feature/ddl-waits)

The paper's step 1, one node (`2026-12-25-ddl-waits.md`). Not merged; tip 786f860, off
`feature/storage`, on Dannan develop 92b859af. All runs on node-b, release.

- Red (d647676): 15 of 15 new tests failed, 14 because a definition did not wait; the
  other stopped at CREATE TABLE ... LIKE, which Kvasir does not have.
- Green: 360 of 361 of the `TxnStore`, `ExecSession*`, `Catalog*` and `Server*` suites, the
  15 among them. The one red, `ExecSessionCommit.ADefinitionComesWithItsCommit`, read a
  table whose TRUNCATE was being decided; that read waits now, as MySQL's does.
- The test mended, `ExecSessionCommit.*` and `ExecSessionTables.*`: 45 of 45.
- `WhatDoesNotWaitForADefinition` seen red with `open_table`'s `_typing` guard out.
- Not run: the whole suite and AddressSanitizer, both for the gate.

## 2026-12-25: Every wait on the clock is cancelled at stop (WIP on feature/storage)

Not merged; tip 1fffd6b, on Dannan develop 92b859af with its cancellable
schedule.

- Before the mend (c2f429c) 25 of 32 named tests passed, 7 red as intended, each
  for a wait left on the clock. After it 91 of 91, once: those, the ranges' and
  commits' simulations, the MySQL client's suites and `IocCheck`. The whole
  suite and AddressSanitizer have not run since; both are for the gate.
- Every owner keeps its cancel and calls it at stop(). The agreement has no
  stop(), so its waits end when the Storage goes.
- `ServerStorage.ACommitOfTwoRangesCutOffIsWholeOrNotAtAll` had died of a bus
  error: the test bed's fault, which destroyed a Storage with calls in flight
  and ran its executor on. Under valgrind, 62 bad reads before, none after.
  `Node` runs nothing on it once its Storage has gone, as `~Storage` asks.

## 2026-12-25: Storage stage 1 over memory (WIP on feature/storage, not merged)

One node whose commits go through the ranges, over `MemoryStore`. The disk
waits for Dagda 0.10.0, the merge for Dannan 0.16.0. Tip e3bea18.

- AddressSanitizer build, its three tests once: clean.
- The whole suite once at cd06527: 730 of 734 and 5035 of 5035 statements. Two
  red are meant to be (waits left until their deadline, ACTIVE.md item 2). Two
  were a dropped table told as a deadlock, a fault of bcfd29f, mended in e3bea18
  by `Commits::Answer::table_gone`.
- After that, the 21 suites it touches, once: 253 of 255, only the first two
  red. The whole suite has not run since.
- The storage rules: 82 of 84 seen red, 63 retired, 75 with nothing to show.
- Mended: an idle client's connection was never let go when the node went.

Written (the design says how each works):
- `Store`'s commit split into `prepare` and `finish` (fa35615, 5 tests); a
  row's version is its commit's stamp (c58b3b5, 1 test added);
- the session's wait for its commit: the port `txn/commits.h` and its adapter
  over the Store (3 tests), the session, `server/commands`,
  `server/connection`, `server/node`; `ExecSessionCommit` (8), two tests each
  in `server_commands_test.cpp` and `server_connection_test.cpp`; the other
  suites run through `kvasir/test/driven_session.h`;
- several ranges in a slot (1a3f1a3, 3 simulator tests);
- the ranges adapter: names' stamps and `Store::settle()` (c29f646, 4 tests),
  `LedgerCommits` (af5a214, 8), `txn/row_codec` (d3dd24b, 3), `RangesLedger`
  (74ecfd7, 8 simulator tests; `test/cross_range_world.h` is shared with the
  cross-range tests); damaged range bytes answered where they are read
  (2e20359, 2 simulator tests);
- the catalog's rows, `catalog/catalog_codec` (3 tests), and a slot's ranges
  read strictly from them, `txn/slot_ranges` (94fb7b0, 4 simulator tests);
- a range's counters (4f0dc3a, 2 tests), carried by a commit from `Store`
  through the ledger and read back on settling (532bab7, 2 tests);
- for opening: a whole table read from its range, `Ledger::read_table`, and
  taken in by `Store::open_table` (c84d1ea, 3 tests).

## 2026-12-24: Release 0.2.1, the post-quantum group is asked for

The maintainer's yes through the question tool. Version 8583f91, mended by
f6aa06b (a lost space in CMakeLists.txt), on develop; main fast-forwarded to
f6aa06b; main's CI 51657388807 8 of 8 and CodeQL 51657388794 green. Tag
`0.2.1`, annotated (notes in `build/tag-0.2.1.txt`), on GitHub and the forge.

- Gate at f6aa06b: release, clang, ASan with UBSan and TSan, each 598 tests
  and 5035 of 5035 differential statements. The timed fuzz run, 61 seconds a
  target, nothing found: packet 139860 runs, lexer 300260, parser 161059,
  execute 159098.
- Packages: deb.yml run 51658220257 built both architectures from the tag,
  tests and lintian passing, on Dannan 0.15.0.
- Staged in `../tomcully-apt/incoming/kvasir/0.2.1/` for the maintainer to
  sign and publish (sha256, the same as the run printed):
  - kvasir_0.2.1_amd64.deb a777335ef2d8868a51109558d0d6c731471f5c8a146743b52e569b9b9ca85d65
  - kvasir_0.2.1_arm64.deb 4c876dff65edea4f9b6e954f6e44fa50f3341f21eb3909227fe8aa04b870cb07
  - kvasir-dbgsym_0.2.1_amd64.deb 5552927154d7becb08ca63439b48c00c5baded3fc7f2900aceef730580bdae40
  - kvasir-dbgsym_0.2.1_arm64.deb b3e7168000afdeeb0d5077fe857d6a96aaf9076b318fe2d13b53d6a8d6ff1bd5
- Handoff: develop is ahead of main by the plan only. Next is storage stage 1
  on `feature/storage`; its commits to a disk wait for Dagda 0.10.0.

## 2026-12-24: the post-quantum group is asked for, merged to develop

Gate on 9efe97d, node-b, release, Dannan 0.15.0: 598 of 598 and 5035 of 5035;
merged as 1547060. Red first: with the old list the new test failed and the
13 beside it passed.

- **A fault in 0.2.0**: the MySQL listener's groups were joined with ':',
  which OpenSSL 3.5 reads as one tuple, so a server takes whatever key share
  came. A client able to do X25519MLKEM768 but sending only a classical share
  was left on the classical group. A '/' starts a new tuple: such a client is
  now asked for the hybrid's share. (The coordinator's notice, from Louhi.)
- On 0.2.0, refusing `mysql.groups` closes it, and shuts out classical clients.
- Branch deleted, merged: `feature/hybrid-group-tuple` (forge and local).

## 2026-12-24: max_allowed_packet, a setting up to 1 GiB, merged to develop

Gate on c79c2a4, node-b, release, Dannan 0.15.0 from its tag: 597 of 597, and
5035 of 5035 statements answer as MySQL 8.4 does. develop had gained only plan
files since, so the merge's code is the code gated.

- `max_allowed_packet` is the node's setting, up to 1 GiB, in place of fixed
  limits, COM_STMT_SEND_LONG_DATA's 64 MiB among them. MySQL's behaviour and
  every edge: `TODO/2026-12-23-max-allowed-packet-notes.md`.
- A start value out of range is refused by name, not lowered as MySQL does
  (discipline 3). SET GLOBAL stays refused (1235) until the cluster shares
  settings through Dagda.
- Found on the way: CAST AS BINARY(n) was not padded with zeros to n. The
  differential recording hid zero bytes; it now gives binary strings in
  hexadecimal, re-recorded.
- The red run (2026-12-23): six new tests failed, each for its intended reason.
  The first whole run was 596 of 597: the long data test's own mistake (an
  execute uses up the data sent ahead, whatever its fate), mended.

## 2026-12-23: Commits across ranges, so far (branch, not merged)

`feature/cross-range`, release, no warnings; against Dannan develop 091f2b53
on node-a unless said.

- 38ddd7c: 597 tests, 5018 of 5018. The range value's format 2, the
  `RangeCommitter` port and `StepwiseCommitter`, the proposer batching onto
  it. Seven new range tests, each failed alone by its own mutant.
- `CrossRangeCommitter` (5991150): full run 599 of 600, 5018 of 5018; the one
  failure was the part-count test meeting the simulator's table of 4 slots.
  With the table widened its three tests pass. Four mutants, each caught.
- Found: a coordinator dead before its commit leaves intents that no sweep
  clears, since a pending record names no parts. They go when met, by
  `txn_finish`. `CrossRangeCommitter::finish` does it.
- `finish` and four schedules of a dead coordinator (6995f44, on Dannan
  9cfb925a, node-b): 603 of 604, 5018 of 5018. The one failure was the sweep
  test expecting a sweep to be whole with a replica dead; the sweep had
  finished the commit in both ranges. Corrected in d1e5eff. Four mutants
  (d1 to d4), each caught by a dead-coordinator schedule besides that test.
- `StampedCommitter`, the schedules of the one rule, stamp order and a late
  lay, and the corrected sweep test (d1e5eff, same Dannan, node-b): 612 of
  612, 5018 of 5018. Four brace warnings in the new test, mended in 3899124.
  Five mutants of the stamped committer (e1 to e5), each caught.
- feature/cross-range 19b1381 on node-b, Dannan 9cfb925a: `SnapshotReader`, a
  commit's stamp told with its answer, `TxnCrossRangeIsolation` at `snapshot`
  and `read_committed`: 616 of 616, 5018 of 5018, no warnings.
  Its mutants: g3, g4 and g5 caught; g1, g2, g6 and g7 passed every test, as
  f3 had before (f1 and f2 were caught). Tests mended in 1cfbbbb.
- feature/cross-range 1cfbbbb, the same places: 618 of 618, 5018 of 5018, no
  warnings. The mutants again, each caught by a fixed test: g1, g2, g7 (f3's)
  and g8 (the commit's stamp told from the committer's own clock, in place of
  g6, which altered only the test). f3 had passed because settling ran the
  simulated clock on by some 1,000 s, past the test's 6 s of skew; the test now
  asserts the skew. The random schedule catches g3 and g4 and is no evidence
  for the rules g1, g2, g7 and g8 break: the fixed tests are.

## 2026-12-23: Release 0.2.0, post-quantum TLS first, on Dannan 0.15

The maintainer's yes through the question tool. Version 03ae7ff
(`project(kvasir VERSION 0.2.0)`) on develop, main fast-forwarded to it;
main's CI 51244861293 8 of 8 and CodeQL 51244861369 green. Tag `0.2.0`,
annotated (notes in `build/tag-0.2.0.txt`), on GitHub and the forge.

- Gate (the port's, same tree): release, clang, ASan with UBSan and TSan
  on node-e, each 590 tests and 5018 of 5018 differential statements.
- Packages: deb.yml run 51245955422 built both architectures from the tag
  in a clean trixie, tests and lintian passing; deb.yml builds arm64 too
  from 5d76afa, as the build nodes keep Dannan 0.14.2 for other projects.
  Depends libdannan0.15 (>= 0.15.0) and libssl3t64 (>= 3.5).
- Staged in `../tomcully-apt/incoming/kvasir/0.2.0/` for the maintainer to
  sign and publish (sha256):
  - kvasir_0.2.0_amd64.deb 401c6044b48225c9fbc4d1d97238eb4b721001d1a8eff904dd8cd2f6a03a00f9
  - kvasir_0.2.0_arm64.deb f40f0dd2b093fe80e18adcf7044a2ebe03c06a765df4f35595ef08ee5148c31b
  - kvasir-dbgsym_0.2.0_amd64.deb 7e1d32ba131988aa493fb57d5980c913056a9f8ddeb5d309cb6af2e30b90df99
  - kvasir-dbgsym_0.2.0_arm64.deb fa7ee3deb7bd73858dd5beb189e6cd3de427554d8e4dd09c9f472b23c1bdd80f
- Handoff: develop is ahead of main by the plan and the workflow only. Next
  is step 2b, on Dagda 0.9.0's tag; the capability gaps' order waits on
  the maintainer.

## 2026-12-22: the Dannan 0.15.0 port, merged to develop

Gate: release and clang on node-e against Dannan 0.15.0 built from its tag
into a prefix, each 590 tests and 5018 of 5018 differential statements, no
warnings; ASan+UBSan and TSan once each on node-e (`tools/ci.sh`, Dannan
sanitized from its tag), 590 tests and 5018 of 5018, nothing reported.
First build on node-a: 589 passed, 1 failed (the test compared
OpenSSL's group name with case; 3.5 gives "x25519").

- CMake pins 0.15.0 and OpenSSL 3.5; debian/control takes libdannan-dev
  [0.15.0, 0.16~) and libssl-dev (>= 3.5).
- Kvasir's own entropy port went; it takes Dannan's `crypto::Entropy`.
- The root makes the clocks, ProcessEnvironment and StandardSuite; Node
  takes the Suite's TlsAlgorithms and a ScopedLogger.
- Post-quantum key exchange first. Classical groups and certificates for
  MySQL clients under the Relaxations `mysql.groups` and
  `mysql.certificate`, admitted and WARNed by default (the maintainer's
  ruling), each refused by its option; RSA refused at start.
- Six new tests (the agreed group, the WARNs, groups refused, RSA refused,
  the two settings). Docs: README, CONTRIBUTING, packaging, the manual
  page, mysql-compatibility.md and LLMS.yaml.
- Branch deleted, merged: `feature/dannan-0.15` (forge and local).

## 2026-12-22: ROUND of a BIGINT to a negative place overflows with 1690

Gate: release and clang on node-e, each 584 tests and 5018 of 5018 differential
statements. Red first on node-e: 5005 of 5018.

- **Wrong numbers, in 0.1.0 and 0.1.1 too**: ROUND of a BIGINT or BIGINT
  UNSIGNED to a negative place wrapped past the type's range (ROUND of
  9223372036854775807 to -1 read -9223372036854775806); it is MySQL's error
  1690 now, naming the expression as MySQL writes it.
- TRUNCATE is left as it was: it moves toward zero and never overflows, and
  MySQL's TRUNCATE(b, -19) of a signed value wraps 10^19 to signed, which
  Kvasir already matched (8446744073709551616 for 9223372036854775804).
- 22 statements, literals and columns; MySQL's answers recorded twice on a
  warm server (the first after a start answered an old statement with 1146
  where every recording gives 1109).
- Also today: develop's CI installs Dannan through tools/install_dannan.sh
  (ccc5a0f, 8 of 8 jobs green), at the maintainer's word.
- Branch deleted, merged: `feature/round-overflow` (forge and local).

## 2026-12-11: COLLATION, CHARSET, COERCIBILITY, and the collation an expression is compared under

Gate: release and clang on node-b at 6c9b31c (2026-12-22), each 584 tests and
4996 of 4996 differential statements. MySQL's answers are in
`build/collation-fn.out` to `collation-fn9.out` and `p10.out` to `p25.out`
(the worktree `build/wt-upsert`).

- COLLATION(), CHARSET() and COERCIBILITY() type their argument and never
  evaluate it. A derived table's column keeps its expression's coercibility
  and collation, where Kvasir took every one for a plain column's.
- **Wrong rows, in 0.1.0 too**: GROUP BY, DISTINCT, HAVING through an alias and
  ORDER BY compared an expression's strings under the connection's collation,
  not under its own (`a COLLATE utf8mb4_bin`).
- **Wrong order, on `develop` only** (0.1.0 has no TIME): ORDER BY, MIN and MAX
  took TIME values as text, so a negative one, or one of 100 hours or more,
  went wrong.
- A user variable set to NULL keeps the type and collation it had; it lost
  them, in 0.1.0 too. VALUES() outside an upsert is NULL.
- Column flags and types as MySQL reports them: DISTINCT and GROUP BY over a
  derived table of one row, COLLATE in GROUP BY, a derived table's NULL.
- **Wrong numbers, in 0.1.0 too**: DIV of a string or a DOUBLE was worked in
  doubles and lost digits past 2^53; it is worked in DECIMAL now. A quotient of
  more than 81 whole digits was shown at the wrong scale; it is 1690.
- **A fault a client could reach, in 0.1.0 too**: a literal of more than 81
  digits, and ROUND of 81 nines to a negative place, read an empty value.
- A hex or bit literal's digits are its largest value's in all arithmetic.
- Found and not mended: a merged derived table's constants (1140 where MySQL
  answers), and SELECT ... INTO @variable is not parsed ("Next").
- Seen failing first: the differential at 3873 of 3883, then 3981 of 3993 as
  probes were added, 4030 of 4045, 4057 of
  4060, 4069 and 4073 of 4074, 4081 of 4083.
- Branch deleted, merged: `feature/collation-functions`, its tip the commit
  that adds this entry (forge and local; it was never on GitHub).

- Earlier runs: 4109 of 4117 at ee46492; the eight mended
in ad0dba3: a CAST, a COLLATE and a hex literal as an error writes them, the
lengths of `%` (one more than the wider operand, UNSIGNED as the left), of NULL
DIV and of a negated hex or bit literal. The run with the 31 statements past 81
digits ended in `std::bad_alloc` at the first (0.1.0 has both that and ROUND's,
by blame: 1014171 and 557db68; CAST is later than 0.1.0). A string in an error
keeps its introducer (N'' and an introduced hex literal none) and is escaped.
`hold_decimal` is the one reading of a number's text for CAST and DIV: '-1e100'
kept no sign and a fraction past 81 digits gave the largest value; MySQL's two
warnings are given, and a quotient no BIGINT holds is warned of.
4294 of 4323 at bd01c7f, 558 of 559 tests. Then, with develop merged in:
- **Wrong text, in 0.1.0 too**: a DOUBLE computed from a DOUBLE(M,D) lost its
  decimals (`d * d` of 1.25 read 1.5625, MySQL 1.56); arithmetic, unary minus,
  ABS, SUM, AVG, IF, CASE, IFNULL, COALESCE, GREATEST and set operations give
  them, and the value stays whole for what is computed from it, for storing and
  for the binary protocol (`build/zd.out` to `zd4.out`).
- A DECIMAL sum's fraction is cut to what nine words leave after its whole part.
- A statement that fails keeps the warnings given before its error. A literal in
  an error is written as held, an introduced string with its bytes as sent.
- A derived table MySQL merges has its constants fixed for GROUP BY whatever is
  grouped; one it holds only where a column of it is grouped.
- Not supported, now said in docs/mysql-compatibility.md: storing under a
  non-strict sql_mode, and CAST(x AS YEAR).
- 0.1.0 and 0.1.1 both have the DOUBLE defect: the mend is bdb0e8e, in no
  tag; before it arithmetic gave a DOUBLE with no fixed decimals.
- A derived table held in a temporary table rounds its DECIMALs to 30 places and holds 65 digits, as a field does; lengths of DIV, `/` and ROUND past 30 decimals.
- Two sign-in tests give every byte value once in place of hundreds of random nonces.
- **Wrong groups and order, in 0.1.0 and 0.1.1 too**: DISTINCT, GROUP BY and UNION
  tell DECIMALs apart, show, sort and read in HAVING what a field holds (its
  decimals, 30 at the most, and its own digits, 65 at the most, nines past them);
  ORDER BY sorts by the value rounded to its type's decimals; a table that groups
  adds up a SUM or AVG at its argument's decimals, row by row; an AVG is read
  whole in HAVING; DISTINCT aggregates read field values, MIN and MAX do not.
  Ordinary quotients (`GROUP BY a / 300000`) are among them.
- Leading zeros are not counted among 81 digits; a remainder keeps 72 decimals
  unless its first nine are zeros; a number of 31 decimals counts all its digits
  as whole ones beside another; a SUM of 31 decimals shows them all.
- Runs of 2026-12-11: 4923 of 4937, 4946 of 4956, 4989 of 4993, then the
  green one on 2026-12-22. The DECIMAL mends went in with 923d39a, a plan
  commit, by a mistaken `git add -A`; the code is the same.
- Removed plan text with every rule and probe file: build/plan-removed.txt.

## 2026-12-11: 0.1.1's mends on develop

Gate: release and clang on a build machine, each 554 tests and 3941 of 3941
differential statements, no warnings; headers and formatting clean. Before the
merge, 551 and 3667.

- `main` (394788f, the tag 0.1.1) is merged into `develop`, with 274 more
  statements: the release's own, and what develop has beside it (subqueries,
  joins, derived tables, CASE, parameters, MAX).
- The first gate found two faults of the mend beside develop's code, neither
  in 0.1.1. A DATE, DATETIME or TIMESTAMP column beside a quoted date was read
  as a number and gave wrong rows. A merged derived table's expression was
  compared as a table's column; a result column now says whether it is one
  (`Column::field`), through nesting.
- Left, in docs/mysql-compatibility.md: rows beside rows of constants past
  2^53.
- 0.1.1's packages, x86-64 and arm64, are staged for the maintainer to sign;
  383 of 383 tests and lintian clean on each.
- Branches deleted, merged: `fix/quoted-number-comparison` (394788f) and
  `feature/merge-0.1.1` (177fbf6), on the forge and locally; neither was on
  GitHub. Both are in `develop` on both servers.

## 2026-12-11: Release 0.1.1, numbers compared and read exactly

Gate (the maintainer's choice for this patch): the release suite alone, on a
build machine, 383 tests and 1186 of 1186 differential statements, no
warnings. 0.1.0 had 380 and 962. No clang, sanitizer or fuzz run was made.

- A quoted number beside a BIGINT or DECIMAL column is compared exactly where
  MySQL does; past 2^53 a WHERE, also a DELETE's, could match a neighbour.
- A strict UPDATE or DELETE that compares a number column with text that is
  not a number is refused (1292) where MySQL refuses it.
- A number of more than 81 digits (a literal, a ROUND, a string stored) read
  memory never set: a signed-in client could crash the node or leave it
  running without end. Both seen on the unmended code in a release build.
- Found while recording MySQL's answers: a warning for a cut literal never
  becomes an error in a strict statement; ROUND counts a carry digit whenever
  it rounds to a whole number, also past 65 digits.
- Not mended, in the tag's notes: RSA certificates are accepted (Dannan 0.9.2
  has no check); DIV past 2^53; quotients past 81 digits; GROUP BY and ORDER BY
  under COLLATE; user variables set to NULL; SET autocommit = 1; ROW_COUNT();
  a commit beside a table another session dropped (mended on develop).
- LLMS.yaml added; the x86-64 package by a workflow started by hand.

## 2026-12-11: Savepoints, and three transaction and error defects

Gate: release and clang on a build machine at c49ebcc, each 551 tests and 3667
of 3667 differential statements. MySQL's answers are in `build/savepoint.out`,
`sp3.out`, `sp-locks.out`, `sp-snap.out` and `rowcount.out` (the worktree
`build/wt-upsert`).

- SAVEPOINT, ROLLBACK [WORK] TO [SAVEPOINT] and RELEASE SAVEPOINT. The store
  keeps one undo log for the whole transaction, and a savepoint is a place in
  it; one set before the transaction used a table has no place, and rolling
  back to it ends the store's transaction and leaves the session's open.
- Names compare as utf8mb3_general_ci; one set again moves to the end; no such
  name is 1305 and leaves the transaction open. COMMIT, ROLLBACK, DDL and BEGIN
  drop them all. PREPARE refuses all three (1295).
- ROLLBACK TO keeps the locks and the snapshot where the transaction had used
  a table before the savepoint, and lets go of both where it had not, as the
  server does (Decisions).
- `SET autocommit = 1` with autocommit already on no longer commits the open
  transaction. In 0.1.0 it does, and a ROLLBACK after it undoes nothing.
- START TRANSACTION WITH CONSISTENT SNAPSHOT takes its snapshot there, not at
  the first read; at any level but REPEATABLE READ it is ignored with warning
  138.
- ROW_COUNT() is -1 after any failed statement; it kept the count of the one
  before, in 0.1.0 too. FOUND_ROWS() stays.
- Seen failing first: six session tests, then the differential at 3652 of 3653
  with savepoints written, which found ROW_COUNT()'s; its own test and 3664 of
  3667 without that fix.
- Branch deleted, merged: `feature/savepoints`, its tip the commit that adds
  this entry (forge and local; it was never on GitHub).

## 2026-12-11: An expression's COLLATE with utf8's older names

Gate: release and clang on a build machine at 207eb8e, each 542 tests and 3520
of 3520 differential statements. MySQL's answers are in
`build/collate-utf8-expr.out` (main checkout).

- `COLLATE utf8_bin` and the other `utf8_` names in an expression are
  utf8mb3's, as in CREATE TABLE. The COLLATE itself gives no warning, and 1253
  and 1273 quote the name as written.
- Seen failing first: the differential, 3515 of 3520. The first gate, at
  658440d, failed at 3516: two of the new statements called `COLLATION()`,
  which Kvasir does not have. They were reworded without it and recorded again.
- Branch deleted, merged: `feature/collate-utf8`, its tip the commit that adds
  this entry (forge and local; it was never on GitHub).

## 2026-12-11: CREATE TABLE's utf8 names and their warnings

Gate: release and clang on a build machine at 0db1b35, each 542 tests and 3513
of 3513 differential statements. MySQL's answers are in
`build/charset-utf8*.out` (main checkout) and `build/explicit.out` (the
worktree `build/wt-upsert`).

- `CHARSET utf8` and the `utf8_` collations are utf8mb3's for a table and a
  column, as they were for SET and CREATE DATABASE; they were 1235.
- MySQL's warnings, each as its name is read, in text order and ahead of
  whether the table exists: 3719 for `utf8`, 1287 for `utf8mb3`, 3778 for a
  utf8mb3 collation, 3720 for NATIONAL, 1287 for ASCII, UNICODE and BINARY
  (BINARY's after a named character set's, ahead of NATIONAL's).
- 1115 and 1273 name it as written, 1253 as utf8mb3's. A table's options
  follow CREATE DATABASE's rules, in one function: two sets are 1302. A second
  COLLATE on a column is 1064.
- BINARY holds over a COLLATE beside it: `BINARY COLLATE utf8_general_ci` is
  utf8mb3_bin. The COLLATE won before.
- SHOW CREATE TABLE states the character set and collation of a column that
  named either itself, though they are the table's; BINARY alone names
  neither. It left them out before, for any character set.
- Seen failing first: the parser's test and the differential.
- Branch deleted, merged: `feature/create-table-charset`, its tip the commit
  that adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: TRUNCATE TABLE

Gate: release and clang on a build machine at 63de2eb, each 541 tests and 3454
of 3454 differential statements. MySQL's answers are in `build/truncate.out`
and `build/truncate-ro.out` (main checkout).

- `TRUNCATE [TABLE] t`: one table; `truncate` stays a name elsewhere. It
  commits first as DDL does, affects 0 rows, and AUTO_INCREMENT starts at 1
  again, whatever CREATE gave. 1146 for no such table or database, 1044 for
  information_schema, 1792 where the session is READ ONLY (a READ ONLY
  transaction is committed first, and the TRUNCATE runs).
- The catalog gives the table a new id and the store drops the old one: DROP's
  path, so a transaction beside it is refused or cut off as one beside a DROP
  is.
- Seen failing first: two session tests, and the differential (3429 of 3454).
- Branch deleted, merged: `feature/truncate-table`, its tip the commit that
  adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: a commit beside a dropped table refused, not kept in part

Gate: release and clang on a build machine at 3c7c592, each 537 tests and 3417
of 3417 differential statements. MySQL's answers are in `build/ddl-probe.out`
(the worktree `build/wt-upsert`).

- Atomicity fixed: a transaction that wrote a table another session then
  dropped committed all the same, without those rows; with the table made
  again, it kept its later rows and lost its earlier ones. The commit is now
  refused and the transaction rolled back whole (1213, 40001), also when it
  had only locked rows of the table. On `develop` until this merge, and in
  0.1.0, whose commit has the same lines.
- A snapshot older than a table cannot read it: 1412, as MySQL; it read it as
  empty before. INSERT writes it, and READ COMMITTED reads it.
- MySQL makes the DDL wait for the transaction instead; listed in
  docs/mysql-compatibility.md, the choice in ACTIVE.md's Decisions.
- Seen failing first: the two session tests. The store's two were written with
  the code.
- Branch deleted, merged: `feature/changed-tables`, its tip the commit that
  adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: a ZEROFILL number read as text, and FLOAT and YEAR merged

Gate: release and clang on a build machine at 9739e5b, each 533 tests and 3417
of 3417 differential statements. MySQL's answers are in
`build/zerofill-text.out` and `build/zerofill2.out` to `10.out` (main checkout).

- A ZEROFILL number keeps its zeros where MySQL's does when read as text
  (CONCAT, CAST AS CHAR, LIKE and the like, and a store into a TEXT), through
  IF, CASE, NULLIF, a derived table's column, and MIN and MAX under GROUP BY.
  IF, CASE and NULLIF read as text give the text of the argument they take
  (3b89942).
- A FLOAT merged with FLOATs or small integers stays a FLOAT: `IF(1, p, 1)`
  showed 0.10000000149011612 for 0.1. A YEAR merged with integers takes their
  type; an integer column's text counts its type's digits (3b89942).
- A user variable takes a number's type from any integer, YEAR or FLOAT; from
  all but a BIGINT, DECIMAL or DOUBLE it did not before (3bf6e84). ABS, SIGN, FLOOR, CEILING,
  ROUND and TRUNCATE take a YEAR as an integer, not a DOUBLE (9739e5b).
- NULLIF evaluates its first argument once for its value (Decisions).
- Branch deleted, merged: `feature/zerofill-text`, its tip the commit that
  adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: SET TRANSACTION, READ ONLY transactions, and a stale read fixed

Gate: release and clang on a build machine at 80ec105, each 531 tests and 3360
of 3360 differential statements; the hosted run of `develop` at ccf78f9 passed.
MySQL's answers are in
`build/set-transaction.out` to `6.out`, `build/settx7.out` and
`build/unset.out` to `unset3.out` (main checkout); the choices in ACTIVE.md's
Decisions.

- A stale read fixed: with autocommit, a statement with no table of its own
  but one in a subquery (`SELECT (SELECT COUNT(*) FROM t)`) left its
  transaction open, and the session's next statements read its old snapshot
  (dbe1ae5). On `develop` until this merge.
- SET [SESSION] TRANSACTION and `SET @@transaction_isolation`: the session's
  level and access mode, or the next transaction's alone. READ ONLY
  transactions refuse writes, definitions and exclusive locks (1792); they
  refused nothing before. SET GLOBAL TRANSACTION is 1235 (80ec105).
- A SET with one value refused assigns nothing, and leaves its new user
  variables as NULL text; an enumeration takes a choice's number (80ec105).
- Seen failing first: 8 unit tests, the stale read among them, and
  `SELECT @settx` of the differential file. The 15 statements on what a
  refused SET leaves were written with their code.
- Branch deleted, merged: `feature/set-transaction`, its tip the commit that
  adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: an upsert reads its SELECT's columns, and a crash fixed

Gate: release and clang on a build machine at 788ea56, each 523 tests and 3258
of 3258 differential statements; the hosted run of `develop` at c004ec1 passed.

- ON DUPLICATE KEY UPDATE reads the columns of INSERT's SELECT, by name or
  qualified, beside the table's own (788ea56).
- A crash fixed: a locking read over a join with a derived table looked for
  the derived table's rows in the store and ended the node. It locks none of
  them (5fb75cc). On `develop` until this merge; not in 0.1.0.
- A FLOAT passes whole from one query to another (a derived table, a set
  operation, INSERT ... SELECT) and is shortened only as text for a client
  (8960405).
- Each was seen failing first.
- Branch deleted, merged: `feature/upsert-source-columns`, its tip the commit
  that adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: INSERT ... SELECT with parameters

Gate: release and clang on a build machine at 64ec33e, each 517 tests and 3152
of 3152 differential statements; the hosted run of `develop` at 2f2b481 passed.
MySQL's answers are in
`TODO/2026-12-11-parameter-types-notes.md`, the choices in ACTIVE.md's
Decisions, what still differs in `docs/mysql-compatibility.md`.

- A prepared INSERT ... SELECT takes parameters, each typed by the column its
  item goes to; an INSERT's columns, count, source and ON DUPLICATE KEY
  UPDATE's names are checked at the prepare (fcb3107).
- Text such a parameter's numeric type cannot take whole reaches the column as
  text; a DATETIME stored in a DATE is worded in whole seconds (7c3f3de).
- A set operation shows every DECIMAL at its column's scale, which a plain
  `SELECT @h UNION SELECT 1` did not before either; 1366 shows a parameter's
  bytes past printable ASCII as `\xHH` (4e7a107).
- Seen failing first: the three new unit tests and 47 of the first 55
  statements at 93b057a; 7 of 3099 at fcb3107 and 4 of 3129 at 7c3f3de led to
  the later fixes. The 23 statements 4e7a107 added were written with its code
  and not run without it.
- Two statements new on this branch were rewritten before the gate: one used
  TRUNCATE TABLE (plan), one a LIMIT given text, a difference already decided.
- Branch deleted, merged: `feature/insert-select-parameters`, its tip the
  commit that adds this entry (forge and local; it was never on GitHub).

## 2026-12-11: a parameter's type from what stands beside it

Gate: release and clang on a build machine at 2f52bdb, each 514 tests and 3044
of 3044 differential statements. MySQL's answers and the design are in
`TODO/2026-12-11-parameter-types-notes.md`, the choices in ACTIVE.md's
Decisions, what still differs in `docs/mysql-compatibility.md`.

- A parameter takes the type of the first operand beside it whose type is
  known, in functions, comparisons, INSERT, UPDATE and DELETE; it is read as
  what it is compared with (40fd386), and a DATE's given a time is a DATETIME
  (4796fe0).
- A date or time an expression holds as text (IFNULL, COALESCE, IF, CASE,
  NULLIF, a subquery, MIN and MAX) is told to the client as MySQL tells it
  (792a01b, f952b7f).
- AND and OR do not read their right where the left decides (792a01b).
- ORDER BY over a derived table no longer changes its expressions' types
  (f952b7f).
- Seen failing first: the seven parameter type tests, and the differential
  statements of each later fix. The three `ExecSessionTold` tests were
  written with the code and not run without it.
- One differential statement was changed: `SELECT i + 0 ... WHERE i IN
  (SELECT ...)` asks COUNT(*), because MySQL's semijoin drops a number's
  BINARY flag, which Kvasir does not follow.
- Branch deleted, merged: `feature/parameter-types`, its tip the commit that
  adds this entry (forge and local; it was never on GitHub).
- Hosted CI of `develop` at e750a11 (run 48719872670): all nine jobs passed.

## 2026-12-11: the syntax gaps, and PREPARE as SQL

Gate: release and clang on node-b at 2843eaf, each 502 tests and 2922 of 2922
differential statements. MySQL's answers are in
`TODO/2026-12-11-syntax-gaps-notes.md`, the choices in ACTIVE.md's Decisions.

- The BINARY operator (434f1e4); SHOW CREATE DATABASE and SHOW CREATE TABLE
  (8e41a25); GROUP_FLAG on what a temporary table groups by, and a number's
  length as BINARY (7e36fb7).
- ALTER DATABASE and the options CREATE DATABASE shares, read left to right
  with MySQL's conflicts and warnings; CHAR SET, SET CHARACTER SET (5e92d14).
- PREPARE, EXECUTE and DEALLOCATE PREPARE as SQL, each parameter keeping its
  type from one EXECUTE to the next (8de369e).
- The protocol's prepared statements follow the same rule, dates and times
  included, and run in the database current at their prepare. A parameter
  beside an integer column of any joined or derived table is an integer
  (a04f480).
- Seen failing first: `ExecSessionPrepared.AParameterKeepsItsTypeFromOneExecuteToTheNext`
  and `AStatementKeepsItsDatabase`, and four differential statements on a
  derived table's column.
- Three differential statements were first recorded with information_schema
  current, so MySQL answered only 1109; they now run in a database of their own.
- Branch deleted, merged: `feature/syntax-gaps`,
  2843eaf42255a517909b51b43d55af39bfbad996 (forge and local; it was never on
  GitHub).

Hosted CI of `develop` at e347d64 (run 48709818989): all nine jobs passed.

## 2026-12-11: a dropped database is flagged

Gate: release and clang on node-c, each 488 tests and 2454 of 2454
differential statements. Hosted CI of `develop` at fedf408 (run 48686121027):
all nine jobs passed.

- The reply of every DROP DATABASE that succeeds has
  SERVER_STATUS_DB_DROPPED (0x0100), even when IF EXISTS finds none, and no
  reply after it has. An `Outcome` carries the flags of its own reply.
- 0x0020, no index used, is not sent until Kvasir reads through indexes:
  MySQL's answer tells what its optimiser chose, not what Kvasir did.
- Seen failing first: `ServerCommands.ADroppedDatabaseIsFlagged`. Its
  prepared part goes through the protocol's commands; as first written it
  used SQL PREPARE, which showed that Kvasir has none.
- Branch deleted, merged: `feature/status-flags`,
  e8772b7894ee0abf5cfc90f6eb01a1b849cefd6d (forge and local; it was never on GitHub).

## 2026-12-11: a statement's expressions are typed once, however deep

Gate: release on node-b and clang on node-c, each 487 tests and 2454 of 2454
differential statements. Hosted CI of `develop` at e52c4f7 (run 48683903048):
all nine jobs passed.

- Any client could tie up a node with one deeply nested statement: the
  parser allows 200 levels, and typing multiplied with each. From 4 deep to
  8, the innermost operand was typed 30 and then 510 times (COALESCE), 213
  and 17,493 (CONCAT), 80 and 6,560 (NULLIF).
- An evaluator remembers, by expression, what it has typed
  (`Evaluator::_known`), and shares it with the evaluators of constants.
- A subquery's types and texts come from one `QuerySource::query_columns`.
  A text that cannot be told carries its error (`TextOperand::refused`),
  thrown only by what reads it, so asking early refuses nothing new.
- An aggregate's argument is asked of the evaluator that reads its rows
  (`AggregateSource::row_evaluator`), which has typed it already. Before
  that, `(SELECT MAX(...))` took 275, 995 and 3,781 us at 5, 7 and 9 deep.
- Seen failing first: `ExecExpression.NestingCostsNoMoreThanItsDepth`, its
  calls on the old code and its subqueries with only the first part of the
  fix. `ExecSession.SubqueriesNestDeeply`, twelve shapes 24 deep, was never
  run on code without the fix; the doubling it guards against was seen by
  timing, in the MAX shape only.
- Branch deleted, merged: `feature/type-once`,
  9eb0d61dfdf2a8b3056c906f2850824fdc6673e8 (forge and local; it was never on
  GitHub).

## 2026-12-10: sessions that speak latin1, ascii and utf8mb3

Gate: release on node-c, 485 tests, 2454 of 2454 differential statements.
Hosted CI of `develop` at f4ddd97, which has it and the clang fix after it
(run 48679184382): all nine jobs passed.

- SET NAMES, the character set variables, the handshake (ids 8, 11 and 33)
  and introducers take latin1, ascii and utf8mb3; a reply goes out in
  character_set_results, or each column in its own set when that is NULL.
- A literal is converted once, as it is parsed, by a function the session
  gives the parser; one method, `Session::parse`, reads a statement's bytes.
- A byte past 7F from an ascii client is held as a stand-in (`exec/utf8.h`)
  and given back as it was sent.
- A constant holding what is no character of its own set is refused beside
  another set's string: 1267, 1270, 3854, or 3988 for a parameter.
- HEX, the only function that shows which bytes a value has. One recorded
  difference: a computed DOUBLE past a BIGINT's range (MySQL: 1690).
- SHOW WARNINGS' strings are never flagged BINARY.
- Seen failing first, `develop`'s code under the new statements and wire
  tests: 2329 of the 2454 statements, and ServerCommands.ALatin1ClientsBytes,
  AWaitingStatementKeepsItsCharacterSet and ABoundStringInLatin1. The other
  new unit tests need the new code to compile, and were not run over it.
- Two expectations were wrong and were corrected to the reference server's
  answers: a bare (c) sign, byte A9, from a latin1 client is 1064, not 1054;
  and a HEX case in the evaluator's tests, which convert no literals.
  ExecSession.Casts names latin2 as the set not built, where it named latin1.
- Branch deleted, merged: `feature/session-charsets`,
  1783e3835976a61c229ef885363f23cd642023e7 (forge and local; it was never on
  GitHub).
- Hosted CI of the merge, b15c4cf (run 48676665131): eight jobs passed; clang
  refused a constant nothing used any more (`exec/cast.cpp`), which g++ does
  not warn of. Removed. A step's gate now runs `tools/ci.sh clang` beside
  `release`.

## 2026-12-10: columns and databases in latin1 and ascii

Gate: release on node-b, 464 tests, 2296 of 2296 differential statements.

- latin1_swedish_ci, latin1_bin, ascii_general_ci and ascii_bin, for columns,
  tables and databases. Strings stay UTF-8 inside and become a set's bytes
  only where bytes show (`exec/charset.h`): LENGTH, casts to binary, a TEXT's
  limit, what BLOB and VARBINARY store.
- Text a collation's set cannot hold is refused as MySQL does: 1267, 1270 and
  1271 for a mix, 3854 for a string that cannot be converted, 3988 for a
  parameter, 1366 on a store. This closes the known difference of a utf8mb3
  string beside a character past the BMP.
- A result column carries how it holds its collation (`Column::text`), so set
  operations, INSERT ... SELECT and subqueries choose and convert as MySQL
  does.
- Seen failing first, over `develop`'s `kvasir/exec`: 128 of the 2296
  statements and ExecSessionDdl.CharacterSetsNotBuiltAreRefused, which now
  expects CHAR(1) ASCII to be taken; the eight tests of
  `exec_charset_test.cpp` need the new units to compile at all.
- Three tests that named latin1 as a set not built name latin2 now.
- Not built then: a session speaking latin1 or ascii (done since, above).
- Branch deleted, merged: `feature/latin1-ascii`,
  a9f0f01c6362345af889a4b42788164df36318d0 (forge and local; it was never on
  GitHub).
- Hosted CI of the merge, 2788d57 (run 48657220782): all nine jobs passed, fuzz
  last.

## 2026-12-10: utf8mb3_unicode_ci, and databases in utf8mb3

Gate: release on node-a, 456 tests, 2166 of 2166 differential statements.

- utf8mb3_unicode_ci (id 192) is utf8mb4_unicode_ci's collation under
  utf8mb3. COLLATE takes utf8mb3's collations, and CREATE DATABASE takes
  utf8mb3, by the same lookup as a column.
- Seen failing first, the branch's tests over `develop`'s `kvasir/exec`: the
  three new tests, the extended ExecCasing.EachCollationsMapping, and the
  differential at 2141 of 2166.
- Not built: MySQL refuses a utf8mb3 string beside a literal past the BMP
  (1267); in `docs/mysql-compatibility.md`'s known differences.
- Branch deleted, merged on both servers: `feature/utf8mb3-merge`,
  bdd83c08be6e2bf6d77d3b8e91b98fed7c7e5cee (ebe1329 on the forge).
  `feature/utf8mb3-unicode-ci` (b8dd5822bc4ac14217a6ab69af8a3f73c662b1e5),
  merged too, deleted from the forge and locally; it was never on GitHub.

## 2026-12-10: the forge compared with GitHub, merged branches removed

The maintainer's order, relayed: every commit on GitHub is on the forge, and
completely merged branches go from both. Compared: `main`, `develop` and the
tag 0.1.0, the same on both; nothing was missing on the forge.

- Deleted, its tip an ancestor of `develop` on both servers:
  `feature/character-sets`, a8a92d4d405b1ffafa04b4aa9a949cdf4d13b201 (forge
  and local; it was never on GitHub).
- Deleted after a check, at the maintainer's ruling on squash-merged
  branches: `feature/ioc`, d6c9f76b5b0ccea47665213d4b0ec3b62bd18fe0 (local
  only), the same tree as 387fe2d on `develop`.
- Kept: `feature/utf8mb3-unicode-ci` (b8dd582) and `feature/utf8mb3-merge`,
  unmerged and in worktrees;
  `dependabot/github_actions/actions/cache-6` (f8450ce, forge only), the
  unmerged commit of closed pull request 3.
- GitHub's refs/pull/1 and /2 hold commits found nowhere else: one
  dependabot commit each, over eight of 2026-11-15 from before the history
  was rewritten. Not put on the forge.

## 2026-12-10: the flags of grouped columns

- The rule, observed: GROUP BY names the index's leading columns in its
  order, ORDER BY the first of those, all along the index (descending
  parts included) or all against it; a column WHERE fixes and a constant
  count in neither; a secondary key goes on into the primary key. With a
  DISTINCT aggregate, ORDER BY need only name the first of GROUP BY's
  expressions in their order, either way. A temporary table drops every
  column's key flags. It sets GROUP_FLAG only when it does the grouping:
  not when it only sorts groups read off an index, and never with a
  DISTINCT aggregate. SELECT DISTINCT forces one only when the select list
  leaves out a GROUP BY expression.
- Seen failing first (2 of 453 tests, 2114 of 2125 statements), with an
  earlier part of the change; 40 statements added in all. Gate on node-a:
  release **453 tests**, **2140 of 2140** differential statements. No
  sanitizer run.

## 2026-12-10: step 1's two checks against the reference server

- MySQL 8.4.13's raw OK packets, read over TLS from a small script: a
  multiple-row INSERT's info is length-encoded ("&Records: 2  Duplicates: 0
  Warnings: 0", 0x26 its 38 bytes), an UPDATE's too, with and without
  session tracking asked for; an empty info is left out. The encoder's form,
  fixed on 2026-12-07 from the clients' behaviour, is confirmed.
- The client metadata test's two information_schema queries, prepared on
  MySQL, answer what the test expects. No code changed, so no gate.
- Found by it: status flags Kvasir does not send (ACTIVE.md).

## 2026-12-10: utf8mb4_unicode_ci, and LOCATE's window

- utf8mb4_unicode_ci (id 224) over Unicode's UCA 4.0.0 table
  (`ducet::uca4`): several weights or none a character, PAD SPACE, the
  manual's implicit weights, FFFD past the BMP. Checked against MySQL
  8.4.13's WEIGHT_STRING for 63,488 BMP characters: all as built but U+FDFA,
  whose 18 weights MySQL does not use; now the same. No contraction applies.
- LIKE under it tells characters past the BMP apart, though `=` does not.
- Index keys are the collation's own (`Collation::key_image`): they compare
  as the strings do at any number of weights a character. Padding by
  characters let 'ss' and a sharp s both into a UNIQUE key. General_ci and
  utf8mb4_bin keys changed form too; nothing is kept on disk yet.
- LOCATE, INSTR and POSITION, wrong before under every collation: the window
  is the needle's length in bytes from each character's start, and matches
  when the weights are equal, unpadded. A character cut off at its end is
  overlooked under the 0900 and unicode_ci collations; under general_ci the
  window then matches nothing.
- Each was seen failing first. Gate on node-c: release **452 tests**, **2100
  of 2100** differential statements (46 new). No sanitizer run.
- Left for later, found here: a grouped query's flags where ORDER BY cannot
  use the index (ACTIVE.md).

## 2026-12-10: the project map, LLMS.yaml

- `LLMS.yaml` in the root, valid against the LLMS.yaml project's schema v1,
  every path and cross-reference in it resolving; linked from the README,
  whose out-of-date statements about SQL were corrected against the code.
- `docs/mysql-compatibility.md`: the SQL and protocol covered, what is not,
  and the known differences, which lived in the plan. LLMS.yaml points to it.
- Read by the coordinator and cleared for the next tag. Documents only: no
  build or test was run for it.

## 2026-12-10: inversion of control (step 2 done)

- `main` in `tools/kvasir_node.cpp` is the composition root: it makes the
  clocks and the entropy source, hands them to `server::Node` by reference,
  and starts and joins the threads; `Node::run()` serves on the calling
  thread. Back-off, statistics and the session's wall clock are required.
  A connection takes the node's shared parts as `NodeServices`.
- New port `server::Entropy` with the adapter `SystemEntropy`, until
  Dannan 0.15.0's own replaces it.
- The lock wait is Dannan's `TimeWait` on the injected clock, and each wait
  has a number, so a timeout posted for an ended wait cannot end the next
  one (its test was seen failing with the number taken out).
- `ioc_check_test.cpp` enforces the rule; it was seen failing on develop's
  sources at 6bb9e54, at the breaches the audit listed, and passes here.
- Gate on node-c (libmariadb-dev installed there, board note): release,
  ASan with UBSan, and TSan each **449 tests** (442 before, seven new),
  **2054 of 2054** differential statements, no sanitizer report.

## 2026-12-07: the tests' client is Debian's MariaDB client (step 1 done)

- The client tests (`server_mysql_client_test.cpp`, ten, by the same names)
  drive a node through MariaDB Connector/C, libmariadb-dev 3.4.10 on
  Debian 13, found by pkg-config (`libmariadb`); the JDBC-API metadata test
  now queries information_schema.TABLES and COLUMNS as a connector does.
  `cmake/mysql_client.cmake`, the Oracle download, `KVASIR_MYSQL_CLIENT_*`
  and hosted CI's client cache are gone; the tests now run in the Debian
  package's build too (libmariadb-dev and pkgconf in Build-Depends,
  `<!nocheck>`). README, CONTRIBUTING and docs/packaging.md follow.
- Found by it: an OK packet's info text ("Records: 2  Duplicates: 0
  Warnings: 0", "Rows matched: ...") was sent to the packet's end, as the
  manual's string<EOF> reads; MySQL's server sends it length-encoded
  whatever the capabilities, and both client libraries read it so, so
  MariaDB's refused the packet ("Received malformed packet") after every
  multiple-row INSERT, UPDATE or DELETE. Fixed in the encoder; the protocol
  test corrected to the server's form (renamed
  `OkCarriesItsCountsAndItsInfoLengthEncoded`), and the client test reads
  `mysql_info()`. Still to confirm with a byte capture on the reference
  server, and the metadata test's answers by a probe, when Docker is up.
- Gate on node-a (libmariadb-dev installed there, board note): release
  **442 tests, 2054 of 2054** differential statements.

## 2026-12-07: Dannan linked from its deb (step 1, the Dannan half)

- Dannan is found with `find_package(dannan ${KVASIR_DANNAN_VERSION}
  CONFIG)` against libdannan-dev 0.14.1 from the tomcully.com apt
  repository; FetchContent, `KVASIR_DANNAN_TAG` and `KVASIR_SYSTEM_DANNAN`
  are gone. Boost is Dannan's exact 1.92.0, which its config brings
  (`/opt/dannan/boost-1.92.0`); Kvasir finds no Boost of its own. Kvasir's
  library is static everywhere and the install rule is always defined.
- `tools/ci.sh`: asan, tsan and fuzz build Dannan from its tag with
  `DANNAN_SANITIZE` into a prefix under build-ci/ and check that the test
  binary loads it; TSan's suppressions come from that install. The deb
  step adds the apt repository instead of cloning Dannan. Hosted CI and
  CodeQL install libdannan-dev from the repository; debian/control bounds
  libdannan-dev to 0.14.x. README, CONTRIBUTING and docs/packaging.md
  follow.
- The 0.12.2 to 0.14.1 changes needed no code. Gate on node-a: release
  **442 tests, 2054 of 2054** differential statements, as before; the fuzz
  step, with Dannan 0.14.1 cloned from GitHub and built with ASan into its
  prefix, ran its four targets 60 s each with no findings, the binaries
  loading that prefix's libdannan.
- The forge remote is set up (Ilmarinen, the maintainer's approval).

## 2026-12-07: handoff, back after the stack's pause

- Nothing built since 316ccb3 (2026-11-24); develop is clean, its hosted
  CI run green. Kvasir answered Dagda's four AcceptorStore questions
  (Dagda's `TODO/2026-12-01-acceptor-store.md`), asked Dannan what its
  0.13.0 lenient decoding touches, and sent the coordinating session its
  need and owe lists and four read-only audits (crypto, IoC, linking,
  the forge remote). The findings and the relayed standing orders are in
  ACTIVE.md, "Decisions" and "Audit findings".

## 2026-11-22 (evening) to 2026-11-24: the SQL surface while the store waits

Each step on its own branch, observed on MySQL 8.4.13 first, its tests
watched failing first (T4b's were not, recorded), squash-merged with the
gate line below. Gate counts are release, ASan and TSan alike, on a build
node: tests and differential statements.

- ORDER BY under DISTINCT naming a column the list lacks (409, 993).
- INSERT IGNORE (410, 1033); REPLACE (411, 1052); ON DUPLICATE KEY UPDATE
  (412, 1076); shared and range locks, locking reads (FOR UPDATE, FOR
  SHARE, NOWAIT, SKIP LOCKED, OF) and INSERT ... SELECT (418, 1115).
- FLOAT shown with six significant digits (419, 1139); grouped columns
  typed as MySQL types them off an index (419, 1151); old row versions
  folded as snapshots let go (420, 1151); SERIALIZABLE (420, 1165).
- Joins, on the fixed plan: the parser (421, 1165), inner (422, 1188),
  outer, USING and NATURAL (423, 1207), grouping (424, 1218), locking reads
  and SERIALIZABLE (425, 1224), multiple-table UPDATE and DELETE (427,
  1250), coverage (427, 1268).
- Temporal types: CAST and CONVERT (429, 1289); temporal literals (433,
  1321); NOW() and its kin from Dannan's wall clock (434, 1326); the five
  column types (434, 1355); DEFAULT and ON UPDATE CURRENT_TIMESTAMP (435,
  1372); TIMESTAMP in UTC shown in the session's zone (435, 1390); the part
  functions (435, 1398); INTERVAL, TIMESTAMPDIFF, EXTRACT (437, 1419);
  DATE_FORMAT and the week functions (437, 1432); STR_TO_DATE (437, 1441);
  ADDTIME, TIMEDIFF, UNIX_TIMESTAMP, FROM_UNIXTIME (437, 1454); the binary
  protocol's temporal values (439, 1454).
- Dannan 0.12.0 then 0.12.1 pinned, NOW(6) in microseconds, accounts'
  credentials as Dannan's PHC stored passwords (437 to 440).
- Set operations UNION, INTERSECT, EXCEPT (440, 1912); derived tables (441,
  1974); subqueries, scalar, IN, EXISTS, ANY and ALL, correlated (442,
  2005); derived tables in joins (442, 2018); row comparisons and row
  subqueries (442, 2039); derived tables in multiple-table UPDATE and
  DELETE (442, 2054). Coverage 99.0% of lines; hosted CI green.
- Notes: `TODO/2026-11-23-temporal-notes.md`,
  `TODO/2026-11-24-set-operations-notes.md`,
  `TODO/2026-11-24-subquery-notes.md`.

## 2026-11-22 (evening): STRCMP checked, LIMIT placeholders as MySQL reads them

- With the reference server back (its container had stopped with Docker):
  STRCMP's result column is a LONGLONG of two, as built; its statements
  and Connector/C++'s getTables expression are in the gate.
- A bound LIMIT or OFFSET, observed through mysql-connector-python's
  binary protocol (`build/connectors/py_limit*.py`, answers beside them):
  a negative integer 1690 (22003, "... in 'mysqld_stmt_execute'"), a
  DOUBLE or DECIMAL 1210 ("Incorrect arguments to mysqld_stmt_execute"),
  NULL 0, a string as strtoull reads it, no warnings. The node now does the
  same; the session and Connector/C++ tests watched failing first.
  (Connector/J reports 1690's SQLSTATE as 22001, its own relabelling.)
- Found: information_schema.TABLES lists none of its own views (a gate
  statement first written against it; listed under Known differences).
- TSan's step now loads Dannan's suppressions from the fetched source: a
  run halted on Asio's executor count (a release decrement and an acquire
  fence, which g++'s TSan does not model), the blind spot Dannan already
  names. Kvasir keeps no suppressions of its own.
- Gate (node-c): release, ASan and TSan each **403 tests, 975 of 975**
  statements, TSan with no reports.
- The transport's coverage (a coverage run first: 99.3%, 61 lines left,
  17 in the transport): an empty command packet (1047, as MySQL through
  PyMySQL), a statement past 16 MiB through Connector/C++, a peer that
  hangs up. The large statement found that the node named its column with
  the whole 17 MiB expression and the client dropped the connection;
  generated names are now cut to 255 bytes as MySQL cuts them. Recorded:
  MySQL also cuts an alias past 256 bytes, with warning 1466.
- Gate (node-c): release, ASan and TSan each **407 tests, 976 of 976**
  statements, TSan with no reports.
- Names as MySQL keeps them (observed, then MySQL's Name_string::copy read
  as a guide): leading blanks and control characters go from every name;
  an alias keeps 256 bytes, a generated name 255, a character whole; an
  alias changed warns 1466 (its text as written) or 1474 when nothing is
  left, ahead of the SELECT's own warnings.
- Gate (node-c): release, ASan and TSan each **408 tests, 980 of 980**
  statements, TSan with no reports.
- DISTINCT with an ORDER BY naming a column the list does not hold: 3065,
  as MySQL (the known difference closed).
- Gate (node-c): release, ASan and TSan each **409 tests, 993 of 993**
  statements, TSan with no reports.
- The maintainer's rulings (2026-11-22, through the question tool): three
  replicas by default; the SQL writes next while the store and the cluster
  wait.
- INSERT IGNORE, the first of the SQL writes: duplicates skipped (1062,
  the AUTO_INCREMENT value handed on), NOT NULL columns given their
  implicit default (1048, 1364), values stored as MySQL stores them without
  strict mode with the warnings strict mode would raise (store.h's lenient
  value), the OK's affected rows and info as PyMySQL saw them. Found: FLOAT
  display (six significant digits in MySQL), recorded.
- Gate (node-c): release, ASan and TSan each **410 tests, 1033 of 1033**
  statements, TSan with no reports.
- REPLACE: each row a new row would duplicate, by any unique key, deleted
  (a current read) and the row inserted; affected rows, Duplicates and the
  insert id as PyMySQL saw them; REPLACE IGNORE and REPLACE ... ON
  DUPLICATE KEY UPDATE are syntax errors as in MySQL. With it, the OK's
  insert id carries an explicit AUTO_INCREMENT value when none was
  generated, for INSERT too.
- Gate (node-c): release, ASan and TSan each **411 tests, 1052 of 1052**
  statements, TSan with no reports.
- INSERT ... ON DUPLICATE KEY UPDATE: the row a key holds updated through
  an upsert column source (the held row by the table's names, the new row
  by VALUES(column), warning 1287, or the row alias and its column names);
  1, 2 or 0 affected, Duplicates, the OK's id and the AUTO_INCREMENT hand-on
  as PyMySQL saw them; 1062 for an update that collides, IGNORE's warnings.
- Gate (node-c): release, ASan and TSan each **412 tests, 1076 of 1076**
  statements, TSan with no reports. CI green on 9661d49; coverage 99.2% of
  lines (8,692 of 8,766), functions 98.8%.
- The maintainer's ruling (2026-11-22): shared locks and locking reads
  before INSERT ... SELECT; the design is in the plan (item 1a).
- Locking reads and INSERT ... SELECT (the maintainer's rulings: shared
  locks first, rows that pass WHERE, range locks first):
  - the store: shared and exclusive row locks (an upgrade for a holder
    alone), range locks that keep others' inserts and moved keys out, a
    range refused over another's uncommitted write; undone with a statement;
  - SELECT ... FOR UPDATE / FOR SHARE / LOCK IN SHARE MODE with OF, NOWAIT
    (3572) and SKIP LOCKED, reading the current rows, locking the rows WHERE
    keeps and the key range WHERE bounds on a single-column integer primary
    key (the whole table's otherwise; none under READ COMMITTED), 3568 and
    3569 as MySQL; grouped reads too;
  - INSERT ... SELECT and REPLACE ... SELECT: the source read whole first,
    inside the statement, as FOR SHARE (a consistent read under READ
    COMMITTED); AUTO_INCREMENT reserved 1, 2, 4 at a time; the info line
    always; the OK's id only a generated value; a copied column too long
    1265, an expression 1406 (all observed through two PyMySQL sessions and
    the gate).
- Gate (node-c): release, ASan and TSan each **418 tests, 1115 of 1115**
  statements, TSan with no reports.
- Coverage after the SQL writes fell to 98.9% (CI on 2bf918f); tests for
  what they left (an upsert's DEFAULT and IGNOREd collision, a leading
  number's exponent, a number too long to read, an upsert waiting on a held
  row, a failed source, the key range's other forms) bring it to **99.2%**
  of lines (8,981 of 9,055); the node already answered each as MySQL does.
  Release: 419 tests, 1128 of 1128 statements.
- FLOAT shown as MySQL shows it (a known difference closed): six
  significant digits for a column and a FLOAT result, a FLOAT(M,D)
  result's D decimals, the value kept and computed at full precision.
  Found with it and recorded: GROUP BY a primary key reports expression
  columns NUM (MySQL BINARY NUM); CONCAT of a FLOAT.
- Gate (node-c): release, ASan and TSan each **419 tests, 1139 of 1139**
  statements, TSan with no reports. CI green on 561c44d, coverage 99.2%.
- Grouped columns typed as MySQL types them when it groups off an index
  (the leading columns of any index): the list's expressions keep their own
  types; a temporary table otherwise, and always under SELECT DISTINCT.
- Gate (node-c): release, ASan and TSan each **419 tests, 1151 of 1151**
  statements, TSan with no reports.
- Old row versions folded away (the plan's "waiting on nothing" item): live
  snapshots registered with the store; a row keeps its newest version and
  each live snapshot's; a deleted row goes once no snapshot sees it; rows a
  snapshot held fold when it ends. The gate caught a version moved onto
  itself (emptied) before it merged.
- Gate (node-c): release, ASan and TSan each **420 tests, 1151 of 1151**
  statements, TSan with no reports. CI green on 74fa6c5.
- SERIALIZABLE served: REPEATABLE READ with every plain SELECT in a
  transaction (BEGIN, or autocommit off) read FOR SHARE, its rows and key
  range locked; a SELECT that is its own transaction stays a consistent
  read. The 1235 refusal is gone. Red first: the new gate statements were
  refused (1161 of 1165).
- Gate (node-c): release, ASan and TSan each **420 tests, 1165 of 1165**
  statements, TSan with no reports.

## 2026-11-22: A real MySQL client library drives a node in the tests (step 1, most of it)

- Measured first on a build node, one claim per step: libmysqlclient
  8.4.13 client-only builds in 334 s at -j1 (230 edges; needs pkg-config
  and libtirpc-dev, no bison); Connector/C++ 26.10.0 WITH_JDBC in 824 s
  with its X DevAPI, far less without it. Found: 26.10.0's merged static
  library (`libmysqlcppconn-static.a`) holds only libmysqlclient's objects,
  none of the driver's; the driver's own `libjdbc.a` links.
- `cmake/mysql_client.cmake`: both fetched by URL and SHA-256, the client
  and the classic API only, built once into `KVASIR_MYSQL_CLIENT_ROOT` (658 s
  at -j1 on a Pi, download included) and found there by every later
  configure; `KVASIR_MYSQL_CLIENT_TESTS` (off in the Debian build); hosted
  CI caches the libraries per pin and architecture; the tidy step builds
  them before reading the compile commands.
- `kvasir::server::Node`: kvasir-node's assembly moved into the library,
  so a test serves a node on a loopback port.
- `server_mysql_client_test.cpp`, 7 tests through Connector/C++: sign-in
  over TLS by the full path and then the fast path, a wrong password (1045,
  28000), text statements and their column metadata, prepared statements
  in the binary protocol, DatabaseMetaData's getTables and getColumns, a
  rollback, an unknown table (1146, 42S02).
- Found: getTables compares with STRCMP, which the node refused. STRCMP
  added from the manual's examples, watched failing first. Its result
  column is not yet checked against the reference server, which was not
  running (Docker on the Mac was down), nor is the negative `LIMIT ?`
  through COM_STMT_EXECUTE.
- Found while writing the tests, not a difference: Connector/C++ writes any
  binary DOUBLE as "%f" would (3.500000) in getString, whatever the server
  sent.
- libtirpc-dev installed on node-b and node-c (board notes posted).
- Gate (node-c, 2026-11-22): release, clang, ASan and TSan each **401
  tests, 966 of 966** statements, TSan with no reports; tidy clean.
- Hosted CI red twice after the push, fixed the same hour: its trixie image
  lacked ncurses' headers, which MySQL's configure checks for even for the
  client (6335ab5); and under CXX=clang++ MySQL tested its flags with
  clang++ and gave them to gcc, so the libraries are now built with the
  system's cc and c++ whatever the tree uses (8a53e58, proved from scratch
  under clang++ on node-b first). CI green on 8a53e58; coverage **99.3% of
  lines** (8,350 of 8,412), functions 99.0%.
- Branches: the merged `feature/coverage` deleted locally and on GitHub
  (its work was on develop under the history scrub's hashes).

## 2026-11-20 to 22: Dannan 0.10.0, the node's settings, and the stack's housekeeping

- Dannan 0.10.0 (fa35ad8), read in full before the repin: its ack-level
  names, `encoding::utf8_length` in place of three UTF-8 scanners of
  Kvasir's own, `encoding::hex`, `DANNAN_SANITIZE` for the sanitizer steps
  (which check both libraries carry the runtime's symbols), Dannan's
  `install-debs` in the deb step, its tools not built. The fuzz targets
  moved onto Dannan's harness (d4c61e6).
- kvasir-node (07c593a): its lines through Dannan's `SwappableSink` and a
  scoped logger; `log.level` and `log.format` (the stack's names, agreed
  with Dannan's session); every flag and variable named from its key
  (`--listen-host`, `--listen-port`, `--users`; `users` has no variable,
  since a credential holds commas).
- A collation of another character set is refused before a character set
  not yet held (ea246e1), found when a gate statement was pushed untested
  in a version-fix commit (`git commit -a` swept it in) and turned develop
  red; fixed the same day.
- Hosted CI runs less (081e3da): not for TODO, docs or Markdown alone; a
  newer push cancels the older run; CodeQL on main and weekly.
- The ack-levels standard: a store may offer a subset of the levels,
  refusing the rest by name (c92aba1, agreed with Dagda).
- The README says Kvasir is a prototype and drops the apt install (no
  package is published until a durable store and a tested cluster);
  CODE_OF_CONDUCT.md added; GitHub's description and topics set at the
  maintainer's word.
- History rewritten twice at the maintainer's word to remove identifying
  data (names, hosts, the coordinating session's name, once split across a
  line); main, develop and the 0.1.0 tag force-pushed; backups in
  `~/devroot/backups/2026-11-20-kvasir.tar.gz`.
- The real MySQL client library: Connector/C++ 26.10.0 and libmysqlclient
  8.4.13 from Oracle's source, ruled; stopped before the first build.
- The plan rewritten (2026-11-22) as the current plan only; its history is
  here and in the design.

## 2026-11-21: Step 1d: Connector/J's getTables and getColumns against a node

- Connector/J 9.1.0's DatabaseMetaData.getTables and getColumns (four
  calls) against kvasir-node on a build node and against MySQL 8.4.13:
  every field of every row the same (`build/connectors/e2e-jdbc/Meta.java`,
  both outputs beside it).
- Found: getTables with no type filter crashed the node. Its query orders
  by TABLE_TYPE, a CASE's alias and also the view's column; the ungrouped
  ORDER BY's alias loop went on after a match and read the CASE's empty
  path. The gate held only the filtered form, where nothing followed the
  match. Fixed (the first alias, then stop, as the grouped paths do), the
  query put in the gate, watched failing under ASan first.
- Fuzz targets moved onto Dannan's harness the same day (d4c61e6): each
  runs in kvasir_tests too.
- Gate (a build node): release, clang, ASan, TSan each 393 tests and 966
  of 966.

## 2026-11-21: Step 3, parts 2 and 3: decided, and a proposer per range

- Part 2 (62a3690): the commit proved at `decided`. Acceptors answer from
  memory and sync now and then; a crashed one restarts not ready and
  catches up before it votes (Dannan's rule, confirmed with its session).
  A minority's crash loses nothing unexcused; a majority killed together
  stalls the range, never choosing twice. The first test killed a node
  while another was still catching up, so every run stalled; it now kills
  one only while the rest are caught up, as Dannan's runs do.
- Part 3 (3a5cd10): `kvasir/txn/range_proposer.h`, batching the commits a
  node is sent within a window, one change in flight. Every node proposing
  on one range at once: serializable, nothing lost or misapplied, batches
  shared. Its first version used a freed agreement after a node's crash;
  `stop()` now comes before the agreement goes.
- Gate (a build node): release, clang, ASan and TSan each 392 tests and
  965 of 965.

## 2026-11-21: Step 3, part 1: a commit on one range, proved in Dannan's simulator

- Written first: `TODO/2026-11-20-commit-protocol.md`.
- Landed (0516353): `kvasir/txn/range_commit.h`. A range is one name in
  Dannan's agreement; a batch of commits is one change, each commit checked
  against its rows' read versions and applied or refused whole, idempotent
  by commit id (Changed::repeatable).
- Proved: 40 seeds of Dannan's simulator, three nodes, messages dropped,
  duplicated and delayed, nodes killed singly and in pairs: serializable,
  nothing committed lost without a fault to excuse it, nothing refused
  applied; a change without the version check is caught.
- Found on the way: the struct was first named `Transaction`, the store's
  class's name; clang's build crashed on the one definition rule broken.
  Renamed `Commit`. The sanitizer steps' symbol check had read a stale
  library left by an earlier pin; it now reads what the tests load.
- Agreed: commits across ranges are Dannan's (item 26, 0.12.0); Dagda's
  durable AcceptorStore comes after its 0.4.0.
- Gate (a build node): release, clang, ASan, TSan each 390 tests and 965
  of 965; Dannan's and Kvasir's libraries carry the sanitizers' symbols.

## 2026-11-20: Release 0.1.0, one node in memory

- Kvasir's first release, on Dannan 0.9.2: one node, in memory, MySQL
  compatible as the README lists, at `ephemeral` only (the maintainer's
  ruling: a stable release keeps no promise it cannot keep).
- Coverage to 99.1% of lines (8,145 of 8,218), functions 98.0%, in six
  rounds of tests from the manual and the reference server; what they found
  is matched (be176c6). CI's tidy step checks use after move.
- Packaged as `kvasir` for Debian trixie on x86-64 and arm64, lintian clean
  (`docs/packaging.md`); CI fuzzes each target and builds the package.
- The gate (a build node, 2026-11-20): release, clang, ASan with UBSan, TSan
  (Dannan built from source, instrumented: `__asan_` and `__tsan_` imports
  in its library) and coverage each pass 380 tests and 962 of 962
  statements; the four fuzz targets ran 60 seconds each clean; a build
  against an installed Dannan passes the suite. CI green on 4a11b14.
- Next release: Dannan 0.10.0 and its DANNAN_SANITIZE option.

## 2026-11-20: information_schema's SCHEMATA, TABLES and COLUMNS (plan 1c)

- What JDBC's metadata calls read, observed on MySQL 8.4.13 first: each
  view's columns with their types, read directly and through a temporary
  table (ORDER BY, GROUP BY, DISTINCT), and Connector/J's full getTables
  and getColumns queries.
- Landed: `kvasir/exec/information_schema.h`, the three views built from
  the catalog when a statement names them and read with no transaction.
  - MySQL's other 79 views give 1235, an unknown name 1109.
  - Writes give 1044, before any lookup.
  - USE works, with utf8mb3 as the database's character set; SHOW DATABASES
    lists it.
  - TABLES' times are refused when named; its storage figures are NULL.
- Found and matched, each from a probe:
  - a view column is named as the view names it;
  - an expression is typed from the view's own column types, a bare column
    reported as the temporary table's field;
  - over a view with ORDER BY, an expression's integer is LONG below 10
    digits' length, its string has 0 decimals, any BLOB is BLOB;
  - utf8mb3_bin compares (as utf8mb4_bin) and is flagged BINARY;
  - CASE and its kin keep the largest BLOB kind among their operands;
  - UPPER and LOWER of a LONG_BLOB keep its length uncapped;
  - an integer column keeps its own length in a CASE.
- A crash fixed (in code before this feature): a grouped SELECT whose ORDER
  BY named an expression's alias, with another aliased item after it, read
  a path the expression had not. A new statement in the gate crashed the
  old build first.
- My errors: a probe database (`kv_is`) left on the reference server had
  leaked into one recording; dropped and re-recorded.
- Test-first on node-d: the 9 new statements failed (713 of 722)
  before the code.
- Gate: release on node-d **367 passed, 0 failed, 0 warnings**; the
  differential gate **728 of 728**. Before the merge, once each on
  node-c (`tools/ci.sh asan`, `tsan`), which also settles the run
  UPPER and LOWER owed: ASan with UBSan **367 passed**, 728 of 728, no
  report; TSan **367 passed**, 728 of 728, no report. Squashed onto
  develop as ee383be.

## 2026-11-20: HAVING without GROUP BY, in the gate

- JDBC's getTables filters with HAVING and no GROUP BY. Observed on MySQL
  8.4.13 first (13 statements: aliases, a CASE alias with IN and NULLs,
  columns in and not in the select list, WHERE with HAVING, no table, and
  an aggregate beside a bare column). Kvasir already answered every one as
  MySQL does (its grouping step), so no code changed and no sanitizer run
  was due.
- Gate: release on node-d (the build of 450b26f) **367 passed**;
  the differential gate **707 of 707** (13 new statements).

## 2026-11-20: UPPER, LOWER, UCASE and LCASE

- Observed on MySQL 8.4.13 first, for every code point: UPPER() and
  LOWER() dumped under utf8mb4_0900_ai_ci, utf8mb4_general_ci and
  utf8mb4_bin (2,621 code points changed by some collation, recorded as
  `kvasir/test/differential/casing.tsv`), with probes of the rest. The
  0900 collations use Unicode 9.0.0's simple mappings; every other
  collation (utf8mb4_bin and _general_ci, the utf8mb3 ones, and
  utf8mb4_unicode_ci as far as probed) uses Unicode 3.0.0's in the BMP;
  binary strings are unchanged. MySQL maps in place in a buffer of the
  argument's length, so a mapping that lengthens a character (U+023A to
  U+2C65) ends the result early: LOWER('Ⱥ') is '', LOWER('aȺb') 'aⱥ'.
  Results take the argument's type, never NOT NULL; 1582 for another
  argument count.
- Landed: Unicode 9.0.0's UnicodeData.txt in `kvasir/data/unicode/`;
  `tools/kvasir_casing.cpp` compiles both versions' case tables at build
  time; `kvasir/exec/casing.h`; the four functions. My first guess that
  utf8mb4_bin followed Unicode 9.0 was wrong; the dump showed it agrees
  with general_ci on all 2,621 code points.
- Known difference: utf8mb4_unicode_ci's mapping was probed for a few
  characters only.
- Test-first on node-d: the casing tests failed against a stub,
  the function tests and 3 new differential statements against the code
  before the functions, the rest passing.
- Gate: release on node-d **367 passed, 0 failed**; the
  differential gate **694 of 694** (10 new statements).
- Developed on `feature/upper-lower` and squashed onto develop, per the maintainer's
  direction (relayed by the coordinating session, 2026-11-20).

## 2026-11-20: Dannan's SteppedTime in the tests

- Released by the coordinating session as settled by the stack's goals: two
  tests defined their own stepped TimeSource; they now use
  `dannan/test/fixtures/stepped_time.h` (4ed4c06).
- Gate: release on node-d **362 passed, 0 failed**; the
  differential gate **684 of 684**.

## 2026-11-20: Dannan pinned at 0.9.2

- Most of the stack is on Dannan 0.9.2 (the coordinating session's audit,
  item 32). 0.9.1 and 0.9.2 fix how adverts reach peers, which Kvasir does
  not use yet; the ABI is 0.9.0's. Nothing in Kvasir changed.
- Gate: a full release build on node-d with Dannan fetched fresh at
  0.9.2 (3111ec3): **362 passed, 0 failed**; the differential gate **684
  of 684**.

## 2026-11-20: prepared statements, (d) real drivers; two sign-in fixes

- Ran against kvasir-node on node-d over TLS, and against the
  reference server, the same programs (`build/connectors/e2e-go`,
  `e2e-py`, `e2e-jdbc`): Go's go-sql-driver/mysql 1.8.1 (prepared on the
  server: a SELECT over a table, -5, 2.5, "ab", NULL, an unsigned BIGINT,
  a float, bytes, a bool, a 70000-byte string, INSERT, DELETE, a missing
  table, LIMIT ?, a transaction rolled back), mysql-connector-python 26.10
  prepared and plain, PyMySQL 1.2.4, and Connector/J 9.1.0 with and
  without useServerPrepStmts. Every answer from Kvasir is the reference
  server's. The throwaway node, certificate and accounts were removed.
- Found and fixed on the way, each test-first (watched failing on
  node-d):
  - The database a handshake names (CLIENT_CONNECT_WITH_DB, in Go's and
    JDBC's DSNs) was read and dropped: every statement on a table answered
    1046. The session now starts in it, and one that is not there is
    refused with 1049 in place of the OK (observed), the connection
    closed (7de1ae7).
  - Every Connector/J sign-in was refused: Connector/J reads the greeting's
    nonce as ASCII, and Kvasir's used whole bytes. MySQL's are 1 to 127
    and never '$' (observed over 300 greetings); Kvasir's now are
    (9610406).
- Gate: release on node-d **362 passed, 0 failed**; the
  differential gate **684 of 684**.

## 2026-11-20: prepared statements, (c) the command phase

- Landed: COM_STMT_PREPARE (the reply, parameters' and columns'
  definitions, each list ended by EOF unless CLIENT_DEPRECATE_EOF; 1064
  for a syntax error or a second statement; 1390 past 65535 placeholders),
  COM_STMT_EXECUTE (types kept per statement, binary rows, OK for a
  change; a lock wait runs it again with the same values; 1835 for bytes
  that do not fit, 1235 for a cursor), COM_STMT_SEND_LONG_DATA (never
  answered; past max_allowed_packet the execute is refused with 1153),
  COM_STMT_CLOSE (never answered), COM_STMT_RESET (OK; 1243 for an id not
  prepared). Questions leave out COM_STMT_PREPARE, CLOSE and RESET (the
  manual). The query and execute replies share one writer.
- Fixed with a capture: MySQL's server sends no NUM flag in a column
  definition (its client library adds it); Kvasir sent it in every text
  result set. The session's types keep it, as the differential gate
  records them through MySQL's client.
- Test-first on node-d: the 6 new command tests failed with the
  command codes and no behaviour, the 354 others passing. Every expected
  packet is MySQL's captured bytes.
- Gate: release on node-d **360 passed, 0 failed**; the
  differential gate **684 of 684**.

## 2026-11-20: prepared statements, (b) the session

- Landed: the parser numbers placeholders only for a prepared statement's
  text (a text query with `?` is 1064, as MySQL: 2 statements added to
  the gate); a placeholder is typed and read from its bound parameter;
  Session::prepare (MySQL's refusals at prepare, the parameters' types as
  MySQL infers them, a SELECT's result typed and stopped before any row,
  1461 past 16382 per session), bind (each binary type as MySQL reads it,
  dates and times refused with 1235), execute_prepared (as execute(),
  diagnostics included; LIMIT ? read from its parameter, 1210 for one
  that is not a count), close_prepared; COM_RESET_CONNECTION forgets
  them. Every expected type and value is from the captures.
- Found: MySQL's server sends no NUM flag (0x8000) in a column definition;
  its client library adds it. Kvasir's types carry it, and the command
  phase still sends it: to strip at (c), with a capture.
- Known differences: parameters are inferred from an integer column or
  literal beside them, LIMIT, and an INSERT's or UPDATE's column; MySQL
  infers more cases (a DECIMAL or DOUBLE column, functions' arguments).
  The prepared-statement limit is per session; MySQL's is per server.
- Test-first: not held for the session; its four tests were written
  before its code but could not compile without the new API, so their
  first run was with it. The parser's change was written before its
  test. The 2 differential statements failed against HEAD (1235 where
  MySQL says 1064) only by reasoning, not run. SqlParser.Literals printed
  a `?` from a text query; it now does so with placeholders allowed, as
  MySQL refuses it in text.
- Gate: release on node-d **354 passed, 0 failed**; the
  differential gate **684 of 684**.

## 2026-11-20: prepared statements, (a) the protocol's messages

- Captured first: what Go's driver and mysql-connector-python exchange
  with MySQL 8.4.13 for prepared statements, through a logging proxy
  (decoded in `build/connectors/capture/NOTES.md`, not in git).
- Landed: `kvasir/protocol/statements.h`: the COM_STMT_PREPARE reply, the
  COM_STMT_EXECUTE reader (untrusted: bounded by the parameter count and
  the packet, types kept from the last bind, long data in place of a
  value, a date's or time's bytes kept as sent), and binary rows from a
  result's text by column type; `kvasir/fuzz/execute_fuzz.cpp`. Not yet
  wired to a session or the command phase.
- Test-first on node-d: against stubs the first two tests failed
  and the third crashed (an empty vector read), so the stub run's count
  was not seen.
- Gate: release on node-d **349 passed, 0 failed**; the
  differential gate **682 of 682**. The fuzz target compiled under g++
  -fsyntax-only only; its first run waits for a 15 GB Pi with clang.

## 2026-11-20: the handshake's collation

- Found while capturing Go's prepared statements: Kvasir read the
  collation a client asks for in its handshake and ignored it. Observed on
  MySQL 8.4.13 (Go's driver through a capturing proxy, collations 45, 46,
  latin1, binary): the session starts as SET NAMES <its character set>
  COLLATE <it> would leave it, results reported in it. Go asks for
  utf8mb4_general_ci (45) by default, so its clients saw 255 where MySQL
  says 45. Now the session takes it at start and again at
  COM_RESET_CONNECTION; a character set no session speaks (latin1, which
  the `mysql` client sends in a POSIX locale, utf8mb3) leaves the
  server's, a known difference.
- Test-first on node-d: the new session test failed with the
  field and no behaviour.
- Gate: release on node-d **343 passed, 0 failed**; the
  differential gate **682 of 682**.

## 2026-11-19: result metadata in character_set_results

- Observed on MySQL 8.4.13 first (four probe rounds, written out with
  every observed value in ACTIVE.md as of 102492a and a78f54b, and in
  `reported()`'s comment):
  every string column has its own type and is reported converted to the
  results' collation (a BLOB's length times the results' widest
  character, another's characters times it); binary strings never, and
  nothing when character_set_results is NULL, as Connector/J sets it. The
  results' collation is SET NAMES' COLLATE, else character_set_results'
  default; collation_connection alone does not move it.
- Landed: the evaluator's types are each expression's own (system
  variables, session functions and SHOW's columns utf8mb3_general_ci,
  names utf8mb3_bin, table columns their own collation, CONCAT, the string
  and flow functions their aggregated collation, BLOB lengths unmultiplied);
  `reported()` makes what is sent, once, in Session::execute. Found on the
  way and fixed: after SET collation_connection = 'utf8mb4_bin' Kvasir
  reported results in utf8mb4_bin (MySQL: 255, BINARY on a literal); the
  length of CONCAT over a system variable counted utf8mb4 bytes where
  MySQL counts utf8mb3's (CONCAT('a', @@sql_mode): 262152, Kvasir said
  349536).
- The evaluator tests' helpers report under utf8mb4 results, as their
  expected types were observed; no expected value changed.
- Known difference: REPEAT of a utf8mb3 system variable past 16 MB is a
  LONG_BLOB in Kvasir; MySQL reports a MEDIUM_BLOB of 16777215 characters.
- Test-first on node-d: the 27 new differential statements, 11
  failing (671 of 682 with the superset rule in); the rest of the suite
  passing.
- Gate: release on node-d **342 passed, 0 failed**; the
  differential gate **682 of 682** (27 new statements; the 655 before
  recorded unchanged). clang-format clean.

## 2026-11-19: utf8mb4 outranks utf8mb3

- Found while writing the metadata step's tests: CONCAT of a utf8mb4 and a
  utf8mb3 column was refused with 1267. Observed on MySQL 8.4.13: between
  two IMPLICIT strings utf8mb4, the superset, wins, even over utf8mb3_bin
  (v = mb compares without case), in CONCAT, comparisons, LIKE, IFNULL and
  COALESCE. Kvasir now does the same; utf8mb3_bin is named in messages.
- Test-first on node-d: the new session test failed (1267).
- Gate: release on node-d, 342 tests: **341 passed**, and the
  differential test failed only on the metadata step's 11 statements, then
  uncommitted; the 655 committed statements all answered as MySQL does.
  (First recorded here as "341 passed, 0 failed", which was wrong.)

## 2026-11-19: what connectors send as they connect

- Logged on the reference server's general log, each connector run in a
  throwaway container on the Mac (Docker network `kvasir-probe`, account
  `probe`@'%', password in `build/mysql84/probe-user.pw`, scripts in
  `build/connectors/`): Connector/J 9.1.0 (its first query of 19
  variables behind a version comment, `SET character_set_results = NULL`,
  `SET autocommit=1/0`, COMMIT), mysql-connector-python 26.10.0, C and
  pure (`SET NAMES 'utf8mb4' COLLATE 'utf8mb4_0900_ai_ci'`, `set
  autocommit=0` or `SET @@session.autocommit = OFF`, commit), PyMySQL
  1.2.4 (`SET NAMES utf8mb4`, `SET AUTOCOMMIT = 0`), go-sql-driver/mysql
  1.8.1 (nothing of its own; START TRANSACTION, COMMIT).
- Every one of those statements already answered as MySQL does: 21 added
  to the differential gate (Connector/J's less @@performance_schema, an
  allowed difference), no code changed.
- Found by probing after `SET character_set_results = NULL`: MySQL
  reports each string column in character_set_results, converting the
  length; with NULL nothing is converted, so system variables and session
  functions show their own utf8mb3_general_ci (@@sql_mode 33/65535,
  DATABASE() 33/192). Kvasir reports them in the connection's collation.
  Not in the gate yet; the next step (ACTIVE.md).
- Gate: release on node-d **341 passed, 0 failed**; the
  differential gate **655 of 655** (21 new statements; the 634 before
  recorded unchanged).

## 2026-11-19: COM_STATISTICS, and the `mysql` client's `status` works

- Observed on MySQL 8.4.13 first: the reply is one string with no header,
  "Uptime: N  Threads: N  Questions: N  Slow queries: N  Opens: N  Flush
  tables: N  Open tables: N  Queries per second avg: N.NNN", the average
  Questions / Uptime cut (not rounded) to three places (2115 / 540 shown
  as 3.916). Questions counts a sign-in and every command but COM_PING and
  COM_STATISTICS (the manual's "Questions"; measured connection by
  connection: a refused statement counts, a failed sign-in does not).
  Threads is MySQL's Threads_running.
- Landed: `kvasir/server/statistics.h`, `NodeStatistics`, one per node
  (atomics, the injected steady clock), given to each connection's command
  phase; a command runs from its packet until the step that answers it, a
  statement waiting for a lock included. Kvasir has no table cache and no
  slow query log: Slow queries, Opens, Flush tables and Open tables are 0.
- Known difference: MySQL counts its event scheduler among Threads, so an
  idle MySQL says 2 where Kvasir says 1.
- Tried with MySQL 8.4.13's own client (Docker on the Mac) against
  kvasir-node on node-d over TLS: `status` filled every field
  (Db characterset included) and ended with the statistics line;
  `mysqladmin status` the same. The throwaway node, certificate and
  account were removed.
- Test-first on node-d: the 3 new tests failed against stubs, the
  338 others passing.
- Gate: release on node-d **341 passed, 0 failed**; the
  differential gate **634 of 634**. clang-format clean.

## 2026-11-19: character_set_database and collation_database

- The reference server is back, in Docker on the Mac at the maintainer's word
  (`community-server:8.4.13`, x86_64); the 605 statements re-recorded on
  it came back byte-identical. clang-format was installed on
  node-d at the maintainer's word, and a tree rebuilt there: **337 passed**
  before any change.
- The `mysql` client's `status` command, logged on the reference server,
  sends `select DATABASE(), USER() limit 1`, `select
  @@character_set_client, @@character_set_connection,
  @@character_set_server, @@character_set_database limit 1` and
  COM_STATISTICS. The second failed on Kvasir (1193); COM_STATISTICS is
  next.
- Observed on MySQL 8.4.13 first: both variables follow USE, are the
  server's with no database (and after dropping the current one), and
  DEFAULT for either restores the current database's pair; setting a
  character set brings its default collation and a collation its
  character set, each with 1681 "Updating '...' is deprecated. It will be
  made read-only in a future release." NULL is 1231 for every collation
  variable (Kvasir said 1232 for collation_connection; fixed).
- Known differences: a character set or collation Kvasir does not
  convert (latin1, utf8mb3) is refused with 1235 where MySQL takes it
  (with 1287 for utf8mb3), as for the connection's variables; a number
  (a collation id) is refused with 1232.
- Test-first on node-d: the new session test and the differential
  gate (611 of 634) failed against HEAD's code, the 336 others passing.
- Gate: release on node-d **338 passed, 0 failed**; the
  differential gate **634 of 634** (29 new statements; the 605 before
  recorded unchanged). clang-format clean on the changed files.

## 2026-11-19: handoff, after the build cluster was wiped

- 2026-11-18: Miach's work was given the cluster for the evening and
  Kvasir stood down; then all four Pis were wiped to a bare OS at the maintainer's
  word (both relayed by the coordinating session). Kvasir held no claim and
  had nothing running. Lost with it: every `/root/kvasir-work` tree and
  build, the fuzz corpora, and the MySQL 8.4.13 reference server with its
  password. Saved to `build/pi-rescue/` first: `probe.sh`, the probe SQL
  files, the collation checks and the container's image and port.
  Everything else is in git.
- The documents were brought into line for a session starting cold:
  ACTIVE.md (what the Pis now have, the order to start again, the known
  differences in one list, hosted CI without sanitizers), the README's
  status, build and layout, CONTRIBUTING's CI sentence, and the local
  notes.
- No code changed and nothing was built. The last gate stands (2026-11-17,
  node-c): release **337 passed, 0 failed**; the differential gate
  **605 of 605**. No sanitizer run. No claim is held.
- Resume from `TODO/ACTIVE.md`, "Resume here". The reference server must
  come back before SHOW STATUS can be started.

## 2026-11-17: hosted CI without sanitizers

- At the maintainer's word the ASan/UBSan and TSan jobs left `.github/workflows/ci.yml`
  (6eb0322), with the container options they needed. `tools/ci.sh asan`
  and `tsan` remain, for a release or a bug hunt.

## 2026-11-17: ABS, SIGN, FLOOR, CEILING, ROUND, TRUNCATE and MOD

- Observed on MySQL 8.4.13 first. An exact argument gives an exact
  result: ABS keeps an integer's length (as a BIGINT) or a DECIMAL's type
  (1690 naming 'abs(...)' for the least BIGINT); FLOOR and CEILING a BIGINT
  of 21 while 18 digits hold the result, else a DECIMAL; ROUND and
  TRUNCATE of an integer a BIGINT of 21, of a DECIMAL a DECIMAL at the
  constant decimals asked for (ROUND one digit wider when it drops any; the
  argument's own scale when the decimals are not a constant), half away
  from zero, negative decimals rounding to tens. Anything else is a DOUBLE,
  rounded half to even; NULL and a hex literal under ABS a DOUBLE of 17 and
  no decimals (observed). SIGN a BIGINT of 21. MOD(a, b) is parsed as
  a % b (1064 for other counts).
- Test-first on node-c: the 3 new tests failed before any code;
  one type (ROUND(1.234,5)) then corrected to the observed rule.
- Gate: release on node-c **337 passed, 0 failed**; the
  differential gate **605 of 605** (17 new statements; the 588 before
  recorded unchanged).

## 2026-11-17: TRIM, LTRIM, RTRIM, REPLACE, LOCATE, INSTR, POSITION, LPAD, RPAD, REPEAT and REVERSE

- Observed on MySQL 8.4.13 first. The string results hold their first
  argument's collation (no 1267 for mixed ones) and are never NOT NULL.
  TRIM and REPLACE match bytes (case counts); LOCATE, INSTR and POSITION
  compare under the strings' collation ('B' is found in 'abc'), bytes when
  the collations disagree, BIGINT of 11, an empty needle found at its
  position up to one past the end. REPLACE is reported as long as the
  string times one less than the replacement's length (at least once), as
  observed. LPAD and RPAD as long as the constant length asked for; REPEAT
  the string times the count; a negative constant reads as past any limit,
  and a length or count that is not a constant (or is NULL) gives a LONG
  BLOB of max_allowed_packet characters. A result past max_allowed_packet
  is NULL with 1301 "Result of repeat() was larger than ...".
- The parser takes TRIM([{BOTH | LEADING | TRAILING} [remstr] FROM] str)
  (`scope` holds the side) and POSITION(substr IN str), and gives REPLACE
  three arguments and REPEAT two, as MySQL's grammar (1064); LOCATE,
  INSTR, LPAD, LTRIM and the rest refuse other counts with 1582.
- Not yet checked against MySQL: the type of LPAD with a NULL length
  (Kvasir: a LONG BLOB, as for REPEAT with a NULL count).
- Test-first on node-c (node-d off the network): the 3 new tests
  failed against the committed code; node-c's tree first moved to Dannan
  0.9.0 and rebuilt in full.
- Gate: release on node-c **334 passed, 0 failed**; the
  differential gate **588 of 588** (19 new statements; the 569 before
  recorded unchanged).

## 2026-11-17: SUBSTRING, SUBSTR, MID, LEFT and RIGHT

- Observed on MySQL 8.4.13 first. In characters (bytes of a binary
  string); a position from 1, from the end when negative, 0 or past either
  end giving ''; a length of 0 or less ''. Arguments read as integers: a
  DECIMAL rounded half away from zero, a DOUBLE to nearest, a string by its
  leading digits with 1292 "Truncated incorrect INTEGER value". Never NOT
  NULL; as long as the string less what a constant position or length
  takes away (a column's takes nothing), sized as CONCAT's (a short piece
  of a TEXT is a VARCHAR). The parser takes `(str FROM pos [FOR len])` and
  refuses other argument counts with 1064, as MySQL's grammar does, MID
  included.
- Known difference: a constant string position such as '2x' warns once;
  MySQL warns twice (once typing, once evaluating).
- Test-first on node-d: the 3 new tests failed before any code.
- Gate: release on node-d **331 passed, 0 failed**; the differential
  gate **569 of 569** (7 new statements; the 562 before recorded
  unchanged).

## 2026-11-17: CONCAT, CONCAT_WS, LENGTH and CHAR_LENGTH

- Observed on MySQL 8.4.13 first. CONCAT is NULL when any argument is;
  CONCAT_WS skips NULL arguments and is NULL only for a NULL separator;
  both are never NOT NULL, in the arguments' aggregated collation (a
  number's the connection's at NUMERIC, NULL's binary at IGNORABLE; 1267
  for 'concat'), as long as their arguments' text together (a separator
  between each two, NULL or not). Past 65535 bytes the result is a MEDIUM
  or LONG BLOB whose text length is counted in characters once more, at
  most max_allowed_packet's default. LENGTH and OCTET_LENGTH count bytes,
  CHAR_LENGTH and CHARACTER_LENGTH characters (a binary string's bytes),
  BIGINT of 10. 1582 for a wrong argument count. In the new
  `kvasir/exec/functions.cpp`; the coercibility levels moved to
  expression.h.
- Test-first on node-d: the 2 new tests failed before any code.
- Gate: release on node-d **328 passed, 0 failed**; the differential
  gate **562 of 562** (15 new statements; the 547 before recorded
  unchanged).

## 2026-11-17: IFNULL, COALESCE, NULLIF, IF and CASE

- Observed on MySQL 8.4.13 first (four probe rounds, then the recording).
  The result type aggregates the operands', NULL aside: any string makes a
  string in the operands' aggregated collation (1267/1270 naming 'ifnull',
  'coalesce', 'if', 'case' or 'nullif'), as long as the longest operand's
  text (a DOUBLE's is 22), a CHAR only when every string is, a BLOB when
  any is; else any DOUBLE a DOUBLE; else any DECIMAL one wide enough for
  each; else the widest integer type, one wider where an unsigned type at
  least as wide meets a signed one, DECIMAL past BIGINT UNSIGNED. A column
  counts as an expression over it (`column_as_expression`, moved from
  aggregate.cpp for MIN and MAX). NULLIF reports its first argument, never
  NOT NULL. IFNULL and COALESCE show a DECIMAL at the result's scale, IF
  and CASE at the chosen value's own. Only what is needed is evaluated.
  CASE compares its operand with each WHEN under the strings' aggregated
  collation, or as numbers when any is not a string.
- IF takes exactly three arguments and COALESCE at least one, in the
  parser (1064, as MySQL's grammar); IFNULL and NULLIF two (1582).
- Found on the way, fixed with their observed tests: `_binary'ab'` was
  typed as a utf8mb4 string of 8 (MySQL: binary, 2), and a binary string
  other than a hex or bit literal was read as a big-endian integer in a
  numeric context (MySQL reads its text: `_binary'12'+1` is 13).
- Test-first on node-d: the 2 new tests failed before any code, the
  parser's one written with the code.
- Gate: release on node-d **326 passed, 0 failed**; the differential
  gate **547 of 547** (28 new statements; the 519 before recorded
  unchanged). No sanitizer run (not a release).

## 2026-11-17: aggregates, GROUP BY, HAVING and DISTINCT

- Observed on MySQL 8.4.13 first (three probe rounds, then the recording).
  COUNT, SUM, AVG, MIN, MAX (with DISTINCT), BIT_AND, BIT_OR, BIT_XOR,
  STD, STDDEV, STDDEV_POP, STDDEV_SAMP, VARIANCE, VAR_POP and VAR_SAMP,
  with MySQL's result types (SUM of an exact value 22 more digits, AVG
  div_precision_increment more digits and decimals, a string summed as a
  DOUBLE with 1292 per value; variance by Welford's recurrence, as MySQL).
- GROUP BY by column, expression, alias or position; groups in the order
  first met; HAVING over aliases, grouped columns and aggregates; one group
  for aggregates without GROUP BY (even of no rows). ONLY_FULL_GROUP_BY:
  1055 and 1140, a column fixed by a grouped key or by WHERE's
  `column = constant` allowed; without it, a group's first row. 1111 for an
  aggregate in WHERE or nested, 1056 for one in GROUP BY, 1054 in 'group
  statement' and 'having clause'.
- What a grouped result reports follows MySQL's temporary table: bare
  columns, bare COUNT/SUM/MIN/MAX and expressions over columns as the
  table's fields (no BINARY on numbers, 0 decimals on strings, MIN/MAX of a
  column as the column less NOT NULL and keys, GROUP_FLAG on a nullable
  grouped column); constants, AVG and expressions over aggregates as
  themselves; none of that when WHERE fixes the group or an aggregate is
  DISTINCT. A column beside aggregates without GROUP BY is nullable.
- SELECT DISTINCT was parsed and never applied: rows came back
  duplicated. Now each row once, reported through the temporary table
  unless the list holds a whole key (observed).
- Test-first: run on node-d with the AST fields and no code behind them;
  the 5 new tests failed, the 318 before passed. The DISTINCT metadata was
  found by the recording, after the code was written: its unit test and
  the differential statements came from MySQL's answers, not watched
  failing on their own.
- Gate: release on node-d **323 passed, 0 failed**; the differential
  gate **519 of 519** (86 new statements; the 433 before recorded
  unchanged).
- Correction: an ASan/UBSan run was started as part of this gate and
  stopped at the maintainer's word. Sanitizers run only before a release or to hunt a
  bug that cannot be pinned otherwise; the ASan counts recorded as gates for
  lock waits and UPDATE/DELETE were outside that rule.

## 2026-11-17: Dannan pinned at 0.9.0

- Dannan 0.9.0 tagged (main 59b7abc); the pin moved from 0.8.5. One
  break, in a test only: `server_pool_checker_test.cpp` built a
  `WorkerPoolConfig` by aggregate without its new `schedule` member,
  refused under -Werror=missing-field-initializers; given `{}` (threads,
  as before). Nothing in Kvasir's own sources changed.
- Gate: release on node-a **318 passed, 0 failed** (the
  differential gate within it, 433 of 433), the same count as before.

## 2026-11-16: UPDATE and DELETE

- Observed on MySQL 8.4.13 first: UPDATE counts changed rows, sends
  "Rows matched: M  Changed: C  Warnings: W", sets columns in the order
  written (each seeing those before), takes ORDER BY, LIMIT and an alias,
  and a raised AUTO_INCREMENT value carries the counter past it; DELETE
  removes row by row (ROW_COUNT() the count); their refusals are INSERT's
  (1048, 1062, 1364, 1366, 1406, 1054 in 'field list' or 'where clause').
- The store keeps deletions as versions, moves unique values with their
  rows (released at commit, judged with the transaction's own changes),
  and undoes a failed statement exactly (an undo log per statement).
  UPDATE and DELETE read the latest committed rows and the transaction's
  own (InnoDB's current read), so a concurrent committed change is built
  on, not lost; a row another transaction holds is waited for.
- Found while making it: DEFAULT before WHERE in UPDATE was read as a
  syntax error; DEFAULT is now the keyword unless "(" follows.
- Test-first: run on node-a against a stub store and HEAD's parser; the
  new tests failed (with the older row tests, the store being empty).
- Gate: release on node-a **318 passed, 0 failed**; ASan and
  UBSan on node-a **318 passed**; the differential gate **433 of 433** (51 new statements, recorded on
  node-b; the 382 before unchanged).

## 2026-11-16: lock waits

- A writer that meets another transaction's lock now waits, as InnoDB's
  do and the design says: the store registers the wait (who waits for
  whom), refuses one that closes a cycle (1213, 40001, the victim's whole
  transaction rolled back), and wakes waiters when the holder commits,
  rolls back or undoes a statement. The statement is undone and run again
  from the start once woken; nothing of it shows meanwhile. The command
  phase keeps it (`CommandStep::waiting`, `wait`, `resume`, `give_up`);
  the connection reads nothing while it waits and answers 1205 at
  innodb_lock_wait_timeout, the transaction kept.
- Found with MySQL's own client (kvasir-node on node-a, clients from
  node-b's container): a waiting connection was dropped at once, nothing
  holding it while no read was pending. A connection test now drops its
  own reference and waits (watched failing); the wait's timer holds the
  connection. After the fix, with the real client: a second writer
  waited about 3 s for a commit and got 1062; with
  innodb_lock_wait_timeout = 1 it got 1205 after about 1.3 s; after a
  rollback its insert went in. The throwaway node, certificate and
  account were removed.
- Test-first: the store's and command phase's tests were run against a
  store whose waits did nothing (every wait a deadlock, nobody woken) and
  failed, the 309 before them passing.
- Gate: release on node-a **312 passed, 0 failed**; ASan and
  UBSan (tools/ci.sh asan) on node-a **311 passed** before the
  connection test was added; the differential gate **382 of 382**. Note:
  that ASan run used all four of node-a's cores against a claim of two
  (ci.sh reads KVASIR_CI_JOBS, not JOBS).

## 2026-11-16: rows and transactions on one node

- Observed on MySQL 8.4.13 first (two probe runs): INSERT's refusals
  (1048, 1062 with MySQL's 'table.key' name, 1110, 1136 with the row,
  1264, 1265 as an error (01000), 1364, 1366 worded by type, 1406), its
  notes, the OK packet's "Records: N  Duplicates: 0  Warnings: W", how
  each type stores and is sent (ZEROFILL padded, FLOAT computing as the
  float it holds, CHAR without trailing spaces, BINARY padded with
  zeros), AUTO_INCREMENT (a statement reserves a value per row at its
  first need; a failed statement's are lost), key collisions under the
  key's collation, order without a primary key, NULLs in ORDER BY.
- Landed: `kvasir/txn/store.h`, a node's rows as committed versions, each
  transaction's writes buffered and locked by key and unique value,
  snapshots at the first read (REPEATABLE READ) or each statement (READ
  COMMITTED), a commit made visible at once, a failed statement undone
  alone, duplicates judged against the latest commit; `exec/rows.h`,
  stored values back as values and keys as bytes that sort and collide as
  MySQL's (PAD SPACE keys padded to the key's length); INSERT (VALUES,
  VALUE, SET, DEFAULT, column lists, multi-row) and SELECT over a
  table's rows (WHERE, ORDER BY by expression, alias or position, LIMIT,
  OFFSET); sessions hold transactions (BEGIN, COMMIT, ROLLBACK,
  autocommit = 0, DDL committing first, a session's end rolling back);
  LAST_INSERT_ID(). Interim, in the plan: a locked row answers 1205 at
  once instead of waiting; SERIALIZABLE is refused (1235); INSERT
  IGNORE, REPLACE, ON DUPLICATE KEY UPDATE, INSERT ... SELECT and columns
  in VALUES are refused (1235).
- Found by the gate: INSERT into a missing database is 1049, not 1146;
  arithmetic on an integer column counts the type's digits, not its
  display width. Both fixed, with unit tests.
- Test-first: the 11 new tests were run on node-d against an empty store
  and HEAD's parser and all failed, the 298 before them passing; then the
  code, which passed them at its first build.
- Gate: release on node-d (-j1) **309 passed, 0 failed**, the
  differential gate **382 of 382** (78 new statements, recorded on node-b;
  the 304 before unchanged). Hosted CI's sanitizers run on the push.

## 2026-11-16: tables in the catalog

- Observed on MySQL 8.4.13 first (six probe runs on node-b): column types,
  lengths, decimals and flags (PRI_KEY, UNIQUE_KEY, MULTIPLE_KEY, PART_KEY,
  NO_DEFAULT_VALUE; a UNIQUE key of NOT NULL columns promoted to primary),
  key naming (a, a_2, ... in the order written, a column's own keys among
  the table's), DEFAULT checks and notes, the 3,072-byte key and
  65,535-byte row limits (pack lengths, a byte per eight nullable columns),
  the engine (1286, or 1286 and 1266 without NO_ENGINE_SUBSTITUTION), the
  1681 deprecation warnings, and DROP TABLE all-or-none.
- Landed: `catalog/table.h` (column types, pack and key lengths, the
  primary key); the catalog holds tables (create, drop all or none, names in
  byte order, an id per table; DROP DATABASE takes its tables and counts
  them); the parser reads CREATE TABLE (MySQL's integer, decimal, float and
  string types and their aliases, column attributes, PRIMARY/UNIQUE/INDEX
  keys, table options), DROP TABLE(S), SHOW [FULL] TABLES, and marks valid
  MySQL not yet carried out (temporal, BIT, ENUM, SET, JSON and spatial
  types, CHECK, FOREIGN KEY, generated columns, DEFAULT (expression),
  LIKE, ... SELECT, TEMPORARY, partitioning, other table options) for a
  1235; `exec/ddl.h` makes MySQL's checks (1050, 1059, 1060, 1061, 1063,
  1067, 1068, 1070, 1071, 1072, 1074, 1075, 1089, 1101, 1103, 1115, 1118,
  1166, 1170, 1171, 1253, 1273, 1280, 1286, 1425, 1426, 1427, 1439) and
  reports a column's result type; `exec/store.h` stores a value as a column
  does under strict mode (DEFAULT now, INSERT next); SELECT over one table
  gives its columns' definitions (schema, table, alias, original names) and
  types expressions over them, with no rows yet. utf8mb3 columns are held
  (utf8mb3_general_ci, utf8mb3_bin) though no session speaks utf8mb3.
- Found by the gate: arithmetic on an INT column was typed DOUBLE (the
  evaluator knew only BIGINT as an integer type), fixed.
- Test-first: the 19 new tests were run against empty stubs on node-b and
  all failed, the 279 before them passing; then the code.
- Gate: release on node-d (-j1; -j2 ran out of memory) **298
  passed, 0 failed**, the differential gate **304 of 304** (117 new
  statements, recorded on node-b; the first 187 unchanged). Sanitizers: the
  Pis were all held; hosted CI's run on the push.

## 2026-11-16: the sign-in back-off, on Dannan 0.8.5

- Dannan 0.8.5 (de631cc) carries Lugh's Backoff as
  `dannan::listen::Backoff`; the pin moved. The sign-in asks it per
  principal and per source before anything is hashed (fast path included);
  a waiting client is denied as a wrong password is, without counting
  another failure; wrong and empty passwords count against both; a sign-in
  clears only its principal's. The node uses Lugh's rules (5 and 20 free,
  1 s doubling to 15 min, forgotten after an hour).
- Tried with the real mysql client: five wrong passwords, then the right
  one denied, then accepted after the second's wait.
- Test-first: the four tests were written before the code, but not run
  before it; the first build failed on the test helper (a const move-only
  step returned), fixed.
- Gate: release on node-d **279 passed, 0 failed**, the differential
  gate **187 of 187**.

## 2026-11-16: the node serves MySQL clients

- Dannan 0.8.4 tagged (52fd53c) with `Stream::start_tls_unanswered`; the
  pin moved. Landed: `StreamTransport` (a connection over an accepted
  Stream, TLS begun after exactly the SSLRequest), `PoolPasswordChecker`
  (Argon2id on a WorkerPool as foreground work with a deadline, owning the
  Secret, answering on the connection's executor; false when refused or
  dropped), and `kvasir-node` listening (TLS required, SIGINT/SIGTERM stop).
- Tried by hand on the Pis: kvasir-node on node-d, MySQL 8.4.13's own
  `mysql` client from node-b's container with --ssl-mode=REQUIRED:
  signed in over TLS, ran expressions, collations and LIKE, created, used
  and dropped a database, read @@ack_level; a wrong password got 1045, a
  plaintext attempt 3159; the node stopped cleanly on SIGTERM. The
  throwaway certificate and account were removed afterwards.
- Test-first: the checker's two tests were written with it, not watched to
  fail first; the transport is proven by the real client, with no unit
  test of its own.
- Gate: release on node-d (-j1) **275 passed, 0 failed**, the
  differential gate **187 of 187**.

## 2026-11-16: the catalog's databases

- Landed: `kvasir::catalog::Catalog` (in memory, one lock, names as
  bytes), shared by a node's sessions through their constructors and the
  connection's; CREATE / DROP DATABASE and SCHEMA with MySQL's options and
  refusals (1007, 1008, 1044, 1059, 1102, 1253, 1273, and 1235 for a
  character set Kvasir does not convert); SHOW DATABASES and its LIKE
  (case-sensitive, observed); USE and qualified table names checked against
  the catalog; dropping the current database leaves none current.
- Found by the gate: its own flag printer lacked NO_DEFAULT_VALUE.
- Test-first: the parser, session and gate tests failed first (3 failed,
  the gate 166 of 187); the catalog class itself was written beside its
  test, not watched to fail first.
- Gate: release on node-b **273 passed, 0 failed**, the
  differential gate **187 of 187**. Hosted CI passed every job on 0eb9efe.

## 2026-11-16: COLLATE, and collations aggregated as MySQL does

- Landed: COLLATE (checked against the operand's character set: 1253 for
  a mismatch or a character set Kvasir does not convert, 1273 for an
  unknown name; the result in the results character set, BINARY for a _bin
  collation, never NOT NULL); collation aggregation over every operand of
  a comparison, IN, BETWEEN and LIKE, with 1267 and 1270 naming the
  operation. COLLATE BINARY is a syntax error, as in MySQL.
- Found on the reference server and corrected: the earlier rule let a
  binary string outrank everything, but an explicit collation outranks it
  (X'41' = 'a' COLLATE utf8mb4_general_ci is 1); the _bin tie-break holds
  below EXPLICIT only.
- Test-first: 2 failed first (the COLLATE suite and the gate, 150 of 163).
- Gate: release on node-b **268 passed, 0 failed**, the
  differential gate **163 of 163**. Hosted CI passed every job on 2f13512
  and 5f26132 (string comparison and general_ci).

## 2026-11-16: LIKE under a collation

- Landed: `Collation::like`, one character at a time, each pair compared
  under the collation by sort key, never padded, a byte at a time under the
  binary character set; ESCAPE (one character, none when empty, 1210
  otherwise); numbers matched by their text. Every expectation observed on
  the reference server, including two ESCAPE '' answers reasoned first and
  then confirmed.
- Found by the differential gate: MySQL holds generated column names in
  utf8mb3, so a character past the BMP in one becomes '?'; fixed with a
  test. An alias holding one is refused by MySQL (3854) and still accepted
  by Kvasir: recorded in the plan.
- Test-first: against a stub, 3 failed (both LIKE suites and the gate, 132
  of 140).
- Gate: release on node-b **267 passed, 0 failed**, the
  differential gate **140 of 140**.

## 2026-11-16: the general_ci collations, derived from Unicode 3.0.0

- Ruling 33 (the maintainer, "Derive from Unicode"): Unicode 3.0.0's UnicodeData.txt
  checked in; `kvasir-general-ci` derives one weight per BMP code point.
  The rule was found by checking candidates against all 63,488 BMP weights
  dumped from the reference server (the dump stays on node-b, used only to
  verify): Unicode 3.0.0 matches best of 3.0.0 to 9.0.0; accents are
  stripped by canonical decomposition, never through a singleton, only in
  Latin, Greek and Cyrillic and only to a letter; then uppercase. Three
  exceptions recorded: sharp s weighs as S, and short i keeps its breve.
  The generated table equals MySQL's at every one of the 63,488.
- Found and fixed: PAD SPACE was implemented as trimming trailing spaces,
  so 'a\t' < 'a' under utf8mb4_bin answered wrongly (in 528b5a4); the
  shorter string now compares as padded with spaces. utf8mb4_bin's sort key
  is now three bytes per code point, as MySQL's.
- Test-first: 4 failed first (three collation tests and the gate, 124 of
  128). One expected key in the new test was wrong (U+0459 written for
  U+0451) and was corrected to the observed value.
- Gate: release on node-b **265 passed, 0 failed**, the
  differential gate **128 of 128**.

## 2026-11-16: collations from Unicode's table, and string comparison

- Landed (ruling 32): Unicode's allkeys.txt for UCA 9.0.0 with its license;
  `kvasir-ducet`, which compiles it at build time; the collation algorithm
  by hand for utf8mb4_0900_ai_ci, _as_cs, utf8mb4_bin, utf8mb4_0900_bin and
  binary; string comparison in the evaluator under the collation MySQL
  derives for the pair. Nothing of MySQL copied: every expected sort key
  and answer was observed on the reference server.
- Found on the reference server: MySQL's 0900 collations weigh each code
  point alone, applying none of the table's 868 contractions (L with a
  middle dot, Cyrillic short I, Thai and Lao prevowels, Tibetan and Tamil
  sequences all checked). A first implementation that applied them, and a
  second that reordered prevowels, each failed on observed keys and were
  dropped.
- Found by the gates, each fixed with a test: a binary string against text
  (X'61' = 'a', and every comparison under SET NAMES binary) was compared as
  numbers, giving wrong answers silently; the parser refused SET NAMES
  binary, since BINARY is a reserved word.
- Test-first: the collation suite failed against a stub (the stub run
  crashed on a null collation, exit 139, so its count was not seen); the
  comparison tests and the differential gate's twelve new statements failed
  first (4 failed, the gate 113 of 121).
- Gate: release on node-c and node-b **262 passed, 0
  failed**, the differential gate **121 of 121**. Hosted CI on 2f13512: see
  the next entry or its run.

## 2026-11-16: the connection, the differential gate, the first fuzz runs

- Landed: the client connection over a transport seam; the recorded
  differential gate (109 of 109 statements as MySQL 8.4 answers them); the
  diagnostics area and SHOW WARNINGS / ERRORS; the session functions; the
  node's settings and `kvasir-node hash-password`.
- Found and fixed by the gates, each with a test: the gate's first run
  found two type differences (an unset variable read as a hex literal in
  arithmetic; strings under a _bin collation flagged BINARY); hosted CI's
  LeakSanitizer found that a connection whose client left mid-read kept
  itself alive through its own continuation (it would have leaked every
  such connection in the node); the lexer's first fuzz run found an empty
  token after "name..". The recorder's own marker queries were found to
  clear the diagnostics it was recording, and now mark from the client.
- Test-first: the connection 10 of 10, the settings 7 of 7, the session's
  diagnostics and functions 3 of 3 failed first; the parser's SHOW test was
  written after its code, and the leak test after the fix (the failing
  evidence is CI's report).
- Gate: release on node-a **254 passed, 0 failed**, check passed;
  each fuzz target a minute clean after the fix (lexer 3.2 million inputs).
  Hosted CI on the fixes: see the next entry or the run for 5755e42.
- Mistake made and undone: a clang-format pass was run on the fuzz
  CMakeLists.txt and mangled it; restored from git before commit.

## 2026-11-16: step 2a, the evaluator, the session and the command phase

- The MySQL 8.4.13 reference server (ruling 30) was set up on node-b
  and used as the oracle: most expected types, lengths, flags, values,
  warnings and errors in the new tests were observed on it, and the
  greeting encoder was checked against its bytes.
- Landed: exact decimals and MySQL's text for doubles; typing and
  evaluating constant expressions; the system variables; the session; the
  command phase. Each suite failed against stubs first (14 of 14 decimal, 15
  of 15 expression, 11 of 11 variables; the session's and the command
  phase's stub runs crashed on an empty result, so their counts were not
  seen), then passed.
- Hosted CI ran again once the repository was public, and its x86-64 ASan
  and TSan found a use-after-free in the parser (an argument read from a
  token that `take()` had freed; GCC's order differs on arm64) that the
  Pi's ASan run passed. Fixed and recorded; hosted CI is now part of the
  gate.
- The Pis moved to a 4K-page, 39-bit kernel: TSan works there, ASan does
  not start (g++ or clang). An ASan build on 4 GB node-d was among
  tonight's out-of-memory hangs there; Kvasir moved off it at Lir
  coordinating session's request.
- Gate: release on node-a **230 passed, 0 failed**; check passed;
  hosted CI on the evaluator and variables commits passed every job
  (release x86-64 and arm64, clang, ASan, TSan, coverage, CodeQL). The
  session commit failed hosted `check` (formatted on a Pi without
  clang-format); the next commits carry the formatting.
- Next: the connection on Dannan's listener, then `kvasir-node` on 3306
  (needs Dannan 0.8.4's `start_tls_unanswered`), then the differential gate
  as a tool. No claim is held but the light one for the container on
  node-b.

## 2026-11-15: step 2a, second session: authentication and the SQL front

- Checked the plan against the tree and the siblings. Found that Dannan's
  `Stream::start_tls` refuses MySQL's upgrade (it ends the connection when
  the ClientHello is already waiting); Dannan agreed
  `start_tls_unanswered`, proposed to the maintainer for 0.8.4. Asked Dannan to export
  its fuzz harness (taken as a 0.9.0 item). Gave CodeQL `actions: read`.
- `caching_sha2_password` (known answer computed with the openssl command
  line on a Pi), the sign-in state machine and verifier cache, the built-in
  accounts (Argon2id through Dannan), the lexer, the reserved words (262,
  read from the 8.4 manual), the syntax tree and the parser for the first
  statements; fuzz targets for the lexer and parser.
- Test-first held for every piece: each suite failed against stubs (10 of
  14 sha2, the other four passing on the stubs' constants and empty
  answers; 23 of 25 sign-in; 10 of 10
  accounts, 37 of 38 lexer, 31 of 31 parser), then passed. Three test bugs
  were found on the way and corrected to the stated contract (a bound off
  by one, iterators from two temporaries, a 15 that was 14).
- Gate on node-d (GCC 14, warnings as errors, `-j2`, nice 19):
  `tools/ci.sh release` **163 passed, 0 failed**; `tools/ci.sh asan`
  **163 passed**; `tools/ci.sh check` passed. Every fuzz target compiles
  under g++ `-fsyntax-only`. TSan cannot run on the Pis (VMA 47); clang
  runs nowhere.
- Hosted CI stopped: GitHub refuses every job for the account's billing.
  After the maintainer made the repository public, hosted CI ran again, and its x86-64
  ASan and TSan jobs found a heap-use-after-free in the parser that the Pi's
  ASan run had passed. The parser called `node(kind, t.offset,
  take().value)` with `t` a reference to the token `take()` frees; argument
  order is unspecified, and GCC evaluates it differently on x86-64 and
  arm64. Fixed by copying the offset first, in `primary()` and
  `limit_value()`. The lesson: a sanitizer run on one architecture is not
  the gate; hosted CI's x86-64 runs are part of it.
- No claim is held. Resume from `TODO/ACTIVE.md`, "Resume here".

## 2026-11-15: handoff at the end of the first session

- The documents were brought into line for a session starting cold: the
  design carries rulings 1 to 31 in its body; the reconciliation document
  was folded into it and removed (it is in the git history); the review is
  kept as a record; the level standard was rewritten clean; the README's
  status says what is built.
- State: `develop` is pushed to the private remote. Last local gate:
  `tools/ci.sh release` 44 passed and `check` passed, on node-d. No
  claim is held on any build machine.
- Resume from `TODO/ACTIVE.md`, "Resume here".

## 2026-11-15: step 2a, first piece: the wire protocol's codec

- `kvasir/protocol/codec` (MySQL's little-endian integers, length-encoded
  integers and three string forms; Dannan's codec is big-endian, so this is
  Kvasir's, on Dannan's `Bytes`), `packet` (framing, 16 MiB fragments,
  bounded on each header, sequence checked) and `messages` (HandshakeV10,
  HandshakeResponse41 and SSLRequest with every field bounded, OK, ERR, EOF,
  the authentication packets, column definitions and text rows).
- Tests from the MySQL 8.4 manual, with its example bytes for COM_QUIT, OK,
  ERR and EOF as recalled; not yet checked against a MySQL server.
- Test-first held for `messages`: 21 cases failed against stubs, then
  passed. It did not hold for `codec` and `packet`, whose code was written
  before their tests.
- Gate on node-d (GCC 14, warnings as errors, `-j2`, nice 19):
  `tools/ci.sh release` **44 passed, 0 failed**; `tools/ci.sh check` passed
  (header block and clang-format), its first run anywhere.
- Not run: clang, ASan, TSan, coverage. The fuzz target
  (`kvasir/fuzz/packet_fuzz.cpp`) has never been compiled: no build Pi tried
  has clang.
- Next in 2a: `caching_sha2_password`, the connection (greeting, TLS
  upgrade, sign-in, commands) on Dannan's listener, the lexer and the first
  statements, `kvasir-node` on port 3306.

## 2026-11-15: the design, second draft

- The maintainer asked whether the first draft made sense and for every other session's
  advice. The session's review, eleven sessions' answers (Hero Graphics
  declined) and the reconciliation are in `2026-11-15-design-review.md` and
  `2026-11-15-rationalised-design.md`.
- The maintainer ruled on the levels, the sticky proposer, waiting writers, the shared
  simulator, the tagline, MySQL 8.4, commits, and the level names as a group
  standard (rulings 6 to 23). The design document was rewritten from them.
- Kvasir reviewed Dannan's simulator design and its reconfiguration
  proposal; Dannan took every point. The operator-declared root in Dannan's
  first draft was challenged by the maintainer and replaced by a slot table with no
  root except at genesis (relayed by Dannan as ruled).
- No code changed after the skeleton's gate. Handoff: `TODO/ACTIVE.md`.

## 2026-11-15: step 1, the skeleton

- The stack layout from Mimir's: CMake with Dannan pinned at 0.8.2, the
  `kvasir` library with its generated version header, `kvasir_tests`,
  `kvasir-node --version`, `tools/ci.sh`, the hosted CI set, the laws copied
  from Dannan's, `CLAUDE.md`, `CONTRIBUTING.md`, the README, and `git init`
  on `develop`. Nothing is committed and there is no remote.
- The design draft, `TODO/2026-11-15-kvasir-design.md`: rulings 1 to 6, the
  rest Proposed. The Mimir session answered on its acknowledgement levels;
  no session has reviewed the design.
- Gate: `tools/ci.sh release` on node-c (GCC 14, warnings as errors,
  `-j2`, nice 19): built clean, **1 passed, 0 failed**. `kvasir-node
  --version` prints `kvasir-node 0.1.0`; without it the node exits 2 saying
  it serves nothing yet.
- Not run: `tools/ci.sh check` (node-c has no clang-format), and the clang,
  sanitizer and coverage steps.
- Re-gated after the tagline became "The Distributed Relational Database"
  and the Dannan repository setting became a string: `tools/ci.sh release`
  on node-c, **1 passed, 0 failed**; the header block is on every
  source (checked by the `check` step's loop; clang-format not run, node-c
  has none). Committed on `develop` at the maintainer's ruling.
- Handoff: `TODO/ACTIVE.md`, "Waiting on the maintainer". The acknowledgement-level
  questions were put to the maintainer interactively and he wished to clarify them
  first; his comment did not reach the session.
- Joins, J1 (the maintainer's choice, 2026-11-23): the FROM clause read
  into a join tree (JOIN, INNER, CROSS, STRAIGHT_JOIN, LEFT and RIGHT
  [OUTER], NATURAL, ON, USING, parentheses); the executor still refused
  joins (1235).
- Gate (node-c): release, ASan and TSan each **421 tests, 1165 of 1165**
  statements, TSan with no reports.
- Joins, J2: inner joins carried out on the fixed plan (nested loops in
  written order, each ON over its own tables); 1052, 1054, 1066 and 1051
  as MySQL answers them; `*`, `t.*`, WHERE, ORDER BY, DISTINCT and LIMIT
  over joined rows. Key flags: sorted by the first table alone, kept; by
  another, or DISTINCT, through a temporary table (recorded difference:
  MySQL's optimizer picks its own first table).
- Gate (node-c): release, ASan and TSan each **422 tests, 1188 of 1188**
  statements, TSan with no reports.
- Joins, J3: LEFT and RIGHT [OUTER] JOIN, USING and NATURAL carried out
  (NULL-extended rows, the inner side's NOT NULL dropped, USING's columns
  once and first, 1054 'from clause'). The temporary-table rule refined to
  the observed one: sort keys of the plan's first table and each later
  table found through an index keep key flags; else a temporary table.
  CI green on J1 (057413f) and J2 (5c471a5).
- Gate (node-c): release, ASan and TSan each **423 tests, 1207 of 1207**
  statements, TSan with no reports.
- Joins, J4: grouping over joins (one column interface for a table or a
  join; the join's construction shared); COUNT over the NULL side 0;
  ONLY_FULL_GROUP_BY through keys and the join's equalities; grouping off
  an index only when the plan's first table is grouped by one and each
  later table is found through an index. CI green on J3 (ef1747a).
- Gate (node-c): release, ASan and TSan each **424 tests, 1218 of 1218**
  statements, TSan with no reports.
- Joins, J5: locking reads over joins, plain and grouped (each table under
  its clause read as a locking read, the rows WHERE kept locked and its
  key range; OF by alias, 3568, 3569 in backquotes when OF named it);
  SERIALIZABLE and INSERT ... SELECT over joins share locks. Red first: 6
  of the new gate statements failed on the old code. CI green on J4
  (1bd90fd). Joins J1 to J5 done; multi-table UPDATE and DELETE left.
- Gate (node-c): release, ASan and TSan each **425 tests, 1224 of 1224**
  statements, TSan with no reports.
- Multiple-table UPDATE and DELETE (the last join stage): both forms of
  DELETE, UPDATE over references; each changed row once; changed tables
  locked exclusive, the others shared; 1109, 1221, 1052 as MySQL answers.
  CI green on J5 (512dd2e), but coverage fell to 98.7% of lines with the
  join code: the next step covers it.
- Gate (node-c): release, ASan and TSan each **427 tests, 1250 of 1250**
  statements, TSan with no reports.
- Join coverage: statements over what the join code left untested go into
  the gate (out-of-range naming joined columns, 3065, ORDER BY alias,
  position and unknown name, stars beside aggregates, an unknown database,
  an ambiguous grouped WHERE, a strict multi-table UPDATE); unit tests for
  a locking read over a join that must wait. Found: ORDER BY
  99999999999999999999 crashed over a join and was 1054 over one table; an
  integer literal past 64 bits is now a constant, not a position. Coverage
  99.2% of lines again.
- Gate (node-c): release, ASan and TSan each **427 tests, 1268 of 1268**
  statements, TSan with no reports.
- Temporal types, T1a (the maintainer's choice of temporal types next,
  2026-11-23): CAST and CONVERT, which Kvasir lacked, to SIGNED, UNSIGNED,
  CHAR, BINARY, DECIMAL, DOUBLE, REAL and FLOAT, with MySQL's warnings
  (1292, 1105, 1264) and errors (1425, 1426, 1427); other character sets
  and the temporal targets refused until built. Coverage 99.2% of lines.
- Gate (node-c): release, ASan and TSan each **429 tests, 1289 of 1289**
  statements, TSan with no reports.
- Temporal types, T1b part one: DATE, TIME and TIMESTAMP literals, and CAST
  and CONVERT to DATE, TIME and DATETIME, on a new module that reads,
  checks, rounds and writes dates and times as MySQL does
  (TODO/2026-11-23-temporal-notes.md); comparison as moments, a TIME beside
  a string as strings, arithmetic on their numbers; a failed statement
  lists its earlier warnings before its error. CI green on CAST (2f05fd8).
- Gate (node-c): release, ASan and TSan each **433 tests, 1321 of 1321**
  statements, TSan with no reports; coverage 99.1% of lines.
- Temporal types, T1b part two: NOW() and its kin from Dannan's wall clock,
  the statement's time fixed at its start, SYSDATE() as it is, in the
  session's zone (SYSTEM is UTC); typed and refused as MySQL does. The
  clock test found SYSTEM read as a six-character offset. CI green on part
  one (f26877f).
- Gate (node-c): release, ASan and TSan each **434 tests, 1326 of 1326**
  statements, TSan with no reports; coverage 99.2% of lines.
- Temporal types, T2a: DATE, TIME, DATETIME, TIMESTAMP and YEAR columns,
  stored and refused as MySQL's strict mode does (1292, 1264, a Note for a
  dropped time, INSERT IGNORE's zero values), TIME keys by value,
  information_schema's DATA_TYPE, COLUMN_TYPE and DATETIME_PRECISION.
  CURRENT_TIMESTAMP defaults wait for T2b (observed and noted). CI green
  on the clock (115def2).
- Gate (node-c): release, ASan and TSan each **434 tests, 1355 of 1355**
  statements, TSan with no reports; 1359 with the coverage statements;
  coverage 99.2% of lines.
- Temporal types, T2b: DEFAULT CURRENT_TIMESTAMP and ON UPDATE
  CURRENT_TIMESTAMP on DATETIME and TIMESTAMP, stamping every UPDATE path
  that changes a row; MySQL's flags, information_schema text and 1067,
  1294. CI green on T2a (1be412c).
- Gate (node-c): release, ASan and TSan each **435 tests, 1372 of 1372**
  statements, TSan with no reports; coverage 99.3% of lines.
- Temporal types, T3: TIMESTAMP stored in UTC and read in the session's
  zone (its range UTC's, clock defaults in UTC, a zero one kept); time_zone
  takes h:mm offsets, normalised, -13:59 to +14:00 (1298 past). Named
  zones are a recorded difference. Red first: 9 gate statements on the
  old code. CI green on T2b (7479898).
- Gate (node-c): release, ASan and TSan each **435 tests, 1390 of 1390**
  statements, TSan with no reports; coverage 99.3% of lines.
- Temporal types, T4a: YEAR, MONTH, DAY, DAYOFMONTH, DAYOFWEEK, WEEKDAY,
  DAYOFYEAR, QUARTER, TO_DAYS, DATEDIFF, DAYNAME, MONTHNAME, LAST_DAY,
  DATE, HOUR, MINUTE, SECOND, MICROSECOND and TIME, typed and answered as
  MySQL does. A stop from the maintainer (relayed, 2026-11-23) cut the
  first sanitizer run; rerun once lifted. CI green on T3 (3514239).
  Recorded besides: the coordinator's corrections (Dagda 0.4.0 tagged on
  Dannan 0.11.1, pin target 0.11.1), Kvasir's confirmation of Dannan's
  readiness and health shape, and INTERVAL arithmetic observed for T4b.
- Gate (node-c): release, ASan and TSan each **435 tests, 1398 of 1398**
  statements, TSan with no reports; coverage 99.3% of lines.
- Temporal types, T4b: DATE_ADD and DATE_SUB (with ADDDATE, SUBDATE,
  TIMESTAMPADD, + INTERVAL, - INTERVAL and INTERVAL ... + d) over every
  interval unit, TIMESTAMPDIFF and EXTRACT, typed and answered as MySQL
  8.4.13 does (observed facts in TODO/2026-11-23-temporal-notes.md). Its
  tests were written from the MySQL recordings after the code, not watched
  failing first. Recorded besides: the no-preferred-node rule, the
  confirmation of Dannan's node-program helper, and Kvasir's DNS needs sent
  to Manannan.
- Gate (node-c): release, ASan and TSan each **437 tests, 1419 of 1419**
  statements, TSan with no reports; coverage 99.3% of lines.
- Temporal types, T4c first part: DATE_FORMAT and TIME_FORMAT (every
  specifier, MySQL's lengths), WEEK, YEARWEEK and WEEKOFYEAR over MySQL's
  week reckoning, which EXTRACT(WEEK) now shares. STR_TO_DATE probed and
  noted for the next part.
- Gate (node-c): release, ASan and TSan each **437 tests, 1432 of 1432**
  statements, TSan with no reports; coverage 99.3% of lines.
- Temporal types, T4c second part: STR_TO_DATE (MySQL's extract_date_time,
  typed by a format folded from constants). UNIX_TIMESTAMP and
  FROM_UNIXTIME probed and noted for the next part.
- Gate (node-c): release, ASan and TSan each **437 tests, 1441 of 1441**
  statements, TSan with no reports; coverage 99.2% of lines.
- Temporal types, T4c last part, and with it T4: ADDTIME, SUBTIME,
  TIMEDIFF, MAKEDATE, MAKETIME, SEC_TO_TIME, TIME_TO_SEC, FROM_DAYS,
  TO_SECONDS, UNIX_TIMESTAMP and FROM_UNIXTIME. Recorded besides: Dannan
  0.12.0 is tagged and the repin (0.10.0 to 0.12.0, with NOW(6)'s
  microseconds and Dannan's stored password) is next.
- Gate (node-c): release, ASan and TSan each **437 tests, 1454 of 1454**
  statements, TSan with no reports; coverage 99.1% of lines.
- Dannan's pin moved 0.10.0 to 0.12.0 (libdannan0.12): NOW(6) and the
  statement's time from WallClock::unix_us; accounts' credentials are
  Dannan's stored passwords in PHC form (rule 3), Kvasir's own form gone.
- Gate (node-c): release, ASan and TSan each **437 tests, 1454 of 1454**
  statements on libdannan 0.12.0, TSan with no reports; coverage 99.1% of
  lines.
- Temporal types, T5, and with it the temporal types: dates and times in
  the binary protocol, bound parameters typed as MySQL types them
  (observed through mysql-connector-python, `build/connectors/
  py_temporal.py`), binary rows by the manual's Binary Protocol Value and
  read back by Connector/C++. Next by the plan: set operations, then
  subqueries.
- Gate (node-c): release, ASan and TSan each **439 tests, 1454 of 1454**
  statements, TSan with no reports; coverage 99.1% of lines.
- Set operations: UNION, INTERSECT and EXCEPT, DISTINCT and ALL,
  parenthesised queries with their own ORDER BY and LIMIT, INSERT ...
  SELECT over them; each column's type joined as MySQL's temporary table
  field (all 399 pairs of the observed matrix in the gate, over a table
  with values). Recorded besides: the maintainer's reprioritisation of the
  store and cluster steps.
- Gate (node-c): release, ASan and TSan each **440 tests, 1912 of 1912**
  statements, TSan with no reports; coverage 99.1% of lines.
- Dannan's pin moved 0.12.0 to 0.12.1 (its patch: a call watchdog counted
  from the call; its arm64 packages).
- Gate (node-c): release, ASan and TSan each **440 tests, 1912 of 1912**
  statements on libdannan 0.12.1, TSan with no reports.
- Subqueries, first part: derived tables (`FROM (query) AS alias`, 1248
  without one), read as a view of the query's result, each column typed as
  MySQL reports it merged or materialised (43 items observed and in the
  gate). Not yet: a derived table inside a join (1235).
- Gate (node-c): release, ASan and TSan each **441 tests, 1974 of 1974**
  statements, TSan with no reports; coverage 99.1% of lines.
- Subqueries, second part: scalar, EXISTS, IN, ANY, SOME and ALL
  subqueries, correlated ones reading the outer row; run nested in their
  statement. Recorded: where MySQL's optimizer changes column flags.
  Not yet: row subqueries ((a, b) = (SELECT ...)), derived tables in joins.
- Gate (node-c): release, ASan and TSan each **442 tests, 2005 of 2005**
  statements, TSan with no reports; coverage 99.0% of lines.
- Derived tables in a SELECT's joins (inner, outer, comma, USING).
- Gate (node-c): release, ASan and TSan each **442 tests, 2018 of 2018**
  statements, TSan with no reports; coverage 99.0% of lines.
- Rows: row comparisons, IN over rows, row subqueries.
- Gate (node-c): release, ASan and TSan each **442 tests, 2039 of 2039**
  statements, TSan with no reports; coverage 99.0% of lines.
- Derived tables in multiple-table UPDATE and DELETE (read, never a
  target: 1288). Subqueries are now whole.
- Gate (node-c): release, ASan and TSan each **442 tests, 2054 of 2054**
  statements, TSan with no reports; coverage 99.0% of lines.
