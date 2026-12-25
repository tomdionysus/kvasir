//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/sessions.h"

#include <chrono>
#include <utility>

namespace kvasir::server {

using dannan::contract::Lock;

namespace {

constexpr std::string_view spaces = " \t\n\v\f\r";

std::string_view trimmed(std::string_view statement) {
  const auto first = statement.find_first_not_of(spaces);
  if (first == std::string_view::npos) return {};
  statement.remove_prefix(first);
  const auto last = statement.find_last_not_of(" \t\n\v\f\r;");
  return statement.substr(0, last == std::string_view::npos ? 0 : last + 1);
}

}  // namespace

Sessions::Entry::Entry(Sessions& sessions, uint32_t id, std::string host) : _sessions(sessions), _id(id), _began(sessions._time.now()) {
  _process.id = id;
  _process.user = "unauthenticated user";
  _process.host = std::move(host);
  _process.command = "Connect";
  _process.state = "Receiving from client";
}

Sessions::Entry::~Entry() { _sessions.leave(_id); }

void Sessions::Entry::signed_in(std::string user, std::optional<std::string> database) {
  const auto at = _sessions._time.now();
  const Lock lock(_mutex);
  _process.user = std::move(user);
  _process.database = std::move(database);
  _process.command = "Sleep";
  _process.state.clear();
  _began = at;
}

void Sessions::Entry::began(std::string_view command, std::optional<std::string_view> statement) {
  const auto at = _sessions._time.now();
  std::optional<std::string> info;
  if (statement) info.emplace(trimmed(*statement));
  const Lock lock(_mutex);
  _process.command = command;
  _process.state = "executing";
  _process.info = std::move(info);
  _began = at;
}

void Sessions::Entry::runs(std::string_view statement) {
  std::string info(trimmed(statement));
  const Lock lock(_mutex);
  _process.info = std::move(info);
}

void Sessions::Entry::now(std::string_view state) {
  const Lock lock(_mutex);
  _process.state = state;
}

void Sessions::Entry::ended(std::optional<std::string> database) {
  const Lock lock(_mutex);
  _process.database = std::move(database);
  _process.command = "Sleep";
  _process.state.clear();
  _process.info.reset();
}

exec::Process Sessions::Entry::shown() const {
  const Lock lock(_mutex);
  auto process = _process;
  process.seconds = std::chrono::duration_cast<std::chrono::seconds>(_sessions._time.now() - _began).count();
  return process;
}

Sessions::Sessions(const dannan::contract::TimeSource& time) : _time(time) {}

std::unique_ptr<Sessions::Entry> Sessions::enter(uint32_t id, std::string host) {
  std::unique_ptr<Entry> entry(new Entry(*this, id, std::move(host)));
  const Lock lock(_mutex);
  _entries[id] = entry.get();
  return entry;
}

void Sessions::leave(uint32_t id) {
  const Lock lock(_mutex);
  _entries.erase(id);
}

std::vector<exec::Process> Sessions::processes() const {
  const Lock lock(_mutex);
  std::vector<exec::Process> list;
  list.reserve(_entries.size());
  for (const auto& [id, entry] : _entries) list.push_back(entry->shown());
  return list;
}

}  // namespace kvasir::server
