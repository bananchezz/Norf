[Главная](README.md) · [Установка](INSTALL.md) · [Installation](INSTALL.en.md) · [Установщики](packaging/README.md)

# Сборка и распространение Norf 0.3.0

Для запуска обычной программы достаточно [готовой сборки](INSTALL.md). Чтобы собрать интерпретатор, откройте корень чистой копии репозитория или распакуйте `norf-0.3.0-src.tar.gz` либо `norf-0.3.0-src.zip` и перейдите в каталог `norf-0.3.0`.

## Linux и macOS

Понадобятся компилятор C11, Make и стандартные средства оболочки. Для macOS подойдут Command Line Tools. Во время сборки программа [embed.c](scripts/embed.c) превращает исходник [менеджера пакетов](src/pkg.norf) в `build/pkg.inc`. При запуске `norf pkg` интерпретатор выполняет встроенный код без внешних скриптов и Python.

```sh
make
./norf --version
./norf main.norf
make test
```

Ожидаемый вывод первых двух команд запуска — `Norf 0.3.0` и `Привет, Norf!`. По умолчанию Make включает оптимизацию `-O3`. Перед сменой компилятора или параметров выполните `make clean`. Например, для отладки соберите проект командой `make CC=clang CFLAGS="-O2 -g"`.

В Linux готовые сборки рассчитаны на glibc 2.28 и новее. Для тестов и дополнительных функций установите системные библиотеки.

| Функция | Зависимость в Linux |
| --- | --- |
| HTTP/HTTPS, загрузка пакетов | `libcurl.so.4` версии 7.66+ с TLS и асинхронным DNS, доверенные корневые сертификаты |
| Проверка SHA-256 менеджером пакетов | `libcrypto.so.3` или `libcrypto.so.1.1` |
| SQLite | `libsqlite3.so.0` |

В macOS используются системные библиотеки. Модуль HTTP вызывает libcurl через её C API. Для запросов не требуется отдельная программа `curl`.

### Установка для текущего пользователя

Запустите `sh install.sh` по [инструкции](INSTALL.md#linux-и-macos) либо установите обе команды в собственный префикс вручную.

```sh
make install PREFIX="$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
norf --version
norf pkg --help
```

Чтобы сохранить путь для будущих сеансов, добавьте строку с `export` в настройки оболочки. Цель `install` копирует `norf` и совместимую команду `norf-pkg` в `PREFIX/bin`. Для подготовки системных пакетов можно задать `DESTDIR`.

## Сборка через CMake

Поддерживается CMake от 3.16. Для Linux и macOS выполните следующие команды.

```sh
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake --parallel
(cd build-cmake && ctest --output-on-failure)
./build-cmake/norf examples/convert.norf
cmake --install build-cmake --prefix "$HOME/.local"
```

## Windows

Для сборки из исходников нужны MinGW-w64, CMake и Python 3 для подготовки DLL. Выполните в PowerShell следующие команды. В готовой версии пользователь может [запустить мастер установки](INSTALL.md#windows).

```powershell
python scripts/windows-libs.py build-win
cmake -S . -B build-win -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-win --parallel
Push-Location build-win
ctest --output-on-failure
Pop-Location
.\build-win\norf.exe main.norf
python tests/check-target.py build-win/norf.exe
.\tests\install.ps1 -Binary .\build-win\norf.exe
```

[Скрипт подготовки DLL](scripts/windows-libs.py) получает официальные архивы libcurl и SQLite, проверяет контрольные суммы и помещает обе библиотеки рядом с `norf.exe`. Сохраните каталог `third_party/win-libs` при распространении. Консоль и аргументы командной строки поддерживают UTF-8.

## Дополнительные проверки

- `make test` проверяет программы и ожидаемые ошибки в [tests/cases](tests/cases), примеры документации, консоль, файловый ввод-вывод и установку во временный каталог. Для отдельной проверки установщика используйте `sh tests/install.sh ./norf`.
- `make sanitize CC=clang` собирает программу с AddressSanitizer и UndefinedBehaviorSanitizer и выполняет тот же набор тестов. Для проверки утечек на Linux задайте `ASAN_OPTIONS=detect_leaks=1`.
- `make integration` запускает на Linux проверки инструментов, зависимостей, HTTP/HTTPS, локального веб-сервера и Telegram. Нужны Python 3.9+, OpenSSL с `-addext` и возможность слушать порт на `127.0.0.1`. Для работы тестов не нужны токен и подключение к Telegram.
- `python3 tests/check-target.py ./norf` проверяет выбранный интерпретатор, включая пути с кириллицей, аргументы, импорты и файловый ввод-вывод. Для запуска через эмулятор передайте его имя перед путём к программе. При проверке ARM64 через QEMU потребуется совместимый ARM64 sysroot с динамическим загрузчиком и библиотеками.
- `python3 editors/vscode/test.py ./norf` проверяет автодополнение и диагностику через LSP. Установите Node.js 18+.
- `make bench` выполняет [короткий набор задач](benchmarks/workloads.norf) и сверяет ответы. На Linux для сравнения с предыдущей версией, CPython и Go используйте `python3 benchmarks/suite.py /путь/к/norf-0.2.0 ./norf --runs 9 --go go`. Собирайте обе версии Norf с одинаковыми флагами. Для HTTP в Norf 0.2.0 нужна программа `curl`.

## Как передать программу

1. Укажите версию Norf, рабочий каталог, команду запуска и ожидаемый результат. Положите скрипт, модули и данные вместе, сохранив относительное расположение файлов.
2. Если в проекте есть зависимости, передайте `norf.json`, `norf.lock` и исходники локальных зависимостей. В полученной копии выполните `norf pkg install`. Пути локальных модулей при импорте отсчитываются от файла с `import`, а пути `io.read` и `io.write` — от рабочего каталога.
3. Проверьте копию в отдельной директории. `norf check main.norf` проверяет синтаксис главного файла. Для проверки импортов и работы программы запустите `norf main.norf`.
4. При распространении интерпретатора сохраните [лицензию MIT](LICENSE) и [уведомления сторонних компонентов](third_party/README.md).

## Архивы для выпуска

Используйте чистую копию репозитория. [Упаковщик](scripts/package.sh) берёт список файлов из индекса Git и копирует их текущее содержимое с диска. В распакованных исходниках без Git используется перечень каталогов и файлов из скрипта. Перед упаковкой проверьте содержимое этих каталогов. Для локальной платформы достаточно `make dist`. Результат появится в `dist/local/`.

### Кросс-компиляция на Linux

Нужны Zig 0.14.1, Python 3, `tar`, `gzip`, `zip`, `unzip` и `sha256sum`. Если Zig уже установлен, пропустите первую команду. Сборка ищет `build/tools/ziglang/zig`, затем `zig` в `PATH`. Путь к другому месту установки можно указать через `ZIG`.

```sh
python3 -m pip install --target build/tools --no-deps ziglang==0.14.1
python3 scripts/windows-libs.py
make release
make verify-release
```

Архивы зависимостей Windows хранятся в `build/tools/030`. При повторном запуске их хеши проверяются заново. По умолчанию DLL и уведомления о лицензиях попадают в `build/cross/`.

Команда `make release` запускает тесты, выполняет [кросс-компиляцию](scripts/release.sh), готовит пять каталогов со сборками в `build/stage/`, семь архивов и `dist/SHA256SUMS`. Последний шаг, `make verify-release`, можно повторить отдельно. Он проверяет хеши, содержимое архивов, DLL и установку на совместимой машине Linux.

| Назначение | Файлы в `dist/` |
| --- | --- |
| Linux x86-64 и ARM64 | `norf-0.3.0-linux-x86_64.tar.gz`, `norf-0.3.0-linux-aarch64.tar.gz` |
| macOS 12+ Intel и Apple Silicon | `norf-0.3.0-macos-x86_64.tar.gz`, `norf-0.3.0-macos-aarch64.tar.gz` |
| Windows x64 | `norf-0.3.0-windows-x86_64.zip` |
| Исходники | `norf-0.3.0-src.tar.gz`, `norf-0.3.0-src.zip` |

### Установщики и контрольные суммы

На Linux подготовьте `dpkg-deb`, `bsdtar`, `zstd`, NSIS 3.11 и стандартные плагины Unicode. Сразу после `make release` выполните команды ниже. Подробности и имена файлов есть в [руководстве по пакетам](packaging/README.md).

```sh
sh scripts/build-installers.sh linux
sh scripts/build-installers.sh windows
sh scripts/build-installers.sh vscode
python3 scripts/checksums.py dist --installers
python3 scripts/checksums.py dist --installers --check
```

Файл `PKGBUILD` фиксирует хеш переносимого архива Linux x86-64. При пересборке архива заново подготовьте пакеты и контрольные суммы.

На Mac используйте тот же коммит и скопируйте весь полученный каталог `dist/`. Выполните следующие команды для сборки двух неподписанных PKG.

```sh
(cd dist && shasum -a 256 -c SHA256SUMS)
mkdir -p build/stage
for file in dist/norf-0.3.0-macos-*.tar.gz; do
    tar -xzf "$file" -C build/stage
done
sh scripts/build-installers.sh macos
python3 scripts/checksums.py dist --macos
python3 scripts/checksums.py dist --macos --check
```

Режим `--macos` включает все 15 вложений в манифест. Сохраните обновлённый `SHA256SUMS` вместе с ними. Сборка PKG проверяет извлечённый файл, а проверку запуска выполняйте на соответствующей архитектуре.

### Проверки в GitHub

[GitHub Actions](.github/workflows/ci.yml) проверяет сборки из исходников, санитайзеры, архивы и установщики. Задание Mac запускает архив для архитектуры выбранной машины. Чтобы проверить другую архитектуру, откройте **Actions → Norf tests → Run workflow**, выберите ветку и нужный образ `macos`. Если GitHub не выделил машину, повторите задание после появления свободного исполнителя.

Временные артефакты `norf-archives` и `norf-mac-installers` хранятся семь дней. Для полного набора перенесите оба PKG и обновлённый `SHA256SUMS` из второго артефакта в первый. Запустите проверку `python3 scripts/checksums.py dist --macos --check` из корня проекта. Публикация выполняется отдельно, после проверки вложений черновика и подтверждения владельца репозитория.

## Разработка интерпретатора

| Файлы | Назначение |
| --- | --- |
| [lexer.c](src/lexer.c), [compiler.c](src/compiler.c) | Лексический анализ, имена и генерация байткода |
| [norf.h](src/norf.h), [vm.c](src/vm.c) | Значения, инструкции, стек, вызов функций и загрузка модулей |
| [memory.c](src/memory.c) | Управление памятью и сборка мусора |
| [value.c](src/value.c), [operators.c](src/operators.c) | Коллекции, Unicode, сравнения и арифметика |
| [stdlib.c](src/stdlib.c), `src/lib_*.c`, [prelude.h](src/prelude.h) | Функции и модули стандартной библиотеки |
| [main.c](src/main.c), [fmt.c](src/fmt.c), [pkg.c](src/pkg.c) | Консоль, форматирование и управление пакетами |
| [platform.c](src/platform.c), [files.c](src/files.c) | Платформенные функции, пути, файлы и аргументы |
| [http_transport.c](src/http_transport.c), [lib_server.c](src/lib_server.c) | Клиент libcurl и локальный HTTP-сервер |

Сборщик мусора работает между инструкциями виртуальной машины. При добавлении нового типа объекта проверьте обход его ссылок и освобождение памяти. Для нового теста добавьте в [tests/cases](tests/cases) файл `имя.norf` и один файл с ожидаемым результатом `имя.out` или `имя.err`.
