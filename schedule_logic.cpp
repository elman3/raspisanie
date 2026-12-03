#include "schedule_logic.h"

#include <sstream>
#include <utility>

#include "Logging/logger.h"

namespace schedule_bot {
namespace {

using nlohmann::json;

const std::vector<std::string> kDayNames = {
    "Понедельник", "Вторник", "Среда", "Четверг", "Пятница", "Суббота",
};

// Переводит григорианскую дату в число дней с эпохи (алгоритм Говарда Хинца).
long long DaysFromCivil(int y, int m, int d) {
  y -= m <= 2 ? 1 : 0;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy =
      (153U * static_cast<unsigned>(m > 2 ? m - 3 : m + 9) + 2U) / 5U +
      static_cast<unsigned>(d) - 1U;
  const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
  return static_cast<long long>(era) * 146097LL + static_cast<long long>(doe) -
         719468LL;
}

std::vector<std::string> SplitString(const std::string& str, char delimiter) {
  std::vector<std::string> parts;
  std::string token;
  std::istringstream stream(str);
  while (std::getline(stream, token, delimiter)) {
    parts.push_back(token);
  }
  return parts;
}

bool ParseInt(const std::string& str, int& value) {
  if (str.empty()) {
    return false;
  }
  try {
    std::size_t parsed_chars = 0;
    value = std::stoi(str, &parsed_chars);
    return parsed_chars == str.size();
  } catch (...) {
    return false;
  }
}

json MakeButton(const std::string& text, const std::string& callback_data) {
  return json{
      {"text", text},
      {"callback_data", callback_data},
  };
}

json MakeGrid(const std::vector<json>& buttons, std::size_t per_row) {
  json rows = json::array();
  json current_row = json::array();
  for (const auto& button : buttons) {
    current_row.push_back(button);
    if (current_row.size() == per_row) {
      rows.push_back(current_row);
      current_row = json::array();
    }
  }
  if (!current_row.empty()) {
    rows.push_back(current_row);
  }
  return rows;
}

json MakeInlineKeyboard(const json& rows) {
  return json{{"inline_keyboard", rows}};
}

bool HasPrograms(const json& db) {
  return db.is_object() && db.contains("programs") && db["programs"].is_array();
}

bool IsValidProgram(const json& db, int program_index) {
  if (!HasPrograms(db)) {
    return false;
  }
  const auto& programs = db["programs"];
  return program_index >= 0 &&
         program_index < static_cast<int>(programs.size()) &&
         programs[program_index].contains("groups") &&
         programs[program_index]["groups"].is_array();
}

bool IsValidGroup(const json& db, int program_index, int group_index) {
  if (!IsValidProgram(db, program_index)) {
    return false;
  }
  const auto& groups = db["programs"][program_index]["groups"];
  return group_index >= 0 && group_index < static_cast<int>(groups.size());
}

bool IsValidDay(int day_index) {
  return day_index >= 0 && day_index < static_cast<int>(kDayNames.size());
}

std::string GetGroupName(const json& db, int program_index, int group_index) {
  return db["programs"][program_index]["groups"][group_index].value("name", "");
}

}  // namespace

const std::vector<std::string>& kDays = kDayNames;

WeekParity ComputeWeekParity(const CalendarDate& ref_date,
                             const CalendarDate& target_date) {
  const long long days =
      DaysFromCivil(target_date.year, target_date.month, target_date.day) -
      DaysFromCivil(ref_date.year, ref_date.month, ref_date.day);
  long long weeks = days / 7;
  if (days < 0 && days % 7 != 0) {
    --weeks;
  }
  const long long mod = ((weeks % 2) + 2) % 2;
  return (mod == 0) ? WeekParity::kOdd : WeekParity::kEven;
}

CalendarDate TodayLocalDate() {
  const std::time_t now = std::time(nullptr);
  std::tm local_tm{};
#if defined(_WIN32)
  localtime_s(&local_tm, &now);
#else
  localtime_r(&now, &local_tm);
#endif
  return CalendarDate{
      local_tm.tm_year + 1900,
      local_tm.tm_mon + 1,
      local_tm.tm_mday,
  };
}

std::string EscapeHtml(const std::string& input) {
  std::string escaped;
  escaped.reserve(input.size());
  for (char ch : input) {
    switch (ch) {
      case '&':
        escaped += "&amp;";
        break;
      case '<':
        escaped += "&lt;";
        break;
      case '>':
        escaped += "&gt;";
        break;
      default:
        escaped += ch;
        break;
    }
  }
  return escaped;
}

std::string CutUtf8(std::string text, std::size_t max_bytes) {
  if (text.size() <= max_bytes) {
    return text;
  }
  std::size_t cut_pos = max_bytes;
  while (cut_pos > 0 &&
         (static_cast<unsigned char>(text[cut_pos]) & 0xC0U) == 0x80U) {
    --cut_pos;
  }
  return text.substr(0, cut_pos) + "…";
}

Screen BuildStartScreen() {
  json rows = json::array();
  rows.push_back(json::array({MakeButton("📅 Да, хочу!", "s")}));
  return Screen{
      "Привет! 👋\nХочешь узнать своё расписание?",
      MakeInlineKeyboard(rows),
  };
}

Screen BuildProgramsScreen(const json& db) {
  std::vector<json> buttons;
  if (HasPrograms(db)) {
    const auto& programs = db["programs"];
    buttons.reserve(programs.size());
    for (std::size_t i = 0; i < programs.size(); ++i) {
      buttons.push_back(
          MakeButton(programs[i].value("name", ""), "p:" + std::to_string(i)));
    }
  }
  return Screen{
      "Выбери программу:",
      MakeInlineKeyboard(MakeGrid(buttons, 3)),
  };
}

Screen BuildGroupsScreen(const json& db, int program_index) {
  if (!IsValidProgram(db, program_index)) {
    return BuildProgramsScreen(db);
  }
  const auto& program = db["programs"][program_index];
  const auto& groups = program["groups"];
  std::vector<json> buttons;
  buttons.reserve(groups.size());
  for (std::size_t j = 0; j < groups.size(); ++j) {
    buttons.push_back(MakeButton(
        groups[j].value("name", ""),
        "g:" + std::to_string(program_index) + ":" + std::to_string(j)));
  }
  json rows = MakeGrid(buttons, 2);
  rows.push_back(json::array({MakeButton("⬅️ Назад", "s")}));

  const std::string program_name = program.value("name", "");
  return Screen{
      "Программа: <b>" + EscapeHtml(program_name) + "</b>\nВыбери группу:",
      MakeInlineKeyboard(rows),
  };
}

Screen BuildDaysScreen(const json& db, int program_index, int group_index) {
  if (!IsValidGroup(db, program_index, group_index)) {
    return BuildProgramsScreen(db);
  }
  const std::string prefix =
      std::to_string(program_index) + ":" + std::to_string(group_index) + ":";
  std::vector<json> buttons;
  buttons.reserve(kDayNames.size());
  for (std::size_t k = 0; k < kDayNames.size(); ++k) {
    buttons.push_back(
        MakeButton(kDayNames[k], "d:" + prefix + std::to_string(k)));
  }
  json rows = MakeGrid(buttons, 2);
  rows.push_back(json::array(
      {MakeButton("⬅️ Назад", "p:" + std::to_string(program_index))}));

  return Screen{
      "Группа: <b>" + EscapeHtml(GetGroupName(db, program_index, group_index)) +
          "</b>\nВыбери день недели:",
      MakeInlineKeyboard(rows),
  };
}

Screen BuildScheduleScreen(const json& db, int program_index, int group_index,
                           int day_index, WeekParity parity) {
  if (!IsValidGroup(db, program_index, group_index) || !IsValidDay(day_index)) {
    return BuildProgramsScreen(db);
  }

  const std::string& day_name = kDayNames[day_index];
  const auto& group = db["programs"][program_index]["groups"][group_index];
  const int week_num = static_cast<int>(parity);

  std::string text = "<b>" + EscapeHtml(group.value("name", "")) + "</b>\n" +
                     day_name + " · " +
                     (parity == WeekParity::kOdd ? "нечётная неделя (нч)"
                                                 : "чётная неделя (чн)") +
                     "\n\n";

  int shown = 0;
  if (group.contains("days") && group["days"].is_object() &&
      group["days"].contains(day_name) && group["days"][day_name].is_array()) {
    for (const auto& lesson : group["days"][day_name]) {
      const std::string week_tag = lesson.value("week", "both");
      if ((week_tag == "odd" && week_num != 1) ||
          (week_tag == "even" && week_num != 2)) {
        continue;
      }

      const int pair_start = lesson.value("pair", 0);
      const int pair_end = lesson.value("pair_end", pair_start);
      std::string header = std::to_string(pair_start);
      if (pair_end > pair_start) {
        header += "–" + std::to_string(pair_end);
      }
      header += " пара";

      const std::string time_str = lesson.value("time", "");
      if (!time_str.empty()) {
        header += " · " + time_str;
      }

      text += "<b>" + EscapeHtml(header) + "</b>\n" +
              EscapeHtml(lesson.value("text", "")) + "\n\n";
      ++shown;
    }
  }

  if (shown == 0) {
    text += "В этот день занятий нет 🎉";
  }
  text = CutUtf8(std::move(text), kMaxTelegramMessageBytes);

  const WeekParity opposite_parity =
      (parity == WeekParity::kOdd) ? WeekParity::kEven : WeekParity::kOdd;
  const std::string base = std::to_string(program_index) + ":" +
                           std::to_string(group_index) + ":" +
                           std::to_string(day_index);
  const std::string group_back =
      "g:" + std::to_string(program_index) + ":" + std::to_string(group_index);

  json rows = json::array();
  rows.push_back(json::array({MakeButton(
      parity == WeekParity::kOdd ? "🔁 Чётная неделя" : "🔁 Нечётная неделя",
      "w:" + base + ":" + std::to_string(static_cast<int>(opposite_parity)))}));
  rows.push_back(json::array({MakeButton("📆 Другой день", group_back),
                              MakeButton("🏠 В начало", "s")}));

  return Screen{text, MakeInlineKeyboard(rows)};
}

Screen RenderCallback(const json& db, const std::string& callback_data,
                      const CalendarDate& ref_date,
                      const CalendarDate& today_date) {
  if (callback_data == "start") {
    return BuildStartScreen();
  }
  const std::vector<std::string> parts = SplitString(callback_data, ':');
  if (parts.empty() || parts[0] == "s") {
    return BuildProgramsScreen(db);
  }

  std::vector<int> args;
  args.reserve(parts.size() - 1);
  for (std::size_t i = 1; i < parts.size(); ++i) {
    int parsed = 0;
    if (!ParseInt(parts[i], parsed)) {
      return BuildProgramsScreen(db);
    }
    args.push_back(parsed);
  }

  const std::string& kind = parts[0];
  if (kind == "p" && args.size() == 1) {
    return BuildGroupsScreen(db, args[0]);
  }
  if (kind == "g" && args.size() == 2) {
    return BuildDaysScreen(db, args[0], args[1]);
  }
  if (kind == "d" && args.size() == 3) {
    return BuildScheduleScreen(db, args[0], args[1], args[2],
                               ComputeWeekParity(ref_date, today_date));
  }
  if (kind == "w" && args.size() == 4 && (args[3] == 1 || args[3] == 2)) {
    const WeekParity parity =
        (args[3] == 1) ? WeekParity::kOdd : WeekParity::kEven;
    return BuildScheduleScreen(db, args[0], args[1], args[2], parity);
  }
  return BuildProgramsScreen(db);
}
Screen RenderCallback(const json& db, const std::string& callback_data,
                      const CalendarDate& ref_date,
                      const CalendarDate& today_date,
                      const std::string& telegram_id) {
  const Screen screen = RenderCallback(db, callback_data, ref_date, today_date);
  const std::vector<std::string> parts = SplitString(callback_data, ':');
  if (parts.size() == 3 && parts[0] == "g") {
    int program_idx = 0;
    int group_idx = 0;
    if (ParseInt(parts[1], program_idx) && ParseInt(parts[2], group_idx) &&
        IsValidGroup(db, program_idx, group_idx)) {
      LogInfo("dialog", "telegram_id=" + telegram_id + " selected group=" +
                            GetGroupName(db, program_idx, group_idx));
    }
  }
  return screen;
}
}  // namespace schedule_bot