"""Cross-language benchmark, Linux + Go >= 1.22. See benchmarks/README.md."""
import sys
import time

PAYLOAD = '{"active":true,"id":42,"items":[1,2,3,null],"name":"Norf"}'


def step(x):
    return (x*7 + 11) % 997


def functions(n):
    total = 0
    for i in range(n):
        total += step(i)
    return total


def roundtrip(n):
    import json
    total = 0
    for _ in range(n):
        result = json.dumps(json.loads(PAYLOAD), separators=(",", ":"))
        if result != PAYLOAD:
            raise ValueError("JSON round trip")
        total += len(result)
    return total


def requests(n):
    from http.client import HTTPConnection

    host, _, path = sys.argv[4].removeprefix("http://").partition("/")

    def get(conn):
        conn.request("GET", "/" + path)
        response = conn.getresponse()
        data = response.read()
        if response.status != 200 or data != b"42":
            raise ValueError("HTTP response")
        return len(data)

    def single(_):
        conn = HTTPConnection(host, timeout=5)
        try:
            return get(conn)
        finally:
            conn.close()

    if sys.argv[2] == "concurrent":
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(n) as pool:
            return sum(pool.map(single, range(n)))
    conn = HTTPConnection(host, timeout=5)
    try:
        return sum(get(conn) for _ in range(n))
    finally:
        conn.close()


def worker():
    from compare import TASKS
    name, count = sys.argv[2], int(sys.argv[3])
    if name in TASKS:
        task = TASKS[name][0]
    elif name == "json":
        import json  # load modules before signalling readiness
        task = roundtrip
    elif name == "functions":
        task = functions
    else:
        import http.client
        from concurrent.futures import ThreadPoolExecutor
        task = requests
    print("ready", flush=True)
    input()
    print(task(count), flush=True)
    input()


def sample(cmd, expected, startup, env):
    import select
    import subprocess
    from pathlib import Path

    def read_line(proc):
        if not select.select([proc.stdout], [], [], 25)[0]:
            raise TimeoutError(cmd)
        return proc.stdout.readline().strip()

    begin = time.perf_counter_ns()
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          env=env, bufsize=0) as proc:
        try:
            if not startup:
                if read_line(proc) != b"ready":
                    raise RuntimeError(f"Worker did not start: {cmd}")
                begin = time.perf_counter_ns()
                proc.stdin.write(b"\n")
            result = read_line(proc)
            elapsed = time.perf_counter_ns() - begin
            if result != str(expected).encode():
                raise RuntimeError(f"{cmd}: {result!r} != {expected}")
            status = Path(f"/proc/{proc.pid}/status").read_text()
            peak = int(next(s for s in status.splitlines() if s.startswith("VmHWM:")).split()[1])
            extra, _ = proc.communicate(b"\n", timeout=10)
            if extra or proc.returncode:
                raise RuntimeError(f"{cmd}: {proc.returncode} {extra!r}")
            return elapsed / 1e6, peak / 1024
        except BaseException:
            proc.kill()
            raise


def main():
    import argparse
    import http.server
    import os
    from pathlib import Path
    from statistics import median
    import subprocess
    import tempfile
    from threading import Thread
    from compare import TASKS

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--runs", type=int, default=9)
    parser.add_argument("--go", default="go")
    args = parser.parse_args()
    if args.runs < 1 or not Path("/proc/self/status").exists():
        parser.error("Linux procfs and a positive sample count are required")
    root = Path(__file__).resolve().parent
    interpreters = [str(p.resolve()) for p in (args.baseline, args.candidate)] + [sys.executable]
    versions = [subprocess.check_output([p, "--version"], text=True).strip() for p in interpreters]
    env = dict(os.environ, GOTOOLCHAIN="local", GO111MODULE="off", GOFLAGS="", CGO_ENABLED="0",
               NO_PROXY="*", no_proxy="*", PYTHONDONTWRITEBYTECODE="1")
    versions.append(subprocess.check_output([args.go, "version"], text=True, env=env).split()[2])
    if args.runs < 9:
        print("Smoke test only. Use at least 9 runs for publication.")
    print("CPU:", next((s.split(":", 1)[1].strip() for s in Path("/proc/cpuinfo").read_text().splitlines()
                       if s.startswith("model name")), os.uname().machine))
    print(os.uname().sysname, os.uname().release, os.uname().machine,
          next(s for s in Path("/proc/meminfo").read_text().splitlines() if s.startswith("MemTotal")))
    print(f"Median of {args.runs} runs after one discarded run, wall ms / peak RSS MiB")
    print("Concurrent row uses sequential requests on 0.2.0.")
    print("| Task | Size | " + " | ".join(versions) + " | 0.2 / 0.3 |")
    print("|---|---:|---:|---:|---:|---:|---:|", flush=True)

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        disable_nagle_algorithm = True

        def log_message(self, *args):
            pass

        def do_GET(self):
            if self.path == "/delay":
                time.sleep(0.010)
            self.send_response(200)
            self.send_header("Content-Length", "2")
            self.end_headers()
            self.wfile.write(b"42")
            self.wfile.flush()

    class Server(http.server.ThreadingHTTPServer):
        request_queue_size = 64

    tasks = {k: (n, expected) for k, (_, n, expected) in TASKS.items()}
    tasks.update(functions=(200_000, 99_588_640), json=(10_000, 10_000 * len(PAYLOAD)),
                 startup=(1, 42), http=(16, 32), concurrent=(12, 24))
    with tempfile.TemporaryDirectory() as tmp, Server(("127.0.0.1", 0), Handler) as server:
        folder = Path(tmp)
        go_start = folder / "start.go"
        go_start.write_text('package main\nimport ("fmt"; "io"; "os")\n'
                            'func main(){fmt.Println(42);io.ReadFull(os.Stdin,make([]byte,1))}\n')
        from shutil import which
        compiler = str(Path(which(args.go)).resolve())
        for exe, sources in [("startup", [go_start]), ("cpu", ["."]), ("network", ["-tags", "network", "."])]:
            subprocess.run([compiler, "build", "-trimpath", "-o", folder / exe, *sources],
                           check=True, env=env, cwd=root / "go")
        for ext, text in [("norf", 'print(42)\ninput("")\n'), ("py", "print(42,flush=True)\ninput()\n")]:
            (folder / f"start.{ext}").write_text(text)
        loopback = f"http://127.0.0.1:{server.server_port}"
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for name, (size, expected) in tasks.items():
                startup = name == "startup"
                if startup:
                    commands = [[p, folder / "start.norf"] for p in interpreters[:2]]
                    commands.extend([[sys.executable, folder / "start.py"], [folder / "startup"]])
                else:
                    arg = {"json": PAYLOAD, "http": loopback + "/",
                           "concurrent": loopback + "/delay"}.get(name, "")
                    params = [name, str(size), arg]
                    commands = [[p, root / "suite.norf", *params, mode]
                                for p, mode in zip(interpreters, ("serial", "parallel"))]
                    go_exe = "network" if name in ("http", "concurrent") else "cpu"
                    commands.extend([[sys.executable, root / "suite.py", "--worker", *params],
                                     [folder / go_exe, *params]])
                rows = [[] for _ in commands]
                for trial in range(1 + args.runs):
                    for j in range(len(commands)):
                        i = (j + trial) % len(commands)
                        value = sample(commands[i], expected, startup, env)
                        if trial:
                            rows[i].append(value)
                med = [[median(col) for col in zip(*row)] for row in rows]
                data = " | ".join(f"{ms:.3f} / {rss:.2f}" for ms, rss in med)
                print(f"| {name} | {size} | {data} | {med[0][0]/med[1][0]:.2f}× |", flush=True)
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    if sys.argv[1:2] == ["--worker"]:
        worker()
    else:
        main()
