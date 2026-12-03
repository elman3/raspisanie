#ifndef SCHEDULE_BOT_TELEGRAM_CLIENT_H_
#define SCHEDULE_BOT_TELEGRAM_CLIENT_H_

#include <nlohmann/json.hpp>
#include <string>

namespace schedule_bot {

class TelegramClient {
 public:
  explicit TelegramClient(std::string bot_token);

  nlohmann::json CallApi(const std::string& method, const nlohmann::json& body,
                         long timeout_sec = 30) const;

 private:
  std::string api_base_url_;
};

}  // namespace schedule_bot

#endif  // SCHEDULE_BOT_TELEGRAM_CLIENT_H_