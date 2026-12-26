//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The commit protocol for one range (TODO/2026-11-20-commit-protocol.md, "What
// the simulator proves") under Dannan's simulator: three nodes run Dannan's
// real Agreement and Kvasir's commit change, and each test is one schedule,
// written down and run once, that forces the interleaving or the fault it is
// named for. Every message takes one millisecond and none is lost but those a
// schedule blocks. A transaction reads its rows with a strict read and writes
// them, as list appends, at the versions it read. Then, for each schedule:
// - its own result holds (who commits, who is refused, what stays unknown);
// - the history keeps serializability (Dannan's isolation checker);
// - every append answered as committed is in the final state, unless the
//   recorded faults excuse its loss at its level; none refused is in it;
// - a commit is applied at most once, and in all of its rows or none.
// Each rule is also taken out on purpose, and its schedule must then fail for
// that rule's reason, or the checks have never been shown to refuse anything.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dannan/test/fixtures/sim/agreement.h"
#include "dannan/test/fixtures/sim/durability.h"
#include "dannan/test/fixtures/sim/history.h"
#include "dannan/test/fixtures/sim/serializable.h"
#include "kvasir/txn/agreement_registers.h"
#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/range_committer.h"
#include "kvasir/txn/range_proposer.h"

namespace kvasir::txn {
namespace {

namespace sim = dannan::test::sim;
using namespace std::chrono_literals;

constexpr dannan::agree::Slot range_slot = 0;
const dannan::agree::Name range_name{'r'};
const std::vector<std::string> keys{"x", "y", "z"};

// A row's value: its list's elements, comma separated.
std::vector<uint64_t> list_of(const std::string& value) {
  std::vector<uint64_t> out;
  size_t start = 0;
  while (start < value.size()) {
    const auto comma = value.find(',', start);
    out.push_back(std::stoull(value.substr(start, comma - start)));
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return out;
}

std::string with(const std::string& value, uint64_t element) { return value.empty() ? std::to_string(element) : value + "," + std::to_string(element); }

// A row as it stands: the version a writer expects and its committed value
// (empty: absent).
struct Current {
  uint64_t version = 0;
  std::string value;
};

Current current(const RangeState& state, const std::string& key) {
  const auto row = state.rows.find(key);
  if (row == state.rows.end() || row->second.versions.empty() || !row->second.versions.front().value) return {};
  return {row->second.version(), *row->second.versions.front().value};
}

// The rule a schedule runs without.
enum class Broken : uint8_t {
  nothing,
  version_check,  // every write applied, whatever version its row is at now
  commit_ids,     // the commits applied are forgotten, so a retry is judged afresh
  sync,           // a store answers as synced and keeps nothing through a crash
  catching_up,    // a node that lost its memory votes before it has caught up
  sharing,        // a proposer's batch holds one commit
};

// The adapter a node's proposer commits through.
enum class Path : uint8_t { stepwise, stamped };

dannan::agree::StampedChange change_of(Batch batch, Broken broken) {
  if (broken != Broken::version_check && broken != Broken::commit_ids) return stamped_commit_change(std::move(batch));
  return [batch = std::move(batch), broken](std::span<const std::optional<dannan::agree::Bytes>> values, uint64_t stamp) {
    auto state = values.empty() || !values[0] ? RangeState{} : decode_range(*values[0]);
    auto judged = batch;
    judged.stamp = stamp;
    if (broken == Broken::commit_ids) state.applied.clear();
    if (broken == Broken::version_check)
      for (auto& operation : judged.operations)
        for (auto& write : std::get<Commit>(operation).writes) write.expected = current(state, write.key).version;
    const auto applied = apply_batch(state, judged);
    return dannan::agree::Changed{{encode_range(state)}, encode_applied(applied)};
  };
}

using Answer = RangeProposer::Answer;

sim::NetworkFaults faults_of(bool every_request_twice) {
  sim::NetworkFaults faults;
  faults.duplicate_one_in = every_request_twice ? 1 : 0;
  faults.max_delay_ms = 1;
  return faults;
}

// Everything in a schedule that did not hold, in order.
using Failures = std::vector<std::string>;

// One range on three nodes, driven a step at a time.
class Schedule {
 public:
  struct Transaction {
    size_t index = 0;
    Commit commit;
    std::vector<sim::Statement> statements;
    // What it appends: one element per row, each unique across the history.
    std::vector<uint64_t> elements;
    std::optional<Answer> answer;
    // The commit stamp it was told, when committed.
    uint64_t stamp = 0;
  };

  // `replicated` syncs each keep before answering; `decided` answers from memory.
  explicit Schedule(Broken broken, sim::AckLevel level = sim::AckLevel::replicated, bool every_request_twice = false, Path path = Path::stepwise)
      : _broken(broken), _path(path), _level(level), _world(1), _cluster(_world, 3, faults_of(every_request_twice), level == sim::AckLevel::replicated) {
    for (size_t i = 0; i < _cluster.size(); ++i) _cluster.store(i).lying_sync = broken == Broken::sync;
  }

  sim::Cluster& cluster() { return _cluster; }
  const Failures& failures() const { return _failures; }
  void expect(bool holds, const std::string& what) {
    if (!holds) _failures.push_back(what);
  }
  // Runs the world until `reached`: a schedule that never gets there has failed.
  template <class Reached>
  void until(Reached&& reached, const std::string& what) {
    expect(_world.run_until(reached, 100'000), "never reached: " + what);
  }

  // The range, read strictly from a node; nothing if the read is not answered.
  std::optional<RangeState> read(size_t at) {
    bool answered = false;
    std::optional<RangeState> state;
    _cluster.agreement(at).read(sim::Cluster::space, range_slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, {}, 1000ms,
                                _world.io.get_executor(), [&](dannan::agree::Outcome outcome) {
                                  answered = true;
                                  if (outcome.committed) state = outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]);
                                });
    until([&] { return answered; }, "a read's end");
    return state;
  }

  // A transaction that has read its rows on a node and holds its appends, not yet sent.
  Transaction& begin(size_t at, const std::vector<std::string>& rows) {
    auto& transaction = open(at, rows, true);
    const auto state = read(at);
    expect(state.has_value(), "a writer's read was not answered");
    if (!state) return transaction;
    size_t j = 0;
    for (auto& statement : transaction.statements) {
      if (statement.kind != sim::Statement::Kind::read) continue;
      const auto row = current(*state, statement.key);
      statement.list = list_of(row.value);
      transaction.commit.writes.push_back({statement.key, row.version, with(row.value, transaction.elements[j++])});
    }
    return transaction;
  }

  // A transaction that only reads: whether it was answered, and saw `element`.
  bool reads(size_t at, const std::vector<std::string>& rows, uint64_t element) {
    auto& transaction = open(at, rows, false);
    const auto state = read(at);
    if (!state) return false;
    bool seen = false;
    for (auto& statement : transaction.statements) {
      statement.list = list_of(current(*state, statement.key).value);
      seen = seen || std::find(statement.list.begin(), statement.list.end(), element) != statement.list.end();
    }
    _history.answer(transaction.index, sim::encode_reads(transaction.statements), _world.now_ms());
    return seen;
  }

  // Sends a transaction's commit from a node as one stamped change; sent again,
  // it is the same commit retried.
  void send(Transaction& transaction, size_t from) {
    transaction.answer.reset();
    Batch batch;
    batch.operations.push_back(transaction.commit);
    batch.now_unix_ms = _world.now_ms();
    _cluster.agreement(from).change_stamped(
        sim::Cluster::space, range_slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, change_of(std::move(batch), _broken),
        [this] { return stamp_now(); }, 2000ms, _world.io.get_executor(),
        [this, &transaction](dannan::agree::Outcome outcome) {
          if (!outcome.committed) return answered(transaction, Answer::unknown, 0);
          const auto applied = decode_applied(outcome.result).at(0);
          answered(transaction, applied.verdict == Verdict::committed ? Answer::committed : Answer::refused, applied.stamp);
        });
  }
  // Runs `task` once the world's clock has moved on by `ms`.
  void after(uint64_t ms, std::function<void()> task) { _world.after(ms, std::move(task)); }
  // The same through the node's proposer, in a batch, by the schedule's path.
  void submit(Transaction& transaction, size_t from) {
    proposer(from).submit(transaction.commit.writes,
                          [this, &transaction](Answer answer, uint64_t stamp, const std::string&) { answered(transaction, answer, stamp); });
  }
  Answer end_of(const Transaction& transaction) {
    until([&] { return transaction.answer.has_value(); }, "a commit's answer");
    return transaction.answer.value_or(Answer::unknown);
  }
  // A whole transaction from one node, with nothing beside it.
  Transaction& commits(size_t at, const std::vector<std::string>& rows) {
    auto& transaction = begin(at, rows);
    send(transaction, at);
    expect(end_of(transaction) == Answer::committed, "a commit with no rival was not committed");
    return transaction;
  }
  // As commits(), and held by all three: no node but `at` then has a round in hand.
  Transaction& commits_everywhere(size_t at, const std::vector<std::string>& rows) {
    auto& transaction = commits(at, rows);
    until([&] { return holds(0, transaction) && holds(1, transaction) && holds(2, transaction); }, "the first commit on every node");
    return transaction;
  }

  RangeCommitter& committer(size_t i) {
    if (!_committers[i]) {
      _registers[i] = std::make_unique<AgreementRegisters>(
          _cluster.agreement(i), _world.io.get_executor(), sim::Cluster::space,
          [this](dannan::agree::Slot) { return dannan::agree::ReplicaSet::of(_cluster.ids(), sim::Cluster::genesis_version); }, [this] { return stamp_now(); });
      const Range range{range_slot, range_name};
      if (_path == Path::stepwise) {
        StepwiseCommitter::Settings settings;
        settings.range = range;
        _committers[i] = std::make_unique<StepwiseCommitter>(*_registers[i], _world.io.get_executor(), settings);
      } else {
        StampedCommitter::Settings settings;
        settings.range = range;
        _committers[i] = std::make_unique<StampedCommitter>(*_registers[i], _world.io.get_executor(), settings, [this] { return _world.now_ms(); });
      }
    }
    return *_committers[i];
  }
  RangeProposer& proposer(size_t i) {
    if (!_proposers[i]) {
      RangeProposer::Settings settings;
      if (_broken == Broken::sharing) settings.most = 1;
      _proposers[i] = std::make_unique<RangeProposer>(
          committer(i), _world.io.get_executor(), settings,
          [this](std::chrono::milliseconds after, std::function<void()> task) { return _world.schedule_cancel(after, std::move(task)); });
    }
    return *_proposers[i];
  }

  // Whether the node's acceptor has accepted a value with the transaction's first append in it.
  bool holds(size_t i, const Transaction& transaction) {
    const auto state = _cluster.store(i).state(range_slot, range_name);
    if (!state || !state->value || transaction.commit.writes.empty()) return false;
    const auto list = list_of(current(decode_range(*state->value), transaction.commit.writes.at(0).key).value);
    return std::find(list.begin(), list.end(), transaction.elements.at(0)) != list.end();
  }
  // The ballot the node's acceptor has promised.
  dannan::agree::Ballot promised(size_t i) {
    const auto state = _cluster.store(i).state(range_slot, range_name);
    return state ? state->promised : dannan::agree::Ballot{};
  }

  // Killed together; each keeps what it synced.
  void kill(const std::vector<uint64_t>& nodes) {
    for (const auto i : nodes) _cluster.crash(i);
    _history.fault({_world.now_ms(), "kill", nodes, ""});
  }
  // Started again: at `decided` a node may have lost what it answered, so it does not vote yet.
  void restart(const std::vector<uint64_t>& nodes) {
    for (const auto i : nodes) _cluster.restart(i, false, _level == sim::AckLevel::replicated || _broken == Broken::catching_up);
    _history.fault({_world.now_ms(), "restart", nodes, ""});
  }
  // Whether the node caught up from a majority; it votes again from then on.
  bool catches_up(size_t i) {
    std::optional<bool> caught;
    _cluster.agreement(i).catch_up(sim::Cluster::space, range_slot, {range_name}, _cluster.ids(), sim::Cluster::genesis_version, 1000ms,
                                   _world.io.get_executor(), [&](dannan::agree::Outcome outcome) { caught = outcome.committed; });
    until([&] { return caught.has_value(); }, "a catch-up's end");
    if (caught.value_or(false)) _cluster.store(i).set_ready(true);
    return caught.value_or(false);
  }

  // The history alone: for a range that has stalled, whose final state cannot be read.
  void check_history() {
    const auto verdict = sim::check_isolation(_history, sim::Isolation::serializable);
    if (!verdict.ok) expect(false, verdict.anomalies.front().kind + ": " + verdict.anomalies.front().why);
  }
  // The final state against every answer, then the history.
  void check() {
    _cluster.unblock_all();
    const auto final = read(0);
    expect(final.has_value(), "the range did not settle");
    if (!final) return;
    std::map<uint64_t, size_t> present;
    for (const auto& entry : final->rows)
      for (const auto element : list_of(current(*final, entry.first).value)) ++present[element];
    for (const auto& transaction : _transactions) {
      const auto& operation = _history.operations().at(transaction.index);
      const auto name = "commit " + std::to_string(transaction.index);
      size_t seen = 0;
      for (const auto element : transaction.elements) {
        const auto times = present.contains(element) ? present.at(element) : 0;
        expect(times <= 1, name + " was applied twice");
        seen += times;
      }
      expect(seen == 0 || seen == transaction.elements.size(),
             name + " is in " + std::to_string(seen) + " of its " + std::to_string(transaction.elements.size()) + " rows");
      expect(operation.answer != sim::Answer::cancelled || !seen, "refused " + name + " was applied");
      // Its rows' version is what it was told: what its node expects next.
      if (transaction.answer == Answer::committed && seen)
        for (const auto& write : transaction.commit.writes) {
          const auto& versions = final->rows.at(write.key).versions;
          expect(std::any_of(versions.begin(), versions.end(), [&](const auto& v) { return v.stamp == transaction.stamp && v.value == write.value; }),
                 name + " was told a stamp its rows were not written at");
        }
      if (operation.answer == sim::Answer::ok && !transaction.elements.empty() && !seen)
        expect(sim::loss_excused(_history.faults(), _level, operation.invoked_ms, *operation.answered_ms, operation.node, _cluster.size()),
               name + " was committed and lost, no fault excusing it");
    }
    check_history();
  }

 private:
  // A transaction in the history: its reads, then, for a writer, an append to each row.
  Transaction& open(size_t at, const std::vector<std::string>& rows, bool writing) {
    const uint64_t n = _transactions.size();
    auto& transaction = _transactions.emplace_back();
    transaction.commit.id = _cluster.agreement(at).operation_id();
    transaction.commit.issued_unix_ms = _world.now_ms();
    for (const auto& row : rows) transaction.statements.push_back({sim::Statement::Kind::read, row, 0, {}});
    if (writing)
      for (size_t j = 0; j < rows.size(); ++j) {
        transaction.elements.push_back((n + 1) * 10 + j);
        transaction.statements.push_back({sim::Statement::Kind::append, rows[j], transaction.elements.back(), {}});
      }
    transaction.index = _history.invoke(n, rows, sim::encode_statements(transaction.statements), _world.now_ms(), at);
    return transaction;
  }
  // A hybrid stamp: the world's milliseconds, never zero.
  uint64_t stamp_now() { return 1'000'000 + _world.now_ms(); }
  // An unknown commit may or may not have taken effect: the history leaves it open.
  void answered(Transaction& transaction, Answer answer, uint64_t stamp) {
    transaction.answer = answer;
    transaction.stamp = stamp;
    if (answer == Answer::committed) _history.answer(transaction.index, sim::encode_reads(transaction.statements), _world.now_ms());
    if (answer == Answer::refused || answer == Answer::unavailable) _history.cancel(transaction.index, _world.now_ms());
  }

  const Broken _broken;
  const Path _path;
  const sim::AckLevel _level;
  Failures _failures;
  // A deque: a transaction stays where it is while later ones begin.
  std::deque<Transaction> _transactions;
  sim::History _history;
  sim::World _world;
  sim::Cluster _cluster;
  std::array<std::unique_ptr<AgreementRegisters>, 3> _registers;
  std::array<std::unique_ptr<RangeCommitter>, 3> _committers;
  std::array<std::unique_ptr<RangeProposer>, 3> _proposers;
};

// Every request is delivered twice, and the nodes are killed in turn between
// commits, then two of them together, which must hold everything by themselves.
Failures every_node_killed(Broken broken) {
  Schedule range(broken, sim::AckLevel::replicated, true);
  for (uint64_t i = 0; i < 3; ++i) {
    range.commits(i, {keys[i]});
    range.kill({i});
    range.restart({i});
  }
  auto& last = range.commits(2, keys);
  range.kill({0, 1});
  range.restart({0, 1});
  range.cluster().block(2, 0);
  range.expect(range.reads(0, keys, last.elements[0]), "the two nodes killed together do not hold the last commit");
  range.cluster().unblock_all();
  range.commits(2, keys);
  range.check();
  return range.failures();
}

// Two nodes commit at once from one version, sharing one of their rows.
Failures two_writers_from_one_version(Broken broken) {
  Schedule range(broken);
  range.commits_everywhere(1, keys);
  auto& one = range.begin(0, {"x", "y"});
  auto& other = range.begin(2, {"y", "z"});
  range.send(one, 0);
  range.send(other, 2);
  const auto first = range.end_of(one);
  const auto second = range.end_of(other);
  range.check();
  range.expect((first == Answer::committed && second == Answer::refused) || (first == Answer::refused && second == Answer::committed),
               "of two writers from one version, not exactly one committed");
  return range.failures();
}

// Node 0 has its promises when node 2 commits from the same version; its own
// accepts, sent late, must not bring the old version back. A strict read leaves
// its node a reserved ballot, with which a commit needs no promises: node 2
// reads last, so node 0's reservation is dead and its commit takes two rounds.
Failures a_proposer_overtaken(Broken broken) {
  Schedule range(broken);
  auto& cluster = range.cluster();
  range.commits_everywhere(1, keys);
  auto& overtaken = range.begin(0, {"x", "y"});
  auto& overtaking = range.begin(2, {"y", "z"});
  const auto promised_to = [&](size_t i, size_t proposer) { return range.promised(i).node == cluster.id(proposer); };
  range.until([&] { return promised_to(0, 2) && promised_to(1, 2) && promised_to(2, 2); }, "node 2's read on every node");
  range.send(overtaken, 0);
  range.until([&] { return promised_to(1, 0) && promised_to(2, 0); }, "node 0's promises");
  range.expect(!range.holds(0, overtaken) && !range.holds(1, overtaken) && !range.holds(2, overtaken), "node 0's commit took one round");
  cluster.block(0, 1);
  cluster.block(0, 2);
  range.until([&] { return range.holds(0, overtaken); }, "node 0's accept on itself");
  range.expect(!range.holds(1, overtaken) && !range.holds(2, overtaken), "node 0's accepts were not lost");
  cluster.block(2, 0);
  range.send(overtaking, 2);
  range.expect(range.end_of(overtaking) == Answer::committed, "the overtaking writer was not committed");
  range.expect(!overtaken.answer, "node 0 was answered while it was cut off");
  cluster.unblock_all();
  const auto late = range.end_of(overtaken);
  range.check();
  range.expect(late == Answer::refused, "the overtaken writer was not refused");
  return range.failures();
}

// The range takes a commit and its answers are lost: the client sends it again elsewhere.
Failures an_answer_lost(Broken broken) {
  Schedule range(broken);
  auto& cluster = range.cluster();
  range.commits_everywhere(1, keys);
  auto& commit = range.begin(0, {"x", "y"});
  range.send(commit, 0);
  range.until([&] { return range.holds(0, commit); }, "node 0's accept on itself");
  cluster.block(1, 0);
  cluster.block(2, 0);
  range.expect(range.end_of(commit) == Answer::unknown, "a commit whose answers were lost was answered");
  range.expect(range.holds(1, commit) && range.holds(2, commit), "the others did not take the commit");
  range.expect(range.reads(2, {"x", "y"}, commit.elements[0]), "a read did not see the commit a majority holds");
  cluster.unblock_all();
  range.send(commit, 1);
  const auto again = range.end_of(commit);
  range.check();
  range.expect(again == Answer::committed, "the retried commit was not answered as it was applied");
  return range.failures();
}

// A proposer is killed with its commit on itself and one other: a writer from
// the old version meets that commit, finishes it and is itself refused.
Failures a_proposer_killed(Broken broken) {
  Schedule range(broken);
  range.commits_everywhere(1, keys);
  auto& stale = range.begin(2, {"y", "z"});
  auto& commit = range.begin(0, {"x", "y"});
  range.cluster().block(0, 2);
  range.send(commit, 0);
  range.until([&] { return range.holds(0, commit); }, "node 0's accept on itself");
  range.kill({0});
  range.until([&] { return range.holds(1, commit); }, "node 0's accept on node 1");
  range.expect(!range.holds(2, commit), "node 0's accept reached node 2");
  range.send(stale, 2);
  const auto met = range.end_of(stale);
  range.expect(range.holds(2, commit), "the killed proposer's commit was not finished");
  range.restart({0});
  range.check();
  range.expect(met == Answer::refused, "a writer from before the killed proposer's commit was not refused");
  return range.failures();
}

// At `decided`, nothing synced: every node is killed in turn, and each catches
// up before it votes, so what a majority held is never lost.
Failures a_minority_killed_unsynced(Broken broken) {
  Schedule range(broken, sim::AckLevel::decided);
  auto& commit = range.commits_everywhere(1, {"x", "y"});
  for (uint64_t i = 0; i < 2; ++i) {
    range.kill({i});
    range.restart({i});
    if (broken != Broken::catching_up) range.expect(range.catches_up(i), "a node killed alone did not catch up");
  }
  // The two that were killed, by themselves.
  range.cluster().block(2, 0);
  range.expect(range.reads(0, {"x", "y"}, commit.elements[0]), "the commit was lost by killing one node at a time");
  range.cluster().unblock_all();
  range.commits(2, {"x", "y"});
  range.check();
  return range.failures();
}

// At `decided`, two nodes killed together unsynced: no majority remembers, so
// the range answers nothing more, rather than choose again.
Failures a_majority_killed_unsynced(Broken broken) {
  Schedule range(broken, sim::AckLevel::decided);
  range.commits_everywhere(1, {"x", "y"});
  auto& next = range.begin(2, {"x", "y"});
  range.kill({0, 1});
  range.restart({0, 1});
  if (broken != Broken::catching_up) range.expect(!range.catches_up(0) && !range.catches_up(1), "a node caught up from no majority");
  range.send(next, 2);
  range.expect(range.end_of(next) == Answer::unknown, "a range with no majority answered a commit");
  range.expect(!range.read(2).has_value(), "a range with no majority answered a read");
  range.check_history();
  return range.failures();
}

// Commits within one window share a batch, those that arrive while it is in
// flight share the next, and the proposers of two nodes compete for a row.
Failures proposers_on_every_node(Broken broken, Path path = Path::stepwise) {
  Schedule range(broken, sim::AckLevel::replicated, false, path);
  const auto all_committed = [&](const std::vector<Schedule::Transaction*>& sent) {
    for (const auto* each : sent) range.expect(range.end_of(*each) == Answer::committed, "a batched commit with no rival was not committed");
  };
  std::vector<Schedule::Transaction*> first;
  for (const auto& key : keys) first.push_back(&range.begin(0, {key}));
  for (auto* each : first) range.submit(*each, 0);
  all_committed(first);
  range.expect(range.proposer(0).batches() == 1, "three commits in one window were not one batch");

  std::vector<Schedule::Transaction*> second;
  for (const auto& key : keys) second.push_back(&range.begin(0, {key}));
  const auto before = range.proposer(0).batches();
  range.submit(*second[0], 0);
  range.until([&] { return range.proposer(0).batches() == before + 1; }, "the second batch's start");
  range.expect(!second[0]->answer, "the second batch was answered as it was sent");
  range.submit(*second[1], 0);
  range.submit(*second[2], 0);
  all_committed(second);
  range.expect(range.proposer(0).batches() == before + 2, "two commits that met a batch in flight were not one batch");

  auto& one = range.begin(1, {"x", "y"});
  auto& other = range.begin(2, {"y", "z"});
  range.submit(one, 1);
  range.submit(other, 2);
  const auto left = range.end_of(one);
  const auto right = range.end_of(other);
  range.check();
  range.expect((left == Answer::committed) != (right == Answer::committed) && left != Answer::unknown && right != Answer::unknown,
               "of two proposers' commits from one version, not exactly one committed");
  return range.failures();
}

// The stamped path's change is taken by all and its answers are lost past its
// deadline: the committer reads the range once it can, finds the commit's id
// there, and answers as it was applied.
TEST(TxnCommitSim, AStampedCommitWhoseAnswersWereLostIsSettledByAReadOfTheRange) {
  Schedule range(Broken::nothing, sim::AckLevel::replicated, false, Path::stamped);
  auto& cluster = range.cluster();
  range.commits_everywhere(1, keys);
  auto& commit = range.begin(0, {"x", "y"});
  range.submit(commit, 0);
  range.until([&] { return range.holds(0, commit); }, "node 0's accept on itself");
  cluster.block(1, 0);
  cluster.block(2, 0);
  range.after(2500, [&] { cluster.unblock_all(); });
  range.until([&] { return range.holds(1, commit) && range.holds(2, commit); }, "the commit on the others");
  range.expect(!commit.answer, "a commit whose answers were lost was answered at once");
  range.expect(range.end_of(commit) == Answer::committed, "the commit was not settled as committed");
  range.check();
  EXPECT_EQ(range.failures(), Failures{});
}

// More commits from one node than the range's applied window holds, well inside
// its horizon: each batch releases the ids answered before it, so none is refused.
TEST(TxnCommitSim, MoreStampedCommitsThanTheAppliedWindowHoldsAllCommit) {
  Schedule range(Broken::nothing, sim::AckLevel::replicated, false, Path::stamped);
  constexpr size_t each = 64;
  const size_t batches = dannan::agree::AppliedWindowBounds{}.count / each + 2;
  std::vector<RangeCommitter::Told> last(each);
  for (size_t batch = 0; batch < batches; ++batch) {
    std::vector<std::vector<RowWrite>> commits;
    for (size_t i = 0; i < each; ++i) commits.push_back({{"k" + std::to_string(i), last[i].stamp, "v"}});
    std::optional<std::vector<RangeCommitter::Told>> told;
    range.committer(0).commit(std::move(commits), [&](std::vector<RangeCommitter::Told> t) { told = std::move(t); });
    range.until([&] { return told.has_value(); }, "a batch's answers");
    ASSERT_TRUE(told && told->size() == each) << "batch " << batch;
    for (const auto& one : *told) ASSERT_EQ(one.answer, Answer::committed) << "batch " << batch;
    last = *told;
  }
  EXPECT_EQ(range.failures(), Failures{});
}

TEST(TxnCommitSim, OneRangeKeepsSerializabilityAndLosesNothingUnderFaults) { EXPECT_EQ(every_node_killed(Broken::nothing), Failures{}); }

TEST(TxnCommitSim, OfTwoWritersFromOneVersionOneCommitsAndTheOtherIsRefusedWhole) { EXPECT_EQ(two_writers_from_one_version(Broken::nothing), Failures{}); }

TEST(TxnCommitSim, AProposerOvertakenBetweenItsPromisesAndItsAcceptsIsRefused) { EXPECT_EQ(a_proposer_overtaken(Broken::nothing), Failures{}); }

TEST(TxnCommitSim, ACommitRetriedAfterItsAnswerWasLostIsAppliedOnce) { EXPECT_EQ(an_answer_lost(Broken::nothing), Failures{}); }

TEST(TxnCommitSim, AKilledProposersCommitIsFinishedByTheNextWriter) { EXPECT_EQ(a_proposer_killed(Broken::nothing), Failures{}); }

TEST(TxnCommitSim, AtDecidedAMinorityLosesNothingAndAMajorityStalls) {
  EXPECT_EQ(a_minority_killed_unsynced(Broken::nothing), Failures{});
  EXPECT_EQ(a_majority_killed_unsynced(Broken::nothing), Failures{});
}

TEST(TxnCommitSim, ProposersOnEveryNodeBatchAndStaySafe) { EXPECT_EQ(proposers_on_every_node(Broken::nothing), Failures{}); }

TEST(TxnCommitSim, StampedProposersOnEveryNodeBatchAndStaySafe) { EXPECT_EQ(proposers_on_every_node(Broken::nothing, Path::stamped), Failures{}); }

// Each schedule, its rule taken out, must fail as that rule's absence makes it:
// any other failure alone is a schedule that never reached its point.
void expect_caught(const Failures& failures, const std::string& why) {
  EXPECT_NE(std::find(failures.begin(), failures.end(), why), failures.end()) << "not among the failures: " << why << "\n" << testing::PrintToString(failures);
}

TEST(TxnCommitSim, AChangeWithoutTheVersionCheckIsCaught) {
  expect_caught(two_writers_from_one_version(Broken::version_check), "of two writers from one version, not exactly one committed");
  expect_caught(a_proposer_overtaken(Broken::version_check), "the overtaken writer was not refused");
  expect_caught(a_proposer_killed(Broken::version_check), "a writer from before the killed proposer's commit was not refused");
}

TEST(TxnCommitSim, AProposerThatSharesNoBatchIsCaught) {
  expect_caught(proposers_on_every_node(Broken::sharing), "three commits in one window were not one batch");
}

TEST(TxnCommitSim, ARangeThatForgetsItsCommitIdsIsCaught) {
  expect_caught(an_answer_lost(Broken::commit_ids), "the retried commit was not answered as it was applied");
}

TEST(TxnCommitSim, AStoreThatLosesWhatItAnsweredAsSyncedIsCaught) {
  expect_caught(every_node_killed(Broken::sync), "the two nodes killed together do not hold the last commit");
}

TEST(TxnCommitSim, ANodeThatVotesBeforeItHasCaughtUpIsCaught) {
  expect_caught(a_minority_killed_unsynced(Broken::catching_up), "the commit was lost by killing one node at a time");
  expect_caught(a_majority_killed_unsynced(Broken::catching_up), "a range with no majority answered a commit");
}

}  // namespace
}  // namespace kvasir::txn
