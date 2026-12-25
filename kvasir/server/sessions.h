//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dannan/contract/thread_safety.h"
#include "dannan/contract/time_source.h"
#include "kvasir/exec/process_list.h"

// The node's connections and what each is doing. A connection enters when it is
// accepted, tells its entry of its sign-in and of each command, and leaves when
// its entry goes. The words are MySQL 8.4.13's process list's (observed).
//
// Thread safety: every operation is safe from any thread. Lock order: the
// list's, then an entry's. Waits: on those locks alone.
namespace kvasir::server {

class Sessions : public exec::ProcessList {
 public:
  class Entry {
   public:
    ~Entry();
    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;

    void signed_in(std::string user, std::optional<std::string> database);
    // A command has arrived: "Query", "Execute". `statement` is its text, if it
    // has one, shown without the spaces around it and the semicolon after it.
    void began(std::string_view command, std::optional<std::string_view> statement);
    // The statement it runs, where that is not the text it came with: an
    // execute's, its values put in.
    void runs(std::string_view statement);
    // What the running command does now: "executing", "updating".
    void now(std::string_view state);
    // It is answered, the session's database being `database` after it.
    void ended(std::optional<std::string> database);

   private:
    friend class Sessions;
    Entry(Sessions& sessions, uint32_t id, std::string host);
    exec::Process shown() const;

    Sessions& _sessions;
    const uint32_t _id;
    mutable dannan::contract::Mutex _mutex;
    // Its `seconds` are worked out when it is shown.
    exec::Process _process DANNAN_GUARDED_BY(_mutex);
    dannan::contract::TimePoint _began DANNAN_GUARDED_BY(_mutex);
  };

  // `time` outlives this, and this every entry.
  explicit Sessions(const dannan::contract::TimeSource& time);

  // A connection accepted now from `host` (address:port), not signed in. `id` is
  // its own among those here.
  std::unique_ptr<Entry> enter(uint32_t id, std::string host);

  std::vector<exec::Process> processes() const override;

 private:
  void leave(uint32_t id);

  const dannan::contract::TimeSource& _time;
  mutable dannan::contract::Mutex _mutex;
  std::map<uint32_t, const Entry*> _entries DANNAN_GUARDED_BY(_mutex);
};

}  // namespace kvasir::server
