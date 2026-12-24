//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dannan/agree/agreement.h"
#include "kvasir/txn/range_commit.h"

// A commit whose rows lie in more than one range (TODO/2026-12-23-cross-range-notes.md,
// "A commit across ranges"): the ranges counted, a record begun in the first
// range's slot, every range laid with the transaction's intents, the record
// committed above every stamp floor the lays told, and each range resolved by
// Dannan through this committer's resolver. Kvasir never picks the stamp.
//
// A lay whose outcome is unknown is aborted, as StepwiseCommitter's is: the
// resolve that follows is this node's next change of that range, so the lay, if
// it ever takes effect, is ordered before it and undone by it, and a lay
// arriving later still is refused by the range's resolved set.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with (Dannan's agreement posts there).
// It outlives every commit it was given and every resolve it handed Dannan.
namespace kvasir::txn {

class CrossRangeCommitter {
 public:
  // How a commit ended: committed; refused (a row's version or a rival's intent
  // refused a lay, or the record was aborted before it committed: it took no
  // effect); unknown (it may or may not have taken effect); or too_many_ranges,
  // refused before anything was begun, because it writes more ranges than one
  // Dannan transaction holds (`dannan::agree::max_txn_parts` until Dannan 0.17.0
  // lifts it: a temporary difference from MySQL, which has no such bound).
  enum class Answer : uint8_t { committed, refused, unknown, too_many_ranges };
  // `stamp` is a committed one's commit stamp, zero otherwise: a session's next
  // snapshot is taken no lower, so that it sees its own commits whatever its
  // node's clock says.
  using Done = std::function<void(Answer, uint64_t stamp)>;

  // A range: its register's name, and the slot it is in. A slot holds any number
  // of them, since a cluster's slots are fixed and its tables are not.
  struct Range {
    dannan::agree::Slot slot = 0;
    dannan::agree::Name name;
    friend auto operator<=>(const Range&, const Range&) = default;
  };
  // Who serves a slot, and so every range in it; none for a slot not known.
  using Locate = std::function<std::optional<dannan::agree::ReplicaSet>(dannan::agree::Slot)>;
  // Every range in a slot, told once on the committer's executor: all of those
  // there when it was asked, read strictly and never from a copy that may be
  // behind, or none when that cannot be had. A transaction's record names its
  // slots and not its ranges, so a range left out here would keep its intent
  // after the record was cleared, and a committed write would be lost.
  using Ranges = std::function<void(dannan::agree::Slot, std::function<void(std::optional<std::vector<dannan::agree::Name>>)>)>;
  // The hybrid clock's stamp now, as Dannan's TxnOptions::now takes it.
  using Stamp = std::function<uint64_t()>;

  struct Settings {
    std::string space;
    // Each step's deadline.
    std::chrono::milliseconds deadline{2000};
    // How many stamp units after begin another may abort a record still
    // pending: it outlasts every lay and the commit.
    uint64_t lifetime = 10'000;
  };

  CrossRangeCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Locate locate, Ranges ranges, Stamp now);

  // Commits `writes`, each range's rows, whole or not at all; `done` is posted
  // once, never called inline. A slot nobody is known to serve is refused before
  // anything is begun. The bound of `too_many_ranges` counts slots.
  void commit(std::map<Range, std::vector<RowWrite>> writes, Done done);

  // What became of an intent that was met: finished (its transaction is decided,
  // and the range no longer holds it: read the range again); live (its
  // transaction is pending and within its lifetime, so nothing was done: whoever
  // met it waits, under its own lock wait timeout, and meets it again); or
  // unfinished (a replica or a range did not answer in time: try again).
  enum class Met : uint8_t { finished, live, unfinished };

  // Finishes the transaction whose intent was met in `slot`, for a current read
  // or a writing statement, whichever node laid it and whether or not that node
  // is alive. Committed, every range it wrote is resolved. Aborted, expired
  // (which aborts it) or without a record, this range alone is put back: a
  // record that never committed does not name its ranges, so each is put back
  // as it is met. `done` is posted once, never called inline.
  void finish(dannan::agree::Slot slot, const RangeState::Intent& met, std::function<void(Met)> done);

  // What finishes a range's intents of a transaction: the resolver this node's
  // sweeps and finishers give Dannan. It resolves every range in the slot, one
  // the transaction never wrote being left as it was, and answers "not resolved"
  // when it cannot tell which they are: the record then stays for another try.
  // This node's own commits resolve the ranges they wrote and ask nobody.
  dannan::agree::Agreement::Resolver resolver();

 private:
  struct Commit;
  dannan::agree::Agreement::Resolver resolver_of(std::shared_ptr<Commit> commit);
  // Resolves `names`, all in `slot`; `done` is told once, of the first that failed.
  void resolve(dannan::agree::Slot slot, const std::vector<dannan::agree::Name>& names, const dannan::agree::TxnId& id, dannan::agree::TxnState state,
               uint64_t commit_stamp, std::function<void(std::string)> done);
  void lay(const std::shared_ptr<Commit>& commit);
  void laid(const std::shared_ptr<Commit>& commit);
  void answer(const std::shared_ptr<Commit>& commit, Answer answer, uint64_t stamp = 0);

  dannan::agree::Agreement& _agreement;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Locate _locate;
  const Ranges _ranges;
  const Stamp _now;
};

}  // namespace kvasir::txn
