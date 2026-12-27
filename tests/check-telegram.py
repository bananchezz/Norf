"""Run Telegram commands and bounded retries entirely on the loopback interface."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time

root = Path(__file__).resolve().parents[1]
norf = Path(sys.argv[1]).resolve()
calls = []
message = {"chat": {"id": 41}, "text": "/hello@my_bot Ada Лиза"}
events = [{"update_id": 8, "message": message},
          {"update_id": 9, "message": {"chat": {"id": 42}, "text": "echo"}},
          {"update_id": 10, "message": {"chat": {"id": 43}, "text": "/fail"}},
          {"update_id": 11, "message": {"chat": {"id": 44}, "text": "/hello@elsewhere"}},
          {"update_id": 12, "edited_message": message}]
ok = (200, {"ok": True, "result": {}})
rate = {"ok": False, "error_code": 429, "parameters": {"retry_after": 0}}
plan = [
    (502, {}), (200, {"ok": True, "result": events}),
    (429, {**rate, "parameters": {"retry_after": 1}}), ok, ok,
    (500, {}), (429, rate), (429, rate),
    (429, {**rate, "parameters": {"retry_after": 31}}), ok,
    (429, rate), (200, {"ok": False}),
]


class Mock(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        calls.append((self.path, body, time.monotonic()))
        status, reply = plan.pop(0) if plan else (400, {})
        data = json.dumps(reply).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


program = '''
import t "lib/telegram/main.norf"
import "os"
c := t.testClient(int(os.args[1]))
a := t.bot(c, "My_Bot")
a.command("hello", func(ctx) {
    assert(ctx.chatID == 41 && ctx.message == ctx.update.message)
    assert(ctx.args == ["Ada", "Лиза"])
    ctx.replyButtons(ctx.args[1], [[t.button("Norf", "https://example.org/")]])
})
a.command("fail", func(ctx) { throw "test error" })
seen := []
a.onError(func(err, ctx) { seen.append([err, ctx.chatID]) })
a.on(func(ctx) { return ctx.text == "echo" }, func(ctx) { ctx.reply("ok") })
a.on(func(ctx) { return true }, func(ctx) { throw "second handler" })
assert(a.poll(8, 0) == 13)
assert(seen == [["test error",43]])
errors := []
try { c.sendMessage(4, "once") } catch err { errors.append(err) }
try { c.getMe() } catch err { errors.append(err) }
try { c.getMe() } catch err { errors.append(err) }
assert(c.getMe() == {})
c.setRetries(0)
try { c.getMe() } catch err { errors.append(err) }
try { c.getMe() } catch err { errors.append(err) }
assert(errors == ["Telegram HTTP 500","Telegram HTTP 429","Telegram HTTP 429",
                  "Telegram HTTP 429","Telegram API rejected getMe"])
bad := 0
try { c.setRetries(4) } catch err { bad++ }
try { a.command("hello", print) } catch err { bad++ }
try { t.button("bad","file:///tmp") } catch err { bad++ }
assert(bad == 3)
'''
with ThreadingHTTPServer(("127.0.0.1", 0), Mock) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        env = dict(os.environ, NO_PROXY="*", no_proxy="*", TELEGRAM_BOT_TOKEN="unused")
        subprocess.run([norf, "-e", program, str(server.server_port)], env=env,
                       cwd=root, check=True, timeout=15)
    finally:
        server.shutdown()

prefix = "/bottest-token/"
assert not plan and len(calls) == 12
assert [p for p, _, _ in calls] == [prefix + method for method in (
    ["getUpdates"] * 2 + ["sendMessage"] * 4 + ["getMe"] * 6)]
assert calls[0][1] == calls[1][1] == {"offset": 8, "timeout": 0}
assert calls[2][1] == calls[3][1] == {
    "chat_id": 41, "text": "Лиза",
    "reply_markup": {"inline_keyboard": [[{"text": "Norf", "url": "https://example.org/"}]]}}
assert calls[3][2] - calls[2][2] >= .95
assert calls[4][1] == {"chat_id": 42, "text": "ok"}
assert calls[5][1] == {"chat_id": 4, "text": "once"}
print("Telegram dispatch, inline keyboards, error handling and bounded retries passed")
