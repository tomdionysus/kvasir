//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "kvasir/exec/value.h"
#include "kvasir/exec/variables.h"
#include "kvasir/sql/ast.h"

// A statement's string literals, read in their character sets as the statement
// is parsed: each once, however many rows it meets, as MySQL warns of each
// once. All pure, and safe from any thread.
namespace kvasir::exec {

// What reading a statement's literals warned of. MySQL gives the deprecated
// names of the whole statement before anything else (observed).
struct LiteralWarnings {
  std::vector<Warning> deprecated;
  std::vector<Warning> conversions;

  // Both, in MySQL's order.
  std::vector<Warning> all() const;
};

// The default collation of the character set an introducer names, N'..''s and
// utf8 being utf8mb3. Throws SqlError 1235 for a set Kvasir does not convert,
// 1054 for a name that is no set (observed: `_foo` is then a column).
const CollationInfo& introduced(const std::string& charset);

// The same for the set a CAST or CONVERT names: 1115 for a name that is no set.
const CollationInfo& named_set(const std::string& charset);

// Reads a literal as ParserOptions::literal shows it: without an introducer
// converted from the client's character set to the connection's, with one its
// bytes as sent read in the introducer's set, whose name is left in `charset`
// as Kvasir knows it. A CAST or CONVERT has only its set's name settled,
// and the BINARY operator, which names none, is only warned of. Throws
// SqlError 1300 for bytes that are not utf8mb4 after `_utf8mb4`.
void read_literal(sql::Expr& e, const std::string& client, const std::string& connection, LiteralWarnings& warnings);

// A string the client sent, held in its set, as the connection's holds it.
std::string from_client(const std::string& client, const std::string& connection, std::string_view held, bool* lost = nullptr);

}  // namespace kvasir::exec
