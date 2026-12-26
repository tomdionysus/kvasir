//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/opening.h"

#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace kvasir::catalog {

Opening::Opening(txn::Ledger& ledger, txn::Store& store, const Catalog& catalog, Settings settings, dannan::contract::Schedule schedule)
    : _ledger(ledger), _store(store), _catalog(catalog), _settings(settings), _schedule(std::move(schedule)) {}

void Opening::open(Done done) {
  _done = std::move(done);
  _store.mark_unread(catalog_table);
  read(1);
}

void Opening::stop() {
  _stopped = true;
  if (const auto cancel = std::exchange(_pause, nullptr)) cancel();
  _done = nullptr;
}

void Opening::read(size_t tried) {
  const auto marking = _store.marking(catalog_table).value_or(0);
  _ledger.read_table(catalog_table, [this, tried, marking](std::optional<txn::Ledger::Agreed> agreed) {
    if (_stopped) return;
    const bool absent = agreed && !agreed->absent.empty();
    if (agreed && !absent) {
      _store.open_table(catalog_table, marking, std::move(agreed->rows), std::move(agreed->names), agreed->counters);
      return finish(mark_tables());
    }
    if (tried >= _settings.tries) return finish("cannot read the catalog: tried " + std::to_string(tried) + " times");
    if (absent) return make_catalog(tried);
    again(tried, false);
  });
}

void Opening::again(size_t tried, bool now) {
  if (now) return read(tried + 1);
  _pause = _schedule(_settings.pause, [this, tried] {
    _pause = nullptr;
    read(tried + 1);
  });
}

// Read again whatever it is answered: another node may have made it first, or the
// answer been lost, and only the read says what is there.
void Opening::make_catalog(size_t tried) {
  txn::Store::Prepared birth;
  birth.tables.push_back({catalog_table, true});
  _ledger.commit(std::move(birth), [this, tried](txn::Ledger::Answer answer, uint64_t, const std::string&) {
    if (_stopped) return;
    again(tried, answer == txn::Ledger::Answer::committed || answer == txn::Ledger::Answer::refused);
  });
}

std::optional<std::string> Opening::mark_tables() {
  try {
    for (const auto& database : _catalog.database_names())
      for (const auto& name : _catalog.table_names(database).value_or(std::vector<std::string>{}))
        if (const auto table = _catalog.table({database, name})) _store.mark_unread(table->id);
    return std::nullopt;
  } catch (const std::exception& e) {
    // Bytes that are no definition, or a row with none in it.
    return std::string("cannot read the catalog: ") + e.what();
  }
}

void Opening::finish(std::optional<std::string> refused) { std::exchange(_done, nullptr)(std::move(refused)); }

}  // namespace kvasir::catalog
