"""Exercise the actual HTTP transport, without contacting any external service."""
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading

root = Path(__file__).resolve().parents[1]
norf = Path(sys.argv[1]).resolve()
calls = []
clients = []
barrier = threading.Barrier(2, timeout=5)
env = dict(os.environ, NO_PROXY="*", no_proxy="*", TELEGRAM_BOT_TOKEN="not-a-real-token")


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True

    def log_message(self, *args):
        pass

    def do_GET(self):
        data = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        clients.append(self.client_address)
        calls.append((self.command, self.path, data, self.headers))
        reply = data or "Здравствуй".encode()
        if self.path == "/barrier":
            barrier.wait()
        if self.path == "/slow":
            threading.Event().wait(3)
            self.close_connection = True
            return
        if self.path == "/invalid":
            reply = bytes([255])
        if self.path == "/pkg.norf":
            reply = b"v := 42"
        code = 404 if self.path == "/missing" else 200
        if self.path == "/bottest-token/getUpdates":
            events = [{"update_id": i, "message": {"text": t, "chat": {"id": 123}}}
                      for i, t in enumerate(["/start", "Привет!"], 1)]
            reply = json.dumps({"ok": True, "result": events}).encode()
        if self.path == "/bottest-token/sendMessage":
            reply = b'{"ok":true,"result":{}}'
        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/missing")
        else:
            self.send_response(code)
        self.send_header("X-Example", "value")
        self.send_header("Content-Length", str(len(reply)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(reply)

    do_HEAD = do_POST = do_PUT = do_GET


def start(context=None):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    if context:
        server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def run(*args, fail=False):
    p = subprocess.run([norf, *args], env=env, capture_output=True, timeout=25)
    assert p.returncode == int(fail), (args, p.stdout, p.stderr)
    return p


server = start()
port = str(server.server_port)
url = "http://127.0.0.1:" + port
text = '@file "quoted"\nurl = "file:///unexpected"\\hello\tПривет'
run("-e", r'''
import "http"
import "os"
base := os.args[1]
data := os.args[2]
assert(http.encode("a /+?") == "a%20%2F%2B%3F")
a := http.get(base + "/missing")
assert(a.status == 404 && a.body == "Здравствуй" && a.headers["x-example"] == "value")
b := http.post(base, data, {"headers":{"X-Name":"test"}})
assert(b.status == 200 && b.body == data)
assert(http.request("PUT", base, {"body":"abc"}).body == "abc")
assert(http.request("HEAD", base).body == "")
''', url, text)
assert len(calls) == 4 and calls[1][2] == text.encode() and calls[1][3]["X-Name"] == "test"
for expr in ['http.get("file:///bad")', 'http.get("ftp://bad")',
             'http.get("https://user:pw@example.invalid")',
             'http.start("GET", base, {"headers":{"Transfer-Encoding":"chunked"}})',
             'http.get(base, {"headers":{"X":"a\\r\\nB: c"}})', 'http.get(base, {"timeout":0})']:
    run("-e", 'import "http"; import "os"; base := os.args[1]; ' + expr, url, fail=True)
assert len(calls) == 4

run(root / "examples/telegram/main.norf", "--test", port)
assert len(calls) == 7
for method, path, body, headers in calls[4:]:
    assert method == "POST" and headers["Content-Type"] == "application/json"
assert calls[4][1] == "/bottest-token/getUpdates" and json.loads(calls[4][2]) == {"offset": 0, "timeout": 0}
assert calls[5][1] == calls[6][1] == "/bottest-token/sendMessage"
assert "Norf" in json.loads(calls[5][2])["text"]
assert json.loads(calls[6][2]) == {"chat_id": 123, "text": "Привет!"}
# HTTP/1.1 keep-alive, no process per request. The barrier releases only once
# both methods are executing concurrently, independent of host timing.
assert len(set(clients[:4])) == 1, clients
result = run("-e", r'''
import "http"
import "os"
base := os.args[1]
a := http.start("GET", base + "/barrier")
b := http.start("POST", base + "/barrier", {"body":"echo", "headers":{"X-Async":"OK"}})
assert(http.await(b).body == "echo")
assert(http.await(a).status == 200)
assert(!http.cancel(b))
assert(http.poll() == 0)
assert(http.get(base + "/redirect").status == 302)
bad := http.start("GET", base + "/invalid")
ok := http.start("GET", base)
assert(http.await(ok).status == 200)
try { http.await(bad) } catch err { print(err) }
slow := http.start("GET", base + "/slow")
assert(http.await(http.timer(10)) == nil)
assert(!http.ready(slow))
assert(http.cancel(slow) && !http.cancel(slow))
try { http.get(base + "/slow", {"timeout":1}) } catch err { print(err) }
assert(http.get(base).status == 200)
assert(http.poll() == 0)
http.start("GET", base + "/slow")
http.timer(100000)
''', url)
assert sum(1 for _, path, _, headers in calls
           if path == "/barrier" and headers.get("X-Async") == "OK") == 1
assert result.stdout.splitlines() == [b"http: response is not UTF-8", b"http: timeout"], result.stdout
print("Connection reuse, concurrent I/O, timers, cancellation and timeout passed")
server.shutdown()
server.server_close()
print("HTTP methods, headers, errors, URL encoding and Telegram mock passed")

if "--tls" in sys.argv:
    with tempfile.TemporaryDirectory() as tmp:
        cert, key = Path(tmp) / "cert.pem", Path(tmp) / "key.pem"
        subprocess.run(["openssl", "req", "-x509", "-nodes", "-newkey", "rsa:2048",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1",
                        "-days", "1", "-keyout", key, "-out", cert],
                       check=True, stderr=subprocess.DEVNULL)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        server = start(context)
        url = "https://127.0.0.1:" + str(server.server_port)
        program = 'import "http";import "os";assert(http.get(os.args[1]).status == 200)'
        assert b"certificate" in run("-e", program, url, fail=True).stderr
        env["CURL_CA_BUNDLE"] = str(cert)
        run("-e", program, url)
        env["SSL_CERT_FILE"] = str(cert)
        pkg = [norf, "pkg"]
        for args in (["init", "demo"], ["add", "calc", url + "/pkg.norf"], ["install"]):
            subprocess.run([*pkg, *args], env=env, cwd=tmp, timeout=10, check=True)
        script = Path(tmp) / "main.norf"
        script.write_text('import "calc"; assert(calc.v == 42)')
        run(script)
        server.shutdown()
        server.server_close()
        print("HTTPS certificate rejection and trusted TLS connection passed")
