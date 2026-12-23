#!/bin/sh
# Package exactly the project files. Stage in a private directory so a failed
# build cannot silently reuse a binary from an earlier release.
set -eu
input=${1:-./norf}
binary=$input
if [ "$input" = --release ]; then binary=./norf; fi
version=$("$binary" --version | awk '$1 == "Norf" {print $2}')
test -n "$version"
name=norf-$version
dest=$PWD/dist
if [ "$input" != --release ]; then dest=$dest/local; fi
mkdir -p "$dest"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/norf-dist.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
root=$tmp/$name
mkdir "$root" "$root/src" "$tmp/archives"
cp -R .github .gitignore .gitattributes Makefile CMakeLists.txt README.md BUILDING.md \
    INSTALL.md RELEASE_NOTES.md LICENSE third_party main.norf install.sh install.ps1 \
    docs examples tests benchmarks scripts "$root/"
cp src/*.c src/*.h "$root/src/"
(
    cd "$tmp"
    tar -czf "archives/$name-src.tar.gz" "$name"
    if command -v zip >/dev/null 2>&1; then zip -qr "archives/$name-src.zip" "$name"; fi
)

package() {
    target=$name-$1
    program=$2
    exe=norf
    case "$target" in *-windows-*) exe=norf.exe ;; esac
    test -s "$program"
    cp -R "$root" "$tmp/$target"
    cp "$program" "$tmp/$target/$exe"
    chmod 755 "$tmp/$target/$exe" "$tmp/$target/install.sh"
    (
        cd "$tmp"
        if [ "$exe" = norf.exe ]; then
            zip -qr "archives/$target.zip" "$target"
        else
            tar -czf "archives/$target.tar.gz" "$target"
        fi
    )
}

if [ "$input" = --release ]; then
    for target in linux-x86_64 linux-aarch64 macos-x86_64 macos-aarch64; do
        package "$target" "build/cross/$target"
    done
    package windows-x86_64 build/cross/windows-x86_64.exe
    (cd "$tmp/archives" && sha256sum *.tar.gz *.zip >SHA256SUMS)
else
    os=$(uname -s | tr '[:upper:]' '[:lower:]')
    package "$os-$(uname -m)-local${2:-}" "$binary"
fi
for file in "$tmp"/archives/*; do
    printf '%s/%s\n' "$dest" "${file##*/}"
    mv "$file" "$dest/"
done
