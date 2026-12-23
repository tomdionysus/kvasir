//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "dannan/agree/caspaxos.h"
#include "dannan/agree/operations.h"
#include "dannan/agree/transaction.h"
#include "dannan/net/codec.h"

// A range's agreed value and the change that moves it
// (TODO/2026-11-20-commit-protocol.md, TODO/2026-12-23-cross-range-notes.md).
// A range is one name in Dannan's agreement, and a batch of operations is one
// change on it. Inside the change each write is checked against the version
// its row was read at, and applied whole or refused whole. Safety rests on
// this check and on ballots, never on locks held anywhere.
//
// Three operations: a commit on this range alone, stamped by Dannan's stamped
// change; and a lay and a resolve, the two halves of a part of a Dannan
// transaction (a commit across ranges, or a stepwise batch). Each row keeps
// its committed versions with their commit stamps back to the oldest open
// snapshot, so a snapshot across ranges reads each range at one stamp.
namespace kvasir::txn {

// One row an operation writes: the version it read the row at (0 for a row
// it found absent), and its new value (none: deleted).
struct RowWrite {
  std::string key;
  uint64_t expected = 0;
  std::optional<std::string> value;
};

// A commit on this range alone. Its id is the coordinating node's
// (Agreement::operation_id), and the time it was issued is that node's wall
// clock; a retry carries both unchanged. (Not "Transaction": txn::Transaction
// is the store's.)
struct Commit {
  dannan::agree::OperationId id;
  uint64_t issued_unix_ms = 0;
  std::vector<RowWrite> writes;
};

// A part of a Dannan transaction: its writes laid as intents, each naming the
// transaction and its record's slot.
struct Lay {
  dannan::agree::TxnId id;
  dannan::agree::Slot record_slot = 0;
  std::vector<RowWrite> writes;
};

// A transaction's outcome, as Dannan hands it to the resolver: for every slot
// the transaction named, laid here or not, perhaps more than once.
struct Resolve {
  dannan::agree::TxnId id;
  bool committed = false;
  uint64_t commit_stamp = 0;
};

using Operation = std::variant<Commit, Lay, Resolve>;

enum class Verdict : uint8_t {
  // A commit applied, now or before.
  committed = 1,
  // A commit or a lay refused whole (1213): a row not at its expected
  // version, a row holding another transaction's intent, or a lay of a
  // transaction this range has resolved (it is never laid twice).
  refused = 2,
  // A lay whose intents are held, now or before.
  laid = 3,
  // A resolve done, now or before.
  resolved = 4,
  // A commit not applied, as the applied window is full of live ids or its
  // issue time is too far ahead; it may be tried again.
  not_applied = 5,
  // A commit too old for the applied window to say whether it was applied:
  // its caller is told unknown, never failed.
  unknown = 6,
};

// One change's operations, applied in order, and what the change knows.
struct Batch {
  std::vector<Operation> operations;
  // The stamp the change commits at, chosen by Dannan's stamped change. Zero
  // for a batch with no Commit (a stepwise batch commits at its resolve).
  uint64_t stamp = 0;
  // The proposing node's wall clock, for the applied window.
  uint64_t now_unix_ms = 0;
  // The oldest snapshot any node holds open: a version that no snapshot at
  // or above it reads is dropped.
  uint64_t horizon = 0;
  // Resolved transactions begun before this stamp are forgotten, raising the
  // floor below which a lay is refused (the lay-twice rule).
  uint64_t forget_before = 0;
  // Before the operations: the issuer is done with every commit id of its below
  // `open` on this range, so the applied window drops them and has room.
  struct Release {
    dannan::agree::OperationIssuer issuer;
    uint64_t open = 0;
  };
  std::optional<Release> release{};
};

// A range's agreed value.
struct RangeState {
  // A committed version of a row: the stamp its transaction committed at, and
  // its value (none: deleted, kept while a snapshot may read it).
  struct Version {
    uint64_t stamp = 0;
    std::optional<std::string> value;
    friend bool operator==(const Version&, const Version&) = default;
  };
  // A pending transaction's hold on a row: whose it is, where its record is,
  // and the value it writes (none: deletes). The value before it is the row's
  // newest version.
  struct Intent {
    dannan::agree::TxnId id;
    dannan::agree::Slot record_slot = 0;
    std::optional<std::string> value;
    friend bool operator==(const Intent&, const Intent&) = default;
  };
  struct Row {
    // The position of the transaction that last wrote it: what an expected
    // version is checked against.
    uint64_t version = 0;
    // Newest first. Empty for a row that only an intent holds.
    std::vector<Version> versions;
    std::optional<Intent> intent;
    friend bool operator==(const Row&, const Row&) = default;
  };
  // The number of transactions applied.
  uint64_t position = 0;
  std::map<std::string, Row> rows;
  // The commits applied, by id, with their verdicts: Dannan's AppliedWindow,
  // as it encodes itself (empty: none yet).
  dannan::agree::Bytes applied;
  // The transactions resolved here, and the floor at or below whose begin
  // stamp a lay is refused.
  std::set<dannan::agree::TxnId> resolved;
  uint64_t resolved_floor = 0;
  friend bool operator==(const RangeState&, const RangeState&) = default;
};

// How much the applied window keeps. Its format is the one that holds a
// release: no node older than Dannan 0.16.0 ever holds a range.
struct RangeBounds {
  dannan::agree::AppliedWindowBounds window{.encoding = dannan::agree::WindowEncoding::v3};
};

// Applies the batch in order and gives each operation's verdict.
std::vector<Verdict> apply_batch(RangeState& state, const Batch& batch, const RangeBounds& bounds = {});

// What the commit `id` was answered as it was applied; none if the range's
// applied window does not hold it.
std::optional<Verdict> applied_verdict(const RangeState& state, const dannan::agree::OperationId& id, const RangeBounds& bounds = {});

// What a reader at `stamp` sees of a row: the newest committed version at or
// below it (none: absent or deleted), and the intent the row holds, which the
// reader settles with Agreement::txn_state at its stamp (committed at or below
// it: the intent's value; otherwise the version's).
struct Seen {
  std::optional<std::string> value;
  std::optional<RangeState::Intent> intent;
  friend bool operator==(const Seen&, const Seen&) = default;
};
Seen read_at(const RangeState& state, const std::string& key, uint64_t stamp);

// Dannan's wire encoding. A decode that cannot be completed throws
// dannan::net::DecodeError; empty bytes are a range never written.
dannan::net::Bytes encode_range(const RangeState& state);
RangeState decode_range(std::span<const uint8_t> bytes);
dannan::net::Bytes encode_verdicts(const std::vector<Verdict>& verdicts);
std::vector<Verdict> decode_verdicts(std::span<const uint8_t> bytes);

// The agreed change for one range's name: the batch applied to its current
// value, its result the batch's verdicts. Deterministic. Not repeatable: a
// stamped change never is (Dannan), and an unknown outcome is settled by
// reading the ids back. A batch holding a Commit without a stamp is refused
// here (std::invalid_argument).
dannan::agree::Change commit_change(Batch batch, RangeBounds bounds = {});
// The same for Dannan's stamped change: the batch commits at the stamp it is
// handed, whatever Batch::stamp says.
dannan::agree::StampedChange stamped_commit_change(Batch batch, RangeBounds bounds = {});

}  // namespace kvasir::txn
