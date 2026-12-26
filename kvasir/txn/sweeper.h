//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <chrono>
#include <functional>
#include <string>

#include "dannan/contract/completion.h"
#include "kvasir/txn/registers.h"

// Says when this node finishes the transactions of owners that died
// (Registers::sweep). Nobody waits for one: whoever meets an intent finishes its
// transaction there and then, so a sweep only keeps what nobody meets from
// growing.
//
// Thread safety: none of its own; everything runs on the registers' executor, the
// schedule's tasks too. It goes once that runs nothing more.
namespace kvasir::txn {

class Sweeper {
 public:
  struct Settings {
    // From the start, or from an event of the cluster, to the sweep after it: past
    // the lifetime of a transaction whose owner died as the event was told.
    std::chrono::milliseconds soon{15'000};
    // From the end of one that left nothing to the next.
    std::chrono::milliseconds every{3'600'000};
    // The same where something was left, or not every slot was gone through.
    std::chrono::milliseconds again{300'000};
    // Of one sweep. What a short one leaves, the next takes.
    std::chrono::milliseconds deadline{20'000};
  };
  // Told why something was left: once, until a sweep leaves nothing.
  using Failing = std::function<void(const std::string& why)>;

  Sweeper(Registers& registers, Registers::Resolver resolver, Settings settings, dannan::contract::Schedule schedule, Failing failing);

  // From now on, the first one `soon`. Once.
  void start();
  // Something happened that may have left work: the next comes `soon`, unless it
  // is due sooner; with one under way, another follows it. Nothing before start().
  void soon();
  // No other is begun and no wait is left on the clock. One under way ends unheard.
  void stop();

 private:
  void wait(std::chrono::milliseconds after);
  void sweep();
  void ended(const Registers::Swept& swept);

  Registers& _registers;
  const Registers::Resolver _resolver;
  const Settings _settings;
  const dannan::contract::Schedule _schedule;
  const Failing _failing;
  bool _started = false, _stopped = false;
  // One is under way, and whether another is to follow it soon.
  bool _out = false, _follow = false;
  // The wait on the clock is one of `soon`.
  bool _due_soon = false;
  bool _told = false;
  dannan::contract::Cancel _wait;
};

}  // namespace kvasir::txn
