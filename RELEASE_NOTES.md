## Norf 0.1.0

Первый выпуск Norf — языка для скриптов с синтаксисом в стиле Go и динамическими типами. Интерпретатор на C11 выполняет байткод, поддерживает замыкания, списки, словари, срезы и локальные модули. В стандартную библиотеку входят работа с UTF-8, файлами и JSON. Есть интерактивная консоль и проверка синтаксиса через `norf --check main.norf`.

### Как попробовать

В разделе **Assets** выберите архив для своей системы, сверьте контрольную сумму с `SHA256SUMS` и распакуйте архив. Откройте терминал в папке с `main.norf`.

| Система | Архив | Запуск без установки |
| --- | --- | --- |
| Linux x86-64 | `norf-0.1.0-linux-x86_64.tar.gz` | `./norf main.norf` |
| Linux ARM64 | `norf-0.1.0-linux-aarch64.tar.gz` | `./norf main.norf` |
| macOS 12+ Intel | `norf-0.1.0-macos-x86_64.tar.gz` | `./norf main.norf` |
| macOS 12+ Apple Silicon | `norf-0.1.0-macos-aarch64.tar.gz` | `./norf main.norf` |
| Windows x64 | `norf-0.1.0-windows-x86_64.zip` | `.\norf.exe main.norf` |

Пример выведет `Привет, Norf!`. Для установки команды `norf` используйте `sh install.sh` в Linux и macOS или `powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1` в Windows PowerShell. Подробности есть в `INSTALL.md` внутри архива.

В Linux используется статическая сборка с musl. У сборки для Apple Silicon есть подпись ad hoc. У обеих сборок macOS нет подписи Developer ID и нотаризации Apple. Сборка Windows распространяется без цифровой подписи.

Исходный код доступен в `norf-0.1.0-src.tar.gz` и `norf-0.1.0-src.zip`. Лицензия Norf — MIT. В следующих версиях синтаксис и библиотека могут измениться.
