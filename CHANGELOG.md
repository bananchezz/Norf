# Изменения / Changelog

## [0.2.0](https://github.com/bananchezz/Norf/releases/tag/v0.2.0)

### По-русски

- Компилятор объединяет частые инструкции в циклах и присваиваниях. Виртуальная машина вызывает методы коллекций напрямую. Таблица номеров строк байткода хранит диапазоны.
- Ускорены словари, заполнение списков, обход и индексация UTF-8. Сокращено число выделений памяти. Сборщик мусора пропускает объекты без ссылок при обходе и очищает кеш символов. [Результаты шести задач](RELEASE_NOTES.md#производительность).
- Добавлены `try { … } catch err { … }` и `throw выражение`. Замыкания сохраняют захваченные значения после перехода в обработчик. Повторный импорт после ошибки инициализации разрешён.
- Появились локальные зависимости в `norf_modules`, манифест `norf.json`, фиксация файлов по SHA-256 в `norf.lock` и отдельный `norf-pkg` на Python 3.9+. Поддержаны локальные файлы, каталоги с зависимостями и отдельные файлы по HTTPS.
- Встроенный модуль `http` использует curl для синхронных запросов. Добавлены библиотеки событий, маршрутизации и Telegram Bot API, а также эхо-бот.
- Обновлены установщики, русская и английская документация, тесты сети и сборок. Архивы исключают идентификаторы владельца исходных файлов и данные пользователя из полей владельца.
- Обновление с 0.1.0 выполняется повторным запуском установщика. Старые относительные импорты `.norf` сохранены. Для исключений оставляйте пробел после `throw`, поскольку `throw(x)` остаётся вызовом функции.

### English

- Fused loop and assignment bytecodes, direct collection method calls and compressed source line tables reduce dispatch and allocation overhead.
- Faster dictionary access, list allocation and UTF-8 traversal. The GC skips tracing leaf objects and clears weak character caches. See the [benchmark table](RELEASE_NOTES.md#производительность).
- Added `try/catch` and `throw` with closure-safe unwinding and retryable failed module initialization.
- Added local dependency resolution and the optional Python 3.9+ `norf-pkg` tool. It records SHA-256 pins, handles nested directory dependencies and accepts standalone HTTPS source files.
- Added blocking HTTP/HTTPS requests via curl, event and routing libraries, a Telegram Bot API client and an echo bot.
- Updated both installers, bilingual documentation, integration tests and cross-platform packaging. Release archives omit local owner details.
- Upgrade by rerunning the installer. Existing relative `.norf` imports work as before. Use a space after `throw` for an exception. `throw(x)` remains a function call.

## [0.1.0](https://github.com/bananchezz/Norf/releases/tag/v0.1.0)

Первый выпуск с байткодом, сборщиком мусора, REPL, локальными модулями и стандартной библиотекой.

Initial release with a bytecode VM, tracing GC, REPL, local modules and standard library.
