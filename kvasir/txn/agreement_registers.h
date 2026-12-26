//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <functional>
#include <optional>
#include <string>

#include "dannan/agree/agreement.h"
#include "kvasir/txn/registers.h"

// The registers over Dannan's agreement as it is before the membership redesign:
// each call names the replica set and its version, which `locate` gives. The one
// place in Kvasir that knows of either.
//
// A slot nobody is known to serve is refused. It outlives nothing: a call under
// way needs the agreement and not this.
namespace kvasir::txn {

class AgreementRegisters final : public Registers {
 public:
  // Who serves a slot; none for a slot not known. Asked on the agreement's
  // executor too.
  using Locate = std::function<std::optional<dannan::agree::ReplicaSet>(dannan::agree::Slot)>;
  // The hybrid clock's stamp now, as Dannan's TxnOptions::now takes it.
  using Stamp = std::function<uint64_t()>;

  AgreementRegisters(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, std::string space, Locate locate, Stamp now);

  bool holds(dannan::agree::Slot slot) const override;
  dannan::agree::OperationId operation_id() override;
  void change(const Range& range, dannan::agree::Change change, std::optional<uint64_t> raise, Deadline deadline, Done done) override;
  void change_stamped(const Range& range, dannan::agree::StampedChange change, Deadline deadline, Done done) override;
  void read(const Range& range, Deadline deadline, Done done) override;
  // Read strictly: this agreement has no read of its own copy, and it is only run
  // for a node of one, where they are the same.
  void read_held(const Range& range, Deadline deadline, Done done) override;
  void begin(dannan::agree::Slot slot, uint64_t lifetime, Deadline deadline, std::function<void(std::shared_ptr<Transaction>, std::string why)> done) override;
  void state(const RangeState::Intent& intent, uint64_t snapshot, Deadline deadline,
             std::function<void(std::optional<dannan::agree::TxnState>, uint64_t commit_stamp)> done) override;
  void finish(dannan::agree::Slot slot, const RangeState::Intent& met, Resolver resolver, Deadline deadline,
              std::function<void(std::optional<dannan::agree::TxnState>)> done) override;
  void sweep(Resolver resolver, Deadline deadline, std::function<void(Swept)> done) override;

 private:
  class Begun;
  void unserved(dannan::agree::Slot slot, Done done) const;
  // `_locate` as Dannan asks it: a slot not known is an empty set.
  dannan::agree::Agreement::Serving serving() const;

  dannan::agree::Agreement& _agreement;
  const boost::asio::any_io_executor _executor;
  const std::string _space;
  const Locate _locate;
  const Stamp _now;
};

}  // namespace kvasir::txn
