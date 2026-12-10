//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include "kvasir/server/entropy.h"

namespace kvasir::server {

// Entropy from Dannan's generator, the process's. Stateless: the composition
// root makes one and hands it down.
class SystemEntropy final : public Entropy {
 public:
  void fill(std::span<uint8_t> out) override;
};

}  // namespace kvasir::server
