//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <string>

#include "kvasir/catalog/catalog.h"

// The statements SHOW CREATE answers with, as MySQL 8.4.13 writes them
// (observed): each makes again what it describes.
namespace kvasir::exec {

// CREATE DATABASE, with IF NOT EXISTS in a versioned comment when asked for.
std::string create_database_text(const catalog::Database& database, bool if_not_exists);

// CREATE TABLE. `next_auto` is the value AUTO_INCREMENT gives next.
std::string create_table_text(const catalog::Table& table, uint64_t next_auto);

}  // namespace kvasir::exec
