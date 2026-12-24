//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A node on a loopback port, driven by a real MySQL client library as an
// application would: the MariaDB Connector/C that Debian ships as
// libmariadb-dev, for the tests only (the maintainer, 2026-11-20, and its
// source, 2026-12-07). TLS first, caching_sha2_password's full path and then
// its fast path, text and prepared statements and their metadata, a rollback,
// and errors as MySQL 8.4 reports them.

#include <gtest/gtest.h>
#include <mysql.h>
#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read.hpp>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "dannan/contract/time_source.h"
#include "dannan/crypto/openssl/standard.h"
#include "dannan/identity/certificate.h"
#include "dannan/identity/signing.h"
#include "dannan/status/log.h"
#include "dannan/test/fixtures/ports.h"
#include "dannan/test/fixtures/recording_sink.h"
#include "dannan/test/fixtures/stepped_time.h"
#include "dannan/test/fixtures/temp_dir.h"
#include "kvasir/server/accounts.h"
#include "kvasir/server/node.h"

namespace kvasir::server {
namespace {

constexpr const char* password = "kvasir-client-test";

uint64_t now_ms() {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

// A client that offers only `groups`: it reads the server's greeting, asks
// for TLS with an SSLRequest (manual, "Protocol::SSLRequest"), and makes the
// handshake. Then it signs in as an account that does not exist and reads the
// answer: the listener hands a stream up only once its Relaxations have
// admitted it, so an answer means any WARN is written. The group agreed, or
// empty when the handshake fails.
// OpenSSL names groups without regard to case, and OpenSSL 3.5 gives X25519
// as "x25519": the tests compare the names so.
std::string agreed_group(uint16_t port, const char* groups) {
  boost::asio::io_context io;
  boost::asio::ip::tcp::socket socket(io);
  socket.connect({boost::asio::ip::make_address("127.0.0.1"), port});
  std::array<uint8_t, 4> header{};
  boost::asio::read(socket, boost::asio::buffer(header));
  std::vector<uint8_t> greeting(header[0] | (header[1] << 8) | (header[2] << 16));
  boost::asio::read(socket, boost::asio::buffer(greeting));
  // CLIENT_PROTOCOL_41, CLIENT_SSL, CLIENT_SECURE_CONNECTION and
  // CLIENT_PLUGIN_AUTH; a 16 MiB packet; utf8mb4_0900_ai_ci; 23 zeros.
  std::array<uint8_t, 36> request{32, 0, 0, 1, 0x00, 0x8a, 0x08, 0x00, 0, 0, 0, 1, 255};
  boost::asio::write(socket, boost::asio::buffer(request));
  std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> context(SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
  SSL_CTX_set_verify(context.get(), SSL_VERIFY_NONE, nullptr);
  if (SSL_CTX_set1_groups_list(context.get(), groups) != 1) return "";
  std::unique_ptr<SSL, decltype(&SSL_free)> session(SSL_new(context.get()), SSL_free);
  SSL_set_fd(session.get(), socket.native_handle());
  if (SSL_connect(session.get()) != 1) return "";
  const char* name = SSL_get0_group_name(session.get());
  const std::string agreed = name ? name : "";
  // HandshakeResponse41: the same capabilities, an unknown user, no
  // auth response, caching_sha2_password.
  std::vector<uint8_t> response{0x00, 0x8a, 0x08, 0x00, 0, 0, 0, 1, 255};
  response.resize(32, 0);
  for (const char c : std::string("kvasir-no-such-user")) response.push_back(static_cast<uint8_t>(c));
  response.push_back(0);
  response.push_back(0);
  for (const char c : std::string("caching_sha2_password")) response.push_back(static_cast<uint8_t>(c));
  response.push_back(0);
  std::vector<uint8_t> packet{static_cast<uint8_t>(response.size()), 0, 0, 2};
  packet.insert(packet.end(), response.begin(), response.end());
  if (SSL_write(session.get(), packet.data(), static_cast<int>(packet.size())) <= 0) return "";
  std::array<uint8_t, 4> answer{};
  if (SSL_read(session.get(), answer.data(), static_cast<int>(answer.size())) <= 0) return "";
  SSL_shutdown(session.get());
  return agreed;
}

std::string key_pem(const dannan::identity::SigningKey& key) {
  std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()), BIO_free);
  PEM_write_bio_PrivateKey(bio.get(), key.native_handle(), nullptr, nullptr, 0, nullptr, nullptr);
  char* data = nullptr;
  const long size = BIO_get_mem_data(bio.get(), &data);
  return std::string(data, static_cast<size_t>(size));
}

void write(const std::filesystem::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

dannan::identity::Argon2Costs cheap() {
  dannan::identity::Argon2Costs costs;
  costs.memory_kib = 8;
  costs.iterations = 1;
  costs.lanes = 1;
  return costs;
}

using Connection = std::unique_ptr<MYSQL, decltype(&mysql_close)>;
using Statement = std::unique_ptr<MYSQL_STMT, decltype(&mysql_stmt_close)>;

// An error as the client reports it: its code, its SQLSTATE and its message.
using Refusal = std::tuple<unsigned, std::string, std::string>;

Refusal refusal_of(MYSQL* c) { return {mysql_errno(c), mysql_sqlstate(c), mysql_error(c)}; }
Refusal refusal_of(MYSQL_STMT* s) { return {mysql_stmt_errno(s), mysql_stmt_sqlstate(s), mysql_stmt_error(s)}; }

// One parameter of a prepared statement: NULL, a 32- or 64-bit integer, a
// double or a string, each sent in the binary protocol as its own type.
using Parameter = std::variant<std::nullptr_t, int32_t, int64_t, double, std::string>;

// One cell of a binary row, read by the column's type: integers as 64-bit,
// floating types as double, temporal types as MYSQL_TIME, the rest as text.
struct Cell {
  bool null = false;
  int64_t integer = 0;
  double real = 0;
  MYSQL_TIME time{};
  std::string text;
};
using Row = std::vector<Cell>;

Statement prepare(MYSQL* c, const std::string& text) {
  Statement s(mysql_stmt_init(c), mysql_stmt_close);
  EXPECT_EQ(mysql_stmt_prepare(s.get(), text.data(), text.size()), 0) << text << ": " << mysql_stmt_error(s.get());
  return s;
}

// Binds the parameters and executes; false with the statement's error kept
// when the server refuses it.
bool execute(MYSQL_STMT* s, const std::vector<Parameter>& parameters) {
  std::vector<MYSQL_BIND> binds(parameters.size());
  std::vector<my_bool> nulls(parameters.size(), 0);
  std::vector<int32_t> ints(parameters.size());
  std::vector<int64_t> longs(parameters.size());
  std::vector<double> doubles(parameters.size());
  std::vector<unsigned long> lengths(parameters.size());
  for (size_t i = 0; i < parameters.size(); ++i) {
    MYSQL_BIND& b = binds[i];
    if (std::holds_alternative<std::nullptr_t>(parameters[i])) {
      nulls[i] = 1;
      b.buffer_type = MYSQL_TYPE_NULL;
      b.is_null = &nulls[i];
    } else if (const auto* i32 = std::get_if<int32_t>(&parameters[i])) {
      ints[i] = *i32;
      b.buffer_type = MYSQL_TYPE_LONG;
      b.buffer = &ints[i];
    } else if (const auto* i64 = std::get_if<int64_t>(&parameters[i])) {
      longs[i] = *i64;
      b.buffer_type = MYSQL_TYPE_LONGLONG;
      b.buffer = &longs[i];
    } else if (const auto* real = std::get_if<double>(&parameters[i])) {
      doubles[i] = *real;
      b.buffer_type = MYSQL_TYPE_DOUBLE;
      b.buffer = &doubles[i];
    } else {
      const auto& text = std::get<std::string>(parameters[i]);
      lengths[i] = static_cast<unsigned long>(text.size());
      b.buffer_type = MYSQL_TYPE_STRING;
      b.buffer = const_cast<char*>(text.data());
      b.buffer_length = lengths[i];
      b.length = &lengths[i];
    }
  }
  if (!binds.empty()) {
    EXPECT_EQ(mysql_stmt_bind_param(s, binds.data()), 0) << mysql_stmt_error(s);
  }
  return mysql_stmt_execute(s) == 0;
}

// Every row of the statement's result, each column read by its type.
std::vector<Row> fetch(MYSQL_STMT* s) {
  std::unique_ptr<MYSQL_RES, decltype(&mysql_free_result)> meta(mysql_stmt_result_metadata(s), mysql_free_result);
  if (!meta) return {};
  const unsigned count = mysql_num_fields(meta.get());
  const MYSQL_FIELD* fields = mysql_fetch_fields(meta.get());
  std::vector<MYSQL_BIND> binds(count);
  std::vector<my_bool> nulls(count);
  std::vector<unsigned long> lengths(count);
  std::vector<std::array<char, 1024>> texts(count);
  Row cells(count);
  for (unsigned i = 0; i < count; ++i) {
    MYSQL_BIND& b = binds[i];
    b.is_null = &nulls[i];
    b.length = &lengths[i];
    switch (fields[i].type) {
      case MYSQL_TYPE_TINY:
      case MYSQL_TYPE_SHORT:
      case MYSQL_TYPE_INT24:
      case MYSQL_TYPE_LONG:
      case MYSQL_TYPE_LONGLONG:
        b.buffer_type = MYSQL_TYPE_LONGLONG;
        b.buffer = &cells[i].integer;
        break;
      case MYSQL_TYPE_FLOAT:
      case MYSQL_TYPE_DOUBLE:
        b.buffer_type = MYSQL_TYPE_DOUBLE;
        b.buffer = &cells[i].real;
        break;
      case MYSQL_TYPE_DATE:
      case MYSQL_TYPE_TIME:
      case MYSQL_TYPE_DATETIME:
      case MYSQL_TYPE_TIMESTAMP:
        b.buffer_type = fields[i].type;
        b.buffer = &cells[i].time;
        break;
      default:
        b.buffer_type = MYSQL_TYPE_STRING;
        b.buffer = texts[i].data();
        b.buffer_length = static_cast<unsigned long>(texts[i].size());
        break;
    }
  }
  EXPECT_EQ(mysql_stmt_bind_result(s, binds.data()), 0) << mysql_stmt_error(s);
  std::vector<Row> rows;
  int status = 0;
  while ((status = mysql_stmt_fetch(s)) == 0) {
    Row row = cells;
    for (unsigned i = 0; i < count; ++i) {
      row[i].null = nulls[i] != 0;
      if (binds[i].buffer_type == MYSQL_TYPE_STRING && !row[i].null) row[i].text.assign(texts[i].data(), lengths[i]);
    }
    rows.push_back(std::move(row));
  }
  EXPECT_EQ(status, MYSQL_NO_DATA) << mysql_stmt_error(s);
  return rows;
}

// One node serving on its own threads for the test's length, its certificate
// issued by a CA made for the test.
class MysqlClient : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto ca = dannan::identity::CertificateAuthority::create("kvasir client test ca", now_ms() - 60000);
    const auto key = dannan::identity::SigningKey::generate(dannan::identity::SigningAlgorithm::es256);
    const auto certificate = ca.issue(dannan::identity::NodeId::random(), key.public_key(), 1, now_ms() - 60000);
    write(_dir.path() / "node.crt", certificate.pem() + ca.certificate().pem());
    write(_dir.path() / "node.key", key_pem(key));

    NodeSettings settings;
    settings.host = "127.0.0.1";
    settings.port = dannan::test::free_port();
    settings.certificate = (_dir.path() / "node.crt").string();
    settings.key = (_dir.path() / "node.key").string();
    settings.ack_level = "ephemeral";
    const std::string text(password);
    settings.users = {"root:" + make_credential({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, cheap())};
    settings.classical_groups = {"mysql.groups", "a classical key exchange group agreed with a MySQL client"};
    settings.classical_certificate = {"mysql.certificate", "the MySQL listener's classical certificate"};
    adjust(settings);
    _node = std::make_unique<Node>(settings, time(), clock(), _suite.suite().entropy, _suite.suite().tls, dannan::status::ScopedLogger(_log, "mysql"));
    for (auto& thread : _serving) thread = std::thread([this] { _node->run(); });
  }

  void TearDown() override {
    // A test may have done it.
    if (!_node) return;
    _node->stop();
    for (auto& thread : _serving) thread.join();
    going();
    _node.reset();
  }

  uint16_t port() const { return _node->port(); }
  const dannan::test::RecordingSink& log() const { return *_log; }
  // A fixture's own settings, before the node starts.
  virtual void adjust(NodeSettings&) {}
  // What the node's waits are measured on.
  virtual const dannan::contract::TimeSource& time() const { return _time; }
  // The clock the node reads.
  virtual const dannan::contract::WallClock& clock() const { return _clock; }
  // Nothing serves any more, and the node is about to go.
  virtual void going() {}
  const std::array<std::thread, 2>& serving() const { return _serving; }

  // A connection over TLS, required, signing in with caching_sha2_password
  // as a MySQL 8.4 client does by default. The node's certificate is the
  // test's own, so the client does not verify it; the 64 MiB packet bound is
  // the server's max_allowed_packet. Null, with `refused` filled, when the
  // sign-in fails.
  Connection connect(const std::string& pass = password, Refusal* refused = nullptr) {
    Connection c(mysql_init(nullptr), mysql_close);
    const my_bool on = 1;
    const my_bool off = 0;
    const unsigned long packet = 64ul * 1024 * 1024;
    mysql_options(c.get(), MYSQL_OPT_SSL_ENFORCE, &on);
    mysql_options(c.get(), MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &off);
    mysql_options(c.get(), MYSQL_DEFAULT_AUTH, "caching_sha2_password");
    mysql_options(c.get(), MYSQL_OPT_MAX_ALLOWED_PACKET, &packet);
    if (mysql_real_connect(c.get(), "127.0.0.1", "root", pass.c_str(), nullptr, _node->port(), nullptr, 0) == nullptr) {
      if (refused != nullptr)
        *refused = refusal_of(c.get());
      else
        ADD_FAILURE() << "connect: " << mysql_error(c.get());
      return Connection(nullptr, mysql_close);
    }
    return c;
  }

 private:
  dannan::test::TempDir _dir;
  dannan::contract::SteadyTimeSource _time;
  dannan::contract::SystemWallClock _clock;
  const dannan::crypto::openssl::StandardSuite _suite;
  const std::shared_ptr<dannan::test::RecordingSink> _log = std::make_shared<dannan::test::RecordingSink>();
  std::unique_ptr<Node> _node;
  std::array<std::thread, 2> _serving;
};

void run(MYSQL* c, const std::string& text) { ASSERT_EQ(mysql_real_query(c, text.data(), text.size()), 0) << text << ": " << mysql_error(c); }

int64_t single_int(MYSQL* c, const std::string& query) {
  EXPECT_EQ(mysql_real_query(c, query.data(), query.size()), 0) << query << ": " << mysql_error(c);
  std::unique_ptr<MYSQL_RES, decltype(&mysql_free_result)> result(mysql_store_result(c), mysql_free_result);
  if (!result) return -1;
  MYSQL_ROW row = mysql_fetch_row(result.get());
  EXPECT_NE(row, nullptr) << query;
  return row != nullptr && row[0] != nullptr ? std::strtoll(row[0], nullptr, 10) : -1;
}

void expect_time(const MYSQL_TIME& t, unsigned year, unsigned month, unsigned day, unsigned hour, unsigned minute, unsigned second, unsigned long micro,
                 bool negative = false) {
  EXPECT_EQ(t.year, year);
  EXPECT_EQ(t.month, month);
  EXPECT_EQ(t.day, day);
  EXPECT_EQ(t.hour, hour);
  EXPECT_EQ(t.minute, minute);
  EXPECT_EQ(t.second, second);
  EXPECT_EQ(t.second_part, micro);
  EXPECT_EQ(t.neg != 0, negative);
}

// A TIME's days and hours as one count of hours: clients differ in whether
// they fold the binary value's days into its hours.
void expect_duration(const MYSQL_TIME& t, unsigned hours, unsigned minute, unsigned second, unsigned long micro, bool negative) {
  EXPECT_EQ(t.day * 24 + t.hour, hours);
  EXPECT_EQ(t.minute, minute);
  EXPECT_EQ(t.second, second);
  EXPECT_EQ(t.second_part, micro);
  EXPECT_EQ(t.neg != 0, negative);
}

// The first sign-in of an account takes caching_sha2_password's full path
// (the password sent over TLS, checked against its credential); the node
// then holds the account's SHA-256 verifier, and the second takes the fast
// path (a scramble). Manual, "Caching SHA-2 Pluggable Authentication".
TEST_F(MysqlClient, SignsInOverTlsByTheFullPathAndThenTheFastPath) {
  for (int i = 0; i < 2; ++i) {
    auto c = connect();
    ASSERT_TRUE(c) << "sign-in " << i;
    EXPECT_NE(mysql_get_ssl_cipher(c.get()), nullptr) << "sign-in " << i;
    EXPECT_EQ(single_int(c.get(), "SELECT 1 + 1"), 2) << "sign-in " << i;
  }
}

// ER_ACCESS_DENIED_ERROR, 1045, SQLSTATE 28000 (manual, "Server Error
// Message Reference").
TEST_F(MysqlClient, AWrongPasswordIsRefused) {
  Refusal refused;
  EXPECT_FALSE(connect("not the password", &refused));
  const auto& [code, state, message] = refused;
  EXPECT_EQ(code, 1045u) << message;
  EXPECT_EQ(state, "28000");
  EXPECT_EQ(message.rfind("Access denied for user 'root'@'", 0), 0u) << message;
}

TEST_F(MysqlClient, RunsTextStatementsAndReadsTheirMetadata) {
  auto c = connect();
  ASSERT_TRUE(c);
  run(c.get(), "CREATE DATABASE kv_client");
  ASSERT_EQ(mysql_select_db(c.get(), "kv_client"), 0) << mysql_error(c.get());
  run(c.get(), "CREATE TABLE t (a INT PRIMARY KEY, b VARCHAR(10))");
  run(c.get(), "INSERT INTO t VALUES (1, 'one'), (2, NULL)");
  EXPECT_EQ(mysql_affected_rows(c.get()), 2u);
  // A multiple-row INSERT's OK carries its info text (mysql_info()).
  const char* info = mysql_info(c.get());
  ASSERT_NE(info, nullptr);
  EXPECT_STREQ(info, "Records: 2  Duplicates: 0  Warnings: 0");

  run(c.get(), "SELECT a, b FROM t ORDER BY a");
  std::unique_ptr<MYSQL_RES, decltype(&mysql_free_result)> rows(mysql_store_result(c.get()), mysql_free_result);
  ASSERT_TRUE(rows);
  ASSERT_EQ(mysql_num_fields(rows.get()), 2u);
  const MYSQL_FIELD* fields = mysql_fetch_fields(rows.get());
  EXPECT_STREQ(fields[0].name, "a");
  EXPECT_EQ(fields[0].type, MYSQL_TYPE_LONG);
  EXPECT_STREQ(fields[1].name, "b");
  EXPECT_EQ(fields[1].type, MYSQL_TYPE_VAR_STRING);
  EXPECT_STREQ(fields[0].table, "t");
  EXPECT_STREQ(fields[0].db, "kv_client");
  MYSQL_ROW row = mysql_fetch_row(rows.get());
  ASSERT_NE(row, nullptr);
  EXPECT_STREQ(row[0], "1");
  EXPECT_STREQ(row[1], "one");
  row = mysql_fetch_row(rows.get());
  ASSERT_NE(row, nullptr);
  EXPECT_STREQ(row[0], "2");
  EXPECT_EQ(row[1], nullptr);
  EXPECT_EQ(mysql_fetch_row(rows.get()), nullptr);
}

// Prepared statements are the server's (COM_STMT_PREPARE and
// COM_STMT_EXECUTE, the binary protocol): parameters of each type, a NULL,
// and rows read back in binary.
TEST_F(MysqlClient, RunsPreparedStatementsInTheBinaryProtocol) {
  auto c = connect();
  ASSERT_TRUE(c);
  run(c.get(), "CREATE DATABASE kv_prep");
  ASSERT_EQ(mysql_select_db(c.get(), "kv_prep"), 0) << mysql_error(c.get());
  run(c.get(), "CREATE TABLE t (a INT PRIMARY KEY, b VARCHAR(10))");
  run(c.get(), "INSERT INTO t VALUES (1, 'x'), (2, 'zz'), (3, 'y')");

  auto select = prepare(c.get(), "SELECT a, b FROM t WHERE a > ? AND b <> ? ORDER BY a");
  ASSERT_TRUE(execute(select.get(), {int32_t{1}, std::string("zz")})) << mysql_stmt_error(select.get());
  auto rows = fetch(select.get());
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0][0].integer, 3);
  EXPECT_EQ(rows[0][1].text, "y");

  auto insert = prepare(c.get(), "INSERT INTO t VALUES (?, ?)");
  ASSERT_TRUE(execute(insert.get(), {int32_t{9}, nullptr})) << mysql_stmt_error(insert.get());
  EXPECT_EQ(mysql_stmt_affected_rows(insert.get()), 1u);
  auto remove = prepare(c.get(), "DELETE FROM t WHERE a = ?");
  ASSERT_TRUE(execute(remove.get(), {int64_t{9}})) << mysql_stmt_error(remove.get());
  EXPECT_EQ(mysql_stmt_affected_rows(remove.get()), 1u);

  auto values = prepare(c.get(), "SELECT ?, ? + 1, CONCAT(?, 'x')");
  ASSERT_TRUE(execute(values.get(), {int64_t{-5}, 2.5, std::string("ab")})) << mysql_stmt_error(values.get());
  rows = fetch(values.get());
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0][0].integer, -5);
  EXPECT_EQ(rows[0][1].real, 3.5);
  EXPECT_EQ(rows[0][2].text, "abx");

  // Dates and times in binary rows, read from their fields (the manual's
  // Binary Protocol Value).
  run(c.get(), "CREATE TABLE w (id INT PRIMARY KEY, d DATE, dt DATETIME(6), t TIME(3))");
  run(c.get(), "INSERT INTO w VALUES (1, '2024-02-29', '2024-02-29 12:34:56.789', '-26:02:03.5'), (2, '2024-01-01', '2024-01-01 00:00:00', '10:00:00')");
  auto dates = prepare(c.get(), "SELECT d, dt, t FROM w WHERE d >= ? ORDER BY id");
  ASSERT_TRUE(execute(dates.get(), {std::string("2024-01-01")})) << mysql_stmt_error(dates.get());
  rows = fetch(dates.get());
  ASSERT_EQ(rows.size(), 2u);
  expect_time(rows[0][0].time, 2024, 2, 29, 0, 0, 0, 0);
  expect_time(rows[0][1].time, 2024, 2, 29, 12, 34, 56, 789000);
  expect_duration(rows[0][2].time, 26, 2, 3, 500000, true);
  expect_time(rows[1][1].time, 2024, 1, 1, 0, 0, 0, 0);
  expect_duration(rows[1][2].time, 10, 0, 0, 0, false);
}

// A connector's metadata calls in the shape JDBC's DatabaseMetaData
// getTables and getColumns take (Connector/C++ asked them so until
// 2026-12-07): prepared queries over information_schema with STRCMP, IF,
// UCASE, LOCATE and SUBSTRING, one row per table and per column.
TEST_F(MysqlClient, ReadsTablesAndColumnsThroughDatabaseMetaData) {
  auto c = connect();
  ASSERT_TRUE(c);
  run(c.get(), "CREATE DATABASE kv_meta");
  ASSERT_EQ(mysql_select_db(c.get(), "kv_meta"), 0) << mysql_error(c.get());
  run(c.get(), "CREATE TABLE t (a INT PRIMARY KEY, b VARCHAR(10))");

  auto tables = prepare(c.get(),
                        "SELECT TABLE_CATALOG, TABLE_SCHEMA, TABLE_NAME, IF(TABLE_TYPE = 'BASE TABLE', 'TABLE', TABLE_TYPE) AS TABLE_TYPE "
                        "FROM information_schema.TABLES WHERE TABLE_SCHEMA = ? AND TABLE_NAME LIKE ? ORDER BY TABLE_NAME");
  ASSERT_TRUE(execute(tables.get(), {std::string("kv_meta"), std::string("%")})) << mysql_stmt_error(tables.get());
  auto rows = fetch(tables.get());
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0][0].text, "def");
  EXPECT_EQ(rows[0][1].text, "kv_meta");
  EXPECT_EQ(rows[0][2].text, "t");
  EXPECT_EQ(rows[0][3].text, "TABLE");

  auto columns = prepare(c.get(),
                         "SELECT COLUMN_NAME, UCASE(SUBSTRING(COLUMN_TYPE, 1, IF(LOCATE('(', COLUMN_TYPE) > 0, LOCATE('(', COLUMN_TYPE) - 1, "
                         "LENGTH(COLUMN_TYPE)))) AS TYPE_NAME, IF(STRCMP(DATA_TYPE, 'varchar') = 0, CHARACTER_MAXIMUM_LENGTH, NUMERIC_PRECISION) "
                         "AS COLUMN_SIZE, IF(IS_NULLABLE = 'NO', 0, 1) AS NULLABLE, ORDINAL_POSITION, IS_NULLABLE FROM information_schema.COLUMNS "
                         "WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? ORDER BY ORDINAL_POSITION");
  ASSERT_TRUE(execute(columns.get(), {std::string("kv_meta"), std::string("t")})) << mysql_stmt_error(columns.get());
  rows = fetch(columns.get());
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0][0].text, "a");
  EXPECT_EQ(rows[0][1].text, "INT");
  EXPECT_EQ(rows[0][2].integer, 10);
  EXPECT_EQ(rows[0][3].integer, 0);
  EXPECT_EQ(rows[0][4].integer, 1);
  EXPECT_EQ(rows[0][5].text, "NO");
  EXPECT_EQ(rows[1][0].text, "b");
  EXPECT_EQ(rows[1][1].text, "VARCHAR");
  EXPECT_EQ(rows[1][2].integer, 10);
  EXPECT_EQ(rows[1][3].integer, 1);
  EXPECT_EQ(rows[1][4].integer, 2);
  EXPECT_EQ(rows[1][5].text, "YES");
}

// A negative LIMIT bound through COM_STMT_EXECUTE: 1690, as MySQL 8.4.13
// answers it (observed through mysql-connector-python).
TEST_F(MysqlClient, ANegativeLimitParameterIsOutOfRange) {
  auto c = connect();
  ASSERT_TRUE(c);
  auto select = prepare(c.get(), "SELECT 1 LIMIT ?");
  EXPECT_FALSE(execute(select.get(), {int32_t{-1}}));
  const auto [code, state, message] = refusal_of(select.get());
  EXPECT_EQ(code, 1690u) << message;
  EXPECT_EQ(state, "22003");
  EXPECT_EQ(message, "signed integer value is out of range in 'mysqld_stmt_execute'");
  ASSERT_TRUE(execute(select.get(), {int32_t{1}})) << mysql_stmt_error(select.get());
  EXPECT_EQ(fetch(select.get()).size(), 1u);
}

// A statement of 16 MiB or more comes in fragments of 16 MiB - 1 bytes, the
// last shorter (manual, "Sending More Than 16Mb"); under max_allowed_packet
// (64 MiB) it is one statement.
TEST_F(MysqlClient, AStatementPast16MiBArrivesInFragments) {
  auto c = connect();
  ASSERT_TRUE(c);
  const std::string text(17 * 1024 * 1024, 'a');
  EXPECT_EQ(single_int(c.get(), "SELECT LENGTH('" + text + "')"), static_cast<int64_t>(text.size()));
  EXPECT_EQ(single_int(c.get(), "SELECT 1"), 1);
}

// A peer that connects and goes without a word ends its connection; the node
// serves the next.
TEST_F(MysqlClient, APeerThatHangsUpEndsOnlyItsConnection) {
  {
    boost::asio::io_context io;
    boost::asio::ip::tcp::socket socket(io);
    socket.connect({boost::asio::ip::make_address("127.0.0.1"), port()});
    std::array<char, 4> header{};
    boost::asio::read(socket, boost::asio::buffer(header));
    socket.close();
  }
  auto c = connect();
  ASSERT_TRUE(c);
  EXPECT_EQ(single_int(c.get(), "SELECT 1"), 1);
}

// A client that offers ML-KEM agrees the Suite's post-quantum group first
// (the maintainer's post-quantum order).
TEST_F(MysqlClient, AClientOfferingMlKemAgreesThePostQuantumGroup) {
  EXPECT_STRCASEEQ(agreed_group(port(), "X25519MLKEM768:X25519").c_str(), "X25519MLKEM768");
}

// So does one that lists ML-KEM but sends only an X25519 key share, as a client
// saving bytes in its first message may: the node asks it for the hybrid's
// share, and does not settle for the one it was sent.
TEST_F(MysqlClient, AClientSendingOnlyAClassicalShareIsAskedForThePostQuantumOne) {
  EXPECT_STRCASEEQ(agreed_group(port(), "X25519:X25519MLKEM768").c_str(), "X25519MLKEM768");
  EXPECT_EQ(log().count(dannan::status::LogLevel::warn, "mysql.groups"), 0u) << log().text();
}

// Today's MySQL clients offer only classical groups: they are served, each
// handshake WARNed under mysql.groups (the maintainer, 2026-12-22: admitted,
// WARNed, refusable), and the test's ECDSA certificate under
// mysql.certificate.
TEST_F(MysqlClient, AClassicalClientIsServedAndWarned) {
  EXPECT_STRCASEEQ(agreed_group(port(), "X25519").c_str(), "X25519");
  EXPECT_EQ(log().count(dannan::status::LogLevel::warn, "mysql.groups"), 1u) << log().text();
  EXPECT_EQ(log().count(dannan::status::LogLevel::warn, "mysql.certificate"), 1u) << log().text();
}

// With mysql.groups refused the node serves post-quantum key exchange only.
class MysqlClientGroupsRefused : public MysqlClient {
 protected:
  void adjust(NodeSettings& settings) override { settings.classical_groups.refuse = true; }
};

TEST_F(MysqlClientGroupsRefused, AClassicalClientIsRefusedAndAPostQuantumOneServed) {
  EXPECT_EQ(agreed_group(port(), "X25519:secp256r1"), "");
  EXPECT_STRCASEEQ(agreed_group(port(), "X25519MLKEM768").c_str(), "X25519MLKEM768");
}

// The stack takes no RSA: a node given an RSA certificate does not start.
TEST(MysqlNode, AnRsaCertificateIsRefusedAtStart) {
  dannan::test::TempDir dir;
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(EVP_RSA_gen(3072), EVP_PKEY_free);
  ASSERT_TRUE(key);
  std::unique_ptr<X509, decltype(&X509_free)> certificate(X509_new(), X509_free);
  ASN1_INTEGER_set(X509_get_serialNumber(certificate.get()), 1);
  X509_gmtime_adj(X509_getm_notBefore(certificate.get()), -60);
  X509_gmtime_adj(X509_getm_notAfter(certificate.get()), 3600);
  X509_set_pubkey(certificate.get(), key.get());
  X509_NAME_add_entry_by_txt(X509_get_subject_name(certificate.get()), "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("rsa"), -1, -1, 0);
  X509_set_issuer_name(certificate.get(), X509_get_subject_name(certificate.get()));
  ASSERT_GT(X509_sign(certificate.get(), key.get(), EVP_sha256()), 0);
  const auto pem = [](auto write) {
    std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()), BIO_free);
    write(bio.get());
    char* data = nullptr;
    const long size = BIO_get_mem_data(bio.get(), &data);
    return std::string(data, static_cast<size_t>(size));
  };
  write(dir.path() / "rsa.crt", pem([&](BIO* b) { PEM_write_bio_X509(b, certificate.get()); }));
  write(dir.path() / "rsa.key", pem([&](BIO* b) { PEM_write_bio_PrivateKey(b, key.get(), nullptr, nullptr, 0, nullptr, nullptr); }));

  NodeSettings settings;
  settings.host = "127.0.0.1";
  settings.port = 0;
  settings.certificate = (dir.path() / "rsa.crt").string();
  settings.key = (dir.path() / "rsa.key").string();
  settings.ack_level = "ephemeral";
  const std::string text(password);
  settings.users = {"root:" + make_credential({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, cheap())};
  settings.classical_groups = {"mysql.groups", "a classical key exchange group"};
  settings.classical_certificate = {"mysql.certificate", "a classical certificate"};
  const dannan::contract::SteadyTimeSource time;
  const dannan::contract::SystemWallClock clock;
  const dannan::crypto::openssl::StandardSuite suite;
  EXPECT_THROW(Node(settings, time, clock, suite.suite().entropy, suite.suite().tls,
                    dannan::status::ScopedLogger(std::make_shared<dannan::test::RecordingSink>(), "mysql")),
               std::runtime_error);
}

// A transaction rolled back leaves nothing behind (manual, "START
// TRANSACTION, COMMIT, and ROLLBACK Statements").
TEST_F(MysqlClient, ARolledBackTransactionLeavesNothing) {
  auto c = connect();
  ASSERT_TRUE(c);
  run(c.get(), "CREATE DATABASE kv_txn");
  ASSERT_EQ(mysql_select_db(c.get(), "kv_txn"), 0) << mysql_error(c.get());
  run(c.get(), "CREATE TABLE t (a INT PRIMARY KEY)");
  ASSERT_EQ(mysql_autocommit(c.get(), 0), 0) << mysql_error(c.get());
  run(c.get(), "INSERT INTO t VALUES (1)");
  ASSERT_EQ(mysql_rollback(c.get()), 0) << mysql_error(c.get());
  ASSERT_EQ(mysql_autocommit(c.get(), 1), 0) << mysql_error(c.get());
  EXPECT_EQ(single_int(c.get(), "SELECT COUNT(*) FROM t"), 0);
}

// The system's clock, which once told to holds the ranges' thread where it
// reads it: whichever thread is not one of those let through.
class HeldClock final : public dannan::contract::WallClock {
 public:
  ~HeldClock() override {
    if (_releasing.joinable()) _releasing.join();
  }
  void hold(std::vector<std::thread::id> through) {
    const std::lock_guard lock(_mutex);
    _through = std::move(through);
    _holding = true;
  }
  void wait_until_held() const {
    std::unique_lock lock(_mutex);
    _changed.wait(lock, [this] { return _held; });
  }
  void release_after(std::chrono::milliseconds wait) {
    _releasing = std::thread([this, wait] {
      std::this_thread::sleep_for(wait);
      const std::lock_guard lock(_mutex);
      _holding = false;
      _changed.notify_all();
    });
  }
  uint64_t unix_ms() const noexcept override {
    std::unique_lock lock(_mutex);
    if (_holding && std::find(_through.begin(), _through.end(), std::this_thread::get_id()) == _through.end()) {
      _held = true;
      _changed.notify_all();
      _changed.wait(lock, [this] { return !_holding; });
    }
    return _system.unix_ms();
  }

 private:
  const dannan::contract::SystemWallClock _system;
  mutable std::mutex _mutex;
  mutable std::condition_variable _changed;
  std::vector<std::thread::id> _through;
  bool _holding = false;
  mutable bool _held = false;
  std::thread _releasing;
};

class MysqlClientNodeGoes : public MysqlClient {
 protected:
  const dannan::contract::WallClock& clock() const override { return held; }
  // Long enough for ~Node to have stopped the ranges' io context. Were it not,
  // the commit queued would be made, and the test would have shown nothing.
  void going() override { held.release_after(std::chrono::milliseconds(250)); }

  HeldClock held;
};

// A commit still queued for the ranges when the node goes lets go of its
// client's connection while what the connection refers to is there. What it
// would touch otherwise is freed memory, which AddressSanitizer sees.
TEST_F(MysqlClientNodeGoes, ACommitStillQueuedLetsGoOfItsClientFirst) {
  auto first = connect();
  auto second = connect();
  auto looking = connect();
  ASSERT_TRUE(first && second && looking);
  run(first.get(), "CREATE DATABASE kv_goes");
  for (auto* c : {first.get(), second.get(), looking.get()}) ASSERT_EQ(mysql_select_db(c, "kv_goes"), 0) << mysql_error(c);
  run(first.get(), "CREATE TABLE t (a INT PRIMARY KEY)");
  held.hold({serving()[0].get_id(), serving()[1].get_id(), std::this_thread::get_id()});
  const auto insert = [](MYSQL* c, const char* text) { return std::thread([c, text] { mysql_query(c, text); }); };
  auto one = insert(first.get(), "INSERT INTO t VALUES (1)");
  held.wait_until_held();
  auto two = insert(second.get(), "INSERT INTO t VALUES (2)");
  // The row is locked by the step that also queues its commit.
  while (mysql_query(looking.get(), "SELECT a FROM t WHERE a = 2 FOR UPDATE NOWAIT") == 0) mysql_free_result(mysql_store_result(looking.get()));
  EXPECT_EQ(mysql_errno(looking.get()), 3572u) << mysql_error(looking.get());
  TearDown();
  one.join();
  two.join();
}

class MysqlClientTimeStands : public MysqlClient {
 protected:
  const dannan::contract::TimeSource& time() const override { return stepped; }
  // A step around a finding in Dannan (agree/agreement.cpp, Run::arm_watch: a
  // schedule that cannot be cancelled): an agreement's wait for its deadline
  // outlasts it, and this clock holds its waits itself, so they are made to
  // pass while the io contexts they name are there. LedgerCommits' deadline is
  // left the same way. To be taken out once neither is.
  void going() override { stepped.advance(std::chrono::hours(1)); }

  dannan::test::SteppedTime stepped;
};

// Opening the storage may leave its io context nothing to wait for: a wait on
// a clock that says when it moves arms no timer. The context has then stopped,
// and commits are served only if it is started again.
TEST_F(MysqlClientTimeStands, ACommitIsServedThoughTheOpeningLeftNothingWaiting) {
  auto c = connect();
  ASSERT_TRUE(c);
  int answer = -1;
  std::atomic<bool> answered{false};
  std::thread client([&] {
    answer = mysql_query(c.get(), "CREATE DATABASE kv_stands");
    answered = true;
    stepped.nudge();
  });
  // Time moves only here, for the waits a commit makes on its way.
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (!answered && std::chrono::steady_clock::now() < until) {
    const auto seen = stepped.watched();
    stepped.advance(std::chrono::milliseconds(10));
    stepped.await_watched_or(seen + 1, [&] { return answered.load(); }, std::chrono::milliseconds(100));
  }
  EXPECT_TRUE(answered);
  // Unanswered, it is let go of here.
  TearDown();
  client.join();
  EXPECT_EQ(answer, 0) << mysql_error(c.get());
}

// A client idle in a transaction when the node goes: its rollback lets go of a
// lock another client waits for, whose connection may be gone already. Freed
// memory again, for AddressSanitizer to see.
TEST_F(MysqlClient, ANodeGoesWithATransactionOpenAndAnotherWaitingForIt) {
  auto idle = connect();
  auto waiting = connect();
  ASSERT_TRUE(idle && waiting);
  run(idle.get(), "CREATE DATABASE kv_idle");
  for (auto* c : {idle.get(), waiting.get()}) ASSERT_EQ(mysql_select_db(c, "kv_idle"), 0) << mysql_error(c);
  run(idle.get(), "CREATE TABLE t (a INT PRIMARY KEY)");
  run(idle.get(), "BEGIN");
  run(idle.get(), "INSERT INTO t VALUES (1)");
  int answer = 0;
  std::thread insert([&] { answer = mysql_query(waiting.get(), "INSERT INTO t VALUES (1)"); });
  // Long enough for the wait to have begun; were it not, less would be shown.
  std::this_thread::sleep_for(std::chrono::milliseconds(250));
  TearDown();
  insert.join();
  EXPECT_NE(answer, 0);
}

// ER_NO_SUCH_TABLE, 1146, SQLSTATE 42S02; the connection stays usable.
TEST_F(MysqlClient, AnUnknownTableIsAnErrorAndTheConnectionGoesOn) {
  auto c = connect();
  ASSERT_TRUE(c);
  run(c.get(), "CREATE DATABASE kv_err");
  ASSERT_EQ(mysql_select_db(c.get(), "kv_err"), 0) << mysql_error(c.get());
  EXPECT_NE(mysql_query(c.get(), "SELECT * FROM missing"), 0);
  const auto [code, state, message] = refusal_of(c.get());
  EXPECT_EQ(code, 1146u) << message;
  EXPECT_EQ(state, "42S02");
  EXPECT_EQ(message, "Table 'kv_err.missing' doesn't exist");
  EXPECT_EQ(single_int(c.get(), "SELECT 7"), 7);
}

}  // namespace
}  // namespace kvasir::server
