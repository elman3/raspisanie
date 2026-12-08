#ifndef LOGGER_H
#define LOGGER_H

#include <cstddef>
#include <ctime>
#include <string>

namespace schedule_bot {

enum class LogLevel { kDebug = 0, kInfo = 1, kWarning = 2, kError = 3 };

struct LoggerOptions {
  std::string file_path;
  LogLevel min_level = LogLevel::kInfo;
  bool log_to_console = true;
  std::size_t max_file_bytes = 1024 * 1024;
  bool log_to_syslog = false;
  std::string syslog_ident = "schedule_bot";
};

bool InitLogger(const LoggerOptions& options);
void ShutdownLogger();
void RegisterSecret(const std::string& secret);
void Log(LogLevel level, const std::string& source, const std::string& message);

void LogDebug(const std::string& source, const std::string& message);
void LogInfo(const std::string& source, const std::string& message);
void LogWarning(const std::string& source, const std::string& message);
void LogError(const std::string& source, const std::string& message);

const char* LogLevelName(LogLevel level);
bool SyslogSupported();
int SyslogPriority(LogLevel level);
std::string FormatSyslogMessage(const std::string& source,
                                const std::string& message);
bool ParseLogLevel(const std::string& text, LogLevel* level);
std::string RedactSecrets(const std::string& text);
std::string FormatLogLine(LogLevel level, const std::string& source,
                          const std::string& message, std::time_t when);

}  // namespace schedule_bot
#endif
