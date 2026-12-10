//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// Inversion of control, enforced: outside the composition root and the
// adapters, nothing names a clock, a timer, the environment, a thread, a
// process, a socket, a file write, randomness, a concrete adapter, static
// mutable state, or a lock that is not Dannan's. Modelled on Lugh's
// node_ioc_check_test. The library and the node are checked; the tests and
// fuzz targets are not the service. Comments are not searched.

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifndef KVASIR_SOURCE_DIR
#error "KVASIR_SOURCE_DIR must name the source tree"
#endif

namespace kvasir {
namespace {

struct Pattern {
  std::string name;
  // Plain text every match contains: only a line holding one goes to the
  // regex, which is slow, and which stays the judge.
  std::vector<std::string> needles;
  std::regex regex;
  // A line the pattern must catch, so that one which has stopped matching
  // anything fails here rather than passing everything.
  std::string example;

  bool matches(const std::string& line) const {
    const auto holds = [&](const std::string& needle) { return line.find(needle) != std::string::npos; };
    return std::any_of(needles.begin(), needles.end(), holds) && std::regex_search(line, regex);
  }
};

const std::vector<Pattern>& patterns() {
  static const std::vector<Pattern> all = {
      // A clock's now(), not a member of ours that happens to be called now.
      {"::now()", {"::now()"}, std::regex(R"(\b(?:\w+_clock|Clock)::now\(\))"), "auto t = std::chrono::system_clock::now();"},
      {"std::time(", {"std::time("}, std::regex(R"(std::time\()"), "const auto t = std::time(nullptr);"},
      // A real timer: Dannan's TimeWait on the injected time source instead.
      {"timer",
       {"_timer", "sleep_"},
       std::regex(R"(\b(?:steady_timer|system_timer|high_resolution_timer|deadline_timer|sleep_for|sleep_until)\b)"),
       "boost::asio::steady_timer _timer;"},
      {"getenv", {"getenv"}, std::regex(R"(\bgetenv\b)"), "const char* home = std::getenv(\"HOME\");"},
      {"gethostname", {"gethostname"}, std::regex(R"(\bgethostname\b)"), "gethostname(name, sizeof name);"},
      {"thread", {"thread"}, std::regex(R"(std::j?thread\b|\bthread_pool\b)"), "std::thread worker([] {});"},
      {"static mutable state",
       {"thread_local", "static "},
       std::regex(R"(\bthread_local\b|^\s*(?:inline\s+)?static\s+(?!const\b|constexpr\b|inline\b)[^()]*[;={])"),
       "static std::atomic<int> count{0};"},
      {"fork/exec/popen",
       {"fork", "exec", "popen", "posix_spawn", "system"},
       std::regex(R"(\b(?:fork|vfork|execv\w*|execl\w*|popen|posix_spawn\w*|system)\s*\()"),
       "if (fork() == 0) {"},
      {"socket",
       {"::socket", "::acceptor", "::resolver"},
       std::regex(R"(\b(?:tcp|udp|stream_protocol)::(?:socket|acceptor|resolver)\b)"),
       "boost::asio::ip::tcp::socket socket(io);"},
      {"file write",
       {"ofstream", "fopen", "filesystem::"},
       std::regex(
           R"(std::ofstream\b|\bfopen\s*\(|std::filesystem::(?:rename|remove|remove_all|create_directories|create_directory|copy|copy_file|permissions)\b)"),
       "std::filesystem::remove_all(path);"},
      {"randomness",
       {"RAND_bytes", "random_device", "random_bytes"},
       std::regex(R"(\bRAND_bytes\b|std::random_device\b|\brandom_bytes\b)"),
       "const auto drawn = dannan::identity::random_bytes(20);"},
      // A POSIX call on a file, at global scope: ::open, ::write and the rest.
      {"POSIX file call",
       {"::open", "::creat", "::write", "::unlink", "::rename", "::link", "::mkdir", "::fsync", "::ftruncate"},
       std::regex(R"((?:^|[^\w.>:])::(?:open|creat|write|unlink|rename|link|mkdir|fsync|ftruncate)\s*\()"),
       "const auto put = ::write(fd, data, size);"},
      {"terminal", {"isatty", "tcgetattr", "tcsetattr"}, std::regex(R"(\b(?:isatty|tcgetattr|tcsetattr)\b)"), "if (::isatty(1) == 1) {"},
      {"process memory",
       {"CRYPTO_secure_malloc_init", "mlock", "mmap", "setrlimit"},
       std::regex(R"(\bCRYPTO_secure_malloc_init\b|\bmlock(?:all)?\b|\bmmap\b|\bsetrlimit\b)"),
       "setrlimit(RLIMIT_CORE, &none);"},
      // The concrete adapters and sinks, by name: all else takes the port.
      {"concrete adapter",
       {"SystemEntropy", "ConsoleSink", "JsonSink", "console_sink"},
       std::regex(R"(\b(?:SystemEntropy|ConsoleSink|JsonSink|console_sink)\b)"),
       "SystemEntropy entropy;"},
      {"Dannan clock or environment",
       {"SteadyTimeSource", "SystemWallClock", "steady_time_source", "system_wall_clock", "process_environment"},
       std::regex(R"(\b(?:SteadyTimeSource|SystemWallClock|steady_time_source|system_wall_clock|process_environment)\b)"),
       "const auto& wall = dannan::contract::system_wall_clock();"},
      // Every lock is one of Dannan's (dannan/contract/thread_safety.h), so
      // the thread-safety analysis sees every one.
      {"unchecked lock",
       {"std::mutex", "std::shared_mutex", "std::recursive_mutex", "std::lock_guard", "std::unique_lock", "std::scoped_lock", "std::shared_lock"},
       std::regex(R"(std::(?:mutex|shared_mutex|recursive_mutex|lock_guard|unique_lock|scoped_lock|shared_lock)\b)"),
       "std::lock_guard<std::mutex> lock(_mutex);"},
  };
  return all;
}

// Exempt from every pattern: the composition root; the adapters, whose job is
// to be the one place that names the real thing; and the developer tools that
// generate tables, which are not the service.
const std::set<std::string>& exempt() {
  static const std::set<std::string> all = {
      "tools/kvasir_node.cpp",
      "kvasir/server/system_entropy.h",  // SystemEntropy: Dannan's generator
      "kvasir/server/system_entropy.cpp",
      "tools/kvasir_casing.cpp",
      "tools/kvasir_ducet.cpp",
      "tools/kvasir_general_ci.cpp",
  };
  return all;
}

// The index just past the literal that starts at `i` with the quote `q`.
size_t past_literal(const std::string& text, size_t i, char q) {
  size_t j = i + 1;
  while (j < text.size() && text[j] != q) j += text[j] == '\\' ? 2 : 1;
  return std::min(j + 1, text.size());
}

// The text with its comments blanked, line breaks and literals kept. A quote
// in a character literal ('"', all over the lexer) starts no string, and the
// ' between two digits starts no character.
std::string strip_comments(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size();) {
    const bool after_word = i > 0 && std::isalnum(static_cast<unsigned char>(text[i - 1])) != 0;
    size_t end = i + 1;
    if (text.compare(i, 2, "R\"") == 0 && !after_word) {
      const auto open = text.find('(', i);
      const auto close = open == std::string::npos ? open : text.find(")" + text.substr(i + 2, open - i - 2) + "\"", open);
      end = close == std::string::npos ? text.size() : close + (open - i - 2) + 2;
    } else if (text[i] == '"' || (text[i] == '\'' && !after_word)) {
      end = past_literal(text, i, text[i]);
    } else if (text.compare(i, 2, "//") == 0) {
      i = std::min(text.find('\n', i), text.size());
      continue;
    } else if (text.compare(i, 2, "/*") == 0) {
      const auto close = text.find("*/", i + 2);
      end = close == std::string::npos ? text.size() : close + 2;
      for (; i < end; ++i)
        if (text[i] == '\n') out.push_back('\n');
      continue;
    }
    out.append(text, i, end - i);
    i = end;
  }
  return out;
}

// Every .cpp and .h of the library and the tools, by repository-relative path.
std::vector<std::string> service_sources(const std::filesystem::path& root) {
  std::vector<std::string> out;
  for (const auto* top : {"kvasir", "tools"}) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root / top)) {
      if (!entry.is_regular_file()) continue;
      const auto extension = entry.path().extension();
      if (extension != ".cpp" && extension != ".h") continue;
      const auto relative = entry.path().lexically_relative(root).generic_string();
      if (relative.starts_with("kvasir/test/") || relative.starts_with("kvasir/fuzz/")) continue;
      out.push_back(relative);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

TEST(IocCheck, EveryPatternCatchesWhatItForbids) {
  for (const auto& pattern : patterns()) EXPECT_TRUE(pattern.matches(pattern.example)) << pattern.name;
}

TEST(IocCheck, OursAreNotTheirs) {
  const auto& all = patterns();
  const auto find = [&](const std::string& name) { return *std::find_if(all.begin(), all.end(), [&](const Pattern& p) { return p.name == name; }); };
  EXPECT_FALSE(find("::now()").matches("const auto t = _time.now();"));
  EXPECT_FALSE(find("POSIX file call").matches("boost::asio::write(stream, buffer);"));
  EXPECT_FALSE(find("unchecked lock").matches("dannan::contract::Lock lock(_mutex);"));
  EXPECT_FALSE(find("fork/exec/popen").matches("exec::Session session(registry, node, rows, clock, info);"));
  EXPECT_FALSE(find("static mutable state").matches("  static const std::vector<int> table = {1, 2};"));
  EXPECT_FALSE(find("static mutable state").matches("  static constexpr size_t most = 4;"));
  EXPECT_FALSE(find("static mutable state").matches("  static std::string text(int value = 0);"));
}

TEST(IocCheck, CommentsAreNotSearched) {
  EXPECT_EQ(strip_comments("a; // getenv\nb;"), "a; \nb;");
  EXPECT_EQ(strip_comments("a; /* getenv\n fork() */ b;"), "a; \n b;");
  EXPECT_EQ(strip_comments("auto s = \"// not a comment\";"), "auto s = \"// not a comment\";");
  EXPECT_EQ(strip_comments("auto s = \"a \\\" // b\"; // c"), "auto s = \"a \\\" // b\"; ");
  EXPECT_EQ(strip_comments("if (c == '\"') f(); // getenv"), "if (c == '\"') f(); ");
  EXPECT_EQ(strip_comments("if (c == '\\'') f(); // getenv"), "if (c == '\\'') f(); ");
  EXPECT_EQ(strip_comments("n = 1'000; // getenv"), "n = 1'000; ");
  EXPECT_EQ(strip_comments("R\"x(a \" // b)x\"; // c"), "R\"x(a \" // b)x\"; ");
}

TEST(IocCheck, NothingOutsideTheCompositionRootAndTheAdapters) {
  const std::filesystem::path root(KVASIR_SOURCE_DIR);
  const auto sources = service_sources(root);
  ASSERT_GT(sources.size(), 50u) << "the source tree was not found at " << root;
  for (const auto& file : exempt()) EXPECT_TRUE(std::filesystem::exists(root / file)) << file << " is exempt and does not exist";

  std::string report;
  for (const auto& relative : sources) {
    if (exempt().contains(relative)) continue;
    std::ifstream in(root / relative, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    std::istringstream lines(strip_comments(text.str()));
    std::string line;
    for (int number = 1; std::getline(lines, line); ++number)
      for (const auto& pattern : patterns())
        if (pattern.matches(line)) report += relative + ":" + std::to_string(number) + ": " + pattern.name + ": " + line + "\n";
  }
  EXPECT_TRUE(report.empty()) << "outside the composition root (tools/kvasir_node.cpp) and the adapters, nothing may name these:\n" << report;
}

}  // namespace
}  // namespace kvasir
