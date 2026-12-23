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
#include <string>
#include <vector>

#include "dannan/agree/agreement.h"
#include "kvasir/txn/range_commit.h"

// How a batch of commits reaches one range (TODO/2026-12-23-cross-range-notes.md,
// "The seam"). The port: each commit's rows are checked against the versions
// it read and written whole or not at all, at a commit stamp Dannan chose, never
// one Kvasir picked. Two adapters: the stamped one, a single agreed change
// carrying Dannan's stamp (Dannan 0.16.0's stamped change, added when it lands),
// and the stepwise one here, which every Dannan of 0.16.0 allows.
namespace kvasir::txn {

class RangeCommitter {
 public:
  // How a commit ended: committed, or not (refused by a row's version or a
  // rival's intent, or aborted before its record committed: it took no
  // effect), or unknown (it may or may not have taken effect).
  enum class Answer : uint8_t { committed, refused, unknown };
  using Done = std::function<void(std::vector<Answer>)>;

  virtual ~RangeCommitter() = default;

  // Commits each of `commits`, whose rows no two share, on the range; `done` is
  // posted once, with one answer per commit in order, never called inline.
  virtual void commit(std::vector<std::vector<RowWrite>> commits, Done done) = 0;
};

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

}  // namespace kvasir::txn
