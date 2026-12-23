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

  // Where a range's register is.
  struct Range {
    dannan::agree::Name name;
    std::vector<dannan::identity::NodeId> replicas;
    uint64_t version = 0;
  };
  // The range in a slot, from the range map; none for a slot that holds no range.
  using Locate = std::function<std::optional<Range>(dannan::agree::Slot)>;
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

  CrossRangeCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Locate locate, Stamp now);

  // Commits `writes`, each range's rows by its slot, whole or not at all; `done`
  // is posted once, never called inline. A slot the range map does not know is
  // refused before anything is begun.
  void commit(std::map<dannan::agree::Slot, std::vector<RowWrite>> writes, Done done);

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
  // sweeps and finishers give Dannan, as well as its own commits.
  dannan::agree::Agreement::Resolver resolver();

 private:
  struct Commit;
  void lay(const std::shared_ptr<Commit>& commit);
  void laid(const std::shared_ptr<Commit>& commit);
  void answer(const std::shared_ptr<Commit>& commit, Answer answer, uint64_t stamp = 0);

  dannan::agree::Agreement& _agreement;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Locate _locate;
  const Stamp _now;
};

}  // namespace kvasir::txn
