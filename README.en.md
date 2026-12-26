# Norf 0.2.0

[Русский](README.md) · [Download](https://github.com/bananchezz/Norf/releases/tag/v0.2.0) · [Changes](CHANGELOG.md) · [Measurements](RELEASE_NOTES.md#производительность) · [MIT](LICENSE)

Norf is a dynamically typed scripting language with Go-style functions and loops, Python-style collections, closures and exceptions. The C11 interpreter compiles UTF-8 source to bytecode and runs it on a stack VM with tracing garbage collection.

## Installation

Download one archive and [SHA256SUMS](https://github.com/bananchezz/Norf/releases/download/v0.2.0/SHA256SUMS). On Linux or macOS run `uname -m`. Use `x86_64` for Intel/AMD and `aarch64` for ARM64, including machines that report `arm64`.

| Platform | Interpreter |
| --- | --- |
| Linux | [x86-64](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-linux-x86_64.tar.gz) · [ARM64](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-linux-aarch64.tar.gz) |
| macOS 12+ | [Apple Silicon](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-macos-aarch64.tar.gz) · [Intel](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-macos-x86_64.tar.gz) |
| Windows | [x64](https://github.com/bananchezz/Norf/releases/download/v0.2.0/norf-0.2.0-windows-x86_64.zip) |

**Linux and macOS.** From your download directory, set `name` to the matching archive stem. Compare the printed digest with its entry in `SHA256SUMS` before extracting. On macOS use `shasum -a 256` instead of `sha256sum`.

```sh
name=norf-0.2.0-linux-x86_64
sha256sum "$name.tar.gz"
```

```sh
tar -xzf "$name.tar.gz"
cd "$name"
./norf main.norf
sh install.sh
```

The installer puts `norf` and `norf-pkg` in `~/.local/bin` and adds the directory to your shell profile if needed. Use `sh install.sh --no-path` to manage PATH yourself. A CPU mismatch can cause an executable format error. The macOS downloads have no Apple Developer ID notarization. If your system blocks them, build from source below.

**Windows PowerShell.** Check the hash before running the second block.

```powershell
$name = 'norf-0.2.0-windows-x86_64'
Get-FileHash "$name.zip" -Algorithm SHA256
```

```powershell
Expand-Archive "$name.zip" -DestinationPath .
Set-Location $name
.\norf.exe main.norf
powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1
```

The installer updates your user PATH and places the programs in `%LOCALAPPDATA%\Norf\bin`. Reopen your terminal in the extracted folder on any platform. Run `norf --version` and `norf main.norf`. To upgrade, extract a fresh copy and run its installer again. To uninstall, remove the installed interpreter and `norf-pkg` files, including `norf-pkg.cmd` on Windows. Remove a PATH entry only if other programs do not use it.

The interpreter runs standalone. The optional HTTP client needs curl with HTTPS support on PATH, or the system curl.exe on Windows. Only the package manager needs Python 3.9+ (`python3` on Unix, `python` on Windows). The installer leaves the examples and `lib/` in the extracted directory.

## Write a script

Save this program as `scores.norf` in UTF-8 and run `norf scores.norf`. It prints `Ada, Lin`.

```go
func leaders(scores, minimum) {
    names := []
    for name, points := range scores {
        if points >= minimum { names.append(name) }
    }
    return sorted(names)
}

func main() {
    scores := {"Lin": 9, "Ada": 10, "Sam": 5}
    print(", ".join(leaders(scores, 8)))
}
```

Top-level statements run in order. The main script calls a defined `main` function automatically after those statements. Imported modules and the REPL skip that call.

| Command | Behaviour |
| --- | --- |
| `norf` | Interactive console in a terminal. Enter `:quit` to leave |
| `norf --check scores.norf` | Compile the file without running it or loading imports |
| `norf -e 'print(sum(range(10)))'` | Evaluate a string |
| `norf -` | Read source from standard input |
| `norf examples/frequencies.norf red blue red` | Run a file with arguments in `os.args`. Index 0 holds the file name |

### Values, control flow and functions

Declare a binding with `:=` or `var` and reassign with `=`. Blocks use braces. Use `//` for comments. Values include `nil`, booleans, signed 64-bit integers, floats, UTF-8 strings, lists, dictionaries, ranges, modules and functions. Integer overflow raises an error. Division produces a float. Zero, `nil`, `false` and empty collections and strings are false in conditions.

```go
func counter(start) {
    func next() {
        start += 1
        return start
    }
    return next
}

next := counter(5)
values := []
for i in range(4) { values.append(next()) }
assert(values[1:3] == [7, 8])
assert(values[-1] == 9)
for i := 0; i < len(values); i++ {
    if values[i] % 2 == 0 { continue }
    print(values[i])
}
```

Slices exclude the end index. Negative indices count from the end. Use `for value in xs` for values and `for index, value in xs` for pairs. A dictionary yields keys or key/value pairs. Strings are indexed by Unicode code point. Functions capture enclosing variables and can be passed as callbacks.

### Standard library and errors

```go
import "json"

try {
    config := json.loads("{\"limit\": 0}")
    if config.limit <= 0 { throw "expected a positive limit" }
} catch err {
    print(err)
}
```

The nearest active `catch` receives an error string. It handles explicit throws, failed calls, imports and runtime errors. Use `throw err` to rethrow. Leave a space after `throw` because `throw(x)` calls a function named `throw` for compatibility. Likewise, `throw-1` is subtraction and `throw -1` raises an exception. Syntax errors in the main file occur before execution. An uncaught error ends the script with exit status 1.

| Task | Examples |
| --- | --- |
| Transform data | `len(xs)`, `sum(xs)`, `sorted(xs)`, `list(range(3))`, `map(fn, xs)`, `filter(fn, xs)` |
| Work with text | `s.split(",")`, `s.strip()`, `s.lower()`, `", ".join(xs)` |
| Update collections | `xs.append(x)`, `xs.pop()`, `d.get(key, fallback)`, `d.keys()`, `d.values()` |
| Read or save data | `import "io"` for `io.read(path)` and `io.write(path, text)`. Use `json.loads(text)` and `json.dumps(value)` with `import "json"` |
| Access the environment | `import "os"` for `os.args` and `os.getenv(name)` |
| Import your own module | `import units "lib/units.norf"` loads a path relative to the importing file. See [convert.norf](examples/convert.norf) |

### Packages and framework tools

From the extracted archive with the tools installed, run the following commands.

```sh
mkdir demo
cd demo
norf-pkg init demo
norf-pkg add events ../lib/events
norf-pkg add router ../lib/router
norf-pkg list
```

Save the following as `demo/main.norf` and run `norf main.norf` from `demo`.

```norf
import "events"
import "router"

bus := events.bus()
bus.once("user", func(id) { print(id) })
app := router.new()
app.add("GET", "/users/:id", func(req) {
    bus.emit("user", req.params.id)
    return {"status": 200}
})
app.dispatch({"method": "GET", "path": "/users/42"})
```

[Events](lib/events/main.norf) supports `on`, `once`, `off` and synchronous `emit`. [Router](lib/router/main.norf) matches the first registered route in process. Middleware registered via `use(fn)` can return `nil` to continue or a response to stop. A missing route returns status 404. The router does not listen on a socket.

To create a library, put exported functions in `main.norf`. A directory package includes its top-level `.norf` files and can declare nested dependencies in `norf.json`. `norf-pkg add alias source` also accepts a single local file or a direct HTTPS URL ending in `.norf` with no credentials, query, fragment or redirects. Prefer immutable commit URLs. This release has no registry or version solver.

Commit `norf.json` and `norf.lock`. Share any local sources at the same relative paths. `norf-pkg install` restores `norf_modules` and verifies SHA-256 pins. Review new sources before `norf-pkg update`, which refreshes all pins. Use `norf-pkg remove alias` to drop a dependency. Built-ins take precedence. For a bare name, the VM looks for `norf_modules/alias/main.norf` from the importing file up to the nearest `norf.json`. Installing executes no package code. Importing runs code with your permissions, including file, environment and network access. Only use trusted libraries.

### HTTP and Telegram

```norf
import "http"
try {
    r := http.get("https://example.com/", {"timeout": 5})
    print(r.status, r.headers.get("content-type"), r.body[:80])
} catch err {
    print(err)
}
```

Use `http.get(url[, options])`, `http.post(url, text[, options])` or `http.request(method, url[, options])`. Options include `headers` (dictionary), `timeout` (1–300 seconds, default 15) and `body` for custom requests. `http.encode(text)` percent-encodes a URL component. Status codes including 4xx/5xx are returned with a UTF-8 body and lowercase header keys. Repeated headers keep the last value. Connection and TLS errors raise exceptions. Each call blocks while curl runs. TLS verification is enabled and redirects are not followed. Limits are 1 MiB for escaped request options, 64 KiB for response headers and 16 MiB for the full response.

Set `TELEGRAM_BOT_TOKEN` in your environment using a secret manager. Disable any webhook, then run `norf examples/telegram/main.norf` from the archive root. Send `/start` and a text message. Stop with Ctrl+C. The [example](examples/telegram/main.norf) uses long polling and keeps the update offset in memory. Add persistent offsets and retry handling before running it unattended. The [client](lib/telegram/main.norf) exposes `getMe`, `getUpdates`, `sendMessage` and `call`. The local integration test uses a mock server with a dummy token.

## Build and verify

Use a C11 compiler with Make or CMake 3.16+. On Linux or macOS run `make` and `make test`. On Linux, `make integration` needs Python, curl, OpenSSL and loopback sockets. Use `make sanitize CC=clang` for AddressSanitizer and UndefinedBehaviorSanitizer. Use the following commands on Windows with MinGW.

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
python tests/check-target.py build/norf.exe
```

For the Linux benchmark, build both versions with the same compiler and flags, then run `python3 benchmarks/compare.py ./norf-0.1.0 ./norf --runs 9`. Each task verifies its result. Times exclude process startup. Peak RSS includes the interpreter.
