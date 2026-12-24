//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/row_codec.h"

#include <cstdint>
#include <span>
#include <utility>

#include "dannan/net/codec.h"

namespace kvasir::txn {

namespace {

constexpr uint8_t row_format = 1;

// Bounded by the bytes left, so a damaged count allocates nothing it claims.
uint32_t read_count(dannan::net::Reader& r) {
  const auto count = r.u32();
  if (count > r.remaining()) throw dannan::net::DecodeError("a row claims more than its bytes hold");
  return count;
}

}  // namespace

std::string encode_row(const StoredRow& stored) {
  dannan::net::Writer w;
  w.u8(row_format);
  w.u32(static_cast<uint32_t>(stored.row.size()));
  for (const auto& column : stored.row) {
    w.u8(column ? 1 : 0);
    if (column) w.string(*column);
  }
  w.u32(static_cast<uint32_t>(stored.unique.size()));
  for (const auto& name : stored.unique) w.string(name);
  const auto bytes = w.take();
  return {bytes.begin(), bytes.end()};
}

StoredRow decode_row(const std::string& bytes) {
  dannan::net::Reader r(std::span(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
  if (const auto format = r.u8(); format != row_format) throw dannan::net::DecodeError("a row's format is 1, not " + std::to_string(format));
  StoredRow stored;
  const auto columns = read_count(r);
  for (uint32_t i = 0; i < columns; ++i) {
    const auto present = r.u8();
    if (present > 1) throw dannan::net::DecodeError("a column's presence is 0 or 1, not " + std::to_string(present));
    if (present) {
      stored.row.emplace_back(r.string(r.remaining()));
    } else {
      stored.row.emplace_back();
    }
  }
  const auto names = read_count(r);
  for (uint32_t i = 0; i < names; ++i) stored.unique.push_back(r.string(r.remaining()));
  r.finish();
  return stored;
}

}  // namespace kvasir::txn
