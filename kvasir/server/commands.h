//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "kvasir/exec/session.h"
#include "kvasir/protocol/codec.h"
#include "kvasir/protocol/packet.h"
#include "kvasir/server/statistics.h"

// The command phase, once a client has signed in, as a state machine with no
// I/O like the sign-in: each packet from the client is a command, and each
// step says what to write back and whether to close. A command's packets
// start at sequence 0 and its reply at 1 (the MySQL 8.4 manual, "Command
// Phase").
//
// Commands: COM_QUIT, COM_INIT_DB, COM_QUERY (one statement: Kvasir does not
// offer CLIENT_MULTI_STATEMENTS), COM_STATISTICS, COM_PING,
// COM_RESET_CONNECTION, and the prepared statements' COM_STMT_PREPARE,
// EXECUTE (binary rows; no cursors yet), SEND_LONG_DATA, CLOSE and RESET.
// Column definitions carry no NUM flag, which MySQL's server does not send
// (captured). Any
// other is refused as MySQL refuses one it does not know. Results go as text
// result sets, ended by EOF or, for a client that asked for
// CLIENT_DEPRECATE_EOF, by OK with the EOF header.
namespace kvasir::server {

namespace command {
inline constexpr uint8_t quit = 0x01;
inline constexpr uint8_t init_db = 0x02;
inline constexpr uint8_t query = 0x03;
inline constexpr uint8_t statistics = 0x09;
inline constexpr uint8_t ping = 0x0e;
inline constexpr uint8_t stmt_prepare = 0x16;
inline constexpr uint8_t stmt_execute = 0x17;
inline constexpr uint8_t stmt_send_long_data = 0x18;
inline constexpr uint8_t stmt_close = 0x19;
inline constexpr uint8_t stmt_reset = 0x1a;
inline constexpr uint8_t reset_connection = 0x1f;
}  // namespace command

inline constexpr uint16_t er_unknown_com_error = 1047;

struct CommandStep {
  protocol::Bytes out;
  bool close = false;
  // The statement met another transaction's lock: nothing is sent yet. The
  // caller calls wait(), then resume() once woken, or give_up() after
  // lock_wait_timeout(); no other packet is read meanwhile.
  bool waiting = false;
  // It waits for its commit to be decided instead, `waiting` being set too: the
  // caller commits take_commit() and gives commit_answered() the answer. There
  // is no giving up: the commit's own deadline answers.
  bool committing = false;
  // It waits for a table to be read instead, `waiting` being set too: the caller
  // has table_needed() read and gives table_answered() the answer. Again no
  // giving up: the reader's own deadline answers.
  bool reading = false;
};

class CommandPhase {
 public:
  // `capabilities` are those both sides agreed at sign-in. `statistics`, the
  // node's, outlives the phase; the sign-in that made it counts as a
  // question.
  CommandPhase(exec::Session& session, uint32_t capabilities, NodeStatistics& statistics);
  ~CommandPhase();
  CommandPhase(const CommandPhase&) = delete;
  CommandPhase& operator=(const CommandPhase&) = delete;

  CommandStep received(const protocol::Packet& packet);

  // A waiting statement waits: `wake` is called once, on whatever thread
  // frees the lock, and must only post. The step is still waiting, or is
  // the deadlock's error (1213, the transaction rolled back).
  CommandStep wait(std::function<void()> wake);
  // Runs the waiting statement again.
  CommandStep resume();
  // How long the waiting statement may wait for its lock, in seconds.
  uint64_t lock_wait_timeout() const { return _pending && _pending->lock ? _session.lock_wait_timeout(*_pending->lock) : 0; }
  // The wait took too long: 1205, the statement undone, the transaction
  // kept.
  CommandStep give_up();

  // A committing step's transaction, once.
  std::unique_ptr<txn::Transaction> take_commit() { return _session.take_commit(); }
  // How it ended: the statement's reply, or the statement run now that what it
  // had to commit first is, which may wait again.
  CommandStep commit_answered(txn::Commits::Answer answer, const std::string& why = {});

  // A reading step's table.
  txn::TableId table_needed() const { return _pending && _pending->table ? *_pending->table : txn::TableId(); }
  // How it ended: the statement run again, which may wait again, or its error.
  CommandStep table_answered(txn::Tables::Answer answer, const std::string& why = {});

 private:
  struct Pending {
    std::string text;
    // The reply's first sequence.
    uint8_t sequence;
    // The lock it waits for; nothing while its commit is decided or a table read.
    std::optional<exec::LockWaitNeeded> lock;
    // A prepared statement's, run again with the same parameters.
    std::optional<uint32_t> prepared;
    std::vector<exec::Parameter> parameters;
    // The table it waits to be read.
    std::optional<txn::TableId> table = std::nullopt;
    // What `text` came with: a statement, one to prepare, or a database's name.
    uint8_t command = command::query;
  };
  // What the command phase keeps of a prepared statement: the types its
  // parameters were last bound with, and what COM_STMT_SEND_LONG_DATA sent
  // for each since its last execute or reset. One parameter's data past
  // max_allowed_packet is told by the next execute that can be read.
  struct Statement {
    std::vector<std::optional<protocol::ValueType>> bound;
    std::vector<std::optional<std::string>> long_data;
    bool too_long = false;
  };
  CommandStep receive(const protocol::Packet& packet);
  CommandStep init_db(std::string_view database);
  CommandStep prepare(std::string_view text);
  CommandStep execute(std::span<const uint8_t> body);
  CommandStep run_prepared(uint32_t id, std::vector<exec::Parameter> parameters);
  void send_long_data(std::span<const uint8_t> body);
  CommandStep reset_statement(std::span<const uint8_t> body);
  // A result's column definitions, then the end of the list (an EOF, unless
  // the client asked for CLIENT_DEPRECATE_EOF).
  void definitions(protocol::Bytes& out, const std::vector<exec::Column>& columns);
  // An outcome as its reply: OK, or a result set in text or binary rows.
  void respond(protocol::Bytes& out, const exec::Outcome& outcome, bool binary);
  // The node's count of running commands: one begins with each packet, and
  // ends with the step that answers it (a waiting statement still runs).
  void begin_command();
  CommandStep settle(CommandStep step);
  CommandStep query(std::string_view text);
  void send(protocol::Bytes& out, const protocol::Bytes& payload);
  void ok(protocol::Bytes& out, uint64_t affected_rows = 0, uint64_t last_insert_id = 0, const std::string& info = {}, uint16_t status = 0);
  void error(protocol::Bytes& out, uint16_t code, const std::string& sqlstate, const std::string& message);
  uint16_t warning_count() const;

  exec::Session& _session;
  const uint32_t _capabilities;
  NodeStatistics& _statistics;
  bool _running = false;
  std::map<uint32_t, Statement> _statements;
  uint8_t _sequence = 0;
  std::optional<Pending> _pending;
};

}  // namespace kvasir::server
