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
  std::shared_ptr<dannan::agree::Agreement::Transaction> transaction;
  // Per commit: whether its lay was taken.
  std::vector<bool> laid;
  std::vector<Told> told;
};

StepwiseCommitter::StepwiseCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Stamp now)
    : _agreement(agreement), _executor(std::move(executor)), _settings(std::move(settings)), _now(std::move(now)) {}

void StepwiseCommitter::commit(std::vector<std::vector<RowWrite>> commits, Done done) {
  auto batch = std::make_shared<Batch>();
  batch->told.assign(commits.size(), Told{Answer::refused});
  batch->laid.assign(commits.size(), false);
  batch->commits = std::move(commits);
  batch->done = std::move(done);
  if (batch->commits.empty()) return answer(batch);
  dannan::agree::Agreement::TxnOptions options;
  options.now = _now;
  options.lifetime = _settings.lifetime;
  _agreement.txn_begin(_settings.space, _settings.slot, _settings.replicas, _settings.version, std::move(options), _settings.deadline, _executor,
                       [this, batch](std::shared_ptr<dannan::agree::Agreement::Transaction> transaction, dannan::agree::Outcome) {
                         // No record: nothing was laid, so nothing took effect.
                         if (!transaction) return answer(batch);
                         batch->transaction = std::move(transaction);
                         lay(batch);
                       });
}

void StepwiseCommitter::lay(std::shared_ptr<Batch> batch) {
  txn::Batch lays;
  for (const auto& writes : batch->commits) lays.operations.push_back(Lay{batch->transaction->id(), batch->transaction->record_slot(), writes});
  _agreement.change(
      _settings.space, _settings.slot, {_settings.name}, _settings.replicas, _settings.version, commit_change(std::move(lays)), {}, _settings.deadline,
      _executor,
      [this, batch](dannan::agree::Outcome outcome) {
        if (!outcome.committed) return abort(batch);
        const auto applied = decode_applied(outcome.result);
        bool any = false;
        for (size_t i = 0; i < batch->commits.size() && i < applied.size(); ++i) {
          batch->laid[i] = applied[i].verdict == Verdict::laid;
          any = any || batch->laid[i];
        }
        if (!any) return abort(batch);
        decide(batch, outcome.stamp_floor.value_or(0));
      },
      0);
}

void StepwiseCommitter::decide(std::shared_ptr<Batch> batch, uint64_t after) {
  batch->transaction->commit({_settings.slot}, after, resolver(), _settings.deadline, _executor, [this, batch](dannan::agree::TxnOutcome outcome) {
    for (size_t i = 0; i < batch->commits.size(); ++i)
      if (batch->laid[i])
        batch->told[i] = outcome.committed ? Told{Answer::committed, outcome.commit_stamp} : Told{outcome.unknown ? Answer::unknown : Answer::refused};
    answer(batch);
  });
}

void StepwiseCommitter::abort(std::shared_ptr<Batch> batch) {
  batch->transaction->abort({_settings.slot}, resolver(), _executor);
  answer(batch);
}

void StepwiseCommitter::answer(const std::shared_ptr<Batch>& batch) {
  boost::asio::post(_executor, [batch] { batch->done(batch->told); });
}

void resolve_range(dannan::agree::Agreement& agreement, const boost::asio::any_io_executor& executor, const std::string& space, dannan::agree::Slot slot,
                   const dannan::agree::Name& name, const std::vector<dannan::identity::NodeId>& replicas, uint64_t version, std::chrono::milliseconds deadline,
                   const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp, std::function<void(std::string)> done) {
  const bool committed = state == dannan::agree::TxnState::committed;
  Batch resolve;
  resolve.operations.push_back(Resolve{id, committed, committed ? commit_stamp : 0});
  std::optional<uint64_t> raise;
  if (committed) raise = commit_stamp;
  agreement.change(
      space, slot, {name}, replicas, version, commit_change(std::move(resolve)), {}, deadline, executor,
      [done = std::move(done)](dannan::agree::Outcome outcome) {
        done(outcome.committed ? std::string() : outcome.why.empty() ? std::string("the range's resolve did not commit") : outcome.why);
      },
      raise);
}

dannan::agree::Agreement::Resolver StepwiseCommitter::resolver() {
  return
      [this](dannan::agree::Slot, const dannan::agree::TxnId& id, dannan::agree::TxnState state, uint64_t commit_stamp, std::function<void(std::string)> done) {
        resolve_range(_agreement, _executor, _settings.space, _settings.slot, _settings.name, _settings.replicas, _settings.version, _settings.deadline, id,
                      state, commit_stamp, std::move(done));
      };
}

namespace {

RangeCommitter::Told told_of(const Applied& applied) {
  if (applied.verdict == Verdict::committed) return {RangeCommitter::Answer::committed, applied.stamp};
  // Refused and not applied alike took no effect.
  return {applied.verdict == Verdict::unknown ? RangeCommitter::Answer::unknown : RangeCommitter::Answer::refused};
}

}  // namespace

StampedCommitter::StampedCommitter(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Clock now, Clock unix_ms)
    : _agreement(agreement), _executor(std::move(executor)), _settings(std::move(settings)), _now(std::move(now)), _unix_ms(std::move(unix_ms)) {}

void StampedCommitter::commit(std::vector<std::vector<RowWrite>> commits, Done done) {
  if (commits.empty()) return answer({}, {}, std::move(done));
  Batch batch;
  batch.now_unix_ms = _unix_ms();
  Ids ids;
  for (auto& writes : commits) {
    ids.push_back(_agreement.operation_id());
    _open.insert(ids.back().counter());
    batch.operations.push_back(Commit{ids.back(), batch.now_unix_ms, std::move(writes)});
  }
  batch.release = Batch::Release{ids.front().issuer(), *_open.begin()};
  _agreement.change_stamped(_settings.space, _settings.slot, {_settings.name}, _settings.replicas, _settings.version, stamped_commit_change(std::move(batch)),
                            _now, _settings.deadline, _executor, [this, ids = std::move(ids), done = std::move(done)](dannan::agree::Outcome outcome) {
                              if (outcome.unknown) return settle(ids, done);
                              // Each commit's own stamp, not the outcome's: an attempt
                              // that met it already applied commits at a later one.
                              std::vector<Told> told;
                              if (outcome.committed)
                                for (const auto& applied : decode_applied(outcome.result)) told.push_back(told_of(applied));
                              told.resize(ids.size(), Told{Answer::refused});
                              answer(ids, std::move(told), done);
                            });
}

void StampedCommitter::settle(Ids ids, Done done) {
  _agreement.read(_settings.space, _settings.slot, {_settings.name}, _settings.replicas, _settings.version, {}, _settings.deadline, _executor,
                  [this, ids = std::move(ids), done = std::move(done)](dannan::agree::Outcome outcome) {
                    std::vector<Told> told(ids.size());
                    if (outcome.committed) {
                      try {
                        const auto state = outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]);
                        for (size_t i = 0; i < ids.size(); ++i) {
                          const auto applied = find_applied(state, ids[i]);
                          told[i] = applied ? told_of(*applied) : Told{Answer::refused};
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
