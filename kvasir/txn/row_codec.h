//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <string>
#include <vector>

#include "kvasir/txn/store.h"

// How a table's rows and unique names lie in its range
// (TODO/2026-12-24-storage-design.md, "The ranges adapter"): a row under "r"
// and its key, a unique name under "u" and the name, its value the row's key.
namespace kvasir::txn {

inline std::string row_key(const std::string& key) { return "r" + key; }
inline std::string name_key(const std::string& name) { return "u" + name; }

struct StoredRow {
  Row row;
  // The unique names it holds.
  std::vector<std::string> unique;
  friend bool operator==(const StoredRow&, const StoredRow&) = default;
};

std::string encode_row(const StoredRow& stored);
// Throws dannan::net::DecodeError for bytes that are not a row's.
StoredRow decode_row(const std::string& bytes);

}  // namespace kvasir::txn
