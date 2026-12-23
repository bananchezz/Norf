# Компоненты готовых сборок Norf

Исходный код Norf распространяется по [лицензии MIT](../LICENSE). Здесь находятся уведомления из комплекта Zig 0.14.1, использованного для кросс-компиляции.

| Компонент | Сборки | Уведомление |
| --- | --- | --- |
| Zig и его исполняемая библиотека | Все пять платформ | [zig-LICENSE.txt](zig-LICENSE.txt) |
| musl | Статические сборки для Linux | [musl-COPYRIGHT.txt](musl-COPYRIGHT.txt) |
| MinGW-w64 | Windows x64 | [mingw-w64-COPYING.txt](mingw-w64-COPYING.txt) |

При смене версии инструментов сверяйте эти файлы с файлами `LICENSE`, `lib/libc/musl/COPYRIGHT` и `lib/libc/mingw/COPYING` в установленном комплекте Zig.
