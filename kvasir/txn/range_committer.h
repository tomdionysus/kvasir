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
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/registers.h"

// How a batch of commits reaches one range (TODO/2026-12-23-cross-range-notes.md,
// "The seam"). The port: each commit's rows are checked against the versions
// it read and written whole or not at all, at a commit stamp Dannan chose, never
// one Kvasir picked. Two adapters: the stamped one, a single agreed change
// carrying Dannan's stamp, and the stepwise one, a transaction of one part.
namespace kvasir::txn {

class RangeCommitter {
 public:
  // How a commit ended: committed; refused, a rival having come first (a row's
  // version, an intent met, the record aborted by another); unknown (it may or
  // may not have taken effect); or unavailable, when no rival won and the cluster
  // or this node could not take it; or absent, the range not being there
  // (Verdict::absent). Refused, unavailable and absent took no effect.
  enum class Answer : uint8_t { committed, refused, unknown, unavailable, absent };
  // `stamp` is a committed one's commit stamp, zero otherwise: the version its
  // rows now have. `why` says, for a person, why an unavailable one was not taken;
  // empty where nobody said.
  struct Told {
    Answer answer = Answer::unknown;
    uint64_t stamp = 0;
    std::string why = {};
    friend bool operator==(const Told&, const Told&) = default;
  };
  using Done = std::function<void(std::vector<Told>)>;

  virtual ~RangeCommitter() = default;

  // Commits each of `commits`, whose rows no two share, on the range; `done` is
  // posted once, with one answer per commit in order, never called inline.
  virtual void commit(std::vector<std::vector<RowWrite>> commits, Done done) = 0;
};

// Finishes a range's intents of transaction `id`: one change of the range that
// turns them into versions at `commit_stamp` (raising its stamp floor there)
// or, for an aborted one, puts the rows back; either way the id is remembered.
// `done` is told why not, or empty once it committed. What every resolver of
// Kvasir's hands Dannan does.
void resolve_range(Registers& registers, const Range& range, std::chrono::milliseconds deadline, const dannan::agree::TxnId& id, dannan::agree::TxnState state,
                   uint64_t commit_stamp, std::function<void(std::string)> done);

// The stepwise adapter: a record begun in the range's own
// slot; one change laying every commit as intents of it, with a raise of 0 so
// the slot's stamp floor is told; the record committed above that floor; then
// one change turning the intents into versions at the commit stamp, raising the
// floor to it. Four rounds where the stamped adapter takes one, for the same
// answer.
//
// A lay whose outcome is unknown is aborted: the resolve that follows is this
// node's next change of the range, so the lay, if it ever takes effect, is
// ordered before it and undone by it (Agreement::change's 0.16.0 guarantee),
// and a lay arriving later still is refused by the range's resolved set.
//
// Thread safety: none of its own. Its calls, and the completions it is given,
// run on the one executor it is built with (Dannan's agreement posts there).
// It outlives every commit it was given and every resolve it handed Dannan.
class StepwiseCommitter final : public RangeCommitter {
 public:
  struct Settings {
    Range range;
    // Each step's deadline.
    std::chrono::milliseconds deadline{2000};
    // How many stamp units after begin another may abort a record still
    // pending: it outlasts the lay and the commit.
    uint64_t lifetime = 10'000;
  };

  StepwiseCommitter(Registers& registers, boost::asio::any_io_executor executor, Settings settings);

  void commit(std::vector<std::vector<RowWrite>> commits, Done done) override;

  // What finishes this range's intents of a transaction: the resolver this
  // node's sweeps and finishers give Dannan, as well as its own commits.
  Registers::Resolver resolver();

 private:
  struct Batch;
  void lay(std::shared_ptr<Batch> batch);
  void decide(std::shared_ptr<Batch> batch, uint64_t after);
  void abort(std::shared_ptr<Batch> batch);
  void answer(const std::shared_ptr<Batch>& batch);

  Registers& _registers;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
};

// The stamped adapter: the whole batch is one of Dannan's stamped changes, each
// commit checked and written at the stamp Dannan hands the change, in one round
// where the range is quiet. A commit is known in the range by its operation id,
// so one whose outcome is unknown is settled by a strict read, which is ordered
// after it: an id applied gives its verdict, one absent took no effect. Only
// when that read fails too, or meets damaged bytes, is a commit answered unknown.
//
// An answered commit's id is never asked of again, so each batch releases this
// node's ids below the lowest still open here: without that the range's
// applied window fills, and refuses every commit until its oldest are past the
// horizon. So a node runs one of these for a range, never two.
//
// Thread safety and lifetime: as StepwiseCommitter's.
class StampedCommitter final : public RangeCommitter {
 public:
  struct Settings {
    Range range;
    // The change's deadline, and that of the read that settles it.
    std::chrono::milliseconds deadline{2000};
  };
  // This node's wall clock, which dates the operation ids.
  using Clock = std::function<uint64_t()>;

  StampedCommitter(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Clock unix_ms);

  void commit(std::vector<std::vector<RowWrite>> commits, Done done) override;

 private:
  using Ids = std::vector<dannan::agree::OperationId>;
  // `why` is the change's own: the read that finds a commit absent has none.
  void settle(Ids ids, std::string why, Done done);
  void answer(const Ids& ids, std::vector<Told> told, Done done);

  Registers& _registers;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Clock _unix_ms;
  // The counters of the ids issued here and not yet answered.
  std::set<uint64_t> _open;
};

}  // namespace kvasir::txn
