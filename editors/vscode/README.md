# Norf for VS Code

Установите интерпретатор Norf и выберите **Extensions → … → Install from VSIX…**. Откройте скачанный файл `norf-0.3.0.vsix`. Другой вариант — `code --install-extension norf-0.3.0.vsix`. Для проверки синтаксиса укажите абсолютный путь к интерпретатору в `norf.executablePath`, если он недоступен через PATH.

В доверенных проектах расширение подсвечивает `.norf`, дополняет ключевые слова, встроенные функции и локальные имена. Введите `func`, `main`, `forin`, `try` или `print` для вызова сниппета. Диагностика компилирует текст из редактора через `norf --check -` без запуска программы. Для других редакторов с LSP запускайте `node editors/vscode/lsp.js` из корня репозитория.

## English

Install Norf, then select **Extensions → … → Install from VSIX…** and choose the downloaded `norf-0.3.0.vsix`. Alternatively run `code --install-extension norf-0.3.0.vsix`. If Norf is outside PATH, set `norf.executablePath` to the absolute path of the interpreter.

Open a trusted workspace and edit a `.norf` file. Completion includes keywords, built-ins and names declared in the current document. Snippet prefixes include `func`, `main`, `forin`, `try` and `print`. Syntax diagnostics compile the editor buffer with `norf --check -` without executing the program. Completion uses a lexical scan, with no scope or type inference.

Other LSP editors can launch `node editors/vscode/lsp.js [absolute-path-to-norf]` with Node.js 18+ over stdio. The server supports full document sync, completion and syntax diagnostics. VS Code uses the same service directly and needs no separate Node.js installation.
