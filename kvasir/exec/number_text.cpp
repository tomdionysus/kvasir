//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/exec/number_text.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace kvasir::exec {

std::string Leading::decimal() const {
  const auto all = digits + fraction;
  const auto point = static_cast<long>(digits.size()) + exponent;
  std::string out;
  if (all.empty()) {
    out = "0";
  } else if (point <= 0) {
    out = "0." + std::string(static_cast<size_t>(-point), '0') + all;
  } else if (static_cast<size_t>(point) >= all.size()) {
    out = all + std::string(static_cast<size_t>(point) - all.size(), '0');
  } else {
    out = all.substr(0, static_cast<size_t>(point)) + "." + all.substr(static_cast<size_t>(point));
  }
  return (negative ? "-" : "") + out;
}

Leading leading(const std::string& s, bool fraction) {
  Leading out;
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n')) ++i;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) out.negative = s[i++] == '-';
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) out.digits.push_back(s[i++]);
  if (fraction && i < s.size() && s[i] == '.') {
    ++i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) out.fraction.push_back(s[i++]);
  }
  const bool any = !out.digits.empty() || !out.fraction.empty();
  if (fraction && any && i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    size_t k = i + 1;
    const bool minus = k < s.size() && s[k] == '-';
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
    if (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) {
      int e = 0;
      // Past 100 digits either way the value is out of any DECIMAL's range.
      while (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) e = std::min(e * 10 + (s[k++] - '0'), 200);
      out.exponent = minus ? -e : e;
      i = k;
    }
  }
  while (i < s.size() && s[i] == ' ') ++i;
  out.rest = i != s.size() || !any;
  return out;
}

Decimal read_decimal(const Leading& number) {
  constexpr size_t most_digits = 65;
  constexpr size_t most_fraction = 30;
  const auto text = number.decimal();
  const size_t start = number.negative ? 1 : 0;
  const size_t point = std::min(text.find('.'), text.size());
  const size_t first = std::min(text.find_first_not_of('0', start), point);
  const auto whole = text.substr(first, point - first);
  const std::string sign = number.negative ? "-" : "";
  if (whole.size() > most_digits) return *Decimal::parse(sign + std::string(most_digits, '9'));
  const size_t kept = std::min(most_fraction, most_digits - whole.size());
  // One digit more than is kept decides the rounding.
  const auto fraction = point == text.size() ? std::string() : text.substr(point + 1, kept + 1);
  const auto parsed = *Decimal::parse(sign + (whole.empty() ? "0" : whole) + "." + fraction);
  return fraction.size() > kept ? parsed.rounded(static_cast<int>(kept)) : parsed;
}

LeadingInteger leading_integer(const std::string& s) {
  const auto n = leading(s, false);
  LeadingInteger out;
  out.negative = n.negative;
  out.rest = n.rest;
  uint64_t magnitude = 0;
  for (const char ch : n.digits) {
    const auto digit = static_cast<uint64_t>(ch - '0');
    if (magnitude > (std::numeric_limits<uint64_t>::max() - digit) / 10) {
      out.over = true;
      break;
    }
    magnitude = magnitude * 10 + digit;
  }
  constexpr uint64_t past_signed = static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1;
  if (n.negative && magnitude > past_signed) out.over = true;
  if (n.negative) {
    out.bits = out.over ? past_signed : 0 - magnitude;
  } else {
    out.bits = out.over ? std::numeric_limits<uint64_t>::max() : magnitude;
  }
  return out;
}

HeldLiteral held_literal(std::string_view text) {
  constexpr size_t word = 9;
  constexpr size_t words = static_cast<size_t>(decimal_max_digits) / word;
  const auto point = std::min(text.find('.'), text.size());
  const auto whole = text.substr(0, point);
  const size_t taken = (whole.size() + word - 1) / word;
  if (taken > words) return {std::string(static_cast<size_t>(decimal_max_precision), '9'), decimal_max_precision, 0, true};
  const auto fraction = point == text.size() ? std::string_view() : text.substr(point + 1).substr(0, (words - taken) * word);
  return {std::string(whole) + (fraction.empty() ? "" : "." + std::string(fraction)), static_cast<int>(whole.size()), static_cast<int>(fraction.size()), false};
}

HeldDecimal hold_decimal(const Leading& number) {
  const auto unsigned_text = number.decimal().substr(number.negative ? 1 : 0);
  const size_t point = std::min(unsigned_text.find('.'), unsigned_text.size());
  const size_t first = std::min(unsigned_text.find_first_not_of('0'), point);
  // A written 0 before the point takes a word of nine digits, none written none.
  const bool zero = first == point && (point == unsigned_text.size() || !number.digits.empty());
  const auto text = (zero ? "0" : "") + unsigned_text.substr(first);
  const auto held = held_literal(text);
  const std::string sign = number.negative ? "-" : "";
  HeldDecimal out;
  out.value = *Decimal::parse(sign + (held.text.empty() ? "0" : held.text));
  out.over = held.over;
  out.cut = !held.over && held.text.size() < text.size();
  if (!out.over) return out;
  const auto whole = number.digits.substr(std::min(number.digits.find_first_not_of('0'), number.digits.size()));
  const auto kept = (whole.empty() ? "0" : whole).substr(0, static_cast<size_t>(decimal_max_digits));
  const auto fraction = number.fraction.substr(0, static_cast<size_t>(decimal_max_digits) - kept.size());
  out.written = sign + kept + (fraction.empty() ? "" : "." + fraction);
  return out;
}

}  // namespace kvasir::exec
