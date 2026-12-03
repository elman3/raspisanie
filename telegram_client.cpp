#include "telegram_client.h"

#include <curl/curl.h>

#include <iostream>
#include <string>
#include <utility>

#include "Logging/logger.h"

namespace schedule_bot {
namespace {

using nlohmann::json;

std::size_t WriteResponseCallback(char* ptr, std::size_t size,
                                  std::size_t nmemb, void* user_data) {
  auto* buffer = static_cast<std::string*>(user_data);
  buffer->append(ptr, size * nmemb);
  return size * nmemb;
}

}  // namespace

TelegramClient::TelegramClient(std::string bot_token)
    : api_base_url_("https://api.telegram.org/bot" + std::move(bot_token) +
                    "/") {}

json TelegramClient::CallApi(const std::string& method, const json& body,
                             long timeout_sec) const {
  CURL* curl = curl_easy_init();
  if (curl == nullptr) {
    LogError("telegram", method + " failed: curl_easy_init returned null");
    return json::object();
  }

  const std::string payload =
      body.dump(-1, ' ', false, json::error_handler_t::replace);
  std::string response;
  curl_slist* headers =
      curl_slist_append(nullptr, "Content-Type: application/json");
  const std::string url = api_base_url_ + method;

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
  curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                   static_cast<long>(payload.size()));
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteResponseCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_sec);

  const CURLcode rc = curl_easy_perform(curl);
  long http_code = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);

  if (rc != CURLE_OK) {
    const char* err_str = curl_easy_strerror(rc);
    LogError("telegram", method +
                             " failed, http_code=" + std::to_string(http_code) +
                             ", curl_error=" + (err_str ? err_str : "unknown"));
    std::cerr << "[curl] " << method << ": " << err_str << '\n';
    return json::object();
  }

  json parsed = json::parse(response, nullptr, false);
  if (!parsed.is_object()) {
    LogError("telegram", method + " failed: invalid json response, http_code=" +
                             std::to_string(http_code));
    return json::object();
  }

  if (!parsed.value("ok", false)) {
    const int tg_code = parsed.value("error_code", static_cast<int>(http_code));
    const std::string description =
        parsed.value("description", "unknown error");
    LogError("telegram", method +
                             " failed, http_code=" + std::to_string(tg_code) +
                             ", description=" + description);
  }

  return parsed;
}

}  // namespace schedule_bot