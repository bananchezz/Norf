[Главная](README.md) · [English](INSTALL.en.md) · [Сборка из исходников](BUILDING.md) · [Командная строка](docs/usage.md)

# Установка Norf 0.3.0

Скачайте файл для своей системы из таблицы ниже или из раздела **Assets** на [странице выпуска v0.3.0](https://github.com/bananchezz/Norf/releases/tag/v0.3.0). Для установки готового пакета, запуска скриптов и работы с `norf pkg` не нужны компилятор или Python.

**Apple Silicon.** Сборка ARM64 и содержимое PKG проверены. Запуск на Mac с чипом Apple пока не проверен. На Mac с процессором Intel прошли тесты интерпретатора, установки и удаления.

## Выбор архива

В Linux и macOS выполните `uname -m`. Для `x86_64` выбирайте Intel/AMD, для `aarch64` или `arm64` — ARM64. В Windows проверьте тип системы в «Параметры → Система → О системе».

| Система | Установка | Переносимая версия |
| --- | --- | --- |
| Windows x64 | [Мастер EXE](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-windows-x86_64-setup.exe) | [ZIP](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-windows-x86_64.zip) |
| Linux x86-64 | [Debian / Ubuntu](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-x86_64.deb) · [Arch / CachyOS](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-x86_64.pkg.tar.zst) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-x86_64.tar.gz) |
| Linux ARM64 | [Debian / Ubuntu](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-aarch64.deb) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-aarch64.tar.gz) |
| macOS 12+ Intel | [PKG](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-x86_64.pkg) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-x86_64.tar.gz) |
| macOS 12+ Apple Silicon | [PKG](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-aarch64.pkg) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-aarch64.tar.gz) |

Перед установкой сравните SHA-256 скачанного файла со строкой в [SHA256SUMS](https://github.com/bananchezz/Norf/releases/download/v0.3.0/SHA256SUMS). Подставьте имя файла в `sha256sum ИМЯ` на Linux, `shasum -a 256 ИМЯ` на macOS или `certutil -hashfile ИМЯ SHA256` в Windows. При несовпадении остановитесь и скачайте файл заново. Исходники с пометкой `src` предназначены для самостоятельной сборки.

## Windows

1. Закройте запущенные программы Norf и откройте `norf-0.3.0-windows-x86_64-setup.exe`.
2. Пройдите шаги мастера установки. Он копирует файлы в `%LOCALAPPDATA%\Norf` и добавляет подкаталог `bin` в пользовательский PATH. Права администратора не нужны.
3. Откройте новое окно терминала и перейдите к [проверке](#проверка).

Для переносимого запуска выберите «Извлечь всё» для ZIP и откройте терминал в распакованном каталоге. Выполните `.\norf.exe main.norf`. Оставьте обе DLL рядом с `norf.exe`. Если PATH слишком длинный для мастера, можно пользоваться этой версией. Для нестандартной установки в архиве есть `install.ps1` с параметрами `-Prefix` и `-NoPath`.

## Linux и macOS

**Без прав администратора.** В папке загрузки распакуйте архив и запустите установщик. Пример для Linux x86-64. Для других систем замените `linux-x86_64` на нужный суффикс в первой строке.

```sh
name=norf-0.3.0-linux-x86_64
tar -xzf "$name.tar.gz"
cd "$name"
sh install.sh
```

Программы устанавливаются в `~/.local/bin`. Скрипт при необходимости добавляет каталог в PATH через профиль оболочки. Откройте новый терминал. Для запуска без установки сразу после распаковки выполните `./norf main.norf`. Файл `.tar.gz` нужно распаковать перед запуском. Ошибка формата исполняемого файла обычно указывает на неверный выбор архитектуры.

**Системная установка** может потребовать прав администратора. Выполните только команду для своей системы из папки загрузки.

| Система | Команда или действие |
| --- | --- |
| Debian / Ubuntu x86-64 | `sudo apt install ./norf-0.3.0-linux-x86_64.deb` |
| Debian / Ubuntu ARM64 | `sudo apt install ./norf-0.3.0-linux-aarch64.deb` |
| Arch / CachyOS x86-64 | `sudo pacman -U ./norf-0.3.0-linux-x86_64.pkg.tar.zst` |
| macOS 12+ | Откройте PKG для своего процессора. Программы устанавливаются в `/usr/local/bin`. Пакет без подписи Developer ID и нотариального заверения Apple. Если система блокирует запуск, используйте [сборку из исходников](BUILDING.md) |

Для Linux нужна glibc 2.28+. Для сетевых запросов и скачивания пакетов нужны `libcurl.so.4` версии 7.66+ и сертификаты доверенных центров. Хеширование пакетов использует `libcrypto.so.3` или `libcrypto.so.1.1`. Для SQLite нужна `libsqlite3.so.0`. Системные пакеты объявляют зависимости. В macOS используются системные библиотеки. [PKGBUILD](https://github.com/bananchezz/Norf/releases/download/v0.3.0/PKGBUILD) для Arch и подробности сборки доступны в [руководстве по пакетам](packaging/README.md). Публикация в AUR и Homebrew не предусмотрена в этом выпуске.

## Проверка

Создайте папку для проекта. В ней сохраните файл `main.norf` в UTF-8. В Windows убедитесь, что редактор не добавил расширение `.txt`.

```go
print("Привет, Norf!")
```

В этой папке откройте новый терминал и выполните команды.

```sh
norf --version
norf main.norf
```

Ожидаемый вывод — `Norf 0.3.0` и `Привет, Norf!`. Команда `norf` открывает интерактивную консоль, `:quit` завершает сеанс. Если выбрана старая версия, проверьте путь командой `where.exe norf` в Windows или `command -v norf` в Linux и macOS.

Для VS Code скачайте [расширение VSIX](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0.vsix) и выберите **Extensions → … → Install from VSIX…**. См. [настройку редактора](editors/vscode/README.md).

## Обновление и удаление

Для обновления повторите установку тем же способом. Для удаления выберите шаг ниже.

- **Windows** — «Параметры → Приложения → Установленные приложения → Norf → Удалить». Для переносимого ZIP удалите распакованные файлы, предварительно сохранив свои программы.
- **Debian / Ubuntu** — `sudo apt remove norf`. **Arch / CachyOS** — `sudo pacman -R norf-bin`.
- **macOS PKG** — сверяйтесь со [списком установленных файлов](packaging/README.md#installing-and-removing). Удаляйте только файлы Norf.
- **install.sh** — удалите `~/.local/bin/norf` и `~/.local/bin/norf-pkg`. Уберите блок `# >>> Norf PATH >>>` из настроек оболочки, только если каталог больше не нужен другим программам.
