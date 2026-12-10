//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/casing.h"

#include <algorithm>
#include <array>
#include <span>

#include "kvasir/exec/casing_table.h"
#include "kvasir/exec/utf8.h"
#include "kvasir/exec/variables.h"

namespace kvasir::exec {

namespace {

// latin1's own: A to Z, and C0 to DE but D7, with the letter 20 above. Its
// other letters (the sharp s, y with a diaeresis, the carons and the OE
// ligature) are left as they are, though it holds both cases of some.
constexpr auto latin1 = [] {
  std::array<casing::CasePair, 112> pairs{};
  size_t n = 0;
  const auto add = [&](char32_t first, char32_t last, char32_t but, bool capitals) {
    for (char32_t c = first; c <= last; ++c)
      if (c != but) pairs[n++] = {c, capitals ? c : c - 0x20, capitals ? c + 0x20 : c};
  };
  add('A', 'Z', 0, true);
  add('a', 'z', 0, false);
  add(0xc0, 0xde, 0xd7, true);
  add(0xe0, 0xfe, 0xf7, false);
  return pairs;
}();

std::span<const casing::CasePair> table(Casing c) {
  if (c == Casing::latin1) return latin1;
  if (c == Casing::unicode9) return {casing::unicode9, casing::unicode9_size};
  if (c == Casing::unicode3) return {casing::unicode3, casing::unicode3_size};
  return {};
}

// As MySQL maps (observed): in place, in a buffer the argument's length.
// Each character is read from the buffer as it now stands, so one written
// longer over the next character's bytes leaves bytes that are not a
// character, and the result ends there; so does one that no longer fits.
template <typename Pick>
std::string mapped(std::string_view s, Casing casing, Pick pick) {
  const auto pairs = table(casing);
  if (pairs.empty()) return std::string(s);
  std::string buffer(s);
  size_t from = 0, to = 0;
  std::string written;
  while (from < buffer.size()) {
    const auto [c, length] = utf8::decode_held(buffer, from);
    if (length == 0) break;
    const auto it = std::lower_bound(pairs.begin(), pairs.end(), c, [](const casing::CasePair& p, char32_t code) { return p.code < code; });
    written.clear();
    utf8::encode(it != pairs.end() && it->code == c ? pick(*it) : c, written);
    if (to + written.size() > buffer.size()) break;
    buffer.replace(to, written.size(), written);
    from += length;
    to += written.size();
  }
  buffer.resize(to);
  return buffer;
}

}  // namespace

Casing casing_of(uint16_t collation) {
  const auto* info = find_collation(collation);
  if (!info || info->charset == "binary") return Casing::none;
  if (info->charset == "latin1") return Casing::latin1;
  // utf8mb4's 0900 collations use Unicode 9.0.0's; every other, 3.0.0's.
  if (info->name.find("_0900_") != std::string::npos) return Casing::unicode9;
  return Casing::unicode3;
}

std::string upper(std::string_view utf8, Casing casing) {
  return mapped(utf8, casing, [](const casing::CasePair& p) { return p.upper; });
}

std::string lower(std::string_view utf8, Casing casing) {
  return mapped(utf8, casing, [](const casing::CasePair& p) { return p.lower; });
}

}  // namespace kvasir::exec
