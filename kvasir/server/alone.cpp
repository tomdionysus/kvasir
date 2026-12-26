//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/alone.h"

#include <boost/asio/post.hpp>
#include <chrono>
#include <functional>
#include <utility>
#include <vector>

namespace kvasir::server {

namespace {

using dannan::agree::Agreement;

inline constexpr const char* space = "kvasir";
inline constexpr uint64_t first_version = 0;

}  // namespace

Alone::Alone(Parts parts)
    : _parts(std::move(parts)),
      _replicas(dannan::agree::ReplicaSet::of({_parts.self}, first_version)),
      _agreement(
          _parts.executor, _parts.self, _parts.epoch, Agreement::Table{dannan::agree::default_slots, _replicas},
          // There is no other node to call.
          [executor = _parts.executor](const dannan::identity::NodeId&, dannan::net::MessageType, dannan::net::Bytes, std::chrono::milliseconds,
                                       std::chrono::milliseconds, dannan::net::Progress,
                                       std::function<void(std::optional<dannan::net::Bytes>, dannan::agree::Unanswered)> done) {
            boost::asio::post(executor, [done = std::move(done)] { done(std::nullopt, {}); });
          },
          [self = _parts.self](const dannan::identity::NodeId& node, const std::string&) { return node == self; }, &_parts.time, _parts.schedule,
          [this](const std::string& key, std::optional<dannan::net::Bytes> value) {
            if (value)
              _adverts[key] = std::move(*value);
            else
              _adverts.erase(key);
          },
          [this](const std::string& key) {
            std::vector<std::pair<dannan::identity::NodeId, dannan::net::Bytes>> told;
            if (const auto found = _adverts.find(key); found != _adverts.end()) told.emplace_back(_parts.self, found->second);
            return told;
          }),
      _registers(_agreement, _parts.executor, space, [this](dannan::agree::Slot) { return _replicas; }, [this] { return _parts.clock.unix_ms(); }) {
  _agreement.serve(space, space, _parts.acceptors);
}

std::optional<std::string> Alone::refused() const {
  if (_parts.acceptors->ready()) return std::nullopt;
  return "the storage may not vote: it was lost, or was never made";
}

dannan::contract::Cancel Alone::subscribe(Told) {
  return [] {};
}

void Alone::hold_seats(boost::asio::any_io_executor executor, Held held) {
  boost::asio::post(executor, [held = std::move(held)] { held(std::nullopt); });
}

}  // namespace kvasir::server
