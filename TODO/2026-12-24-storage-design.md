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
3. **The session waits as it waits for a lock**: the command phase already
   answers `waiting` and is resumed by a posted wake. A commit's wait differs in
   one way: the statement is not run again on resuming, its outcome is kept
   and answered. The same holds for an autocommitted statement and for DDL's
   implicit commit.
4. **The catalog is rows in a range of its own** (databases, table
   definitions, the next table id), so DDL is a commit like any other, atomic
   across a crash: DROP DATABASE of many tables is one change.
   `catalog::Catalog` becomes its copy in memory.
5. **AUTO_INCREMENT and hidden row ids**: the counter's new value is written
   in the commit that used it, so a value a committed row holds is never given
   again after a restart. A value taken by a transaction that never committed
   may be, as the manual allows for InnoDB after a crash.
6. **Opening**: open the DurableStore; if it may vote, read the catalog's range
   and then each table's, and fill the copies; then listen. A store that may
   not vote is never started as empty: with peers it recovers from them, alone
   it refuses to start and names the directory.
7. **`fresh`** is given by an explicit first-start action by the operator, never
   guessed from an empty directory: a missing mount looks the same.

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
   its develop on Dannan 0.16.0; its last two mended cases wait for a machine.
   Dagda's answer (2026-12-24): link its shared prefix read-only,
   `/root/dagda-0160/dagda-prefix/usr` on the build machines (a COMMIT file
   beside it), on Dannan 5ad4c7ea in `/root/dagda-0160/prefix/usr`; it tells us
   when the cases pass and the prefix is in, and before either is rebuilt.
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
  2026-12-24). Folding settles them by the manifest the range's agreement
  register names; how, by Dagda's keep-both draft 2, before stage 2. Whether
  the head space asks for a majority is still open.
- Whether reads can always be served from the copy in memory on one node:
  yes for stage 1. The data does not fit in memory in the end, so stage 2 also
  makes the copy a bounded cache.
- The device's syncs a second set the commit rate: measured in stage 1, on one
  node, not estimated here.
