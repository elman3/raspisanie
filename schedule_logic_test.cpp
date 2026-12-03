#include "schedule_logic.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace schedule_bot {
namespace {

using nlohmann::json;

json MakeSampleDb() {
  return json{
      {"programs",
       json::array({
           json{
               {"name", "ИСТ"},
               {"groups",
                json::array({
                    json{
                        {"name", "25 ИСТ-1-1"},
                        {"days",
                         json{
                             {"Понедельник",
                              json::array({
                                  json{
                                      {"pair", 1},
                                      {"pair_end", 2},
                                      {"time", "8:00"},
                                      {"week", "odd"},
                                      {"text",
                                       "Технологии программирования лаб."},
                                  },
                                  json{
                                      {"pair", 3},
                                      {"pair_end", 3},
                                      {"time", "11:35"},
                                      {"week", "both"},
                                      {"text", "Вычислительная математика пр."},
                                  },
                                  json{
                                      {"pair", 4},
                                      {"pair_end", 4},
                                      {"time", "13:40"},
                                      {"week", "even"},
                                      {"text", "A & B <test>"},
                                  },
                              })},
                             {"Вторник", json::array()},
                         }},
                    },
                })},
           },
           json{
               {"name", "ПМ"},
               {"groups", json::array()},
           },
       })},
  };
}

TEST(WeekParityTest, ComputesOddAndEvenWeeksRelativeToReference) {
  const CalendarDate ref{2026, 10, 5};

  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 10, 5}),
            WeekParity::kOdd);
  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 10, 9}),
            WeekParity::kOdd);
  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 10, 12}),
            WeekParity::kEven);
  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 10, 19}),
            WeekParity::kOdd);
}

TEST(WeekParityTest, HandlesDatesBeforeReferenceWithFloorDivision) {
  const CalendarDate ref{2026, 10, 5};

  // 7 дней назад: -1 неделя -> чётная.
  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 9, 28}),
            WeekParity::kEven);
  // 14 дней назад: -2 недели -> нечётная.
  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 9, 21}),
            WeekParity::kOdd);
  // 1 день назад: -1 день -> floor(-1/7) = -1 неделя -> чётная.
  EXPECT_EQ(ComputeWeekParity(ref, CalendarDate{2026, 10, 4}),
            WeekParity::kEven);
}

TEST(TextFormattingTest, EscapesHtmlSpecialCharacters) {
  EXPECT_EQ(EscapeHtml("a & b < c > d"), "a &amp; b &lt; c &gt; d");
  EXPECT_EQ(EscapeHtml("обычный текст"), "обычный текст");
}

TEST(TextFormattingTest, CutsUtf8WithoutBreakingMultiByteCharacters) {
  const std::string text = "Занятие №1 🎉";
  const std::string cut = CutUtf8(text, text.size() - 2);

  EXPECT_LE(cut.size(), text.size() - 2 + 3);  // С учётом многоточия "…".
  EXPECT_NE(cut.find("Занятие"), std::string::npos);
  EXPECT_EQ(cut.back(),
            '\x85');  // Последний байт UTF-8 символа "…" (E2 80 A6).
}

TEST(ScreensTest, BuildsStartAndProgramsScreens) {
  const Screen start = BuildStartScreen();
  EXPECT_NE(start.text.find("Привет!"), std::string::npos);
  ASSERT_EQ(start.reply_markup["inline_keyboard"].size(), 1U);
  EXPECT_EQ(start.reply_markup["inline_keyboard"][0][0]["callback_data"], "s");

  const json db = MakeSampleDb();
  const Screen programs = BuildProgramsScreen(db);
  EXPECT_EQ(programs.text, "Выбери программу:");
  ASSERT_EQ(programs.reply_markup["inline_keyboard"].size(), 1U);
  ASSERT_EQ(programs.reply_markup["inline_keyboard"][0].size(), 2U);
  EXPECT_EQ(programs.reply_markup["inline_keyboard"][0][0]["text"], "ИСТ");
  EXPECT_EQ(programs.reply_markup["inline_keyboard"][0][0]["callback_data"],
            "p:0");
}

TEST(ScreensTest, BuildsGroupsAndDaysScreensAndHandlesInvalidIndices) {
  const json db = MakeSampleDb();

  const Screen groups = BuildGroupsScreen(db, 0);
  EXPECT_NE(groups.text.find("<b>ИСТ</b>"), std::string::npos);
  EXPECT_EQ(groups.reply_markup["inline_keyboard"][0][0]["text"], "25 ИСТ-1-1");
  EXPECT_EQ(groups.reply_markup["inline_keyboard"][0][0]["callback_data"],
            "g:0:0");

  const Screen days = BuildDaysScreen(db, 0, 0);
  EXPECT_NE(days.text.find("<b>25 ИСТ-1-1</b>"), std::string::npos);
  EXPECT_EQ(days.reply_markup["inline_keyboard"][0][0]["text"], "Понедельник");
  EXPECT_EQ(days.reply_markup["inline_keyboard"][0][0]["callback_data"],
            "d:0:0:0");

  // Некорректный индекс программы откатывает к списку программ.
  const Screen fallback = BuildGroupsScreen(db, 99);
  EXPECT_EQ(fallback.text, "Выбери программу:");
}

TEST(ScheduleScreenTest, FiltersByWeekParityAndFormatsPairRange) {
  const json db = MakeSampleDb();

  const Screen odd_screen = BuildScheduleScreen(db, 0, 0, 0, WeekParity::kOdd);
  EXPECT_NE(odd_screen.text.find("нечётная неделя (нч)"), std::string::npos);
  EXPECT_NE(odd_screen.text.find("<b>1–2 пара · 8:00</b>"), std::string::npos);
  EXPECT_NE(odd_screen.text.find("<b>3 пара · 11:35</b>"), std::string::npos);
  EXPECT_EQ(odd_screen.text.find("A &amp; B &lt;test&gt;"), std::string::npos);
  EXPECT_EQ(odd_screen.reply_markup["inline_keyboard"][0][0]["callback_data"],
            "w:0:0:0:2");

  const Screen even_screen =
      BuildScheduleScreen(db, 0, 0, 0, WeekParity::kEven);
  EXPECT_NE(even_screen.text.find("чётная неделя (чн)"), std::string::npos);
  EXPECT_NE(even_screen.text.find("A &amp; B &lt;test&gt;"), std::string::npos);
  EXPECT_EQ(even_screen.text.find("Технологии программирования"),
            std::string::npos);
}

TEST(ScheduleScreenTest, ShowsEmptyDayMessageWhenNoLessons) {
  const json db = MakeSampleDb();
  const Screen empty_day = BuildScheduleScreen(db, 0, 0, 1, WeekParity::kOdd);
  EXPECT_NE(empty_day.text.find("В этот день занятий нет"), std::string::npos);
}

TEST(RenderCallbackTest, RoutesValidCallbacksAndFallsBackOnMalformedInput) {
  const json db = MakeSampleDb();
  const CalendarDate ref{2026, 10, 5};
  const CalendarDate even_week_day{2026, 10, 12};

  EXPECT_NE(
      RenderCallback(db, "start", ref, even_week_day).text.find("Привет!"),
      std::string::npos);
  EXPECT_EQ(RenderCallback(db, "s", ref, even_week_day).text,
            "Выбери программу:");
  EXPECT_NE(
      RenderCallback(db, "p:0", ref, even_week_day).text.find("<b>ИСТ</b>"),
      std::string::npos);
  EXPECT_NE(RenderCallback(db, "g:0:0", ref, even_week_day)
                .text.find("<b>25 ИСТ-1-1</b>"),
            std::string::npos);

  // День d:0:0:0 в чётную неделю (2026-10-12) должен выбрать чётную неделю.
  const Screen from_day = RenderCallback(db, "d:0:0:0", ref, even_week_day);
  EXPECT_NE(from_day.text.find("чётная неделя (чн)"), std::string::npos);

  // Явный выбор недели w:0:0:0:1 открывает нечётную неделю.
  const Screen from_week = RenderCallback(db, "w:0:0:0:1", ref, even_week_day);
  EXPECT_NE(from_week.text.find("нечётная неделя (нч)"), std::string::npos);

  // Битые или некорректные callback_data безопасно ведут к выбору программ.
  EXPECT_EQ(RenderCallback(db, "d:0:0:bad", ref, even_week_day).text,
            "Выбери программу:");
  EXPECT_EQ(RenderCallback(db, "w:0:0:0:9", ref, even_week_day).text,
            "Выбери программу:");
  EXPECT_EQ(RenderCallback(db, "unknown:1:2", ref, even_week_day).text,
            "Выбери программу:");
}

}  // namespace
}  // namespace schedule_bot