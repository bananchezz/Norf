[English installation guide](README.en.md#installation) · [Главная](README.md) · [Сборка из исходников](BUILDING.md) · [Командная строка](docs/usage.md)

# Установка Norf 0.2.0

В готовом архиве есть интерпретатор, стандартная библиотека и первая программа `main.norf`. Для запуска достаточно распаковать архив. Установка добавляет команду `norf` в терминал текущего пользователя. Go, Python и компилятор C для этого не нужны.

[Linux и macOS](#linux-и-macos) · [Windows](#windows) · [Проверка](#проверка) · [Обновление и удаление](#обновление-и-удаление)

## Скачивание

Откройте [выпуск Norf 0.2.0](https://github.com/bananchezz/Norf/releases/tag/v0.2.0) и выберите нужный файл в **Assets** или используйте ссылки ниже. Для проверки архива скачайте [SHA256SUMS](https://github.com/bananchezz/Norf/releases/download/v0.2.0/SHA256SUMS).

### Автоматический выбор сборки Linux

Выполните блок в пустой папке. Он определяет процессор, скачивает соответствующий архив и проверяет его до распаковки. Понадобятся `curl`, `sha256sum` и `tar`.

```sh
(
    set -eu
    case "$(uname -m)" in
        x86_64) arch=x86_64 ;;
        aarch64|arm64) arch=aarch64 ;;
        *) echo "Для этой архитектуры нужна сборка из исходников" >&2; exit 1 ;;
    esac
    name="norf-0.2.0-linux-$arch"
    url="https://github.com/bananchezz/Norf/releases/download/v0.2.0/"
    curl -fL "$url$name.tar.gz" -o "$name.tar.gz"
    curl -fL "${url}SHA256SUMS" -o SHA256SUMS
    awk -v file="$name.tar.gz" '$2 == file { print }' SHA256SUMS | sha256sum -c -
    tar -xzf "$name.tar.gz"
    cd "$name"
    sh install.sh
    ./norf main.norf
)
```

После установки откройте новый терминал и выполните `norf --version`. Файл `main.norf` находится внутри распакованной папки.

## Выбор архива

В Linux и macOS выполните `uname -m`. В Windows откройте «Параметры → Система → О системе» и посмотрите «Тип системы».

| Система | Процессор | Архив |
| --- | --- | --- |
| Linux | Intel или AMD, `x86_64` | [norf-0.2.0-linux-x86_64.tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-linux-x86_64.tar.gz) |
| Linux | ARM64, `aarch64` | [norf-0.2.0-linux-aarch64.tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-linux-aarch64.tar.gz) |
| macOS 12.0 и новее | Apple Silicon, `arm64` | [norf-0.2.0-macos-aarch64.tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-macos-aarch64.tar.gz) |
| macOS 12.0 и новее | Intel, `x86_64` | [norf-0.2.0-macos-x86_64.tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-macos-x86_64.tar.gz) |
| Windows | Intel или AMD, x64 | [norf-0.2.0-windows-x86_64.zip](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-windows-x86_64.zip) |

Архивы `norf-0.2.0-src.zip` и `norf-0.2.0-src.tar.gz` содержат исходный код. Для них используйте [инструкцию по сборке](BUILDING.md).

Если вместе с архивом есть файл `SHA256SUMS`, перед распаковкой сравните контрольную сумму со строкой для вашего файла. Команды для примера ниже предполагают, что терминал открыт в папке с архивом. Подставьте имя своего файла.

| Система | Вычисление SHA-256 |
| --- | --- |
| Linux | `sha256sum norf-0.2.0-linux-x86_64.tar.gz` |
| macOS | `shasum -a 256 norf-0.2.0-macos-aarch64.tar.gz` |
| Windows PowerShell | `Get-FileHash .\norf-0.2.0-windows-x86_64.zip -Algorithm SHA256` |

Регистр букв в шестнадцатеричной записи не важен. Если значения отличаются, получите архив заново.

Сборки Linux статически скомпонованы с musl. Исполняемый файл Windows распространяется без цифровой подписи. На Apple Silicon используется подпись ad hoc. У обеих сборок macOS нет подписи Developer ID и нотаризации Apple. Если система блокирует запуск, можно [собрать Norf из исходников](BUILDING.md).

## Linux и macOS

Откройте терминал в папке с архивом. Для Linux x86-64 выполните команды ниже. Для остальных вариантов в обеих командах замените `linux-x86_64` на суффикс своего архива, например `macos-aarch64`.

```sh
tar -xzf norf-0.2.0-linux-x86_64.tar.gz
cd norf-0.2.0-linux-x86_64
```

Проверить программу до установки можно командами `./norf --version` и `./norf main.norf`. Если этого достаточно, продолжайте запускать её через `./norf` из этой папки.

Для установки выполните в распакованном каталоге одну команду.

```sh
sh install.sh
```

Установщик копирует программу в `~/.local/bin/norf` и при необходимости добавляет каталог в `PATH` через настройки оболочки. Откройте новое окно терминала или выполните в текущем окне команду `export`, которую напечатает установщик. Для стандартного каталога это `export PATH="$HOME/.local/bin:$PATH"`.

| Вариант | Команда |
| --- | --- |
| Установить без правки настроек оболочки | `sh install.sh --no-path` |
| Установить в `$HOME/tools/bin/norf` | `sh install.sh --prefix "$HOME/tools"` |
| Посмотреть справку | `sh install.sh --help` |

Для zsh используется `.zshrc` в каталоге `ZDOTDIR` или домашнем каталоге. Для Bash используются `~/.bashrc` и первый найденный файл из `~/.bash_profile`, `~/.bash_login`, `~/.profile`. Если ни одного из трёх файлов нет или используется другая оболочка, для профиля выбирается `~/.profile`.

## Windows

1. Распакуйте ZIP через «Извлечь всё». Откройте вложенную папку, где лежат `norf.exe`, `main.norf` и `install.ps1`. В именах папок и файлов можно использовать кириллицу.
2. В адресной строке Проводника введите `powershell` и нажмите Enter. В открывшемся окне можно сразу проверить запуск командами `.\norf.exe --version` и `.\norf.exe main.norf`.
3. Чтобы использовать команду `norf` из любой папки, выполните в этом окне команду ниже. Права администратора не нужны.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1
```

Для установщика нужен PowerShell 5.0 или новее. Он копирует `norf.exe` в `%LOCALAPPDATA%\Norf\bin` и добавляет этот каталог в пользовательский `PATH`. Закройте терминал и откройте его заново из папки с `main.norf`.

При необходимости укажите параметры **после** `.\install.ps1`.

| Параметр | Результат |
| --- | --- |
| `-NoPath` | Установка без изменения `PATH` |
| `-Prefix 'D:\My Tools\Norf'` | Установка в `D:\My Tools\Norf\bin` |
| `-Help` | Справка |

## Проверка

В папке с `main.norf` выполните две команды. Они одинаковы на всех платформах после установки.

```sh
norf --version
norf main.norf
```

В терминале появятся две строки.

```text
Norf 0.2.0
Привет, Norf!
```

Чтобы начать собственный проект, создайте отдельную папку, сохраните в ней файл `main.norf` в UTF-8 и запустите в этой папке `norf main.norf`.

```go
package main

func main() {
    print("Привет, Norf!")
}
```

В `bin` устанавливаются интерпретатор и менеджер пакетов. Примеры и `lib/` остаются в распакованном каталоге. Для запуска файла из другой папки передайте его путь, например `norf examples/hello.norf`. Команда `norf` без аргументов открывает интерактивную консоль в терминале. Для выхода введите `:quit`.

### Если что-то пошло не так

| Симптом | Что проверить |
| --- | --- |
| Терминал не находит команду `norf` | Откройте новое окно. Проверьте путь командой `command -v norf` в Linux и macOS или `Get-Command norf` в PowerShell. Если меняли префикс, в `PATH` нужен его подкаталог `bin` |
| Не найден `main.norf` | Перейдите в папку со скриптом или передайте полный путь. В Windows проверьте, что файл не называется `main.norf.txt` |
| Система сообщает о неверном формате программы | Сверьте операционную систему и архитектуру с таблицей архивов |
| В PowerShell кириллица отображается неверно | Выполните `chcp 65001` и повторите запуск |

## Дополнительные компоненты

- Для `import "http"` и примера Telegram нужен `curl` с поддержкой HTTPS. Проверьте `curl --version` в Linux и macOS или `curl.exe --version` в Windows. В Windows Norf использует системный `curl.exe`, в Linux и macOS ищет `curl` в `PATH`.
- Для [управления зависимостями](docs/ecosystem.md) нужен Python 3.9+ со стандартной библиотекой. Проверьте `python3 --version` в Linux и macOS или `python --version` в Windows, затем `norf-pkg --help`. Если оболочка не поддерживает `env -S`, используйте `python3 -I ~/.local/bin/norf-pkg --help`.

## Обновление и удаление

Для обновления распакуйте новый архив в отдельную папку и повторите установку с тем же префиксом. Проверьте выбранную версию командой `norf --version`.

Для удаления уберите установленный файл `~/.local/bin/norf` или `%LOCALAPPDATA%\Norf\bin\norf.exe`. В том же каталоге уберите `norf-pkg` и в Windows ещё `norf-pkg.cmd`. Если использовали собственный префикс, ищите файл в его подкаталоге `bin`. Удаляйте запись из настроек оболочки или пользовательского `PATH` только если её добавили для Norf и этот каталог больше не нужен другим программам. В Linux и macOS такие блоки помечены строками `# >>> Norf PATH >>>` и `# <<< Norf PATH <<<`. Ваши скрипты сохранятся.
