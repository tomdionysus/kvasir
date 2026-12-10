//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <span>

// Where the server's random bytes come from: the system's generator in a
// node (SystemEntropy), a script in a test. The shape of Dannan 0.15.0's
// Entropy, which replaces this one when Kvasir moves to it.
//
// Thread safety: fill() may be called from any thread. Waits: none.
namespace kvasir::server {

class Entropy {
 public:
  virtual ~Entropy() = default;
  // Fills the whole of `out`. Throws when the generator cannot: bytes that
  // are not random are never handed back.
  virtual void fill(std::span<uint8_t> out) = 0;
};

}  // namespace kvasir::server
