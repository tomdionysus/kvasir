//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "dannan/net/codec.h"
#include "kvasir/txn/row_codec.h"

namespace kvasir::txn {
namespace {

// NULL is not the empty string, and bytes are bytes: a value past the codec's
// default bound for a string is a LONGBLOB's, not an error.
TEST(TxnRowCodec, ARowComesBackAsItWas) {
  const StoredRow stored{{std::nullopt, "", std::string("a\0b", 3), std::string(100'000, 'x')}, {"1:u", std::string("\0", 1)}};
  EXPECT_EQ(decode_row(encode_row(stored)), stored);
  EXPECT_EQ(decode_row(encode_row({})), StoredRow{});
}

TEST(TxnRowCodec, DamagedBytesAreRefused) {
  const auto bytes = encode_row({{std::nullopt, "abc"}, {"u"}});
  for (size_t n = 0; n < bytes.size(); ++n) EXPECT_THROW(decode_row(bytes.substr(0, n)), dannan::net::DecodeError) << n;
  EXPECT_THROW(decode_row(bytes + "x"), dannan::net::DecodeError);
  auto format = bytes;
  format[0] = 9;
  EXPECT_THROW(decode_row(format), dannan::net::DecodeError);
  // A count of columns the bytes cannot hold.
  auto count = bytes;
  for (size_t i = 1; i <= 4; ++i) count[i] = static_cast<char>(0xff);
  EXPECT_THROW(decode_row(count), dannan::net::DecodeError);
  // A presence that is neither.
  auto presence = bytes;
  presence[5] = 2;
  EXPECT_THROW(decode_row(presence), dannan::net::DecodeError);
  // The same of the second column, whose string still reads well after it.
  presence = bytes;
  presence[6] = 2;
  EXPECT_THROW(decode_row(presence), dannan::net::DecodeError);
}

// A row and a unique name of the same bytes are two rows of the range.
TEST(TxnRowCodec, ARowAndANameNeverMeet) { EXPECT_NE(row_key("a"), name_key("a")); }

}  // namespace
}  // namespace kvasir::txn
