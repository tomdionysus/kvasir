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
// character and nothing is lost either way. Pure; any thread.
namespace kvasir::exec {

// The character's byte in latin1 or ascii, or nothing where the set lacks it.
std::optional<uint8_t> latin1_byte(char32_t c);
std::optional<uint8_t> ascii_byte(char32_t c);

// The string's bytes in the set; a character it lacks is a question mark.
std::string to_charset(std::string_view charset, std::string_view utf8);
// The set's bytes as Kvasir holds them; a byte that is no character of the
// set is a question mark.
std::string from_charset(std::string_view charset, std::string_view bytes);
// Where the first character the set lacks begins, or the string's end. Bytes
// that are not UTF-8 are in no set but binary.
size_t charset_end(std::string_view charset, std::string_view utf8);
// Whether every character of the string is in the set.
bool charset_holds(std::string_view charset, std::string_view utf8);

}  // namespace kvasir::exec
