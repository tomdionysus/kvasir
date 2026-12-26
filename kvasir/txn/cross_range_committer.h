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

#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/registers.h"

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
  // refused a lay, or another aborted the record before it committed: it took no
  // effect); unknown (it may or may not have taken effect); unavailable (no rival
  // won, but the cluster or this node could not take it: it took no effect); absent
  // (a range it writes is not there, whatever the others said: it took no effect,
  // and run again it is told the same); or too_many_ranges,
  // refused before anything was begun, because it writes more ranges than one
  // Dannan transaction holds (`dannan::agree::max_txn_parts` until Dannan 0.17.0
  // lifts it: a temporary difference from MySQL, which has no such bound).
  enum class Answer : uint8_t { committed, refused, unknown, unavailable, absent, too_many_ranges };
  // `stamp` is a committed one's commit stamp, zero otherwise: a session's next
  // snapshot is taken no lower, so that it sees its own commits whatever its
  // node's clock says. `why` says, for a person, why an unavailable one was not
  // taken: of several ranges, the first that was not. Empty where nobody said.
  using Done = std::function<void(Answer, uint64_t stamp, std::string why)>;

  // Every range in a slot, told once on the committer's executor: all of those
  // there when it was asked, read strictly and never from a copy that may be
  // behind, or none when that cannot be had. A transaction's record names its
  // slots and not its ranges, so a range left out here would keep its intent
  // after the record was cleared, and a committed write would be lost.
  using Ranges = std::function<void(dannan::agree::Slot, std::function<void(std::optional<std::vector<dannan::agree::Name>>)>)>;

  struct Settings {
    // Each step's deadline.
    std::chrono::milliseconds deadline{2000};
    // How many stamp units after begin another may abort a record still
    // pending: it outlasts every lay and the commit.
    uint64_t lifetime = 10'000;
  };

  CrossRangeCommitter(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Ranges ranges);

  // Commits `writes`, each range's rows, whole or not at all; `done` is posted
  // once, never called inline. A slot the registers do not hold makes it
  // unavailable before anything is begun. The bound of `too_many_ranges` counts slots.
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
  Registers::Resolver resolver();

 private:
  struct Commit;
  Registers::Resolver resolver_of(std::shared_ptr<Commit> commit);
  // Resolves `names`, all in `slot`; `done` is told once, of the first that failed.
  void resolve(dannan::agree::Slot slot, const std::vector<dannan::agree::Name>& names, const dannan::agree::TxnId& id, dannan::agree::TxnState state,
               uint64_t commit_stamp, std::function<void(std::string)> done);
  void lay(const std::shared_ptr<Commit>& commit);
  void laid(const std::shared_ptr<Commit>& commit);
  void answer(const std::shared_ptr<Commit>& commit, Answer answer, uint64_t stamp = 0, std::string why = {});

  Registers& _registers;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Ranges _ranges;
};

}  // namespace kvasir::txn
