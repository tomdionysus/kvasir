//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A number read from the front of a string, as CAST and a prepared
// statement's parameters read one.

#pragma once

#include <cstdint>
#include <string>

#include "kvasir/exec/decimal.h"

namespace kvasir::exec {

// A string's leading number as CAST reads it: blanks, a sign, digits and
// (for a DECIMAL) a fraction; `rest` whether anything but blanks follows.
struct Leading {
  bool negative = false;
  std::string digits;
  std::string fraction;
  int exponent = 0;
  bool rest = false;

  // As a DECIMAL literal writes it: the exponent applied.
  std::string decimal() const;
};

// A number's text read as far as it goes; with `fraction`, a point, digits
// and an exponent too (observed: '1.5e2' as DECIMAL is 150).
Leading leading(const std::string& s, bool fraction);

// The same as a DECIMAL: 65 digits, 30 of them a fraction, at most; a number
// past those is the largest there is.
Decimal read_decimal(const Leading& number);

// A string's leading integer in 64 bits, a negative one's two's complement.
struct LeadingInteger {
  uint64_t bits = 0;
  bool negative = false;
  // Anything but blanks follows it, or there is none.
  bool rest = false;
  // Past 64 bits: the bits are then those of 2^64 - 1, or of -2^63.
  bool over = false;
};
LeadingInteger leading_integer(const std::string& s);

}  // namespace kvasir::exec
