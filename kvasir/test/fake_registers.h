//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <boost/asio/post.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kvasir/txn/registers.h"

// Registers that hold every call until the test answers it: taken, as a cluster
// with a majority takes it, or ended as the test says.
namespace kvasir::txn {

class FakeRegisters final : public Registers {
 public:
  explicit FakeRegisters(boost::asio::any_io_executor executor) : _executor(std::move(executor)) {}

  struct FakeTransaction final : Transaction {
    FakeTransaction(FakeRegisters& registers, dannan::agree::TxnId id, dannan::agree::Slot slot) : _registers(registers), _id(id), _slot(slot) {}
    dannan::agree::TxnId id() const override { return _id; }
    dannan::agree::Slot record_slot() const override { return _slot; }
    void commit(std::vector<dannan::agree::Slot>, uint64_t after, Resolver, Deadline, std::function<void(dannan::agree::TxnOutcome)> done) override {
      _registers.decides.push_back({after, std::move(done)});
    }
    void abort(std::vector<dannan::agree::Slot> slots, Resolver) override { _registers.aborted.push_back(std::move(slots)); }

   private:
    FakeRegisters& _registers;
    const dannan::agree::TxnId _id;
    const dannan::agree::Slot _slot;
  };

  bool holds(dannan::agree::Slot slot) const override { return !not_held.contains(slot); }
  dannan::agree::OperationId operation_id() override {
    dannan::agree::OperationId id;
    id.bytes[0] = 1;
    id.bytes[39] = ++_ids;
    return id;
  }
  void change(const Range& range, dannan::agree::Change change, std::optional<uint64_t>, Deadline, Done done) override {
    calls.push_back({range, std::move(change), std::move(done)});
  }
  void change_stamped(const Range& range, dannan::agree::StampedChange change, Deadline, Done done) override {
    calls.push_back({range, [this, change = std::move(change)](auto current) { return change(current, ++stamp); }, std::move(done)});
  }
  void read(const Range& range, Deadline, Done done) override { calls.push_back({range, nullptr, std::move(done)}); }
  void read_held(const Range& range, Deadline, Done done) override { calls.push_back({range, nullptr, std::move(done), true}); }
  void begin(dannan::agree::Slot slot, uint64_t, Deadline, std::function<void(std::shared_ptr<Transaction>, std::string)> done) override {
    dannan::agree::TxnId id;
    id.bytes[7] = ++_ids;
    begun.push_back({std::make_shared<FakeTransaction>(*this, id, slot), std::move(done)});
  }
  void state(const RangeState::Intent&, uint64_t, Deadline, std::function<void(std::optional<dannan::agree::TxnState>, uint64_t)> done) override {
    boost::asio::post(_executor, [done = std::move(done)] { done(std::nullopt, 0); });
  }
  void finish(dannan::agree::Slot, const RangeState::Intent&, Resolver, Deadline, std::function<void(std::optional<dannan::agree::TxnState>)> done) override {
    boost::asio::post(_executor, [done = std::move(done)] { done(std::nullopt); });
  }
  void sweep(Resolver resolver, Deadline deadline, std::function<void(Swept)> done) override {
    sweeps.push_back({std::move(resolver), deadline, std::move(done)});
  }

  // Takes a change or a read, the oldest first by its place. Not heard, it took
  // effect and its caller is told that nobody can say.
  void take(size_t which, bool heard = true) {
    auto& call = calls.at(which);
    Told told;
    told.committed = true;
    std::vector<std::optional<dannan::agree::Bytes>> now{value(call.range)};
    if (call.change) {
      auto changed = call.change(now);
      told.result = std::move(changed.result);
      now = std::move(changed.values);
      if (now.at(0)) values[call.range] = *now[0];
    }
    told.value = now.at(0);
    if (!heard) return lose(which, true);
    end(which, std::move(told));
  }
  // It took no effect, or nobody can say.
  void lose(size_t which, bool unknown = false) {
    Told told;
    told.unknown = unknown;
    told.why = "no majority";
    end(which, std::move(told));
  }
  void end(size_t which, Told told) {
    boost::asio::post(_executor, [done = std::exchange(calls.at(which).done, nullptr), told = std::move(told)] { done(told); });
  }
  // Whether a transaction's record could be written: not, for the reason lose() gives.
  void began(size_t which, bool written) {
    auto& one = begun.at(which);
    boost::asio::post(_executor, [done = std::exchange(one.second, nullptr), transaction = written ? one.first : nullptr] {
      done(transaction, transaction ? "" : "no majority");
    });
  }
  void decided(size_t which, dannan::agree::TxnOutcome outcome) {
    boost::asio::post(_executor, [done = std::exchange(decides.at(which).second, nullptr), outcome = std::move(outcome)] { done(outcome); });
  }

  // A sweep ended so.
  void swept(size_t which, Swept as) {
    boost::asio::post(_executor, [done = std::exchange(sweeps.at(which).done, nullptr), as = std::move(as)] { done(as); });
  }

  std::optional<dannan::agree::Bytes> value(const Range& range) const {
    const auto found = values.find(range);
    return found == values.end() ? std::nullopt : std::optional(found->second);
  }

  struct Call {
    Range range;
    // None: a read.
    dannan::agree::Change change;
    Done done;
    // A read of what this node holds.
    bool held = false;
  };
  std::vector<Call> calls;
  struct Sweep {
    Resolver resolver;
    Deadline deadline;
    std::function<void(Swept)> done;
  };
  std::vector<Sweep> sweeps;
  std::vector<std::pair<std::shared_ptr<Transaction>, std::function<void(std::shared_ptr<Transaction>, std::string)>>> begun;
  // Each commit of a record: what it must follow, and its answer.
  std::vector<std::pair<uint64_t, std::function<void(dannan::agree::TxnOutcome)>>> decides;
  std::vector<std::vector<dannan::agree::Slot>> aborted;
  std::map<Range, dannan::agree::Bytes> values;
  std::set<dannan::agree::Slot> not_held;
  uint64_t stamp = 100;

 private:
  boost::asio::any_io_executor _executor;
  uint8_t _ids = 0;
};

}  // namespace kvasir::txn
