"""Integration tests for the loopback-only server, router and JSON API."""
from contextlib import contextmanager
import http.client
import json
from pathlib import Path
import queue
import socket
import subprocess
import sys
import threading

root = Path(__file__).resolve().parents[1]
norf = Path(sys.argv[1]).resolve()


@contextmanager
def serve(*args, finite=False):
    p = subprocess.Popen([norf, *args], cwd=root, stdin=subprocess.DEVNULL,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        # Use a queue rather than select(), which cannot poll pipes on Windows.
        ready = queue.Queue()
        threading.Thread(target=lambda: ready.put(p.stdout.readline()), daemon=True).start()
        line = ready.get(timeout=10)
        assert line.startswith(b"Listening on http://127.0.0.1:"), (line, p.poll())
        yield int(line.strip().rsplit(b":", 1)[1])
        if finite:
            assert p.wait(timeout=10) == 0
        else:
            assert p.poll() is None
    finally:
        if p.poll() is None:
            p.terminate()
        _, errors = p.communicate(timeout=10)
        assert not errors, errors


def request(port, method, path, body=b"", headers=None):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    try:
        connection.request(method, path, body=body, headers=headers or {})
        response = connection.getresponse()
        assert response.getheader("Connection") == "close"
        return response.status, response.read(), response.getheader("Content-Type")
    finally:
        connection.close()


with serve(root / "examples/web/main.norf", "0") as port:
    code, body, mime = request(port, "GET", "/hello/Norf?x=1", headers={"X-Client": "tests"})
    assert code == 200 and mime.startswith("application/json")
    assert json.loads(body) == {"hello": "Norf", "client": "tests"}
    assert request(port, "GET", "/missing")[:2] == (404, b"Not Found")
    assert request(port, "POST", "/echo", b"{")[0] == 400
    data = {"value": "Привет!", "points": [1, 2, 3]}
    code, body, _ = request(port, "POST", "/echo", json.dumps(data, ensure_ascii=False).encode())
    assert code == 200 and json.loads(body) == data

    for header, expected in [
        (b"Content-Length: 1048577", 413),
        (b"Content-Length: 1\r\ncontent-Length: 2", 400),
        (b"Transfer-Encoding: chunked", 400),
        (b"X-Test: ok\nOther: bad", 400),
        (b"Content-Length: -1", 400),
    ]:
        with socket.create_connection(("127.0.0.1", port), timeout=5) as client:
            client.sendall(b"POST /echo HTTP/1.1\r\nHost: localhost\r\n" + header + b"\r\n\r\n")
            with client.makefile("rb") as stream:
                assert int(stream.readline().split()[1]) == expected
    assert request(port, "GET", "/hello/ok")[0] == 200

with serve("-e", r'''
import web "lib/web/main.norf"
import router "lib/router/main.norf"
import "server"
server.listen(0)
assert(server.accept(1) == nil)
server.close()
app := router.new()
app.add("GET", "/fail", func(req) { throw "private message" })
app.add("GET", "/inject", func(req) {
    return {"status": 200, "headers": {"X-Unsafe": "x\r\nDanger: y"}}
})
app.add("HEAD", "/", func(req) { return {"status": 200, "body": "unused"} })
web.run(app, 0, 3)
''', finite=True) as port:
    for path in ["/fail", "/inject"]:
        assert request(port, "GET", path)[:2] == (500, b"Internal Server Error")
    assert request(port, "HEAD", "/")[:2] == (200, b"")

print("Loopback server, router, middleware, JSON, request limits and cleanup passed")
