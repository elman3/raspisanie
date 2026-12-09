#include "Logging/logger.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;
using schedule_bot::LoggerOptions;
using schedule_bot::LogLevel;

std::string ReadAll(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::stringstream buffer;
  buffer << file.rdbuf();
  return buffer.str();
}

std::vector<std::string> ReadLines(const fs::path& path) {
  std::ifstream file(path);
  std::vector<std::string> lines;
  std::string line;
  while (std::getline(file, line)) lines.push_back(line);
  return lines;
}

bool Contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

const std::regex kLineFormat(
    R"(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2} \[(DEBUG|INFO|WARNING|ERROR)\] \S+: .*)");

class TempDir {
 public:
  explicit TempDir(const std::string& name) {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    path_ = fs::temp_directory_path() /
            ("logger_test_" + name + "_" + std::to_string(stamp));
    fs::create_directories(path_);
  }
  ~TempDir() {
    schedule_bot::ShutdownLogger();
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;

  LoggerOptions Options(const std::string& file_name) const {
    LoggerOptions options;
    options.file_path = (path_ / file_name).string();
    options.log_to_console = false;
    return options;
  }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

}  // namespace

TEST_CASE("LogLevelName returns uppercase names", "[logger][level]") {
  CHECK(std::string(schedule_bot::LogLevelName(LogLevel::kDebug)) == "DEBUG");
  CHECK(std::string(schedule_bot::LogLevelName(LogLevel::kInfo)) == "INFO");
  CHECK(std::string(schedule_bot::LogLevelName(LogLevel::kWarning)) ==
        "WARNING");
  CHECK(std::string(schedule_bot::LogLevelName(LogLevel::kError)) == "ERROR");
}

TEST_CASE("ParseLogLevel accepts names in any case and warn alias",
          "[logger][level]") {
  LogLevel level = LogLevel::kInfo;
  REQUIRE(schedule_bot::ParseLogLevel("DEBUG", &level));
  CHECK(level == LogLevel::kDebug);
  REQUIRE(schedule_bot::ParseLogLevel("Error", &level));
  CHECK(level == LogLevel::kError);
  REQUIRE(schedule_bot::ParseLogLevel("warn", &level));
  CHECK(level == LogLevel::kWarning);
}

TEST_CASE("ParseLogLevel rejects unknown name and keeps value",
          "[logger][level]") {
  LogLevel level = LogLevel::kWarning;
  CHECK_FALSE(schedule_bot::ParseLogLevel("verbose", &level));
  CHECK_FALSE(schedule_bot::ParseLogLevel("", &level));
  CHECK(level == LogLevel::kWarning);
}

TEST_CASE("FormatLogLine has time level source and message",
          "[logger][format]") {
  const std::string line = schedule_bot::FormatLogLine(
      LogLevel::kError, "telegram", "getUpdates failed, http_code=502",
      std::time(nullptr));
  INFO(line);
  CHECK(std::regex_match(line, kLineFormat));
  CHECK(Contains(line, "[ERROR] telegram: getUpdates failed, http_code=502"));
}

TEST_CASE("FormatLogLine turns newlines into spaces", "[logger][format]") {
  const std::string line = schedule_bot::FormatLogLine(
      LogLevel::kInfo, "dialog", "first\nsecond\r\nthird", std::time(nullptr));
  CHECK(line.find('\n') == std::string::npos);
  CHECK(line.find('\r') == std::string::npos);
  CHECK(Contains(line, "first second  third"));
}

TEST_CASE("RedactSecrets masks Telegram token by pattern", "[logger][redact]") {
  const std::string text =
      "url=https://api.telegram.org/bot123456789:ABCdefGHIjklMNOpqrSTUvwxYZ_"
      "-0123456789/getMe";
  const std::string result = schedule_bot::RedactSecrets(text);
  CHECK_FALSE(Contains(result, "ABCdefGHIjkl"));
  CHECK(Contains(result, "[REDACTED]"));
}

TEST_CASE("RedactSecrets masks registered secret everywhere",
          "[logger][redact]") {
  schedule_bot::RegisterSecret("my-very-secret-value-1");
  const std::string result = schedule_bot::RedactSecrets(
      "a my-very-secret-value-1 b my-very-secret-value-1");
  CHECK(result == "a [REDACTED] b [REDACTED]");
}

TEST_CASE("RedactSecrets ignores too short secret", "[logger][redact]") {
  schedule_bot::RegisterSecret("abc");
  CHECK(schedule_bot::RedactSecrets("abc stays") == "abc stays");
}

TEST_CASE("RedactSecrets leaves ordinary text untouched", "[logger][redact]") {
  const std::string text = "schedule loaded: programs=3, groups=42";
  CHECK(schedule_bot::RedactSecrets(text) == text);
}

TEST_CASE("Logger creates missing folder and writes a line", "[logger][file]") {
  TempDir dir("creates_folder");
  const LoggerOptions options = dir.Options("nested/deeper/app.log");
  REQUIRE(schedule_bot::InitLogger(options));
  schedule_bot::LogInfo("main", "bot started");
  schedule_bot::ShutdownLogger();

  const std::vector<std::string> lines = ReadLines(options.file_path);
  REQUIRE(lines.size() == 1);
  INFO(lines[0]);
  CHECK(std::regex_match(lines[0], kLineFormat));
  CHECK(Contains(lines[0], "[INFO] main: bot started"));
}

TEST_CASE("Logger filters messages below minimum level", "[logger][file]") {
  TempDir dir("filters_level");
  LoggerOptions options = dir.Options("app.log");
  options.min_level = LogLevel::kWarning;
  REQUIRE(schedule_bot::InitLogger(options));
  schedule_bot::LogDebug("main", "debug text");
  schedule_bot::LogInfo("main", "info text");
  schedule_bot::LogWarning("main", "warning text");
  schedule_bot::LogError("main", "error text");
  schedule_bot::ShutdownLogger();

  const std::string content = ReadAll(options.file_path);
  CHECK_FALSE(Contains(content, "debug text"));
  CHECK_FALSE(Contains(content, "info text"));
  CHECK(Contains(content, "warning text"));
  CHECK(Contains(content, "error text"));
}

TEST_CASE("Logger at DEBUG level writes everything", "[logger][file]") {
  TempDir dir("debug_level");
  LoggerOptions options = dir.Options("app.log");
  options.min_level = LogLevel::kDebug;
  REQUIRE(schedule_bot::InitLogger(options));
  schedule_bot::LogDebug("storage", "d");
  schedule_bot::LogError("storage", "e");
  schedule_bot::ShutdownLogger();
  CHECK(ReadLines(options.file_path).size() == 2);
}

TEST_CASE("Logger appends to existing file after reinit", "[logger][file]") {
  TempDir dir("appends");
  const LoggerOptions options = dir.Options("app.log");
  REQUIRE(schedule_bot::InitLogger(options));
  schedule_bot::LogInfo("main", "first run");
  schedule_bot::ShutdownLogger();
  REQUIRE(schedule_bot::InitLogger(options));
  schedule_bot::LogInfo("main", "second run");
  schedule_bot::ShutdownLogger();
  CHECK(ReadLines(options.file_path).size() == 2);
}

TEST_CASE("Logger never writes registered secret to file", "[logger][redact]") {
  TempDir dir("secret_in_file");
  schedule_bot::RegisterSecret("TOKEN-SECRET-98765");
  const LoggerOptions options = dir.Options("app.log");
  REQUIRE(schedule_bot::InitLogger(options));
  schedule_bot::LogError("telegram", "request to TOKEN-SECRET-98765 failed");
  schedule_bot::ShutdownLogger();

  const std::string content = ReadAll(options.file_path);
  CHECK_FALSE(Contains(content, "TOKEN-SECRET-98765"));
  CHECK(Contains(content, "request to [REDACTED] failed"));
}

TEST_CASE("Logger rotates file when size limit is exceeded",
          "[logger][rotation]") {
  TempDir dir("rotation");
  LoggerOptions options = dir.Options("app.log");
  options.max_file_bytes = 200;
  REQUIRE(schedule_bot::InitLogger(options));
  for (int i = 0; i < 20; ++i) {
    schedule_bot::LogInfo("main", "line number " + std::to_string(i));
  }
  schedule_bot::ShutdownLogger();

  CHECK(fs::exists(options.file_path + ".1"));
  CHECK(fs::file_size(options.file_path) < 400);
  CHECK_FALSE(fs::exists(options.file_path + ".2"));
}

TEST_CASE("Logger with zero size limit does not rotate", "[logger][rotation]") {
  TempDir dir("no_rotation");
  LoggerOptions options = dir.Options("app.log");
  options.max_file_bytes = 0;
  REQUIRE(schedule_bot::InitLogger(options));
  for (int i = 0; i < 50; ++i) schedule_bot::LogInfo("main", "line");
  schedule_bot::ShutdownLogger();
  CHECK_FALSE(fs::exists(options.file_path + ".1"));
  CHECK(ReadLines(options.file_path).size() == 50);
}

TEST_CASE("Logger survives unavailable file and init returns false",
          "[logger][file]") {
  TempDir dir("unavailable");
  const fs::path blocker = dir.path() / "blocker";
  std::ofstream(blocker) << "not a folder";

  LoggerOptions options;
  options.file_path = (blocker / "app.log").string();
  options.log_to_console = false;
  CHECK_FALSE(schedule_bot::InitLogger(options));
  CHECK_NOTHROW(schedule_bot::LogError("main", "still alive"));
}

TEST_CASE("Logger with empty path is console only and succeeds",
          "[logger][file]") {
  TempDir dir("console_only");
  LoggerOptions options;
  options.log_to_console = false;
  CHECK(schedule_bot::InitLogger(options));
  CHECK_NOTHROW(schedule_bot::LogInfo("main", "no file"));
}

TEST_CASE("Concurrent writers produce whole lines", "[logger][threads]") {
  TempDir dir("threads");
  LoggerOptions options = dir.Options("app.log");
  options.max_file_bytes = 0;
  REQUIRE(schedule_bot::InitLogger(options));

  constexpr int kThreads = 4;
  constexpr int kPerThread = 100;
  std::vector<std::thread> threads;
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([t] {
      for (int i = 0; i < kPerThread; ++i) {
        schedule_bot::LogInfo("thread" + std::to_string(t),
                              "message " + std::to_string(i));
      }
    });
  }
  for (std::thread& thread : threads) thread.join();
  schedule_bot::ShutdownLogger();

  const std::vector<std::string> lines = ReadLines(options.file_path);
  CHECK(lines.size() == static_cast<std::size_t>(kThreads * kPerThread));
  for (const std::string& line : lines) {
    INFO(line);
    CHECK(std::regex_match(line, kLineFormat));
  }
}

TEST_CASE("SyslogPriority follows RFC 5424 numbers", "[logger][syslog]") {
  CHECK(schedule_bot::SyslogPriority(LogLevel::kError) == 3);
  CHECK(schedule_bot::SyslogPriority(LogLevel::kWarning) == 4);
  CHECK(schedule_bot::SyslogPriority(LogLevel::kInfo) == 6);
  CHECK(schedule_bot::SyslogPriority(LogLevel::kDebug) == 7);
}

TEST_CASE("FormatSyslogMessage has source and message without time",
          "[logger][syslog]") {
  CHECK(schedule_bot::FormatSyslogMessage("telegram", "getUpdates failed") ==
        "telegram: getUpdates failed");
}

TEST_CASE("FormatSyslogMessage hides secrets and joins lines",
          "[logger][syslog][redact]") {
  schedule_bot::RegisterSecret("SYSLOG-SECRET-4321");
  const std::string text = schedule_bot::FormatSyslogMessage(
      "main", "token SYSLOG-SECRET-4321\nsecond line");
  CHECK_FALSE(Contains(text, "SYSLOG-SECRET-4321"));
  CHECK(text.find('\n') == std::string::npos);
  CHECK(Contains(text, "[REDACTED]"));
}

TEST_CASE("SyslogSupported matches the platform", "[logger][syslog]") {
#ifdef _WIN32
  CHECK_FALSE(schedule_bot::SyslogSupported());
#else
  CHECK(schedule_bot::SyslogSupported());
#endif
}

TEST_CASE("Logger with syslog enabled still writes the file",
          "[logger][syslog]") {
  TempDir dir("syslog_enabled");
  LoggerOptions options = dir.Options("app.log");
  options.log_to_syslog = true;
  options.syslog_ident = "schedule_bot_test";
  REQUIRE(schedule_bot::InitLogger(options));
  CHECK_NOTHROW(schedule_bot::LogError("main", "goes to file and syslog"));
  schedule_bot::ShutdownLogger();

  CHECK(Contains(ReadAll(options.file_path), "goes to file and syslog"));
}
