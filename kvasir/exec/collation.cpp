//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/collation.h"

#include <algorithm>
#include <array>
#include <optional>
#include <tuple>
#include <vector>

#include "kvasir/exec/charset.h"
#include "kvasir/exec/ducet.h"
#include "kvasir/exec/general_ci_table.h"
#include "kvasir/exec/utf8.h"

namespace kvasir::exec {

namespace {

constexpr char32_t replacement = 0xFFFD;

// The code point at `i`, moving `i` past it; a byte that begins no UTF-8
// character is U+FFFD and one byte long.
char32_t decode(std::string_view s, size_t& i) {
  const auto [cp, length] = utf8::decode_held(s, i);
  i += length ? length : 1;
  return length ? cp : replacement;
}

// The string's code points, Hangul syllables decomposed to their jamo.
std::vector<char32_t> code_points(std::string_view s) {
  std::vector<char32_t> out;
  for (size_t i = 0; i < s.size();) {
    const char32_t cp = decode(s, i);
    if (cp >= 0xAC00 && cp <= 0xD7A3) {
      const char32_t index = cp - 0xAC00;
      out.push_back(0x1100 + index / 588);
      out.push_back(0x1161 + (index % 588) / 28);
      if (index % 28) out.push_back(0x11A7 + index % 28);
    } else {
      out.push_back(cp);
    }
  }
  return out;
}

const ducet::Entry* find(const ducet::Table& table, char32_t a, char32_t b, char32_t c) {
  const auto* begin = table.entries;
  const auto* end = table.entries + table.entry_count;
  const auto less = [](const ducet::Entry& e, const std::array<uint32_t, 3>& key) {
    return std::tie(e.first, e.second, e.third) < std::tie(key[0], key[1], key[2]);
  };
  const std::array<uint32_t, 3> key{a, b, c};
  const auto* it = std::lower_bound(begin, end, key, less);
  if (it != end && it->first == a && it->second == b && it->third == c) return it;
  return nullptr;
}

bool core_han(char32_t cp) {
  if (cp >= 0x4E00 && cp <= 0x9FD5) return true;
  switch (cp) {
    case 0xFA0E:
    case 0xFA0F:
    case 0xFA11:
    case 0xFA13:
    case 0xFA14:
    case 0xFA1F:
    case 0xFA21:
    case 0xFA23:
    case 0xFA24:
    case 0xFA27:
    case 0xFA28:
    case 0xFA29:
      return true;
    default:
      return false;
  }
}

bool other_han(char32_t cp) {
  return (cp >= 0x3400 && cp <= 0x4DB5) || (cp >= 0x20000 && cp <= 0x2A6D6) || (cp >= 0x2A700 && cp <= 0x2B734) || (cp >= 0x2B740 && cp <= 0x2B81D) ||
         (cp >= 0x2B820 && cp <= 0x2CEA1);
}

bool tangut(char32_t cp) { return (cp >= 0x17000 && cp <= 0x187EC) || (cp >= 0x18800 && cp <= 0x18AF2); }

// UTS #10, "Implicit Weights", for a code point the table does not list.
void implicit(char32_t cp, std::vector<ducet::Element>& out) {
  uint32_t first = 0;
  uint32_t second = 0;
  if (tangut(cp)) {
    first = 0xFB00;
    second = ((cp - 0x17000) & 0x7FFF) | 0x8000;
  } else {
    const uint32_t base = core_han(cp) ? 0xFB40 : other_han(cp) ? 0xFB80 : 0xFBC0;
    first = base + (cp >> 15);
    second = (cp & 0x7FFF) | 0x8000;
  }
  out.push_back({static_cast<uint16_t>(first), 0x0020, 0x0002});
  out.push_back({static_cast<uint16_t>(second), 0, 0});
}

void weigh(char32_t cp, std::vector<ducet::Element>& out) {
  if (const auto* entry = find(ducet::uca9, cp, 0, 0)) {
    const auto* first = ducet::uca9.elements + entry->offset;
    out.insert(out.end(), first, first + entry->count);
  } else {
    implicit(cp, out);
  }
}

// The collation elements, each code point weighed alone in the order
// written, as MySQL's 0900 collations weigh them (observed: none of the
// table's contractions applies, L·, И with a breve, Thai, Lao and Tai Viet
// prevowels, Tibetan and Tamil sequences included).
std::vector<ducet::Element> elements(std::string_view s) {
  std::vector<ducet::Element> out;
  for (const char32_t cp : code_points(s)) weigh(cp, out);
  return out;
}

void put(std::string& key, uint16_t weight) {
  key.push_back(static_cast<char>(weight >> 8));
  key.push_back(static_cast<char>(weight & 0xff));
}

int sign(int v) { return v < 0 ? -1 : v > 0 ? 1 : 0; }

int compare_keys(const std::string& a, const std::string& b) { return sign(a.compare(b)); }

class Uca : public Collation {
 public:
  explicit Uca(int levels) : _levels(levels) {}
  int compare(std::string_view a, std::string_view b) const override { return compare_keys(sort_key(a), sort_key(b)); }
  std::string sort_key(std::string_view s) const override {
    const auto all = elements(s);
    std::string key;
    for (int level = 0; level < _levels; ++level) {
      if (level > 0) put(key, 0);
      for (const auto& e : all) {
        const uint16_t w = level == 0 ? e.primary : level == 1 ? e.secondary : e.tertiary;
        if (w) put(key, w);
      }
    }
    return key;
  }
  bool overlooks_cut_character() const override { return true; }

 private:
  int _levels;
};

// Bytes, NO PAD: utf8mb4_0900_bin (UTF-8's byte order is its code points'
// order) and the binary character set.
class Bytes : public Collation {
 public:
  // For the binary character set a character is a byte.
  explicit Bytes(bool binary_charset) : _binary_charset(binary_charset) {}
  int compare(std::string_view a, std::string_view b) const override { return sign(a.compare(b)); }
  std::string sort_key(std::string_view s) const override { return std::string(s); }

 protected:
  bool characters_are_bytes() const override { return _binary_charset; }

 private:
  bool _binary_charset;
};

// One level of weights, PAD SPACE: the shorter string compares as if padded
// with spaces, so a character weighing less than a space sorts before the end
// of a string (observed).
class Padded : public Collation {
 public:
  int compare(std::string_view a, std::string_view b) const override {
    const auto wa = weights(a);
    const auto wb = weights(b);
    const uint32_t space = weights(" ").front();
    for (size_t i = 0; i < std::max(wa.size(), wb.size()); ++i) {
      const uint32_t x = i < wa.size() ? wa[i] : space;
      const uint32_t y = i < wb.size() ? wb[i] : space;
      if (x != y) return x < y ? -1 : 1;
    }
    return 0;
  }
  // Each weight in `width` bytes, high byte first, trailing spaces kept.
  std::string sort_key(std::string_view s) const override {
    std::string key;
    for (const uint32_t w : weights(s)) put_weight(key, w);
    return key;
  }
  // The weights without the trailing spaces, each space's followed by a byte
  // that says what comes after the run of spaces: 00 a lower weight, 02 a
  // higher, 01 nothing more, where one space's weight is written to end the
  // key. So a string sorts among longer ones as if padded.
  std::string key_image(std::string_view s) const override {
    const uint32_t space = weights(" ").front();
    auto all = weights(s);
    while (!all.empty() && all.back() == space) all.pop_back();
    std::string key;
    for (size_t i = 0; i < all.size(); ++i) {
      put_weight(key, all[i]);
      if (all[i] != space) continue;
      size_t next = i + 1;
      while (all[next] == space) ++next;
      key.push_back(all[next] < space ? '\0' : '\2');
    }
    put_weight(key, space);
    key.push_back('\1');
    return key;
  }

 protected:
  // Appends the character's weights: none for one that is ignored. A space
  // has exactly one.
  virtual void weigh(char32_t cp, std::vector<uint32_t>& out) const = 0;
  virtual int width() const = 0;

 private:
  void put_weight(std::string& key, uint32_t w) const {
    for (int byte = width() - 1; byte >= 0; --byte) key.push_back(static_cast<char>((w >> (8 * byte)) & 0xff));
  }
  std::vector<uint32_t> weights(std::string_view s) const {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) weigh(decode(s, i), out);
    return out;
  }
};

// utf8mb4_bin: the code point, in three bytes.
class CodePoints : public Padded {
 protected:
  void weigh(char32_t cp, std::vector<uint32_t>& out) const override { out.push_back(cp); }
  int width() const override { return 3; }
};

// utf8mb3_general_ci and utf8mb4_general_ci (ruling 33): past the BMP, a
// character weighs as U+FFFD (observed).
class General : public Padded {
 protected:
  void weigh(char32_t cp, std::vector<uint32_t>& out) const override { out.push_back(cp < 0x10000 ? general_ci::weights[cp] : 0xFFFD); }
  int width() const override { return 2; }
};

// utf8mb4_unicode_ci and utf8mb3_unicode_ci, which agree on every BMP
// character (observed): UCA 4.0.0's primary weights, as the MySQL manual's
// "Unicode Character Sets" gives them, its implicit weights for a BMP
// character the table does not list included (they are not UCA 9.0.0's: the
// Han ranges are older, and a Hangul syllable is not decomposed). Every
// character past the BMP weighs FFFD, listed or not.
class Unicode : public Padded {
 public:
  bool overlooks_cut_character() const override { return true; }

 protected:
  void weigh(char32_t cp, std::vector<uint32_t>& out) const override {
    if (cp > 0xFFFF) {
      out.push_back(0xFFFD);
      return;
    }
    // An expansion of more than eight weights (only U+FDFA's, of 18) counts
    // as not listed (observed).
    if (const auto* entry = find(ducet::uca4, cp, 0, 0); entry && entry->count <= 8) {
      for (uint16_t i = 0; i < entry->count; ++i)
        if (const uint16_t primary = ducet::uca4.elements[entry->offset + i].primary) out.push_back(primary);
      return;
    }
    const uint32_t base = cp >= 0x3400 && cp <= 0x4DB5 ? 0xFB80 : cp >= 0x4E00 && cp <= 0x9FA5 ? 0xFB40 : 0xFBC0;
    out.push_back(base + (cp >> 15));
    out.push_back((cp & 0x7FFF) | 0x8000);
  }
  int width() const override { return 2; }
  // LIKE tells characters past the BMP apart (observed). Their UTF-8 begins
  // F0 to F4, as no weight does.
  std::string like_key(std::string_view character) const override {
    size_t i = 0;
    return !character.empty() && decode(character, i) > 0xFFFF ? std::string(character) : sort_key(character);
  }
};

// latin1's and ascii's: a weight for each byte (observed for every byte). A
// character the set lacks weighs as the question mark it would become.
using ByteWeights = std::array<uint8_t, 256>;
using ByteOf = std::optional<uint8_t> (*)(char32_t);

// ascii's byte, a stand-in's being the one it holds.
std::optional<uint8_t> held_ascii_byte(char32_t cp) {
  if (utf8::is_stand_in(cp)) return static_cast<uint8_t>(cp - utf8::stand_in_base);
  return ascii_byte(cp);
}

class OneByte : public Padded {
 public:
  OneByte(const ByteWeights& weights, ByteOf byte_of) : _weights(weights), _byte_of(byte_of) {}

 protected:
  void weigh(char32_t cp, std::vector<uint32_t>& out) const override { out.push_back(_weights[_byte_of(cp).value_or('?')]); }
  int width() const override { return 1; }

 private:
  const ByteWeights& _weights;
  ByteOf _byte_of;
};

constexpr ByteWeights bytes_themselves = [] {
  ByteWeights w{};
  for (size_t b = 0; b < w.size(); ++b) w[b] = static_cast<uint8_t>(b);
  return w;
}();

constexpr ByteWeights ascii_folded = [] {
  ByteWeights w = bytes_themselves;
  for (size_t b = 'a'; b <= 'z'; ++b) w[b] = static_cast<uint8_t>(b - 0x20);
  return w;
}();

// Swedish order: the accented letters as their base letters, A with a ring,
// with a diaeresis and O with a diaeresis after Z, U with a diaeresis as Y.
// D7 and F7, the multiplication and division signs, weigh themselves.
constexpr ByteWeights latin1_swedish = [] {
  constexpr std::string_view capitals = "AAAA\\[\\CEEEEIIIIDNOOOO]\xd7\xd8UUUYY\xde";
  ByteWeights w = ascii_folded;
  for (size_t i = 0; i < capitals.size(); ++i) {
    w[0xc0 + i] = static_cast<uint8_t>(capitals[i]);
    if (0xe0 + i != 0xf7) w[0xe0 + i] = static_cast<uint8_t>(capitals[i]);
  }
  return w;
}();

}  // namespace

// The sort key, ended so that a shorter one sorts first: each 00 becomes
// 00 01, and 00 00 ends it.
std::string Collation::key_image(std::string_view s) const {
  std::string key;
  for (const char ch : sort_key(s)) {
    key.push_back(ch);
    if (ch == '\0') key.push_back('\1');
  }
  key.append(2, '\0');
  return key;
}

const Collation* collation_by_id(uint16_t id) {
  static const Uca accent_and_case_insensitive(1);
  static const Uca accent_and_case_sensitive(3);
  static const CodePoints by_code_point;
  static const Bytes by_byte(false);
  static const Bytes binary_charset(true);
  static const General general_weights;
  static const Unicode unicode_weights;
  static const OneByte swedish(latin1_swedish, latin1_byte);
  static const OneByte latin1_bytes(bytes_themselves, latin1_byte);
  static const OneByte ascii_letters(ascii_folded, held_ascii_byte);
  static const OneByte ascii_bytes(bytes_themselves, held_ascii_byte);
  switch (id) {
    case 255:  // utf8mb4_0900_ai_ci
      return &accent_and_case_insensitive;
    case 278:  // utf8mb4_0900_as_cs
      return &accent_and_case_sensitive;
    case 46:  // utf8mb4_bin
    case 83:  // utf8mb3_bin: the same order over fewer characters
      return &by_code_point;
    case 309:  // utf8mb4_0900_bin
      return &by_byte;
    case 63:  // binary
      return &binary_charset;
    case 45:  // utf8mb4_general_ci
    case 33:  // utf8mb3_general_ci
      return &general_weights;
    case 224:  // utf8mb4_unicode_ci
    case 192:  // utf8mb3_unicode_ci
      return &unicode_weights;
    case 8:  // latin1_swedish_ci
      return &swedish;
    case 47:  // latin1_bin
      return &latin1_bytes;
    case 11:  // ascii_general_ci
      return &ascii_letters;
    case 65:  // ascii_bin
      return &ascii_bytes;
    default:
      return nullptr;
  }
}

}  // namespace kvasir::exec
