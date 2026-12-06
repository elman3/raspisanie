#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#ifdef __INTELLISENSE__
#define SCHEDULE_BOT_EXE "schedule_bot"
#endif

#ifndef SCHEDULE_BOT_EXE
#error "SCHEDULE_BOT_EXE must be defined by CMake"
#endif

namespace {

namespace fs = std::filesystem;

void SetEnv(const std::string& name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name.c_str(),
            value.c_str());
#else
  if (value.empty()) {
    unsetenv(name.c_str());
  } else {
    setenv(name.c_str(), value.c_str(), 1);
  }
#endif
}


int RunBot(const std::string& argument) {
#ifdef _WIN32
  const std::string command =
      "\"\"" SCHEDULE_BOT_EXE "\" \"" + argument + "\" >NUL 2>&1\"";
  return std::system(command.c_str());
#else
  const std::string command =
      "\"" SCHEDULE_BOT_EXE "\" \"" + argument + "\" >/dev/null 2>&1";
  const int status = std::system(command.c_str());
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

std::string ReadLog() {
  std::ifstream file("logs/schedule_bot.log", std::ios::binary);
  std::stringstream buffer;
  buffer << file.rdbuf();
  return buffer.str();
}

class SystemLoggingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    original_dir_ = fs::current_path();
    work_dir_ =
        fs::temp_directory_path() /
        ("bot_system_test_" +
         std::string(
             ::testing::UnitTest::GetInstance()->current_test_info()->name()));
    fs::remove_all(work_dir_);
    fs::create_directories(work_dir_);
    fs::current_path(work_dir_);
    SetEnv("BOT_TOKEN", "");
    SetEnv("LOG_LEVEL", "");
  }

  void TearDown() override {
    SetEnv("BOT_TOKEN", "");
    SetEnv("LOG_LEVEL", "");
    fs::current_path(original_dir_);
    std::error_code ec;
    fs::remove_all(work_dir_, ec);
  }

  fs::path original_dir_;
  fs::path work_dir_;
};

TEST_F(SystemLoggingTest, MissingTokenExitsWithErrorAndLogsIt) {
  EXPECT_NE(RunBot("schedule.json"), 0);
  const std::string log = ReadLog();
  EXPECT_NE(log.find("[INFO] main: bot starting"), std::string::npos) << log;
  EXPECT_NE(log.find("[ERROR] main: BOT_TOKEN is not set"), std::string::npos)
      << log;
}

TEST_F(SystemLoggingTest, MissingScheduleFileLogsError) {
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  EXPECT_NE(RunBot("no_such_schedule.json"), 0);
  EXPECT_NE(ReadLog().find("[ERROR] main: failed to open schedule file"),
            std::string::npos);
}

TEST_F(SystemLoggingTest, CorruptedScheduleFileLogsError) {
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  std::ofstream("broken.json") << "{ this is not json";
  EXPECT_NE(RunBot("broken.json"), 0);
  EXPECT_NE(ReadLog().find("invalid or corrupted schedule json"),
            std::string::npos);
}

TEST_F(SystemLoggingTest, JsonWithoutProgramsIsRejected) {
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  std::ofstream("empty.json") << R"({"something": []})";
  EXPECT_NE(RunBot("empty.json"), 0);
  EXPECT_NE(ReadLog().find("invalid or corrupted schedule json"),
            std::string::npos);
}

TEST_F(SystemLoggingTest, TokenNeverAppearsInLogFile) {
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  EXPECT_NE(RunBot("missing_TESTTOKEN-1234567890.json"), 0);
  const std::string log = ReadLog();
  EXPECT_EQ(log.find("TESTTOKEN-1234567890"), std::string::npos) << log;
  EXPECT_NE(log.find("[REDACTED]"), std::string::npos) << log;
}

TEST_F(SystemLoggingTest, LogLevelErrorHidesInfoLines) {
  SetEnv("LOG_LEVEL", "ERROR");
  EXPECT_NE(RunBot("schedule.json"), 0);
  const std::string log = ReadLog();
  EXPECT_EQ(log.find("[INFO]"), std::string::npos) << log;
  EXPECT_NE(log.find("[ERROR] main: BOT_TOKEN is not set"), std::string::npos)
      << log;
}

TEST_F(SystemLoggingTest, EveryLineHasOneFormat) {
  EXPECT_NE(RunBot("schedule.json"), 0);
  std::ifstream file("logs/schedule_bot.log");
  std::string line;
  int count = 0;
  while (std::getline(file, line)) {
    ++count;
    ASSERT_GE(line.size(), 21U) << line;
    EXPECT_EQ(line[4], '-') << line;
    EXPECT_EQ(line[13], ':') << line;
    EXPECT_EQ(line[20], '[') << line;
  }
  EXPECT_GE(count, 2);
}

}  // namespace
