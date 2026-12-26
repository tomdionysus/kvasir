//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/ledger_tables.h"

#include <boost/asio/post.hpp>
#include <utility>

namespace kvasir::txn {

LedgerTables::LedgerTables(Store& store, Ledger& ledger, OpenTable open, boost::asio::any_io_executor executor, Settings settings,
                           dannan::contract::Schedule schedule)
    : _store(store), _ledger(ledger), _open(std::move(open)), _executor(std::move(executor)), _settings(settings), _schedule(std::move(schedule)) {}

void LedgerTables::read(TableId table, boost::asio::any_io_executor executor, Done done) {
  boost::asio::post(_executor,
                    [this, table, executor = std::move(executor), done = std::move(done)]() mutable { ask(table, std::move(executor), std::move(done)); });
}

void LedgerTables::ask(TableId table, boost::asio::any_io_executor executor, Done done) {
  Asker asker{std::move(executor), std::move(done), nullptr};
  if (_stopped) return tell(std::move(asker), Answer::unavailable, "the node is stopping");
  if (!_store.is_unread(table) && !_store.wanted(table)) return tell(std::move(asker), Answer::read, {});
  const uint64_t id = _next_asker++;
  asker.deadline = _schedule(_settings.deadline, [this, table, id] { expire(table, id); });
  _readings[table].askers.emplace(id, std::move(asker));
  want(table);
}

void LedgerTables::want(TableId table) {
  auto& reading = _readings.at(table);
  if (reading.out || reading.queued || reading.pause) return;
  reading.queued = true;
  _turn.push_back(table);
  more();
}

void LedgerTables::more() {
  while (_out < _settings.at_once && !_turn.empty()) {
    const auto table = _turn.front();
    _turn.pop_front();
    auto& reading = _readings.at(table);
    reading.queued = false;
    reading.out = true;
    ++_out;
    if (const auto draw = _store.wanted(table)) {
      _ledger.draw(table, *draw, [this, table, draw = *draw](std::optional<Ledger::Drawn> drawn) { drew(table, draw, std::move(drawn)); });
      continue;
    }
    const auto marking = _store.marking(table).value_or(0);
    _ledger.read_table(table, [this, table, marking](std::optional<Ledger::Agreed> agreed) { took(table, marking, std::move(agreed)); });
  }
}

void LedgerTables::took(TableId table, uint64_t marking, std::optional<Ledger::Agreed> agreed) {
  --_out;
  if (_stopped) return;
  auto& reading = _readings.at(table);
  reading.out = false;
  // Dropped meanwhile: gone, not lost, and nothing to ask for again.
  if (!_store.is_unread(table)) return finish(table, Answer::read);
  if (!agreed) return again(table);
  if (agreed->absent.empty()) {
    const auto opened = _open(table, marking, std::move(*agreed));
    if (opened.how == Opened::How::opened) return finish(table, Answer::read);
    if (opened.how == Opened::How::damaged) return finish(table, Answer::lost, opened.why);
  } else if (_store.marking(table) == marking) {
    return finish(table, Answer::lost);
  }
  // Dropped as it came, or forgotten since it was asked for: then what came says
  // nothing of what the cluster holds now, and it is asked again.
  if (!_store.is_unread(table)) return finish(table, Answer::read);
  if (!reading.askers.empty()) return want(table);
  _readings.erase(table);
  more();
}

void LedgerTables::drew(TableId table, const Store::Draw& draw, std::optional<Ledger::Drawn> drawn) {
  --_out;
  if (_stopped) return;
  _readings.at(table).out = false;
  // Dropped or forgotten meanwhile: the statement finds out which. What was drawn is
  // nobody's.
  if (!_store.wanted(table)) return finish(table, Answer::read);
  if (!drawn) return again(table);
  if (!drawn->first) return finish(table, Answer::lost);
  _store.drawn(table, draw, *drawn->first);
  finish(table, Answer::read);
}

void LedgerTables::again(TableId table) {
  auto& reading = _readings.at(table);
  if (reading.askers.empty()) {
    _readings.erase(table);
  } else {
    reading.pause = _schedule(_settings.pause, [this, table] {
      _readings.at(table).pause = nullptr;
      want(table);
    });
  }
  more();
}

void LedgerTables::finish(TableId table, Answer answer, const std::string& why) {
  auto reading = _readings.extract(table);
  for (auto& [_, asker] : reading.mapped().askers) {
    asker.deadline();
    tell(std::move(asker), answer, why);
  }
  more();
}

void LedgerTables::expire(TableId table, uint64_t asker) {
  const auto found = _readings.find(table);
  if (found == _readings.end()) return;
  auto& reading = found->second;
  auto expired = reading.askers.extract(asker);
  if (!expired) return;
  tell(std::move(expired.mapped()), Answer::unavailable, "no answer in time");
  // What a read still out brings is kept, though nobody waits for it.
  if (!reading.askers.empty() || reading.out) return;
  if (reading.pause) reading.pause();
  if (reading.queued) std::erase(_turn, table);
  _readings.erase(found);
}

void LedgerTables::stop() {
  _stopped = true;
  for (auto& [_, reading] : std::exchange(_readings, {})) {
    if (reading.pause) reading.pause();
    for (auto& [id, asker] : reading.askers) {
      asker.deadline();
      tell(std::move(asker), Answer::unavailable, "the node is stopping");
    }
  }
  _turn.clear();
}

void LedgerTables::tell(Asker asker, Answer answer, const std::string& why) {
  boost::asio::post(asker.executor, [done = std::move(asker.done), answer, why] { done(answer, why); });
}

}  // namespace kvasir::txn
