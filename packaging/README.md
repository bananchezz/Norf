# Installer builds

From the repository root, extract the portable archives under `build/stage/`, keeping their top-level names, e.g. `build/stage/norf-0.3.0-windows-x86_64/`. The Linux x86-64 archive must remain in `dist/` too. The build does not download tools, install system packages or publish releases.

| Command | Build environment | Output in `dist/` |
| --- | --- | --- |
| `sh scripts/build-installers.sh linux` | Linux with dpkg-deb, bsdtar, zstd, gzip, GNU coreutils | Debian packages (amd64, arm64), Arch package (x86_64), PKGBUILD |
| `sh scripts/build-installers.sh windows` | Linux with NSIS 3.11 and its standard Unicode plugins | Windows x64 setup wizard |
| `sh scripts/build-installers.sh macos` | Mac with pkgbuild and pkgutil, both Mac archives | Separate unsigned Intel and Apple Silicon PKGs |
| `sh scripts/build-installers.sh vscode` | Python 3.9+ | VS Code extension |

Run `python3 editors/vscode/test.py ./norf` with Node.js 18+ to test editor integration. For a disposable Windows GitHub runner only, use `.\packaging\windows\test.ps1 -Setup .\dist\norf-0.3.0-windows-x86_64-setup.exe`. It tests install, upgrade, PATH preservation, script execution and uninstall.

## Installing and removing

- **Windows** — run `norf-0.3.0-windows-x86_64-setup.exe` as your normal user. Rerun to upgrade. Use Settings → Apps → Installed apps → Norf to remove. The installer targets `%LOCALAPPDATA%\Norf`, adds its `bin` directory to the user PATH and keeps unrelated files during removal. It stops before writing an overlong PATH. The portable ZIP includes a PowerShell installer for that case.
- **Debian / Ubuntu** — run `sudo apt install ./norf-0.3.0-linux-x86_64.deb` (substitute `aarch64` for ARM64). Remove with `sudo apt remove norf`.
- **Arch / CachyOS** — use `sudo pacman -U ./norf-0.3.0-linux-x86_64.pkg.tar.zst`, then `sudo pacman -R norf-bin` to remove. Or put `PKGBUILD` and the verified x86-64 portable archive in a clean directory, review the recipe and run `makepkg -si` as your user. For publication to AUR, first check name availability, hash, licensing, dependencies and build in a clean chroot. This project has not submitted a package to AUR.
- **macOS** — the unsigned PKG installs system-wide in `/usr/local` and can require administrator approval. Alternatively choose the portable release and run `sh install.sh` without administrator privileges. To remove the PKG, review `pkgutil --files io.github.bananchezz.norf` and remove only the listed Norf files under `/usr/local`. Run `sudo pkgutil --forget io.github.bananchezz.norf` after removing them. A Homebrew tap would require separate per-architecture URLs, checksums and installation tests. No tap is published.
- **VS Code** — see the [extension guide](../editors/vscode/README.md).

Reopen the terminal, then use `norf --version` and `norf main.norf` from your script directory. When system package installation is unavailable, the portable archives support per-user installation.
