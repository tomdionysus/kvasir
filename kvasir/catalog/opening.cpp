//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/opening.h"

#include <exception>
#include <utility>

namespace kvasir::catalog {

Opening::Opening(txn::Ledger& ledger, txn::Store& store, const Catalog& catalog, Settings settings, dannan::contract::Schedule schedule)
    : _ledger(ledger), _store(store), _catalog(catalog), _settings(settings), _schedule(std::move(schedule)) {}

void Opening::open(Done done) {
  _done = std::move(done);
  _wanted.push_back({catalog_table, "the catalog"});
  more();
}

void Opening::stop() {
  _stopped = true;
  for (const auto& [_, cancel] : _pauses) cancel();
  _pauses.clear();
  _done = nullptr;
}

void Opening::more() {
  while (!_refused && _next < _wanted.size() && _under_way < _settings.at_once) {
    ++_under_way;
    read(_wanted[_next++], 1);
  }
  if (_under_way == 0) std::exchange(_done, nullptr)(_refused);
}

void Opening::read(const Wanted& wanted, size_t tried) {
  _ledger.read_table(wanted.table, [this, wanted, tried](std::optional<txn::Ledger::Agreed> agreed) {
    if (_stopped) return;
    if (!agreed && !_refused && tried < _settings.tries) {
      _pauses[wanted.table] = _schedule(_settings.pause, [this, wanted, tried] {
        _pauses.erase(wanted.table);
        read(wanted, tried + 1);
      });
      return;
    }
    --_under_way;
    if (agreed && !_refused) {
      _store.open_table(wanted.table, std::move(agreed->rows), std::move(agreed->names), agreed->counters);
      if (wanted.table == catalog_table) took(wanted);
    } else if (!_refused) {
      _refused = "cannot read " + wanted.name + ": tried " + std::to_string(tried) + " times";
    }
    more();
  });
}

void Opening::took(const Wanted& wanted) {
  try {
    for (const auto& database : _catalog.database_names())
      for (const auto& name : _catalog.table_names(database).value_or(std::vector<std::string>{}))
        if (const auto table = _catalog.table({database, name})) _wanted.push_back({table->id, "table '" + database + "." + name + "'"});
  } catch (const std::exception& e) {
    // Bytes that are no definition, or a row with none in it.
    _refused = "cannot read " + wanted.name + ": " + e.what();
  }
}

}  // namespace kvasir::catalog
