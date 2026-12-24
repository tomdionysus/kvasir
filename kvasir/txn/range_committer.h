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

#include "dannan/agree/agreement.h"
#include "kvasir/txn/range_commit.h"

// How a batch of commits reaches one range (TODO/2026-12-23-cross-range-notes.md,
// "The seam"). The port: each commit's rows are checked against the versions
// it read and written whole or not at all, at a commit stamp Dannan chose, never
// one Kvasir picked. Two adapters: the stamped one, a single agreed change
// carrying Dannan's stamp, and the stepwise one, a transaction of one part.
namespace kvasir::txn {

class RangeCommitter {
 public:
  // How a commit ended: committed, or not (refused by a row's version or a
  // rival's intent, or aborted before its record committed: it took no
  // effect), or unknown (it may or may not have taken effect).
  enum class Answer : uint8_t { committed, refused, unknown };
  // `stamp` is a committed one's commit stamp, zero otherwise: the version its
  // rows now have.
  struct Told {
    Answer answer = Answer::unknown;
    uint64_t stamp = 0;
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
void resolve_range(dannan::agree::Agreement& agreement, const boost::asio::any_io_executor& executor, const std::string& space, dannan::agree::Slot slot,
                   const dannan::agree::Name& name, const std::vector<dannan::identity::NodeId>& replicas, uint64_t version, std::chrono::milliseconds deadline,
                   const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp, std::function<void(std::string)> done);

// The stepwise adapter: a record begun with txn_begin() in the range's own
// slot; one change laying every commit as intents of it, with raise_stamp 0 so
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
    std::string space;
    dannan::agree::Slot slot = 0;
    dannan::agree::Name name;
    std::vector<dannan::identity::NodeId> replicas;
    uint64_t version = 0;
    // Each step's deadline.
    std::chrono::milliseconds deadline{2000};
    // How many stamp units after begin another may abort a record still
    // pending: it outlasts the lay and the commit.
    uint64_t lifetime = 10'000;
  };
  // The hybrid clock's stamp now, as Dannan's TxnOptions::now takes it.
  using Stamp = std::function<uint64_t()>;

  StepwiseCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Stamp now);

  void commit(std::vector<std::vector<RowWrite>> commits, Done done) override;

  // What finishes this range's intents of a transaction: the resolver this
  // node's sweeps and finishers give Dannan, as well as its own commits.
  dannan::agree::Agreement::Resolver resolver();

 private:
  struct Batch;
  void lay(std::shared_ptr<Batch> batch);
  void decide(std::shared_ptr<Batch> batch, uint64_t after);
  void abort(std::shared_ptr<Batch> batch);
  void answer(const std::shared_ptr<Batch>& batch);

  dannan::agree::Agreement& _agreement;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Stamp _now;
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
    std::string space;
    dannan::agree::Slot slot = 0;
    dannan::agree::Name name;
    std::vector<dannan::identity::NodeId> replicas;
    uint64_t version = 0;
    // The change's deadline, and that of the read that settles it.
    std::chrono::milliseconds deadline{2000};
  };
  // `now` is the hybrid clock's stamp; `unix_ms` this node's wall clock, which
  // dates the operation ids.
  using Clock = std::function<uint64_t()>;

  StampedCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Clock now, Clock unix_ms);

  void commit(std::vector<std::vector<RowWrite>> commits, Done done) override;

 private:
  using Ids = std::vector<dannan::agree::OperationId>;
  void settle(Ids ids, Done done);
  void answer(const Ids& ids, std::vector<Told> told, Done done);

  dannan::agree::Agreement& _agreement;
  boost::asio::any_io_executor _executor;
  const Settings _settings;
  const Clock _now;
  const Clock _unix_ms;
  // The counters of the ids issued here and not yet answered.
  std::set<uint64_t> _open;
};

}  // namespace kvasir::txn
