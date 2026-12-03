# Логирование

## Зачем

Бот работает круглосуточно. Когда он ломается, единственный
способ понять причину это записи, которые он оставил. Логирование закрывает требования: 
логирование критических действий и ФТ-5.2 "регистрировать ошибку в логах".

## Формат записи

Одна запись - одна строка:

```
2026-12-01 22:31:05 [ERROR] telegram: getUpdates failed, http_code=502
```

`время [УРОВЕНЬ] источник: сообщение`.

## Уровни

`DEBUG` - подробности для разработчика, в рабочем режиме выключен
`INFO` - нормальные события
`WARNING` - предупреждения, нетипичные события
`ERROR` - операция не удалась

## Источники (`source`)

`main`, `telegram`, `dialog`, `storage`, `notifier`, `limiter`, `converter`,
`downloader`.

## Что логировать

- старт и остановка бота;
- загрузка `schedule.json`: успех (сколько программ и групп) или ошибка;
- каждая ошибка запроса к Telegram Bot API (код ответа);
- смена группы пользователем (только `telegram_id` и группа);
- обновление расписания: файл изменился или нет, сколько групп затронуто;
- ошибка конвертера на битой таблице (ФТ-5.2);
- сбой источника расписания, работа из кэша (ФТ-5.1);
- срабатывание ограничителя запросов (ФТ-5.4).

## Как пользоваться (C++)

```cpp
#include "logging/logger.h"

int main() {
  schedule_bot::LoggerOptions options;
  options.file_path = "logs/schedule_bot.log";
  const char* level = std::getenv("LOG_LEVEL");           // DEBUG|INFO|WARNING|ERROR
  if (level != nullptr) schedule_bot::ParseLogLevel(level, &options.min_level);
  schedule_bot::InitLogger(options);

  const char* token = std::getenv("BOT_TOKEN");
  if (token != nullptr) schedule_bot::RegisterSecret(token);

  schedule_bot::LogInfo("main", "bot started");
  schedule_bot::LogError("telegram", "getUpdates failed, http_code=502");
}
```

`InitLogger` вызывается один раз в начале `main`. Дальше `LogDebug`, `LogInfo`,
`LogWarning`, `LogError` можно вызывать из любого места и из любого потока.

## Как пользоваться (Python)

```python
import logging
from log_setup import setup_logging, register_secret

setup_logging("logs/converter.log", level="INFO")
register_secret(os.environ.get("BOT_TOKEN", ""))
log = logging.getLogger("converter")      # имя логгера = источник
log.info("started")
```

## Файлы

- журнал: `logs/*.log`, при размере больше 1 МБ переименовывается в `*.log.1`
  (хранится одна старая копия);
- папка `logs/` в git не попадает (`.gitignore`).
