//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "dannan/contract/thread_safety.h"
#include "kvasir/txn/table_id.h"

// A node's rows, in memory (step 2a): every table's rows as versions, each
// stamped with the commit that wrote it, and the transactions that read and
// write them. Step 2b replaces it with each range's state in Dagda, in the
// cluster's shape whatever the node count (the design's "One truth" and
// "Transactions"); the shape of a transaction is the design's: writes buffered at the
// coordinator, row locks taken as they are written, a snapshot per
// transaction (REPEATABLE READ) or per statement (READ COMMITTED), and every
// write of a transaction made visible at once by its commit.
//
// Rows are keyed by bytes that sort as the table's primary key does (the
// caller encodes them; a table with no primary key keys rows by a hidden row
// id). A unique key is a lock name too, so two transactions inserting one
// value contend for it. The store knows nothing of SQL types.
//
// Waiting: a writer that meets another transaction's lock is told who holds
// it, and may wait for that transaction to let its locks go (InnoDB's lock
// wait); the store refuses a wait that closes a cycle (a deadlock). The
// deadline is the caller's.
//
// Thread safety: every operation takes the store's one lock, held only for
// the operation; safe from any thread. No operation waits on anything else.
namespace kvasir::txn {

// Each column's value as stored, in the text a client is sent; nothing for
// NULL.
using Row = std::vector<std::optional<std::string>>;

class Store;

// Thrown by whatever would read or change the contents of a table marked unread
// (Store::mark_unread), or needs more of its values than this node has drawn
// (Store::draw_values), before it changed anything. Whoever ran it undoes its
// statement, has the store given what it lacks of the table (Tables), and runs it
// again.
class TableUnread : public std::runtime_error {
 public:
  explicit TableUnread(TableId table) : std::runtime_error("table " + table.text() + " is not ready yet"), _table(table) {}
  TableId table() const noexcept { return _table; }

 private:
  TableId _table;
};

// Thrown by whatever would read or change, for a transaction, a table forgotten
// since that transaction used it (Store::forget_table), before it changed anything:
// what it saw may be gone, so it is to be rolled back whole.
class TransactionRefused : public std::runtime_error {
 public:
  explicit TransactionRefused(TableId table) : std::runtime_error("table " + table.text() + " was forgotten since the transaction used it") {}
};

// One transaction's state. Belongs to one session; the store reads and
// changes it only under its own lock, through the calls below.
class Transaction {
 public:
  uint64_t id() const noexcept { return _id; }
  bool has_writes() const noexcept { return !_writes.empty(); }

 private:
  friend class Store;
  uint64_t _id = 0;
  // A row as this transaction has written it: nothing when deleted.
  struct Pending {
    std::optional<Row> row;
    std::vector<std::string> unique;
  };
  struct Undo {
    TableId table;
    std::string key;
    // What the transaction had written there before, if anything.
    std::optional<Pending> before;
  };
  // The commit sequence it reads at, once it has read.
  std::optional<uint64_t> _snapshot;
  // Rows it wrote, by table and key, not yet committed.
  std::map<TableId, std::map<std::string, Pending>> _writes;
  // Lock names it holds.
  std::set<std::string> _locks;
  // The tables it has read, written or locked rows of.
  std::set<TableId> _used;
  // The tables it makes (true) and drops.
  std::map<TableId, bool> _table_changes;
  // What it changed, oldest first, undone in reverse: the statement's under way
  // from `_statement_start` on, and what came before it while `_savepoints`.
  std::vector<Undo> _undo;
  size_t _statement_start = 0;
  bool _savepoints = false;
  // Lock names the statement took, each with whether the transaction held it
  // shared before (a statement that took it exclusively gives back only
  // that).
  std::vector<std::pair<std::string, bool>> _statement_locks;
  // Range locks the statement took, by their ids.
  std::vector<uint64_t> _statement_ranges;
};

class Store {
 public:
  // A new transaction with no snapshot yet.
  Transaction begin();
  // Takes the snapshot now, if it has none (the first read of a REPEATABLE
  // READ transaction, every statement of a READ COMMITTED one).
  void take_snapshot(Transaction& t, bool fresh);
  // Makes its writes visible, as one commit, and frees its locks. False, and
  // everything it wrote dropped as rollback() does, when a table it wrote or
  // held locks in was dropped since, or one it used was forgotten: no part of it is
  // kept without the rest.
  [[nodiscard]] bool commit(Transaction& t);

  // The same commit in two halves, for one decided elsewhere (the range's
  // agreement, TODO/2026-12-24-storage-design.md). A row it writes: the stamp
  // the row was last committed at (0 for one absent or deleted), which the
  // decision checks, and the row it becomes (nothing: deleted).
  struct Write {
    TableId table = 0;
    std::string key;
    uint64_t expected = 0;
    std::optional<Row> row;
    std::vector<std::string> unique;
  };
  // A unique name it takes, moves or gives up: the stamp the name was last
  // written at (0 for one nobody holds), and the key of the row that holds it
  // now (none: nobody). A name that stays with its row is not written.
  struct NameWrite {
    TableId table = 0;
    std::string name;
    uint64_t expected = 0;
    std::optional<std::string> key;
  };
  // A table's counters: the next AUTO_INCREMENT value (0: none given yet) and
  // the next hidden row id. They only rise.
  struct Counters {
    TableId table = 0;
    uint64_t next_auto = 0;
    uint64_t next_row_id = 0;
  };
  // A table the commit makes, or drops: its range is made or ended with it.
  struct TableWrite {
    TableId table = 0;
    bool made = false;
    bool operator==(const TableWrite&) const = default;
  };
  struct Prepared {
    std::vector<Write> rows;
    std::vector<NameWrite> names;
    // Of each table it writes, once any value was taken: kept with the rows, so
    // that no value one of them holds is given again.
    std::vector<Counters> counters = {};
    std::vector<TableWrite> tables = {};
  };
  // What `t` writes, by table and key. It keeps its locks, and nobody sees
  // its writes; it runs nothing more, and ends by finish(), settle() or
  // rollback(). Nothing, and all of it rolled back, where commit() would be
  // false.
  [[nodiscard]] std::optional<Prepared> prepare(Transaction& t);
  // Decided, at `stamp`: its writes become visible as one commit and its
  // locks go. A table dropped since it was prepared stays gone, and one forgotten
  // is forgotten again, since it may have been read before this was decided; the
  // rest of the commit stands.
  void finish(Transaction& t, uint64_t stamp);
  // A row, or a unique name, as the agreement was read to hold it: the stamp it
  // was written at, and the row or the key it holds (none: absent or deleted).
  struct AgreedRow {
    TableId table = 0;
    std::string key;
    uint64_t stamp = 0;
    std::optional<Row> row;
    std::vector<std::string> unique;
  };
  struct AgreedName {
    TableId table = 0;
    std::string name;
    uint64_t stamp = 0;
    std::optional<std::string> key;
  };
  // Not known to be decided, or refused because this store was behind: `t`'s
  // own writes are dropped, `rows` and `names` become the committed ones,
  // visible as one commit, and its locks go. They are read since: every row it
  // wrote, and every name it wrote, its rows were to hold, or those rows hold
  // as read; a name one of its rows kept may have been given up elsewhere. The
  // counters of its tables rise to those read, and never fall. Of the tables it
  // was to make or drop, those in `absent` were read not to be there and the rest
  // to be: nothing but `t` makes a table of that identity, so it was made, or
  // dropped, accordingly. A table dropped since stays gone, and one forgotten is
  // forgotten again.
  void settle(Transaction& t, std::vector<AgreedRow> rows, std::vector<AgreedName> names, const std::vector<Counters>& counters = {},
              const std::vector<TableId>& absent = {});
  // Drops its writes and frees its locks.
  void rollback(Transaction& t);
  // Marks the start of a statement: what it adds can be undone alone.
  void begin_statement(Transaction& t);
  void undo_statement(Transaction& t);
  // A place in the transaction, between statements, that rollback_to() can
  // undo its writes back to. It keeps its locks and its snapshot. Places after
  // the one rolled back to no longer stand.
  size_t savepoint(Transaction& t);
  void rollback_to(Transaction& t, size_t place);
  // No place given so far is needed again: what they kept is dropped.
  void forget_savepoints(Transaction& t);

  enum class Inserted : uint8_t { inserted, duplicate, locked };
  // Inserts a row under `key`, locking it and each name in `unique` (the
  // row's non-NULL unique key values, encoded with their key's name).
  // `duplicate_of` is set to the unique name, or "" for the primary key,
  // that another row already holds; `holder` to the transaction holding a
  // lock it needs.
  Inserted insert(Transaction& t, TableId table, const std::string& key, const std::vector<std::string>& unique, Row row, std::string* duplicate_of,
                  uint64_t* holder = nullptr);

  // A transaction (by id) waits for another to release its locks: `wake` is
  // called once, on the thread that releases them (commit, rollback, or a
  // statement undone), and must only post. A wait that would close a cycle
  // of waits is a deadlock and is not made; a holder that holds nothing now
  // is free, and nothing is waited for.
  enum class Wait : uint8_t { waiting, deadlock, free };
  Wait wait(uint64_t waiter, uint64_t holder, std::function<void()> wake);
  // The waiter gives up (its timeout, its session's end); `wake` is dropped.
  void stop_waiting(uint64_t waiter);

  // UPDATE: the row under `key` becomes `row` under `new_key` (the same key
  // unless its primary key changed), holding the unique names given. Locks
  // both keys and the names; a duplicate is judged as for insert, the row's
  // own old values not counting.
  Inserted update(Transaction& t, TableId table, const std::string& key, const std::string& new_key, const std::vector<std::string>& unique, Row row,
                  std::string* duplicate_of, uint64_t* holder = nullptr);
  // DELETE: the row under `key` goes. False, with `holder` set, when another
  // transaction holds its lock.
  bool remove(Transaction& t, TableId table, const std::string& key, uint64_t* holder = nullptr);

  // Locking reads (SELECT ... FOR SHARE and FOR UPDATE, INSERT ... SELECT's
  // source). A row's lock is held by one transaction exclusively (every
  // write takes it so) or by any number in shared mode; one alone in shared
  // mode may take it exclusively. Held until the transaction ends, or given
  // back with an undone statement.
  enum class LockMode : uint8_t { shared, exclusive };
  // The rows under `keys` locked for `t` in `mode`, all or none: false, with
  // `holder` set to one of them, when another transaction holds a lock that
  // conflicts.
  bool lock_rows(Transaction& t, TableId table, const std::vector<std::string>& keys, LockMode mode, uint64_t* holder = nullptr);
  // Whether another transaction holds the row's lock in a way `mode` would
  // conflict with (SKIP LOCKED passes over such rows).
  bool held_by_other(const Transaction& t, TableId table, const std::string& key, LockMode mode);
  // Keys from `low` to `high`, each bound inclusive or not; no bound for
  // nothing (every key, by default).
  struct KeyRange {
    std::optional<std::string> low;
    bool low_inclusive = true;
    std::optional<std::string> high;
    bool high_inclusive = true;
    bool contains(const std::string& key) const;
  };
  // The range locked for `t` (InnoDB's next-key locks): another transaction's
  // insert of a key in it, or an update that moves a key into it, is locked
  // out until `t` ends. Readers share a range. False, with `holder` set, when
  // another transaction has written a key in it not yet committed.
  bool lock_range(Transaction& t, TableId table, const KeyRange& range, uint64_t* holder = nullptr);

  // The rows `t` sees, in key order: its snapshot's, and its own writes.
  std::vector<Row> rows(Transaction& t, TableId table);
  // What UPDATE and DELETE read (InnoDB's current read): the latest
  // committed rows and the transaction's own writes, whatever its
  // snapshot, each with its key.
  struct Keyed {
    std::string key;
    Row row;
  };
  std::vector<Keyed> current(Transaction& t, TableId table);
  // The latest committed row under `key`, in no transaction, and the stamp it
  // was committed at: nothing when there is none. Its values are left out when
  // that stamp is `known`, the one the caller has already (0: none).
  struct Latest {
    uint64_t stamp = 0;
    Row row;
  };
  std::optional<Latest> latest(TableId table, const std::string& key, uint64_t known = 0) const;
  // The keys of the latest committed rows that start with `prefix`, in order.
  std::vector<std::string> latest_keys(TableId table, const std::string& prefix) const;

  // From now on another node may give a table's values too: AUTO_INCREMENT values
  // and hidden row ids are given only from a block this node has drawn, and what
  // would need more throws TableUnread and is noted in wanted(). Never undone.
  void draw_values();
  // What is to be drawn of a table: from no less than `at_least`, so many of each.
  struct Draw {
    Counters at_least;
    uint64_t autos = 0;
    uint64_t row_ids = 0;
  };
  // What the table's values are short of, or nothing.
  std::optional<Draw> wanted(TableId table) const;
  // `draw` was drawn, and nobody else is ever given it: its first values are `first`.
  // Nothing for a table that wants none now.
  void drawn(TableId table, const Draw& draw, const Counters& first);
  // AUTO_INCREMENT: `count` values from the table's counter, the first
  // returned; it starts at `start` the first time. `whole`, where it is more, is
  // what the statement may need of them in all, so that it is short of them once.
  uint64_t reserve_auto(TableId table, uint64_t start, uint64_t count, uint64_t whole = 0);
  // A value given explicitly: the counter moves past it.
  void saw_auto(TableId table, uint64_t start, uint64_t value);
  // The value reserve_auto() would give next. The counter stays.
  uint64_t next_auto(TableId table, uint64_t start) const;
  // The hidden row id of a table with no primary key; `whole` as above.
  uint64_t next_row_id(TableId table, uint64_t whole = 1);

  // `t` makes the table `table`, or drops it, as part of its commit: nothing
  // changes before, and the rows in memory come or go with the commit's other
  // writes, whoever finishes it. Undone by rollback() alone.
  void make_table(Transaction& t, TableId table);
  void unmake_table(Transaction& t, TableId table);
  // A table is made: snapshots taken before now cannot read it.
  void create_table(TableId table);
  // The table is there and what it holds is not known here: until open_table()
  // or drop_table(), its rows, names, counters and locks are refused with
  // TableUnread, never taken for an empty table's.
  void mark_unread(TableId table);
  bool is_unread(TableId table) const;
  // Which marking the table stands under, taken before it is read for
  // open_table(); nothing when it is not marked. No two are the same.
  std::optional<uint64_t> marking(TableId table) const;
  // A table marked unread is made as the agreement was read to hold all of it:
  // `rows`, `names` and `counters` are that table's, asked for under `marking`.
  // Every snapshot sees it, those taken before it was read too. False, and nothing
  // done, when it does not stand under that marking: it was read already, dropped, or
  // marked again since, and then what was read may be what the cluster has lost.
  bool open_table(TableId table, uint64_t marking, std::vector<AgreedRow> rows, std::vector<AgreedName> names, const std::vector<Counters>& counters);
  // The cluster may have lost some of what is held of the table: all of it goes, and
  // the table is marked unread. Every transaction that has used it, by a lock or by
  // a read alone, is refused (TransactionRefused, commit()); one already prepared is
  // left to its decision. Nothing for a table neither held nor marked.
  void forget_table(TableId table);
  // Every table held or marked unread.
  std::vector<TableId> tables() const;
  // Whether `t` may read the table: false when its snapshot is older than the
  // table. A transaction with no snapshot may.
  bool readable(const Transaction& t, TableId table) const;
  // A table is gone: its rows, versions and counters with it. A transaction
  // holding a lock in it can no longer commit. Its id is never used again,
  // and the caller runs no statement on it meanwhile.
  void drop_table(TableId table);

  // Old versions are folded away: a row keeps only the newest version the
  // oldest live snapshot sees, and those after it; a deleted row goes once no
  // snapshot sees it. Folding runs as commits land and snapshots end. The
  // versions a table holds now, and its keys, for tests and statistics.
  size_t versions(TableId table) const;
  size_t keys(TableId table) const;

 private:
  // A committed row as of a commit: nothing when deleted then.
  struct Version {
    uint64_t commit = 0;
    // The stamp it was decided at. Visibility goes by `commit`, the order
    // commits finished here: they may finish out of their stamps' order.
    uint64_t stamp = 0;
    std::optional<Row> row;
    std::vector<std::string> unique;
  };
  struct Rows {
    std::map<std::string, std::vector<Version>> by_key;
    // Committed unique names, to the key of the row that holds each and the
    // stamp the name was given to it at.
    struct Held {
      std::string key;
      uint64_t stamp = 0;
    };
    std::map<std::string, Held> unique;
    // The commit sequence it was made at.
    uint64_t created = 0;
    uint64_t next_auto = 0;
    uint64_t next_row_id = 1;
    // What this node has drawn of a counter's values and not given: [next, end). The
    // counter itself may stand past it, raised to the range's.
    struct Block {
      uint64_t next = 0;
      uint64_t end = 0;
      // Above every value given explicitly: none below it is given.
      uint64_t seen = 0;
      // What a statement was short of; none: 0.
      uint64_t wanted = 0;
      // Drawn beyond what is wanted, more each time.
      uint64_t ahead = 8;
    };
    Block autos;
    Block row_ids;
  };
  struct Waiting {
    uint64_t holder = 0;
    std::function<void()> wake;
  };
  // A lock name's holders: one exclusive, or any number shared.
  struct Holders {
    uint64_t exclusive = 0;
    std::set<uint64_t> shared;
  };
  struct RangeLock {
    uint64_t id = 0;
    uint64_t holder = 0;
    TableId table = 0;
    KeyRange range;
  };
  static std::string lock_name(TableId table, const std::string& name);
  // Throws TableUnread for a table marked unread: first in every operation on a
  // table's contents, before it changes anything.
  void refuse_unread(TableId table) const DANNAN_REQUIRES(_mutex);
  // `count` values of one counter, the first returned: from its block once values are
  // drawn, throwing TableUnread when that holds too few.
  uint64_t give(TableId table, uint64_t& counter, Rows::Block& block, uint64_t count, uint64_t whole) DANNAN_REQUIRES(_mutex);
  // Throws TransactionRefused for a table forgotten since `t` used it.
  void refuse_forgotten(const Transaction& t, TableId table) const DANNAN_REQUIRES(_mutex);
  // Both, and then `t` has used the table: first in every operation of a transaction.
  void use(Transaction& t, TableId table) DANNAN_REQUIRES(_mutex);
  // Sets `t`'s snapshot and registers it as live.
  void set_snapshot(Transaction& t, uint64_t at) DANNAN_REQUIRES(_mutex);
  // The commits the live snapshots read at.
  std::vector<uint64_t> live_snapshots() const DANNAN_REQUIRES(_mutex);
  // Folds one row's versions to the newest and those `live` snapshots see:
  // true when nothing is left to fold later.
  bool fold(TableId table, const std::string& key, const std::vector<uint64_t>& live) DANNAN_REQUIRES(_mutex);
  // Folds the rows a commit wrote, and those still waiting on a snapshot.
  void fold_written(const std::vector<std::pair<TableId, std::string>>& written) DANNAN_REQUIRES(_mutex);
  // Another transaction holding a range lock over `key`, if any.
  std::optional<uint64_t> range_holder(const Transaction& t, TableId table, const std::string& key) const DANNAN_REQUIRES(_mutex);
  // Whether `holder` holds any lock or range now.
  bool holds_anything(uint64_t holder) const DANNAN_REQUIRES(_mutex);
  // The names locked for `t` in `mode`, recording each for the statement's
  // undo.
  void take(Transaction& t, const std::string& name, LockMode mode) DANNAN_REQUIRES(_mutex);
  // A transaction other than `t` whose hold on `name` conflicts with `mode`.
  std::optional<uint64_t> conflicting(const Transaction& t, const std::string& name, LockMode mode) const DANNAN_REQUIRES(_mutex);
  // Whether a row is under `key` now, as `t` sees it for writing.
  bool exists(const Transaction& t, TableId table, const Rows& rows, const std::string& key) const DANNAN_REQUIRES(_mutex);
  // The key of another row holding a unique name now, as `t` sees it for
  // writing, leaving out `except`.
  std::optional<std::string> unique_holder(const Transaction& t, TableId table, const Rows& rows, const std::string& name, const std::string& except,
                                           const std::string& except_too) const DANNAN_REQUIRES(_mutex);
  // The lock names' holder other than `t`, if any.
  std::optional<uint64_t> locked_by_other(const Transaction& t, const std::vector<std::string>& names) const DANNAN_REQUIRES(_mutex);
  void take_locks(Transaction& t, const std::vector<std::string>& names) DANNAN_REQUIRES(_mutex);
  // Sets what `t` has written under a key, keeping what was there for the
  // statement's undo.
  void write(Transaction& t, TableId table, const std::string& key, Transaction::Pending pending) DANNAN_REQUIRES(_mutex);
  // Its writes from `place` in its undo on undone, newest first.
  void undo_writes(Transaction& t, size_t place) DANNAN_REQUIRES(_mutex);
  void release(Transaction& t) DANNAN_REQUIRES(_mutex);
  // Its writes made visible at `stamp` (none given: the commit's own
  // sequence), leaving out tables dropped since; then its locks go.
  void apply(Transaction& t, std::optional<uint64_t> stamp) DANNAN_REQUIRES(_mutex);
  // The tables it makes and drops, made at the commit sequence `at` and dropped.
  void change_tables(Transaction& t, uint64_t at) DANNAN_REQUIRES(_mutex);
  // drop_table(), under the lock.
  void drop(TableId table) DANNAN_REQUIRES(_mutex);
  // forget_table(), under the lock.
  void forget(TableId table) DANNAN_REQUIRES(_mutex);
  // Leaves out what it wrote in tables dropped or forgotten since it used them, and
  // forgets the latter again.
  void leave_out_gone(Transaction& t) DANNAN_REQUIRES(_mutex);
  // The wakes of those waiting for `holder`, taken out to be called once the
  // lock is let go.
  std::vector<std::function<void()>> waking(uint64_t holder) DANNAN_REQUIRES(_mutex);

  mutable dannan::contract::Mutex _mutex;
  // Waiter to what it waits for.
  std::map<uint64_t, Waiting> _waits DANNAN_GUARDED_BY(_mutex);
  std::map<TableId, Rows> _tables DANNAN_GUARDED_BY(_mutex);
  // There, and not in `_tables`: what they hold is not known here.
  std::map<TableId, uint64_t> _unread DANNAN_GUARDED_BY(_mutex);
  uint64_t _last_marking DANNAN_GUARDED_BY(_mutex) = 0;
  bool _drawing DANNAN_GUARDED_BY(_mutex) = false;
  // Lock name to the transactions holding it.
  std::map<std::string, Holders> _locks DANNAN_GUARDED_BY(_mutex);
  std::vector<RangeLock> _ranges DANNAN_GUARDED_BY(_mutex);
  uint64_t _next_range DANNAN_GUARDED_BY(_mutex) = 1;
  uint64_t _last_commit DANNAN_GUARDED_BY(_mutex) = 0;
  enum class Gone : uint8_t { dropped, forgotten };
  // Transactions that held a lock in a table dropped since, or used one forgotten
  // since, and those tables.
  std::map<uint64_t, std::map<TableId, Gone>> _refused DANNAN_GUARDED_BY(_mutex);
  // The live transactions that have used each table.
  std::map<TableId, std::set<uint64_t>> _users DANNAN_GUARDED_BY(_mutex);
  // Live snapshots, by transaction id.
  std::map<uint64_t, uint64_t> _snapshots DANNAN_GUARDED_BY(_mutex);
  // Rows with versions a live snapshot still needed when last folded.
  std::set<std::pair<TableId, std::string>> _unfolded DANNAN_GUARDED_BY(_mutex);
  uint64_t _next_transaction DANNAN_GUARDED_BY(_mutex) = 1;
};

}  // namespace kvasir::txn
