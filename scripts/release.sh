#!/bin/sh
# Offline once Zig is installed. No network, repository or publishing actions.
set -eu
if [ -z "${ZIG:-}" ]; then
    if [ -x build/tools/ziglang/zig ]; then ZIG=build/tools/ziglang/zig; else ZIG=zig; fi
fi
if ! command -v "$ZIG" >/dev/null 2>&1; then
    echo "Install Zig 0.14.1 or set ZIG to the compiler path. See BUILDING.md." >&2
    exit 1
fi
for tool in zip unzip tar sha256sum; do
    command -v "$tool" >/dev/null 2>&1 || { echo "Missing $tool" >&2; exit 1; }
done
mkdir -p build/cross
export ZIG_GLOBAL_CACHE_DIR="${ZIG_GLOBAL_CACHE_DIR:-$PWD/build/zig-cache}"
export ZIG_LOCAL_CACHE_DIR="${ZIG_LOCAL_CACHE_DIR:-$PWD/build/zig-cache-local}"
printf 'Cross compiler: Zig %s\n' "$("$ZIG" version)"
compile_target() {
    label=$1
    target=$2
    shift 2
    printf 'Building %s\n' "$label"
    "$ZIG" cc -target "$target" -std=c11 -O3 -Wall -Wextra -Wpedantic \
        -Ibuild -s src/*.c -o "build/cross/$label" -lm "$@"
}
for arch in x86_64 aarch64; do
    compile_target "linux-$arch" "$arch-linux-gnu.2.28" -ldl
    compile_target "macos-$arch" "$arch-macos.12.0"
done
compile_target windows-x86_64.exe x86_64-windows-gnu -lshell32 -lbcrypt -lws2_32

case "$(uname -s)-$(uname -m)" in
    Linux-x86_64|Linux-aarch64) sh tests/run.sh "build/cross/linux-$(uname -m)" ;;
esac
sh scripts/package.sh --release
