//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/range_proposer.h"

#include <algorithm>
#include <boost/asio/post.hpp>
#include <set>
#include <string>
#include <utility>

namespace kvasir::txn {

RangeProposer::RangeProposer(RangeCommitter& committer, boost::asio::any_io_executor executor, Settings settings, dannan::contract::Schedule schedule)
    : _committer(committer), _executor(std::move(executor)), _settings(std::move(settings)), _schedule(std::move(schedule)) {}

void RangeProposer::submit(std::vector<RowWrite> writes, Done done) {
  if (_stopped) return boost::asio::post(_executor, [done = std::move(done)] { done(Answer::unknown, 0); });
  _pending.push_back({std::move(writes), std::move(done)});
  if (_pending.size() >= _settings.most && !_in_flight) return send();
  arm();
}

// The window: the batch goes when it closes, unless one is still in flight,
// whose end sends it.
void RangeProposer::arm() {
  if (_armed || _in_flight || _stopped) return;
  _armed = true;
  _window = _schedule(_settings.window, [this] {
    _armed = false;
    if (!_in_flight) send();
  });
}

void RangeProposer::stop() {
  _stopped = true;
  if (_window) _window();
  for (auto& pending : _pending) boost::asio::post(_executor, [done = std::move(pending.done)] { done(Answer::unknown, 0); });
  _pending.clear();
}

void RangeProposer::send() {
  if (_pending.empty() || _stopped) return;
  // In the order submitted, up to `most`, none sharing a row with one taken
  // before it: those wait for the next batch, keeping their order.
  std::vector<Pending> batch;
  std::vector<Pending> held;
  std::set<std::string> rows;
  for (auto& pending : _pending) {
    const bool shares = batch.size() >= _settings.most ||
                        std::any_of(pending.writes.begin(), pending.writes.end(), [&](const RowWrite& write) { return rows.contains(write.key); });
    if (shares) {
      held.push_back(std::move(pending));
      continue;
    }
    for (const auto& write : pending.writes) rows.insert(write.key);
    batch.push_back(std::move(pending));
  }
  _pending = std::move(held);
  std::vector<std::vector<RowWrite>> commits;
  commits.reserve(batch.size());
  for (const auto& pending : batch) commits.push_back(pending.writes);
  _in_flight = true;
  ++_batches;
  _committer.commit(std::move(commits), [this, batch = std::move(batch)](std::vector<RangeCommitter::Told> told) {
    _in_flight = false;
    for (size_t i = 0; i < batch.size(); ++i) {
      const auto one = i < told.size() ? told[i] : RangeCommitter::Told{};
      // Posted, never inline: a commit's caller may submit again from its answer.
      boost::asio::post(_executor, [done = batch[i].done, one] { done(one.answer, one.stamp); });
    }
    // What arrived while this batch was in flight, or was held from it, goes next (not after stop()).
    if (!_pending.empty()) arm();
  });
}

}  // namespace kvasir::txn
