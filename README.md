# Norf

[English](README.en.md) · [Что изменилось в 0.2.0](CHANGELOG.md) · [Замеры](RELEASE_NOTES.md#производительность)

Norf — небольшой язык для скриптов с динамическими типами. У него функции и циклы в стиле Go, списки, словари и срезы в духе Python. Интерпретатор на C11 компилирует исходный текст в байткод и выполняет его на стековой виртуальной машине. Память освобождает сборщик мусора.

В версии **0.2.0** уже можно обрабатывать текст и JSON, читать файлы, обращаться к HTTP API, подключать сторонние библиотеки и перехватывать ошибки. Синтаксис и библиотека ещё могут измениться.

## Скачать Norf 0.2.0

[Все файлы выпуска](https://github.com/bananchezz/Norf/releases/tag/v0.2.0) · [Инструкция по установке](INSTALL.md) · [Контрольные суммы](https://github.com/bananchezz/Norf/releases/download/v0.2.0/SHA256SUMS)

| Система | Готовый интерпретатор |
| --- | --- |
| Linux | [Intel и AMD x86-64](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-linux-x86_64.tar.gz) · [ARM64](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-linux-aarch64.tar.gz) |
| Windows | [x64](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-windows-x86_64.zip) |
| macOS 12+ | [Apple Silicon](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-macos-aarch64.tar.gz) · [Intel](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-macos-x86_64.tar.gz) |

В Linux и macOS команда `uname -m` покажет архитектуру. Для `x86_64` выберите сборку Intel и AMD, для `arm64` или `aarch64` выберите ARM64. Распакуйте архив перед запуском. Кнопка **Code → Download ZIP** скачивает исходный код для самостоятельной сборки.

## Установка и первый запуск

Выберите [готовый архив для своей системы](INSTALL.md#выбор-архива), распакуйте его и откройте терминал в папке с [main.norf](main.norf). Готовые сборки есть для Linux x86-64 и ARM64, macOS 12+ на Intel и Apple Silicon, Windows x64. Go и Python для запуска не нужны.

| Система | Запустить сразу | Установить для текущего пользователя |
| --- | --- | --- |
| [Linux и macOS](INSTALL.md#linux-и-macos) | `./norf main.norf` | `sh install.sh` |
| [Windows PowerShell](INSTALL.md#windows) | `.\norf.exe main.norf` | `powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1` |

После установки откройте новое окно терминала в той же папке и выполните команды ниже.

```sh
norf --version
norf main.norf
```

Первая команда покажет `Norf 0.2.0`, вторая выведет `Привет, Norf!`.

Для [сборки из исходников](BUILDING.md) в Linux и macOS нужны компилятор C11 и Make. В корне проекта выполните `make`, затем `make test` и `./norf main.norf`. Для замеров процессорного времени на [циклах и словарях](benchmarks/workloads.norf) запустите `make bench`.

## Пример

Сохраните этот код в UTF-8 как `scores.norf`.

```go
func leaders(scores, threshold) {
    names := []
    for name, points := range scores {
        if points >= threshold {
            names.append(name)
        }
    }
    return sorted(names)
}

scores := {"Маша": 8, "Антон": 10, "Лена": 6}
print(", ".join(leaders(scores, 8)))
```

Команда `norf scores.norf` выведет `Антон, Маша`. Для объявления переменной служит `:=`. Тип значения определяется во время выполнения. Словарь хранит пары ключей и значений, а `sorted` возвращает новый список.

Для коротких экспериментов достаточно одной строки. Чтобы войти в интерактивную консоль, запустите `norf` в терминале без аргументов. Команда `:quit` завершает сеанс.

```sh
norf -e 'print(sum(range(1, 101)))'
```

## Что нового в 0.2.0

```go
import "json"

try {
    config := json.loads("{}")
    if "url" not in config { throw "Укажите адрес API" }
} catch err {
    print(err)
}
```

Для сетевых запросов модуль `http` использует системную программу `curl`. Для управления зависимостями есть отдельная команда `norf-pkg` на Python 3.9+. Сам интерпретатор выполняет установленные пакеты самостоятельно.

## Документация

| Задача | Где искать |
| --- | --- |
| Выбрать архив, установить или обновить Norf | [Установка](INSTALL.md) |
| Запустить скрипт, передать аргументы, проверить синтаксис | [Командная строка](docs/usage.md) |
| Разобраться в типах, операторах, циклах и замыканиях | [Справочник языка](docs/language.md) |
| Прочитать файл, разобрать JSON, отсортировать данные | [Стандартная библиотека](docs/library.md) |
| Вынести код в отдельный файл | [Модули](docs/language.md#модули) |
| Установить зависимости, сделать свой пакет | [Пакеты](docs/ecosystem.md#пакеты) |
| Отправить запрос, обработать ошибку | [HTTP и HTTPS](docs/library.md#http-и-https) · [try/catch](docs/language.md#обработка-ошибок) |
| Написать фреймворк или бота | [События, маршруты и Telegram](docs/ecosystem.md) |
| Передать язык и программу другому разработчику | [Сборка и распространение](BUILDING.md) |

## Примеры для запуска

После установки каждый пример можно запустить из корня проекта командой `norf examples/имя.norf`.

| Пример | Что показывает |
| --- | --- |
| [hello.norf](examples/hello.norf) | Точку входа `main` |
| [frequencies.norf](examples/frequencies.norf) | Подсчёт слов в аргументах командной строки |
| [closures.norf](examples/closures.norf) | Два независимых счётчика с замыканиями |
| [primes.norf](examples/primes.norf) | Решето Эратосфена |
| [report.norf](examples/report.norf) | Подсчёт среднего по данным из JSON |
| [convert.norf](examples/convert.norf) | Импорт функции из [локального модуля](examples/lib/units.norf) |
| [telegram/main.norf](examples/telegram/main.norf) | [Эхо-бот с long polling](docs/ecosystem.md#бот-для-telegram), нужен токен |

## Ограничения

Norf использует собственный формат программ `.norf`. Пакеты Go и Python, статические типы Go, горутины, async/await и классы в этой версии не поддерживаются. Для запуска нужен интерпретатор Norf. Встроенные модули имеют доступ к сети, файлам и переменным окружения текущего процесса. Запускайте только код, которому доверяете.

## Лицензия

[MIT](LICENSE) © 2026 Norf contributors. Лицензии сторонних компонентов находятся в каталоге `third_party/`.
