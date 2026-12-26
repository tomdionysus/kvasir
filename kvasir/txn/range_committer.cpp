//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/range_committer.h"

#include <boost/asio/post.hpp>
#include <utility>

#include "dannan/net/codec.h"

namespace kvasir::txn {

struct StepwiseCommitter::Batch {
  std::vector<std::vector<RowWrite>> commits;
  Done done;
  std::shared_ptr<Registers::Transaction> transaction;
  // Per commit: whether its lay was taken.
  std::vector<bool> laid;
  std::vector<Told> told;
};

StepwiseCommitter::StepwiseCommitter(Registers& registers, boost::asio::any_io_executor executor, Settings settings)
    : _registers(registers), _executor(std::move(executor)), _settings(std::move(settings)) {}

void StepwiseCommitter::commit(std::vector<std::vector<RowWrite>> commits, Done done) {
  auto batch = std::make_shared<Batch>();
  // Until a lay is taken no rival can have come first.
  batch->told.assign(commits.size(), Told{Answer::unavailable});
  batch->laid.assign(commits.size(), false);
  batch->commits = std::move(commits);
  batch->done = std::move(done);
  if (batch->commits.empty()) return answer(batch);
  _registers.begin(_settings.range.slot, _settings.lifetime, _settings.deadline,
                   [this, batch](std::shared_ptr<Registers::Transaction> transaction, const std::string& why) {
                     // No record: nothing was laid, so nothing took effect.
                     if (!transaction) {
                       for (auto& each : batch->told) each.why = why;
                       return answer(batch);
                     }
                     batch->transaction = std::move(transaction);
                     lay(batch);
                   });
}

void StepwiseCommitter::lay(std::shared_ptr<Batch> batch) {
  txn::Batch lays;
  for (const auto& writes : batch->commits) lays.operations.push_back(Lay{batch->transaction->id(), batch->transaction->record_slot(), writes});
  _registers.change(_settings.range, commit_change(std::move(lays)), 0, _settings.deadline, [this, batch](Registers::Told told) {
    if (!told.committed) {
      for (auto& each : batch->told) each.why = told.why;
      return abort(batch);
    }
    const auto applied = decode_applied(told.result);
    bool any = false;
    for (size_t i = 0; i < batch->commits.size() && i < applied.size(); ++i) {
      batch->laid[i] = applied[i].verdict == Verdict::laid;
      any = any || batch->laid[i];
      if (!batch->laid[i]) batch->told[i] = Told{applied[i].verdict == Verdict::absent ? Answer::absent : Answer::refused};
    }
    if (!any) return abort(batch);
    decide(batch, told.floor);
  });
}

void StepwiseCommitter::decide(std::shared_ptr<Batch> batch, uint64_t after) {
  batch->transaction->commit({_settings.range.slot}, after, resolver(), _settings.deadline, [this, batch](dannan::agree::TxnOutcome outcome) {
    const auto told = outcome.committed                                   ? Told{Answer::committed, outcome.commit_stamp}
                      : outcome.unknown                                   ? Told{Answer::unknown}
                      : outcome.ended == dannan::agree::TxnEnded::aborted ? Told{Answer::refused}
                                                                          : Told{Answer::unavailable, 0, outcome.why};
    for (size_t i = 0; i < batch->commits.size(); ++i)
      if (batch->laid[i]) batch->told[i] = told;
    answer(batch);
  });
}

void StepwiseCommitter::abort(std::shared_ptr<Batch> batch) {
  batch->transaction->abort({_settings.range.slot}, resolver());
  answer(batch);
}

void StepwiseCommitter::answer(const std::shared_ptr<Batch>& batch) {
  boost::asio::post(_executor, [batch] { batch->done(batch->told); });
}

void resolve_range(Registers& registers, const Range& range, std::chrono::milliseconds deadline, const dannan::agree::TxnId& id, dannan::agree::TxnState state,
                   uint64_t commit_stamp, std::function<void(std::string)> done) {
  const bool committed = state == dannan::agree::TxnState::committed;
  Batch resolve;
  resolve.operations.push_back(Resolve{id, committed, committed ? commit_stamp : 0});
  std::optional<uint64_t> raise;
  if (committed) raise = commit_stamp;
  registers.change(range, commit_change(std::move(resolve)), raise, deadline, [done = std::move(done)](Registers::Told told) {
    done(told.committed ? std::string() : told.why.empty() ? std::string("the range's resolve did not commit") : told.why);
  });
}

Registers::Resolver StepwiseCommitter::resolver() {
  return
      [this](dannan::agree::Slot, const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp, std::function<void(std::string)> done) {
        resolve_range(_registers, _settings.range, _settings.deadline, id, state, commit_stamp, std::move(done));
      };
}

namespace {

RangeCommitter::Told told_of(const Applied& applied) {
  if (applied.verdict == Verdict::committed) return {RangeCommitter::Answer::committed, applied.stamp};
  if (applied.verdict == Verdict::absent) return {RangeCommitter::Answer::absent};
  // Refused and not applied alike took no effect.
  return {applied.verdict == Verdict::unknown ? RangeCommitter::Answer::unknown : RangeCommitter::Answer::refused};
}

}  // namespace

StampedCommitter::StampedCommitter(Registers& registers, boost::asio::any_io_executor executor, Settings settings, Clock unix_ms)
    : _registers(registers), _executor(std::move(executor)), _settings(std::move(settings)), _unix_ms(std::move(unix_ms)) {}

void StampedCommitter::commit(std::vector<std::vector<RowWrite>> commits, Done done) {
  if (commits.empty()) return answer({}, {}, std::move(done));
  Batch batch;
  batch.now_unix_ms = _unix_ms();
  Ids ids;
  for (auto& writes : commits) {
    ids.push_back(_registers.operation_id());
    _open.insert(ids.back().counter());
    batch.operations.push_back(Commit{ids.back(), batch.now_unix_ms, std::move(writes)});
  }
  batch.release = Batch::Release{ids.front().issuer(), *_open.begin()};
  _registers.change_stamped(_settings.range, stamped_commit_change(std::move(batch)), _settings.deadline,
                            [this, ids = std::move(ids), done = std::move(done)](Registers::Told outcome) {
                              if (outcome.unknown) return settle(ids, std::move(outcome.why), done);
                              // Each commit's own stamp, not the outcome's: an attempt
                              // that met it already applied commits at a later one.
                              std::vector<Told> told;
                              if (outcome.committed)
                                for (const auto& applied : decode_applied(outcome.result)) told.push_back(told_of(applied));
                              told.resize(ids.size(), Told{Answer::unavailable, 0, outcome.why});
                              answer(ids, std::move(told), done);
                            });
}

void StampedCommitter::settle(Ids ids, std::string why, Done done) {
  _registers.read(_settings.range, _settings.deadline, [this, ids = std::move(ids), why = std::move(why), done = std::move(done)](Registers::Told outcome) {
    std::vector<Told> told(ids.size());
    if (outcome.committed) {
      try {
        const auto state = outcome.value ? decode_range(*outcome.value) : RangeState{};
        for (size_t i = 0; i < ids.size(); ++i) {
          const auto applied = find_applied(state, ids[i]);
          // Not there, it never will be: the read is ordered after it.
          told[i] = applied ? told_of(*applied) : Told{Answer::unavailable, 0, why};
        }
      } catch (const dannan::net::DecodeError&) {
        // Damaged: nobody can say. Whoever reads the rows to settle
        // the commit meets the damage, and tells of it.
        told.assign(ids.size(), Told{});
      }
    }
    answer(ids, std::move(told), done);
  });
}

void StampedCommitter::answer(const Ids& ids, std::vector<Told> told, Done done) {
  for (const auto& id : ids) _open.erase(id.counter());
  boost::asio::post(_executor, [told = std::move(told), done = std::move(done)] { done(told); });
}

}  // namespace kvasir::txn
