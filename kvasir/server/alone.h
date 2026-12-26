//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "dannan/agree/agreement.h"
#include "dannan/contract/completion.h"
#include "dannan/contract/time_source.h"
#include "kvasir/txn/agreement_registers.h"
#include "kvasir/txn/cluster_events.h"

// What a node of one has in a cluster's place: the registers, agreed with nobody
// but itself over the acceptor store it is given, and the answers of a cluster in
// which nothing ever happens. A part of the composition root, and the one place
// that knows the node is alone.
//
// Thread safety: none of its own; everything runs on `executor`, which runs one
// thing at a time.
namespace kvasir::server {

class Alone final : public txn::ClusterEvents {
 public:
  // All of it outlives this.
  struct Parts {
    dannan::identity::NodeId self;
    // New at every start, so that no ballot is given twice.
    dannan::identity::NodeId epoch;
    // What the registers are kept in, in memory or on a disk.
    std::shared_ptr<dannan::agree::AcceptorStore> acceptors;
    boost::asio::any_io_executor executor;
    const dannan::contract::TimeSource& time;
    const dannan::contract::WallClock& clock;
    // Whose tasks run on `executor`.
    dannan::contract::Schedule schedule;
  };

  explicit Alone(Parts parts);
  // Once `executor` runs nothing more, and after whatever uses registers(). The
  // agreement's waits end with it.
  ~Alone() override = default;
  Alone(const Alone&) = delete;
  Alone& operator=(const Alone&) = delete;

  txn::Registers& registers() noexcept { return _registers; }

  // Why nothing may be opened over these acceptors, or nothing. Asked before
  // anything is: nobody else holds what they lost, so no wait would mend it.
  std::optional<std::string> refused() const;

  // Its sets are never formed again.
  dannan::contract::Cancel subscribe(Told told) override;
  std::optional<std::string> waiting() const override { return std::nullopt; }
  std::optional<std::string> cut_off() const override { return std::nullopt; }
  bool others() const override { return false; }
  std::optional<std::string> lost(dannan::agree::Slot) const override { return std::nullopt; }
  // There is no other member to wait for.
  void hold_seats(boost::asio::any_io_executor executor, Held held) override;

 private:
  const Parts _parts;
  const dannan::agree::ReplicaSet _replicas;
  // What this node publishes of itself, which only it reads.
  std::map<std::string, dannan::agree::Bytes> _adverts;
  dannan::agree::Agreement _agreement;
  txn::AgreementRegisters _registers;
};

}  // namespace kvasir::server
