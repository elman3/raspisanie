# Тестовая спецификация

## Логирование

Тестируемый модуль: `Logging/logger.h`, `Logging/logger.cpp`.
Файлы тестов: `Logging/logger_test.cpp` (юнит), `Logging/logger_system_test.cpp`
(системные). Требования: логирование критических событий (раздел 5.1), ФТ-5.2.

### Юнит-тесты

LogLevelTest.NamesAreUppercase. Вход: четыре уровня. Ожидается: имена DEBUG,
INFO, WARNING, ERROR.

LogLevelTest.ParsesNamesCaseInsensitivelyAndWarnAlias. Вход: строки "DEBUG",
"Error", "warn". Ожидается: распознаны как kDebug, kError, kWarning.

LogLevelTest.RejectsUnknownNameAndKeepsValue. Вход: "verbose" и пустая строка.
Ожидается: функция возвращает false, переданный уровень не изменился.

FormatTest.LineHasTimeLevelSourceAndMessage. Вход: уровень ERROR, источник
telegram, сообщение с кодом 502. Ожидается: строка вида
`2026-12-01 22:31:05 [ERROR] telegram: ...`.

FormatTest.NewlinesInMessageBecomeSpaces. Вход: сообщение с символами переноса
строки. Ожидается: запись остаётся одной строкой.

RedactTest.MasksTelegramTokenByPattern. Вход: адрес запроса с токеном в формате
Telegram. Ожидается: токен заменён на `[REDACTED]`.

RedactTest.MasksRegisteredSecretEverywhere. Вход: зарегистрированный секрет,
встречающийся в тексте дважды. Ожидается: оба вхождения заменены.

RedactTest.IgnoresTooShortSecret. Вход: секрет короче 8 символов. Ожидается: в
тексте ничего не заменяется (защита от замены коротких слов).

RedactTest.LeavesOrdinaryTextUntouched. Вход: обычное сообщение без секретов.
Ожидается: текст не изменился.

LoggerTest.CreatesMissingFolderAndWritesLine. Вход: путь к файлу во вложенных
несуществующих папках. Ожидается: папки созданы, в файле одна корректная строка.

LoggerTest.FiltersMessagesBelowMinLevel. Вход: минимальный уровень WARNING,
сообщения четырёх уровней. Ожидается: в файле только WARNING и ERROR.

LoggerTest.DebugLevelWritesEverything. Вход: уровень DEBUG, два сообщения.
Ожидается: в файле две строки.

LoggerTest.AppendsToExistingFileAfterReinit. Вход: два запуска логгера на одном
файле. Ожидается: записи первого запуска не потеряны.

LoggerTest.NeverWritesRegisteredSecretToFile. Вход: секрет внутри сообщения.
Ожидается: в файле нет секрета, на его месте `[REDACTED]`.

LoggerTest.RotatesFileWhenSizeLimitExceeded. Вход: предел 200 байт, 20 записей.
Ожидается: появился `app.log.1`, текущий файл меньше 400 байт, `.2` не создаётся.

LoggerTest.ZeroLimitDisablesRotation. Вход: предел 0, 50 записей. Ожидается:
ротации нет, все 50 строк в одном файле.

LoggerTest.UnavailableFileDoesNotCrashAndInitReturnsFalse. Вход: путь, папкой в
котором оказывается обычный файл. Ожидается: инициализация возвращает false,
последующие записи в журнал не приводят к падению.

LoggerTest.EmptyPathMeansConsoleOnlyAndSucceeds. Вход: пустой путь к файлу.
Ожидается: инициализация успешна, запись не падает.

LoggerTest.ConcurrentWritersProduceWholeLines. Вход: 4 потока по 100 записей.
Ожидается: ровно 400 строк, каждая в корректном формате, без перемешивания.

### Системные тесты

SystemLoggingTest.MissingTokenExitsWithErrorAndLogsIt. Запуск бота без
переменной BOT_TOKEN. Ожидается: ненулевой код возврата, в журнале строки
`[INFO] main: bot starting` и `[ERROR] main: BOT_TOKEN is not set`.

SystemLoggingTest.MissingScheduleFileLogsError. Токен задан, файла расписания
нет. Ожидается: ненулевой код возврата, в журнале `failed to open schedule file`.

SystemLoggingTest.CorruptedScheduleFileLogsError. Токен задан, файл не является
корректным JSON. Ожидается: в журнале `invalid or corrupted schedule json`
(ФТ-5.2).

SystemLoggingTest.JsonWithoutProgramsIsRejected. Корректный JSON без поля
programs. Ожидается: та же запись об ошибке, бот не запускается.

SystemLoggingTest.TokenNeverAppearsInLogFile. Токен бота встречается в имени
файла, которое бот пишет в сообщение об ошибке. Ожидается: в журнале нет токена,
есть `[REDACTED]` (раздел 5.4, защита данных).

SystemLoggingTest.LogLevelErrorHidesInfoLines. Переменная LOG_LEVEL=ERROR.
Ожидается: в журнале нет строк INFO, строка об ошибке есть.

SystemLoggingTest.EveryLineHasOneFormat. Проверка позиций разделителей в каждой
строке журнала. Ожидается: единый формат `время [УРОВЕНЬ] источник: сообщение`.
