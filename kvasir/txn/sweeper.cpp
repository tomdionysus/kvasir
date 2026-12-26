//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/sweeper.h"

#include <utility>

namespace kvasir::txn {

Sweeper::Sweeper(Registers& registers, Registers::Resolver resolver, Settings settings, dannan::contract::Schedule schedule, Failing failing)
    : _registers(registers), _resolver(std::move(resolver)), _settings(settings), _schedule(std::move(schedule)), _failing(std::move(failing)) {}

void Sweeper::start() {
  if (_started || _stopped) return;
  _started = true;
  soon();
}

void Sweeper::soon() {
  if (!_started || _stopped) return;
  if (_out) {
    _follow = true;
    return;
  }
  // Left as it is, or a flurry of events would put it off for ever.
  if (_due_soon) return;
  _due_soon = true;
  wait(_settings.soon);
}

void Sweeper::stop() {
  _stopped = true;
  if (const auto cancel = std::exchange(_wait, nullptr)) cancel();
}

void Sweeper::wait(std::chrono::milliseconds after) {
  if (const auto cancel = std::exchange(_wait, nullptr)) cancel();
  _wait = _schedule(after, [this] { sweep(); });
}

void Sweeper::sweep() {
  _wait = nullptr;
  _due_soon = false;
  if (_stopped) return;
  _out = true;
  _registers.sweep(_resolver, _settings.deadline, [this](const Registers::Swept& swept) { ended(swept); });
}

void Sweeper::ended(const Registers::Swept& swept) {
  _out = false;
  if (_stopped) return;
  const bool clean = swept.whole && swept.left == 0;
  if (!clean && !_told) _failing(swept.why);
  _told = !clean;
  if (std::exchange(_follow, false)) return soon();
  wait(clean ? _settings.every : _settings.again);
}

}  // namespace kvasir::txn
