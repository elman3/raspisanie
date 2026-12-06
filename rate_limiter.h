#ifndef SCHEDULE_BOT_RATE_LIMITER_H_
#define SCHEDULE_BOT_RATE_LIMITER_H_

#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <unordered_map>

namespace schedule_bot {

// Результат проверки одного запроса.
struct RateLimitResult {
  // true, если запрос можно обработать.
  bool allowed = true;
  // Через сколько секунд пользователь сможет сделать запрос (если отказано).
  int retry_after_sec = 0;
  // true только для первого отказа в текущей серии отказов. Нужен, чтобы
  // предупреждать пользователя и писать в лог один раз, а не на каждый запрос.
  bool first_rejection = false;
};

// Ограничитель частоты запросов по алгоритму «скользящее окно»:
// не более max_requests запросов от одного пользователя за любые window
// секунд. Потокобезопасен.
class RateLimiter {
 public:
  using Clock = std::chrono::steady_clock;
  using NowFn = std::function<Clock::time_point()>;

  // now - источник времени (по умолчанию steady_clock; в тестах подменяется).
  explicit RateLimiter(std::size_t max_requests = 10,
                       std::chrono::seconds window = std::chrono::seconds(60),
                       NowFn now = nullptr);

  // Регистрирует запрос пользователя и сообщает, можно ли его обработать.
  // Отклонённые запросы в окно не записываются и блокировку не продлевают.
  RateLimitResult Check(long long user_id);

  // Количество пользователей, по которым сейчас хранятся данные.
  std::size_t TrackedUsers() const;

 private:
  struct UserState {
    std::deque<Clock::time_point> requests;
    bool warned = false;
  };

  void DropExpired(UserState& state, Clock::time_point now) const;
  void RemoveIdleUsers(Clock::time_point now);
  int SecondsUntilFree(const UserState& state, Clock::time_point now) const;

  const std::size_t max_requests_;
  const Clock::duration window_;
  NowFn now_fn_;

  mutable std::mutex mutex_;
  std::unordered_map<long long, UserState> users_;
  Clock::time_point last_cleanup_;
};

}  // namespace schedule_bot

#endif  // SCHEDULE_BOT_RATE_LIMITER_H_
