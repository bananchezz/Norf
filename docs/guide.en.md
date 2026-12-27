[Home](../README.en.md) · [Install](../INSTALL.en.md) · [Русский](language.md)

# Writing applications with Norf 0.3.0

Norf compiles UTF-8 scripts to bytecode and runs them in a stack VM written in C11. Values carry their types at runtime. The garbage collector reclaims unreachable objects, including cycles. You can start with one expression, then extract functions and packages as the program grows.

## First script

Save this program as `main.norf` and run `norf main.norf`. It prints `Ada scored 10`.

```go
func report(name, scores, verb = "scored") {
    return f"{name} {verb} {sum(scores)}"
}

print(report("Ada", [3, 7]))
```

Top-level statements run in order. If the main script defines `main`, Norf calls it automatically afterwards. Imported modules only run their top-level statements. Use newlines to separate statements, braces for blocks and `//` or `#` for line comments.

| Command | Use |
| --- | --- |
| `norf` | Open the interactive console in a terminal. Enter `:quit` to exit |
| `norf -e 'print(6 * 7)'` | Evaluate a string from a POSIX shell |
| `norf -` | Read source from standard input |
| `norf main.norf one two` | Pass arguments. After `import "os"`, `os.args[0]` holds the script name and `os.args[1:]` holds the arguments |
| `norf check main.norf` or `norf --check main.norf` | Compile the file without running it or loading imports |
| `norf fmt main.norf` | Check syntax and write reindented source to stdout. Redirect to a different file to avoid truncating the input |
| `norf pkg --help` | List package commands |

Syntax errors show file, line, column, source excerpt, a caret and a hint. Uncaught runtime errors show the call stack. Exit status 1 reports a script error. Status 2 reports incorrect interpreter arguments or failure to open the main file. Use [the VS Code extension or standalone LSP service](../editors/vscode/README.md#english) for completion and syntax checks while editing.

## Values and flow

Use `:=` to declare a name and `=` to reassign it. `var x` initializes `x` to `nil`. Integer arithmetic checks overflow, division returns a float. Empty strings and collections, zero, `false` and `nil` are false in conditions. `&&` and `||` short-circuit.

```go
counts := {}
for word in "a b a".split() {
    counts[word] = counts.get(word, 0) + 1
}
for key, value in counts {
    if value > 1 { print(f"{key} occurs {value} times") }
}
items := list(range(5))
items.append(5)
assert(items[1:3] == [1, 2] && items[-1] == 5)
```

Use `for i in range(n)`, `for i, item in items`, a counter loop such as `for i := 0; i < n; i++`, or `for condition`. A slice excludes its end index. Negative indices count from the end. String indices refer to Unicode code points. Functions are first-class values and close over variables in surrounding scopes.

**New syntax.** Existing string concatenation and positional calls still work. Prefix quotes with `f` to insert expressions evaluated from left to right. Escape literal braces as `{{` and `}}`. Use the other type of quote inside an expression. Required parameters precede optional parameters. Defaults run once per missing argument at call time, from left to right, and may reference earlier parameters. Explicit `nil` is a supplied argument.

```go
func window(start, stop = start + 3) { return list(range(start, stop)) }
values := window(2)
print("Count " + str(len(values)))
print(f"Count {len(values)}")
assert(values == [2, 3, 4])
```

Use `try` and `catch` to handle runtime errors. The nearest active handler receives a string. Write `throw err` to rethrow. Leave a space before a parenthesized operand, as `throw(x)` calls a function named `throw`.

```go
import "json"
try {
    config := json.loads("{}")
    if "url" not in config { throw "missing URL" }
} catch err {
    print(err)
}
```

## Files and data

- `io.read(file)` reads UTF-8 text. `io.write(file, text)` replaces the file, `io.append(file, text)` appends to it. `io.exists(p)` checks existence, `io.mkdir(p)` creates one directory, and `io.list(dir)` returns names. Relative paths start at the process working directory.
- `path.join(dir, name)` combines two components. `path.base(p)` returns the final name. `path.resolve(p)` returns an absolute path for an existing object and `path.kind(p)` reports `file`, `dir`, `missing` or `other`.
- `json.loads(text)` and `json.dumps(value)` decode and encode JSON. Use strings for object keys. Read environment variables with `os.getenv(name[, fallback])`.
- `time.now()` returns Unix seconds. `time.iso([seconds])` formats a UTC timestamp as `YYYY-MM-DDTHH:MM:SSZ`. `time.parse(text)` parses that exact format for years 1970–3000. `time.clock()` measures process time.
- `regex.match(pattern, text)` checks the entire string. `regex.search(pattern, text)` returns the leftmost longest match or `nil`. Supported constructs include Unicode literals, `.` except newline, `^`, `$`, ASCII character classes, `\d`, `\s`, `\w` and the quantifiers `+`, `?` and `*`. Groups, alternatives and counted repeats are unsupported. Patterns are limited to 256 atoms, and `len(text) * (atoms + 1)` to 16 million.

```go
import "regex"
import "time"
assert(regex.search(`\d+`, "ticket 123") == "123")
assert(time.parse(time.iso(42)) == 42)
```

### SQLite

Use `sqlite.query(file, sql[, params])` for rows and `sqlite.execute(file, sql[, params])` for the number of changed rows. Pass values as a list in placeholder order. Supported values include strings, integers, finite floats, booleans and `nil`. Alias columns with `AS` to ensure unique keys and convert binary values using SQL `hex()`.

```go
import "sqlite"
rows := sqlite.query(":memory:", "SELECT ? AS name, ? AS points", ["Ada", 10])
assert(rows[0].name == "Ada")
```

Each call opens a database, runs one statement and closes the connection. Use a file to persist data between calls. Results are limited to 10,000 rows, 256 columns and a 16 MiB budget for text and cells.

## HTTP and concurrent I/O

Import `"http"` to use libcurl with connection reuse, HTTPS verification and no automatic redirects. `http.get(url[, options])`, `http.post(url, text[, options])` and `http.request(method, url[, options])` wait for a response. Use `http.encode(text)` for a URL component. Options include `headers`, `timeout` (1–300 seconds, default 15) and `body` for custom requests. Norf manages `Content-Length` and `Transfer-Encoding`. Request bodies must be text without NUL. The result contains integer `status`, lowercased `headers` and UTF-8 `body`. Handle HTTP errors such as 404 via `status`. Catch network, TLS and decoding failures with `try/catch`.

Start several operations before waiting. `http.start(method, url[, options])` returns a task ID. `http.ready(id)` checks completion and `http.poll([ms])` returns the number of completed tasks, waiting at most 0–300,000 ms (default zero). `http.await(id)` waits for that result while advancing other tasks. It consumes the ID even on transfer failure. `http.cancel(id)` releases a task and returns false for an unknown ID. `http.timer(ms)` creates a timer from 0 to 86,400,000 ms and yields `nil` when awaited. The VM runs one thread. During long computations, call `http.poll()` periodically to advance I/O.

Run the local API described below before trying this client.

```norf
import "http"
ids := []
try {
    for name in ["Ada", "Lin"] {
        ids.append(http.start("GET", "http://127.0.0.1:8080/hello/" + name))
    }
    for id in ids { print(http.await(id).body) }
} catch err {
    for id in ids { http.cancel(id) }
    print(err)
}
```

Up to 32 tasks can be outstanding, including timers and uncollected results. The client limits a request to 1 MiB and 256 headers, a response to 16 MiB including up to 64 KiB of headers, and combined response buffers to 32 MiB.

## Packages and modules

`import helper "lib/helper.norf"` resolves the file relative to the importing module. Top-level declarations are available as fields of `helper`. Use `import "events"` for a package. Built-ins take priority. Package lookup starts at the importing file and checks `norf_modules/events/main.norf` up to the nearest `norf.json` inclusive.

From the extracted archive with Norf installed, try the embedded package manager.

```sh
mkdir demo
cd demo
norf pkg init demo 1.0.0
norf pkg add events ../lib/events
norf pkg add router ../lib/router
norf pkg add web ../lib/web
norf pkg list
```

The version defaults to `0.1.0`. Use `norf pkg install` to restore and verify dependencies, `norf pkg update [name]` to refresh pins after reviewing changes, and `norf pkg remove name` to remove a dependency. The legacy `norf-pkg` entry point remains available. Commit `norf.json` and `norf.lock`. Preserve relative source paths for collaborators. The lock records SHA-256 digests of the module files. The installer does not execute package code. Importing runs code with your permissions.

Publish a directory containing `main.norf`, any sibling `.norf` files, a license and optionally a `norf.json` manifest for nested dependencies. Share a GitHub commit and install its checked-out directory with `norf pkg add prices ../prices`. For one self-contained file, pass a local path or a direct HTTPS URL such as `https://raw.githubusercontent.com/OWNER/REPO/COMMIT/main.norf` with the appropriate owner, repository and commit substituted. No redirects, URL credentials, query strings or fragments are accepted. Norf has no registry or automatic version solver.

## Events, routes and local servers

[events.bus()](../lib/events/main.norf) creates a subscription set. Register callbacks with `on(name, fn)` or `once(name, fn)`, remove one with `off(name, fn)` and invoke a snapshot of listeners with `emit(name, data)`. Results are returned in registration order.

[router.new()](../lib/router/main.norf) creates an in-process router. `add(method, pattern, handler)` registers a route. `dispatch(request)` matches the first route and fills `req.params` without percent decoding. `use(fn)` registers middleware after matching. Return `nil` to continue or a response to short-circuit the handler. Missing routes return 404.

`count(name)` returns the number of active subscriptions for an event. `clear(name)` removes them and returns the number removed. Both return zero for unknown events.

`app.after(fn)` runs response hooks in registration order, including for early responses from `use` and 404s. Return a replacement response or `nil` to keep the current one. This example prints `404` and removes the subscription.

```norf
import "events"
import "router"

bus := events.bus()
bus.on("status", func(code) { print(code) })
assert(bus.count("status") == 1)
app := router.new()
app.after(func(req, res) { bus.emit("status", res.status) })
app.dispatch({"method": "GET", "path": "/missing"})
assert(bus.clear("status") == 1)
```

Save the following program in `demo/main.norf` and run `norf main.norf`. Alternatively, start `norf examples/web/main.norf 8080` from the archive root for the [complete API](../examples/web/main.norf) including `POST /echo`.

```norf
import "router"
import "web"

app := router.new()
app.add("GET", "/hello/:name", func(req) {
    return web.json(200, {"hello": req.params.name})
})
web.serve(app, 8080)
```

Open [the local endpoint](http://127.0.0.1:8080/hello/Norf). Stop the server with Ctrl+C. `web.json(status, value)` builds a JSON response. `web.run(app, port, count)` serves a bounded number of accepted requests. Zero means no limit.

The lower-level `server.listen(port)` returns the selected loopback port (0 selects one automatically). `server.accept([ms])` waits for a client and reads `method`, `path`, `headers` and `body`. It returns `nil` on timeout or a rejected request. `server.respond(status, text[, headers])` sends a response and `server.close()` releases the listener. This HTTP/1.1 development server accepts one client at a time, one request per connection, on `127.0.0.1` only. It supports UTF-8 bodies up to 1 MiB and up to 128 headers within 16 KiB. TLS and chunked transfers are unsupported.

For bot development, see the [Telegram client and example](telegram.md). Store `TELEGRAM_BOT_TOKEN` outside the project.
