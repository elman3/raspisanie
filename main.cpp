#include <curl/curl.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>

#include "Logging/logger.h"
#include "schedule_logic.h"
#include "telegram_client.h"

namespace {

using nlohmann::json;

// Опорный понедельник нечётной недели семестра.
constexpr schedule_bot::CalendarDate kRefWeekDate{2026, 10, 5};

std::atomic<bool> g_running{true};

void HandleSignal(int /*signal*/) { g_running.store(false); }

std::size_t CountGroups(const json& db) {
  if (!db.is_object() || !db.contains("programs") ||
      !db["programs"].is_array()) {
    return 0;
  }
  std::size_t total_groups = 0;
  for (const auto& program : db["programs"]) {
    if (program.is_object() && program.contains("groups") &&
        program["groups"].is_array()) {
      total_groups += program["groups"].size();
    }
  }
  return total_groups;
}

void HandleUpdate(const schedule_bot::TelegramClient& client, const json& db,
                  const json& update) {
  if (update.contains("callback_query")) {
    const auto& query = update["callback_query"];
    if (query.contains("id")) {
      client.CallApi("answerCallbackQuery",
                     json{{"callback_query_id", query["id"]}});
    }

    if (!query.contains("data") || !query.contains("message")) {
      return;
    }

    const std::string telegram_id =
        (query.contains("from") && query["from"].is_object() &&
         query["from"].contains("id"))
            ? query["from"]["id"].dump()
            : "unknown";

    const schedule_bot::Screen screen = schedule_bot::RenderCallback(
        db, query["data"].get<std::string>(), kRefWeekDate,
        schedule_bot::TodayLocalDate(), telegram_id);

    const json response = client.CallApi(
        "editMessageText", json{
                               {"chat_id", query["message"]["chat"]["id"]},
                               {"message_id", query["message"]["message_id"]},
                               {"text", screen.text},
                               {"parse_mode", "HTML"},
                               {"reply_markup", screen.reply_markup},
                           });
    if (!response.value("ok", false)) {
      const int error_code = response.value("error_code", 0);
      const std::string description = response.value("description", "?");
      schedule_bot::LogError("telegram", "editMessageText failed, http_code=" +
                                             std::to_string(error_code) +
                                             ", description=" + description);
      std::cerr << "[edit] " << description << '\n';
    }
  } else if (update.contains("message")) {
    if (!update["message"].contains("chat") ||
        !update["message"]["chat"].contains("id")) {
      return;
    }
    const schedule_bot::Screen screen = schedule_bot::BuildStartScreen();
    client.CallApi("sendMessage",
                   json{
                       {"chat_id", update["message"]["chat"]["id"]},
                       {"text", screen.text},
                       {"reply_markup", screen.reply_markup},
                   });
  }
}

}  // namespace

int main(int argc, char** argv) {
  schedule_bot::LoggerOptions logger_options;
  logger_options.file_path = "logs/schedule_bot.log";
  const char* log_level_env = std::getenv("LOG_LEVEL");
  if (log_level_env != nullptr && *log_level_env != '\0') {
    schedule_bot::ParseLogLevel(log_level_env, &logger_options.min_level);
  }
  schedule_bot::InitLogger(logger_options);

  const char* token = std::getenv("BOT_TOKEN");
  if (token != nullptr && *token != '\0') {
    schedule_bot::RegisterSecret(token);
  }

  schedule_bot::LogInfo("main", "bot starting");

  if (token == nullptr || *token == '\0') {
    schedule_bot::LogError("main", "BOT_TOKEN is not set");
    std::cerr << "Задайте токен от BotFather: BOT_TOKEN=... ./schedule_bot "
                 "[schedule.json]\n";
    schedule_bot::ShutdownLogger();
    return 1;
  }

  const std::string schedule_path = argc > 1 ? argv[1] : "schedule.json";
  json db;
  {
    std::ifstream file(schedule_path);
    if (!file) {
      schedule_bot::LogError("main",
                             "failed to open schedule file: " + schedule_path);
      std::cerr << "Не могу открыть " << schedule_path
                << " (сначала запустите convert_schedule.py)\n";
      schedule_bot::ShutdownLogger();
      return 1;
    }
    db = json::parse(file, nullptr, false);
    if (db.is_discarded() || !db.contains("programs") ||
        !db["programs"].is_array()) {
      schedule_bot::LogError(
          "main", "invalid or corrupted schedule json: " + schedule_path);
      std::cerr << "Файл " << schedule_path
                << " повреждён или имеет неверный формат\n";
      schedule_bot::ShutdownLogger();
      return 1;
    }
  }

  const std::size_t programs_count = db["programs"].size();
  const std::size_t groups_count = CountGroups(db);
  schedule_bot::LogInfo(
      "main", "schedule loaded: programs=" + std::to_string(programs_count) +
                  ", groups=" + std::to_string(groups_count));
  std::cout << "Загружено программ: " << programs_count << '\n';

  std::signal(SIGINT, HandleSignal);
  std::signal(SIGTERM, HandleSignal);

  curl_global_init(CURL_GLOBAL_DEFAULT);
  schedule_bot::TelegramClient client(token);
  client.CallApi("deleteWebhook", json{{"drop_pending_updates", false}});

  long long offset = 0;
  schedule_bot::LogInfo("main", "bot started");
  std::cout << "Бот запущен. Ctrl+C для остановки.\n";
  while (g_running.load()) {
    const json response = client.CallApi(
        "getUpdates",
        json{
            {"offset", offset},
            {"timeout", 30},
            {"allowed_updates", json::array({"message", "callback_query"})},
        },
        45);

    if (!g_running.load()) {
      break;
    }

    if (!response.value("ok", false) || !response.contains("result") ||
        !response["result"].is_array()) {
      schedule_bot::LogWarning("main", "invalid getUpdates response, retrying");
      std::this_thread::sleep_for(std::chrono::seconds(3));
      continue;
    }

    for (const auto& update : response["result"]) {
      if (!g_running.load()) {
        break;
      }
      offset = update["update_id"].get<long long>() + 1;
      try {
        HandleUpdate(client, db, update);
      } catch (const std::exception& ex) {
        schedule_bot::LogError(
            "main", std::string("unhandled update error: ") + ex.what());
        std::cerr << "[error] " << ex.what() << '\n';
      }
    }
  }

  schedule_bot::LogInfo("main", "bot stopped");
  curl_global_cleanup();
  schedule_bot::ShutdownLogger();
  return 0;
}