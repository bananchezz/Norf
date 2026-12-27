# Telegram Bot API

[Русский](#бот-на-norf) · [English](#build-a-bot) · [Library](../lib/telegram/main.norf) · [Example](../examples/telegram/main.norf)

## Бот на Norf

Получите токен у BotFather и задайте переменную окружения `TELEGRAM_BOT_TOKEN` через менеджер секретов. Не сохраняйте токен в репозитории. Отключите webhook и другие процессы опроса этого бота. В корне распакованного архива запустите `norf examples/telegram/main.norf`. Отправьте `/start` для приветствия с кнопкой или любой обычный текст для повтора. Остановите процесс сочетанием Ctrl+C.

Для своего приложения создайте рядом с `lib` папку `demo`. Выполните в ней `norf pkg init demo` и `norf pkg add telegram ../lib/telegram`. Сохраните код как `main.norf` и выполните `norf main.norf`.

```norf
import "os"
import "telegram"

client := telegram.client(os.getenv("TELEGRAM_BOT_TOKEN"))
app := telegram.bot(client)
app.command("hello", func(ctx) {
    name := "Norf"
    if ctx.args { name = ctx.args[0] }
    ctx.reply(f"Hello, {name}!")
})
offset := 0
for { offset = app.poll(offset) }
```

| API | Действие |
| --- | --- |
| `telegram.bot(client, username = "")` | Принимает команды `/hello`. Для `/hello@MyBot` передайте имя `"MyBot"` без `@`. Сообщения, адресованные другим ботам, пропускаются |
| `app.command(name, handler)` | Регистрирует команду без слеша. Обработчик получает один аргумент `ctx` |
| `app.on(predicate, handler)` | Если команда не найдена, выбирает первый фильтр с истинным результатом. Оба вызова получают `ctx` |
| `app.onError(handler)` | Передаёт ошибку фильтра или обработчика в `handler(err, ctx)`. Без подписки ошибка передаётся выше |
| `app.dispatch(update)` | Обрабатывает текст в `update.message`. Возвращает `true` при успешном вызове обработчика |
| `app.poll(offset, timeout = 25)` | Читает одну пачку обновлений, вызывает `dispatch` и возвращает следующее смещение. Ожидание от 0 до 30 секунд |
| `ctx.text`, `ctx.args`, `ctx.chatID`, `ctx.message`, `ctx.update` | Текст, список аргументов команды, ID чата, исходное сообщение и обновление |
| `ctx.reply(text)`, `ctx.replyButtons(text, rows)` | Отправляют ответ. Для одной строки кнопок передайте `[[telegram.button("Norf", "https://github.com/bananchezz/Norf")]]` |

Клиент предоставляет `getMe()`, `getUpdates(offset, timeout)`, `sendMessage(chatID, text)`, `sendButtons(chatID, text, rows)` и `call(method, data)` для JSON-методов. `client.setRetries(n)` задаёт от 0 до 3 дополнительных попыток, по умолчанию одну. При HTTP 429 клиент ждёт указанное в `retry_after` число секунд от 0 до 30. При отсутствии допустимого интервала ошибка передаётся вызывающему коду. При сетевых ошибках и HTTP 5xx повторяются только `getMe` и `getUpdates`, поскольку повторная отправка может дублировать сообщение.

Сохраняйте смещение между запусками и перехватывайте ошибки опроса отдельно. Если `onError` завершился без исключения, `poll` продвинет смещение даже для неудачного обработчика. В примере смещение хранится только в памяти.

## Build a bot

Set `TELEGRAM_BOT_TOKEN` through a secret manager. Disable any webhook and stop other pollers for this bot. Run `norf examples/telegram/main.norf` in the extracted archive and send `/start`. The example sends an inline link and echoes ordinary messages. Stop with Ctrl+C.

To run the example snippet above, create `demo` next to `lib`. Inside it, run `norf pkg init demo` and `norf pkg add telegram ../lib/telegram`, save the snippet as `main.norf` and run `norf main.norf`. Send `/hello Ada`.

- `telegram.bot(client, username = "")` accepts plain commands. Pass a username without `@` to accept explicitly addressed commands. `app.command(name, handler)` takes precedence over the first matching `app.on(predicate, handler)`.
- `app.dispatch(update)` processes text messages. Handlers receive `ctx.text`, `ctx.args`, `ctx.chatID`, `ctx.message` and `ctx.update`. Respond with `ctx.reply(text)` or `ctx.replyButtons(text, [[telegram.button(label, httpsURL)]])`.
- `app.poll(offset, timeout = 25)` returns the next offset. Persist it across restarts. `app.onError(func(err, ctx) { ... })` handles filter and handler failures. Returning normally advances the offset. Handle polling failures separately.
- The client supports `getMe`, `getUpdates`, `sendMessage`, `sendButtons` and `call(method, data)`. `setRetries(0..3)` defaults to one extra attempt. A 429 response requires a valid `retry_after` of 0–30 seconds. Only reads via `getMe` and `getUpdates` retry transport errors or 5xx responses to avoid duplicate sends.

For an offline check, run `python3 tests/check-telegram.py ./norf`. It uses `telegram.testClient(port)` with a dummy token and a loopback server. No live bot is required.
