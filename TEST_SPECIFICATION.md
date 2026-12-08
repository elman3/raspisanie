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

## Ограничитель запросов

Тестируемый модуль: rate_limiter.h, rate_limiter.cpp. Файл тестов: rate_limiter_test.cpp (юнит). Требования: ФТ-5.4 (ограничение частоты запросов, 10 в минуту на пользователя). Время в тестах задаётся управляемыми часами, поэтому тесты не ждут реальную минуту.

### Юнит-тесты

RateLimiterTest.AllowsUpToMaxRequests. Вход: 10 запросов подряд от одного пользователя при лимите 10 в минуту. Ожидается: все 10 запросов пропущены.

RateLimiterTest.RejectsRequestOverLimit. Вход: 11-й запрос того же пользователя в пределах минуты. Ожидается: запрос отклонён, время ожидания 60 секунд.

RateLimiterTest.AllowsAgainAfterWindowExpires. Вход: после отказа проходит 60 секунд, затем новый запрос. Ожидается: запрос пропущен.

RateLimiterTest.LimitsUsersIndependently. Вход: пользователь 1 исчерпал лимит, затем запрос пользователя 2. Ожидается: запрос пользователя 1 отклонён, запрос пользователя 2 пропущен.

RateLimiterTest.SlidingWindowReleasesOldRequestsOneByOne. Вход: лимит 3, запросы на 0, 20 и 40 секундах, затем запросы на 50 и 60 секундах. Ожидается: на 50 секунде отказ; на 60 секунде пропущен один запрос (самый старый вышел из окна), следующий запрос отклонён.

RateLimiterTest.RetryAfterReflectsOldestRequest. Вход: лимит 2, запросы на 0 и 10 секундах, третий запрос на 15 секунде. Ожидается: отказ, время ожидания 45 секунд (до выхода из окна самого старого запроса).

RateLimiterTest.RejectedRequestsDoNotExtendBlock. Вход: лимит 2, два запроса на 0 секунде, пять отклонённых запросов на 30 секунде, запрос на 60 секунде. Ожидается: запрос на 60 секунде пропущен (отклонённые запросы блокировку не продлевают).

RateLimiterTest.FirstRejectionFlagIsSetOncePerBlock. Вход: после исчерпания лимита три отклонённых запроса подряд; затем окно истекает, лимит исчерпывается повторно. Ожидается: признак первого отказа выставлен только у первого отклонённого запроса серии и снова у первого отказа следующей серии (по нему бот пишет одну запись в журнал и одно предупреждение пользователю).

RateLimiterTest.CleanupRemovesIdleUsers. Вход: 100 пользователей по одному запросу, через 120 секунд запрос нового пользователя. Ожидается: в памяти остаётся только новый пользователь; первый из старых пользователей снова получает полный лимит.

RateLimiterTest.IsThreadSafe. Вход: 8 потоков по 5 запросов от одного пользователя (всего 40) при лимите 10. Ожидается: пропущено ровно 10 запросов.

## Рассылка расписания

Тестируемый модуль: notifier.h, notifier.cpp. Файл тестов: notifier_test.cpp (юнит). Требования: ФТ-4.1 (ежедневная рассылка расписания по времени), ФТ-5.2 (регистрация ошибок в журнале). Отправка сообщений и хранилище подписчиков в тестах заменены тестовыми объектами, время и паузы подставляются, поэтому обращений к Telegram и реальных ожиданий нет.

### Юнит-тесты

DayOfWeekTest.ReturnsZeroForSundayAndOneForMonday. Вход: даты 5, 10 и 11 октября 2026 и 1 января 2026. Ожидается: понедельник даёт 1, суббота 6, воскресенье 0, четверг 4.

ClassifyTelegramResponseTest.MapsApiResponsesToSendStatus. Вход: ответ API с ok=true, пустой объект (сетевой сбой), ошибки с кодами 403, 502 и 400. Ожидается: успех, повторить, подписчик заблокировал бота, повторить, постоянная ошибка соответственно.

ClassifyTelegramResponseTest.ReadsRetryAfterFromTooManyRequests. Вход: ошибка 429 с параметром retry_after=7 и ошибка 429 без параметра. Ожидается: повторить через 7 секунд; во втором случае через 5 секунд (значение по умолчанию).

NotifierTest.SendsScheduleToEverySubscriber. Вход: два подписчика из разных групп, запуск рассылки на понедельник. Ожидается: отправлено два сообщения, каждому с расписанием его группы; в статистике отправлено 2.

NotifierTest.BuildsMessageOncePerGroup. Вход: три подписчика одной группы. Ожидается: текст расписания собран один раз, отправлено три сообщения.

NotifierTest.SkipsSundays. Вход: запуск рассылки на воскресенье при наличии подписчика. Ожидается: ни одно сообщение не отправлено.

NotifierTest.SkipsSubscribersWithoutScheduleAndContinues. Вход: первый подписчик с несуществующей группой, второй с обычной. Ожидается: первый пропущен (в журнале предупреждение), второй получил сообщение; в статистике пропущено 1, отправлено 1.

NotifierTest.DisablesSubscriptionWhenUserBlockedBot. Вход: на отправку первому из двух подписчиков отвечает ошибка «бот заблокирован». Ожидается: первый удалён из списка рассылки, второй получил сообщение; в статистике заблокировано 1, отправлено 1.

NotifierTest.RetriesTemporaryFailureAndWaitsRetryAfter. Вход: две временные ошибки с retry_after=3, затем успех. Ожидается: три попытки отправки, перед повторами пауза по 3 секунды, сообщение доставлено, ошибок в статистике нет.

NotifierTest.GivesUpAfterMaxAttempts. Вход: временные ошибки на каждую попытку. Ожидается: ровно 3 попытки (значение по умолчанию), в статистике ошибок 1, отправлено 0 (в журнале запись об ошибке, ФТ-5.2).

NotifierTest.DoesNotRetryPermanentFailure. Вход: постоянная ошибка отправки. Ожидается: одна попытка без повторов, в статистике ошибок 1.

NotifierTest.PausesBetweenMessages. Вход: два подписчика. Ожидается: после каждой отправки пауза 50 мс (защита от лимита Telegram на частоту сообщений).

NotifierTest.TickStartsBroadcastOncePerDayAtConfiguredTime. Вход: проверка времени в 07:29, 07:30, 07:31 одного дня и в 07:30 следующего дня. Ожидается: в 07:29 рассылки нет; в 07:30 рассылка запущена; в 07:31 повторного запуска нет; на следующий день рассылка снова запускается.

NotifierTest.TickDoesNotSendWhenStartedTooLate. Вход: проверка времени в 15:00 и в 07:45. Ожидается: в 15:00 рассылка пропущена (слишком поздно), в 07:45 отправлена (допустимое опоздание до 60 минут).

NotifierTest.StartAndStopBackgroundThread. Вход: повторный запуск и повторная остановка фонового потока. Ожидается: без зависаний и падений, поток останавливается быстро.

ScheduleMessageBuilderTest.BuildsTodayScheduleForGroupByWeekParity. Вход: расписание с занятиями нечётной и чётной недели в понедельник; запросы на 5 октября 2026 (нечётная неделя), 12 октября (чётная) и для несуществующей группы. Ожидается: на нечётную неделю в тексте только занятие нечётной недели, на чётную только чётной; для несуществующей группы пустая строка.
