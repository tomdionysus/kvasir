//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A number read from the front of a string, as a comparison reads one.

#pragma once

#include <string>
#include <string_view>

#include "kvasir/exec/decimal.h"

namespace kvasir::exec {

// A string's leading number: blanks, a sign, digits and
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
// and an exponent too (observed: '1.5e2' is 150).
Leading leading(const std::string& s, bool fraction);

// A DECIMAL literal as MySQL holds it (observed): nine words of nine digits,
// the whole part's first, the fraction cut to the words left; past 81 whole
// digits, the largest DECIMAL of 65.
struct HeldLiteral {
  std::string text;
  int whole = 0;
  int fraction = 0;
  bool over = false;
};
HeldLiteral held_literal(std::string_view text);

// The same number as arithmetic holds it: `cut` when digits of its
// fraction were dropped, `over` when it is past 81 whole digits, `written` its
// digits then without the exponent, 81 at most, as MySQL warns of them.
struct HeldDecimal {
  Decimal value;
  bool cut = false;
  bool over = false;
  std::string written;
};
HeldDecimal hold_decimal(const Leading& number);

}  // namespace kvasir::exec
