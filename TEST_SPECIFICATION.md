# Тестовая спецификация

## Логирование

Тестируемый модуль: `Logging/logger.h`, `Logging/logger.cpp` (C++) и
`Logging/log_setup.py` (Python). Тесты написаны на Catch2:
`Logging/logger_test.cpp` (юнит, 24 теста) и `Logging/logger_system_test.cpp`
(системные, 8 тестов). Требования: логирование критических событий,
ФТ-5.2, логирование в syslog, защита данных.

Запуск: `ctest --test-dir build --output-on-failure`. Только тесты логирования:
`build/Logging/logger_test` и `build/Logging/logger_system_test`; по тегам,
например `build/Logging/logger_test "[syslog]"`.

### Юнит-тесты

LogLevelName returns uppercase names. Вход: четыре уровня. Ожидается: имена
DEBUG, INFO, WARNING, ERROR.

ParseLogLevel accepts names in any case and warn alias. Вход: "DEBUG", "Error",
"warn". Ожидается: распознаны как kDebug, kError, kWarning.

ParseLogLevel rejects unknown name and keeps value. Вход: "verbose" и пустая
строка. Ожидается: функция возвращает false, переданный уровень не изменился.

FormatLogLine has time level source and message. Вход: уровень ERROR, источник
telegram, сообщение с кодом 502. Ожидается: строка вида
`2026-12-01 22:31:05 [ERROR] telegram: ...`.

FormatLogLine turns newlines into spaces. Вход: сообщение с переносами строк.
Ожидается: запись остаётся одной строкой.

RedactSecrets masks Telegram token by pattern. Вход: адрес запроса с токеном в
формате Telegram. Ожидается: токен заменён на `[REDACTED]`.

RedactSecrets masks registered secret everywhere. Вход: зарегистрированный
секрет, встречающийся в тексте дважды. Ожидается: оба вхождения заменены.

RedactSecrets ignores too short secret. Вход: секрет короче 8 символов.
Ожидается: текст не меняется (защита от замены коротких слов).

RedactSecrets leaves ordinary text untouched. Вход: обычное сообщение без
секретов. Ожидается: текст не изменился.

Logger creates missing folder and writes a line. Вход: путь к файлу во
вложенных несуществующих папках. Ожидается: папки созданы, в файле одна
корректная строка.

Logger filters messages below minimum level. Вход: минимальный уровень WARNING,
сообщения четырёх уровней. Ожидается: в файле только WARNING и ERROR.

Logger at DEBUG level writes everything. Вход: уровень DEBUG, два сообщения.
Ожидается: в файле две строки.

Logger appends to existing file after reinit. Вход: два запуска логгера на
одном файле. Ожидается: записи первого запуска не потеряны.

Logger never writes registered secret to file. Вход: секрет внутри сообщения.
Ожидается: в файле нет секрета, на его месте `[REDACTED]`.

Logger rotates file when size limit is exceeded. Вход: предел 200 байт,
20 записей. Ожидается: появился `app.log.1`, текущий файл меньше 400 байт,
`.2` не создаётся.

Logger with zero size limit does not rotate. Вход: предел 0, 50 записей.
Ожидается: ротации нет, все 50 строк в одном файле.

Logger survives unavailable file and init returns false. Вход: путь, папкой в
котором оказывается обычный файл. Ожидается: инициализация возвращает false,
дальнейшие записи не приводят к падению.

Logger with empty path is console only and succeeds. Вход: пустой путь к файлу.
Ожидается: инициализация успешна, запись не падает.

Concurrent writers produce whole lines. Вход: 4 потока по 100 записей.
Ожидается: ровно 400 строк, каждая в корректном формате, без перемешивания.

SyslogPriority follows RFC 5424 numbers. Вход: четыре уровня. Ожидается:
ERROR=3, WARNING=4, INFO=6, DEBUG=7.

FormatSyslogMessage has source and message without time. Вход: источник
telegram и сообщение. Ожидается: `telegram: getUpdates failed`, без времени.

FormatSyslogMessage hides secrets and joins lines. Вход: сообщение с секретом и
переносом строки. Ожидается: секрета нет, перенос заменён пробелом.

SyslogSupported matches the platform. Ожидается: true на Linux, false на
Windows.

Logger with syslog enabled still writes the file. Вход: log_to_syslog=true.
Ожидается: запись не падает, файл содержит сообщение (на Windows флаг
игнорируется).

### Системные тесты

Каждый тест запускает настоящий `schedule_bot` в пустой временной папке без
доступа к сети: бот завершается до первого запроса к Telegram.

Missing token exits with error and logs it. Запуск без BOT_TOKEN. Ожидается:
ненулевой код возврата, в журнале `[INFO] main: bot starting` и
`[ERROR] main: BOT_TOKEN is not set`.

Missing schedule file is logged as error. Токен задан, файла расписания нет.
Ожидается: ненулевой код возврата, в журнале `failed to open schedule file`.

Corrupted schedule file is logged as error. Токен задан, файл не является
корректным JSON. Ожидается: в журнале `invalid or corrupted schedule json`
(ФТ-5.2).

JSON without programs is rejected. Корректный JSON без поля programs.
Ожидается: та же запись об ошибке, бот не запускается.

Token never appears in log file. Токен бота встречается в имени файла, которое
бот пишет в сообщение об ошибке. Ожидается: в журнале нет токена, есть
`[REDACTED]` (раздел 5.4, защита данных).

LOG_LEVEL ERROR hides info lines. Переменная LOG_LEVEL=ERROR. Ожидается: в
журнале нет строк INFO, строка об ошибке есть.

Every log line has one format. Проверка позиций разделителей в каждой строке
журнала. Ожидается: единый формат `время [УРОВЕНЬ] источник: сообщение`.

LOG_SYSLOG does not break file logging. Переменная LOG_SYSLOG=1. Ожидается:
запись в файл работает как обычно, бот завершается с ошибкой токена.

### Ручная проверка syslog (Linux)

Автотест не может прочитать системный журнал, поэтому доставку проверяют
вручную. Запуск: `LOG_SYSLOG=1 ./build/schedule_bot` без BOT_TOKEN. Затем
`journalctl -t schedule_bot -n 5` или `tail /var/log/syslog`. Ожидается: две
записи, `main: bot starting` с приоритетом info и `main: BOT_TOKEN is not set`
с приоритетом err. Эта проверка выполнена 8 декабря 2026 на Linux с
подставным сокетом `/dev/log`: пришли приоритеты 14 (user.info) и 11
(user.err), текст без токена.
