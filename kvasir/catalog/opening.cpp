//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/catalog/opening.h"

#include <exception>
#include <set>
#include <string>
#include <utility>

#include "kvasir/catalog/catalog_codec.h"

namespace kvasir::catalog {

txn::Opened open_catalog(txn::Store& store, uint64_t marking, txn::Ledger::Agreed agreed) {
  if (store.marking(catalog_table) != marking) return {txn::Opened::How::not_so_marked, {}};
  std::set<txn::TableId> defined;
  try {
    for (const auto& row : agreed.rows)
      if (row.row && is_table_key(row.key)) defined.insert(decode_table(row.row->at(0).value()).id);
  } catch (const std::exception& e) {
    return {txn::Opened::How::damaged, e.what()};
  }
  const auto tables = store.tables();
  const std::set<txn::TableId> held(tables.begin(), tables.end());
  for (const auto table : defined)
    if (!held.contains(table)) store.mark_unread(table);
  if (!store.open_table(catalog_table, marking, std::move(agreed.rows), std::move(agreed.names), agreed.counters)) return {txn::Opened::How::not_so_marked, {}};
  for (const auto table : held)
    if (table != catalog_table && !defined.contains(table)) store.drop_table(table);
  return {};
}

Opening::Opening(txn::Ledger& ledger, txn::Store& store, Settings settings, dannan::contract::Schedule schedule, Cluster cluster)
    : _ledger(ledger), _store(store), _settings(settings), _schedule(std::move(schedule)), _cluster(std::move(cluster)) {}

void Opening::open(Done done) {
  _done = std::move(done);
  _store.mark_unread(catalog_table);
  read(1);
}

void Opening::wake() {
  if (_stopped) return;
  if (_old && !_cluster.cut_off()) {
    _old = false;
    _store.forget_table(catalog_table);
  }
  if (_waiting) read(*std::exchange(_waiting, std::nullopt));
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
    // Forgotten since it was asked for: what came, even that it is not there, says
    // nothing of what the cluster holds now, and was no failed try.
    if (absent && _store.marking(catalog_table) != marking) return read(tried);
    if (agreed && !absent) {
      if (opened(tried, marking, std::move(*agreed))) finish(std::nullopt);
      return;
    }
    if (wait(tried)) return;
    if (!agreed && _cluster.cut_off()) return read_held(tried);
    if (absent) {
      if (const auto lost = _cluster.lost()) return finish("the catalog is lost: " + *lost);
    }
    if (tried >= _settings.tries) return finish("cannot read the catalog: tried " + std::to_string(tried) + " times");
    if (absent) return hold(tried);
    again(tried, false);
  });
}

void Opening::read_held(size_t tried) {
  const auto marking = _store.marking(catalog_table).value_or(0);
  _ledger.read_table_held(catalog_table, [this, tried, marking](std::optional<txn::Ledger::Agreed> agreed) {
    if (_stopped) return;
    // In contact again: no event is to come that would have an old one forgotten.
    const auto why = _cluster.cut_off();
    if (!why) return read(tried);
    if (!agreed || !agreed->absent.empty()) return wait_for(tried, "the catalog is not held here: " + *why);
    if (!opened(tried, marking, std::move(*agreed))) return;
    _old = true;
    _cluster.old(*why);
    finish(std::nullopt);
  });
}

bool Opening::opened(size_t tried, uint64_t marking, txn::Ledger::Agreed agreed) {
  const auto opened = open_catalog(_store, marking, std::move(agreed));
  if (opened.how == txn::Opened::How::opened) return true;
  if (opened.how == txn::Opened::How::damaged)
    finish("cannot read the catalog: " + opened.why);
  else
    read(tried);
  return false;
}

bool Opening::wait(size_t tried) {
  auto why = _cluster.waiting();
  if (!why) return false;
  wait_for(tried, std::move(*why));
  return true;
}

void Opening::wait_for(size_t tried, std::string why) {
  _waiting = tried;
  tell(std::move(why));
}

void Opening::tell(std::string why) {
  if (_waits_for == why) return;
  _waits_for = std::move(why);
  _cluster.waits(*_waits_for);
}

void Opening::again(size_t tried, bool now) {
  if (now) return read(tried + 1);
  _pause = _schedule(_settings.pause, [this, tried] {
    _pause = nullptr;
    read(tried + 1);
  });
}

void Opening::hold(size_t tried) {
  const auto marking = _store.marking(catalog_table);
  _cluster.hold([this, tried, marking](std::optional<std::string> refused) {
    if (_stopped) return;
    // Its set was formed again since it was found absent.
    if (_store.marking(catalog_table) != marking) return read(tried);
    if (!refused) return make_catalog(tried);
    if (wait(tried)) return;
    tell("the members' seats are not held: " + *refused);
    again(tried, false);
  });
}

// Read again whatever it is answered: another node may have made it first, or the
// answer been lost, and only the read says what is there.
void Opening::make_catalog(size_t tried) {
  txn::Store::Prepared birth;
  birth.tables.push_back({catalog_table, true});
  _ledger.commit(std::move(birth), [this, tried](txn::Ledger::Answer answer, uint64_t, const std::string&) {
    if (_stopped) return;
    const bool there = answer == txn::Ledger::Answer::committed || answer == txn::Ledger::Answer::refused;
    if (there || !wait(tried)) again(tried, there);
  });
}

void Opening::finish(std::optional<std::string> refused) { std::exchange(_done, nullptr)(std::move(refused)); }

}  // namespace kvasir::catalog
