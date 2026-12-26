//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// A connection end to end over a fake transport: the greeting, SSLRequest,
// the TLS upgrade, the response, the full path with its password checked away
// from the connection, the command phase. MySQL 8.4 manual, "Connection
// Phase" and "Command Phase"; the exact-read contract is Dannan's for
// start_tls_unanswered (anything read past the SSLRequest is lost to the TLS
// handshake), and the design's (TLS before authentication).

#include <gtest/gtest.h>

#include <algorithm>
#include <boost/asio/io_context.hpp>
#include <boost/asio/post.hpp>
#include <chrono>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "dannan/crypto/openssl/adapters.h"
#include "dannan/listen/backoff.h"
#include "dannan/test/fixtures/stepped_time.h"
#include "kvasir/protocol/caching_sha2.h"
#include "kvasir/protocol/messages.h"
#include "kvasir/server/connection.h"
#include "kvasir/test/counting_ids.h"
#include "kvasir/test/driven_session.h"
#include "kvasir/test/forgotten.h"

namespace kvasir::server {
namespace {

using protocol::Bytes;
using protocol::Packet;
using protocol::Reader;
using protocol::Writer;
namespace capability = protocol::capability;
namespace sha2 = protocol::caching_sha2;

const exec::VariableRegistry& registry() {
  static const exec::VariableRegistry r("ephemeral", "8.4.13-kvasir", "Kvasir - The Distributed Relational Database (in memory, not durable)");
  return r;
}

// Bytes in, bytes out, on an io_context: every completion posted.
class FakeTransport : public Transport {
 public:
  explicit FakeTransport(boost::asio::io_context& io) : _io(io) {}

  void read_some(std::span<uint8_t> buffer, std::function<void(std::optional<size_t>)> done) override {
    largest_read = std::max(largest_read, buffer.size());
    _pending = Read{buffer, std::move(done)};
    deliver();
  }
  void send(std::string bytes) override { sent.insert(sent.end(), bytes.begin(), bytes.end()); }
  void start_tls(std::function<void(std::string)> done) override {
    ++tls_started;
    unread_at_tls = inbound.size();
    boost::asio::post(_io, [done = std::move(done), this] { done(tls_fails ? "handshake failed" : ""); });
  }
  // As Dannan's stream does, a read pending when the stream closes ends.
  void close() override {
    closed = true;
    hang_up();
  }
  void abort() override {
    aborted = true;
    hang_up();
  }
  std::string peer_host() const override { return "10.0.0.1"; }
  bool tls_available() const override { return true; }

  void push(const Bytes& bytes) {
    inbound.insert(inbound.end(), bytes.begin(), bytes.end());
    deliver();
  }
  void hang_up() {
    hung_up = true;
    deliver();
  }
  // As when the io context goes: the read pending is let go of, never answered.
  void drop() { _pending.reset(); }

  std::deque<uint8_t> inbound;
  Bytes sent;
  size_t largest_read = 0;
  int tls_started = 0;
  size_t unread_at_tls = 0;
  bool tls_fails = false;
  bool closed = false;
  bool aborted = false;
  bool hung_up = false;

 private:
  struct Read {
    std::span<uint8_t> buffer;
    std::function<void(std::optional<size_t>)> done;
  };
  void deliver() {
    if (!_pending || (inbound.empty() && !hung_up)) return;
    auto read = std::move(*_pending);
    _pending.reset();
    if (inbound.empty()) {
      boost::asio::post(_io, [done = std::move(read.done)] { done(std::nullopt); });
      return;
    }
    const size_t n = std::min(read.buffer.size(), inbound.size());
    std::copy_n(inbound.begin(), n, read.buffer.begin());
    inbound.erase(inbound.begin(), inbound.begin() + static_cast<std::ptrdiff_t>(n));
    boost::asio::post(_io, [done = std::move(read.done), n] { done(n); });
  }

  boost::asio::io_context& _io;
  std::optional<Read> _pending;
};

// Holds each check until the test answers it.
class FakeChecker : public PasswordChecker {
 public:
  void check(std::string user, dannan::identity::Secret password, boost::asio::any_io_executor executor, std::function<void(bool)> done) override {
    asked.push_back({user, std::string(password.reveal().begin(), password.reveal().end())});
    _executor = executor;
    _done = std::move(done);
  }
  void answer(bool matches) {
    boost::asio::post(_executor, [done = std::move(_done), matches] { done(matches); });
  }
  std::vector<std::pair<std::string, std::string>> asked;

 private:
  boost::asio::any_io_executor _executor;
  std::function<void(bool)> _done;
};

// Commits at once on the store, or, on `hold`, when the test says how it ended.
class FakeCommits : public txn::Commits {
 public:
  explicit FakeCommits(txn::Store& rows) : _rows(rows) {}
  void commit(std::unique_ptr<txn::Transaction> transaction, boost::asio::any_io_executor executor, Done done) override {
    EXPECT_FALSE(_done);
    _transaction = std::move(transaction);
    _executor = executor;
    _done = std::move(done);
    if (!hold) decide(Answer::committed);
  }
  void decide(Answer answer, const std::string& why = {}) {
    ASSERT_TRUE(_done);
    if (answer == Answer::committed)
      EXPECT_TRUE(_rows.commit(*_transaction));
    else
      _rows.rollback(*_transaction);
    boost::asio::post(_executor, [done = std::exchange(_done, nullptr), answer, why] { done(answer, why); });
  }
  bool hold = false;

 private:
  txn::Store& _rows;
  std::unique_ptr<txn::Transaction> _transaction;
  boost::asio::any_io_executor _executor;
  Done _done;
};

// Answers when the test says.
class FakeTables : public txn::Tables {
 public:
  void read(txn::TableId table, boost::asio::any_io_executor executor, Done done) override {
    asked.push_back(table);
    _executor = executor;
    _done = std::move(done);
  }
  void answer(Answer answer, const std::string& why = {}) {
    ASSERT_TRUE(_done);
    boost::asio::post(_executor, [done = std::exchange(_done, nullptr), answer, why] { done(answer, why); });
  }
  std::vector<txn::TableId> asked;

 private:
  boost::asio::any_io_executor _executor;
  Done _done;
};

Bytes framed(const Bytes& payload, uint8_t sequence) {
  Bytes out;
  protocol::frame(payload, sequence, out);
  return out;
}

inline constexpr uint32_t client_flags = capability::protocol_41 | capability::secure_connection | capability::plugin_auth |
                                         capability::plugin_auth_lenenc_client_data | capability::deprecate_eof | capability::ssl | capability::transactions;

Bytes ssl_request() {
  Writer w;
  w.u32(client_flags);
  w.u32(16 * 1024 * 1024);
  w.u8(255);
  w.zeros(23);
  return w.take();
}

Bytes response(const std::array<uint8_t, protocol::nonce_size>& nonce, const std::string& password) {
  const auto scramble = sha2::scramble({reinterpret_cast<const uint8_t*>(password.data()), password.size()}, nonce);
  Writer w;
  w.u32(client_flags);
  w.u32(16 * 1024 * 1024);
  w.u8(255);
  w.zeros(23);
  w.nul_string("root");
  w.lenenc(scramble.size());
  w.raw(scramble);
  w.nul_string(std::string(sha2::plugin_name));
  return w.take();
}

// The response with CLIENT_CONNECT_WITH_DB and a database.
Bytes response_with_database(const std::array<uint8_t, protocol::nonce_size>& nonce, const std::string& password, const std::string& database) {
  const auto scramble = sha2::scramble({reinterpret_cast<const uint8_t*>(password.data()), password.size()}, nonce);
  Writer w;
  w.u32(client_flags | capability::connect_with_db);
  w.u32(16 * 1024 * 1024);
  w.u8(255);
  w.zeros(23);
  w.nul_string("root");
  w.lenenc(scramble.size());
  w.raw(scramble);
  w.nul_string(database);
  w.nul_string(std::string(sha2::plugin_name));
  return w.take();
}

Bytes query(const std::string& sql) {
  Bytes out{command::query};
  out.insert(out.end(), sql.begin(), sql.end());
  return out;
}

std::vector<Packet> packets(const Bytes& bytes) {
  protocol::PacketReader reader;
  reader.feed(bytes);
  std::vector<Packet> out;
  while (auto p = reader.next()) out.push_back(std::move(*p));
  return out;
}

struct Bed {
  boost::asio::io_context io;
  std::shared_ptr<FakeTransport> transport = std::make_shared<FakeTransport>(io);
  txn::Store rows;
  catalog::Catalog node{rows, test::counting_ids()};
  FakeCommits commits{rows};
  FakeTables tables;
  dannan::test::SteppedTime time;
  dannan::test::SteppedWall clock;
  dannan::crypto::openssl::SystemEntropy entropy;
  VerifierCache verifiers;
  FakeChecker checker;
  dannan::listen::Backoff principals{{5, std::chrono::seconds(1), std::chrono::minutes(15), std::chrono::hours(1)}};
  dannan::listen::Backoff sources{{20, std::chrono::seconds(1), std::chrono::minutes(15), std::chrono::hours(1)}};
  SignInBackoff backoff{principals, sources, time};
  NodeStatistics statistics{time};
  std::shared_ptr<Connection> connection;

  explicit Bed(const exec::VariableRegistry& variables = registry()) {
    ConnectionSettings settings;
    settings.server_version = "8.4.13-kvasir";
    settings.connection_id = 7;
    connection =
        std::make_shared<Connection>(transport, io.get_executor(), settings,
                                     NodeServices{variables, node, rows, commits, tables, verifiers, checker, backoff, statistics, time, clock, entropy});
    connection->start();
    run();
  }
  // The client goes, so the read it left pending ends and nothing holds the
  // connection.
  ~Bed() {
    transport->hang_up();
    run();
  }
  void run() {
    io.restart();
    io.poll();
  }
  // The nonce from the greeting the connection sent.
  std::array<uint8_t, protocol::nonce_size> nonce() {
    const auto greeting = packets(transport->sent).at(0);
    Reader r(greeting.payload);
    r.u8();
    r.nul_string(64);
    r.u32();
    std::array<uint8_t, protocol::nonce_size> n{};
    const auto first = r.view(8);
    std::copy(first.begin(), first.end(), n.begin());
    r.skip(1 + 2 + 1 + 2 + 2 + 1 + 10);
    const auto second = r.view(12);
    std::copy(second.begin(), second.end(), n.begin() + 8);
    return n;
  }
  // Through TLS and the response, up to the full path's password request.
  void through_tls(const std::string& password) {
    transport->push(framed(ssl_request(), 1));
    run();
    transport->push(framed(response(nonce(), password), 2));
    run();
  }
  std::vector<Packet> sent_after(size_t skip) {
    auto all = packets(transport->sent);
    return {all.begin() + static_cast<std::ptrdiff_t>(std::min(skip, all.size())), all.end()};
  }
};

TEST(ServerConnection, TheGreetingComesFirst) {
  Bed bed;
  const auto sent = packets(bed.transport->sent);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 10);
  EXPECT_FALSE(bed.connection->signed_in());
}

TEST(ServerConnection, NothingPastTheSslRequestIsReadBeforeTls) {
  Bed bed;
  Bytes bytes = framed(ssl_request(), 1);
  const std::string hello = "\x16\x03\x01 a TLS ClientHello";
  bytes.insert(bytes.end(), hello.begin(), hello.end());
  bed.transport->push(bytes);
  bed.run();
  EXPECT_EQ(bed.transport->tls_started, 1);
  // The ClientHello is still the transport's, for the handshake.
  EXPECT_EQ(bed.transport->unread_at_tls, hello.size());
}

TEST(ServerConnection, TheFullPathSignsInAndServesQueries) {
  Bed bed;
  bed.through_tls("secret");
  auto sent = bed.sent_after(1);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload, (Bytes{0x01, sha2::perform_full_authentication}));

  const std::string password("secret\0", 7);
  bed.transport->push(framed(Bytes(password.begin(), password.end()), 4));
  bed.run();
  ASSERT_EQ(bed.checker.asked.size(), 1u);
  EXPECT_EQ(bed.checker.asked[0].first, "root");
  EXPECT_EQ(bed.checker.asked[0].second, "secret");
  EXPECT_FALSE(bed.connection->signed_in());

  bed.checker.answer(true);
  bed.run();
  EXPECT_TRUE(bed.connection->signed_in());
  sent = bed.sent_after(2);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 0x00);

  bed.transport->push(framed(query("select @@version_comment limit 1"), 0));
  bed.run();
  sent = bed.sent_after(3);
  ASSERT_EQ(sent.size(), 4u);
  Reader row(sent[2].payload);
  EXPECT_EQ(row.lenenc_string(256), "Kvasir - The Distributed Relational Database (in memory, not durable)");

  bed.transport->push(framed(Bytes{command::quit}, 0));
  bed.run();
  EXPECT_TRUE(bed.transport->closed);
  EXPECT_TRUE(bed.connection->finished());
}

// A command packet with no payload is complete on its header: it is answered
// 1047 "Unknown command" (08S01) and the connection goes on (observed on
// MySQL 8.4.13, four zero bytes written after a PyMySQL sign-in).
TEST(ServerConnection, AnEmptyCommandPacketIsUnknownAndTheConnectionGoesOn) {
  Bed bed;
  bed.through_tls("secret");
  const std::string password("secret\0", 7);
  bed.transport->push(framed(Bytes(password.begin(), password.end()), 4));
  bed.run();
  bed.checker.answer(true);
  bed.run();
  ASSERT_TRUE(bed.connection->signed_in());

  bed.transport->push(framed(Bytes{}, 0));
  bed.run();
  auto sent = bed.sent_after(3);
  ASSERT_EQ(sent.size(), 1u);
  Reader err(sent[0].payload);
  EXPECT_EQ(err.u8(), 0xff);
  EXPECT_EQ(err.u16(), 1047);
  EXPECT_EQ(std::string(sent[0].payload.begin() + 3, sent[0].payload.end()), "#08S01Unknown command");
  EXPECT_EQ(sent[0].first_sequence, 1);

  bed.transport->push(framed(query("select @@version_comment limit 1"), 0));
  bed.run();
  EXPECT_EQ(bed.sent_after(4).size(), 4u);
  EXPECT_FALSE(bed.connection->finished());
}

// CLIENT_CONNECT_WITH_DB (Go's and JDBC's DSNs name one): the session starts
// in the database the response names, and one that is not there is refused
// with 1049 in place of the OK, the connection closed (observed on MySQL
// 8.4.13: "ERROR 1049 (42000): Unknown database 'nope'").
TEST(ServerConnection, TheResponsesDatabase) {
  const auto sign_in = [](Bed& bed, const std::string& database) {
    bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
    bed.transport->push(framed(ssl_request(), 1));
    bed.run();
    bed.transport->push(framed(response_with_database(bed.nonce(), "secret", database), 2));
    bed.run();
  };
  {
    Bed bed;
    exec::DrivenSession admin(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
    admin.execute(sql::parse("CREATE DATABASE kv_db").at(0));
    sign_in(bed, "kv_db");
    ASSERT_TRUE(bed.connection->signed_in());
    bed.transport->push(framed(query("SELECT DATABASE()"), 0));
    bed.run();
    const auto sent = bed.sent_after(3);
    ASSERT_EQ(sent.size(), 4u);
    Reader row(sent[2].payload);
    EXPECT_EQ(row.lenenc_string(256), "kv_db");
  }
  Bed bed;
  sign_in(bed, "nope");
  const auto sent = bed.sent_after(1);
  // The fast path's answer, then the refusal where the OK would be.
  ASSERT_EQ(sent.size(), 2u);
  EXPECT_EQ(sent[0].payload, (Bytes{0x01, sha2::fast_auth_success}));
  EXPECT_EQ(sent[1].first_sequence, 4u);
  Reader r(sent[1].payload);
  EXPECT_EQ(r.u8(), 0xff);
  EXPECT_EQ(r.u16(), 1049);
  EXPECT_EQ(r.u8(), '#');
  r.view(5);
  EXPECT_EQ(r.rest_string(256), "Unknown database 'nope'");
  EXPECT_TRUE(bed.transport->closed);
  EXPECT_FALSE(bed.connection->signed_in());
}

// A connection waiting for its client is held by its read alone: a node that
// goes with clients still there leaves none behind (found by LeakSanitizer).
TEST(ServerConnection, AnIdleConnectionGoesWithItsRead) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  std::weak_ptr<Connection> weak = bed.connection;
  bed.connection.reset();
  ASSERT_FALSE(weak.expired());
  bed.transport->drop();
  EXPECT_TRUE(weak.expired());
}

// A statement waiting for another transaction's lock keeps its connection,
// though no read is pending then and the node holds no reference of its own
// (found with the real mysql client: the connection was dropped at once),
// and answers when the lock is let go.
TEST(ServerConnection, AStatementWaitsForALockAndKeepsItsConnection) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  const auto run_other = [&](const std::string& sql) {
    for (const auto& s : sql::parse(sql, other.parser_options())) other.execute(s);
  };
  run_other("CREATE DATABASE d; USE d; CREATE TABLE t (a INT PRIMARY KEY); BEGIN; INSERT INTO t VALUES (1)");
  std::weak_ptr<Connection> weak = bed.connection;
  bed.connection.reset();
  const size_t before = packets(bed.transport->sent).size();
  bed.transport->push(framed(query("INSERT INTO d.t VALUES (1)"), 0));
  bed.run();
  EXPECT_FALSE(weak.expired());
  EXPECT_EQ(packets(bed.transport->sent).size(), before);
  EXPECT_FALSE(bed.transport->closed);
  run_other("COMMIT");
  bed.run();
  const auto sent = bed.sent_after(before);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 0xff);
  EXPECT_EQ(sent[0].payload[1] | (sent[0].payload[2] << 8), 1062);
  bed.connection = weak.lock();
  ASSERT_TRUE(bed.connection);
  // The timeout went with the wait.
  EXPECT_EQ(bed.time.watchers(), 0u);
}

// innodb_lock_wait_timeout (the manual): 50 seconds by default, then 1205,
// "Lock wait timeout exceeded; try restarting transaction", and the
// connection goes on. Measured by the node's time source.
TEST(ServerConnection, ALockWaitIsGivenUpAtItsTimeout) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  const auto run_other = [&](const std::string& sql) {
    for (const auto& s : sql::parse(sql, other.parser_options())) other.execute(s);
  };
  run_other("CREATE DATABASE d; USE d; CREATE TABLE t (a INT PRIMARY KEY); BEGIN; INSERT INTO t VALUES (1)");
  const size_t before = packets(bed.transport->sent).size();
  bed.transport->push(framed(query("INSERT INTO d.t VALUES (1)"), 0));
  bed.run();
  bed.time.advance(std::chrono::milliseconds(49'999));
  bed.run();
  EXPECT_EQ(packets(bed.transport->sent).size(), before);
  bed.time.advance(std::chrono::milliseconds(1));
  bed.run();
  auto sent = bed.sent_after(before);
  ASSERT_EQ(sent.size(), 1u);
  Reader r(sent[0].payload);
  EXPECT_EQ(r.u8(), 0xff);
  EXPECT_EQ(r.u16(), 1205);
  EXPECT_EQ(std::string(sent[0].payload.begin() + 3, sent[0].payload.end()), "#HY000Lock wait timeout exceeded; try restarting transaction");
  EXPECT_FALSE(bed.connection->finished());
  EXPECT_EQ(bed.time.watchers(), 0u);
  bed.transport->push(framed(query("SELECT 1"), 0));
  bed.run();
  EXPECT_EQ(bed.sent_after(before + 1).size(), 4u);
}

// A wake and a timeout can both be posted before either is heard. The wake
// is heard first and the statement waits again, for a lock taken meanwhile:
// the old wait's timeout must not end the new one.
TEST(ServerConnection, AnEndedWaitsTimeoutIsNotTheNextOnes) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  const auto run_other = [&](const std::string& sql) {
    for (const auto& s : sql::parse(sql, other.parser_options())) other.execute(s);
  };
  run_other("CREATE DATABASE d; USE d; CREATE TABLE t (a INT PRIMARY KEY); BEGIN; INSERT INTO t VALUES (1)");
  const size_t before = packets(bed.transport->sent).size();
  bed.transport->push(framed(query("INSERT INTO d.t VALUES (1)"), 0));
  bed.run();
  run_other("ROLLBACK; BEGIN; INSERT INTO t VALUES (1)");
  bed.time.advance(std::chrono::seconds(50));
  bed.run();
  EXPECT_EQ(packets(bed.transport->sent).size(), before);
  EXPECT_EQ(bed.time.watchers(), 1u);
  run_other("ROLLBACK");
  bed.run();
  const auto sent = bed.sent_after(before);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 0x00);
}

TEST(ServerConnection, TheFastPathNeedsNoCheck) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  EXPECT_TRUE(bed.connection->signed_in());
  EXPECT_TRUE(bed.checker.asked.empty());
  const auto sent = bed.sent_after(1);
  ASSERT_EQ(sent.size(), 2u);
  EXPECT_EQ(sent[0].payload, (Bytes{0x01, sha2::fast_auth_success}));
}

TEST(ServerConnection, AWrongPasswordIsDeniedAndClosed) {
  Bed bed;
  bed.through_tls("guess");
  const std::string password("guess\0", 6);
  bed.transport->push(framed(Bytes(password.begin(), password.end()), 4));
  bed.run();
  bed.checker.answer(false);
  bed.run();
  const auto sent = bed.sent_after(2);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 0xff);
  EXPECT_TRUE(bed.transport->closed);
  EXPECT_FALSE(bed.connection->signed_in());
}

TEST(ServerConnection, APlaintextClientIsRefused) {
  Bed bed;
  Writer w;
  w.u32(client_flags & ~capability::ssl);
  w.u32(16 * 1024 * 1024);
  w.u8(255);
  w.zeros(23);
  w.nul_string("root");
  w.lenenc(0);
  w.nul_string(std::string(sha2::plugin_name));
  bed.transport->push(framed(w.take(), 1));
  bed.run();
  const auto sent = bed.sent_after(1);
  ASSERT_EQ(sent.size(), 1u);
  Reader r(sent[0].payload);
  EXPECT_EQ(r.u8(), 0xff);
  EXPECT_EQ(r.u16(), er_secure_transport_required);
  EXPECT_TRUE(bed.transport->closed);
  EXPECT_EQ(bed.transport->tls_started, 0);
}

TEST(ServerConnection, AFailedHandshakeEndsTheConnection) {
  Bed bed;
  bed.transport->tls_fails = true;
  bed.transport->push(framed(ssl_request(), 1));
  bed.run();
  EXPECT_TRUE(bed.transport->aborted);
  EXPECT_TRUE(bed.connection->finished());
}

TEST(ServerConnection, ALargePacketBeforeSignInIsRefusedUnread) {
  Bed bed;
  // A header naming a 1 MiB payload, before anyone has signed in.
  bed.transport->push(Bytes{0x00, 0x00, 0x10, 0x01});
  bed.run();
  const auto sent = bed.sent_after(1);
  ASSERT_EQ(sent.size(), 1u);
  Reader r(sent[0].payload);
  EXPECT_EQ(r.u8(), 0xff);
  EXPECT_EQ(r.u16(), protocol::er_net_packet_too_large);
  EXPECT_TRUE(bed.transport->closed);
  EXPECT_LE(bed.transport->largest_read, 4u);
}

// max_allowed_packet, the node's: a command's payload one byte under it is
// taken, and one of exactly it is refused with 1153 (08S01) and the connection
// closed (observed on MySQL 8.4.13, 2026-12-23).
TEST(ServerConnection, ASignedInPayloadIsUnderTheNodesMaxAllowedPacket) {
  const exec::VariableRegistry small("ephemeral", "8.4.13-kvasir", "Kvasir", 2048);
  Bed bed(small);
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  const auto padded = [](size_t payload) {
    std::string sql = "SELECT 1";
    sql.resize(payload - 1, ' ');
    return query(sql);
  };
  bed.transport->push(framed(padded(2047), 0));
  bed.run();
  EXPECT_EQ(bed.sent_after(3).size(), 4u);
  EXPECT_FALSE(bed.transport->closed);

  bed.transport->push(framed(padded(2048), 0));
  bed.run();
  const auto sent = bed.sent_after(7);
  ASSERT_EQ(sent.size(), 1u);
  Reader r(sent[0].payload);
  EXPECT_EQ(r.u8(), 0xff);
  EXPECT_EQ(r.u16(), protocol::er_net_packet_too_large);
  EXPECT_EQ(std::string(sent[0].payload.begin() + 3, sent[0].payload.begin() + 9), "#08S01");
  EXPECT_TRUE(bed.transport->closed);
}

TEST(ServerConnection, AClientThatGoesIsFinished) {
  Bed bed;
  bed.transport->hang_up();
  bed.run();
  EXPECT_TRUE(bed.connection->finished());
  EXPECT_TRUE(bed.transport->aborted);
}

// Found by LeakSanitizer on hosted CI: a connection whose client went while it
// waited for a packet kept itself alive through its own pending continuation.
TEST(ServerConnection, AConnectionIsFreedWhenItsClientGoes) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  std::weak_ptr<Connection> watch = bed.connection;
  bed.transport->hang_up();
  bed.run();
  bed.connection.reset();
  EXPECT_TRUE(watch.expired());
}

TEST(ServerConnection, PacketsSplitAcrossReadsAreJoined) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.transport->push(framed(ssl_request(), 1));
  bed.run();
  const auto bytes = framed(response(bed.nonce(), "secret"), 2);
  for (const uint8_t b : bytes) {
    bed.transport->push(Bytes{b});
    bed.run();
  }
  EXPECT_TRUE(bed.connection->signed_in());
}

// A write is answered when its commit is decided. The commit keeps the
// connection meanwhile, and reads nothing more from it.
TEST(ServerConnection, AStatementIsAnsweredWhenItsCommitIsDecided) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  for (const auto& s : sql::parse("CREATE DATABASE d; CREATE TABLE d.t (a INT PRIMARY KEY)", other.parser_options())) other.execute(s);
  bed.commits.hold = true;
  std::weak_ptr<Connection> weak = bed.connection;
  bed.connection.reset();
  const size_t before = packets(bed.transport->sent).size();
  bed.transport->push(framed(query("INSERT INTO d.t VALUES (1)"), 0));
  bed.run();
  bed.transport->push(framed(query("SELECT a FROM d.t"), 0));
  bed.run();
  EXPECT_FALSE(weak.expired());
  EXPECT_EQ(packets(bed.transport->sent).size(), before);
  bed.commits.decide(txn::Commits::Answer::committed);
  bed.run();
  const auto sent = bed.sent_after(before);
  // The INSERT's OK, then the SELECT's one row.
  ASSERT_EQ(sent.size(), 5u);
  EXPECT_EQ(sent[0].payload[0], 0x00);
  EXPECT_EQ(sent[0].payload[1], 1u);
  bed.connection = weak.lock();
  EXPECT_TRUE(bed.connection);
}

TEST(ServerConnection, AStatementTheClusterDidNotCommitIsAnsweredWithTheReason) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  for (const auto& s : sql::parse("CREATE DATABASE d; CREATE TABLE d.t (a INT PRIMARY KEY)", other.parser_options())) other.execute(s);
  bed.commits.hold = true;
  const size_t before = packets(bed.transport->sent).size();
  bed.transport->push(framed(query("INSERT INTO d.t VALUES (1)"), 0));
  bed.run();
  bed.commits.decide(txn::Commits::Answer::unavailable, "no majority");
  bed.run();
  const auto sent = bed.sent_after(before);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 0xff);
  const std::string text(sent[0].payload.begin(), sent[0].payload.end());
  EXPECT_NE(text.find("(no majority)"), std::string::npos) << text;
}

// A client that leaves in the middle of its commit does not stop it, and
// strands no lock.
TEST(ServerConnection, AClientThatLeavesInItsCommitStrandsNoLock) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  const auto run_other = [&](const std::string& sql) {
    uint64_t affected = 0;
    for (const auto& s : sql::parse(sql, other.parser_options())) affected = other.execute(s).affected_rows;
    return affected;
  };
  run_other("CREATE DATABASE d; USE d; CREATE TABLE t (a INT PRIMARY KEY)");
  bed.commits.hold = true;
  std::weak_ptr<Connection> weak = bed.connection;
  bed.connection.reset();
  bed.transport->push(framed(query("INSERT INTO d.t VALUES (1)"), 0));
  bed.run();
  bed.transport->hang_up();
  bed.run();
  EXPECT_FALSE(weak.expired());
  bed.commits.decide(txn::Commits::Answer::committed);
  bed.run();
  EXPECT_TRUE(weak.expired());
  EXPECT_EQ(run_other("DELETE FROM t WHERE a = 1"), 1u);
}

// The statement that needs a table not read yet has it read and is then run; the
// connection reads nothing more meanwhile, and outlives a client that leaves.
TEST(ServerConnection, AStatementHasTheTableItNeedsRead) {
  Bed bed;
  bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
  bed.through_tls("secret");
  ASSERT_TRUE(bed.connection->signed_in());
  exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
  for (const auto& s : sql::parse("CREATE DATABASE d; CREATE TABLE d.t (a INT PRIMARY KEY)", other.parser_options())) other.execute(s);
  const auto id = bed.node.table({"d", "t"})->id;
  bed.rows.drop_table(id);
  bed.rows.mark_unread(id);
  size_t before = packets(bed.transport->sent).size();
  const auto ask = [&] {
    bed.transport->push(framed(query("SELECT a FROM d.t"), 0));
    bed.run();
    EXPECT_EQ(packets(bed.transport->sent).size(), before);
  };
  ask();
  ASSERT_EQ(bed.tables.asked, std::vector<txn::TableId>{id});
  bed.tables.answer(txn::Tables::Answer::unavailable, "no majority");
  bed.run();
  auto sent = bed.sent_after(before);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(sent[0].payload[0], 0xff);
  const std::string text(sent[0].payload.begin(), sent[0].payload.end());
  EXPECT_NE(text.find("(no majority)"), std::string::npos) << text;

  // Asked for anew by the next.
  before = packets(bed.transport->sent).size();
  ask();
  ASSERT_EQ(bed.tables.asked.size(), 2u);
  bed.rows.open_table(id, bed.rows.marking(id).value_or(0), {{id, "k", 7, txn::Row{"5"}, {}}}, {}, {});
  bed.tables.answer(txn::Tables::Answer::read);
  bed.run();
  EXPECT_EQ(bed.sent_after(before).size(), 4u);

  bed.rows.drop_table(id);
  bed.rows.mark_unread(id);
  before = packets(bed.transport->sent).size();
  ask();
  std::weak_ptr<Connection> weak = bed.connection;
  bed.connection.reset();
  bed.transport->hang_up();
  bed.run();
  bed.tables.answer(txn::Tables::Answer::lost);
  bed.run();
  EXPECT_TRUE(weak.expired());
}

// The database a client signs in to is looked for in the catalog. Until that is read
// the client is told nothing, neither an OK that may be wrong nor a refusal.
TEST(ServerConnection, ASignInThatNamesADatabaseWaitsForTheCatalog) {
  enum class Then { read, no_such_database, unavailable, hung_up };
  for (const auto then : {Then::read, Then::no_such_database, Then::unavailable, Then::hung_up}) {
    SCOPED_TRACE(static_cast<int>(then));
    Bed bed;
    bed.verifiers.remember("root", sha2::fast_verifier({reinterpret_cast<const uint8_t*>("secret"), 6}));
    exec::DrivenSession other(registry(), bed.node, bed.rows, bed.clock, exec::SessionInfo{"root", "10.0.0.2", 8});
    for (const auto& s : sql::parse("CREATE DATABASE d", other.parser_options())) other.execute(s);
    test::Forgotten catalog(bed.rows, catalog::catalog_table);
    bed.transport->push(framed(ssl_request(), 1));
    bed.run();
    const auto before = packets(bed.transport->sent).size();
    bed.transport->push(framed(response_with_database(bed.nonce(), "secret", then == Then::no_such_database ? "nowhere" : "d"), 2));
    bed.run();
    ASSERT_EQ(bed.tables.asked, std::vector<txn::TableId>{catalog::catalog_table});
    const auto held = bed.sent_after(before);
    for (const auto& packet : held) {
      EXPECT_NE(packet.payload.at(0), 0x00);
      EXPECT_NE(packet.payload.at(0), 0xff);
    }
    if (then == Then::hung_up) {
      std::weak_ptr<Connection> weak = bed.connection;
      bed.connection.reset();
      bed.transport->hang_up();
      catalog.read_again();
      bed.tables.answer(txn::Tables::Answer::read);
      bed.run();
      EXPECT_TRUE(weak.expired());
      continue;
    }
    if (then == Then::unavailable) {
      bed.tables.answer(txn::Tables::Answer::unavailable, "no majority");
    } else {
      catalog.read_again();
      bed.tables.answer(txn::Tables::Answer::read);
    }
    bed.run();
    const auto sent = bed.sent_after(before);
    // The one packet left, numbered on from what was sent before it.
    ASSERT_EQ(sent.size(), held.size() + 1);
    const auto& last = sent.back();
    EXPECT_EQ(last.first_sequence, held.empty() ? 3u : held.back().last_sequence + 1u);
    if (then == Then::read) {
      EXPECT_EQ(last.payload.at(0), 0x00);
      ASSERT_TRUE(bed.connection->signed_in());
      const auto at = packets(bed.transport->sent).size();
      bed.transport->push(framed(query("SELECT DATABASE()"), 0));
      bed.run();
      EXPECT_EQ(bed.sent_after(at).size(), 4u);
      continue;
    }
    ASSERT_EQ(last.payload.at(0), 0xff);
    EXPECT_EQ(last.payload.at(1) | last.payload.at(2) << 8, then == Then::no_such_database ? 1049 : 1297);
    EXPECT_TRUE(bed.connection->finished());
    EXPECT_FALSE(bed.connection->signed_in());
  }
}

}  // namespace
}  // namespace kvasir::server
