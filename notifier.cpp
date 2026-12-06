#include "notifier.h"

#include <algorithm>
#include <ctime>
#include <unordered_map>
#include <utility>

#include "Logging/logger.h"

namespace schedule_bot {
namespace {

using nlohmann::json;

constexpr char kSource[] = "notifier";

std::string TwoDigits(int value) {
  return (value < 10 ? "0" : "") + std::to_string(value);
}

bool IsSameDate(const CalendarDate& a, const CalendarDate& b) {
  return a.year == b.year && a.month == b.month && a.day == b.day;
}

bool FindGroup(const json& db, const std::string& name, int* program_index,
               int* group_index) {
  if (!db.is_object() || !db.contains("programs") ||
      !db["programs"].is_array()) {
    return false;
  }
  int p = 0;
  for (const auto& program : db["programs"]) {
    if (program.is_object() && program.contains("groups") &&
        program["groups"].is_array()) {
      int g = 0;
      for (const auto& group : program["groups"]) {
        if (group.is_object() && group.contains("name") &&
            group["name"].is_string() &&
            group["name"].get<std::string>() == name) {
          *program_index = p;
          *group_index = g;
          return true;
        }
        ++g;
      }
    }
    ++p;
  }
  return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// InMemorySubscriberStorage
// ---------------------------------------------------------------------------

void InMemorySubscriberStorage::AddSubscriber(long long chat_id,
                                              const std::string& group_name) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (auto& subscriber : subscribers_) {
    if (subscriber.chat_id == chat_id) {
      subscriber.group_name = group_name;
      return;
    }
  }
  subscribers_.push_back(Subscriber{chat_id, group_name});
}

std::vector<Subscriber> InMemorySubscriberStorage::GetSubscribers() {
  std::lock_guard<std::mutex> lock(mutex_);
  return subscribers_;
}

void InMemorySubscriberStorage::MarkBlocked(long long chat_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  subscribers_.erase(
      std::remove_if(subscribers_.begin(), subscribers_.end(),
                     [chat_id](const Subscriber& s) {
                       return s.chat_id == chat_id;
                     }),
      subscribers_.end());
}

// ---------------------------------------------------------------------------
// Вспомогательные функции
// ---------------------------------------------------------------------------

SendResult ClassifyTelegramResponse(const json& response) {
  SendResult result;
  if (!response.is_object() || response.empty()) {
    // CallApi возвращает пустой объект при сетевом сбое.
    result.status = SendStatus::kRetry;
    return result;
  }
  if (response.value("ok", false)) {
    return result;
  }

  const int code = response.value("error_code", 0);
  if (code == 403) {
    result.status = SendStatus::kBlocked;
  } else if (code == 429) {
    result.status = SendStatus::kRetry;
    result.retry_after_sec = 5;
    if (response.contains("parameters") && response["parameters"].is_object()) {
      const int retry_after = response["parameters"].value("retry_after", 0);
      if (retry_after > 0) {
        result.retry_after_sec = retry_after;
      }
    }
  } else if (code >= 500) {
    result.status = SendStatus::kRetry;
  } else {
    result.status = SendStatus::kFailed;
  }
  return result;
}

MessageBuilder MakeScheduleMessageBuilder(const json& db,
                                          const CalendarDate& ref_week_date) {
  return [&db, ref_week_date](const std::string& group_name,
                              const CalendarDate& date) -> std::string {
    int program_index = 0;
    int group_index = 0;
    if (!FindGroup(db, group_name, &program_index, &group_index)) {
      return "";
    }
    const int day_index = (DayOfWeek(date) + 6) % 7;  // 0 - понедельник.
    if (static_cast<std::size_t>(day_index) >= kDays.size()) {
      return "";
    }
    const WeekParity parity = ComputeWeekParity(ref_week_date, date);
    const Screen screen = BuildScheduleScreen(db, program_index, group_index,
                                              day_index, parity);
    return "Доброе утро! Расписание на сегодня:\n\n" + screen.text;
  };
}

LocalTime CurrentLocalTime() {
  const std::time_t now = std::time(nullptr);
  std::tm tm_value{};
#ifdef _WIN32
  localtime_s(&tm_value, &now);
#else
  localtime_r(&now, &tm_value);
#endif
  LocalTime result;
  result.date = CalendarDate{tm_value.tm_year + 1900, tm_value.tm_mon + 1,
                             tm_value.tm_mday};
  result.hour = tm_value.tm_hour;
  result.minute = tm_value.tm_min;
  return result;
}

int DayOfWeek(const CalendarDate& date) {
  // Алгоритм Саката: 0 - воскресенье.
  static const int kOffsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int year = date.year;
  if (date.month < 3) {
    year -= 1;
  }
  return (year + year / 4 - year / 100 + year / 400 + kOffsets[date.month - 1] +
          date.day) %
         7;
}

// ---------------------------------------------------------------------------
// Notifier
// ---------------------------------------------------------------------------

Notifier::Notifier(SubscriberStorage& storage, MessageBuilder builder,
                   MessageSender sender, NotifierOptions options,
                   SleepFn sleep)
    : storage_(storage),
      builder_(std::move(builder)),
      sender_(std::move(sender)),
      options_(options),
      sleep_(std::move(sleep)) {
  if (!sleep_) {
    sleep_ = [](std::chrono::milliseconds duration) {
      std::this_thread::sleep_for(duration);
    };
  }
}

Notifier::~Notifier() { Stop(); }

void Notifier::Start() {
  if (thread_.joinable()) {
    return;
  }
  stop_.store(false);
  thread_ = std::thread([this] { Loop(); });
  LogInfo(kSource, "notifier started, broadcast time=" +
                       TwoDigits(options_.hour) + ":" +
                       TwoDigits(options_.minute));
}

void Notifier::Stop() {
  if (!thread_.joinable()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(cv_mutex_);
    stop_.store(true);
  }
  cv_.notify_all();
  thread_.join();
  LogInfo(kSource, "notifier stopped");
}

void Notifier::Loop() {
  while (!stop_.load()) {
    Tick(CurrentLocalTime());
    std::unique_lock<std::mutex> lock(cv_mutex_);
    cv_.wait_for(lock, options_.tick_interval,
                 [this] { return stop_.load(); });
  }
}

bool Notifier::Tick(const LocalTime& now) {
  const int target_minutes = options_.hour * 60 + options_.minute;
  const int late_minutes = now.hour * 60 + now.minute - target_minutes;
  if (late_minutes < 0 || late_minutes > options_.late_tolerance_min) {
    return false;
  }
  if (has_sent_ && IsSameDate(last_sent_date_, now.date)) {
    return false;
  }
  has_sent_ = true;
  last_sent_date_ = now.date;
  RunDailyBroadcast(now.date);
  return true;
}

SendResult Notifier::SendWithRetry(const Subscriber& subscriber,
                                   const std::string& text) {
  SendResult result;
  for (int attempt = 1; attempt <= options_.max_attempts; ++attempt) {
    result = sender_(subscriber.chat_id, text);
    if (result.status != SendStatus::kRetry) {
      return result;
    }
    if (attempt < options_.max_attempts) {
      const int delay_sec = result.retry_after_sec > 0
                                ? std::min(result.retry_after_sec, 60)
                                : 2 * attempt;
      sleep_(std::chrono::milliseconds(delay_sec * 1000));
    }
  }
  return result;
}

BroadcastStats Notifier::RunDailyBroadcast(const CalendarDate& date) {
  BroadcastStats stats;
  if (DayOfWeek(date) == 0) {
    LogInfo(kSource, "sunday, daily broadcast skipped");
    return stats;
  }

  const std::vector<Subscriber> subscribers = storage_.GetSubscribers();
  LogInfo(kSource, "daily broadcast started, subscribers=" +
                       std::to_string(subscribers.size()));

  // Текст одинаков для всей группы, поэтому собираем его один раз.
  std::unordered_map<std::string, std::string> texts;

  for (const Subscriber& subscriber : subscribers) {
    if (stop_.load()) {
      break;
    }

    auto it = texts.find(subscriber.group_name);
    if (it == texts.end()) {
      std::string text = builder_(subscriber.group_name, date);
      if (text.empty()) {
        LogWarning(kSource, "no schedule for group, subscribers skipped: " +
                                subscriber.group_name);
      }
      it = texts.emplace(subscriber.group_name, std::move(text)).first;
    }
    if (it->second.empty()) {
      ++stats.skipped;
      continue;
    }

    const SendResult result = SendWithRetry(subscriber, it->second);
    switch (result.status) {
      case SendStatus::kOk:
        ++stats.sent;
        break;
      case SendStatus::kBlocked:
        ++stats.blocked;
        storage_.MarkBlocked(subscriber.chat_id);
        LogWarning(kSource, "subscriber blocked the bot, subscription "
                            "disabled, telegram_id=" +
                                std::to_string(subscriber.chat_id));
        break;
      default:
        ++stats.failed;
        LogError(kSource, "broadcast send failed, telegram_id=" +
                              std::to_string(subscriber.chat_id));
        break;
    }
    sleep_(options_.send_interval);
  }

  LogInfo(kSource, "daily broadcast finished: sent=" +
                       std::to_string(stats.sent) +
                       ", blocked=" + std::to_string(stats.blocked) +
                       ", failed=" + std::to_string(stats.failed) +
                       ", skipped=" + std::to_string(stats.skipped));
  return stats;
}

}  // namespace schedule_bot
