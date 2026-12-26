# Step 2b: a node's data on disk (2026-12-24, proposed)

The maintainer's order of 2026-12-24: storage comes next. What is written so far
is in `ACTIVE.md`, "Resume here".
This says how the server moves off its own memory, in what order, and what
must be seen to fail first. The design it serves is
`2026-11-15-kvasir-design.md` ("Storage", "One truth").

## Where it starts

- The server commits to `txn::Store` and `catalog::Catalog`, two structures in
  memory. Both lose everything when the node stops.
- The agreed form exists beside them and no server code uses it: a range is
  one register in Dannan's agreement (`txn/range_commit.h`), commits go
  through `RangeProposer` and a `RangeCommitter`, across ranges by
  `CrossRangeCommitter` (branch `feature/cross-range`).
- `dagda::agree::DurableStore` is a `dannan::agree::AcceptorStore`: under the
  agreement in place of `MemoryStore`, it keeps on disk what the agreement
  answered for.

## The shape

1. **The agreed ranges are the truth; `txn::Store` becomes soft state.** It
   keeps what a node may lose: locks, waits, open transactions, snapshots, and
   a copy of the committed rows to read from. One truth, one commit path,
   whatever the node count: a single node is an agreement of one replica.
2. **A commit** is in three parts where it is now one call:
   - *prepare*: the transaction's writes, each with the version its row was
     read at, taken from the Store; the locks stay held;
   - *decide*: the writes go to the ranges' committers. Nothing is answered to
     the client and nothing is visible to another session until it is decided;
   - *finish*: committed, the rows become visible and the locks go; refused,
     all of it is rolled back, 1213; unknown, the commit's id is looked up in
     the range, and the client is told unknown only if that cannot be settled.
   A row's version is its commit's stamp, not the range's position as
   `feature/cross-range` has it (changed on `feature/storage`): a committer's answer tells the stamp and not the
   position, and a node must know the version of the row it just wrote to
   write it again. No row is written twice at one stamp (a batch never holds
   two commits of one row, and a range's stamps only rise). What a snapshot on
   the node sees goes by the order commits finished there, not by stamp, so a
   commit that finishes late never appears in a snapshot already taken.
   The range's applied window keeps each commit's stamp with its verdict, so
   one settled by looking its id up tells its stamp too. A table dropped
   between prepare and finish: finish leaves out that table's writes and the
   commit stands.
   Unique keys are rows in the range as well (the unique name mapped to the
   row's key, expected 0), so the range checks them and not only this node's
   copy. Proposed, not written.
   **Several ranges share a slot** (found 2026-12-24, reading the code;
   written on `feature/storage` in 1a3f1a3, built and tested). Dannan's slot table is fixed for a cluster's life, so
   one range a slot would cap the number of tables, which the capability
   principle forbids. `CrossRangeCommitter` on `feature/cross-range` has that
   cap: its writes are keyed by slot, `Locate(slot)` gives one range and its
   resolver resolves one. Changed: writes are keyed by slot and range name
   (`Range`), and `Locate(slot)` gives only who serves the slot; a
   transaction names a slot once and lays in each of its ranges there; the
   coordinator resolves the ranges it wrote. A resolver on another node knows
   only the slot, so it resolves every range in it (a range the transaction
   never touched is unharmed).
   That node must not work from an old list of ranges: one it missed would keep
   its intent after the record is cleared, a cleared record reads as never
   committed, and an acknowledged write would be lost. So the committer asks
   its `Ranges` port, whose adapter is `SlotRanges` (94fb7b0): it
   reads the catalog's range strictly, each time, and where it cannot it
   answers "not resolved", which leaves the record. Tested in the simulator
   with a table made just before the commit. A definition still held by an
   intent counts as there: it may be of the transaction being finished.
   `max_txn_parts` counts slots, not ranges. The snapshot reader is given the
   range to read in the same way.
3. **The session waits for its commit** as it waits for a lock: the command
   phase already answers `waiting` and is resumed by a posted wake. How is in
   "The session's wait for a commit", below.
4. **The catalog is rows in a range of its own** (databases, table
   definitions), so DDL is a commit like any other, atomic across a crash:
   DROP DATABASE of many tables is one change.
   `catalog::Catalog` becomes its copy in memory. The rows are laid by
   `catalog/catalog_codec` (94fb7b0): a database under its name, a table under
   its database's and its own. CREATE TABLE writes its database's row again,
   as it was, so that a DROP DATABASE at the same moment on another node
   refuses one of the two.
5. **AUTO_INCREMENT and hidden row ids**: the counter's new value is written
   in the commit that used it, so a value a committed row holds is never given
   again after a restart. A value taken by a transaction that never committed
   may be, as the manual allows for InnoDB after a crash. How (decided
   2026-12-24; built, 4f0dc3a and 532bab7: a commit carries
   the counters of each table it writes, and settling raises the Store's to
   those read; reading them at opening is item 6): a counter written as a row, at the version it was
   read at, would make concurrent inserts into one table refuse one another
   with 1213, which MySQL's never do. So a range holds counters beside its rows
   (`RangeState::counters`, by name, no versions and no intent), and a
   `RowWrite` may say "at least n" in place of a value: the range raises the
   counter to the greater of the two when the commit is applied or its intents
   are laid, and that never refuses a commit. It is outside the transaction on
   purpose: it only rises, so a raise whose commit is then aborted costs a gap
   in the values, as InnoDB's rolled back inserts do. Values taken ahead in
   blocks were the other way: every restart would skip the rest of a block,
   which a MySQL server does not.
   Once another node may write, each draws its values in blocks all the same
   (2026-12-26, written, not yet built): two that count from what each last read
   give out one value twice, and one client is refused. `Ledger::draw` takes them
   off the range's counters in one agreed change; the block is kept in `Store`,
   apart from the counter. A statement short of values throws `TableUnread`
   before it has changed anything, `txn::Tables` draws all it may need, and it
   runs again. A node alone draws nothing, so its restart still skips none.
6. **Opening**: open the DurableStore; if it may vote, read the catalog's range,
   then listen. A table is read when a statement first needs its rows (changed
   2026-12-26: a start must not cost the size of the data, nor one lost range keep
   the others from being served). A store that may
   not vote is never started as empty: with peers it recovers from them, alone
   it refuses to start and names the directory. Written: a table
   read whole and taken in (c84d1ea), and `catalog::Opening`, built and tested,
   which read the catalog and then its tables. Since then, written and not yet
   built: it reads the catalog alone, asks again for it (30 times, a second
   apart), refuses rather than open without it, and marks each table it defines
   unread. `Store` throws `TableUnread` for any use of the rows, names or
   counters of a table so marked; the statement is undone, the connection has the
   table read by `txn::Tables` (`LedgerTables`: 16 at once, one read shared by all
   who ask, 30 seconds each), and the statement runs again. A table not to be had
   fails that statement alone, with 1297.
   A range made is one with a header row; one without is absent, and is never
   taken for an empty table (8bfaa78, not yet built). A read names the tables it
   found absent (`Ledger::Agreed::absent`). The catalog's own range, absent, is
   made at opening and read again whatever the answer, until Dannan can say
   whether the cluster was founded. A table the catalog names whose range is
   absent is lost: a statement that needs its rows is refused at once, by name
   (1812), and asking again brings none back.
   Not written: the DurableStore under it, and the vote.
   Read from the pinned headers (2026-12-24), for whoever writes that:
   `dagda::agree::DurableStore(Parts, Codec, Options)` opens by reading its
   files whole, on the calling thread, and throws for a directory another
   holds; `ready()` is whether it may vote; its disk work runs on an executor of
   its own, which the root makes and joins, and its completions are posted to
   the ranges' executor. The root makes the `Agreement` (one node: its `Call`
   is never used) and gives it the store by `serve()`. The kill schedules run
   that same composition over `dannan::test::sim::Disk`: `operations()` counts
   what changes the disk, and `cut_after(n)` with `crash(tear)` cuts the power
   at the n-th, so one schedule cuts at each operation of a commit in turn
   instead of at chosen names.
   The pinned DurableStore cannot carry a commit yet: it does not keep Dannan's
   stamp floor (`AcceptorStore::keeps_stamp_floor()`), without which Dannan
   refuses every stamped change. Dagda keeps it from 0.10.0 (its answer,
   2026-12-24), so the disk waits for that; the rest is built over
   `MemoryStore`.
   **The composition** (decided 2026-12-24; in two parts since 2026-12-26): two
   classes at the root, which `Node` and the kill schedules' bed both construct, so
   what is tested is what runs. `server::Storage` (`kvasir/server/storage.h`) is given
   the registers (`txn::Registers`), the cluster's events (`txn::ClusterEvents`), what
   gives a table its identity, the ranges' executor (an io context of their own, run by one thread of a worker pool: not a strand of
   the connections' context, which is destroyed first, and a strand locks a
   mutex of its context when it goes), a wall clock (its
   milliseconds are the stamp, as the simulator's), a schedule and a logger. It
   owns, in this order: `SlotRanges`, `CrossRangeCommitter`,
   the proposers, one a range, made when first asked for, `RangesLedger`,
   `Store`, `Catalog`, `LedgerCommits`, `LedgerTables` and `Opening`. `stop()` stops the
   opening, the tables, the commits, then the proposers, and it is destroyed when its executor runs nothing more.
   `server::Alone` (`kvasir/server/alone.h`) is what a node of one has in a cluster's
   place, and the one place that knows it is alone: given the node's id and durability
   epoch and the `AcceptorStore` (a `MemoryStore` without a data directory, Dagda's
   `DurableStore` with one: it does not know which), it owns the `Agreement` (one node
   its genesis set, Dannan's default slot count, adverts kept to itself, since
   `stamps_advert` must be read back; its `Call` answers nobody) and its registers, and
   answers for a cluster in which nothing happens. `refused()` says, by what the store
   says, that it may not vote; the node asks it before it opens the storage. It is
   destroyed after the storage. The adapter over Dannan's contract 2 takes its place.
   `Home`: table `t` is in the slot of its low bits (`low % slots`), its
   range named "t" and the id as 32 hex digits; the catalog is table 0 by the same rule. Tests, first: DDL and
   rows committed, the composition destroyed and made again over the same
   acceptors, and everything there; a store that may not vote is refused; a
   second table in a slot keeps apart from the first.
7. **`fresh`** is given by an explicit first-start action by the operator, never
   guessed from an empty directory: a missing mount looks the same.

## DDL as commits

Designed 2026-12-24 from the code as it stands. Written and built: the Store's half,
`make_table` and `unmake_table` (16c3262, 7 tests); the
catalog as table 0, `Catalog` over the Store (`Store::latest`, `latest_keys`),
the session's statements (`Session::define`), and `SlotRanges` reading the
catalog's keys and rows as `row_codec` lays them. Not written: `Home` for table
0 at the root (opening), and the crash schedules.

- **The catalog is a table of the Store**, with a reserved id (0), whose rows
  are `catalog_codec`'s. So `Transaction`, locks, `Commits`, `LedgerCommits`,
  settling, `read_table` and `open_table` serve DDL as they serve rows, and no
  second commit path is made. `Home` names the catalog's range for table 0.
  `SlotRanges` then reads its keys as `row_codec` lays them.
- **`catalog::Catalog` reads that table**: the latest committed rows, each
  definition decoded once and kept by the stamp of its row. It keeps no copy to
  be told of a commit. Why: a commit whose outcome is unknown is settled after
  its session has been answered, perhaps after it has gone, and a copy filled
  by the session would then be wrong with nobody to mend it.
- **Each change first locks the catalog rows it depends on**, by name, there or
  not, and then reads the latest committed: what it found cannot change before
  it commits. One that meets another's lock rolls back and waits for it, as a
  row's writer does, but by `lock_wait_timeout`, MySQL's for a definition, and
  not `innodb_lock_wait_timeout`. The session's own state (a current database dropped or
  given other defaults) changes when the commit is answered, not before.
- **Databases are decoded each time they are asked for**; only tables, which
  every statement looks up, are kept decoded.
- **A DDL statement** commits the open transaction first and waits for it (as
  now), then opens one of its own, checks, writes, and hands it over as a
  statement that commits last. Its outcome is kept until the commit is
  answered. Refused is what a refused commit is anywhere, 1213.
- **What each writes**: CREATE DATABASE and ALTER DATABASE the database's row;
  CREATE TABLE the table's row, and its database's again as it was; DROP TABLE
  removes each table's row, all in one commit; DROP DATABASE locks its row before it
  lists its tables, then removes both; TRUNCATE writes the table's row with a new identity.
- **DROP DATABASE against CREATE TABLE**: both write the database's row, so on
  one node one waits for the other's lock, and across nodes one is refused.
- **A table's identity is random** (`txn::TableId`, 128 bits), drawn by the node
  that makes it, as a database's is, so nodes creating at once share nothing and
  refuse nothing of one another's. ALTER DATABASE keeps the database's. A commit of
  unknown end is settled by the ranges of the tables it makes and drops, which its
  settling read asks for: one there was made, or not dropped; one absent was
  dropped, or not made. Nothing else makes a range of that identity.
- **A table's range is made and ended by the commit that makes and drops its
  row**: CREATE TABLE writes the new range's header beside the catalog's rows
  (`RowWrite::Header`), DROP TABLE and TRUNCATE end the old one, so each is a
  commit over two ranges or more. A write to a range that is not there, or no
  longer, is answered `absent` and told as a table gone (1213).
- **Rows in memory follow the commit**: a transaction carries the table ids it
  makes and drops, and the Store makes and drops their rows where it finishes
  or settles that transaction, never the session. An aborted DROP TABLE thus
  loses nothing.
- **To test**: each statement's crash schedule (before the decision, after it,
  before the finish); an unknown CREATE TABLE settled after its session left;
  two nodes creating at once (one name; one id, two names); DROP DATABASE
  against CREATE TABLE both ways round; a refused DROP TABLE keeping its rows.

## The session's wait for a commit

Designed 2026-12-24. The code is on `feature/storage`, built, its tests
green.

- **A port in `kvasir/txn`** (`Commits`, `txn/commits.h`) takes the whole
  `Transaction`, the caller's executor and a done, and answers committed,
  refused or unknown. It prepares, decides, and finishes or rolls back on the
  Store, then posts the done, never inline. The node owns it, not the session,
  so a client that leaves in the middle of a commit strands no locks. On
  unknown it answers the client and goes on settling, the locks held until the
  outcome is known. It has its own deadline; `innodb_lock_wait_timeout` is for
  lock waits only.
- **A transaction with no writes** commits on the Store at once, as today.
  With writes, the session hands its transaction over where it commits now and
  resets its own state there; the wait comes at the statement's end.
- **A statement that commits last** (autocommitted DML, COMMIT, SET
  autocommit=1) keeps its outcome and is answered when the commit is. It is
  never run again: `SET @a=@a+1, autocommit=1` would count twice.
- **A statement that commits first** (BEGIN, and DDL's implicit commit) waits,
  then runs again and finds no transaction, as after a lock wait. BEGIN waits
  because WITH CONSISTENT SNAPSHOT must see the session's own last commit.
- **The wait cannot be forgotten**: the session's public execute throws
  `CommitNeeded`, as it throws a lock wait, and keeps the outcome; it is not a
  flag to be read, and a statement run before the answer is a logic error. The
  session does not know the port: its driver takes the transaction
  (`take_commit()`), commits it, and gives the session the answer
  (`commit_answered()`), which returns the kept outcome, or nothing for a
  statement to be run again. Refused is 1213 (40001). A statement that failed
  after its commit was handed over (`SET autocommit=1`, then an assignment
  refused) keeps its error, and the commit stands. A session destroyed with the
  transaction untaken rolls it back.
- **The command phase has two kinds of wait**, and its step says which. Giving
  up on a timeout is for lock waits only. The connection's done holds the
  connection until the commit's deadline at the latest; a finished connection
  ignores the answer.
- **One commit path.** `StoreCommits`, which decided on the node's own Store
  while the ranges adapter was written, went on 2026-12-24, when `Node` moved to
  `server::Storage`; its three tests are `LedgerCommits`' now.

## The ranges adapter

Designed 2026-12-24 from the code; proposed. Built and tested: the Store's
half (c29f646) and `LedgerCommits` over a fake ledger (`txn/ledger.h`,
`txn/ledger_commits.h`), and the real one, `RangesLedger` (74ecfd7).

- **Two pieces.** `LedgerCommits` is the `Commits` port over the Store: it
  prepares, asks, finishes, keeps the client's deadline and settles. It asks
  through a port of its own (`Ledger`): commit these tables' row writes,
  answered with the stamp; and read these rows strictly. The real ledger maps
  tables to ranges and is made of `RangeProposer`, `StampedCommitter`,
  `CrossRangeCommitter` and strict reads. The first is tested over a fake
  ledger, the second in the simulator.
- **Settling needs no verdict.** After an answer of unknown, or of refused,
  the adapter reads the rows and names the transaction wrote, strictly (first
  finishing any transaction whose intent they hold), puts what the range holds
  into the Store as one commit, and only then lets the locks go. Dannan sends
  nothing of a change after its done, so that read is ordered after it. It is
  tried again until it succeeds. Why not look the commit's id up: the applied
  window drops ids after 120 s, so in a long outage an id that is absent no
  longer means the commit took no effect. A refusal is settled in the same way
  because the copy was behind, and would be refused again.
- The client is told refused or unknown at once, without waiting for the
  settling; a ledger that does not answer is answered unknown at the adapter's
  own deadline.
- **A unique name is a row of the table's range** ("u" and the name, its value
  the row's key; a row is "r" and its key). It is written only when it is
  taken, moved or given up, so it has a stamp of its own, and the Store keeps
  that beside the name: `Rows::unique` becomes name to key and stamp, and
  `prepare()` gives the names written as well as the rows.
- `Store::settle(t, rows, names)` is new: `t`'s writes dropped, the given rows
  and names made the committed ones at their own stamps, visible as one
  commit, then the locks go.
- `CrossRangeCommitter`'s too_many_ranges has an answer of its own in
  `Commits::Answer`, told to the client as 1180 and not 1213, which would have
  it run again for nothing.
- `Commits::Answer::table_gone`: a table it wrote or locked rows of was dropped
  on this node since. Refused as any other, 1213, with its own text. A drop on
  another node is met in the ranges and told as refused.
- Settling reads every row written, and every name those rows were to hold, gave
  up, or hold as read: a name a row kept is not written, yet another node's
  commit may have freed it. A row read with a name not asked for is read again
  with it.
- **The real ledger, `RangesLedger`** (built and tested). It is given a
  function from a table to its `Range` (one range a table: the rows' keys do
  not name the table), one from a range to this node's one `RangeProposer` for
  it (the composition root makes and keeps them, since a node runs one
  `StampedCommitter` a range), the `CrossRangeCommitter`, the agreement and
  `Locate`. A commit in one range goes to its proposer, a wider one to the
  cross-range committer. A read asks every range at once, strictly; an intent
  on a row asked for is finished and all of it read again, up to 8 times; one
  still live, or a range that does not answer, is "not to be had now". Absent
  rows and names are told as absent, at stamp 0. Bytes that do not decode are
  told as not to be had, and the ledger tells a function it is given, at every
  read that meets them, for the composition root to log.
- **A row's value** is a format byte, the columns (each present or NULL), then
  its unique names; every count is bounded by the bytes left. A name's value is
  the row's key.
- Its simulator tests reuse `World` of `txn_cross_range_sim_test.cpp`: a commit
  in one table and over two; a refused one settled to the other node's row; an
  unknown one settled to what the ranges hold; an intent of a dead node met
  while settling; a live one not to be had, then had.
- Damaged range bytes (2e20359, 2 simulator tests, not yet built): a change
  that meets them fails and writes nothing (Dannan's). `SnapshotReader`
  answers none and tells the function it is given. `StampedCommitter`'s
  settling read answers unknown and tells nobody: `LedgerCommits` then reads
  the rows through `RangesLedger`, which does.
- Found, to settle with several nodes: a settling read of two ranges is not one
  snapshot of them, so another node's commit may show in one before the other.
  With one node nobody else writes, and the rows are locked.

- Found, to settle with several nodes: DROP DATABASE lists the tables in its
  node's copy. One whose copy lacks a table another node just made is refused
  over the database's row; settling reads the rows it wrote and so learns the
  new version of that row, not of the table; run again it would commit, and the
  table would be left in no database. So a refused change of the catalog must
  read the catalog's whole range before it runs again. With one node the copy
  is never behind.
- **What dead owners left** is swept for by the storage itself: `txn::Sweeper`,
  started once the storage has opened, brought forward by an event of the cluster
  and stopped with it, calls `Registers::sweep` with the cross-range committer's
  resolver. Nobody waits for it: a commit or a strict read that meets an intent
  finishes its transaction there and then. When it runs, and why no more often:
  the cross-range notes.

## What it must not bring

- **A smaller table than today.** One range is one register value, 16 MiB at
  most in DurableStore. Until folding (stage 2) or splitting, a table on disk
  would be capped where one in memory is not. So stage 1 is a branch, not a
  release: the setting for a data directory is not offered to users before
  stage 2 lands. The capability principle forbids the cap.
- **A second commit path.** A node with no data directory runs the same path
  over `MemoryStore`.

## The order

1. **Versions.** Commits that touch two tables need `CrossRangeCommitter`, so
   Dannan 0.16.0 (develop until tagged), while Dagda's develop is built on
   0.15.0. Dagda's branch `feature/dannan-0160` (c32134309, 2026-12-23) holds
   its develop on Dannan 0.16.0; its whole suite passes on that commit
   (Dagda's word, 2026-12-24). Link its shared prefix read-only (in
   since 2026-12-24),
   `/root/dagda-0160/dagda-prefix/usr` on the build machines (a COMMIT file
   beside it), on Dannan 5ad4c7ea in `/root/dagda-0160/prefix/usr`; it tells us
   before either is rebuilt.
   Read `durable_store.h` on that branch, not on develop. The interface is
   expected to hold; **the file format is not fixed before the tag**, so no
   data is kept across a pin, and a change to how a kept delta is checked may
   come (Dannan's chained Codec call). Nothing merges before both tags, and
   Dagda's is held until its keep-both is in (ACTIVE.md, Decisions).
2. **Stage 1, one node**, tests first:
   - *the kill schedules*, on Dannan's simulated disk, which crashes at a named
     point: killed before the commit's sync, after the sync and before the
     answer, and after the answer; and between the parts of a commit on two
     tables. After each restart: every answered commit is there whole, no
     refused one is, and an unanswered one is there whole or not at all;
   - the same for CREATE TABLE and DROP DATABASE;
   - an AUTO_INCREMENT value held by a committed row is not given again;
   - a store that may not vote is refused at start, not opened empty;
   - *one real kill*: `kvasir-node` as a process, SIGKILL while a client
     commits, started again on the same directory, driven by the real client
     library.
   Each is seen to fail with its rule taken out.
3. **Stage 2, folding**: older versions leave the register for Dagda objects,
   named by "manifest/<range>" in the head space.
4. **Stage 3**: `persisted` accepted by `--ack-level`, the data directory's
   setting, the docs, and the version comment no longer saying "in memory".

## Open

- Siblings of a manifest after a split are kept by Dagda until their owner
  settles them, and a blind write over them is refused (the maintainer,
  2026-12-24). As told to Dagda that day for its table (its keep-both draft 2,
  sections 7, 8 and 13): the head space is the only register space Kvasir
  holds, `keep_both`; a manifest is written conditionally, never blind, by
  whichever node folds, so two sides' manifests may differ. The folding node
  reads the range's agreement register strictly and writes the manifest it
  names, with its references, settling every token shown
  (`RegisterExpect::settling`). With no majority, or when the agreement names
  none of them, nothing is settled and every reference stays held. Whether the
  head space asks for a majority is still open; tell Dagda before stage 2 is
  coded. Safety does not rest on it.
- Whether reads can always be served from the copy in memory on one node:
  yes for stage 1. The data does not fit in memory in the end, so stage 2 also
  makes the copy a bounded cache.
- The device's syncs a second set the commit rate: measured in stage 1, on one
  node, not estimated here.
- The error a client gets when a commit's outcome is unknown. The design says
  it is told so, not that the commit failed, and can ask by id afterwards.
  Written as 1180 (HY000, ER_ERROR_DURING_COMMIT, "Got error %d - '%s' during
  COMMIT"), checked against the 8.4 error reference 2026-12-24. No error saying
  that an outcome is unknown was found there (about half the page read in full,
  the rest in summary). Proposed to the maintainer in the next question round.
