//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <atomic>
#include <memory>

#include "kvasir/txn/table_id.h"

namespace kvasir::test {

// Identities counted from 1, so that a test can say which comes next. Copies
// count together, as nodes of one cluster must.
inline txn::NewId counting_ids() {
  return [next = std::make_shared<std::atomic<uint64_t>>(1)] { return txn::TableId(next->fetch_add(1)); };
}

}  // namespace kvasir::test
