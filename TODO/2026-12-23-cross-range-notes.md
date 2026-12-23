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

- The range value keeps, beside each row's position, the commit stamp of the
  transaction that wrote it, and the versions a live snapshot may still read
  (back to the oldest snapshot any node holds open, its horizon).
- A batch's change passes `raise_stamp` so the slot's floor reaches the
  batch's stamp in the same accept. OPEN (Dannan, asked 2026-12-23): the
  change's function does not see the floor, so how the stamp is chosen: the
  hybrid clock's now passed in (and what happens when the floor is above it),
  or two rounds (learn the floor with `raise_stamp` 0, then commit above it).

Stamps order only what one transaction follows (overwrites, reads under its
lock, or a guard); transactions sharing nothing are not ordered by real time
(Dannan, 2026-12-23). That is what REPEATABLE READ and READ COMMITTED need of
a snapshot: it never holds a later write without the one it followed.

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

## Meeting an intent

- A current read or a writing statement at a range's proposer that meets a
  decided transaction's intent finishes it (`txn_finish` with Kvasir's
  resolver); a live one makes the statement wait, under its lock wait
  timeout (1205), as a row lock does.
- A snapshot read at S that meets an intent asks `txn_state(..., at = S)`:
  pending, the floor is raised so it commits above S and the kept row is read;
  committed above S, the kept row; committed at or below S, the new row.
- Each node calls `txn_sweep` with the resolver now and then, from a timer the
  composition root owns, and after a member is lost (Dannan has no timer).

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
  such bound. A cap from a lower layer: to the coordinator, for Dannan, before
  anything is built around it.
- A range is one register value, so its rows and their kept versions are
  bound by Dannan's value limit (already in the plan's gaps).

## Not in it

Range moves, splits and merges; the range map in slot registers; `persisted`.
