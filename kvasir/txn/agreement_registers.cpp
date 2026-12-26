//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/agreement_registers.h"

#include <boost/asio/post.hpp>
#include <utility>

#include "dannan/agree/transaction.h"

namespace kvasir::txn {

namespace {

std::function<void(dannan::agree::Outcome)> telling(Registers::Done done) {
  return [done = std::move(done)](dannan::agree::Outcome outcome) {
    Registers::Told told;
    told.committed = outcome.committed;
    told.unknown = outcome.unknown;
    told.why = std::move(outcome.why);
    if (!outcome.values.empty()) told.value = std::move(outcome.values[0]);
    told.result = std::move(outcome.result);
    told.floor = outcome.stamp_floor.value_or(0);
    done(std::move(told));
  };
}

}  // namespace

class AgreementRegisters::Begun final : public Registers::Transaction {
 public:
  Begun(std::shared_ptr<dannan::agree::Agreement::Transaction> transaction, boost::asio::any_io_executor executor)
      : _transaction(std::move(transaction)), _executor(std::move(executor)) {}

  dannan::agree::TxnId id() const override { return _transaction->id(); }
  dannan::agree::Slot record_slot() const override { return _transaction->record_slot(); }
  void commit(std::vector<dannan::agree::Slot> slots, uint64_t after, Resolver resolver, Deadline deadline,
              std::function<void(dannan::agree::TxnOutcome)> done) override {
    _transaction->commit(std::move(slots), after, std::move(resolver), deadline, _executor, std::move(done));
  }
  void abort(std::vector<dannan::agree::Slot> slots, Resolver resolver) override { _transaction->abort(std::move(slots), std::move(resolver), _executor); }

 private:
  const std::shared_ptr<dannan::agree::Agreement::Transaction> _transaction;
  const boost::asio::any_io_executor _executor;
};

AgreementRegisters::AgreementRegisters(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, std::string space, Locate locate, Stamp now)
    : _agreement(agreement), _executor(std::move(executor)), _space(std::move(space)), _locate(std::move(locate)), _now(std::move(now)) {}

void AgreementRegisters::unserved(dannan::agree::Slot slot, Done done) const {
  Told told;
  told.why = why_unserved(slot);
  boost::asio::post(_executor, [told = std::move(told), done = std::move(done)] { done(told); });
}

bool AgreementRegisters::holds(dannan::agree::Slot slot) const { return _locate(slot).has_value(); }

dannan::agree::OperationId AgreementRegisters::operation_id() { return _agreement.operation_id(); }

void AgreementRegisters::change(const Range& range, dannan::agree::Change change, std::optional<uint64_t> raise, Deadline deadline, Done done) {
  const auto set = _locate(range.slot);
  if (!set) return unserved(range.slot, std::move(done));
  _agreement.change(_space, range.slot, {range.name}, set->nodes, set->version, std::move(change), {}, deadline, _executor, telling(std::move(done)), raise);
}

void AgreementRegisters::change_stamped(const Range& range, dannan::agree::StampedChange change, Deadline deadline, Done done) {
  const auto set = _locate(range.slot);
  if (!set) return unserved(range.slot, std::move(done));
  _agreement.change_stamped(_space, range.slot, {range.name}, set->nodes, set->version, std::move(change), _now, deadline, _executor, telling(std::move(done)));
}

void AgreementRegisters::read(const Range& range, Deadline deadline, Done done) {
  const auto set = _locate(range.slot);
  if (!set) return unserved(range.slot, std::move(done));
  _agreement.read(_space, range.slot, {range.name}, set->nodes, set->version, {}, deadline, _executor, telling(std::move(done)));
}

void AgreementRegisters::read_held(const Range& range, Deadline deadline, Done done) { read(range, deadline, std::move(done)); }

void AgreementRegisters::begin(dannan::agree::Slot slot, uint64_t lifetime, Deadline deadline,
                               std::function<void(std::shared_ptr<Transaction>, std::string why)> done) {
  const auto set = _locate(slot);
  if (!set) return boost::asio::post(_executor, [done = std::move(done), slot] { done(nullptr, why_unserved(slot)); });
  dannan::agree::Agreement::TxnOptions options;
  options.now = _now;
  options.lifetime = lifetime;
  _agreement.txn_begin(
      _space, slot, set->nodes, set->version, std::move(options), deadline, _executor,
      [executor = _executor, done = std::move(done)](std::shared_ptr<dannan::agree::Agreement::Transaction> begun, dannan::agree::Outcome outcome) {
        if (!begun) return done(nullptr, std::move(outcome.why));
        done(std::make_shared<Begun>(std::move(begun), executor), {});
      });
}

void AgreementRegisters::state(const RangeState::Intent& intent, uint64_t snapshot, Deadline deadline,
                               std::function<void(std::optional<dannan::agree::TxnState>, uint64_t)> done) {
  const auto set = _locate(intent.record_slot);
  if (!set) return boost::asio::post(_executor, [done = std::move(done)] { done(std::nullopt, 0); });
  _agreement.txn_state(
      _space, dannan::agree::Intent{intent.id, intent.record_slot, std::nullopt}, set->nodes, set->version, deadline, _executor,
      [done = std::move(done)](std::optional<dannan::agree::TxnState> state, dannan::agree::TxnRecord record, dannan::agree::Outcome) {
        done(state, state == dannan::agree::TxnState::committed ? record.commit_stamp : 0);
      },
      snapshot);
}

void AgreementRegisters::finish(dannan::agree::Slot slot, const RangeState::Intent& met, Resolver resolver, Deadline deadline,
                                std::function<void(std::optional<dannan::agree::TxnState>)> done) {
  auto set = _locate(slot);
  if (!set) return boost::asio::post(_executor, [done = std::move(done)] { done(std::nullopt); });
  // No names: the intent is a row's, inside the range's register, and only the resolver can undo it.
  dannan::agree::TxnPart part;
  part.slot = slot;
  part.replicas = std::move(set->nodes);
  part.version = set->version;
  _agreement.txn_finish(
      _space, dannan::agree::Intent{met.id, met.record_slot, std::nullopt}, std::move(part), serving(), _now(), deadline, _executor,
      [done = std::move(done)](std::optional<dannan::agree::TxnState> state, dannan::agree::TxnRecord, dannan::agree::Outcome outcome) {
        done(outcome.committed ? state : std::nullopt);
      },
      std::move(resolver));
}

void AgreementRegisters::sweep(Resolver resolver, Deadline deadline, std::function<void(Swept)> done) {
  _agreement.txn_sweep(
      _space, serving(), _now(), deadline, _executor,
      [done = std::move(done)](dannan::agree::Agreement::Swept swept) {
        done({swept.finished, swept.left, std::move(swept.why), swept.whole});
      },
      std::move(resolver));
}

dannan::agree::Agreement::Serving AgreementRegisters::serving() const {
  return [locate = _locate](dannan::agree::Slot asked) { return locate(asked).value_or(dannan::agree::ReplicaSet{}); };
}

}  // namespace kvasir::txn
