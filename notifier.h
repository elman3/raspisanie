#ifndef SCHEDULE_BOT_NOTIFIER_H_
#define SCHEDULE_BOT_NOTIFIER_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

#include "schedule_logic.h"

namespace schedule_bot {

// Подписчик ежедневной рассылки.
struct Subscriber {
  long long chat_id = 0;
  std::string group_name;  // Например, "25 ИСТ-1-1".
};

// Хранилище подписчиков. Реализацию для PostgreSQL делает автор пункта 3,
// а Notifier работает только с этим интерфейсом.
class SubscriberStorage {
 public:
  virtual ~SubscriberStorage() = default;

  // Возвращает всех, кому нужно отправлять рассылку.
  virtual std::vector<Subscriber> GetSubscribers() = 0;

  // Отключает рассылку пользователю, заблокировавшему бота.
  virtual void MarkBlocked(long long chat_id) = 0;
};

// Простое хранилище в памяти (для тестов и запуска до появления БД).
class InMemorySubscriberStorage : public SubscriberStorage {
 public:
  void AddSubscriber(long long chat_id, const std::string& group_name);
  std::vector<Subscriber> GetSubscribers() override;
  void MarkBlocked(long long chat_id) override;

 private:
  std::mutex mutex_;
  std::vector<Subscriber> subscribers_;
};

enum class SendStatus {
  kOk,       // Сообщение доставлено.
  kBlocked,  // Пользователь заблокировал бота (код 403).
  kRetry,    // Временный сбой: сеть, 429, 5xx. Можно повторить.
  kFailed,   // Постоянная ошибка, повтор не поможет.
};

struct SendResult {
  SendStatus status = SendStatus::kOk;
  // Через сколько секунд повторять (0 - выбрать по умолчанию).
  int retry_after_sec = 0;
};

// Отправка одного сообщения в Telegram (текст в формате HTML).
using MessageSender =
    std::function<SendResult(long long chat_id, const std::string& text)>;

// Собирает текст рассылки для группы на дату. Пустая строка - у группы нет
// расписания (группа не найдена и т.п.).
using MessageBuilder = std::function<std::string(
    const std::string& group_name, const CalendarDate& date)>;

using SleepFn = std::function<void(std::chrono::milliseconds)>;

// Переводит ответ Telegram Bot API (результат TelegramClient::CallApi) в
// SendResult. Пустой объект означает сетевой сбой.
SendResult ClassifyTelegramResponse(const nlohmann::json& response);

// Строит MessageBuilder на основе расписания db. db должен жить дольше
// возвращённого объекта.
MessageBuilder MakeScheduleMessageBuilder(const nlohmann::json& db,
                                          const CalendarDate& ref_week_date);

struct LocalTime {
  CalendarDate date;
  int hour = 0;
  int minute = 0;
};

LocalTime CurrentLocalTime();

// День недели по дате: 0 - воскресенье, 1 - понедельник ... 6 - суббота.
int DayOfWeek(const CalendarDate& date);

struct NotifierOptions {
  int hour = 7;     // Время рассылки.
  int minute = 30;
  // Если бот запущен позже времени рассылки не более чем на столько минут,
  // рассылка всё равно уйдёт. Иначе её пропускаем, чтобы не слать днём.
  int late_tolerance_min = 60;
  // Пауза между отправками (лимит Telegram ~30 сообщений в секунду).
  std::chrono::milliseconds send_interval{50};
  int max_attempts = 3;
  std::chrono::seconds tick_interval{30};
};

struct BroadcastStats {
  int sent = 0;
  int blocked = 0;
  int failed = 0;
  int skipped = 0;  // Нет расписания для группы подписчика.
};

// Ежедневная рассылка расписания подписчикам.
class Notifier {
 public:
  Notifier(SubscriberStorage& storage, MessageBuilder builder,
           MessageSender sender, NotifierOptions options = NotifierOptions(),
           SleepFn sleep = nullptr);
  ~Notifier();

  Notifier(const Notifier&) = delete;
  Notifier& operator=(const Notifier&) = delete;

  // Запускает / останавливает фоновый поток проверки времени.
  void Start();
  void Stop();

  // Проверяет время: если пора, запускает рассылку (не чаще раза в день).
  // Возвращает true, если рассылка была запущена.
  bool Tick(const LocalTime& now);

  // Рассылает расписание на указанную дату всем подписчикам. По воскресеньям
  // ничего не отправляет.
  BroadcastStats RunDailyBroadcast(const CalendarDate& date);

 private:
  SendResult SendWithRetry(const Subscriber& subscriber,
                           const std::string& text);
  void Loop();

  SubscriberStorage& storage_;
  MessageBuilder builder_;
  MessageSender sender_;
  NotifierOptions options_;
  SleepFn sleep_;

  bool has_sent_ = false;
  CalendarDate last_sent_date_;

  std::thread thread_;
  std::mutex cv_mutex_;
  std::condition_variable cv_;
  std::atomic<bool> stop_{false};
};

}  // namespace schedule_bot

#endif  // SCHEDULE_BOT_NOTIFIER_H_
