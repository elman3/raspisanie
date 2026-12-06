#include "rate_limiter.h"

#include <algorithm>
#include <utility>

namespace schedule_bot {

RateLimiter::RateLimiter(std::size_t max_requests, std::chrono::seconds window,
                         NowFn now)
    : max_requests_(max_requests), window_(window), now_fn_(std::move(now)) {
  if (!now_fn_) {
    now_fn_ = [] { return Clock::now(); };
  }
  last_cleanup_ = now_fn_();
}

RateLimitResult RateLimiter::Check(long long user_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  const Clock::time_point now = now_fn_();

  // Раз в окно убираем пользователей, которые давно ничего не писали.
  if (now - last_cleanup_ >= window_) {
    RemoveIdleUsers(now);
    last_cleanup_ = now;
  }

  UserState& state = users_[user_id];
  DropExpired(state, now);

  RateLimitResult result;
  if (state.requests.size() < max_requests_) {
    state.requests.push_back(now);
    state.warned = false;
    return result;
  }

  result.allowed = false;
  result.retry_after_sec = SecondsUntilFree(state, now);
  result.first_rejection = !state.warned;
  state.warned = true;
  return result;
}

std::size_t RateLimiter::TrackedUsers() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return users_.size();
}

void RateLimiter::DropExpired(UserState& state, Clock::time_point now) const {
  while (!state.requests.empty() && now - state.requests.front() >= window_) {
    state.requests.pop_front();
  }
}

void RateLimiter::RemoveIdleUsers(Clock::time_point now) {
  for (auto it = users_.begin(); it != users_.end();) {
    DropExpired(it->second, now);
    if (it->second.requests.empty()) {
      it = users_.erase(it);
    } else {
      ++it;
    }
  }
}

int RateLimiter::SecondsUntilFree(const UserState& state,
                                  Clock::time_point now) const {
  Clock::duration remaining = window_;
  if (!state.requests.empty()) {
    remaining = state.requests.front() + window_ - now;
  }
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count();
  // Округляем вверх, чтобы пользователь не получил отказ повторно.
  return std::max(1, static_cast<int>((ms + 999) / 1000));
}

}  // namespace schedule_bot
