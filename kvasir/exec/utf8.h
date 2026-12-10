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

// Appends a code point, which is at most U+10FFFF and no surrogate.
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
