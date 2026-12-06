#include "Logging/logger.h"

#include <gtest/gtest.h>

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

const std::regex kLineFormat(
    R"(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2} \[(DEBUG|INFO|WARNING|ERROR)\] \S+: .*)");

class LoggerTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dir_ =
        fs::temp_directory_path() /
        ("logger_test_" +
         std::string(
             ::testing::UnitTest::GetInstance()->current_test_info()->name()));
    fs::remove_all(dir_);
    fs::create_directories(dir_);
  }

  void TearDown() override {
    schedule_bot::ShutdownLogger();
    std::error_code ec;
    fs::remove_all(dir_, ec);
  }

  LoggerOptions Options(const std::string& name) const {
    LoggerOptions options;
    options.file_path = (dir_ / name).string();
    options.log_to_console = false;
    return options;
  }

  fs::path dir_;
};

TEST(LogLevelTest, NamesAreUppercase) {
  EXPECT_STREQ(schedule_bot::LogLevelName(LogLevel::kDebug), "DEBUG");
  EXPECT_STREQ(schedule_bot::LogLevelName(LogLevel::kInfo), "INFO");
  EXPECT_STREQ(schedule_bot::LogLevelName(LogLevel::kWarning), "WARNING");
  EXPECT_STREQ(schedule_bot::LogLevelName(LogLevel::kError), "ERROR");
}

TEST(LogLevelTest, ParsesNamesCaseInsensitivelyAndWarnAlias) {
  LogLevel level = LogLevel::kInfo;
  EXPECT_TRUE(schedule_bot::ParseLogLevel("DEBUG", &level));
  EXPECT_EQ(level, LogLevel::kDebug);
  EXPECT_TRUE(schedule_bot::ParseLogLevel("Error", &level));
  EXPECT_EQ(level, LogLevel::kError);
  EXPECT_TRUE(schedule_bot::ParseLogLevel("warn", &level));
  EXPECT_EQ(level, LogLevel::kWarning);
}

TEST(LogLevelTest, RejectsUnknownNameAndKeepsValue) {
  LogLevel level = LogLevel::kWarning;
  EXPECT_FALSE(schedule_bot::ParseLogLevel("verbose", &level));
  EXPECT_FALSE(schedule_bot::ParseLogLevel("", &level));
  EXPECT_EQ(level, LogLevel::kWarning);
}

TEST(FormatTest, LineHasTimeLevelSourceAndMessage) {
  const std::string line = schedule_bot::FormatLogLine(
      LogLevel::kError, "telegram", "getUpdates failed, http_code=502",
      std::time(nullptr));
  EXPECT_TRUE(std::regex_match(line, kLineFormat)) << line;
  EXPECT_NE(line.find("[ERROR] telegram: getUpdates failed, http_code=502"),
            std::string::npos);
}

TEST(FormatTest, NewlinesInMessageBecomeSpaces) {
  const std::string line = schedule_bot::FormatLogLine(
      LogLevel::kInfo, "dialog", "first\nsecond\r\nthird", std::time(nullptr));
  EXPECT_EQ(line.find('\n'), std::string::npos);
  EXPECT_EQ(line.find('\r'), std::string::npos);
  EXPECT_NE(line.find("first second  third"), std::string::npos);
}

TEST(RedactTest, MasksTelegramTokenByPattern) {
  const std::string text =
      "url=https://api.telegram.org/bot123456789:ABCdefGHIjklMNOpqrSTUvwxYZ_"
      "-0123456789/getMe";
  const std::string result = schedule_bot::RedactSecrets(text);
  EXPECT_EQ(result.find("ABCdefGHIjkl"), std::string::npos);
  EXPECT_NE(result.find("[REDACTED]"), std::string::npos);
}

TEST(RedactTest, MasksRegisteredSecretEverywhere) {
  schedule_bot::RegisterSecret("my-very-secret-value-1");
  const std::string result = schedule_bot::RedactSecrets(
      "a my-very-secret-value-1 b my-very-secret-value-1");
  EXPECT_EQ(result.find("my-very-secret"), std::string::npos);
  EXPECT_EQ(result, "a [REDACTED] b [REDACTED]");
}

TEST(RedactTest, IgnoresTooShortSecret) {
  schedule_bot::RegisterSecret("abc");
  EXPECT_EQ(schedule_bot::RedactSecrets("abc stays"), "abc stays");
}

TEST(RedactTest, LeavesOrdinaryTextUntouched) {
  const std::string text = "schedule loaded: programs=3, groups=42";
  EXPECT_EQ(schedule_bot::RedactSecrets(text), text);
}

TEST_F(LoggerTest, CreatesMissingFolderAndWritesLine) {
  LoggerOptions options = Options("nested/deeper/app.log");
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  schedule_bot::LogInfo("main", "bot started");
  schedule_bot::ShutdownLogger();

  const std::vector<std::string> lines = ReadLines(options.file_path);
  ASSERT_EQ(lines.size(), 1U);
  EXPECT_TRUE(std::regex_match(lines[0], kLineFormat)) << lines[0];
  EXPECT_NE(lines[0].find("[INFO] main: bot started"), std::string::npos);
}

TEST_F(LoggerTest, FiltersMessagesBelowMinLevel) {
  LoggerOptions options = Options("app.log");
  options.min_level = LogLevel::kWarning;
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  schedule_bot::LogDebug("main", "debug text");
  schedule_bot::LogInfo("main", "info text");
  schedule_bot::LogWarning("main", "warning text");
  schedule_bot::LogError("main", "error text");
  schedule_bot::ShutdownLogger();

  const std::string content = ReadAll(options.file_path);
  EXPECT_EQ(content.find("debug text"), std::string::npos);
  EXPECT_EQ(content.find("info text"), std::string::npos);
  EXPECT_NE(content.find("warning text"), std::string::npos);
  EXPECT_NE(content.find("error text"), std::string::npos);
}

TEST_F(LoggerTest, DebugLevelWritesEverything) {
  LoggerOptions options = Options("app.log");
  options.min_level = LogLevel::kDebug;
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  schedule_bot::LogDebug("storage", "d");
  schedule_bot::LogError("storage", "e");
  schedule_bot::ShutdownLogger();
  EXPECT_EQ(ReadLines(options.file_path).size(), 2U);
}

TEST_F(LoggerTest, AppendsToExistingFileAfterReinit) {
  LoggerOptions options = Options("app.log");
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  schedule_bot::LogInfo("main", "first run");
  schedule_bot::ShutdownLogger();
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  schedule_bot::LogInfo("main", "second run");
  schedule_bot::ShutdownLogger();
  EXPECT_EQ(ReadLines(options.file_path).size(), 2U);
}

TEST_F(LoggerTest, NeverWritesRegisteredSecretToFile) {
  schedule_bot::RegisterSecret("TOKEN-SECRET-98765");
  LoggerOptions options = Options("app.log");
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  schedule_bot::LogError("telegram", "request to TOKEN-SECRET-98765 failed");
  schedule_bot::ShutdownLogger();

  const std::string content = ReadAll(options.file_path);
  EXPECT_EQ(content.find("TOKEN-SECRET-98765"), std::string::npos);
  EXPECT_NE(content.find("request to [REDACTED] failed"), std::string::npos);
}

TEST_F(LoggerTest, RotatesFileWhenSizeLimitExceeded) {
  LoggerOptions options = Options("app.log");
  options.max_file_bytes = 200;
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  for (int i = 0; i < 20; ++i) {
    schedule_bot::LogInfo("main", "line number " + std::to_string(i));
  }
  schedule_bot::ShutdownLogger();

  EXPECT_TRUE(fs::exists(options.file_path + ".1"));
  EXPECT_LT(fs::file_size(options.file_path), 400U);
  EXPECT_FALSE(fs::exists(options.file_path + ".2"));
}

TEST_F(LoggerTest, ZeroLimitDisablesRotation) {
  LoggerOptions options = Options("app.log");
  options.max_file_bytes = 0;
  ASSERT_TRUE(schedule_bot::InitLogger(options));
  for (int i = 0; i < 50; ++i) schedule_bot::LogInfo("main", "line");
  schedule_bot::ShutdownLogger();
  EXPECT_FALSE(fs::exists(options.file_path + ".1"));
  EXPECT_EQ(ReadLines(options.file_path).size(), 50U);
}

TEST_F(LoggerTest, UnavailableFileDoesNotCrashAndInitReturnsFalse) {
  const fs::path blocker = dir_ / "blocker";
  std::ofstream(blocker) << "not a folder";

  LoggerOptions options;
  options.file_path = (blocker / "app.log").string();
  options.log_to_console = false;
  EXPECT_FALSE(schedule_bot::InitLogger(options));
  EXPECT_NO_THROW(schedule_bot::LogError("main", "still alive"));
}

TEST_F(LoggerTest, EmptyPathMeansConsoleOnlyAndSucceeds) {
  LoggerOptions options;
  options.log_to_console = false;
  EXPECT_TRUE(schedule_bot::InitLogger(options));
  EXPECT_NO_THROW(schedule_bot::LogInfo("main", "no file"));
}

TEST_F(LoggerTest, ConcurrentWritersProduceWholeLines) {
  LoggerOptions options = Options("app.log");
  options.max_file_bytes = 0;
  ASSERT_TRUE(schedule_bot::InitLogger(options));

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
  EXPECT_EQ(lines.size(), static_cast<std::size_t>(kThreads * kPerThread));
  for (const std::string& line : lines) {
    EXPECT_TRUE(std::regex_match(line, kLineFormat)) << line;
  }
}

}  // namespace
