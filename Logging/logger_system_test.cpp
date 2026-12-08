#include <catch2/catch_test_macros.hpp>
#include <chrono>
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

bool Contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

class CleanRun {
 public:
  explicit CleanRun(const std::string& name)
      : original_dir_(fs::current_path()) {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    work_dir_ = fs::temp_directory_path() /
                ("bot_system_test_" + name + "_" + std::to_string(stamp));
    fs::create_directories(work_dir_);
    fs::current_path(work_dir_);
    SetEnv("BOT_TOKEN", "");
    SetEnv("LOG_LEVEL", "");
    SetEnv("LOG_SYSLOG", "");
  }
  ~CleanRun() {
    SetEnv("BOT_TOKEN", "");
    SetEnv("LOG_LEVEL", "");
    SetEnv("LOG_SYSLOG", "");
    fs::current_path(original_dir_);
    std::error_code ec;
    fs::remove_all(work_dir_, ec);
  }
  CleanRun(const CleanRun&) = delete;
  CleanRun& operator=(const CleanRun&) = delete;

 private:
  fs::path original_dir_;
  fs::path work_dir_;
};

}  // namespace

TEST_CASE("Missing token exits with error and logs it", "[system][logging]") {
  CleanRun run("missing_token");
  CHECK(RunBot("schedule.json") != 0);
  const std::string log = ReadLog();
  INFO(log);
  CHECK(Contains(log, "[INFO] main: bot starting"));
  CHECK(Contains(log, "[ERROR] main: BOT_TOKEN is not set"));
}

TEST_CASE("Missing schedule file is logged as error", "[system][logging]") {
  CleanRun run("missing_schedule");
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  CHECK(RunBot("no_such_schedule.json") != 0);
  CHECK(Contains(ReadLog(), "[ERROR] main: failed to open schedule file"));
}

TEST_CASE("Corrupted schedule file is logged as error", "[system][logging]") {
  CleanRun run("corrupted_schedule");
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  std::ofstream("broken.json") << "{ this is not json";
  CHECK(RunBot("broken.json") != 0);
  CHECK(Contains(ReadLog(), "invalid or corrupted schedule json"));
}

TEST_CASE("JSON without programs is rejected", "[system][logging]") {
  CleanRun run("no_programs");
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  std::ofstream("empty.json") << R"({"something": []})";
  CHECK(RunBot("empty.json") != 0);
  CHECK(Contains(ReadLog(), "invalid or corrupted schedule json"));
}

TEST_CASE("Token never appears in log file", "[system][logging][redact]") {
  CleanRun run("token_hidden");
  SetEnv("BOT_TOKEN", "TESTTOKEN-1234567890");
  CHECK(RunBot("missing_TESTTOKEN-1234567890.json") != 0);
  const std::string log = ReadLog();
  INFO(log);
  CHECK_FALSE(Contains(log, "TESTTOKEN-1234567890"));
  CHECK(Contains(log, "[REDACTED]"));
}

TEST_CASE("LOG_LEVEL ERROR hides info lines", "[system][logging]") {
  CleanRun run("level_error");
  SetEnv("LOG_LEVEL", "ERROR");
  CHECK(RunBot("schedule.json") != 0);
  const std::string log = ReadLog();
  INFO(log);
  CHECK_FALSE(Contains(log, "[INFO]"));
  CHECK(Contains(log, "[ERROR] main: BOT_TOKEN is not set"));
}

TEST_CASE("Every log line has one format", "[system][logging]") {
  CleanRun run("line_format");
  CHECK(RunBot("schedule.json") != 0);
  std::ifstream file("logs/schedule_bot.log");
  std::string line;
  int count = 0;
  while (std::getline(file, line)) {
    ++count;
    INFO(line);
    REQUIRE(line.size() >= 21);
    CHECK(line[4] == '-');
    CHECK(line[13] == ':');
    CHECK(line[20] == '[');
  }
  CHECK(count >= 2);
}

TEST_CASE("LOG_SYSLOG does not break file logging",
          "[system][logging][syslog]") {
  CleanRun run("syslog_env");
  SetEnv("LOG_SYSLOG", "1");
  CHECK(RunBot("schedule.json") != 0);
  CHECK(Contains(ReadLog(), "[ERROR] main: BOT_TOKEN is not set"));
}
