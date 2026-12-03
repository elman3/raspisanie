#ifndef SCHEDULE_BOT_SCHEDULE_LOGIC_H_
#define SCHEDULE_BOT_SCHEDULE_LOGIC_H_

#include <cstddef>
#include <ctime>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace schedule_bot {

enum class WeekParity {
  kOdd = 1,   // Нечётная неделя (нч).
  kEven = 2,  // Чётная неделя (чн).
};

struct CalendarDate {
  int year = 2026;
  int month = 10;  // 1..12
  int day = 5;     // 1..31
};

struct Screen {
  std::string text;
  nlohmann::json reply_markup;
};

inline constexpr std::size_t kMaxTelegramMessageBytes = 3900;

extern const std::vector<std::string> kDays;

// Возвращает kOdd (1) или kEven (2) относительно опорного понедельника
// ref_date.
WeekParity ComputeWeekParity(const CalendarDate& ref_date,
                             const CalendarDate& target_date);

CalendarDate TodayLocalDate();

// Экранирует спецсимволы для parse_mode=HTML.
std::string EscapeHtml(const std::string& input);

// Безопасно обрезает UTF-8 строку до max_bytes байт, не разрывая кодовые точки.
std::string CutUtf8(std::string text, std::size_t max_bytes);

// Построение экранов диалога по данным расписания db.
Screen BuildStartScreen();
Screen BuildProgramsScreen(const nlohmann::json& db);
Screen BuildGroupsScreen(const nlohmann::json& db, int program_index);
Screen BuildDaysScreen(const nlohmann::json& db, int program_index,
                       int group_index);
Screen BuildScheduleScreen(const nlohmann::json& db, int program_index,
                           int group_index, int day_index, WeekParity parity);

// Преобразует callback_data в целевой экран. При некорректных данных
// возвращает экран выбора программ.
Screen RenderCallback(const nlohmann::json& db,
                      const std::string& callback_data,
                      const CalendarDate& ref_date,
                      const CalendarDate& today_date);

}  // namespace schedule_bot

#endif  // SCHEDULE_BOT_SCHEDULE_LOGIC_H_