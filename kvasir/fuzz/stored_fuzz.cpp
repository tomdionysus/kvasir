//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// What a node reads back from its store or another node: a range's agreed value,
// what became of a batch, a row, and a database's and a table's definition. Each
// decoder over arbitrary bytes returns a value or refuses with a DecodeError,
// never anything else, and a value it returned is encoded and comes back as it
// was. The first byte chooses the decoder. Registered with Dannan's fuzz harness.

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "dannan/fuzz/fuzz.h"
#include "dannan/net/codec.h"
#include "kvasir/catalog/catalog_codec.h"
#include "kvasir/txn/range_commit.h"
#include "kvasir/txn/row_codec.h"

namespace {

using dannan::net::Bytes;

template <typename In, typename Decode, typename Encode>
void both_ways(const In& bytes, Decode decode, Encode encode) {
  const auto value = [&]() -> std::optional<decltype(decode(bytes))> {
    try {
      return decode(bytes);
    } catch (const dannan::net::DecodeError&) {
      return std::nullopt;
    }
  }();
  if (!value) return;
  // Out of the try: what was decoded once may not be refused now.
  if (decode(encode(*value)) != *value) throw std::logic_error("a value that does not come back as it was");
}

void run(std::span<const uint8_t> data) {
  if (data.empty()) return;
  const auto bytes = data.subspan(1);
  const std::string text(bytes.begin(), bytes.end());
  switch (data[0] % 5) {
    case 0:
      return both_ways(bytes, kvasir::txn::decode_range, kvasir::txn::encode_range);
    case 1:
      return both_ways(bytes, kvasir::txn::decode_applied, kvasir::txn::encode_applied);
    case 2:
      return both_ways(text, kvasir::txn::decode_row, kvasir::txn::encode_row);
    case 3:
      return both_ways(text, kvasir::catalog::decode_database, kvasir::catalog::encode_database);
    default:
      return both_ways(text, kvasir::catalog::decode_table, kvasir::catalog::encode_table);
  }
}

template <typename In>
Bytes seed(uint8_t which, const In& bytes) {
  Bytes one{which};
  one.insert(one.end(), bytes.begin(), bytes.end());
  return one;
}

const dannan::fuzz::Registration registration("stored", run, [] {
  using namespace kvasir;
  txn::RangeState range;
  range.rows["ra"] = {{{700, "value"}, {600, std::nullopt}}, std::nullopt};
  range.rows["rb"] = {{}, txn::RangeState::Intent{{}, 3, "laid"}};
  range.counters["auto"] = 9;
  range.resolved.insert(dannan::agree::TxnId{});
  range.resolved_floor = 500;
  catalog::Table table;
  table.id = 7;
  table.name = "t";
  catalog::Column column;
  column.name = "a";
  column.default_value = "0";
  table.columns = {column, column};
  table.keys = {catalog::Key{catalog::Key::Kind::primary, "PRIMARY", {{1, 0, false}, {0, 7, true}}, "key"}};
  return std::vector<Bytes>{seed(0, txn::encode_range(range)), seed(1, txn::encode_applied({{txn::Verdict::committed, 700}, {txn::Verdict::refused, 0}})),
                            seed(2, txn::encode_row({txn::Row{"1", std::nullopt, "three"}, {"u1", "u2"}})),
                            seed(3, catalog::encode_database({"d", "latin1", "latin1_bin"})), seed(4, catalog::encode_table(table))};
});

}  // namespace
