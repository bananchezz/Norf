[Home](README.en.md) · [Русский](INSTALL.md) · [Building from source](BUILDING.md)

# Installing Norf 0.3.0

Choose your download from the table below or under **Assets** on the [v0.3.0 release page](https://github.com/bananchezz/Norf/releases/tag/v0.3.0). The prebuilt interpreter and `norf pkg` require no compiler or Python.

**Apple Silicon.** We verified the ARM64 build and PKG contents. Native execution on Apple Silicon remains untested. The interpreter, installation and removal tests passed on an Intel Mac.

## Choose a download

Run `uname -m` on Linux or macOS. Select Intel/AMD for `x86_64` and ARM64 for `aarch64` or `arm64`. On Windows check **Settings → System → About → System type**.

| Platform | Installer | Portable |
| --- | --- | --- |
| Windows x64 | [EXE wizard](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-windows-x86_64-setup.exe) | [ZIP](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-windows-x86_64.zip) |
| Linux x86-64 | [Debian / Ubuntu](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-x86_64.deb) · [Arch / CachyOS](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-x86_64.pkg.tar.zst) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-x86_64.tar.gz) |
| Linux ARM64 | [Debian / Ubuntu](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-aarch64.deb) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-linux-aarch64.tar.gz) |
| macOS 12+ Intel | [PKG](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-x86_64.pkg) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-x86_64.tar.gz) |
| macOS 12+ Apple Silicon | [PKG](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-aarch64.pkg) | [tar.gz](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0-macos-aarch64.tar.gz) |

Compare the download's SHA-256 with the matching entry in [SHA256SUMS](https://github.com/bananchezz/Norf/releases/download/v0.3.0/SHA256SUMS) before installing. Replace `FILE` in `sha256sum FILE` on Linux, `shasum -a 256 FILE` on macOS, or `certutil -hashfile FILE SHA256` on Windows. Stop if the hash differs. Files marked `src` are for building from source.

## Windows

Close running Norf applications and open `norf-0.3.0-windows-x86_64-setup.exe`. The wizard installs to `%LOCALAPPDATA%\Norf` and adds its `bin` folder to your user PATH. No administrator access is required. Reopen your terminal and [run a script](#run-a-script).

For portable use, choose **Extract All** on the ZIP, open a terminal in the extracted folder and run `.\norf.exe main.norf`. Keep the two DLLs beside `norf.exe`. This also works if PATH is too long for the wizard. For custom installation the ZIP provides `install.ps1` with `-Prefix` and `-NoPath`.

## Linux and macOS

**Per-user installation.** Open a terminal in the download directory. For other platforms change `linux-x86_64` on the first line to the suffix of your download.

```sh
name=norf-0.3.0-linux-x86_64
tar -xzf "$name.tar.gz"
cd "$name"
sh install.sh
```

The installer puts the tools in `~/.local/bin` and adds the directory to your shell profile if needed. Reopen the terminal. To run directly after extracting, use `./norf main.norf`. Extract `.tar.gz` files before running anything. An executable format error often means the CPU architecture does not match.

**System-wide installation** may require administrator privileges. Choose just one option from the download directory.

| Platform | Command or action |
| --- | --- |
| Debian / Ubuntu x86-64 | `sudo apt install ./norf-0.3.0-linux-x86_64.deb` |
| Debian / Ubuntu ARM64 | `sudo apt install ./norf-0.3.0-linux-aarch64.deb` |
| Arch / CachyOS x86-64 | `sudo pacman -U ./norf-0.3.0-linux-x86_64.pkg.tar.zst` |
| macOS 12+ | Open the PKG for your processor. It installs in `/usr/local/bin`. The package is unsigned and has no Apple notarization. If your system blocks it, [build from source](BUILDING.md). |

Linux requires glibc 2.28+. Network requests and downloading packages need `libcurl.so.4` version 7.66+ and trusted CA certificates. Package hashes use `libcrypto.so.3` or `libcrypto.so.1.1`. SQLite uses `libsqlite3.so.0`. System packages declare their dependencies. macOS uses the system libraries. For Arch, see the [PKGBUILD](https://github.com/bananchezz/Norf/releases/download/v0.3.0/PKGBUILD) and [packaging guide](packaging/README.md). This release is not distributed through AUR or Homebrew.

## Run a script

Create a project folder. Save this UTF-8 text as `main.norf`. On Windows check that the editor did not append `.txt`.

```go
print("Hello, Norf!")
```

Open a new terminal in that folder and run the following commands.

```sh
norf --version
norf main.norf
```

Expect `Norf 0.3.0` followed by `Hello, Norf!`. Enter `norf` to start the interactive console and `:quit` to exit. If an earlier version appears, check `where.exe norf` on Windows or `command -v norf` on Linux and macOS.

For VS Code, download the [VSIX](https://github.com/bananchezz/Norf/releases/download/v0.3.0/norf-0.3.0.vsix) and choose **Extensions → … → Install from VSIX…**. See [editor setup](editors/vscode/README.md).

## Upgrade and remove

Repeat the installation using the same method to upgrade.

- **Windows** — use **Settings → Apps → Installed apps → Norf → Uninstall**. For portable use, save your scripts and remove the extracted files.
- **Debian / Ubuntu** — `sudo apt remove norf`. **Arch / CachyOS** — `sudo pacman -R norf-bin`.
- **macOS PKG** — review the [package receipt](packaging/README.md#installing-and-removing) and remove only the listed Norf files.
- **install.sh** — remove `~/.local/bin/norf` and `~/.local/bin/norf-pkg`. Remove the `# >>> Norf PATH >>>` block from your shell profile only if no other programs need that directory.
