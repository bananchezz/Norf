"""End-to-end language server smoke test using only Node, Python and Norf."""
from pathlib import Path
import json
import subprocess
import sys

base = Path(__file__).resolve().parent
norf = str(Path(sys.argv[1]).resolve())
uri = "file:///test.norf"
p = subprocess.Popen(["node", base / "lsp.js", norf], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

def send(method, params=None, request_id=None):
    value = {"jsonrpc": "2.0", "method": method, "params": params}
    if request_id is not None:
        value["id"] = request_id
    body = json.dumps(value,ensure_ascii=False).encode()
    p.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode() + body)
    p.stdin.flush()

def read():
    line = p.stdout.readline()
    assert line.startswith(b"Content-Length: ")
    assert p.stdout.readline() == b"\r\n"
    return json.loads(p.stdout.read(int(line.split(b":")[1])))

try:
    send("initialize", {}, 1)
    assert read()["result"]["capabilities"]["textDocumentSync"] == 1
    send("textDocument/didOpen", {"textDocument":{"uri":uri,"text":'label := "Привет"\nprint(7 / 0)'}})
    assert read()["params"]["diagnostics"] == []
    send("textDocument/completion", {"textDocument":{"uri":uri},"position":{"line":0,"character":0}}, 2)
    assert {"print","label","func"} <= {v["label"] for v in read()["result"]}
    send("textDocument/didChange", {"textDocument":{"uri":uri},"contentChanges":[{"text":"a := 3\nb := )"}]})
    item = read()["params"]["diagnostics"][0]
    assert item["range"]["start"] == {"line":1, "character":5}, item
    send("textDocument/didClose", {"textDocument":{"uri":uri}})
    assert read()["params"]["diagnostics"] == []
    send("shutdown", {}, 3)
    assert read()["result"] is None
    send("exit")
    assert p.wait(timeout=5) == 0
    print("LSP initialization, Unicode text, completion, syntax checks and shutdown passed")
finally:
    if p.poll() is None:
        p.kill()
        p.wait()
