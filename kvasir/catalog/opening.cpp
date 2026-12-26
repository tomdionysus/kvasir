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
    const bool absent = agreed && !agreed->absent.empty();
    if (!_refused && tried < _settings.tries) {
      if (!agreed) return again(wanted, tried, false);
      if (absent && wanted.table == catalog_table) return make_catalog(wanted, tried);
    }
    --_under_way;
    if (absent && !_refused && wanted.table != catalog_table) {
      _refused = "cannot read " + wanted.name + ": the catalog names it, but its rows are lost";
    } else if (agreed && !absent && !_refused) {
      _store.open_table(wanted.table, std::move(agreed->rows), std::move(agreed->names), agreed->counters);
      if (wanted.table == catalog_table) took(wanted);
    } else if (!_refused) {
      _refused = "cannot read " + wanted.name + ": tried " + std::to_string(tried) + " times";
    }
    more();
  });
}

void Opening::again(const Wanted& wanted, size_t tried, bool now) {
  if (now) return read(wanted, tried + 1);
  _pauses[wanted.table] = _schedule(_settings.pause, [this, wanted, tried] {
    _pauses.erase(wanted.table);
    read(wanted, tried + 1);
  });
}

// Read again whatever it is answered: another node may have made it first, or the
// answer been lost, and only the read says what is there.
void Opening::make_catalog(const Wanted& wanted, size_t tried) {
  txn::Store::Prepared birth;
  birth.tables.push_back({wanted.table, true});
  _ledger.commit(std::move(birth), [this, wanted, tried](txn::Ledger::Answer answer, uint64_t, const std::string&) {
    if (_stopped) return;
    again(wanted, tried, answer == txn::Ledger::Answer::committed || answer == txn::Ledger::Answer::refused);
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
