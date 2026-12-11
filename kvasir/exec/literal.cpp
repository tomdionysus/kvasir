//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/literal.h"

#include <algorithm>
#include <cctype>

#include "kvasir/exec/charset.h"

namespace kvasir::exec {

namespace {

constexpr uint16_t er_invalid_character_string = 1300;

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return s;
}

// The character set's name as Kvasir knows it, warning of one MySQL will drop.
std::string settled(const std::string& name, std::vector<Warning>& deprecated) {
  if (name == "national") {
    deprecated.push_back({"Warning", 3720,
                          "NATIONAL/NCHAR/NVARCHAR implies the character set UTF8MB3, which will be replaced by UTF8MB4 in a future release. Please consider "
                          "using CHAR(x) CHARACTER SET UTF8MB4 in order to be unambiguous."});
    return "utf8mb3";
  }
  if (auto w = charset_warning(name)) deprecated.push_back(std::move(*w));
  return lower(without_utf8_alias(name));
}

const CollationInfo* known_set(const std::string& charset) {
  const auto name = charset == "national" ? std::string("utf8mb3") : without_utf8_alias(charset);
  const auto* found = default_collation(name);
  if (!found && charset_not_converted(name))
    throw SqlError(1235, "42000", "This version of Kvasir doesn't yet support 'strings in character set " + lower(name) + "'");
  return found;
}

}  // namespace

std::vector<Warning> LiteralWarnings::all() const {
  auto out = deprecated;
  out.insert(out.end(), conversions.begin(), conversions.end());
  return out;
}

const CollationInfo& introduced(const std::string& charset) {
  if (const auto* found = known_set(charset)) return *found;
  throw SqlError(1054, "42S22", "Unknown column '_" + charset + "' in 'field list'");
}

const CollationInfo& named_set(const std::string& charset) {
  if (const auto* found = known_set(charset)) return *found;
  throw SqlError(1115, "42000", "Unknown character set: '" + charset + "'");
}

std::string from_client(const std::string& client, const std::string& connection, std::string_view held, bool* lost) {
  return client == "binary" ? from_charset(connection, held) : converted(client, connection, held, lost);
}

void read_literal(sql::Expr& e, const std::string& client, const std::string& connection, LiteralWarnings& warnings) {
  if (e.kind != sql::ExprKind::string) {
    if (e.charset.empty()) {
      warnings.deprecated.push_back({"Warning", 1287, "'BINARY expr' is deprecated and will be removed in a future release. Please use CAST instead"});
      return;
    }
    e.charset = settled(e.charset, warnings.deprecated);
    return;
  }
  // The character set `bytes` should be in, and where they are not.
  const auto invalid = [](const std::string& charset, std::string_view bytes) {
    const auto at = invalid_at(charset, bytes);
    return at == bytes.size() ? std::string() : "Invalid " + charset + " character string: '" + invalid_bytes(bytes.substr(at)) + "'";
  };

  if (e.charset.empty()) {
    if (client != connection) {
      bool lost = false;
      auto value = from_client(client, connection, e.value, &lost);
      if (lost)
        warnings.conversions.push_back({"Warning", er_invalid_character_string,
                                        "Cannot convert string '" + shown_bytes(own_bytes(client, e.value)) + "' from " + client + " to " + connection});
      e.value = std::move(value);
      for (auto& piece : e.path) piece = from_client(client, connection, piece);
    } else if (client != "utf8mb4") {
      if (auto message = invalid(client, own_bytes(client, e.value)); !message.empty())
        warnings.conversions.push_back({"Warning", er_invalid_character_string, std::move(message)});
    }
    return;
  }

  const auto& set = introduced(e.charset);
  if (e.charset == "national") e.scope = "N";
  e.charset = settled(e.charset, warnings.deprecated);
  // x'..' and b'..' have no pieces: their bytes are the value.
  const auto bytes = e.path.empty() ? e.value : own_bytes(client, e.value);
  if (auto message = invalid(set.charset, bytes); !message.empty()) {
    if (set.charset == "utf8mb4") throw SqlError(er_invalid_character_string, "HY000", message);
    warnings.conversions.push_back({"Warning", er_invalid_character_string, std::move(message)});
  }
  e.value = from_charset(set.charset, bytes);
  // A binary string's name is read as ascii, which drops its leading bytes
  // past 7F (observed).
  const std::string named = set.charset == "binary" ? "ascii" : set.charset;
  for (auto& piece : e.path) piece = from_charset(named, own_bytes(client, piece));
}

}  // namespace kvasir::exec
