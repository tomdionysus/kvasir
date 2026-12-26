//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/ledger_tables.h"

#include <utility>

namespace kvasir::txn {

LedgerTables::LedgerTables(Store& store, Ledger& ledger, boost::asio::any_io_executor executor, Settings settings, dannan::contract::Schedule schedule)
    : _store(store), _ledger(ledger), _executor(std::move(executor)), _settings(settings), _schedule(std::move(schedule)) {}

void LedgerTables::read(TableId, boost::asio::any_io_executor, Done) {}

void LedgerTables::stop() {}

}  // namespace kvasir::txn
