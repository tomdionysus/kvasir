# Kvasir on the cluster design (2026-12-26, proposed)

How Kvasir's spaces, identities, calls and refusals fall on Dannan's cluster
design, draft 4f. Nothing here is built unless it says so. Where this and
`2026-12-24-storage-design.md` differ, this wins; the ack levels are unchanged.
Not used: the change over several keys of one set, until its model passes.

## What rests on an answer from others

1. **Dannan's transaction record.** Kept (draft 4g): a commit over several ranges
   uses it, with intents on rows. Its header is not written yet. One condition is
   sent, unanswered: a reader that meets a pending record leaves it decided that it
   commits only above the reader's snapshot.
2. **Slots of several register tables.** Answered yes (draft 4g): one transaction
   may name registers in any slots of any spaces, so CREATE TABLE can commit the
   definition and the first range together. The sweep ends before a space that holds
   lays, or the record, is ended.
3. **The stamped change, the floor and the results.** Taken into draft 4g. The engine
   has no read at an earlier stamp: a snapshot is a strict read that raises the floor,
   and Kvasir picks the versions from the range's own value.

## Spaces

One system, `kvasir`; one domain, declared fixed, so its directory entry never
changes.

| Register table | Slots | Replicas | Holds |
|---|---|---|---|
| `catalog` | 1 | all who store | databases, table definitions, views, users, roles, grants |
| `rows` | fixed at birth | the cluster default (three, proposed) | the ranges of every table on default settings |
| one a table, named by its identity | fixed at birth | the table's own count and spread | that table's ranges |

- **Why the catalog is with all who store.** Its deciding half is then more than
  half of the cluster: a DDL statement works exactly when the member list can
  change, never needs all members, and any node, cut off and restarted, still has
  the definitions and the users to serve what it holds. The cost is that a DDL
  statement writes to every node. It is rare, and rows never pay it.
- **Why default tables share one.** An own register table costs a directory birth
  and a set to move for each table.
- The catalog is one register today and so has a size limit. It is split as a
  table is (below) before the limit is offered to anyone.
- A table moves between `rows` and its own by a copy and one commit. Later work.

## Identity

- Databases, tables, views, users and roles get 128 random bits when made. A name
  is an attribute. TRUNCATE gives a table a new identity, as it gives a new id now.
- The unique row for an id in the catalog, and the id counter, go: nobody proposes
  the next number any more.
- A range is named `<table identity>/<range identity>`, both random. A name is
  never used twice, so a range that has ended needs no mark left behind.
- AUTO_INCREMENT counters stay in the table's ranges, as built.

## A range is born, and an absent one is never empty

Found while writing this. `commit_change` reads a register that is not there as a
range with no rows (`txn/range_commit.cpp`, `changed_by`), so the first commit
makes it. Under the new design a set can be re-formed after losing its holders,
and a register can then be missing whose rows were acknowledged. The table would
read as empty and take new rows over the loss. It also lets a commit from another
node bring back the range of a dropped table.

The rule:

- Only CREATE TABLE, TRUNCATE and a split make a range. A row commit that meets an
  absent one changes nothing and is answered so.
- The catalog names the range and the register is absent on a strict read: the
  table's data is lost. Statements on it are refused by name, an operator is told,
  and nothing is written there. It is never "no rows".
- The catalog, read again, no longer names it: the table was dropped, 1146.
- The catalog's own register absent on a founded cluster is the same loss, and is
  not a first start. What tells them apart is the loss mark of the catalog's set
  (`txn::ClusterEvents::lost`), not the `member` event with the cause founded, which
  is told once and is gone after a crash. With no mark, a strict read that finds
  nothing proves that there was never a catalog, and it is made; with one the node
  does not open: "the catalog is lost: " and the cause.
- While the cluster is not there for this node yet (`waiting()`: not founded, joining,
  the domain not reached) neither a failed read nor an absent catalog says anything:
  the opening waits, uses up no try, logs each reason once, and reads again when an
  event is told.
- For the adapter: the making is sent after the read that found nothing, so a set
  re-formed with a loss in between must refuse it. It carries the formation read under,
  or the mark is read again with it; red first.

This also keeps the promise to the coordinator for stage 2, that "not found" for
something a committed record names is never read as "no such row".

## DDL

- **CREATE TABLE, default settings:** one commit over two ranges: the definition in
  `catalog`, and the birth of the table's range in `rows`. DROP and TRUNCATE the
  same way, the old range ended in that commit. Nothing is left over by a crash.
- **Ending a range** lays its intent on the range itself, not on a row, so a row
  commit that is already laid finishes first and a later one is refused.
- **CREATE TABLE with its own count or spread:** the register table is born in the
  directory, which no transaction covers. So: a `making` row is committed in the
  catalog; the register table is born; one commit makes the range and turns the
  row into the definition. A `making` row is not seen by any statement but holds the
  name. A node that finds one left behind removes the row, conditional on its
  version, then ends the register table. The maker's last commit is conditional on
  the same version, so exactly one of the two wins, however slow the maker was.
  DROP is the reverse, by a `removing` row.
  Open: a birth that lands after the end was asked for leaves an empty register
  table that nothing names. Harmless, but it is never collected.

## The range map

Needed once a table can split; until then the definition names the one range.

- The map is part of the table's definition: low key and range identity, in order.
- Each range carries its own bounds and refuses a key outside them, so a node with
  an old map is corrected by the refusal and reads the map again.
- A split is one commit: the old range ended, two born, the map changed. It
  waits for the intents laid in the old range to finish.
- Unique names live in the table's range today. With more than one they need
  ranges of their own, by index, and an INSERT is then a commit over several.

## Which kind each call is

| Call | Kind | Cut off from the majority |
|---|---|---|
| COMMIT at `decided` or `replicated`, standard tables | decided, every condition in it | refused at once |
| COMMIT at `ephemeral` or `persisted` | held on this node, then decided | accepted, decided later, can be refused then |
| DDL, users and grants, on either kind of table | decided | refused at once |
| a current read (SELECT, FOR UPDATE, FOR SHARE) | strict read | refused at once |
| a read in a session that opted in to stale reads (ruling 25) | local read | answered, where this node holds the range |
| signing in | local read of the catalog | answered |
| INSERT, UPDATE, DELETE on a mergeable table | merged, this node's own guard | accepted |

Nothing in SQL is an outside protocol's optional condition: a WHERE chooses rows.

## Refusals, as the client sees them

At COMMIT the answer is 1180 and the transaction is rolled back at once (written,
not yet run). Elsewhere proposed: 1297 (HY000, "Got temporary error %d '%s' from
%s") for what passes by itself, 1296 ("Got error %d '%s' from %s") for what needs
a person. MySQL uses both for its own cluster engine. To check in the 8.4 error
reference before they are written.

| Reason | What Kvasir does |
|---|---|
| `change_pending` | as the next row; see below |
| `no_majority`, `lease_wait`, `arriving`, `not_caught_up`, `joining`, `leaving` | 1297 at once; a commit 1180 |
| `directory_recovering` | only a birth or an end of a register table: 1297. Everything else goes on |
| `not_founded` | no statement is served; the refusal names the found command |
| `stores_lost`, `store_unavailable` | 1296, naming the store |
| `retired`, `not_a_member`, `other_founding`, `other_cluster`, `chains_differ` | 1296; an operator is told |
| `capability_missing`, `version_refused`, `format_not_read`, `options_differ` | 1296; a fault in an upgrade |
| `space_ending`, `domain_ended` | the catalog is read again: 1146 if the table went |
| outcome not known | 1180 saying so; settled in the background, as built |

`change_pending` is told only by a register that holds an intent of Dannan's own
change over several sets (4f, 4.7). Kvasir's wide commits do not use it: their
intents lie in Kvasir's own values and are met and finished by Kvasir. So none of its
registers can hold one, and no retry is built for it. That is to be looked at again if
Kvasir ever asks Dannan for such a change.

## Events, and the copy in memory

- **`set_reformed`** comes before the first decided answer of the new formation.
  Every row held in memory from that set is dropped before the call that tells of it
  returns; there is no acknowledgement. Each of its tables is read again when a
  statement next needs it. An open transaction that read from it is refused
  with 1213, at its next use of the table or at COMMIT, since what it saw may be gone.
  A commit already handed over is left to its decision, and its table read once more
  after it.
  When the set is the catalog's, the catalog alone is dropped; rows held of other sets
  stay. Read again, it leaves unread the tables it defines that are not held, and
  drops those held that it no longer defines. A running node never makes a catalog: an
  absent one is lost.
- **`founded_over`**, and an event that may have been missed: every table is dropped
  in the same way, the catalog with them. The node goes on listening.
- Both come to Kvasir through one port, `txn::ClusterEvents`, which tells of one slot
  or of all of them. It tells too that this node's standing is another (founded, joined,
  cut off, in contact again): that drops no rows, and a node that opened on the catalog
  it held drops that alone once it is in contact. A node of one is told nothing.
- A statement, a COM_STMT_PREPARE, a COM_INIT_DB and a sign-in that names a database
  each wait for a dropped catalog to be read, and are answered by name if it cannot be.
- **The hand-over** of a former member's decided values: shown to an operator,
  none applied.
- **`set_moving`** changes nothing: a commit goes to whichever formation is open.
- **The standing hold**, for any member and all of Kvasir's data, is placed by the node
  that finds no catalog, before it makes one: so no table is ever without it having been
  placed, whatever stops a node between the two, and one an operator ended is not placed
  again. An operator ends it for one member by Dannan's own act. Until then the sets that lost a majority wait, and the rest re-form by consent.

## A node's start

| State | What a client meets |
|---|---|
| not founded, no store | not served; the log and Status name the command |
| member, majority in reach | as now: the catalog and the ranges read, then listening |
| member, cut off, restarted | listens after reading the catalog locally; each call as in the table above |
| stores lost | listens; the lost data refused by name |

A domain that has not reached the node yet (`no_entry`, draft 4g) is waited for: 1297 by
name to a client, 503 on the admin API, and the opening goes on at the event. It is
never an absent range, nor a lost table. No code meets it before the adapter over
Dannan's contract 2; its red test is owed with that.

Written, not yet built: `Opening` reads the catalog alone, the node listens, and a
table is read when a statement first needs its rows. A member cut off reads the
catalog as it holds it (`Ledger::read_table_held`), warns that it may be old, and
forgets it once a majority is in reach, so that it is read strictly when next needed.
One that does not hold it waits; it makes none, and calls none lost. Until the adapter
over Dannan's contract 2 there is no local read below `Registers::read_held`, and
nothing tells a node that it is cut off.

## What goes

The replica set of itself and the adverts in a local map, which are `server::Alone`'s
and no longer `server::Storage`'s: `Alone` goes whole when the adapter comes; numbered
table ids and their counter; `Locate`; `SlotRanges` reading the catalog to find
which ranges a slot holds, if the record can name the ranges it laid in.

## Red tests, over the fake, before the code

1. A row commit on an absent range writes nothing.
2. An absent range the catalog names is refused as lost, on SELECT, INSERT and at
   opening; one it does not name is 1146.
3. A commit laid before a DROP finishes; one after it is refused.
4. Two nodes make one name: one wins, and the loser leaves no range behind.
5. A left-over `making` row: the cleaner and the slow maker, both ways round.
6. Each reason reaches the client by its name: a commit's 1180 says which.
7. `directory_recovering`: rows commit, a default CREATE TABLE commits, one with
   its own count is refused. The first two hold as built, since neither is a birth in
   the directory; the third comes with tables of their own count.
8. Not founded: no statement is served.
9. Cut off and restarted: signs in, an opted-in read answers, a commit is refused
   at once.
10. `set_reformed`: no row from before it is served after it.
11. `no_entry` for Kvasir's domain: waited for, no catalog made, no table lost.
12. The same on one node and on three (the maintainer's word of 2026-12-25).

## Order

1. The absent range, and birth in CREATE TABLE. It is right on today's Dannan too.
2. Random identities.
3. Refusals by name.
4. Start: the catalog first, ranges when asked for.
5. The register tables, events and hold, over fakes until Dannan's step 7.
6. Splits.
