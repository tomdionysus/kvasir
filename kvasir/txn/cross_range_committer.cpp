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
    std::vector<RowWrite> writes;
    // Told once its lay's change ends.
    bool ended = false;
    bool laid = false;
    // The range took the lay and refused it: a rival came first.
    bool refused = false;
    // The range is not there.
    bool absent = false;
    // Its lay was not taken: why.
    std::string why = {};
  };
  std::vector<Part> parts;
  Done done;
  std::shared_ptr<Registers::Transaction> transaction;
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

CrossRangeCommitter::CrossRangeCommitter(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Ranges ranges)
    : _registers(registers), _executor(std::move(executor)), _settings(std::move(settings)), _ranges(std::move(ranges)) {}

void CrossRangeCommitter::commit(std::map<Range, std::vector<RowWrite>> writes, Done done) {
  auto commit = std::make_shared<Commit>();
  commit->done = std::move(done);
  if (writes.empty()) return answer(commit, Answer::committed);
  for (auto& [range, rows] : writes) {
    if (!_registers.holds(range.slot)) return answer(commit, Answer::unavailable, 0, why_unserved(range.slot));
    commit->parts.push_back({range, std::move(rows)});
  }
  // Counted before anything is begun: nothing past the bound is laid.
  if (commit->slots().size() > dannan::agree::max_txn_parts) return answer(commit, Answer::too_many_ranges);
  _registers.begin(commit->parts.front().range.slot, _settings.lifetime, _settings.deadline,
                   [this, commit](std::shared_ptr<Registers::Transaction> transaction, const std::string& why) {
                     // No record: nothing was laid, so nothing took effect.
                     if (!transaction) return answer(commit, Answer::unavailable, 0, why);
                     commit->transaction = std::move(transaction);
                     lay(commit);
                   });
}

void CrossRangeCommitter::lay(const std::shared_ptr<Commit>& commit) {
  for (size_t i = 0; i < commit->parts.size(); ++i) {
    const auto& part = commit->parts[i];
    Batch batch;
    batch.operations.push_back(Lay{commit->transaction->id(), commit->transaction->record_slot(), part.writes});
    _registers.change(part.range, commit_change(std::move(batch)), 0, _settings.deadline, [this, commit, i](Registers::Told outcome) {
      auto& told = commit->parts[i];
      told.ended = true;
      if (outcome.committed) {
        const auto applied = decode_applied(outcome.result);
        told.laid = applied == std::vector<Applied>{{Verdict::laid}};
        told.absent = applied == std::vector<Applied>{{Verdict::absent}};
        told.refused = !told.laid && !told.absent;
      } else {
        told.why = std::move(outcome.why);
      }
      if (told.laid) commit->after = std::max(commit->after, outcome.floor);
      if (++commit->ended == commit->parts.size()) laid(commit);
    });
  }
}

void CrossRangeCommitter::laid(const std::shared_ptr<Commit>& commit) {
  const bool every = std::all_of(commit->parts.begin(), commit->parts.end(), [](const auto& part) { return part.laid; });
  if (!every) {
    commit->transaction->abort(commit->slots(), resolver_of(commit));
    // One range not there says it for all: run again, the commit is told the same.
    if (std::any_of(commit->parts.begin(), commit->parts.end(), [](const auto& part) { return part.absent; })) return answer(commit, Answer::absent);
    // A lay of unknown end is aborted with the rest.
    if (std::any_of(commit->parts.begin(), commit->parts.end(), [](const auto& part) { return part.refused; })) return answer(commit, Answer::refused);
    const auto lost = std::find_if(commit->parts.begin(), commit->parts.end(), [](const auto& part) { return !part.laid; });
    return answer(commit, Answer::unavailable, 0, lost->why);
  }
  commit->transaction->commit(commit->slots(), commit->after, resolver_of(commit), _settings.deadline, [this, commit](dannan::agree::TxnOutcome outcome) {
    if (outcome.committed) return answer(commit, Answer::committed, outcome.commit_stamp);
    if (outcome.unknown) return answer(commit, Answer::unknown);
    if (outcome.ended == dannan::agree::TxnEnded::aborted) return answer(commit, Answer::refused);
    answer(commit, Answer::unavailable, 0, std::move(outcome.why));
  });
}

void CrossRangeCommitter::answer(const std::shared_ptr<Commit>& commit, Answer answer, uint64_t stamp, std::string why) {
  boost::asio::post(_executor, [commit, answer, stamp, why = std::move(why)] { commit->done(answer, stamp, why); });
}

void CrossRangeCommitter::finish(dannan::agree::Slot slot, const RangeState::Intent& met, std::function<void(Met)> done) {
  _registers.finish(slot, met, resolver(), _settings.deadline, [done = std::move(done)](std::optional<dannan::agree::TxnState> state) {
    if (!state) return done(Met::unfinished);
    done(*state == dannan::agree::TxnState::pending ? Met::live : Met::finished);
  });
}

Registers::Resolver CrossRangeCommitter::resolver() {
  return [this](dannan::agree::Slot slot, const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp,
                std::function<void(std::string)> done) {
    _ranges(slot, [this, slot, id, state, commit_stamp, done = std::move(done)](std::optional<std::vector<dannan::agree::Name>> names) {
      if (!names) return done("the ranges in slot " + std::to_string(slot) + " could not be read");
      resolve(slot, *names, id, state, commit_stamp, done);
    });
  };
}

Registers::Resolver CrossRangeCommitter::resolver_of(std::shared_ptr<Commit> commit) {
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
  struct Resolving {
    size_t left;
    std::string why;
    std::function<void(std::string)> done;
  };
  auto resolving = std::make_shared<Resolving>(Resolving{names.size(), {}, std::move(done)});
  for (const auto& name : names)
    resolve_range(_registers, {slot, name}, _settings.deadline, id, state, commit_stamp, [resolving](std::string why) {
      if (resolving->why.empty()) resolving->why = std::move(why);
      if (--resolving->left == 0) resolving->done(std::move(resolving->why));
    });
}

}  // namespace kvasir::txn
