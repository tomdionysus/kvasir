# Commits across ranges, written before their code

Proposed, 2026-12-23. ACTIVE item 6, at the maintainer's order of 2026-12-23.
Built on Dannan develop and shipped on Dannan 0.16.0 (Decisions). It extends
`TODO/2026-11-20-commit-protocol.md`, whose one-range commit and whose
"intent is never laid twice" stand, and uses Dannan's stepwise transactions
(its `docs/guide/transactions.md`, "Values that are not registers"; the shape
confirmed with Dannan 2026-12-10). Kvasir writes no consensus and no atomic
commit of its own: the record, its one decision, its expiry and its
finishing are Dannan's.

## What it needs of the space

- Every replica of Kvasir's rows space publishes `Agreement::stamps_advert`,
  its store answering `keeps_stamp_floor()` true. Without it stamps order
  nothing (the guide, "The order of commit stamps"), so a node whose space
  lacks it refuses a transaction across ranges (1235, as today) rather than
  commit one unordered. OPEN (Dannan): whether 0.16.0's MemoryStore keeps the
  floors; Dagda's DurableStore must too, which goes to Dagda with step 2b.
- Each range is still one name in a slot. A slot's floor covers every name in
  it, so ranges sharing a slot only see their stamps run higher than needed,
  never lower (the guide).

## Stamps

A snapshot across ranges is a stamp, not a per-range position: a reader at S
takes, in every range, the newest version of each row at or below S. That
holds only if every commit, one range's included, carries a stamp that orders
it after every commit it follows. Dannan stamps what it resolves; a plain
change "has no stamp". So Kvasir's one-range commit becomes a stamped change:

- The range value keeps, with each row's versions, the commit stamp of the
  transaction that wrote it: the newest one's is the row's version, what a
  writer expects (2026-12-24; it was a position of its own until storage
  needed a committer's answer to tell it). It keeps the versions a live snapshot may still read
  (back to the oldest snapshot any node holds open, its horizon).
- Kvasir never chooses a stamp itself (Dannan, 2026-12-23): `raise_stamp`
  only raises the floor, a value below it is silently ignored, and the change
  function never sees the floor, so a stamp Kvasir picked could land below
  the floor; two rounds (learn the floor, then commit above it) race.
  Commit stamps are Dannan's, chosen at decide.
- A one-range commit has two correct paths. The stepwise transaction, written:
  `txn_begin`, one lay, `Transaction::commit`, one resolve, about three
  agreement rounds more than a plain change. And Dannan's stamped change (on
  its develop at 9cfb925a, 2026-12-23), whose adapter is next:
  `Agreement::change_stamped` hands the change a stamp above the slot's
  floor, its accept raises the floor to it, an acceptor refuses one at or
  below its floor and the change is made again above, and `Outcome::stamp`
  tells the stamp committed. It is never repeatable and gives no deltas.
- A snapshot read at S is an identity change on each range it reads, with
  `raise_stamp` S: no later commit in that slot then stamps at or below S
  (on Dannan's develop at 91b7a856). It costs a writing round per slot read,
  once per snapshot. It orders only stamped changes of its own name, so it
  goes through the range's register name, which all the range's rows share.

Stamps order only what one transaction follows (overwrites, reads under its
lock, or a guard); transactions sharing nothing are not ordered by real time
(Dannan, 2026-12-23). That is what REPEATABLE READ and READ COMMITTED need of
a snapshot: it never holds a later write without the one it followed.

## One seam for a commit's stamp

The coordinator, 2026-12-23: either way of stamping a one-range commit must
fit behind one seam. The range proposer takes a batch and gives each commit
its verdict and stamp through one port, `RangeCommitter` (built in the
composition root, faked in tests), with two adapters:

- **stamped**: one stamped change per batch, the stamp handed to the change
  function (needs Dannan's stamped change, asked).
  Dannan's sound form (2026-12-23, recommended for 0.16.0 after the
  snapshot raise, about a day and a half; placing it is the coordinator's):
  the accept carries the stamp, each acceptor refuses it when its slot's
  floor is at or above the stamp, telling the floor, and the same accept
  raises the floor; the proposer retries at max(highest floor told + 1,
  now). PLACED in 0.16.0 by the coordinator (2026-12-23), built after the
  snapshot raise. The acceptor's check closes the fast-path and per-name holes; the
  rule below (one range, one name) is kept all the same.
  Its conditions (Dannan's review, 2026-12-23): no `change_deltas` (Kvasir
  uses none); the change is not `Changed::repeatable` under a stamp, so an
  earlier attempt's lower stamp is never committed by another proposer, and
  an unknown outcome is settled by reading the commit id back, as on one
  range today; on the fast path the accept's answer carries the floor and an
  accept is refused when the floor has risen past the stamp (Dannan's
  recommendation, one round kept). Promises are per name and the floor per
  slot, so a stamp is ordered only against what goes through the same name:
  every raise and every follow for a range goes through that range's own
  name (a snapshot's raise, a lay, a resolve's write, a stamped commit), and
  nothing of a range goes through another name of its slot.
- **stepwise**: per batch, `txn_begin`, one lay of the whole batch, a commit,
  one resolve at the commit stamp; the batch is one Dannan transaction, so
  its commits share a stamp, which orders them no worse.

A commit across ranges always takes the stepwise path, with one lay per
range. The range value, the lay-twice rule, reads and the simulator's
schedules are the same under either adapter, and each schedule runs under
both.

As written (2026-12-23, `kvasir/txn/range_committer.h`): the port is
`RangeCommitter::commit(commits, done)`, one answer per commit, with a
committed one's stamp. The applied window keeps that stamp beside the verdict:
a commit met again by a later attempt was written at the first one's. The
proposer batches onto it and keeps a batch's commits row-disjoint, holding a
commit that shares a row for the next batch: so a lay retried after an
unknown outcome is told laid by its first row alone, and two commits of one
batch can never both be answered committed over one row. `StepwiseCommitter`
gives its `resolver()` to Dannan for its own commits and, later, for the
root's sweeps and finishers. A lay whose outcome is unknown is aborted, and
its commits answered refused: the resolve is the node's next change of the
range, so the lay never takes effect after it, and the resolved set refuses
it if it arrives later.

## The range value, format 2 (2026-12-23, in hand)

`kvasir/txn/range_commit.h` on `feature/cross-range`. A batch holds three
operations: Commit (one range, stamped), Lay and Resolve (a part of a Dannan
transaction). Each row keeps its committed versions newest first with their
commit stamps, back to the batch's horizon (the oldest open snapshot), and
at most one intent (the TxnId, record slot and new value; the value before is
the newest version, so it is not stored twice). The resolved ids and their
floor are in the value; resolved ids begun before the batch's
`forget_before` go, raising the floor, but never past a laid intent.
`read_at(state, key, S)` gives the newest version at or below S and the
intent, which the reader settles with `txn_state`.

FOUND 2026-12-23: format 1's applied map (`CommitId` to verdict) duplicated
Dannan's `OperationId` and `AppliedWindow` (`dannan/agree/operations.h`,
rule 3 of the stack) and was never trimmed, so a range's value grew with
every commit. Format 2 keeps Dannan's window (bounded by count and horizon,
its refusals told as `not_applied` or `unknown`); a Commit's id comes from
`Agreement::operation_id` and carries its issue time; the change is given
the proposer's wall clock. Format 1 was never stored (memory only, not yet
wired into the server), so it is refused, not read.

## A commit across ranges

1. **Statement time** is as on one range: each row's lock at its range's
   proposer, and each written row's expected version recorded.
2. **Begin.** At COMMIT, with writes in more than one range, the coordinator
   counts the ranges (at most `max_txn_parts`, 256; see "Gaps") and calls
   `txn_begin` in the first range's slot, with the hybrid clock and a
   lifetime that outlasts every lay and the commit.
3. **Lay.** Each range's proposer takes a lay in its next batch: the
   transaction's id and record slot, and for each row its expected version
   and new value. Inside the change, as for a commit, the lay is refused whole
   when a row's version is not the expected one, when a row holds another
   live transaction's intent (1213: a commit that meets a live intent refuses
   itself, confirmed 2026-12-10), or when its id is known resolved or at or
   below the floor (the protocol note's lay-twice rule). Otherwise each row
   holds an Intent: the id, the record slot, the kept row (`Intent::kept`) and
   the new row. The change passes `raise_stamp` 0, and the proposer hands back
   `Outcome::stamp_floor`.
4. **Commit.** Once every lay committed, `Transaction::commit(slots, after,
   resolver)`, with `after` the highest stamp floor told and the transaction's
   read snapshot. A refused lay, or an unknown one, ends in
   `Transaction::abort(slots, resolver)` and 1213 or an unknown outcome.
5. **Resolve.** The resolver puts a resolve in the range's next batch: for a
   committed transaction each intent becomes its new row at the commit stamp,
   the change passing `raise_stamp` the commit stamp; otherwise each row goes
   back to its kept value. Either way the id joins the range's resolved ids.
   It is idempotent by id, called for every slot named, laid or not, perhaps
   more than once and from any node (Dannan's contract), so a resolve for an
   id with nothing laid is remembered too.
6. **Answer.** The client is answered at the commit, at the level it asked
   for, as on one range; `TxnOutcome::unknown` is answered as unknown, and the
   record settles it.

As written (2026-12-23): `CrossRangeCommitter` does steps 2 to 5, its
range map a `Locate` the root gives it; a slot it does not know is refused
before anything is begun, as is a transaction past `max_txn_parts`, with
its own answer so the server can name the difference from MySQL. The lays
go out together, one change per range; its resolver and
`StepwiseCommitter`'s are one function, `resolve_range()`.

On `feature/storage` (1a3f1a3, not built) a slot holds any number of ranges, and
`commit`, `finish`, the resolver and `SnapshotReader::read` are changed for
it: `2026-12-24-storage-design.md`, "Several ranges share a slot".

## Meeting an intent

- A current read or a writing statement at a range's proposer that meets a
  decided transaction's intent finishes it (`txn_finish` with Kvasir's
  resolver); a live one makes the statement wait, under its lock wait
  timeout (1205), as a row lock does.
- A snapshot read at S raises each slot's floor to S as it reads it (above),
  and one that meets an intent asks `txn_state(..., at = S)`:
  pending, the floor is raised so it commits above S and the kept row is read;
  committed above S, the kept row; committed at or below S, the new row.
- Each node sweeps for what nobody meets (`Registers::sweep`, Dannan's
  `txn_sweep` with the resolver): `txn::Sweeper`, which `server::Storage` starts
  once it has opened, says when. The first comes 15 seconds after that or after
  an event of the cluster, the next an hour after one that left nothing and five
  minutes after any other; each has 20 seconds. Every node sweeps, for each
  goes through the records its own store holds. With a replica down every slot's
  records are finished, and the cleared records' names are left for a later one,
  since a name is forgotten on every replica or not at all (Dannan 455e77b4;
  before it a sweep stopped at the first such slot).

### The snapshot read

As built (19b1381): `SnapshotReader::read(slot, keys, snapshot,
done)` gives the rows of one range as they stood at the snapshot. Its read is
an identity change of the range's register raising the floor to the snapshot;
if the floor told is lower (a store that keeps none), it answers nothing
rather than guess. It finishes no intent and waits for no writer. A
transaction whose record is gone is met again on a second read; an intent of
it still there was never committed, so the kept row stands. An aborted one
reads as the kept row.

`CrossRangeCommitter` tells a commit's stamp with its answer: a session's next
snapshot is taken no lower than its last commit, or a node whose clock is
behind would not show a session its own commit. Between sessions on different
nodes no such order is given: a snapshot may miss a commit answered just before
it elsewhere, by up to the clocks' difference. The design accepts this
("Time").

As built (6995f44): `CrossRangeCommitter::finish(slot,
intent, done)` calls `txn_finish` and answers finished (read the range
again), live (wait, and meet it again) or unfinished (no answer in time). A
committed transaction is resolved in every range it wrote. One that never
committed is put back only in the range it was met in, because its record
does not name its ranges; the others are put back as they are met. No
statement calls it yet.

## The stamped adapter (written 2026-12-23 on the branch, not yet built)

`StampedCommitter`, the second `RangeCommitter`, in `range_committer.{h,cpp}`:

- One `Agreement::change_stamped` on the range's name for the whole batch. Its
  `StampedChange` is handed the stamp and applies the batch's `Commit`s at it.
  Each `Commit` takes its id from `Agreement::operation_id()` and its issue
  time from an injected wall clock; `now` is the injected hybrid clock.
- A verdict of committed is committed; refused and `not_applied` are refused
  (no effect); `unknown` is unknown.
- An unknown outcome is settled by one strict read of the range: an id in its
  applied window gives its verdict, and an id absent took no effect, as the
  read is ordered after the change. If the read fails, the answer is unknown.
- The applied window must be released. FOUND by reading: at Dannan's defaults
  (1024 ids, 120 s) a full window refuses new ids, so a range would take about
  8 commits a second. So the window is written in `WindowEncoding::v3` (no
  0.15 node ever holds a range) and each batch releases its issuer's ids below
  the lowest this committer still has open on the range. Ids are open until
  their commit is answered. One committer per range and node, so nobody else
  issues that node's ids there.
- Its tests, in `txn_commit_sim_test.cpp`: a commit whose answers were lost is
  settled by the read; more commits than the window holds, inside its horizon,
  all commit; proposers on every node batch through it and stay safe. In
  `txn_range_commit_test.cpp`: the stamp handed in is the one committed at, and
  a release makes room and keeps what is open. The mutants e1 to e5 are in
  `build/mutants-stamped/`.

## What the simulator proves

Named schedules in `txn_cross_range_sim_test.cpp`, each run once, each also
run once with its rule taken out and seen to fail (the maintainer,
2026-12-11):

1. **Atomicity.** A transaction over two ranges with its coordinator killed:
   after the first lay, after every lay, after the commit before any resolve.
   No reader sees one range's write without the other's; every decided record
   is finished by `txn_finish` or `txn_sweep`.
2. **Isolation.** List appends across two ranges from several nodes, with
   snapshot reads: `check_isolation` finds no anomaly at `snapshot` and
   `read_committed`.
3. **The one rule.** Two transactions writing one row from one version, one
   across ranges and one on that range alone: at most one commits.
4. **Stamp order.** T2 overwrites T1's row and writes another range; a
   snapshot holding T2's write in that range holds T1's too, the clocks of
   the nodes skewed either way.
5. **Unknown settles, and a lay is never laid twice.** A lay delivered again
   after its transaction resolved lays nothing.

## Gaps

- `max_txn_parts` (256) bounds the ranges one transaction writes; MySQL has no
  such bound. Reported 2026-12-23; a shared ask with Mimir, which Dannan
  places in 0.17.0. Until it lifts,
  Kvasir counts the parts before laying and refuses past it with a stated
  reason, documented as a temporary difference from MySQL.
- A range is one register value, so its rows and their kept versions are
  bound by Dannan's value limit (already in the plan's gaps).

## Not in it

Range moves, splits and merges; the range map in slot registers; `persisted`.
