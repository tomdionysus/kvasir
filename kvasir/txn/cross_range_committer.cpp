//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/cross_range_committer.h"

#include <algorithm>
#include <boost/asio/post.hpp>
#include <utility>

#include "dannan/agree/transaction.h"
#include "kvasir/txn/range_committer.h"

namespace kvasir::txn {

struct CrossRangeCommitter::Commit {
  struct Part {
    dannan::agree::Slot slot = 0;
    Range range;
    std::vector<RowWrite> writes;
    // Told once its lay's change ends.
    bool ended = false;
    bool laid = false;
  };
  std::vector<Part> parts;
  Done done;
  std::shared_ptr<dannan::agree::Agreement::Transaction> transaction;
  // The highest stamp floor the lays told: the commit goes above it.
  uint64_t after = 0;
  size_t ended = 0;

  std::vector<dannan::agree::Slot> slots() const {
    std::vector<dannan::agree::Slot> out;
    for (const auto& part : parts) out.push_back(part.slot);
    return out;
  }
};

CrossRangeCommitter::CrossRangeCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Locate locate,
                                         Stamp now)
    : _agreement(agreement), _executor(std::move(executor)), _settings(std::move(settings)), _locate(std::move(locate)), _now(std::move(now)) {}

void CrossRangeCommitter::commit(std::map<dannan::agree::Slot, std::vector<RowWrite>> writes, Done done) {
  auto commit = std::make_shared<Commit>();
  commit->done = std::move(done);
  if (writes.empty()) return answer(commit, Answer::committed);
  // Counted before anything is begun: nothing past the bound is laid.
  if (writes.size() > dannan::agree::max_txn_parts) return answer(commit, Answer::too_many_ranges);
  for (auto& [slot, rows] : writes) {
    auto range = _locate(slot);
    if (!range) return answer(commit, Answer::refused);
    commit->parts.push_back({slot, std::move(*range), std::move(rows)});
  }
  const auto& first = commit->parts.front();
  dannan::agree::Agreement::TxnOptions options;
  options.now = _now;
  options.lifetime = _settings.lifetime;
  _agreement.txn_begin(_settings.space, first.slot, first.range.replicas, first.range.version, std::move(options), _settings.deadline, _executor,
                       [this, commit](std::shared_ptr<dannan::agree::Agreement::Transaction> transaction, dannan::agree::Outcome) {
                         // No record: nothing was laid, so nothing took effect.
                         if (!transaction) return answer(commit, Answer::refused);
                         commit->transaction = std::move(transaction);
                         lay(commit);
                       });
}

void CrossRangeCommitter::lay(const std::shared_ptr<Commit>& commit) {
  for (size_t i = 0; i < commit->parts.size(); ++i) {
    const auto& part = commit->parts[i];
    Batch batch;
    batch.operations.push_back(Lay{commit->transaction->id(), commit->transaction->record_slot(), part.writes});
    _agreement.change(
        _settings.space, part.slot, {part.range.name}, part.range.replicas, part.range.version, commit_change(std::move(batch)), {}, _settings.deadline,
        _executor,
        [this, commit, i](dannan::agree::Outcome outcome) {
          auto& told = commit->parts[i];
          told.ended = true;
          told.laid = outcome.committed && decode_applied(outcome.result) == std::vector<Applied>{{Verdict::laid}};
          if (told.laid) commit->after = std::max(commit->after, outcome.stamp_floor.value_or(0));
          if (++commit->ended == commit->parts.size()) laid(commit);
        },
        0);
  }
}

void CrossRangeCommitter::laid(const std::shared_ptr<Commit>& commit) {
  const bool every = std::all_of(commit->parts.begin(), commit->parts.end(), [](const auto& part) { return part.laid; });
  if (!every) {
    commit->transaction->abort(commit->slots(), resolver(), _executor);
    return answer(commit, Answer::refused);
  }
  commit->transaction->commit(commit->slots(), commit->after, resolver(), _settings.deadline, _executor, [this, commit](dannan::agree::TxnOutcome outcome) {
    if (outcome.committed) return answer(commit, Answer::committed, outcome.commit_stamp);
    answer(commit, outcome.unknown ? Answer::unknown : Answer::refused);
  });
}

void CrossRangeCommitter::answer(const std::shared_ptr<Commit>& commit, Answer answer, uint64_t stamp) {
  boost::asio::post(_executor, [commit, answer, stamp] { commit->done(answer, stamp); });
}

void CrossRangeCommitter::finish(dannan::agree::Slot slot, const RangeState::Intent& met, std::function<void(Met)> done) {
  auto range = _locate(slot);
  if (!range) return boost::asio::post(_executor, [done = std::move(done)] { done(Met::unfinished); });
  // No names: the intent is a row's, inside the range's register, and only the resolver can undo it.
  dannan::agree::TxnPart part;
  part.slot = slot;
  part.replicas = std::move(range->replicas);
  part.version = range->version;
  const auto serving = [this](dannan::agree::Slot asked) {
    const auto at = _locate(asked);
    return at ? dannan::agree::ReplicaSet::of(at->replicas, at->version) : dannan::agree::ReplicaSet{};
  };
  _agreement.txn_finish(
      _settings.space, dannan::agree::Intent{met.id, met.record_slot, std::nullopt}, std::move(part), serving, _now(), _settings.deadline, _executor,
      [done = std::move(done)](std::optional<dannan::agree::TxnState> state, dannan::agree::TxnRecord, dannan::agree::Outcome outcome) {
        if (!state || !outcome.committed) return done(Met::unfinished);
        done(*state == dannan::agree::TxnState::pending ? Met::live : Met::finished);
      },
      resolver());
}

dannan::agree::Agreement::Resolver CrossRangeCommitter::resolver() {
  return [this](dannan::agree::Slot slot, const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp,
                std::function<void(std::string)> done) {
    const auto range = _locate(slot);
    if (!range) return done("no range in slot " + std::to_string(slot));
    resolve_range(_agreement, _executor, _settings.space, slot, range->name, range->replicas, range->version, _settings.deadline, id, state, commit_stamp,
                  std::move(done));
  };
}

}  // namespace kvasir::txn
