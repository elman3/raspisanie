#include "logger.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <regex>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <syslog.h>
#endif

namespace schedule_bot {
namespace {

constexpr char kRedacted[] = "[REDACTED]";
constexpr int kMinSecretLength = 8;

struct State {
  std::mutex mutex;
  LogLevel min_level = LogLevel::kInfo;
  bool log_to_console = true;
  std::string file_path;
  std::size_t max_file_bytes = 0;
  std::size_t bytes_written = 0;
  bool syslog_open = false;
  std::string syslog_ident;
  std::ofstream file;
  std::mutex secrets_mutex;
  std::vector<std::string> secrets;
};

State& GetState() {
  static State* state = new State();
  return *state;
}

std::string ReplaceAll(std::string text, const std::string& from,
                       const std::string& to) {
  if (from.empty()) return text;
  std::size_t pos = 0;
  while ((pos = text.find(from, pos)) != std::string::npos) {
    text.replace(pos, from.size(), to);
    pos += to.size();
  }
  return text;
}

std::string SingleLine(std::string text) {
  for (char& c : text) {
    if (c == '\n' || c == '\r') c = ' ';
  }
  return text;
}

bool EnvFlagEnabled(const char* name) {
  const char* value = std::getenv(name);
  if (value == nullptr) return false;
  const std::string text = value;
  return text == "1" || text == "true" || text == "TRUE" || text == "yes";
}

void CloseSyslog(State* state) {
#ifndef _WIN32
  if (state->syslog_open) closelog();
#endif
  state->syslog_open = false;
}

void OpenSyslog(State* state, const std::string& ident) {
#ifndef _WIN32
  state->syslog_ident = ident.empty() ? "schedule_bot" : ident;
  openlog(state->syslog_ident.c_str(), LOG_PID, LOG_USER);
  state->syslog_open = true;
#else
  (void)state;
  (void)ident;
  std::cerr << "[logger] syslog is not available on this platform, ignored"
            << std::endl;
#endif
}

bool OpenFile(State* state) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(state->file_path, ec);
  state->bytes_written = ec ? 0 : static_cast<std::size_t>(size);
  state->file.open(state->file_path, std::ios::out | std::ios::app);
  return state->file.is_open();
}

void RotateIfNeeded(State* state) {
  if (state->max_file_bytes == 0 ||
      state->bytes_written < state->max_file_bytes) {
    return;
  }
  state->file.close();
  const std::string old_path = state->file_path + ".1";
  std::remove(old_path.c_str());
  std::rename(state->file_path.c_str(), old_path.c_str());
  OpenFile(state);
}

}  // namespace

const char* LogLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::kDebug:
      return "DEBUG";
    case LogLevel::kInfo:
      return "INFO";
    case LogLevel::kWarning:
      return "WARNING";
    case LogLevel::kError:
      return "ERROR";
  }
  return "UNKNOWN";
}

bool SyslogSupported() {
#ifndef _WIN32
  return true;
#else
  return false;
#endif
}

int SyslogPriority(LogLevel level) {
  switch (level) {
    case LogLevel::kDebug:
      return 7;
    case LogLevel::kInfo:
      return 6;
    case LogLevel::kWarning:
      return 4;
    case LogLevel::kError:
      return 3;
  }
  return 6;
}

bool ParseLogLevel(const std::string& text, LogLevel* level) {
  std::string lower = text;
  std::transform(
      lower.begin(), lower.end(), lower.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower == "debug") {
    *level = LogLevel::kDebug;
  } else if (lower == "info") {
    *level = LogLevel::kInfo;
  } else if (lower == "warning" || lower == "warn") {
    *level = LogLevel::kWarning;
  } else if (lower == "error") {
    *level = LogLevel::kError;
  } else {
    return false;
  }
  return true;
}

void RegisterSecret(const std::string& secret) {
  if (secret.size() < kMinSecretLength) return;
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.secrets_mutex);
  state.secrets.push_back(secret);
}

std::string RedactSecrets(const std::string& text) {
  State& state = GetState();
  std::string result = text;
  {
    std::lock_guard<std::mutex> lock(state.secrets_mutex);
    for (const std::string& secret : state.secrets) {
      result = ReplaceAll(result, secret, kRedacted);
    }
  }
  static const std::regex kTokenPattern("[0-9]{6,}:[A-Za-z0-9_-]{30,}");
  return std::regex_replace(result, kTokenPattern, kRedacted);
}

std::string FormatLogLine(LogLevel level, const std::string& source,
                          const std::string& message, std::time_t when) {
  std::tm local_time{};
#ifdef _WIN32
  localtime_s(&local_time, &when);
#else
  localtime_r(&when, &local_time);
#endif
  char time_text[32];
  std::strftime(time_text, sizeof(time_text), "%Y-%m-%d %H:%M:%S", &local_time);

  std::string line = time_text;
  line += " [";
  line += LogLevelName(level);
  line += "] ";
  line += RedactSecrets(SingleLine(source));
  line += ": ";
  line += RedactSecrets(SingleLine(message));
  return line;
}

std::string FormatSyslogMessage(const std::string& source,
                                const std::string& message) {
  return RedactSecrets(SingleLine(source)) + ": " +
         RedactSecrets(SingleLine(message));
}

bool InitLogger(const LoggerOptions& options) {
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.file.is_open()) state.file.close();
  CloseSyslog(&state);
  if (options.log_to_syslog || EnvFlagEnabled("LOG_SYSLOG")) {
    OpenSyslog(&state, options.syslog_ident);
  }
  state.min_level = options.min_level;
  state.log_to_console = options.log_to_console;
  state.file_path = options.file_path;
  state.max_file_bytes = options.max_file_bytes;
  state.bytes_written = 0;
  if (state.file_path.empty()) return true;

  const auto parent = std::filesystem::path(state.file_path).parent_path();
  if (!parent.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
  }
  if (!OpenFile(&state)) {
    std::cerr << "[logger] cannot open log file: " << state.file_path
              << ", logging to console only" << std::endl;
    state.file_path.clear();
    state.log_to_console = true;
    return false;
  }
  return true;
}

void ShutdownLogger() {
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.file.is_open()) state.file.close();
  CloseSyslog(&state);
  state.file_path.clear();
  state.min_level = LogLevel::kInfo;
  state.log_to_console = true;
  state.max_file_bytes = 0;
  state.bytes_written = 0;
}

void Log(LogLevel level, const std::string& source,
         const std::string& message) {
  State& state = GetState();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (static_cast<int>(level) < static_cast<int>(state.min_level)) return;

  const std::string line =
      FormatLogLine(level, source, message, std::time(nullptr));
  if (state.log_to_console) std::cerr << line << std::endl;
#ifndef _WIN32
  if (state.syslog_open) {
    syslog(SyslogPriority(level), "%s",
           FormatSyslogMessage(source, message).c_str());
  }
#endif
  if (state.file.is_open()) {
    RotateIfNeeded(&state);
    if (state.file.is_open()) {
      state.file << line << '\n';
      state.file.flush();
      state.bytes_written += line.size() + 1;
    }
  }
}

void LogDebug(const std::string& source, const std::string& message) {
  Log(LogLevel::kDebug, source, message);
}
void LogInfo(const std::string& source, const std::string& message) {
  Log(LogLevel::kInfo, source, message);
}
void LogWarning(const std::string& source, const std::string& message) {
  Log(LogLevel::kWarning, source, message);
}
void LogError(const std::string& source, const std::string& message) {
  Log(LogLevel::kError, source, message);
}

}  // namespace schedule_bot
