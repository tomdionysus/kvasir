//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/server/system_entropy.h"

#include <algorithm>

#include "dannan/identity/crypto.h"

namespace kvasir::server {

void SystemEntropy::fill(std::span<uint8_t> out) {
  const auto drawn = dannan::identity::random_bytes(out.size());
  std::copy(drawn.begin(), drawn.end(), out.begin());
}

}  // namespace kvasir::server
