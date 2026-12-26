# Kvasir - Active Work

Last updated: 2026-12-26, written for a session starting with no memory of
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

## Resume here (2026-12-26)

**STOOD DOWN, 2026-12-26 19:40Z, by the maintainer's order** (relayed by the
coordinator): "Everyone is to finish up their current task and stand down, except:
Dannan, Dagda, TirML and Forestquest." No run, branch, design question or new work
until the coordinator says work starts again. What was stopped, and how to go on:

- Every queue of items 3 to 7 is stopped, none is waiting for cores. The
  identities' red step (4e0c152) was let finish on node-e and did not compile, so no
  test ran: in `txn_ledger_commits_test.cpp` line 42, `FakeLedger::read_table(uint64_t,
  ...)` no longer overrides the port's, whose table id has changed type
  (`build/ids-red.log`). It is the only error. Its green was not started. Where the
  text below says a queue waits or is started, it is not: none of refusals, start, reformed, events, found, cut, hold, alone, nodes, blocks or sweep
  has been compiled.
- The code of items 3 to 7 is on eight branches, unfinished and mostly never compiled,
  so that both remotes hold it (the maintainer, 2026-12-26, question tool: everything
  to both): `feature/wip-sweep` (the green line, items 3 to 7), `feature/wip-hold`, and
  the reds `feature/wip-start-red`, `-events-red`, `-found-red`, `-hold-red`,
  `-blocks-red` and `-sweep-red`; every other worktree's commit is an ancestor of one of
  these. The worktrees under `build/` stay detached. These go once merged.
- To go on: (1) the mend below, red first; (2) mend that fake
  in the identities' red tree, and look for the same in the green and in every later
  tree; (3) start
  the queue scripts again in the order of the items, each once, from the main tree by
  absolute path;
  (4) read, mend and put each on `feature/cluster-conform` in order.
- The forge takes pushes again since its 0.1.2, but each push is costly to it until its
  0.1.3: push there only when the coordinator says so.

**The fault to mend first: two transactions begun in one millisecond get one id.**
Found 2026-12-26 by reading, after the absent range's green run (22c57b7, node-e) gave
314 passed and 3 failed; not proven by a run, not mended.
- The three: `ServerStorage.WhatWasCommittedIsThereWhenItIsStartedAgain`,
  `.ACommitOfTwoRangesCutOffIsWholeOrNotAtAll`, `.AStoppedStorageTellsItsCommits`. In
  each the second table made in one start is answered `unavailable`.
- Why: Dannan's `TxnId` is stamp, node and epoch, and is unique only if one node's
  stamps never repeat. `server::Storage` gives `AgreementRegisters` plain
  `unix_ms()` as the stamp (`storage.cpp`, line 59 in `build/wt-absent`). Making a
  table is a commit over two ranges since the absent range, so two in one millisecond
  collide. It is a fault of the product and not of the tests: two open at once under
  one id could take each other's intents for their own, which breaks atomicity.
- The mend proposed: Dannan's `contract::HybridClock` over the injected wall clock,
  owned by the composition. Its stamps are milliseconds shifted left by 16 bits, so
  `Settings::lifetime` (10,000 stamp units, in `cross_range_committer.h` and
  `range_committer.h`) must change with it, or a transaction may be aborted by others
  after 0.15 ms. To settle: where its ceiling is kept; that `now()` may throw;
  whether `StampedCommitter`'s clock (`storage.cpp`, line 88), which also fills
  `now_unix_ms` and `issued_unix_ms`, stays in milliseconds; every other reader of a
  stamp.
- Red first: two cross-range commits begun in one millisecond both commit, and two
  open at once have different ids. Also keep the reason `txn_begin` gives when it
  fails, which `AgreementRegisters::begin` drops.
- Every later worktree stands on this one, so expect the same three to fail there.
  To check: `server::Alone` (from `build/wt-alone` on), and `feature/storage` and
  `feature/cross-range`, for the same clock.

The build stop of 2026-12-26 was lifted the same day for every project. The
maintainer, relayed by the coordinator: "the focus is on building out and
integrating with the new Dannan/Dagda structure. All Tir projects must conform to
it ASAP." Questions for the maintainer go to the coordinator, who puts them.

**First: conform to the cluster design, draft 4f** (Dannan's paper, frozen
2026-12-26; read it at `../dannan/build/cluster-design-draft4f-2026-12-26.md`,
never edit it). Kvasir answered "no objection" and sent its plan the same day.
Nothing is built or run against it yet. In order, waiting on nobody:

1. The map of Kvasir onto it: written, proposed, `TODO/2026-12-26-cluster-map.md`
   on the feature branch (`feature/cluster-conform`). It has
   the spaces, identities, kinds of call, refusals, events, a node's start, the red
   tests and the order of building. The storage design is in line with it
   (`build/wt-sweep` 5de18f2). Left: the design and the mergeable-table paper.
2. A port under `server::Storage` and the range classes for what they use of
   Dannan, with a fake. Today `StampedCommitter`, `CrossRangeCommitter`,
   `SnapshotReader`, `RangesLedger` and `SlotRanges` hold `Agreement&` itself.
   Done, WIP on `feature/cluster-conform` (worktree `build/wt-conform`, tip ee8395d,
   on the forge), off `feature/storage` at e94a206, with the commit the cluster could
   not take on top: red 13, green 203 of 203 (COMPLETED.md, 2026-12-26). The branch
   moves on to each later step as its two logs are read.
   `Registers::holds(slot)` keeps the rule that a slot nobody serves is refused
   before anything is begun. The
   shape: `kvasir/txn/registers.h`, one port of eight calls (change, with an optional
   floor raise; stamped change; strict read; begin a transaction, whose handle is a
   port too; finish one met; a transaction's state; an operation id; from item 7, a sweep). A caller names
   a slot and a range and nothing else: the space, replica set, version and executor
   move into the adapter over `Agreement`, as does the hybrid clock (a stamp is never
   Kvasir's pick), and with them `Locate` out of five
   classes, since a host names no set under the new design. The answer says why not
   by name (`change_pending`, `directory_recovering`, no majority, not founded), which
   only the fake gives until Dannan does. Then the six constructors, their simulator
   tests and `server::Storage` move onto it, no behaviour changed: the named tests
   of `feature/storage` (91) must pass as they stand.
3. An absent range is never an empty table (Decisions, "Kvasir on draft 4f"): only
   DDL makes a range. Red tests first. In hand in `build/wt-absent` (detached, off the
   map's commit ee8395d); shape: a range's header is a row of its own, written by the
   commit that makes or ends it, so no new format.
   Worked out, 2026-12-26: `RowWrite::Header` (none, made, make, end) is a condition
   the ledger states, one a table in each commit, so a bare range of the unit tests is
   untouched. `made` only looks; `make` wants no header; `end` wants one and no other
   transaction's intent in the range, and once committed takes the rows and counters
   with it. A new verdict `absent`, told as `table_gone`. `Store::Prepared` names the
   tables made and dropped; `Ledger::Agreed` names those absent. `Opening` makes the
   catalog's range when it is absent (until Dannan says founded) and refuses, by name,
   a table the catalog names whose range is absent. `SlotRanges` lists the ranges of
   every version of a catalog row, not the newest: a DROP finished by another node,
   catalog first, would else leave the range's own intent unresolved, then read its
   record as gone and undo it, and a node behind could commit rows to a dropped table.
   Limits: a DROP that meets another node's laid commit is 1213, where MySQL waits; a
   table dropped while a node opens refuses that opening; an ended range's register
   stays, empty.
   State, 2026-12-26: red step (710b556, worktree `build/wt-absent-red`) built and run on
   node-c, 21 of 190 failed: 18 of the 20 new tests, the two changed ones below and
   `TxnRangeCommit.StateAndVerdictsRoundTrip`. Two new ones passed there:
   `RangeProposer.ACommitThatMakesOrEndsTheRangeGoesAlone` and
   `TxnRangeCommit.AnAbortedEndLeavesAllAsItWas`: break each one's rule by hand once and
   see it fail before the merge. The code (8bfaa78, formatted in 22c57b7, worktree
   `build/wt-absent`) was built and run on node-e: 314 passed, 3 failed, by the
   repeated transaction id (above); logs `build/absent-red.log` and `absent-green.log`.
   Next: that mend; put it on the feature branch; remove both worktrees. Two existing tests changed with the requirement, neither removed:
   `TxnSlotRangesSim.ASlotsRangesAreWhatTheCatalogHoldsNow` (a dropped table's range
   is listed while a version of its row is kept) and
   `TxnRangesLedgerSim.AWholeTableIsRead` (a table never made is absent, not empty).
   Beds: `LedgerBed::make` and `World::make` make tables and bare ranges;
   `coordinator_dies` makes its own two, so its callers must not make them first.
   Then random identities for databases, tables and views in place of numbered ids.
   Shape settled (Decisions, "Random identities, their shape"); in hand in
   `build/wt-ids`, which stands on the absent range (16994bf). State, 2026-12-26:
   written whole and formatted, neither built nor run: the shapes (6ad3ac8,
   f6a408a), the red tests (b33e09d, 4e0c152, worktree `build/wt-ids-red`), the code
   and the storage design's text (867fe02, 044c733). `build/ids-queue.txt` waits for
   the absent range's queue to end, then builds and runs the named tests once on
   each; logs `build/ids-red.log` and `ids-green.log`. Change no code in either
   worktree until both are copied over. To fail in the red: `TxnStore.ASettledCommit
   MakesATableTheLedgerHolds`, `...DropsATableOnlyIfTheLedgerDid`, `LedgerCommits.
   ATableAnUnknownCommitMadeIsThereIfItsRangeIs`, `...DroppedIsGoneIfItsRangeIs`,
   `TxnRangesLedgerSim.ATableIsAskedAfterByItselfAlone`, `CatalogCatalog.WhatIsMade
   HasTheIdentityDrawnForIt`, `...ADatabaseKeepsItsIdentityUntilItIsDropped`,
   `CatalogDdlSim.TablesMadeOnTwoNodesAtOnceAreBothMade` and the codec's database
   round trip. Next: read both, mend, put it on the feature branch after the absent
   range, remove both worktrees.
   Then refusals by name (the map's item 3; Decisions, "Refusals by name, their
   shape"), in `build/wt-refusals` (detached, on 044c733; the map in 869ec18 and
   8233c2c). State, 2026-12-26: written whole and formatted, neither built nor run:
   the shapes (57a71d0), the red tests (a64eac8, worktree `build/wt-refusals-red`),
   the code (bad2565). `build/refusals-queue.txt` waits for the identities' queue to
   end, then builds and runs the named tests once on each; logs
   `build/refusals-red.log` and `refusals-green.log`. Change no code in either
   worktree until both are copied over. Every new test is to fail in the red but
   `ARefusedCommitKeepsMySqlsWords`. Next: read both, mend, put it on the feature
   branch after the identities, remove both worktrees.
   Then a node's start (the map's item 4), read for and its shape settled
   (Decisions, "A node's start, its shape"), in `build/wt-start` (detached, on bad2565).
   State, 2026-12-26: written and formatted, never compiled: the code at 5c887a5, the red
   tree `build/wt-start-red` at ac35a0e. `build/start-queue.txt` waits for the refusals'
   queue to end, then builds and runs the named tests once on each; logs
   `build/start-red.log` and `start-green.log`. Change no code in either worktree until
   both are copied over. Next: read both, mend, put it on the feature branch after the
   refusals, remove both worktrees. The storage design's "Opening" and the map are in
   line with it (356cf63, on top of the code in `build/wt-start`; papers only).
4. A set re-formed (Decisions, "A set re-formed, its shape"), in `build/wt-reformed`
   (detached, on 356cf63). State, 2026-12-26: its first part is written and formatted,
   never compiled: the store forgets a table and refuses who used it, the reader asks
   again when a table was forgotten meanwhile, the session answers 1213. Red 653bc1c
   (worktree `build/wt-reformed-red`), code 3a33050. `build/reformed-queue.txt` waits
   for the start's queue to end, then builds and runs the named tests once on each;
   logs `build/reformed-red.log` and `reformed-green.log`. Change no code in either
   worktree until both are copied over. Every new test is to fail in the red but
   `TxnStore.ACommitDecidedAfterItsTableWasDroppedLeavesItGone`. On top, the map's words
   (21c6954).
   In hand, in `build/wt-events` (detached, on 21c6954): the port the events come
   through, with its fake, and the catalog's own set with `founded_over` (Decisions,
   same heading, "The events' port" and "The catalog read again"). State, 2026-12-26:
   written whole and formatted, never compiled: red 9532204 (worktree
   `build/wt-events-red`; `TxnStore` 2 new, `LedgerTables` 2, `CatalogOpening` 5,
   `ServerStorage` 6, `ExecSessionUnread` 2, `ServerCommands` 1, `ServerConnection` 1),
   code ea0e5b1. `build/events-queue.txt` is started and waits for the reform's queue
   to end (logs `build/events-red.log` and `events-green.log`).
   `LedgerTables.ATableIsOpenedUnderTheMarkingItWasAskedFor` may pass in the red.
   The next step on it, a first start, a wait and a loss told apart (Decisions, under
   that name), is written, formatted and committed, never compiled: `build/wt-found`
   94a3568, its red `build/wt-found-red` b4d2628, `build/found-queue.txt` started
   behind `events-queue.txt`. To fail in the red, `CatalogOpening`:
   `ACatalogThatMayHaveBeenLostIsNotMade`, `AClusterNotThereYetIsWaitedFor`,
   `AWaitIsToldOncePerReason`; `ServerStorage`: `ANodeWhoseCatalogWasLostDoesNotOpen`,
   `ANodeNotFoundedWaitsAndOpensOnceItIs`. The other two new ones hold already.
   94a3568 and b4d2628 also mend `NoEvents` in `server/node.h`, whose two answers had been
   written inside the lambda beside them and could not compile (found by reading).
   A node cut off that starts again (Decisions, "Cut off and started again, its shape")
   is written, formatted and committed, never compiled: `build/wt-cut` e291be1 (code 678fd34), its red
   `build/wt-cut-red` 62f3121, `build/cut-queue.txt` started behind `found-queue.txt`
   (logs `build/cut-red.log` and `cut-green.log`). All seven new tests are to fail in the
   red: `CatalogOpening` 5 (`ANodeCutOffOpensOnTheCatalogItHolds`,
   `ANodeCutOffThatHoldsNoCatalogWaits`, `AHeldCatalogThatCannotBeReadRefusesTheOpening`,
   `ContactThatComesBackAsTheHeldCatalogIsReadHasItReadStrictly`,
   `TheOldCatalogIsForgottenWhenContactIsBack`), `ServerStorage.AChangeOfStandingForgetsNoTable`,
   `RangeCommitters.ATableIsReadAsHeldHereAndNothingIsFinished`.
   The standing hold (Decisions, "The standing hold comes before the catalog") is
   written, formatted and committed, never compiled: `build/wt-hold` 616584d (code 968f727), its red
   `build/wt-hold-red` 45b0e5a, `build/hold-queue.txt` started behind `cut-queue.txt`
   (logs `build/hold-red.log` and `hold-green.log`). To fail in the red, `CatalogOpening`
   5 (`TheSeatsAreHeldBeforeTheCatalogIsMade`, `WhileTheSeatsAreNotHeldNoCatalogIsMade`,
   `AHoldRefusedForAClusterNotThereYetIsAskedForWhenItIs`,
   `ACatalogForgottenAsTheSeatsAreHeldIsReadBeforeItIsMade`,
   `OneStoppedAsTheSeatsAreHeldMakesNoCatalog`) and
   `ServerStorage.TheSeatsAreHeldAtTheFirstStartAlone`;
   `ACatalogThatIsThereHasNoHoldPlacedAgain` holds already. `directory_recovering` is built with tables of their
   own count, not before (Decisions, "The directory's stop waits for tables of their own
   count").
5. Then out with the single-member wiring in `server::Storage`: the replica set
   of itself, and adverts kept in a local map. Written in `build/wt-alone` e8cc5b4,
   off `wt-hold`, never compiled, last in line (`alone-queue.txt`; green alone, for it
   changes no behaviour) (Decisions, "What a node of one has in a cluster's place"). And
   three `Storage`s over the simulator's three nodes (Decisions, "Several nodes tested
   over the real agreement"): written in `build/wt-nodes` 197d1f0, off e8cc5b4,
   formatted, never compiled, last in line (`nodes-queue.txt`, log
   `build/nodes-green.log`; no code changed, so a test that fails there is a finding,
   put here before it is mended). `kvasir/test/server_storage_nodes_test.cpp`: the same
   work on one node and on three; three first starts at once; two nodes on one row; three
   on one counter; a commit over two tables against another's; a node dying at each
   moment of one; a node with no majority. Not tested, for want of the freshness check
   (the cluster parts' "Rows read on demand"): a node already open does not see another's
   commit, or its new table, until a refused commit or an opening brings it. One node's DROP met by
   another's write is among them.
6. **Values from several nodes (found 2026-12-26 writing the tests of 5; written).**
   Two nodes that insert into one AUTO_INCREMENT table give out the same value, and one
   client is refused with 1213, which concurrent inserts never are in MySQL. The hidden
   row ids of a table with no primary key collide the same way, so there nearly every
   concurrent insert is refused. No duplicate is ever committed: the row's key refuses it.
   Shape: Decisions, "Values are drawn in blocks when several nodes write".
   In `build/wt-blocks` (22e728c and a design commit on it, detached, off `wt-nodes` 197d1f0) with its tests,
   formatted; its red tree `build/wt-blocks-red` (9d0a953) is the same with
   `Store::draw_values()` doing nothing and `draw_change()` finding every range absent.
   Neither has been compiled. `blocks-queue.txt` waits behind `nodes-queue.txt`; logs
   `build/blocks-red.log` and `blocks-green.log`. Change no code in either until both are
   copied over. New tests: six in `TxnStore`, four in `LedgerTables`, two in
   `TxnRangeCommit`, `TxnRangesLedgerSim.NoValueIsDrawnTwice`,
   `ExecSessionUnread.AStatementIsShortOfValuesOnce`,
   `ServerStorageNodes.TwoNodesThatInsertAtOnceBothCommit`; all must fail in the red.
   `ServerStorageNodes.ANodeAloneSkipsNoValue` passes in both: it holds what a node of one
   does today. Every table a draw can meet has its range: there are no temporary tables,
   and CREATE TABLE ... SELECT is refused (1235); whichever adds one of them draws nothing
   for a table that has none.
7. **The sweep of dead owners' records** (free of the hold; written 2026-12-26 in
   `build/wt-sweep` 5de18f2 (code 13d7c1e), off `wt-blocks` 7ab3116; red
   `build/wt-sweep-red` b7e4f83, a sweeper that never sweeps; formatted, neither
   compiled). Shape: Decisions, "When a node sweeps". There: the port's `sweep` in
   `Registers`, `AgreementRegisters` and `FakeRegisters`; `kvasir/txn/sweeper.h`;
   `server::Storage` starting it once opened, waking it at the cluster's events and
   stopping it; the cross-range notes brought into line. Its tests: nine in `Sweeper`,
   `ServerStorage.ItSweepsFromItsOpeningUntilItIsStopped` and `OneRefusedSweepsNothing`,
   `ServerStorageNodes.WhatADeadNodeLeftIsFinishedUnasked` (one replica down, the owner
   dying at each millisecond of its commit; what it shows goes to Dannan, as promised).
   `sweep-queue.txt` is started, behind `blocks-queue.txt`. In the red
   `NothingComesBeforeTheStart`, `OneStoppedLeavesNoWait`,
   `OneStoppedAsItSweepsBooksNoOther` and `OneRefusedSweepsNothing` may pass: each that
   does has its rule broken by hand once.
   Naming `too_many_ranges` to the client is done (`exec/session.cpp`, tested).

**Asked, open:** nothing. Draft 4g is answered to entry 134 (text dac7293271f004d0), no
objection. Of 132 and 133, for Kvasir: `admin.users` seeds the kit's `UserStore` once,
by the node that ran the founding act, and a node's own setting that names a removed
administrator grants nothing once the removal has reached that node. Kvasir has founded
no space and keeps no administrators yet.
The reader's push of a pending transaction record is in draft
4g as Kvasir meant it (its section 5, entry 111; Decisions, "Kvasir on draft 4g").
The coordinator was sent Kvasir's answer on entries 89 to 114 on 2026-12-26: no
objection.

**Not built until its model passes:** the change over several keys of one set
(the paper's 4.7), which is Dannan's engine-laid `transact()`. Kvasir does not call it. HOLD from Dannan,
2026-12-26 evening: the model broke the rule in four ways, one of which brings a removed
value back; nobody builds changes over several keys or several sets until the coordinator
says it has ended. It does NOT cover Kvasir's host-laid transaction record (Dannan,
through the coordinator, 2026-12-26): the cross-range code goes on, over fakes and today's
Dannan. The break found since in the model's two-round sweep
looks like a fault of its checker, which is mended; the sweep runs again and the hold stands.

**Waits on others:**
- Dannan: the transaction record's header; founding, joining, the list, its events and states;
  opening a register space with its settings; the stamped change and the strict
  read that raises the floor, for a proposer that may not vote; holds; per-set
  states; `read_handover`; the clock port; then a tag. The draft-4f line replaces
  0.16.0 as the release: no pin before its tag.
- Dagda (its draft-4f line replaces 0.9.0 as the release): `DurableStore` keeping
  the stamp floor, planned for 0.10.0, without which no commit
  reaches a disk; its store carrying formations, marks, floors and vote counts;
  objects and the head space in our domain; the commit to build against.
- The maintainer: signing and publishing 0.2.1.

**Then, behind the conformance:** the Tir Admin plugin, the merges of the branches
below, storage on a disk, `max_allowed_packet`, the SQL surface.

## Built ahead, held

- **The branches**, all on the forge as WIP:
  1. the paper on DDL that waits: written and answered (Decisions, "DDL waits
     as MySQL's does"), `TODO/2026-12-25-ddl-waits.md`. Its probe is
     `build/ddl/mdl.py`, its answers `build/ddl/mdl.log`;
  2. done, waiting for the tag: `feature/storage`, built ahead on Dannan's
     develop at 92b859af (its cancellable schedule, final in shape), tip e94a206,
     forge only. What the mend was, and its counts: COMPLETED.md, 2026-12-25.
     Owed at its gate, before the merge: the whole suite and AddressSanitizer,
     neither run since the mend, and the hosted x86-64 jobs read. Build Dannan in
     a private prefix under `/root/kvasir-work`, not in Dagda's shared one.
     `build/ahead-queue.txt [filter]` waits for a core, builds on the pin and
     runs the filter; log `build/ahead-build.log`. To force with the
     DurableStore (stage 1): a node whose opening fails throws from its
     constructor without stopping the storage, harmless while a refused opening
     has no pause booked;
  3. done, waiting for the gate: DDL that waits, its one-node step (the paper's
     step 1), on `feature/ddl-waits` (worktree `build/wt-ddl`, tip 786f860, on the forge).
     Counts: COMPLETED.md, 2026-12-25. Owed at the gate: the whole suite and ASan. The
     cluster's step comes with the cluster work. To check: whether a first statement
     that fails under autocommit=0 opens the transaction in MySQL's status flags, as it
     now does here;
  4. held behind the conformance: the Tir Admin plugin (below; design proposed in
     `TODO/2026-12-25-admin-plugin.md`). The page is the plugin in a thin shell,
     whatever name it is served under (the maintainer, 2026-12-25; the paper's "The page"). Begun: branch
     `feature/admin-api`, worktree `build/wt-admin`, off `feature/storage` at
     1fffd6b, tip 1c3d063, on the forge as WIP. First build 2026-12-25 on node-b: the
     library and `kvasir-node` compiled and linked; `server_commands_test.cpp` did not
     (three places not given their connection's entry), mended in 1c3d063. No test
     has run yet. The second build is not queued; to queue it:
     `DDL_TREE=wt-admin sh build/ddl-queue.txt '<filter>'`; its log is copied to
     `build/admin-1.log` when it ends (red lines there, not its exit code, tell).
     Written there:
     `exec::ProcessList` (the port a statement reads the connections through),
     `server::Sessions` over it, the command phase telling its entry of each
     command, and each connection's entry (`Node` owns the list, before its io
     context). Tests: `ServerSessions.*` (5),
     `ServerCommands.TheSessionsListFollowsTheCommands`,
     `ServerConnection.ItIsInTheSessionsListWhileItLives`. They were written
     with the code, so none was seen red: break each rule by hand once when they
     first run.
     Written since, the same way (tests with the code, unbuilt): an execute's Info is
     the prepared text with its values put in, and its waiting State its own
     statement's (`Session::execution`, `Statement::text` and the placeholders'
     places from the parser, `Entry::runs`; tests
     `ExecSessionPrepared.AnExecutesTextHasItsValues`,
     `ServerCommands.TheSessionsListShowsWhatAnExecuteRuns`, and the places in
     `SqlParser.Placeholders`). Known gap: a row read by its whole primary key waits
     as `statistics` in MySQL, here as "executing".
     Written too, the same way: `information_schema.PROCESSLIST` and
     `SHOW [FULL] PROCESSLIST`, over the `exec::ProcessList&` that `Session` now
     takes before its `SessionInfo` (tests: `SqlParser.ShowProcesslist`,
     `ExecSessionProcesses.*` (4),
     `ServerCommands.ASessionSeesItselfInTheProcessList`). Until Kvasir has
     grants, each shows a user its own user's connections only. Known gaps: a
     subquery naming the view that never runs gives no 1287, and joins over
     information_schema are still refused (1235).
     Next, in order: read that run; the by-hand reds; format
     (`build/fmt-admin.txt <ip> <commit>`); merge `feature/storage` in (e94a206, a missing
     return is an error: it rebuilds everything); the settings and the listener, at its
     root, tests first; the lists, each red first. The page waits for the
     `tir-admin-ui` tag that has the shell and for Dannan 0.17.0, which serves under a base,
     answers screens whose names have dots, and reads the `~` spelling of `.` and `..`.
     The reference for all of it: `../tir-admin/docs/admin-base.md`. The coordinator has
     accepted this plan.
- **Law 2 reworded** (the maintainer's "Carry it as written", relayed
  2026-12-25): in `docs/principles-and-laws.md`, with our background work named.
  Owed when that work is written: its reserved share, a documented option, never
  zero. Nothing of ours schedules background work yet.
- **Outgoing TLS names its trust** (Dannan since 0.15.0, 87575b7; its
  `docs/upgrading.md`): a client whose `ClientTls::trust` is empty is refused.
  Checked 2026-12-25: Kvasir has no outgoing client, on any branch. Owed with
  the first one (the Lugh plugin, or a cluster's address lookup or ACME): one
  shared `ClientTrust` made in the composition root, and a test that makes a
  real outgoing call.
- **Release 0.2.1 is tagged and staged** (2026-12-24, COMPLETED.md). It waits
  on the maintainer to sign and publish; nothing is deployed without their
  word. Kvasir has one place in
  line: only one script of ours waits for cores at a time.
- **Standing:** tags, version bumps, releases, package staging and deploys
  each wait for the maintainer's fresh yes. Push every commit to the forge,
  and to GitHub after a passed gate, never forced; feature WIP to the forge
  only.
- **Built, waiting for Dannan 0.16.0's tag: commits across ranges** (item 6 below; design and what is
  written: `TODO/2026-12-23-cross-range-notes.md`; record and counts:
  COMPLETED.md). Branch `feature/cross-range`, worktree `build/wt-cross`,
  WIP, last 1cfbbbb, built: 618 of 618 and 5018 of 5018, on Dannan
  develop 9cfb925a in a prefix with `-DKVASIR_DANNAN_VERSION=0.16.0`.
  Scripts (`J` is the cores claimed): `J=1 sh build/crossrange-build.txt
  <ip> [dannan-sha]` builds all, Dannan too, and runs the whole suite;
  `J=1 sh build/crossrange-one.txt <ip> '<filter>'` needs that tree there
  already.
  After the tag: the CMake default, CI and packaging moved to it, the gate,
  and the merge to develop. No server code uses `kvasir/txn`'s range classes
  yet, so the root's `txn_sweep` timer is not of this branch: "Resume here", item 7.
- **The Tir Admin plugin**: its state is item 4 above. It
  needs an admin API in the node, on Dannan's admin kit (`dannan/admin`, on
  its develop; 0.16.0, untagged), which serves the common routes and
  `/api/v1/dannan/*`, and tir-admin-ui 0.1.7. Lugh is optional: the kit's own
  token verifier serves without it. Kvasir's own resources start read-only
  (sessions, databases and tables, variables, statistics); scopes
  `kvasir:read`, `kvasir:<area>.write`, `kvasir:admin`. The contract is
  `../tir-admin/docs/admin-api.md`, version 1. Tir Admin (2026-12-24): pin
  tir-admin-ui 0.1.7 and contract 1, the scopes fit; `kvasir:admin` is to
  include every other Kvasir scope, applied by the service, and
  `kvasir:<area>.read` keeps apart what `kvasir:read` should not show (statement
  text in session lists, table contents). The library brings the overview and
  the Dannan screens. The username and password sign-on the maintainer asked
  for on 2026-11-20 is built once, in Dannan's admin kit, in 0.16.0 (the
  maintainer's ruling, 2026-12-23, relayed by the coordinator): never written
  here. It is on Dannan's develop (c9ec9fd3, develop ae377fd7, its hosted
  run green; its word, 2026-12-24): `admin::PasswordSignOn`
  (`dannan/admin/sign_on.h`; POST and DELETE /session, a session token taken by
  the Api's verifier), `admin::UserStore` and `users_from` over `admin.users`,
  `admin::FirstOf` for several verifiers, `dannan-admin user`; the guide is its
  `docs/guide/admin.md`. The plugin takes it from the start.
- **Step 2b, storage**
  (the maintainer, 2026-12-24; Decisions, "Storage next").
  The design is written (proposed): `TODO/2026-12-24-storage-design.md`. It
  is built on Dagda's `feature/dannan-0160`, pinned, from its shared prefix
  (below).
  Branch `feature/storage` (off feature/cross-range), worktree
  `build/wt-storage`, WIP on the forge, all pushed. What is written, and its counts:
  COMPLETED.md, "Storage stage 1 over memory".

  Next, in order:
  1. the storage rules are closed (accepted by the coordinator, 2026-12-24):
     82 of 84 seen red, 63 retired, 75 with nothing to show;
     `TODO/2026-12-24-storage-rules.md` on the branch. The whole suite and the
     AddressSanitizer build (rule 83) are due at the gate that carries this
     branch;
  2. waits left behind until their deadline: Dannan's agreements leave theirs
     (`Agreement::Run::arm_watch`; with Dannan, through the coordinator), and
     so does our `LedgerCommits::send`, whose schedule cannot be cancelled
     either. On a clock that holds its waits, one that outlives the io context
     crashes (seen with Dannan's). `MysqlClientTimeStands::going()` moves time
     past them. Ours has its tests, red until the mend:
     `LedgerCommits.AnAnswerLeavesNoWaitForTheDeadline` and
     `StoppingLeavesNoWaitToReadAgain`. The mend comes with the repin on Dannan
     0.16.0, whose shape is ruled (the coordinator, 2026-12-24): the schedule
     books the task and returns a function that cancels the booking. That drops
     the task and all it holds, never runs it, and is safe from any thread,
     after the task ran, or twice; an empty return is not allowed. Agreement
     cancels a run's wait at its finish and all of them at stop(). Ours:
     - the shape is Dannan's `contract::Schedule`, returning `contract::Cancel`
       (the coordinator, 2026-12-25), so our four `Schedule` types go and it is
       used in their place: `server::Storage` (which hands it to Agreement),
       `LedgerCommits`, `RangeProposer` (its window), `catalog::Opening` (its
       pause). Each keeps the cancel and calls it at its end or at stop(). Each
       has a forced test, red first, that the fake schedule holds no live entry
       after stop() (the coordinator, 2026-12-25): `LedgerCommits` has its own;
       `RangeProposer`, `catalog::Opening` and `server::Storage` as a whole
       need theirs;
     - providers to return a cancel: `storage_parts()` below, and in the tests
       the lambdas and helpers in `ranges_ledger_world.h`,
       `txn_commit_sim_test.cpp`, `txn_ledger_commits_test.cpp`,
       `catalog_opening_test.cpp` and `server_storage_test.cpp`. Our
       WorkerPoolConfig uses set no schedule, and nothing of ours overrides
       `dannan::Time`: nothing to change there. The simulator's
       `World::after()` drops the handle its `schedule()` returns, so providers
       over it use `schedule()` and `cancel()`;
     - `storage_parts()` in `node.cpp` builds it on `TimeWait`, returning its
       `cancel()`. Today that does not stop a task already posted when its time
       came; Dannan closes it in 0.16.0 with its own test, so no cover here;
     - then the step in `going()` comes out, and the test shows it is not needed;
  3. on Dagda 0.10.0's floors: `DurableStore` under `server::Storage`, with the
     vote (the design's "Opening"), first over Dannan's simulated disk; the kill
     schedules cut the power at each disk operation of a commit, CREATE TABLE
     and DROP DATABASE among them; then one real SIGKILL of `kvasir-node`.
  Open, not stage 1: a refused DROP DATABASE run again can miss a table
  another node made (the design, "The ranges adapter"). GCC 14 warns of an
  impossible memcmp length in `Range`'s `<=>` (`-Wstringop-overread`):
  believed false, not silenced.
  To ask the maintainer after storage, in one round, blocking nothing:
  - does the design's rule on another node's just-answered commit stand, given
    the capability principle? (a cure's cost per snapshot is worked out first);
  - 1180 for a commit whose outcome is unknown, and for one too wide
    (recommended: as built).

  **Waits on Dagda** (found by reading, 2026-12-24; told to Dagda and the
  coordinator): its `DurableStore` does not override Dannan 0.16.0's
  `AcceptorStore::keeps_stamp_floor()`, false by default, and Dannan refuses a
  stamped change unless every replica's store keeps the floor. Every commit
  here is one, so none could be made over it as pinned. Answered the same day:
  it comes in Dagda 0.10.0, its first on Dannan 0.16.0 (Decisions, "The disk
  waits for Dagda 0.10.0"). Until Dagda sends a commit that keeps the floors,
  the one-node composition is written over `MemoryStore`, which keeps them,
  taking its `AcceptorStore` as given (`server/storage.h`, on the branch
  with `server_storage_test.cpp`, its 3 tests passed 2026-12-24); the DurableStore and the kill schedules follow. Its failing
  test ran and went to Dagda on 2026-12-24
  (`build/next/dagda/stamped_change_test.cpp`; again by
  `sh build/dagda-red-any.txt`): the control over MemoryStore green, both
  DurableStore cases red for the missing floor. The third stops at its first
  commit, so what it asks of a power cut is not yet shown.

  **Dagda's repin on Dannan 0.16.0 is green** (the coordinator, 2026-12-25): 6c77b6dac on its
  `feature/dannan-0160`, on Dannan develop 2cede831, 1727 of 1730 with 3 skipped.
  A branch commit, to build ahead on in a private prefix. It does NOT let us commit
  to a disk: read there, `dagda/agree/durable_store.cpp:201` still refuses a slot with
  a stamp floor, so stage 1 waits for 0.10.0 as before. For when we link it:
  - an unfounded register space can read as finished and empty (`at.generation` 1
    or 0 is the sign) until Dagda's 88cefefc3, in 0.9.0. For us that would open a node
    as an empty database: an opening over such a space must fail, with its own test;
  - a converged read does not name the members it did not hear until 5f0d17deb, also
    in 0.9.0;
  - a missing return is an error in every build: on `feature/storage`, not yet built
    there. `contract::Schedule` and `Time::after` return `contract::Cancel`.
  Dagda posts the path of the new shared install on the board; the one below is older.

  Dagda's shared prefix is in (its word,
  2026-12-24) on node-a, node-b, node-c and node-e, read only, at
  `/root/dagda-0160/dagda-prefix/usr` (feature/dannan-0160 c32134309, on
  Dannan develop 5ad4c7ea in `/root/dagda-0160/prefix/usr`; the version still
  says 0.8.6; its whole suite passes on that commit, 1652 of 1655 with its three known
  skips, by its word of 2026-12-24). Dagda says
  before it changes. Its Dannan installs the same files as 9cfb925a, one
  record commit earlier, so the branch's build script uses it already.
  The server still commits to its own memory: it must move onto the range
  classes in `kvasir/txn` with `dagda::agree::DurableStore` beneath them. In
  order: (1) the design, then one node that commits to disk and recovers its
  tables and rows after a kill mid-commit, the kill test first; (2) folding
  older data out of the register into objects; (3) `persisted` accepted by
  `--ack-level`, with the docs. Read: Dagda develop's
  `docs/guide/agreement.md` (`git -C ../dagda show develop:<path>`; its code
  is checked out at develop in `../dagda/build/wt-retry`, read only), and
  item 5.
- **Runs on the build machines watch their claim** (2026-12-24): the scheduler
  asks a claim to yield to a priority session and clears it two minutes later,
  and a session waiting on a background job never sees the request. Two runs
  went on over cores given to others that way. `build/held.sh` runs a command
  on a machine and, asked to yield or its claim gone, stops it and releases.
  Its first form took the word "yields" in our own job text for a request, and
  the mutant queue took and gave back cores 132 times; it now matches the
  board's marker alone, and the queue stops after three stops with nothing done.
  It looks the machine up in `claim-board config`, whose form changed on
  2026-12-24 (a secondary address at the end); mended.
  The board gives a session one place in line, and a second wait replaces the
  first: every script waits through `lockf -k build/board-wait.lock`.
- Dagda 0.9.0 is one-way (custody v2, unreadable by 0.8.x), 0.10.0 a second.
- **Dannan's mend of `txn_sweep` is on its develop** (455e77b4, develop at
  b7c66b27; Dannan's word, 2026-12-24: 2832 of 2832 on a Pi, its hosted run
  still going, not tagged): with a replica down
  every slot's records are finished first, and the forgetting is a second
  pass, each forget bounded. `whole` stays false and `left` still counts names
  while a replica is away, by design: tests and the root's timer go by records
  finished, not `whole`, then. To do on `feature/cross-range`: a prefix of
  b7c66b27 or later, and a sweep with a replica down tested over several
  slots.
- **Dannan says how a transaction ended, by type** (develop 7b9d70c9, record
  1ab83ebc, its word 2026-12-24: 3120 of 3120; not tagged): `TxnOutcome::ended`
  is none, refused, aborted, unreached or unknown, with the acceptors that
  accepted, refused or were silent. To do on `feature/cross-range`, on a
  prefix of that commit or later: `CrossRangeCommitter` tells contention (a deadlock to
  the client, who tries again) from a cluster out of reach, which it answers
  as `refused` alike today. A commit in one range is a single change, whose
  `ended` stays none, so it gains nothing from this.
- **Answered by Dannan:** 0.16.0's MemoryStore answers `keeps_stamp_floor()`
  true. 0.16.0 is still open: no pin on it yet.
- **For the maintainer's next round of questions, blocking nothing:** the
  design ("Time") accepts that a transaction may not see another session's
  commit answered milliseconds earlier on another node. The capability
  principle came later, and one MySQL server never does this. Does the design's
  rule stand? Work out what a cure costs each snapshot before asking.
- Kvasir runs no collector of its own; Dagda's runs always (Dagda's rule).
- Found, for later:
  - Index hints and SQL_BIG_RESULT are refused with 1064.
  - `b IN (SELECT '...' HAVING 1)` compares as DOUBLE in MySQL and exactly
    here.
  - `0.5` written with its 0 counts as a whole word in a sum.
  - MySQL drops an introducer in an error's text when it stands beside an
    unmarked string.
  - Arithmetic with a bare NULL is as long as its other operand
    (`build/p29.out`).
  - A WHERE that picks one row by its key is not used to keep that row
    (`SELECT DISTINCT ... WHERE id = 1`).
  - DATE BETWEEN 'abc' AND 'abd' is 0 with warning 1292 in MySQL.
  - IFNULL(NULL, '1x') does not warn.
  - FOR UPDATE on information_schema is 1142 in MySQL.
  - `SELECT ... INTO @x` is not in the grammar.
- Never probe SET PERSIST or SET GLOBAL on the reference server. Record again
  before believing a changed line (it once answered 1146 where it answers
  1109). When probing a collation, state COLLATE on every operand.

- A merged derived table's constant items are constants to the outer query
  (found 2026-12-11; `build/p15.out`, `p16.out`): `SELECT MAX(x), x FROM
  (SELECT 1 x FROM t) q` is no 1140, x stays NOT NULL and is 1 even of no rows,
  through nesting and joins (NULL where an outer join finds nothing). One that
  is materialised (no FROM, LIMIT) is 1140 as now. Kvasir refuses them all.
- **For the repin, from Dannan's notes before 0.15.0 was tagged** (Dannan,
  2026-12-11): TxnId begins with the begin stamp, and a hosted resolver is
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
- **Lugh** 0.8.0 is on apt for arm64 and amd64, with lugh-dev and
  lugh-topics-dev (2026-12-11). Item 3 (`ApiClient::verify_app_password`),
  with Kvasir's contract as given 2026-12-07, comes after its P8.1, beside
  item 2.
- **Dagda**: link 0.8.5 or later, over fresh stores only, and never 0.8.4
  (on apt for amd64 by accident, the coordinator, 2026-12-11).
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

Items 1 to 3 (Dannan 0.15.0, IoC, P0 crypto) are done: COMPLETED.md, 2026-12-10
and 2026-12-22. The order now is "Resume here" (2026-12-26); the numbers are kept because
other text cites them.

4. **SQL, while the store and cluster wait**: the list under "Resume here",
   other character sets by demand; then the recorded differences (a character past
   U+FFFF in a name; index hints); coverage's
   last lines.
5. **Step 2b: each node's state in Dagda** (in hand: "Resume here"; built on
   `dagda::agree::DurableStore`, merged after Dagda 0.10.0's tag).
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
   Dagda's interim rule until 0.10.0 (the coordinator, 2026-12-23): its
   collector cannot see a reference held in a Dannan agreement register, so
   every Dagda object a range's register names (a manifest above all) is
   also named from a Dagda register or head space, or kept claimed while it
   is named. "manifest/<range>" in the head space meets it; nothing else
   may be named from a register only. From 0.9.0, releasing every claim on
   an object only a register names frees it. In 0.10.0 agreement spaces
   become claim spaces: claim before the commit, and a reader port that
   answers Dagda's audit.
   Splits: a Dagda register key written from more than one node can come out of
   a split conflicted, and "manifest/<range>" is one, as whichever node folds
   writes it. The rules are under Decisions, "Dagda 0.9.0 is held". Folding
   (stage 2) reads the siblings and settles them by the manifest the range's
   agreement register names; Dagda's keep-both draft 2 says how. Asked of
   Dagda, and a requirement in its design: every sibling's references count as
   held. Still to decide: whether the head space asks for a majority.
6. **Commits across ranges**, built on Dannan develop and shipped on Dannan
   0.16.0 (Decisions, 2026-12-23): `txn_begin()`, each range's proposer
   laying and resolving its own intents, `Transaction::commit(slots, after,
   resolver)`, `txn_state(at)` for a snapshot read that meets an intent,
   `txn_finish()` and `txn_sweep()` with Kvasir's resolver (design at
   `../dannan/TODO/2026-11-29-atomic-commit.md`, the guide's
   `docs/guide/transactions.md`; shape confirmed 2026-12-10). The draft
   design is `TODO/2026-12-23-cross-range-notes.md`. Dannan 0.16.0 brings
   the snapshot's floor raise; a stamped plain change is asked of the
   coordinator (else every commit takes the stepwise path, or waits: the
   maintainer's choice); the 256-part cap is a shared ask, refused past
   with a stated reason meanwhile. Branch
   `feature/cross-range`, Dannan develop (df8e2ae1 or later) built into a
   prefix on a build node; merged to develop only after 0.16.0's tag. The
   design note comes first: how every commit, one range's too, takes a
   stamp so a snapshot orders it (`raise_stamp`; 0 on a lay, the commit
   stamp on a resolve; the highest `Outcome::stamp_floor` as `after`), and
   that stamps order only what one transaction follows (overwrites, reads
   under its lock, or guards), never real time; it holds only where every
   replica publishes `stamps_advert` and its store `keeps_stamp_floor()`.
   Until it lands such a transaction is refused (1235).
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

## Gaps under the capability principle (audit, 2026-12-22)

The reference is MySQL 8.4. Each gap is a defect, not a choice, and goes
to the coordinator with its cause and layer before any fix.
- A range is one register value, so its rows are bound by Dannan's value
  limit (Dannan: large values in pieces).
- One agreement request at a time per space caps commits near one a sync
  (Dannan: slots run at once).
- Memory only, `ephemeral` only (Dagda's DurableStore).
- Transactions across ranges refused, 1235 (Kvasir, on Dannan 0.16.0's
  stamped transactions; item 6, in hand).
- SET GLOBAL and SET PERSIST refused (Kvasir: settings the cluster shares,
  kept in Dagda).
- Kvasir's own, until now "by demand": grants and users; BIT, ENUM, SET,
  JSON and spatial types; full-text and spatial indexes; other character
  sets; named time zones; cursors; several statements in a query;
  compression; GROUP_CONCAT, JSON aggregates, WITH ROLLUP; CAST AS YEAR;
  non-strict storing; index hints and SQL_BIG_RESULT; an intermediate
  DECIMAL past 65 digits (1690 where MySQL keeps it).
- Not caps: the bounds before sign-in (user and database 256 bytes, an
  authentication answer 1024) are above MySQL's own.

## Decisions

The maintainer's, on the date given; relayed ones say who relayed them.

### Conform to the cluster design first (2026-12-26, relayed by the coordinator)

The maintainer lifted the build stop and set the order: conform to the new
Dannan and Dagda structure, all else behind it. This replaces "Admin first
please" of the day before. "Build stable parts, model 4.7": the rule for a change
over several keys waits for its model.

### Kvasir in the cluster model (2026-12-25 and 26)

The maintainer's rules, relayed: a node alone is never unworkable for that; a
disconnected node refuses only what must have a majority; other writes merge
later; no needless round trip; nothing needs all members. What they mean here:

- Standard tables stay decided, for every WHERE. A mergeable table is declared at
  CREATE, per table, never by default. "Answered now, decided later" is a queue
  held on Kvasir's disk, then an ordinary decided operation.
- Accepting a name now and confirming it later is for named things, never for a
  value in a standard table's UNIQUE or PRIMARY KEY.
- Databases, users, roles, standard tables and views get a random identity when
  made, so two made apart under one name never merge. A mergeable table's name is
  the thing itself.
- Tables on default settings share one register table, since a list step for each
  CREATE would cost the whole cluster. A table with its own replica count or
  spread has its own; moving a table between them is Kvasir's work.
- Founding is an explicit act: the operator runs it once, on one node too, and the
  Debian package never does, since a lost mount looks like a first start. A node
  upgraded from 0.2.x waits for it; the release notes and guide must say so.
- One standing hold for the whole system. No leases. Clusters founded apart are
  not merged: export and import between them is Kvasir's to build and test.
- `change_pending` gets no retry in Kvasir (2026-12-26, in place of
  trying it again until the statement's deadline). Why: only a register that
  holds an intent of Dannan's own change over several sets tells it, and Kvasir's
  wide commits lay theirs in their own values. To be looked at again if Kvasir ever
  asks Dannan for such a change. A refusal's reason goes to the client in 1180's text;
  no kinds of reason are told apart until something acts on them (a space ended, not
  founded: the map's items 4 and 5).

### A commit the cluster could not take (2026-12-26, Kvasir's own)

- The port names a refusal (`Registers::Refusal`), and the committers, the ledger
  and the commits port answer it `unavailable`, apart from `refused`: nothing took
  effect and no rival won. The commit is rolled back at once, without a read of its
  rows, so its locks go although no majority is there to read them from. The client
  gets 1180 saying it was rolled back, never 1213: 1213 tells it to run the
  transaction again, which without a majority is refused again for ever.
- What decides it: Kvasir's changes never decline, and a rival's verdict comes only
  inside a committed change's result; so "not committed, not unknown" is always the
  cluster or this node. Any committed lay with a verdict other than laid makes the
  commit `refused`; otherwise a lay lost, or of unknown end (it is aborted), makes it
  `unavailable`. At the decide `TxnEnded::aborted` is `refused`, any other ending
  not committed and not unknown is `unavailable`. An id absent from a strict read
  after an unknown stamped change is `unavailable`; damaged stays unknown. A stopped
  node goes on answering `refused`.
- Red first, over the fake; which of Dannan's answers is which name is the
  adapter's alone, so its new contract changes one file.

### Kvasir on draft 4f (2026-12-26, Kvasir's own, proposed)

- The catalog has a register table of its own, held by all who store: DDL then works
  exactly when the member list can change, and any node cut off and restarted has the
  definitions and users. Cost: a DDL statement writes to every node.
- Only CREATE TABLE, TRUNCATE and a split make a range. Today `commit_change` reads an
  absent register as a range with no rows; after a set is re-formed with a loss,
  acknowledged rows would read as an empty table and be written over. Absent and named
  by the catalog: lost, refused by name. Absent and not named: 1146.
- A node's opening makes the catalog when it finds none, then reads it again whatever
  it was answered: another node may have made it first, or the answer been lost, and
  only the read says what is there. This stands until Dannan tells founding; from
  then a missing catalog in a founded cluster is a loss and is refused.
- A range ended is absent to a snapshot older than its end too: its rows went with
  it. An error is right there; empty rows would be a wrong answer.
- CREATE and DROP TABLE on default settings are one commit over the catalog and the
  table's range, so a crash leaves nothing over. A table with its own register table
  goes through a `making` or `removing` row, since its birth is in no transaction.
- A current read stays refused when cut off; only a session that opted in reads what
  the node holds (ruling 25).
- 1297 for a refusal that passes by itself, 1296 for one that needs a person; to be
  checked in the 8.4 error reference before either is written.

### Random identities, their shape (2026-12-26, Kvasir's own; written, not run)

- A table's identity is a 128-bit value type in `kvasir/txn` (ordered, made from a
  small number too, so the catalog stays 0 and tests keep their literals), in place
  of `uint64_t` in the Store, Ledger, `Home`, the codec, `Opening` and the session.
- `Catalog` is given a function that gives a new identity, through its constructor;
  the node draws it from the `Entropy` the root hands it, tests from a counting
  fake whose copies count together, so that no two nodes of a test give one
  identity. Why: the IoC check forbids randomness outside the root.
- The id counter and the unique name for an id (`id_name`) go. Settling a commit of
  unknown end learnt from that name whether its table was made or dropped; it learns
  it from the table's range header instead: made if the range is there, dropped if
  absent. So the settling read names the tables a commit makes and drops, and
  `Agreed::absent` is handed to `Store::settle`. Why: only that commit can make a
  range under a random identity, so the header is the truth itself, and works when
  the table has no rows.
- A range is named by its table's identity in hex; its slot comes from the
  identity's low bits. A range's own identity is added with splits.
- A database's row holds its identity from now, given at CREATE and kept by ALTER,
  before anything is on a disk, though nothing reads it yet.
- `CatalogCatalog.AnIdAlreadyHeldIsPassedOver` tests the counter that goes: it is
  rewritten for what replaces it (two tables made at once have two identities), not
  removed.

### Kvasir on draft 4g (2026-12-26, Kvasir's own, sent to the coordinator)

- No objection to the removal of the engine's `read_at` and `stamp_floor()`, on the
  file whose sha256 begins 6cbc000e. Why: Kvasir's row versions lie in the range's
  own value, and `SnapshotReader` already reads the present value while raising the
  floor to its snapshot, then picks versions itself. That is `read_raising`. Judged
  from the code and the draft; nothing has run against contract 2.
- One condition: asking a pending transaction record's state with a snapshot leaves
  it decided that it commits only above that snapshot, and its commit stamp is above
  the floors its lays were told. Why: a lay made before the reader came was told a
  lower floor, so without the push its commit could appear inside a snapshot already
  read. Draft 4g calls the record a write-once verdict and does not name the push.
- One transaction may name registers in any slots of any spaces (draft 4g), so a DDL
  commit may cover the catalog, the default tables and a table with its own replica
  count. The sweep must end before a space that holds lays, or the record, is ended.
- Entries 89 to 114 (the file whose sha256 begins bfea9e73): no objection, no
  condition; the push is in the text. "Above the floors its lays were told" is met by
  `after`, which Kvasir's coordinator raises to the highest floor a lay answered.
- `no_entry` for Kvasir's one fixed domain means waiting: a client gets 1297 with the
  reason by name, the admin API 503, and the opening goes on at the event that tells
  the identity has arrived. Never an absent range, which would make a second catalog,
  nor a lost table (1812). Owed with the adapter over contract 2, red first.
- Administrators are to be kept as cluster data, in the merged space Dagda's adapter
  gives the kit's `UserStore`, break-glass staying on the node (told to the
  coordinator). Why: `admin.users` is a node's configuration, so who may sign in would
  differ from node to node. MySQL accounts and grants stay in Kvasir's own tables.
- Any end of a wait after a change was sent is `timed_out` with `not_known`, a
  shutdown's too: the adapter answers `unknown` for it, and `refused` or `unavailable`
  only where nothing was sent.
- Kvasir's own work, not the engine's: how long versions are kept for open
  snapshots, and a snapshot recent enough to hold what other nodes have acknowledged.

Entries 115 to 119 (the seventh pass, 2026-12-26): no objection. A condition on a
register's count read before `set_reformed` is void; none of Kvasir's rests on one,
since a row is compared by its commit's stamp, and a new formation's floor is above any
stamp a lost seat could have given out (4g, 4.7).

Removing an administrator is final (the maintainer, 2026-12-26 18:05Z, through the
coordinator). Each is one record under a random id; a removal marker beats any later edit
of that id, and Dagda keeps the marker for good; adding the person again makes a new id.
Other edits stay later-write-wins. Why it matters: an edit made on a cut-off side must
not bring back somebody who was removed. Nothing of it is Kvasir's to build.

"Removal stops it" (the maintainer, 2026-12-26 about 18:48Z, through the coordinator): a
node's settings never let in an administrator, token or credential that the node's copy of
the cluster data shows as removed; an operator who needs break-glass puts a new one in the
file. A node cut off honours its own setting until the removal reaches it. For Kvasir:
`admin.users`, when it seeds the kit's `UserStore`, is checked against the removals at
every sign-in, red test first, with the kit's adapter. Seeding is done once, by the node
that ran the founding act (4g, entry 132, being added); Kvasir has no older record of
administrators to carry over.

A space's options are fixed when it is founded (Dagda, 2026-12-26, from its code, not run):
the administrators' space must name `tombstone_wins`, `TombstonePolicy::never` and
`ConcurrentRule::later_write_wins` at its founding, the last because the default is
`keep_both`. Kvasir has founded none, so nothing is carried over; to be checked when the
kit's adapter is linked.

A set opened with no store carries its loss mark for good, the loss unknown, on every
decided answer and in the list of names (4g, entry 130). `lost()` reads it there at any
start, so a late starter never makes an empty catalog over a lost one. Red test with the
adapter over contract 2.

### Refusals by name, their shape (2026-12-26, Kvasir's own; written, not run)

- The reason goes along as text beside the answer: a field `why` in
  `RangeCommitter::Told`, a last parameter `std::string why` in what `begin`, the
  proposer, the wide committer, the ledger and `Commits` tell. Why not as kinds:
  nothing acts on one before the map's items 4 and 5.
- The session's 1180 ends with it in brackets, cut at 200 bytes, since MySQL holds a
  message to 512. With no reason the text is as it was.
- Only an unavailable commit carries one. A refused one is MySQL's 1213, whose text is
  MySQL's. Over several ranges it is the first lay lost, in the ranges' order.
- A commit of unknown end that a strict read does not find keeps the reason its change
  was given, not the read's.

### A node's start, its shape (2026-12-26, Kvasir's own; written, not built)

- `Opening` reads the catalog alone, and the node then listens. A table is read when a
  statement first needs its rows. Why: one lost or unreachable range must not keep the
  node from serving the others, and a start must not cost the size of the data.
- The store is told which defined tables it has not read. Today it takes a table it
  does not hold for an empty one and makes it silently, so an unread table must be
  marked, and never be reached as empty.
- A statement that meets one is undone and run again once the table is read, as it is
  for a lock or a commit: a third kind of wait beside `LockWaitNeeded` and
  `CommitNeeded`. Those who ask at once share one read. The wait has a deadline.
- A table that cannot be had fails that statement alone, by name. Proposed, each still
  to be checked in the 8.4 error reference: 1812 (tablespace is missing) for lost rows,
  1297 (temporary error, with the reason) for no majority or the deadline. Kvasir does
  not take "not found" for "no rows".
- A table read late is readable by a snapshot taken before the read. Today
  `Store::open_table` stamps it as made at that moment, which would refuse a REPEATABLE
  READ transaction its second table with 1412. Limit until the snapshot reads: with
  several nodes, such a read may show another node's commit newer than the snapshot.
- DROP TABLE needs no rows, so it does not read the table. SHOW CREATE TABLE does, for
  its AUTO_INCREMENT. To check while writing: information_schema, and
  `LedgerCommits`' settle.
- The store itself refuses to touch the rows, names or counters of a table marked
  unread, by an exception that names the table; the session undoes the statement and
  passes it on. Why there and not at the session's lookups of a table: there are many
  of those, and one forgotten would read an unread table as empty. Only a table marked
  so is refused: one the store has never heard of behaves as before.
- The reader of tables is a port among the node's services, its adapter shaped as
  `LedgerCommits` is: on the ledger's executor, one read shared, tried again after a
  pause, a deadline, stopped before the ledger goes, the answer posted to the client's
  executor. `Opening` keeps the catalog, its making, and the refusal of a damaged
  definition; its tests on reading every table become the reader's, none deleted.
- Names: `Store::mark_unread`, `is_unread`, the exception `TableUnread`; the port
  `txn::Tables` (`tables.h`; answers `read`, `lost`, `unavailable` with why) and its
  adapter `LedgerTables` (`ledger_tables.{h,cpp}`). `open_table` fills only a table
  still marked, stamped 0, and says whether it did, under one lock: a table dropped
  while its read is out must not come back. The catalog is marked too until it is read.
- The deadline is each asker's own, since one who joins late would otherwise inherit a
  spent one. The limit of 16 reads at once moves from `Opening` to the reader, so that
  many clients at a fresh node do not ask for every table together.
- The session needs no third exception type: every place that writes undoes its
  statement on any exception already, so `TableUnread` goes through it as it is, once
  the diagnostics are put back as for a lock wait.
- The kill-schedule tests that count a table's rows after a restart must read it first:
  an unread table counts none, and two such would agree about nothing.
- Running a statement again repeats no effect: SET computes every value before it
  assigns one, and LAST_INSERT_ID is written only by an INSERT that succeeded. A test
  keeps it so (`SET @n = @n + 1, @m = (SELECT ...)` on an unread table counts once).
- The connection: `CommandStep::reading` beside `committing`, `CommandPhase::table_needed()`
  and `table_answered()`; `Tables&` joins the node's services beside the commits. The
  error names the table, looked up in the catalog by its identity.
- A reader that is stopped tells whoever waits, `unavailable`, where a stopped opening
  tells nobody: a statement is waiting for the one, and only the node for the other.
- The catalog is marked unread as the opening begins, and stays so when it cannot be
  read: looked at too soon it throws, never shows an empty catalog.
- A `TableUnread` never passes a commit already handed over: SET computes every value
  before it assigns one, and every other statement that commits first ends there. So
  `execute_whole` treats it as it does a lock wait.
- The errors' words: 1812 "Tablespace is missing for table `d`.`t`."; 1297 "Got
  temporary error 1 'the rows of `d`.`t` cannot be read now (<why>)' from Kvasir". Both
  numbers and SQLSTATEs are still to be checked in the 8.4 error reference.
- A catalog that cannot be read still refuses the start, until a cut-off member can
  read it from its own disk (Dannan's and Dagda's 4f line).

### A set re-formed, its shape (2026-12-26, Kvasir's own; written, not run)

What Kvasir does at `set_reformed`: the rows it holds from that set may include some
the cluster has lost, so none of them may be served or built on.

- `Store::forget_table`: what is held of a table goes (rows, versions, names, counters),
  and it is marked unread, so the next statement that needs it reads it again, as at a
  start. No second way of reading is made.
- Every open transaction that used the table is refused with 1213, one that only read
  it without a lock too, since what it saw may be gone. So the store notes the
  tables each transaction has read; today it knows only those it holds locks in.
- It is refused at its next use of that table as well as at COMMIT, and rolled back
  whole. Why not only at COMMIT, as the map says: under REPEATABLE READ it would
  otherwise read the table again and be shown two states of it in one transaction.
- A commit already handed over is left to its decision: the register checks the stamps
  it expected. When it ends, its writes to a forgotten table are left out of memory
  and the table is forgotten again. Why: a read made before the decision may already
  have filled the table without that commit, and an acknowledged row would be missing.
- So a read is of one marking. A table is marked with a number, `open_table` is given the
  number its read began under, and fills nothing when the table was marked again since;
  `LedgerTables` then reads again. Without it a read begun before the re-form could put
  the lost rows back.
- The words: at the next use it is MySQL's own deadlock message, at COMMIT the one for
  a changed table definition, since the store's commit says only that it was refused.
  Both are 1213, which is what a client acts on.
- Not covered: a transaction that only read the lost set, wrote elsewhere, and was
  handed over just before the event may still commit.
- The event is acted on as it is delivered, on the storage's executor. Dannan delivers it
  before the first decided answer of the new formation, so nothing newer is dropped.
- The tables concerned are those whose range is in the slot the event names.

The events' port (2026-12-26; written, not run):

- One call, `subscribe(told)`, returning what ends it; an event is a slot whose set was
  re-formed (`std::optional<Slot>`), or none for "any of them may have changed", which is what `founded_over`
  and `some_may_be_missed` both come to. No acknowledgement: Dannan delivers on the
  subscriber's executor before the first answer of the new formation (its contract 2),
  so the event is acted on when the call returns.
- `server::Storage` subscribes before it opens and ends it in `stop()`. It forgets each
  of `Store::tables()` whose `home()` is in the slot, or all of them. No class for it.

The catalog read again (2026-12-26; written, not run; it replaces what stood here,
that `LedgerTables` must not read the catalog and `Opening` runs again):

- `LedgerTables` is handed a function that is shown what was read of a table before the
  store is opened on it, under a marking that still stands. For the catalog it marks
  unread every table defined there that the store does not hold, and once it is open
  drops those held that it no longer defines. Which are held is asked before the
  opening, and they are dropped only if `open_table` said yes. Asked after, a table
  this node made meanwhile would be missing from the older read and be dropped; dropped
  before a no, likewise, and a dropped table reads as empty. A yes means the marking
  stood throughout, and every commit that wrote the forgotten catalog marks it again as
  it ends. The catalog itself is never dropped. So the tables are marked before any
  statement sees their definitions, and a catalog to be read again goes the way of any
  table: asked for by the statement that needs it, with the same deadline, pauses and
  answers. `Opening` stays for a start only, and uses the same function.
- Why not `Opening` again: a second reader, with its own tries, would have to be woken
  by whoever met the unread catalog, and gives up after 30.
- When only the catalog's set was re-formed, rows held of other sets stay.
- A running node never makes a catalog: an absent one is `lost`. Only a start makes one.
- A definition that cannot be read answers `lost`; the catalog stays unread.
- `Opening` ignores `open_table`'s false today: forgotten while it was read, it is to
  read again at once.
- An unread catalog must be waited for wherever a session looks in it. Found by reading,
  not handled today: COM_STMT_PREPARE, COM_INIT_DB and a connection that names a
  database (`CommandPhase::prepare`, `receive`; `connection.cpp`, the USE at sign-in),
  where `TableUnread` would pass every catch; and `Session::table_not_read`, which looks
  the table's name up in the catalog and would throw it again. Each needs its red test.
- The function in code (settled 2026-12-26): it does the opening itself, given the
  table, the marking and what was read, and answers opened, not under this marking, or
  damaged and why. The catalog's is a free function in `catalog`, used by `Opening` and
  by `server::Storage`, which gives every other table to `Store::open_table`. One that
  only looked first could not drop after the yes. The client is told why; `Storage`
  logs a damaged catalog.
- `table_not_read` names the catalog without looking in it: 1297 "Got temporary error 1
  'the catalog cannot be read now (why)' from Kvasir" when it is unavailable, and 1812
  for `mysql`.`tables` when it is lost, the table MySQL keeps its own definitions in.
- A table whose maker is still finishing (found by reading, 2026-12-26). The catalog
  read again can come before the commit of a CREATE TABLE is finished here, in two ways.
  It defines the table, which is marked unread, and the finish then puts the commit's
  own rows beside what the range is read to hold. Or it does not define it yet, though
  a counter already holds it here, so it is dropped; the finish leaves the writes out
  and makes the table, which is then served as an empty one. So in the store: a table a
  commit makes, that is marked unread or whose writes were left out of that commit, is
  left unread with nothing held, and is read from its range. Two red tests in
  `TxnStore`, before `open_catalog`.
- `Opening` no longer needs the `Catalog`: `open_catalog` decodes what was read. An
  absence read under an old marking makes no catalog; it is read again. A read that was
  forgotten uses up none of the opening's tries, as nothing failed.
- A connection is signed in once the client has been told so, not while the database
  it named waits to be looked for: nothing of that step is sent before the catalog is
  read, since an OK could not be taken back.
- A made table that is unread or was refused to its maker stays unread at the commit's
  end, decided where the change is applied and not where the writes are left out: a
  table read not to have been made must leave no mark behind.
- A table that cannot be read while the catalog cannot either is named by its number:
  its name is in the catalog, and the error must not itself wait for it.
- `ClusterEvents` for a node of one, which tells nothing, is a member of `server::Node`
  declared before `_storage`.

### What a node of one has in a cluster's place (2026-12-26, Kvasir's own)

- `server::Alone` holds all that is there only because the node is alone: the agreement
  over its own acceptors, the replica set of itself, the adverts, and the answers of
  `txn::ClusterEvents` (`NoEvents` goes). `server::Storage` is given `txn::Registers&` and
  `txn::ClusterEvents&` and names no agreement, node id or acceptor store. Why: the
  adapter over contract 2 then takes `Alone`'s place whole, and `Storage` does not change.
- That a store may not vote is `Alone`'s to say, and the node asks it before it opens the
  storage. In a cluster the same state is a wait, not a refusal (4g: until it meets a
  holder or an operator tells it to start again), so it is no part of the port.

### Several nodes tested over the real agreement (2026-12-26, Kvasir's own)

The several-node tests of `server::Storage` run three of them, one a simulated node, each
over an `AgreementRegisters` on Dannan's own `Agreement` in the simulator
(`txn::cross_range::World::registers`), not over one `FakeRegisters` as first planned.
Reason: the storage takes only the registers port, and the simulator already gives each
node one, with real quorums, crashes, restarts and lost messages. `FakeRegisters` answers
only what a test tells it, so two storages over it would need a second, weaker agreement
written for tests. The host-laid transaction record is not under the hold, so commits
over several tables run there too. The fake stays for the orders and refusals that
today's Dannan cannot give.

### The standing hold comes before the catalog (2026-12-26, Kvasir's own)

- A node that finds no catalog places the hold, for any member and all of Kvasir's
  data, and only then makes the catalog. This replaces "at the `member` event with the
  cause founded" in the map. Why: a node that died between the founding and the hold
  would leave a cluster with none, and nothing to show it was missed. With no catalog
  there is no table, so none ever exists without the hold having been placed, whichever
  node does it. A catalog that is there has no hold placed again: an operator may have
  ended it.
- The hold refused makes no catalog: the opening waits where the cluster is not there
  yet, else tries again as for a read, the reason logged. A catalog's set formed again
  meanwhile has the catalog read again before it is made.
- Ending it for one member is Dannan's act (contract 2, `Operator::end_hold` with the
  hold's version and the member), so Kvasir writes none; the list shows whom it was
  ended for.
- Limit: two nodes that open first at the same moment may each place one. Nothing is
  lost by it; an operator then ends both.

### The directory's stop waits for tables of their own count (2026-12-26, Kvasir's own)

`directory_recovering` stops the birth, the ending and the opening by name of a register
table, nothing else (draft 4g, G28's paragraph). Kvasir makes none of those today: every
table's range is a register in one register table already open, and CREATE TABLE and DROP
are changes to it. So rows and a default CREATE TABLE go on by construction, and there is
no code to refuse. The refusal, 1297 for a CREATE TABLE with its own count or spread,
belongs with what makes such a table: a port for a register table's birth and ending, the
`making` and `removing` rows and their cleaner (the map, "DDL"; its red tests 5 and 7).
Why not a port now: with nothing to call it, it would be tested against itself.

### Cut off and started again, its shape (2026-12-26, Kvasir's own; written, not run)

A member with no majority in reach that restarts must listen and let people sign in
(draft 4g, `cut_off`; the maintainer's rule that no node is unworkable for being
alone). `Opening` today asks for a strict read thirty times and refuses.

- `txn::Registers` and `txn::Ledger` gain a local read of one table: what this node
  holds, maybe old (contract 2's `read_local`, never refused for a majority). An intent
  met is left alone, and the version before it is answered: whether it was decided
  cannot be learnt here.
- `txn::ClusterEvents` gains `cut_off()`, why no majority is in reach, or nothing; and
  what it tells says which it is: a set formed again, any set, or this node's standing
  changed. A changed standing forgets no rows, or every short cut would cost them all.
- `Opening`: a strict read that failed while `cut_off()` answers is followed by a local
  one. Found, the node opens on it, a warning says that it is old, and no try is used.
  Not found, or not to be had, it waits as for a cluster not there yet; it is never made
  and never called lost.
  Should contact have come back while the local read was out, the strict one is made
  again instead: the event that would have the old catalog forgotten is already past.
- `Opening` remembers that the catalog is an old one, and when it is woken and the node
  is no longer cut off it forgets the catalog, that alone, so the next statement reads it
  strictly. There and not in `server::Storage`, which would have to be told first.
- Not tested through `server::Storage`: over today's agreement a node of one reads its
  own copy strictly, so no strict read can fail there while the local one succeeds. Owed
  with the adapter over contract 2.
- Safe because nothing is decided on it: a commit and a DDL statement are strict, and
  conditional on the versions of the rows they read; a table's rows are still read
  strictly, so refused by name while cut off.
- Limit: SHOW and information_schema on such a node name what it last held. The local
  read of rows comes with the session's opt-in to stale reads (ruling 25), not here.

### A first start, a wait and a loss told apart (2026-12-26, Kvasir's own; built, not run)

Found by reading: `Opening` makes a new catalog whenever it finds none. After the
catalog's set has lost its holders, a node that starts would make an empty one over
tables that were acknowledged. So:

- `ClusterEvents` answers two questions besides telling events. `waiting()`: why the
  ranges cannot be used here yet (not founded, joining, the domain not reached here), or
  nothing. `lost(slot)`: the cause in the set's loss mark, or nothing.
- An absent catalog is made only where its set carries no loss mark. With one, the
  opening ends with "the catalog is lost: " and the cause, and nothing is written.
  The mark, and not the `member` event with the cause founded that the map named: the
  event is told once, and a node that stopped between it and the making would never
  make the catalog, while the mark can be read at any start. A strict read that finds
  nothing in a set with no mark is proof that nothing was there, and the making is
  conditional, so two nodes that both make it are safe.
- A read that failed while `waiting()` answers uses up no try and books no pause. The
  opening logs why once, and reads again when an event is told. It asks on the ranges'
  executor, where the event comes too, so a wait that ends in between is not missed.
- An operator's act to begin again without the lost catalog is owed; no code yet.
- An absent catalog read while `waiting()` answers is waited for too, never made, and so
  is a making that was not taken. An event while a read is out or a pause is booked
  starts no second read.
- Owed with the adapter, red first: a making sent after a read that found nothing is
  refused if the set was re-formed with a loss in between, by the formation it was
  read under or by the mark read again with it. Otherwise an empty catalog could be
  made over a lost one in that window.
- A node of one waits for nothing and has lost nothing.

### Dannan's contract 2, first headers (2026-12-26)

- Declarations only: `dannan/cluster/*.h` on its `feature/contract-2` (e34cf0bb);
  Dagda's `dagda/context_v10.h` on `feature/cluster-contract` (2bd42dd22). Kvasir's
  port keeps its own shape; the adapter moves to theirs at Dannan's step 7.
- The fifth pass (the coordinator, 2026-12-26): "never written" and "removed" are one
  kind for a condition on a key read and not changed. Nothing of Kvasir's design turns
  on the difference: whether a table is there is a header row inside its range's value,
  and an ended range's register stays, empty. To be checked against the code when the
  adapter moves.
- Kvasir's corrections were taken into draft 4g and its headers: the stamp chosen by
  the engine and handed to the function; a result beside the next value; a floor
  raised or told by an unstamped change in its own round; a strict read that raises
  the floor; what a strict read settles about a change whose end was not known; the
  members a standing hold was ended for.
- Feature branches are free (the maintainer): committed and pushed, design papers
  with them, the forge mirrored. A merge to `develop`, a tag or a release still
  waits for a yes.
- The transaction record that the host lays stays (Dannan's answer, through the
  coordinator, 2026-12-26): intents in our own values, the engine changing one
  register, `txn_sweep` with our resolver, declared in a header of its own beside
  `registers.h`. It does not wait for the model, so commits over several tables are
  built on it. The record is a register in the slot its own name falls in.
- The maintainer, relayed 2026-12-26: the draft-4f line replaces Dannan 0.16.0 and
  Dagda 0.9.0 as releases. Wherever this file waits for one of those tags, it waits
  for that line's.

### DDL waits as MySQL's does (2026-12-25, relayed by the coordinator)

"Wait as MySQL, both steps." A schema change waits for the readers and writers
of its table, as in MySQL. The one-node step goes in straight after storage. The
cluster step comes with the cluster (item 7): a closing mark, the members
answer, then the commit, an away member waited for only until the roster drops
it. Red first. Why: MySQL is the reference, and today the transaction loses
where MySQL makes the DROP wait. Design: `TODO/2026-12-25-ddl-waits.md`.

Kvasir's own, under it (2026-12-25): the waiting DDL keeps its transaction, so
that its closing mark outlives the wait and new users queue behind it; its
catalog rows are locked in name order, since they are held meanwhile; and a
waiter may wait for several holders, so that a circle through any is found.
Its tables are closed one at a time in name order, not all at once as the paper
first had it, and in a circle the user is refused, not the change: both are what
MySQL 8.4.13 was seen to do. A deadlock's victim is rolled back once its
statement has ended, not where the refusal is thrown, since the statement's own
undoing still needs the transaction.

### The MySQL listener's classical TLS (2026-12-22, the maintainer, question tool)

Admitted, WARNed at each handshake that uses it, and refusable: the
Relaxations `mysql.groups` and `mysql.certificate`, refused by
`--tls-relaxations-mysql-groups-refuse` and
`--tls-relaxations-mysql-certificate-refuse`. RSA stays refused either way.
Why: today's MySQL clients offer only classical groups and check only
classical certificates; without this none could connect.

### The capability gaps' order (2026-12-23, the maintainer, question tool)

Kvasir's own gaps in this order: commits across ranges first (refused
1235 today; Dannan's transactions make them possible, and they are
the heart of ACID), then max_allowed_packet as a setting up to 1 GiB, then
the SQL surface, users and grants first, then BIT, ENUM, SET, JSON,
GROUP_CONCAT and WITH ROLLUP. Step 2b has since gone ahead of the SQL surface
(2026-12-24, below).

### No mutant sweeps (2026-12-24, the maintainer's rule, relayed by the coordinator)

Breaking a rule by hand once, so that its own test is seen red, is fine; a
sweep over the code is not: write the forced test instead. The batch of 84
hand-written storage faults was stopped after seven for it, and does not run
again as a batch. The coordinator was told what it was.

### The admin page is the plugin in a shared frame (2026-12-25, the maintainer)

"Admin interfaces shouldn't care what they're served under", and "should really be
just containers for the admin plugin for that system"; "there shouldn't be visual or
stylistic jarring between the different system admins." So Kvasir writes the plugin
alone, on `tir-admin-ui`; the standalone page is the one host Tir Admin writes there
for every service, and Kvasir's page waits for the tag that has it. Settled with the
coordinator the same day: sign-on is by password through Dannan's kit, or by Lugh,
and never by a pasted token; a route that gives a bearer token and sets no cookie
takes its own origin or a configured one. Answered later that day:
its own host name, not a path; "Dark and light", which is the library's; and, the last
word on routing, "Proper grown up RESTful paths, no amateur-hour hash or query routing,
real paths, path base injection (that's what the admin shell is for), refreshes work
properly, hard linking works properly. No exceptions." No admin work merges without
three browser tests of it under a base that is not `/` (the coordinator). The paper's "The page" has the whole.

### The first release on a disk is a cluster (2026-12-25, the maintainer)

Asked whether it goes out as one node or waits for several: "If I wanted a
single node MySQL server, I'd use MySQL." So the release waits until several
nodes work. The same day: "it needs to be tested on serveral nodes AND one
node. It needs to work as well on both." So one node is a cluster of one, a
supported way to run and not a lesser one: the release's gate runs on one node
and on several, and nothing the cluster brings may make one node worse.
The release needs the audit's points 1 to 3 below closed: joining and leaving,
the range map with splits, and rows read on demand. What waits on others:
Dagda 0.10.0, Dannan 0.16.0 and 0.17.0.

The order given then, "Admin first please", was replaced on 2026-12-26 (above).

### Any number of nodes (2026-12-24, the maintainer, relayed by the coordinator)

"All projects that store data need to be: any number of nodes. nodes can come
and go. nodes add redundancy and capacity. No node special, no (permanent)
role special." The coordinator asked for an audit only, sent the same day; no
code changes for it until the fixes are sequenced with the maintainer. What it
found, on `feature/storage`:

- `server/storage.cpp` fixes the replica set to the node itself and has no
  transport to others; no setting names a peer. Joining and leaving need
  Dannan's Admission (0.15.0) and its placement with transfer (0.17.0).
- A table is one range at a computed home, so one table cannot outgrow one
  replica set. Needs a range map, splits and merges.
- `Storage::open()` copies every range into the node's memory and statements
  read that copy: built so with several nodes, each would hold every row.
  Needs ranges read on demand, a bounded cache and a check of freshness. The
  largest item.
  The maintainer's clarification, relayed the same day: "there are valid
  cases for full replication". Small data every node reads, as the catalogue,
  may be whole on every node; the gap is the tables' rows, which grow.
- Accounts and settings come from each node's own file.

The range map's format is settled before the first release on a disk, since
adding it later means a migration. That release waits for several nodes: next
entry.

### Dannan 0.16.0 waits for its placement design (2026-12-24, the maintainer, relayed)

So its tag is later than planned, no date. Kvasir goes on building ahead on
Dannan's develop at a pinned commit and merges after the tag. This moves the
merges of `feature/cross-range` and `feature/storage`, and the Tir Admin
plugin, which needs 0.16.0.

### Storage next, on Dagda's develop (2026-12-24, the maintainer, question tool)

Step 2b starts as soon as max_allowed_packet's run in hand is finished, ahead
of the Tir Admin plugin and the SQL surface. It is built against Dagda develop
at a pinned commit in a prefix, and merged after the 0.9.0 tag. Why: Kvasir
keeps everything in memory and loses it when the node stops, and DurableStore
has been on Dagda's develop since 2026-12-23 (merge 991539310), so waiting for
the tag to start was a mistake. First proof: a node killed mid-commit loses
nothing it acknowledged at `persisted`. This replaces "waits on 0.9.0"
wherever this file says it of starting; only the merge waits.

### The ranges have an io context of their own (2026-12-24, Kvasir's own)

`Node` gives `server::Storage` an io context apart from the connections', run
by one thread of a worker pool, not a strand of the connections' as first
written. Why: the connections' context must be destroyed before what
connections refer to, and a strand's destructor locks a mutex of its context,
so a strand kept by Storage would be used after its context is gone. The node
runs it itself until the store is open, before it accepts anybody, so a store
that may not vote refuses the start. In order at the end: listener and
connections' context stopped, pool joined, `Storage::stop()`, what is posted
run, then the members. The same reason forbids `LedgerCommits` to keep a
client's executor after its answer, which its 10 s deadline wait does today,
with the whole transaction, for every commit.

### The disk waits for Dagda 0.10.0 (2026-12-24, relayed by the coordinator)

Dagda 0.9.0 stays on Dannan 0.15.0 (the maintainer, 2026-12-22), which has no
stamp floor, so its DurableStore cannot carry a stamped change. 0.9.0 reserves
both floors in its format, zero and refused otherwise; 0.10.0, on Dannan
0.16.0, keeps them, with no migration. Why it matters here: every commit is a
stamped change. So wherever this file has the storage merge wait for Dagda's
0.9.0 tag, it waits for 0.10.0's.

### Dagda 0.9.0 is held for keep-both (2026-12-24, the maintainer, relayed)

"Hold 0.9.0 for it": no tag until keep-both is in and gated, about one P0 stage
of Dagda's work, no date. Why: a forced test showed that when a split longer
than dead_after heals, one of two acknowledged writes to one register key is
dropped with no flag. The rulings: a cut-off node's write is "Kept, not yet
safe" (persisted, and the answer says how many disks hold it); values kept aside
go "Only when the owner settles"; a blind write to a conflicted key is "Refuse,
showing both". For Kvasir: storage goes on against Dagda's branch in a prefix,
its merge waits longer, and folding must read and settle a manifest's siblings.
The coordinator says when it lands.

### A range's counters only rise, outside the transaction (2026-12-24, Kvasir's own)

An AUTO_INCREMENT counter written as a row at the version it was read at would
make concurrent inserts into one table refuse one another with 1213, which
MySQL's never do. So a range raises a counter to at least the value a commit
names, which refuses nobody; an aborted commit costs a gap, as in InnoDB.
Blocks of values taken ahead would skip values at every restart. With several
nodes writing, blocks are drawn after all: next entry.

### Values are drawn in blocks when several nodes write (2026-12-26, Kvasir's own)

In a cluster of more than one, AUTO_INCREMENT values and hidden row ids are given only
from a block the node has drawn: one agreed change of the table's range that moves its
counter on by the block and answers where it began, as the design says ("AUTO_INCREMENT").
A statement that needs more than its node holds stops before it has changed anything,
the block is drawn, and it runs again, as for a table not yet read. It is the same
`TableUnread` and the same `Tables` call: the store notes what it wants, so nothing between
it and the connection learns a second kind of waiting. A node of one draws none and keeps the counter raised by
its commits (the decision above), so a restart there skips nothing: the cluster must not
make one node worse. Which of the two holds is the cluster's to say, through its events.
Why not blocks everywhere: a lone node would skip values at each restart and pay an agreed
change for them. Why not the counter alone: item 6 of "Resume here".
How much: what the statement may need in all, which the session knows (its rows are
counted before the first is written), and 8 beyond it, doubling at each draw to 1,024. So a
statement is short of values once, however long, and a table seldom written wastes few.
The block stands apart from the counter, which settling and opening raise past it. An
explicit value moves the block's next past itself. Both kinds are drawn in one change; an
unknown outcome is a gap and is drawn again. A range with no header is left absent. Where
the numbers end nothing is drawn. Once another node may write, a node draws until it is
started again: only an opening reads its counters anew.
Costs: gaps, and values out of order between nodes, both of which the design accepts and
MySQL's own Group Replication has. Limit: as a second node joins, a value the first gave
to a transaction still open may be drawn again; one of the two is refused, never both
committed.

### When a node sweeps (2026-12-26, Kvasir's own)

`Registers::sweep` finishes the transactions whose owners died and forgets the names of
records cleared, in the slots this node serves; a class of its own, `txn::Sweeper`, says
when: 15 seconds after the node has opened, or after an event of the cluster if none is
due sooner, an hour after a whole one ended, and five minutes after one that was not whole
or left something. One has 20 seconds: a stopped storage waits for what is out, and what a
short one leaves the next takes. One at a
time, on the schedule the root gives, and stopped with the storage. A sweep that cannot
run fails nothing and is logged once until one succeeds. Why: Dannan has no timer and asks
each member to call it after a start and now and again; one that finds nothing costs a
listing of the node's own names. Why no quicker: whoever meets an intent finishes it, so a
sweep only keeps the store from growing. A space is not ended while one runs: nothing ends
a space yet, and whoever writes that waits for it.

### The node owns a commit in flight, not the session (2026-12-24, Kvasir's own)

The whole transaction is handed to the node's commit port, so a client that
leaves in the middle strands no locks. A statement that commits last keeps its
outcome and is not run again, because running it again could apply it twice
(`SET @a=@a+1, autocommit=1`); one that commits first (BEGIN, DDL) runs again
after the commit, as after a lock wait. In full: the storage design, "The
session's wait for a commit".

### An unknown or refused commit is settled by reading its rows (2026-12-24, Kvasir's own)

The node reads the rows and unique names the transaction wrote, strictly, and
takes what the range holds as its own before their locks go. It does not look
the commit's id up again: the applied window drops ids after 120 s, so in a long
outage an absent id would be read as "took no effect" when it had. In full: the
storage design, "The ranges adapter".

### A row's version is its commit's stamp (2026-12-24, Kvasir's own)

What a writer expects of a row is the stamp its newest version committed at, 0
if absent or deleted; the range's position is no longer kept. Why: a node must
know the version of the row it just wrote to write it again, and a committer's
answer can tell a stamp but not a position. It is sound because a range's
stamps only rise and no two commits of one stamp share a row. The applied window
keeps the stamp with the verdict, so a commit met again by a later attempt, or
settled by reading its id, tells the stamp it was written at, not the later one.
On a node, what a snapshot sees goes by the order commits finished there.

### Cross-range commits ship on Dannan 0.16.0 (2026-12-23, relayed)

Built on `feature/cross-range` against Dannan develop in a prefix, merged
to develop only after 0.16.0 is tagged (the coordinator accepted it).
Why: the maintainer ruled on 2026-12-15 that 0.15.x gets no patch for the
stamp-order fault, and Kvasir's snapshots rest on commit stamps and
stamped reads; Dannan confirmed transact(), the stamped txn_state and
commit_stamp will not change before 0.16.0.

### Kvasir keeps Dannan's AppliedWindow, not its own (2026-12-23)

A range's record of applied commits is Dannan's `AppliedWindow`, keyed by
`OperationId`. Why: the stack's rule 3 (no duplicated code), and format 1's
own map was never trimmed, so a range grew with every commit.
Its ids are released once answered (format v3). Why: at its defaults an
unreleased window fills at about 8 commits a second on one range and refuses
the rest, a cap MySQL has not.

### Dependency updates at low priority (2026-12-23, relayed)

Third-party dependencies go to their latest releases, after the
critical-path item and in its gaps; our own stack keeps its planned pins;
the Pis' and the Mac's system packages are not Kvasir's to touch. Gate: a
feature branch, CI green, squash onto develop; a fixed CVE reachable in
something published goes to the coordinator at once. Why: exploits in the
wild (the maintainer).

### Building on an untagged sibling (2026-12-23, the maintainer, relayed)

- A session waiting on a sibling's tag builds against its develop, at a
  pinned commit in a prefix, and merges only after the tag. For Kvasir:
  Dannan now, Dagda for step 2b. Nothing is packaged, released or deployed on
  an untagged pin, and an integration fault goes to that session and the
  coordinator at once. Why: work goes on while the tag is waited for, and
  faults show before it.

### Meeting an intent is the committer's (2026-12-23, Kvasir's own)

- `finish` is a method of `CrossRangeCommitter`, not a class of its own. Why:
  it needs the same range map, clock and resolver, and nothing else.
- A live transaction is told to the caller, not waited for inside. Why: how
  long to wait is the statement's lock wait timeout (1205).
- A raise goes through the range's register name. Why: Dannan's raise orders
  only stamped changes of its own name, and a range's rows share one.

### One port, two adapters, for a range's commits (2026-12-23)

The proposer batches onto a `RangeCommitter`; the stepwise adapter is the
only one Dannan develop allows, the stamped one comes with Dannan 0.16.0's
(A). A batch's commits share no row, so a retried lay is told laid by its
first row alone and no two commits of one batch are answered committed over
one row. Why: the same answers whichever Dannan path stamps them, and the
simulator proves both.

### Stamps are Dannan's (2026-12-23, Dannan and the coordinator)

Kvasir never chooses a commit stamp, and stamps no plain change: a
`raise_stamp` below the floor is silently kept below, and learning the floor
first races. A one-range commit is stamped by Dannan's stepwise transaction,
or by Dannan's stamped plain change, which the coordinator placed in
0.16.0 (the accept carries the stamp; one round). Both sit behind one seam
(`RangeCommitter`), at the coordinator's word. A snapshot raises each slot's
floor through the range's own name (an identity change with `raise_stamp`
S, in 0.16.0). Why: a snapshot that misorders commits breaks isolation, and
a stamp Kvasir picked could fall below a reader's floor.

### The 256-part cap (2026-12-23, the coordinator)

Counted before laying and refused past, with a stated reason, documented as
a temporary difference from MySQL, until Dannan 0.17.0 lifts it (piece
registers and record format 2; a shared ask with Mimir). Why: the capability principle; the cap is Dannan's, fixed there.
The refusal is its own answer (`CrossRangeCommitter::Answer::too_many_ranges`),
not a plain refusal, and comes before txn_begin, and the bound is Dannan's
constant, never a copy of 256. Why: a refusal means "took no effect, retry
may succeed", which this is not; the server must name the temporary
difference; and the bound moves with Dannan 0.17.0 by itself.

### DDL is a transaction on a catalog table (2026-12-24, Kvasir's own)

The catalog is a table of the Store with a reserved id, and `Catalog` reads its
committed rows. Why: one commit path, and a DDL whose outcome is settled after
its session has gone still shows. A table's id is also a unique name in the
catalog's range. Why: a counter only rises and refuses nobody, so two nodes
could give one id to two tables.

### A definition's rows are locked, then read (2026-12-24, Kvasir's own)

Each DDL change first locks the catalog rows it names, there or not, then reads
the latest committed; DROP DATABASE locks the database's row before it lists
its tables. Why: what it judged by cannot change before it commits. One that
meets a lock rolls back and waits, as a row's writer does, but by
`lock_wait_timeout` (MySQL's for a definition, a year unless set), not
`innodb_lock_wait_timeout`. The current database changes when the commit is
answered, so a refused DROP DATABASE leaves it selected.
The session judges only under the lock too: what another session is making or
dropping is waited for, as MySQL does, never answered from the state before.

### One composition for the node and the kill schedules (2026-12-24)

What opens a node's storage is one class, `server::Storage`, given its
`AcceptorStore`, built by `Node` and by the simulated disk's test bed alike.
Why: a bed that wired the parts itself would prove its own wiring and not the
node's. The rest is in the storage design, "Opening".

### Release 0.2.1 (2026-12-24, the maintainer, question tool)

"Cut 0.2.1": LLMS.yaml, the version, the full gate, the tag, and the packages
staged for signing; nothing deployed. Why: 0.2.0's MySQL listener can agree a
classical group with a client able to do the post-quantum hybrid. Storage is
not in it: its branch waits for the Dannan 0.16.0 and Dagda 0.10.0 tags.

### Release 0.2.0 (2026-12-23, the maintainer, question tool)

"Cut 0.2.0": bump the version, merge develop to main, tag 0.2.0 once
main's CI is green, build and stage the arm64 and amd64 packages. Why:
develop carries the Dannan 0.15.0 port (post-quantum TLS first) and the
DECIMAL, collation and ROUND mends 0.1.1 lacks, gated green everywhere.

### Kvasir's own, 2026-12-22

- ROUND of a BIGINT to a negative place checks overflow (1690); TRUNCATE
  does not. Why: TRUNCATE moves toward zero and cannot overflow, and
  MySQL's TRUNCATE(b, -19) of a signed value wraps 10^19 to signed, which
  Kvasir matched; the prepared edit would have broken that.
- The 0.15.0 port is built against Dannan built from its tag into a prefix
  under the work tree. Why: every build machine has libdannan-dev 0.14.2
  installed for other sessions, and changing it is disruptive.
- TLS group names are compared without case in the tests. Why: OpenSSL's
  names are caseless and 3.5 gives "x25519" for X25519.

### Relayed by the coordinator, 2026-12-22

- Develop's CI installs Dannan through tools/install_dannan.sh, as CodeQL
  does (the maintainer's "Fix that CI in github", and the coordinator's
  reason: CI must build against the version develop pins, not whatever the
  apt repository serves that day). ccc5a0f, 8 of 8 jobs green.
- Node-e joined the board; it has libdannan-dev 0.14.2 installed, so the
  0.15.0 build there needs Dannan built in the work tree.
- Dagda's DurableStore comes first, as Dagda 0.9.0 on Dannan 0.15.0. Both
  0.9.0 and 0.10.0 (v20, P0 stages 2 to 4) are one-way: 0.9.0 wraps with
  custody v2, which 0.8.x cannot read, so moving to it stops the whole
  cluster and cannot be undone. Dagda sends its
  keeps-a-second bench (one space and eight); the coordinator says when
  0.9.0 lands. Step 2b ("each node's state in Dagda") waits on 0.9.0.
- **Rewrite every commit's author** ("Rewrite everything"): done that day,
  trees unchanged, force-with-lease to both servers. The old history's
  bundle is kept until main is green after a merge.
- **This branch builds and releases on Dannan 0.15.0**; transactions across
  ranges wait for 0.16.0. The release waits for the maintainer's yes, after
  LLMS.yaml is updated.
- **CodeQL installs the libdannan-dev that debian/control admits; ci.yml is
  left alone**, because tools/ci.sh builds the pinned tag. See it red, then
  green, by hand. Nothing is switched off. The reason: apt's newest Dannan
  had broken configure on a 0.14-pinned tree since 2026-12-14.
- **0.2.0 is the Dannan 0.15.0 repin** and waits for the maintainer's yes,
  as does merging to main.
- **The capability principle** (2026-12-13): MySQL 8.4 is the reference and
  the floor, and MySQL's limits are the only limits. A cap from a lower
  layer is fixed in that layer. Every gap is a defect, with its cause and
  layer.
- **Post-quantum wherever we hold both ends**, with minimal fallbacks that
  are later retired. Classical key agreement is allowed only to MySQL
  clients, as the external exception.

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
  after the DROP. Looked at again 2026-12-25 on MySQL 8.4.13, the
  coordinator asking whether it should be 1412 (HY000): MySQL has no such
  COMMIT to copy. The other session's DROP TABLE, TRUNCATE and DROP DATABASE
  waited, 1205 (HY000) after a lock_wait_timeout of 1, and the DROP went
  through once the first had committed. 1412 left its transaction RUNNING and
  its COMMIT kept its rows, so it would say the wrong thing here. 1213 stands,
  now by `Commits::Answer::table_gone`. Statements of a node run on one thread (`node.cpp`), so no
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
  forge (remote "forge"): origin first, then
  `git push forge 'refs/heads/*:refs/heads/*'`, tags with `--tags`; never
  force, `--mirror`, or remote refs (Ilmarinen, which runs the forge). The
  token is `~/.claude/<the forge>/kvasir.token`, read by the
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

### One rule for a temporary table's DECIMAL (2026-12-11, Kvasir's own)

- `held_decimal` (`exec/value.h`) gives a field's type, `as_field_value` its
  values, and a UNION's column, a derived table, GROUP BY, DISTINCT and a
  grouped SUM all use them. Why: type and value had a rule each, and values past
  a field's digits came out longer than its type.
- Literals of exactly 31 decimals, and lengths with them, are followed, not
  documented as a difference: the rule is one line in each of two places.

### TRUNCATE of a BIGINT at place -19 is 0 (2026-12-11, Kvasir's own)

- MySQL answers 8446744073709551616 for `TRUNCATE(b, -19)` of a signed column
  holding 9223372036854775804: 2^64 less 10^19, a wrapped divisor. The manual's
  rule gives 0, and so will Kvasir, with a line in
  `docs/mysql-compatibility.md`. Why: a wrong number is not copied.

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

## Crypto inventory (2026-12-07; its fixes landed 2026-12-22)

- Kvasir holds no cryptography of its own; all of it
  is Dannan's. caching_sha2_password (`kvasir/protocol/caching_sha2.*`):
  SHA-256 scramble and verifier, by MySQL's protocol, through
  `dannan/identity/crypto.h`. The RSA public-key exchange is never offered
  and a client's request for it is refused (`server/sign_in.cpp`).
  Accounts: Argon2id PHC stored passwords (`dannan/identity/password.h`).
  Nonces: `dannan::identity::random_bytes`. TLS: `dannan::listen` with the
  operator's `tls.cert` and `tls.key`; an RSA one is refused at start. Tests make their certificate with
  `dannan/identity/certificate.h` and `signing.h`. The reference MySQL
  container and the test client libraries are external.

## Known differences from MySQL 8.4

Listed in `docs/mysql-compatibility.md`, which changes in the same commit as
what it describes. Each is to be closed, or kept by a decision.

## How work is done

- Record MySQL's answers on a warm server: the first recording after the
  container starts answered `SHOW CREATE TABLE information_schema.nope` with
  1146 where a warm server, and every recording before, gives 1109
  (2026-12-22). Record twice after a start and take the second.
- No builds or tests on the Mac. Every build runs on a build node under a
  claim-board claim with only the cores `-j` needs, `nice 19`, released
  between steps. Any node with free cores; never ASan on node-d. Addresses
  in `CLAUDE.local.md`.
- Send sources with `rsync -a --exclude .git --exclude 'build/' --exclude
  'build-ci/' --exclude 'build-deb/' --exclude CLAUDE.local.md --exclude
  basemind.toml`, then touch the changed files there (the clocks differ).
  `tools/ci.sh <step>` with `KVASIR_CI_JOBS=<cores>`; steps: check, release,
  clang, tidy, asan, tsan, coverage, fuzz, deb.
- Format with `clang-format -i` on any build node (all have 19.1.7), then copy back.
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
