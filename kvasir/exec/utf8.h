//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "dannan/encoding/base.h"

// UTF-8 to code points and back, one character at a time.
namespace kvasir::exec::utf8 {

// The character at `at`, which is within `s`: its code point and length, or
// a length of 0 for bytes that are not one.
inline std::pair<char32_t, size_t> decode(std::string_view s, size_t at) {
  const size_t length = dannan::encoding::utf8_length(s, at);
  if (length == 0) return {0, 0};
  const auto lead = static_cast<uint8_t>(s[at]);
  char32_t c = length == 1 ? lead : lead & (0xffu >> (length + 1));
  for (size_t i = 1; i < length; ++i) c = (c << 6) | (static_cast<uint8_t>(s[at + i]) & 0x3fu);
  return {c, length};
}

// A byte past 7F that an ascii client sent has no character. It is held as
// the code point DC00 more than it, which no UTF-8 text has.
inline constexpr char32_t stand_in_base = 0xdc00;
inline bool is_stand_in(char32_t c) { return c >= stand_in_base + 0x80 && c <= stand_in_base + 0xff; }

// As decode(), a stand-in being a character too.
inline std::pair<char32_t, size_t> decode_held(std::string_view s, size_t at) {
  const auto found = decode(s, at);
  if (found.second != 0 || s.size() - at < 3 || s[at] != '\xed') return found;
  const auto second = static_cast<uint8_t>(s[at + 1]);
  const auto third = static_cast<uint8_t>(s[at + 2]);
  if ((second != 0xb2 && second != 0xb3) || (third & 0xc0) != 0x80) return found;
  return {0xd000u | ((second & 0x3fu) << 6) | (third & 0x3fu), 3};
}

// Appends a code point, which is at most U+10FFFF and no surrogate but a
// stand-in.
inline void encode(char32_t c, std::string& out) {
  if (c < 0x80) {
    out.push_back(static_cast<char>(c));
    return;
  }
  const int following = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
  const uint32_t mark = following == 1 ? 0xc0 : following == 2 ? 0xe0 : 0xf0;
  out.push_back(static_cast<char>(mark | (c >> (6 * following))));
  for (int i = following - 1; i >= 0; --i) out.push_back(static_cast<char>(0x80 | ((c >> (6 * i)) & 0x3f)));
}

}  // namespace kvasir::exec::utf8
