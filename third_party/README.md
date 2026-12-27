# Компоненты готовых сборок Norf

Исходный код Norf распространяется по [лицензии MIT](../LICENSE). При передаче готовой сборки сохраняйте лицензию Norf и уведомления из этого каталога.

| Компонент | Использование | Уведомление |
| --- | --- | --- |
| Zig 0.14.1 и его библиотека времени выполнения | Кросс-компиляция пяти сборок | [zig-LICENSE.txt](zig-LICENSE.txt) |
| MinGW-w64 | Windows x64 | [mingw-w64-COPYING.txt](mingw-w64-COPYING.txt) |
| musl | Статические Linux-сборки предыдущих версий | [musl-COPYRIGHT.txt](musl-COPYRIGHT.txt) |

Сборки Norf 0.3.0 для Linux используют glibc 2.28+ и динамически загружают системные libcurl, libcrypto и SQLite по мере необходимости. Уведомление musl сохранено для старых выпусков. В macOS используются системные библиотеки.

Для Windows x64 [подготовительный скрипт](../scripts/windows-libs.py) скачивает официальные архивы [curl 8.24.0_4](https://curl.se/windows/) и [SQLite 3.55.0](https://www.sqlite.org/download.html), сверяет SHA-256 и SHA3-256 соответственно и извлекает `libcurl-x64.dll` и `sqlite3.dll`. В ZIP для Windows также входят уведомления `third_party/win-libs/` от curl и его зависимостей и ссылка на [условия распространения SQLite](https://www.sqlite.org/copyright.html). При сборке мастера установки уведомления объединяются в `THIRD_PARTY.txt`.

При обновлении Zig сверяйте уведомления с `LICENSE`, `lib/libc/musl/COPYRIGHT` и `lib/libc/mingw/COPYING` в комплекте компилятора. При обновлении DLL пересмотрите перечень компонентов, хеши и файлы уведомлений перед упаковкой. Инструкции приведены в [BUILDING.md](../BUILDING.md#архивы-для-выпуска).
