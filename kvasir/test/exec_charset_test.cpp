//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The one-byte character sets, as MySQL 8.4.13 converts, weighs and maps
// every byte of them (observed on the reference server, 2026-12-10).

#include <gtest/gtest.h>

#include <string>

#include "kvasir/exec/casing.h"
#include "kvasir/exec/charset.h"
#include "kvasir/exec/collation.h"

namespace kvasir::exec {
namespace {

constexpr uint16_t latin1_swedish_ci = 8, latin1_bin = 47, ascii_general_ci = 11, ascii_bin = 65;

std::string byte(int b) { return std::string(1, static_cast<char>(b)); }

TEST(ExecCharset, Latin1IsWindows1252) {
  EXPECT_EQ(to_charset("latin1", "é"), "\xe9");
  EXPECT_EQ(to_charset("latin1", "€"), "\x80");
  EXPECT_EQ(to_charset("latin1", "Ÿ"), "\x9f");
  EXPECT_EQ(from_charset("latin1", "\x80\x8a\x99\xff"), "€Š™ÿ");
  // The five bytes Windows-1252 leaves out are the control characters of the
  // same number.
  EXPECT_EQ(from_charset("latin1", "\x81\x8d\x8f\x90\x9d"), "\u0081\u008d\u008f\u0090\u009d");
}

TEST(ExecCharset, EveryLatin1ByteIsACharacterOfItsOwn) {
  for (int b = 0; b < 256; ++b) {
    SCOPED_TRACE(b);
    const auto utf8 = from_charset("latin1", byte(b));
    EXPECT_TRUE(charset_holds("latin1", utf8));
    EXPECT_EQ(to_charset("latin1", utf8), byte(b));
  }
}

TEST(ExecCharset, WhatASetHolds) {
  EXPECT_TRUE(charset_holds("latin1", "café €"));
  EXPECT_FALSE(charset_holds("latin1", "中"));
  EXPECT_FALSE(charset_holds("latin1", "Ā"));
  // The control character whose byte is the euro sign's.
  EXPECT_FALSE(charset_holds("latin1", "\u0080"));
  EXPECT_TRUE(charset_holds("ascii", "abc\x7f"));
  EXPECT_FALSE(charset_holds("ascii", "é"));
  EXPECT_TRUE(charset_holds("utf8mb3", "中"));
  EXPECT_FALSE(charset_holds("utf8mb3", "\U0001f600"));
  EXPECT_TRUE(charset_holds("utf8mb4", "\U0001f600"));
  // Bytes that are not UTF-8 are no set's characters, but for binary's.
  EXPECT_FALSE(charset_holds("latin1", "\xe9"));
  EXPECT_FALSE(charset_holds("utf8mb4", "\xe9"));
  EXPECT_TRUE(charset_holds("binary", "\xe9"));
}

TEST(ExecCharset, WhatASetLacksIsAQuestionMark) {
  EXPECT_EQ(to_charset("latin1", "a中b\U0001f600"), "a?b?");
  EXPECT_EQ(to_charset("ascii", "é"), "?");
  EXPECT_EQ(to_charset("utf8mb3", "中\U0001f600"), "中?");
  // These hold the bytes as they are.
  EXPECT_EQ(to_charset("utf8mb4", "\U0001f600"), "\U0001f600");
  EXPECT_EQ(to_charset("binary", "\xe9"), "\xe9");
}

// Between two sets a value is converted character by character, a question
// mark for each the other lacks; utf8mb3 has one for each byte of a character
// past the BMP (observed: 613F3F3F3F62).
TEST(ExecCharset, ConvertsBetweenSets) {
  bool lost = false;
  EXPECT_EQ(converted("utf8mb4", "latin1", "é€", &lost), "é€");
  EXPECT_FALSE(lost);
  EXPECT_EQ(converted("utf8mb4", "latin1", "a中", &lost), "a?");
  EXPECT_TRUE(lost);
  EXPECT_EQ(converted("utf8mb4", "utf8mb3", "a\U0001f600"), "a?");
  EXPECT_EQ(converted("utf8mb3", "utf8mb4", "a\U0001f600"), "a????");
  EXPECT_EQ(converted("utf8mb3", "utf8mb3", "a\U0001f600"), "a\U0001f600");
  EXPECT_EQ(converted("latin1", "binary", "é"), "\xe9");
  EXPECT_EQ(own_bytes("latin1", "é"), "\xe9");
  EXPECT_EQ(own_bytes("utf8mb3", "\U0001f600"), "\U0001f600");
  EXPECT_EQ(sent_bytes("latin1", "latin1", "é"), "\xe9");
  EXPECT_EQ(sent_bytes("latin1", "utf8mb4", "é"), "é");
  EXPECT_EQ(sent_bytes("ascii", "utf8mb4", from_charset("ascii", "\xc3\xa9")), "??");
}

TEST(ExecCharset, BytesAsTheWarningsShowThem) {
  EXPECT_EQ(invalid_at("ascii", "ab\xe9"), 2u);
  EXPECT_EQ(invalid_at("utf8mb3", "a\U0001f600"), 1u);
  EXPECT_EQ(invalid_at("latin1", "\xe9"), 1u);
  EXPECT_EQ(shown_bytes("\xe4\xb8\xad"
                        "a"),
            "\\xE4\\xB8\\xADa");
  EXPECT_EQ(shown_bytes("abcdef"), "abcdef");
  EXPECT_EQ(shown_bytes("abcdefg"), "abcdef...");
  EXPECT_EQ(invalid_bytes("\xf0\x9f\x98\x80"), "F09F98");
  EXPECT_EQ(invalid_bytes("\xe9"), "E9");
}

// MySQL gives an ascii client's bytes past 7F back as sent, a question mark
// to any other set, and stores them in no column (observed, 2026-12-10). No
// character is theirs, so a stand-in holds each.
TEST(ExecCharset, AsciiKeepsTheBytesItHasNoCharacterFor) {
  for (int b = 0x80; b < 256; ++b) {
    SCOPED_TRACE(b);
    const auto held = from_charset("ascii", byte(b));
    EXPECT_EQ(to_charset("ascii", held), byte(b));
    for (const char* other : {"latin1", "utf8mb3", "utf8mb4"}) {
      SCOPED_TRACE(other);
      EXPECT_EQ(to_charset(other, held), "?");
      EXPECT_FALSE(charset_holds(other, held));
    }
    EXPECT_FALSE(charset_holds("ascii", held));
  }
  const auto held = from_charset("ascii",
                                 "a\xc3\xa9"
                                 "b");
  EXPECT_EQ(to_charset("ascii", held),
            "a\xc3\xa9"
            "b");
  EXPECT_EQ(to_charset("utf8mb4", held), "a??b");
  EXPECT_EQ(charset_end("ascii", held), 1u);
}

// Only ascii's bytes make a stand-in: text and bytes in any other set that
// look like one stay as they are, which no column takes.
TEST(ExecCharset, NothingElseMakesAStandIn) {
  EXPECT_EQ(from_charset("utf8mb4", "\xed\xb2\x80"), "\xed\xb2\x80");
  EXPECT_EQ(from_charset("binary", "\xed\xb2\x80"), "\xed\xb2\x80");
  EXPECT_FALSE(charset_holds("utf8mb4", "\xed\xb2\x80"));
  // The surrogates beside the stand-ins are no characters either.
  EXPECT_EQ(to_charset("ascii", "\xed\xb1\xbf"), "???");
  EXPECT_EQ(to_charset("ascii", "\xed\xb2"), "??");
}

// A stand-in is one character of its own: CHAR_LENGTH('é') is 2 from an
// ascii client, INSTR('aéb', 'b') 4 and REVERSE by the byte (observed).
TEST(ExecCharset, AStandInIsOneCharacter) {
  const auto held = from_charset("ascii", "a\xc3\xa9");
  const auto* ci = collation_by_id(ascii_general_ci);
  ASSERT_TRUE(ci);
  EXPECT_TRUE(ci->like(held, "a__", "\\"));
  EXPECT_FALSE(ci->like(held, "a_", "\\"));
  EXPECT_EQ(ci->compare(held, from_charset("ascii", "A\xc3\xa9")), 0);
  EXPECT_NE(ci->compare(held, from_charset("ascii", "a\xc3\xaa")), 0);
  EXPECT_EQ(upper(held, casing_of(ascii_general_ci)), from_charset("ascii", "A\xc3\xa9"));
}

// WEIGHT_STRING() of each byte from C0 to DE; the small letters weigh as the
// capitals.
TEST(ExecCharset, Latin1SwedishCiWeights) {
  const auto* c = collation_by_id(latin1_swedish_ci);
  ASSERT_TRUE(c);
  const std::string capitals = "AAAA\\[\\CEEEEIIIIDNOOOO]\xd7\xd8UUUYY\xde";
  ASSERT_EQ(capitals.size(), 0xdfu - 0xc0u);
  for (int b = 0; b < 256; ++b) {
    SCOPED_TRACE(b);
    std::string weight = byte(b);
    if (b >= 'a' && b <= 'z') weight = byte(b - 0x20);
    if (b >= 0xc0 && b <= 0xde) weight = capitals.substr(static_cast<size_t>(b - 0xc0), 1);
    if (b >= 0xe0 && b <= 0xfe && b != 0xf7) weight = capitals.substr(static_cast<size_t>(b - 0xe0), 1);
    EXPECT_EQ(c->sort_key(from_charset("latin1", byte(b))), weight);
  }
}

TEST(ExecCharset, OneByteCollationsPad) {
  for (const uint16_t id : {latin1_swedish_ci, latin1_bin, ascii_general_ci, ascii_bin}) {
    SCOPED_TRACE(id);
    const auto* c = collation_by_id(id);
    ASSERT_TRUE(c);
    EXPECT_EQ(c->compare("ab", "ab  "), 0);
    EXPECT_LT(c->compare("a\t", "a"), 0);
    EXPECT_LT(c->compare("a", "b"), 0);
  }
}

TEST(ExecCharset, OneByteCollationsCompare) {
  const auto* swedish = collation_by_id(latin1_swedish_ci);
  ASSERT_TRUE(swedish);
  EXPECT_EQ(swedish->compare("É", "e"), 0);
  EXPECT_EQ(swedish->compare("Ü", "y"), 0);
  EXPECT_EQ(swedish->compare("Ä", "æ"), 0);
  EXPECT_NE(swedish->compare("ß", "s"), 0);
  EXPECT_GT(swedish->compare("Ö", "Ä"), 0);
  EXPECT_GT(swedish->compare("Ä", "Å"), 0);
  EXPECT_GT(swedish->compare("Å", "Z"), 0);
  EXPECT_TRUE(swedish->like("Été", "e%E", "\\"));
  EXPECT_TRUE(swedish->like("é", "_", "\\"));
  // By the byte, not the code point: the euro sign is 80.
  const auto* binary = collation_by_id(latin1_bin);
  ASSERT_TRUE(binary);
  EXPECT_LT(binary->compare("€", "é"), 0);
  EXPECT_LT(binary->compare("A", "a"), 0);
  const auto* ascii = collation_by_id(ascii_general_ci);
  ASSERT_TRUE(ascii);
  EXPECT_EQ(ascii->compare("AbC", "aBc"), 0);
  EXPECT_NE(collation_by_id(ascii_bin)->compare("A", "a"), 0);
}

TEST(ExecCharset, Latin1CaseMapping) {
  for (const uint16_t id : {latin1_swedish_ci, latin1_bin}) {
    SCOPED_TRACE(id);
    const auto casing = casing_of(id);
    for (int b = 0; b < 256; ++b) {
      SCOPED_TRACE(b);
      const bool small = (b >= 'a' && b <= 'z') || (b >= 0xe0 && b <= 0xfe && b != 0xf7);
      const bool capital = (b >= 'A' && b <= 'Z') || (b >= 0xc0 && b <= 0xde && b != 0xd7);
      const auto s = from_charset("latin1", byte(b));
      EXPECT_EQ(to_charset("latin1", upper(s, casing)), byte(small ? b - 0x20 : b));
      EXPECT_EQ(to_charset("latin1", lower(s, casing)), byte(capital ? b + 0x20 : b));
    }
  }
}

}  // namespace
}  // namespace kvasir::exec
