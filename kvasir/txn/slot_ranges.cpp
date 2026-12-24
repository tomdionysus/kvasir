//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/slot_ranges.h"

#include <boost/asio/post.hpp>
#include <set>
#include <utility>

#include "dannan/net/codec.h"
#include "kvasir/catalog/catalog_codec.h"
#include "kvasir/txn/range_commit.h"

namespace kvasir::txn {

SlotRanges::SlotRanges(dannan::agree::Agreement& agreement, boost::asio::any_io_executor executor, Settings settings, Home home, Locate locate,
                       Damaged damaged)
    : _agreement(agreement),
      _executor(std::move(executor)),
      _settings(std::move(settings)),
      _home(std::move(home)),
      _locate(std::move(locate)),
      _damaged(std::move(damaged)) {}

void SlotRanges::in(dannan::agree::Slot slot, Done done) {
  const auto set = _locate(_settings.catalog.slot);
  if (!set) return boost::asio::post(_executor, [done = std::move(done)] { done(std::nullopt); });
  _agreement.read(_settings.space, _settings.catalog.slot, {_settings.catalog.name}, set->nodes, set->version, {}, _settings.deadline, _executor,
                  [this, slot, done = std::move(done)](dannan::agree::Outcome outcome) {
                    std::optional<std::vector<dannan::agree::Name>> names;
                    if (outcome.committed) {
                      try {
                        names = found(slot, outcome.values.empty() || !outcome.values[0] ? RangeState{} : decode_range(*outcome.values[0]));
                      } catch (const dannan::net::DecodeError& e) {
                        _damaged(_settings.catalog, e.what());
                      }
                    }
                    done(std::move(names));
                  });
}

std::vector<dannan::agree::Name> SlotRanges::found(dannan::agree::Slot slot, const RangeState& catalog) const {
  std::set<dannan::agree::Name> names;
  if (_settings.catalog.slot == slot) names.insert(_settings.catalog.name);
  const auto add = [&](const std::optional<std::string>& definition) {
    if (!definition) return;
    auto range = _home(catalog::decode_table(*definition).id);
    if (range.slot == slot) names.insert(std::move(range.name));
  };
  for (const auto& [key, row] : catalog.rows) {
    if (!catalog::is_table_key(key)) continue;
    if (!row.versions.empty()) add(row.versions.front().value);
    // One not yet decided may be of the transaction that is being finished.
    if (row.intent) add(row.intent->value);
  }
  return {names.begin(), names.end()};
}

}  // namespace kvasir::txn
