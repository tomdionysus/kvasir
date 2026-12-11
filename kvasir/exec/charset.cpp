//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/charset.h"

#include <algorithm>
#include <array>

#include "kvasir/exec/utf8.h"

namespace kvasir::exec {

namespace {

// latin1's bytes 80 to 9F; every other byte is the code point of its number.
constexpr std::array<char32_t, 32> latin1_high = {0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160,
                                                  0x2039, 0x0152, 0x008d, 0x017d, 0x008f, 0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022,
                                                  0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178};

// The character in the set's bytes, or false where the set lacks it.
bool append(std::string_view charset, char32_t c, std::string& out) {
  if (charset == "latin1" || charset == "ascii") {
    const auto byte = charset == "latin1" ? latin1_byte(c) : ascii_byte(c);
    if (byte) out.push_back(static_cast<char>(*byte));
    return byte.has_value();
  }
  if (utf8::is_stand_in(c) || (charset == "utf8mb3" && c > 0xffff)) return false;
  utf8::encode(c, out);
  return true;
}

}  // namespace

std::optional<uint8_t> latin1_byte(char32_t c) {
  if (c < 0x80 || (c >= 0xa0 && c <= 0xff)) return static_cast<uint8_t>(c);
  const auto* it = std::find(latin1_high.begin(), latin1_high.end(), c);
  if (it == latin1_high.end()) return std::nullopt;
  return static_cast<uint8_t>(0x80 + (it - latin1_high.begin()));
}

std::optional<uint8_t> ascii_byte(char32_t c) {
  if (c >= 0x80) return std::nullopt;
  return static_cast<uint8_t>(c);
}

std::string to_charset(std::string_view charset, std::string_view utf8) {
  if (charset == "binary") return std::string(utf8);
  std::string out;
  out.reserve(utf8.size());
  for (size_t i = 0; i < utf8.size();) {
    const auto [c, length] = utf8::decode_held(utf8, i);
    if (length == 0) {
      // utf8mb4 is what is held, so its bytes stay as they are.
      out.push_back(charset == "utf8mb4" ? utf8[i] : '?');
      ++i;
      continue;
    }
    if (charset == "ascii" && utf8::is_stand_in(c)) {
      out.push_back(static_cast<char>(c - utf8::stand_in_base));
    } else if (!append(charset, c, out)) {
      out.push_back('?');
    }
    i += length;
  }
  return out;
}

std::string from_charset(std::string_view charset, std::string_view bytes) {
  if (charset != "latin1" && charset != "ascii") return std::string(bytes);
  std::string out;
  out.reserve(bytes.size());
  for (const char ch : bytes) {
    const auto byte = static_cast<uint8_t>(ch);
    if (byte >= 0x80 && charset == "ascii") {
      utf8::encode(utf8::stand_in_base + byte, out);
    } else {
      utf8::encode(byte >= 0x80 && byte < 0xa0 ? latin1_high[byte - 0x80u] : byte, out);
    }
  }
  return out;
}

std::string own_bytes(std::string_view charset, std::string_view held) {
  return charset == "latin1" || charset == "ascii" ? to_charset(charset, held) : std::string(held);
}

std::string converted(std::string_view from, std::string_view to, std::string_view held, bool* lost) {
  if (from == to) return std::string(held);
  if (to == "binary") return own_bytes(from, held);
  std::string out;
  out.reserve(held.size());
  std::string scratch;
  for (size_t i = 0; i < held.size();) {
    const auto [c, length] = utf8::decode_held(held, i);
    scratch.clear();
    const bool foreign = from == "utf8mb3" && length == 4;
    if (length != 0 && !foreign && append(to, c, scratch)) {
      out.append(held.substr(i, length));
    } else {
      // Each byte that is no character of `from` is a question mark of its own.
      out.append(foreign ? 4 : 1, '?');
      if (lost) *lost = true;
    }
    i += std::max<size_t>(length, 1);
  }
  return out;
}

std::string sent_bytes(std::string_view from, std::string_view to, std::string_view held) {
  return from == to ? own_bytes(from, held) : own_bytes(to, converted(from, to, held));
}

size_t invalid_at(std::string_view charset, std::string_view bytes) {
  size_t i = 0;
  if (charset == "binary" || charset == "latin1") return bytes.size();
  if (charset == "ascii") {
    while (i < bytes.size() && static_cast<uint8_t>(bytes[i]) < 0x80) ++i;
    return i;
  }
  return charset_end(charset, bytes);
}

size_t charset_end(std::string_view charset, std::string_view utf8) {
  if (charset == "binary") return utf8.size();
  std::string scratch;
  size_t i = 0;
  while (i < utf8.size()) {
    const auto [c, length] = utf8::decode(utf8, i);
    scratch.clear();
    if (length == 0 || !append(charset, c, scratch)) break;
    i += length;
  }
  return i;
}

bool charset_holds(std::string_view charset, std::string_view utf8) { return charset_end(charset, utf8) == utf8.size(); }

std::string shown_bytes(std::string_view bytes, size_t most) {
  std::string out;
  for (const char ch : bytes.substr(0, most)) {
    if (ch >= 0x20 && ch < 0x7f) {
      out.push_back(ch);
    } else {
      out += "\\x" + invalid_bytes(std::string_view(&ch, 1));
    }
  }
  return bytes.size() > most ? out + "..." : out;
}

std::string invalid_bytes(std::string_view bytes) {
  constexpr std::string_view hex = "0123456789ABCDEF";
  std::string out;
  for (const char ch : bytes.substr(0, 3)) {
    const auto byte = static_cast<uint8_t>(ch);
    out.push_back(hex[byte >> 4]);
    out.push_back(hex[byte & 0xf]);
  }
  return out;
}

}  // namespace kvasir::exec
