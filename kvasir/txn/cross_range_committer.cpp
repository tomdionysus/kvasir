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
    Range range;
    dannan::agree::ReplicaSet set;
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
    // The parts are in their slots' order, so a slot's are together.
    for (const auto& part : parts)
      if (out.empty() || out.back() != part.range.slot) out.push_back(part.range.slot);
    return out;
  }
};

CrossRangeCommitter::CrossRangeCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Locate locate,
                                         Ranges ranges, Stamp now)
    : _agreement(agreement),
      _executor(std::move(executor)),
      _settings(std::move(settings)),
      _locate(std::move(locate)),
      _ranges(std::move(ranges)),
      _now(std::move(now)) {}

void CrossRangeCommitter::commit(std::map<Range, std::vector<RowWrite>> writes, Done done) {
  auto commit = std::make_shared<Commit>();
  commit->done = std::move(done);
  if (writes.empty()) return answer(commit, Answer::committed);
  for (auto& [range, rows] : writes) {
    auto set = _locate(range.slot);
    if (!set) return answer(commit, Answer::refused);
    commit->parts.push_back({range, std::move(*set), std::move(rows)});
  }
  // Counted before anything is begun: nothing past the bound is laid.
  if (commit->slots().size() > dannan::agree::max_txn_parts) return answer(commit, Answer::too_many_ranges);
  const auto& first = commit->parts.front();
  dannan::agree::Agreement::TxnOptions options;
  options.now = _now;
  options.lifetime = _settings.lifetime;
  _agreement.txn_begin(_settings.space, first.range.slot, first.set.nodes, first.set.version, std::move(options), _settings.deadline, _executor,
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
        _settings.space, part.range.slot, {part.range.name}, part.set.nodes, part.set.version, commit_change(std::move(batch)), {}, _settings.deadline,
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
    commit->transaction->abort(commit->slots(), resolver_of(commit), _executor);
    return answer(commit, Answer::refused);
  }
  commit->transaction->commit(commit->slots(), commit->after, resolver_of(commit), _settings.deadline, _executor,
                              [this, commit](dannan::agree::TxnOutcome outcome) {
                                if (outcome.committed) return answer(commit, Answer::committed, outcome.commit_stamp);
                                answer(commit, outcome.unknown ? Answer::unknown : Answer::refused);
                              });
}

void CrossRangeCommitter::answer(const std::shared_ptr<Commit>& commit, Answer answer, uint64_t stamp) {
  boost::asio::post(_executor, [commit, answer, stamp] { commit->done(answer, stamp); });
}

void CrossRangeCommitter::finish(dannan::agree::Slot slot, const RangeState::Intent& met, std::function<void(Met)> done) {
  auto set = _locate(slot);
  if (!set) return boost::asio::post(_executor, [done = std::move(done)] { done(Met::unfinished); });
  // No names: the intent is a row's, inside the range's register, and only the resolver can undo it.
  dannan::agree::TxnPart part;
  part.slot = slot;
  part.replicas = std::move(set->nodes);
  part.version = set->version;
  const auto serving = [this](dannan::agree::Slot asked) { return _locate(asked).value_or(dannan::agree::ReplicaSet{}); };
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
    _ranges(slot, [this, slot, id, state, commit_stamp, done = std::move(done)](std::optional<std::vector<dannan::agree::Name>> names) {
      if (!names) return done("the ranges in slot " + std::to_string(slot) + " could not be read");
      resolve(slot, *names, id, state, commit_stamp, done);
    });
  };
}

dannan::agree::Agreement::Resolver CrossRangeCommitter::resolver_of(std::shared_ptr<Commit> commit) {
  return [this, commit = std::move(commit)](dannan::agree::Slot slot, const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp,
                                            std::function<void(std::string)> done) {
    std::vector<dannan::agree::Name> names;
    for (const auto& part : commit->parts)
      if (part.range.slot == slot) names.push_back(part.range.name);
    resolve(slot, names, id, state, commit_stamp, std::move(done));
  };
}

void CrossRangeCommitter::resolve(dannan::agree::Slot slot, const std::vector<dannan::agree::Name>& names, const dannan::agree::TxnId& id,
                                  dannan::agree::TxnState state, uint64_t commit_stamp, std::function<void(std::string)> done) {
  // Its ranges were all dropped: nothing is left there to resolve.
  if (names.empty()) return done({});
  const auto set = _locate(slot);
  if (!set) return done("nobody is known to serve slot " + std::to_string(slot));
  struct Resolving {
    size_t left;
    std::string why;
    std::function<void(std::string)> done;
  };
  auto resolving = std::make_shared<Resolving>(Resolving{names.size(), {}, std::move(done)});
  for (const auto& name : names)
    resolve_range(_agreement, _executor, _settings.space, slot, name, set->nodes, set->version, _settings.deadline, id, state, commit_stamp,
                  [resolving](std::string why) {
                    if (resolving->why.empty()) resolving->why = std::move(why);
                    if (--resolving->left == 0) resolving->done(std::move(resolving->why));
                  });
}

}  // namespace kvasir::txn
