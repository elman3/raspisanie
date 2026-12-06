#include "rate_limiter.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace schedule_bot {
namespace {

using std::chrono::seconds;

// Управляемые часы: время двигается только вручную, тесты не ждут минуту.
class FakeClock {
 public:
  RateLimiter::Clock::time_point Now() const { return now_; }
  void Advance(seconds delta) { now_ += delta; }

 private:
  RateLimiter::Clock::time_point now_{seconds(1000)};
};

RateLimiter MakeLimiter(FakeClock& clock, std::size_t max_requests = 10) {
  return RateLimiter(max_requests, seconds(60),
                     [&clock] { return clock.Now(); });
}

TEST(RateLimiterTest, AllowsUpToMaxRequests) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);

  for (int i = 0; i < 10; ++i) {
    EXPECT_TRUE(limiter.Check(1).allowed) << "request " << i + 1;
  }
}

TEST(RateLimiterTest, RejectsRequestOverLimit) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);
  for (int i = 0; i < 10; ++i) {
    limiter.Check(1);
  }

  const RateLimitResult result = limiter.Check(1);
  EXPECT_FALSE(result.allowed);
  EXPECT_EQ(result.retry_after_sec, 60);
}

TEST(RateLimiterTest, AllowsAgainAfterWindowExpires) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);
  for (int i = 0; i < 10; ++i) {
    limiter.Check(1);
  }
  ASSERT_FALSE(limiter.Check(1).allowed);

  clock.Advance(seconds(60));
  EXPECT_TRUE(limiter.Check(1).allowed);
}

TEST(RateLimiterTest, LimitsUsersIndependently) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);
  for (int i = 0; i < 10; ++i) {
    limiter.Check(1);
  }

  EXPECT_FALSE(limiter.Check(1).allowed);
  EXPECT_TRUE(limiter.Check(2).allowed);
}

TEST(RateLimiterTest, SlidingWindowReleasesOldRequestsOneByOne) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock, 3);

  EXPECT_TRUE(limiter.Check(1).allowed);  // t = 0
  clock.Advance(seconds(20));
  EXPECT_TRUE(limiter.Check(1).allowed);  // t = 20
  clock.Advance(seconds(20));
  EXPECT_TRUE(limiter.Check(1).allowed);  // t = 40
  clock.Advance(seconds(10));
  EXPECT_FALSE(limiter.Check(1).allowed);  // t = 50, окно полное

  clock.Advance(seconds(10));
  EXPECT_TRUE(limiter.Check(1).allowed);   // t = 60, запрос t=0 вышел из окна
  EXPECT_FALSE(limiter.Check(1).allowed);  // запрос t=20 ещё в окне
}

TEST(RateLimiterTest, RetryAfterReflectsOldestRequest) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock, 2);

  limiter.Check(1);  // t = 0
  clock.Advance(seconds(10));
  limiter.Check(1);  // t = 10
  clock.Advance(seconds(5));

  const RateLimitResult result = limiter.Check(1);  // t = 15
  EXPECT_FALSE(result.allowed);
  EXPECT_EQ(result.retry_after_sec, 45);  // первый запрос выйдет на t = 60
}

TEST(RateLimiterTest, RejectedRequestsDoNotExtendBlock) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock, 2);
  limiter.Check(1);
  limiter.Check(1);  // оба запроса в t = 0

  clock.Advance(seconds(30));
  for (int i = 0; i < 5; ++i) {
    EXPECT_FALSE(limiter.Check(1).allowed);
  }

  clock.Advance(seconds(30));  // t = 60
  EXPECT_TRUE(limiter.Check(1).allowed);
}

TEST(RateLimiterTest, FirstRejectionFlagIsSetOncePerBlock) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);
  for (int i = 0; i < 10; ++i) {
    limiter.Check(1);
  }

  EXPECT_TRUE(limiter.Check(1).first_rejection);
  EXPECT_FALSE(limiter.Check(1).first_rejection);
  EXPECT_FALSE(limiter.Check(1).first_rejection);

  // После разблокировки следующая серия отказов снова даёт один флаг.
  clock.Advance(seconds(60));
  for (int i = 0; i < 10; ++i) {
    ASSERT_TRUE(limiter.Check(1).allowed);
  }
  EXPECT_TRUE(limiter.Check(1).first_rejection);
}

TEST(RateLimiterTest, CleanupRemovesIdleUsers) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);
  for (long long user = 1; user <= 100; ++user) {
    limiter.Check(user);
  }
  ASSERT_EQ(limiter.TrackedUsers(), 100U);

  clock.Advance(seconds(120));
  EXPECT_TRUE(limiter.Check(1000).allowed);
  EXPECT_EQ(limiter.TrackedUsers(), 1U);

  // Старый пользователь после очистки снова получает полный лимит.
  for (int i = 0; i < 10; ++i) {
    EXPECT_TRUE(limiter.Check(1).allowed);
  }
}

TEST(RateLimiterTest, IsThreadSafe) {
  FakeClock clock;
  RateLimiter limiter = MakeLimiter(clock);
  std::atomic<int> allowed_count{0};

  std::vector<std::thread> threads;
  for (int t = 0; t < 8; ++t) {
    threads.emplace_back([&limiter, &allowed_count] {
      for (int i = 0; i < 5; ++i) {
        if (limiter.Check(1).allowed) {
          ++allowed_count;
        }
      }
    });
  }
  for (auto& thread : threads) {
    thread.join();
  }

  // 40 запросов от одного пользователя при лимите 10.
  EXPECT_EQ(allowed_count.load(), 10);
}

}  // namespace
}  // namespace schedule_bot
