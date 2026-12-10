//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// How strings compare under a collation (ruling 32): the Unicode Collation
// Algorithm over Unicode's table for UCA 9.0.0, compiled at build time from
// kvasir/data/unicode/allkeys-9.0.0.txt, written here by hand. As MySQL 8.4's
// utf8mb4_0900_* collations do (observed on the reference server): every
// character weighs, spaces and punctuation included (no variable weighting);
// code points the table does not list take UCA's implicit weights (core Han,
// other Han, Tangut, unassigned); Hangul syllables are decomposed to their
// jamo; each code point weighs alone, in the order written, for none of the
// table's contractions applies (Thai and Lao prevowels included); the 0900
// collations are NO PAD, so trailing spaces count.
//
// utf8mb4_0900_ai_ci compares primary weights only; utf8mb4_0900_as_cs
// primaries, then secondaries, then tertiaries. utf8mb4_bin compares code
// points and utf8mb4_0900_bin and binary bytes. utf8mb3_general_ci and
// utf8mb4_general_ci weigh each character once, by a table derived from
// Unicode 3.0.0's character database (ruling 33). utf8mb4_unicode_ci compares
// the primary weights of UCA 4.0.0's table (allkeys-4.0.0.txt), with the
// MySQL 8.4 manual's implicit weights and FFFD for every character past the
// BMP; each code point weighs alone, for none of that table's contractions
// applies either (observed). utf8mb4_bin, the general_ci collations and
// utf8mb4_unicode_ci are PAD SPACE: the shorter string compares as if padded
// with spaces. Bytes that are not UTF-8 count as U+FFFD.
//
// latin1's and ascii's collations weigh each character once, in one byte, and
// are PAD SPACE (observed for every byte): latin1_bin and ascii_bin by its
// byte in the set, ascii_general_ci with the small letters as the capitals,
// latin1_swedish_ci with the accented letters in Swedish order too.
namespace kvasir::exec {

class Collation {
 public:
  virtual ~Collation() = default;
  // -1, 0 or 1.
  virtual int compare(std::string_view a, std::string_view b) const = 0;
  // What MySQL's WEIGHT_STRING() gives: the weights, two bytes each (one in
  // a one-byte set), high byte first, levels after the first each preceded by
  // 0000.
  virtual std::string sort_key(std::string_view s) const = 0;
  // Bytes for an index key: two strings' order, and are equal, exactly as
  // compare() has the strings, whatever is written after them.
  virtual std::string key_image(std::string_view s) const;
  // LIKE (observed): the pattern against the subject one character at a
  // time, each pair compared under this collation and never padded (under
  // utf8mb4_unicode_ci a character past the BMP matches only itself); '%'
  // matches any run of characters and '_' exactly one; `escape`, one
  // character or empty for none, makes the character after it literal (at
  // the pattern's end it is itself). Under the binary character set a
  // character is a byte.
  bool like(std::string_view subject, std::string_view pattern, std::string_view escape) const;
  // Whether LOCATE, whose window is bytes, overlooks a character cut off at
  // the window's end; if not, such a window matches nothing (observed).
  virtual bool overlooks_cut_character() const { return false; }

 protected:
  // What LIKE compares of one character: its sort key.
  virtual std::string like_key(std::string_view character) const { return sort_key(character); }
  // Whether a character is a byte rather than a UTF-8 code point.
  virtual bool characters_are_bytes() const { return false; }
};

// The collation with this id, or nothing for one Kvasir cannot yet compare
// under (those of character sets besides utf8mb4, utf8mb3, latin1, ascii and
// binary among them).
const Collation* collation_by_id(uint16_t id);

}  // namespace kvasir::exec
