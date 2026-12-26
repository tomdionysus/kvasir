//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <compare>
#include <cstdint>
#include <functional>
#include <string>

namespace kvasir::txn {

// What a table is known by for as long as it lives: 128 bits drawn at random
// when it is made, so that two made apart are never taken for one. A small
// number is one too, for the tables with an identity of their own (the
// catalog's is 0).
struct TableId {
  uint64_t high = 0;
  uint64_t low = 0;

  constexpr TableId() = default;
  constexpr TableId(uint64_t number) : low(number) {}
  constexpr TableId(uint64_t high_bits, uint64_t low_bits) : high(high_bits), low(low_bits) {}

  // 32 lower-case hexadecimal digits: two identities differ as their texts do.
  std::string text() const {
    std::string out;
    out.reserve(32);
    for (const uint64_t half : {high, low})
      for (int shift = 60; shift >= 0; shift -= 4) out.push_back("0123456789abcdef"[(half >> shift) & 15]);
    return out;
  }

  friend constexpr bool operator==(const TableId&, const TableId&) = default;
  friend constexpr auto operator<=>(const TableId&, const TableId&) = default;
};

// Gives an identity nothing has had, each time it is called, from any thread.
using NewId = std::function<TableId()>;

}  // namespace kvasir::txn
