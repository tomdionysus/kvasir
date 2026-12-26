//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/ledger_commits.h"

#include <boost/asio/post.hpp>
#include <optional>
#include <utility>

namespace kvasir::txn {

struct LedgerCommits::Commit {
  std::unique_ptr<Transaction> transaction;
  // Let go once the client is told: its io context may go before this one's.
  boost::asio::any_io_executor client;
  // Empty once the client is told.
  Done done;
  Store::Prepared writes;
  // What settling it must read.
  Ledger::Keys keys;
  // Takes back its one wait: for the deadline until it is decided, then to read
  // again.
  dannan::contract::Cancel wait;
};

LedgerCommits::LedgerCommits(Store& store, Ledger& ledger, boost::asio::any_io_executor executor, Settings settings, dannan::contract::Schedule schedule)
    : _store(store), _ledger(ledger), _executor(std::move(executor)), _settings(settings), _schedule(std::move(schedule)) {}

void LedgerCommits::commit(std::unique_ptr<Transaction> transaction, boost::asio::any_io_executor executor, Done done) {
  auto commit = std::make_shared<Commit>();
  commit->transaction = std::move(transaction);
  commit->client = std::move(executor);
  commit->done = std::move(done);
  auto prepared = _store.prepare(*commit->transaction);
  if (!prepared) return tell(commit, Answer::table_gone);
  commit->writes = std::move(*prepared);
  boost::asio::post(_executor, [this, commit] { send(commit); });
}

void LedgerCommits::send(const std::shared_ptr<Commit>& commit) {
  if (_stopped) {
    _store.rollback(*commit->transaction);
    return tell(commit, Answer::refused);
  }
  for (const auto& row : commit->writes.rows) {
    commit->keys.rows.emplace(row.table, row.key);
    for (const auto& name : row.unique) commit->keys.names.emplace(row.table, name);
  }
  for (const auto& name : commit->writes.names) commit->keys.names.emplace(name.table, name.name);
  for (const auto& table : commit->writes.tables) commit->keys.tables.insert(table.table);
  _open.insert(commit);
  commit->wait = _schedule(_settings.deadline, [waiting = std::weak_ptr<Commit>(commit)] {
    if (const auto open = waiting.lock()) tell(open, Answer::unknown);
  });
  _ledger.commit(std::move(commit->writes),
                 [this, commit](Ledger::Answer answer, uint64_t stamp, std::string why) { decided(commit, answer, stamp, std::move(why)); });
}

void LedgerCommits::decided(const std::shared_ptr<Commit>& commit, Ledger::Answer answer, uint64_t stamp, std::string why) {
  unwait(*commit);
  switch (answer) {
    case Ledger::Answer::committed:
      _store.finish(*commit->transaction, stamp);
      _open.erase(commit);
      return tell(commit, Answer::committed);
    case Ledger::Answer::too_many_ranges:
      _store.rollback(*commit->transaction);
      _open.erase(commit);
      return tell(commit, Answer::too_many_ranges);
    case Ledger::Answer::unavailable:
      // Nobody else changed its rows, and no majority may be there to read them.
      _store.rollback(*commit->transaction);
      _open.erase(commit);
      return tell(commit, Answer::unavailable, std::move(why));
    case Ledger::Answer::refused:
      tell(commit, Answer::refused);
      return settle(commit);
    case Ledger::Answer::absent:
      // Nothing of a table that is not there is left to be read.
      _store.rollback(*commit->transaction);
      _open.erase(commit);
      return tell(commit, Answer::table_gone);
    case Ledger::Answer::unknown:
      tell(commit, Answer::unknown);
      return settle(commit);
  }
}

void LedgerCommits::settle(const std::shared_ptr<Commit>& commit) {
  if (_stopped) return;
  _ledger.read(commit->keys, [this, commit](std::optional<Ledger::Agreed> agreed) { read(commit, std::move(agreed)); });
}

void LedgerCommits::read(const std::shared_ptr<Commit>& commit, std::optional<Ledger::Agreed> agreed) {
  if (_stopped) return;
  if (!agreed) {
    commit->wait = _schedule(_settings.retry, [this, commit] { settle(commit); });
    return;
  }
  // Another node's commit may have given a row a name nobody here knew of: all
  // of it is read again with that name, so that the two agree.
  bool all = true;
  for (const auto& row : agreed->rows)
    for (const auto& name : row.unique)
      if (commit->keys.names.emplace(row.table, name).second) all = false;
  if (!all) return settle(commit);
  _store.settle(*commit->transaction, std::move(agreed->rows), std::move(agreed->names), agreed->counters, agreed->absent);
  _open.erase(commit);
}

void LedgerCommits::stop() {
  _stopped = true;
  for (const auto& commit : _open) {
    unwait(*commit);
    tell(commit, Answer::unknown);
  }
}

void LedgerCommits::unwait(Commit& commit) {
  if (const auto wait = std::exchange(commit.wait, {})) wait();
}

void LedgerCommits::tell(const std::shared_ptr<Commit>& commit, Answer answer, std::string why) {
  if (!commit->done) return;
  const auto client = std::exchange(commit->client, {});
  boost::asio::post(client, [done = std::exchange(commit->done, {}), answer, why = std::move(why)] { done(answer, why); });
}

}  // namespace kvasir::txn
