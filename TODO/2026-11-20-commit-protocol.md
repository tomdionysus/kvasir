# Kvasir's commit protocol (step 3), written before its code

Proposed, 2026-11-20. The design (`TODO/2026-11-15-kvasir-design.md`, "Shape",
"Transactions", "Proving it") says the commit protocol is written down, Kvasir's
model and level rules supplied, and the protocol passed through Dannan's
simulator before the cluster is built. This is that text, for commits on one
range. A transaction across ranges waits on the stack's atomic commit across
replica sets, which is Dannan's (its stack plan's item 26, for 0.12.0; Dannan
writes its design first and Kvasir and Mimir confirm it before code). Kvasir
writes no cross-range protocol of its own; until it lands, such a
transaction is refused (1235), never committed partly.

## What is built on

- Dannan 0.10.0's agreement (`dannan/agree/agreement.h`): a range is one
  name in a slot of Kvasir's rows space; a commit batch is one `change` on
  it. `change` takes one name, which is why a cross-range commit waits for
  item 26.
- The acceptors' store: `agree::MemoryStore` now, which makes a commit
  `decided` (a majority holds it in memory). Dagda's durable AcceptorStore,
  under the same interface, makes it `replicated` (Dagda's 0.4.x or 0.5.0).
- Dannan's simulator and checkers (`dannan/test/fixtures/sim/`), linked as
  `dannan::sim_checkers`.

## The range's state and the one invariant

A range's value is its rows, each with the version (the commit id) that last
wrote it, and the set of commit ids it has applied within the dedup window.
Kvasir's local store (`txn::Store`) holds each node's copy as versions, as it
does today.

**Invariant**: a replica's state equals the agreed sequence of its range's
changes, applied in order, up to the position it reports. Nothing else ever
writes a replica.

## A commit on one range

1. **Statement time.** A writing statement takes its row locks at the
   range's proposer, as `txn::Store` takes them today, and reads each row it
   will write with a locking read. It records, for each row written, the
   version it read (its expected version) and the new row.
2. **Commit.** The coordinator (the client's node) sends the transaction's
   write set (row, expected version, new row) and its commit id (node,
   incarnation, sequence) to the proposer, which puts it in its next batch.
3. **The change.** The batch is one `change` on the range's name. Its
   function, given the current state, applies each transaction in batch
   order:
   - if the commit id is already applied, it is skipped and answered as
     committed (a retried change applies nothing twice);
   - else, if every written row's current version equals the expected
     version, its writes are applied and it is committed;
   - else it is refused whole (1213, "Deadlock found when trying to get
     lock; try restarting transaction"), and nothing of it is applied.
   The function is deterministic and idempotent by commit id, so it sets
   `Changed::repeatable`.
4. **Answer.** At `decided` the client is answered once the change commits;
   at `replicated`, once it commits on a store that syncs before answering.
   At `ephemeral` the client is answered after step 2's local checks and the
   batch is decided after; a refusal after the answer is recorded
   (`kvasir.refused_commits`), as the design says. `persisted` waits on
   Dagda's node-local log.
5. **Unknown.** An `unknown` outcome (the change may have taken effect) is
   settled by reading the range back: the commit id is in its applied set or
   it is not. The client of a `COMMIT` not settled in time is told the
   outcome is unknown and can ask by id (the design).

**Why this holds the one rule** ("two transactions never both commit writes
to one row unseen by each other"): every write is checked inside the agreed
change against the row's current version, so the second of two writers to a
row from one version is refused, whichever proposer ran which batch and
whatever locks were lost. The proposer's locks make the common case wait
rather than fail; safety rests on ballots and the version check alone, as the
design says ("Safety rests on ballots alone").

**Reads** that must be current go to the proposer, which confirms its ballot
with one majority round (`Agreement::read`); a snapshot is a version
position, so a reader never sees part of a batch.

## What the simulator proves

Each test runs real `Agreement`s and Kvasir's change function in Dannan's
`World`, under the faults it can inject: messages dropped, duplicated and
delayed; acceptors crashed keeping only what they synced, restarted, and
wiped; partitions; correlated kills (several nodes in one event). Every fault
is recorded in the `History`.

1. **Isolation.** Clients on several nodes run transactions over a few rows
   as list appends (Elle's encoding), with reads. `check_isolation` must
   find no anomaly at `snapshot` (REPEATABLE READ) and at `read_committed`,
   ordered by session.
2. **No lost or doubled write.** Every append answered as committed is in the
   final state exactly once, unless `loss_excused` excuses its loss at the
   level it was answered at, given the recorded faults. No refused or
   unanswered append is in it.
3. **The one rule.** Two writers of one row from one version: at most one
   commits: with both sent at once, with one overtaken between its promises
   and its accepts, and with a proposer killed while its commit is on itself
   and one other.
4. **Unknown settles.** A change whose outcome was `unknown`, read back,
   gives one answer, and a retry never applies it twice.

Each is a named schedule in `txn_commit_sim_test.cpp`, written down and run
once, that forces the interleaving or the fault; none is searched for over
seeds (the maintainer, 2026-12-11). Each schedule is also run once with its
rule taken out, and must then fail.

## Across ranges: an intent is never laid twice (2026-12-10, proposed)

For Dannan's atomic commit (its `TODO/2026-11-29-atomic-commit.md`); nothing
is built. A lay request delivered again after its transaction resolved must
not lay: while the record still says committed, whoever met the intent would
put the old value over a later write. The check of each row's expected
version is not enough: a row inserted and since deleted is absent again, as
the stale request expects.

- A range's agreed value keeps the ids of the transactions it has resolved,
  and a floor. A lay is refused when its id is among them, or when the id's
  begin stamp is at or below the floor.
- A resolve for an id with nothing laid here is remembered too, so a lay
  that arrives after it is refused.
- Dropping an id raises the floor to its begin stamp, in the same change.
  So safety needs no bound on how late a copy arrives and no clock; only how
  long ids are kept does (proposed: twice the record's expiry), and one
  dropped too soon costs a slow transaction a 1213, never a wrong value.
  An id whose intents are still laid is never dropped or passed by the floor.
- Dannan's side (agreed 2026-12-10, not built): an id's first 8 bytes are its
  begin stamp, and the resolver is called for every part in the list, laid or
  not, possibly more than once, so it is idempotent by id. If the owner dies
  before resolving and nobody finishes the transaction, a part may never be
  called, and a late lay can land there: harmless, as its record is gone or
  expired and whoever meets the intent puts the kept value back.
- Ids and floor are part of the range's value: they move with it, a split
  gives both halves all of them, and a merge takes the union and the higher
  floor.

## Not in this step

Cross-range transactions (Dannan's item 26), ranges' splits, merges and moves, the
range map in slot registers, folding into Dagda chunks, and `persisted`.
