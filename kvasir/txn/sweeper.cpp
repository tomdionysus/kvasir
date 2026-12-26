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

void Sweeper::start() {}

void Sweeper::soon() {}

void Sweeper::stop() {}

}  // namespace kvasir::txn
