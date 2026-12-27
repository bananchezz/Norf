# Изменения / Changelog

## [0.3.0](RELEASE_NOTES.md)

### По-русски

- Сокращено число операций VM для счётчиков, целочисленной арифметики и обращений к глобальным переменным. Ускорены словари, обход текста и JSON. Циклические объекты собираются раньше.
- Добавлены `f"Привет, {name}!"`, параметры со значениями по умолчанию, диагностика с указанием места в коде, `norf check` и `norf fmt`.
- Встроенный `norf pkg` читает прежние `norf.json` и `norf.lock`. Добавление, обновление и удаление пакетов проверяют SHA-256 и сохраняют закреплённые версии соседних зависимостей. Сохранена команда `norf-pkg`.
- Нативный HTTP-клиент переиспользует соединения. Появились параллельные запросы, таймеры, отмена и локальный сервер. Добавлены SQLite, UTC, шаблоны для поиска по тексту и операции с файлами и путями.
- Обновлены библиотеки событий, маршрутизации и Telegram. Появились пример веб-API, расширение VS Code, сервер LSP и установщики для трёх платформ.
- Переносимые Linux-сборки требуют glibc 2.28+. Для сетевых запросов нужна libcurl 7.66+ с поддержкой TLS и асинхронного DNS. Сохраните обе DLL при переносе Windows-версии. [Установка и обновление](INSTALL.md).

### English

- Reduced bytecode dispatch for counters, integer arithmetic and global access. Improved dictionary, text and JSON processing. The GC reclaims transient cycles earlier.
- Added interpolated strings, default parameters, source diagnostics, `norf check` and `norf fmt`.
- Integrated `norf pkg` with SHA-256 checks and scoped dependency updates. Existing manifests, locks and the `norf-pkg` command remain supported.
- Switched to native libcurl with connection reuse, concurrent I/O, timers and cancellation. Added a local HTTP server, SQLite queries, UTC conversions, pattern matching and file and path tools.
- Extended event, router and Telegram libraries. Added a web API example, VS Code extension, LSP server and platform installers.
- Portable Linux binaries require glibc 2.28+. HTTP requires libcurl 7.66+ with TLS and asynchronous DNS. Keep both bundled DLLs with the Windows executable. [Install and upgrade](INSTALL.en.md).

## [0.2.0](https://github.com/bananchezz/Norf/releases/tag/v0.2.0)

### По-русски

- Компилятор объединяет частые инструкции в циклах и присваиваниях. Виртуальная машина вызывает методы коллекций напрямую. Таблица номеров строк байткода хранит диапазоны.
- Ускорены словари, заполнение списков, обход и индексация UTF-8. Сокращено число выделений памяти. Сборщик мусора пропускает объекты без ссылок при обходе и очищает кеш символов. [Результаты шести задач](https://github.com/bananchezz/Norf/blob/v0.2.0/RELEASE_NOTES.md#производительность).
- Добавлены `try { … } catch err { … }` и `throw выражение`. Замыкания сохраняют захваченные значения после перехода в обработчик. Повторный импорт после ошибки инициализации разрешён.
- Появились локальные зависимости в `norf_modules`, манифест `norf.json`, фиксация файлов по SHA-256 в `norf.lock` и отдельный `norf-pkg` на Python 3.9+. Поддержаны локальные файлы, каталоги с зависимостями и отдельные файлы по HTTPS.
- Встроенный модуль `http` использует curl для синхронных запросов. Добавлены библиотеки событий, маршрутизации и Telegram Bot API, а также эхо-бот.
- Обновлены установщики, русская и английская документация, тесты сети и сборок. Архивы исключают идентификаторы владельца исходных файлов и данные пользователя из полей владельца.
- Обновление с 0.1.0 выполняется повторным запуском установщика. Старые относительные импорты `.norf` сохранены. Для исключений оставляйте пробел после `throw`, поскольку `throw(x)` остаётся вызовом функции.

### English

- Fused loop and assignment bytecodes, direct collection method calls and compressed source line tables reduce dispatch and allocation overhead.
- Faster dictionary access, list allocation and UTF-8 traversal. The GC skips tracing leaf objects and clears weak character caches. See the [benchmark table](https://github.com/bananchezz/Norf/blob/v0.2.0/RELEASE_NOTES.md#производительность).
- Added `try/catch` and `throw` with closure-safe unwinding and retryable failed module initialization.
- Added local dependency resolution and the optional Python 3.9+ `norf-pkg` tool. It records SHA-256 pins, handles nested directory dependencies and accepts standalone HTTPS source files.
- Added blocking HTTP/HTTPS requests via curl, event and routing libraries, a Telegram Bot API client and an echo bot.
- Updated both installers, bilingual documentation, integration tests and cross-platform packaging. Release archives omit local owner details.
- Upgrade by rerunning the installer. Existing relative `.norf` imports work as before. Use a space after `throw` for an exception. `throw(x)` remains a function call.

## [0.1.0](https://github.com/bananchezz/Norf/releases/tag/v0.1.0)

Первый выпуск с байткодом, сборщиком мусора, REPL, локальными модулями и стандартной библиотекой.

Initial release with a bytecode VM, tracing GC, REPL, local modules and standard library.
