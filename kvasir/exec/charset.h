//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The character sets a string can be in. Inside Kvasir every string is
// UTF-8 (but for binary, which is bytes); a set decides which characters a
// string may hold, and the bytes it has where bytes show: what is sent,
// LENGTH(), a TEXT's limit, a cast to binary. latin1 is MySQL's, Windows-1252
// with the five bytes that leaves out being the control characters of the
// same number (observed for every byte on MySQL 8.4.13), so each byte is one
// character and nothing is lost either way. ascii has no character for a byte
// past 7F, yet MySQL gives such bytes back as they were sent: utf8.h's
// stand-ins hold them, and no column takes one. Pure; any thread.
namespace kvasir::exec {

// The character's byte in latin1 or ascii, or nothing where the set lacks it.
std::optional<uint8_t> latin1_byte(char32_t c);
std::optional<uint8_t> ascii_byte(char32_t c);

// The string's bytes in the set; a character it lacks is a question mark, as
// a stand-in is in every set but ascii, which has its byte back.
std::string to_charset(std::string_view charset, std::string_view utf8);
// The set's bytes as Kvasir holds them: ascii's past 7F as stand-ins. A
// character past the BMP stays whole in utf8mb3, as MySQL gives it back.
std::string from_charset(std::string_view charset, std::string_view bytes);
// The bytes of a string held in the set, the inverse of from_charset.
std::string own_bytes(std::string_view charset, std::string_view held);
// A string held in one set, as another holds it: a question mark for a
// character `to` lacks (then `lost`), and for each byte that is no character
// of `from`'s.
std::string converted(std::string_view from, std::string_view to, std::string_view held, bool* lost = nullptr);
// The bytes in which a string held in `from` goes out in `to`.
std::string sent_bytes(std::string_view from, std::string_view to, std::string_view held);
// Where the set's bytes first hold no character of it, or their end.
size_t invalid_at(std::string_view charset, std::string_view bytes);
// Where the first character the set lacks begins, or the string's end. Bytes
// that are not UTF-8, and stand-ins, are in no set but binary.
size_t charset_end(std::string_view charset, std::string_view utf8);
// Whether every character of the string is in the set.
bool charset_holds(std::string_view charset, std::string_view utf8);
// Bytes as errors 3854 and 1300 show a string they could not convert: the
// first six, then "..." when there are more, one that is not printable ASCII as
// \xHH (observed). 1366 shows a parameter's whole.
std::string shown_bytes(std::string_view bytes, size_t most = 6);
// Bytes as 1300 shows those no character begins with: the first three in hex
// (observed).
std::string invalid_bytes(std::string_view bytes);

}  // namespace kvasir::exec
