# Norf

[Русский](README.md) · [Install](INSTALL.en.md) · [Language and library guide](docs/guide.en.md) · [Changelog](CHANGELOG.md)

Norf is a programming language for automation, data processing and network applications. Start with a single expression and move shared code into packages as your project grows. Norf compiles UTF-8 source to bytecode and executes it on a stack VM written in C11. Values carry their types at runtime and a garbage collector reclaims unreachable objects.

## First five minutes

This branch documents **0.3.0**. You can [download the latest public release](https://github.com/bananchezz/Norf/releases/latest) or [build this branch from source](BUILDING.md). Download links for 0.3.0 in the [installation guide](INSTALL.en.md) become available upon publication.

1. Choose a package for your OS and processor. Windows x64 has a setup wizard. Linux users can choose DEB for Debian and Ubuntu or a pacman package for Arch and CachyOS. macOS builds target Intel and Apple Silicon separately. Extract portable archives before use.
2. Save this program as `main.norf` using UTF-8.

```go
func report(name, scores, unit = "points") {
    return f"{name} scored {sum(scores)} {unit}"
}

scores := [7, 9]
scores.append(8)
print(report("Ada", scores))
```

3. Open a new terminal in that directory and run the following commands.

```sh
norf --version
norf check main.norf
norf main.norf
```

The program prints `Ada scored 24 points`. The `check` command validates syntax without running the script. Enter `norf` for an interactive session and `:quit` to exit. Use `norf fmt main.norf` to print formatted code.

## Projects to try

| Task | Starting point |
| --- | --- |
| Read files, count words and write JSON | [Language and library guide](docs/guide.en.md) and [frequency counter](examples/frequencies.norf) |
| Explore loops, closures and exceptions | [Guide](docs/guide.en.md) and [examples](examples) |
| Run concurrent HTTP requests or query SQLite | [Standard modules](docs/guide.en.md) |
| Write a package and pin dependencies | [Package manager and framework APIs](docs/guide.en.md) |
| Serve a local JSON API | Run `norf examples/web/main.norf` in the extracted archive and [open the endpoint](http://127.0.0.1:8080/hello/Norf). [Source](examples/web/main.norf) |
| Build a bot with commands and buttons | [Telegram Bot API](docs/telegram.md#build-a-bot) and [echo bot](examples/telegram/main.norf) |
| Set up an editor | [VS Code extension and LSP server](editors/vscode/README.md#english) |

Scripts run without a compiler. The interpreter includes the package manager. HTTP uses libcurl and the SQLite module loads SQLite from the system or the bundled Windows DLL. Check the [installation guide](INSTALL.en.md) for platform dependencies. The example server listens on loopback for local development.

## Development

[Build and test](BUILDING.md) · [Installers](packaging/README.md) · [Benchmark methodology](benchmarks/README.md) · [Release notes](RELEASE_NOTES.md) · [MIT license](LICENSE) · [Third-party components](third_party/README.md)
