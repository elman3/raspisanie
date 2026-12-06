#include "notifier.h"

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace schedule_bot {
namespace {

using nlohmann::json;
using std::chrono::milliseconds;

// Понедельник нечётной недели из настроек бота (kRefWeekDate в main.cpp).
const CalendarDate kMonday{2026, 10, 5};
const CalendarDate kSunday{2026, 10, 11};

struct SentMessage {
  long long chat_id;
  std::string text;
};

// Тестовая отправка: запоминает сообщения и отвечает по сценарию.
class FakeSender {
 public:
  SendResult operator()(long long chat_id, const std::string& text) {
    messages.push_back(SentMessage{chat_id, text});
    if (!script.empty()) {
      const SendResult result = script.front();
      script.erase(script.begin());
      return result;
    }
    return SendResult{};
  }

  std::vector<SentMessage> messages;
  std::vector<SendResult> script;
};

struct Harness {
  InMemorySubscriberStorage storage;
  FakeSender sender;
  std::vector<milliseconds> sleeps;
  int builder_calls = 0;

  std::unique_ptr<Notifier> MakeNotifier(
      NotifierOptions options = NotifierOptions()) {
    MessageBuilder builder = [this](const std::string& group,
                                    const CalendarDate&) -> std::string {
      ++builder_calls;
      if (group == "unknown") {
        return "";
      }
      return "Расписание " + group;
    };
    return std::make_unique<Notifier>(
        storage, builder,
        [this](long long chat_id, const std::string& text) {
          return sender(chat_id, text);
        },
        options, [this](milliseconds d) { sleeps.push_back(d); });
  }
};

SendResult Result(SendStatus status, int retry_after_sec = 0) {
  SendResult result;
  result.status = status;
  result.retry_after_sec = retry_after_sec;
  return result;
}

json ErrorResponse(int code) {
  json response = json::object();
  response["ok"] = false;
  response["error_code"] = code;
  return response;
}

TEST(DayOfWeekTest, ReturnsZeroForSundayAndOneForMonday) {
  EXPECT_EQ(DayOfWeek(CalendarDate{2026, 10, 5}), 1);
  EXPECT_EQ(DayOfWeek(CalendarDate{2026, 10, 11}), 0);
  EXPECT_EQ(DayOfWeek(CalendarDate{2026, 10, 10}), 6);
  // Январь и февраль проверяют сдвиг года в алгоритме.
  EXPECT_EQ(DayOfWeek(CalendarDate{2026, 1, 1}), 4);
}

TEST(ClassifyTelegramResponseTest, MapsApiResponsesToSendStatus) {
  json ok = json::object();
  ok["ok"] = true;
  EXPECT_EQ(ClassifyTelegramResponse(ok).status, SendStatus::kOk);

  // Пустой объект - сетевой сбой в CallApi.
  EXPECT_EQ(ClassifyTelegramResponse(json::object()).status,
            SendStatus::kRetry);

  EXPECT_EQ(ClassifyTelegramResponse(ErrorResponse(403)).status,
            SendStatus::kBlocked);
  EXPECT_EQ(ClassifyTelegramResponse(ErrorResponse(502)).status,
            SendStatus::kRetry);
  EXPECT_EQ(ClassifyTelegramResponse(ErrorResponse(400)).status,
            SendStatus::kFailed);
}

TEST(ClassifyTelegramResponseTest, ReadsRetryAfterFromTooManyRequests) {
  json response = ErrorResponse(429);
  response["parameters"]["retry_after"] = 7;
  const SendResult result = ClassifyTelegramResponse(response);
  EXPECT_EQ(result.status, SendStatus::kRetry);
  EXPECT_EQ(result.retry_after_sec, 7);

  // Без параметра подставляется значение по умолчанию.
  const SendResult fallback = ClassifyTelegramResponse(ErrorResponse(429));
  EXPECT_EQ(fallback.status, SendStatus::kRetry);
  EXPECT_EQ(fallback.retry_after_sec, 5);
}

TEST(NotifierTest, SendsScheduleToEverySubscriber) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.storage.AddSubscriber(2, "25 ИСТ-1-2");
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kMonday);

  ASSERT_EQ(h.sender.messages.size(), 2U);
  EXPECT_EQ(h.sender.messages[0].chat_id, 1);
  EXPECT_EQ(h.sender.messages[0].text, "Расписание 25 ИСТ-1-1");
  EXPECT_EQ(h.sender.messages[1].chat_id, 2);
  EXPECT_EQ(h.sender.messages[1].text, "Расписание 25 ИСТ-1-2");
  EXPECT_EQ(stats.sent, 2);
}

TEST(NotifierTest, BuildsMessageOncePerGroup) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.storage.AddSubscriber(2, "25 ИСТ-1-1");
  h.storage.AddSubscriber(3, "25 ИСТ-1-1");
  auto notifier = h.MakeNotifier();

  notifier->RunDailyBroadcast(kMonday);

  EXPECT_EQ(h.builder_calls, 1);
  EXPECT_EQ(h.sender.messages.size(), 3U);
}

TEST(NotifierTest, SkipsSundays) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kSunday);

  EXPECT_TRUE(h.sender.messages.empty());
  EXPECT_EQ(stats.sent, 0);
}

TEST(NotifierTest, SkipsSubscribersWithoutScheduleAndContinues) {
  Harness h;
  h.storage.AddSubscriber(1, "unknown");
  h.storage.AddSubscriber(2, "25 ИСТ-1-1");
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kMonday);

  EXPECT_EQ(stats.skipped, 1);
  EXPECT_EQ(stats.sent, 1);
  ASSERT_EQ(h.sender.messages.size(), 1U);
  EXPECT_EQ(h.sender.messages[0].chat_id, 2);
}

TEST(NotifierTest, DisablesSubscriptionWhenUserBlockedBot) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.storage.AddSubscriber(2, "25 ИСТ-1-1");
  h.sender.script = {Result(SendStatus::kBlocked)};
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kMonday);

  EXPECT_EQ(stats.blocked, 1);
  EXPECT_EQ(stats.sent, 1);
  const std::vector<Subscriber> left = h.storage.GetSubscribers();
  ASSERT_EQ(left.size(), 1U);
  EXPECT_EQ(left[0].chat_id, 2);
}

TEST(NotifierTest, RetriesTemporaryFailureAndWaitsRetryAfter) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.sender.script = {Result(SendStatus::kRetry, 3), Result(SendStatus::kRetry, 3),
                     Result(SendStatus::kOk)};
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kMonday);

  EXPECT_EQ(h.sender.messages.size(), 3U);
  EXPECT_EQ(stats.sent, 1);
  EXPECT_EQ(stats.failed, 0);
  ASSERT_GE(h.sleeps.size(), 2U);
  EXPECT_EQ(h.sleeps[0], milliseconds(3000));
  EXPECT_EQ(h.sleeps[1], milliseconds(3000));
}

TEST(NotifierTest, GivesUpAfterMaxAttempts) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.sender.script = {Result(SendStatus::kRetry), Result(SendStatus::kRetry),
                     Result(SendStatus::kRetry), Result(SendStatus::kRetry)};
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kMonday);

  EXPECT_EQ(h.sender.messages.size(), 3U);  // max_attempts по умолчанию.
  EXPECT_EQ(stats.failed, 1);
  EXPECT_EQ(stats.sent, 0);
}

TEST(NotifierTest, DoesNotRetryPermanentFailure) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.sender.script = {Result(SendStatus::kFailed)};
  auto notifier = h.MakeNotifier();

  const BroadcastStats stats = notifier->RunDailyBroadcast(kMonday);

  EXPECT_EQ(h.sender.messages.size(), 1U);
  EXPECT_EQ(stats.failed, 1);
}

TEST(NotifierTest, PausesBetweenMessages) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  h.storage.AddSubscriber(2, "25 ИСТ-1-1");
  auto notifier = h.MakeNotifier();

  notifier->RunDailyBroadcast(kMonday);

  ASSERT_EQ(h.sleeps.size(), 2U);
  EXPECT_EQ(h.sleeps[0], milliseconds(50));
}

TEST(NotifierTest, TickStartsBroadcastOncePerDayAtConfiguredTime) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  auto notifier = h.MakeNotifier();

  EXPECT_FALSE(notifier->Tick(LocalTime{kMonday, 7, 29}));
  EXPECT_TRUE(notifier->Tick(LocalTime{kMonday, 7, 30}));
  EXPECT_FALSE(notifier->Tick(LocalTime{kMonday, 7, 31}));
  EXPECT_EQ(h.sender.messages.size(), 1U);

  // На следующий день рассылка снова срабатывает.
  EXPECT_TRUE(notifier->Tick(LocalTime{CalendarDate{2026, 10, 6}, 7, 30}));
  EXPECT_EQ(h.sender.messages.size(), 2U);
}

TEST(NotifierTest, TickDoesNotSendWhenStartedTooLate) {
  Harness h;
  h.storage.AddSubscriber(1, "25 ИСТ-1-1");
  auto notifier = h.MakeNotifier();

  EXPECT_FALSE(notifier->Tick(LocalTime{kMonday, 15, 0}));
  EXPECT_TRUE(h.sender.messages.empty());

  // Небольшое опоздание допустимо: бот перезапустили в 07:45.
  EXPECT_TRUE(notifier->Tick(LocalTime{kMonday, 7, 45}));
}

TEST(NotifierTest, StartAndStopBackgroundThread) {
  Harness h;
  auto notifier = h.MakeNotifier();

  notifier->Start();
  notifier->Start();  // Повторный запуск безопасен.
  notifier->Stop();
  notifier->Stop();  // Повторная остановка безопасна.
  SUCCEED();
}

#ifndef NOTIFIER_NO_JSON_PARSE_TEST
TEST(ScheduleMessageBuilderTest, BuildsTodayScheduleForGroupByWeekParity) {
  const json db = json::parse(R"({
    "programs": [{
      "name": "ИСТ",
      "groups": [{
        "name": "25 ИСТ-1-1",
        "days": {
          "Понедельник": [
            {"pair": 1, "pair_end": 2, "time": "8:00", "week": "odd",
             "text": "Технологии программирования лаб."},
            {"pair": 4, "pair_end": 4, "time": "13:40", "week": "even",
             "text": "Вторая неделя"}
          ]
        }
      }]
    }]
  })");
  const CalendarDate ref{2026, 10, 5};
  const MessageBuilder builder = MakeScheduleMessageBuilder(db, ref);

  const std::string odd = builder("25 ИСТ-1-1", CalendarDate{2026, 10, 5});
  EXPECT_NE(odd.find("Технологии программирования"), std::string::npos);
  EXPECT_EQ(odd.find("Вторая неделя"), std::string::npos);

  const std::string even = builder("25 ИСТ-1-1", CalendarDate{2026, 10, 12});
  EXPECT_NE(even.find("Вторая неделя"), std::string::npos);

  EXPECT_TRUE(builder("нет такой", CalendarDate{2026, 10, 5}).empty());
}
#endif

}  // namespace
}  // namespace schedule_bot
