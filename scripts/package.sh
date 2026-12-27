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
export LC_ALL=C COPYFILE_DISABLE=1
pack_tar() {
    if tar --version | grep -q 'GNU tar'; then
        tar --sort=name --owner=0 --group=0 --numeric-owner --format=ustar -czf "$1" "$2"
    else
        tar --uid 0 --gid 0 --uname root --gname root --format ustar -czf "$1" "$2"
    fi
}
mkdir "$root" "$tmp/archives"
if [ -e .git ] && command -v git >/dev/null 2>&1; then
    # Use the index as an allowlist, including during local builds.
    git ls-files -z >"$tmp/tracked"
    tar -cf "$tmp/tracked.tar" --null -T "$tmp/tracked"
    tar -xf "$tmp/tracked.tar" -C "$root"
else
    cp -R .github .gitignore .gitattributes Makefile CMakeLists.txt README.md README.en.md CHANGELOG.md BUILDING.md \
        INSTALL.md INSTALL.en.md RELEASE_NOTES.md LICENSE third_party main.norf install.sh install.ps1 norf-pkg norf-pkg.cmd lib \
        docs examples tests benchmarks scripts editors packaging src "$root/"
fi
chmod 755 "$root/norf-pkg" "$root/install.sh"
if find "$root" \( -type l -o -name '.env*' -o -name '*.pem' -o -name '*.key' -o -name 'norf_modules' -o -name '__pycache__' \) -print | grep -q .; then
    echo "Refusing to package links, secrets or generated files" >&2
    exit 1
fi
(
    cd "$tmp"
    pack_tar "archives/$name-src.tar.gz" "$name"
    if command -v zip >/dev/null 2>&1; then zip -Xqr "archives/$name-src.zip" "$name"; fi
)

package() {
    target=$name-$1
    program=$2
    exe=norf
    case "$target" in *-windows-*) exe=norf.exe ;; esac
    test -s "$program"
    cp -R "$root" "$tmp/$target"
    cp "$program" "$tmp/$target/$exe"
    if [ "$exe" = norf.exe ]; then
        cp build/cross/libcurl-x64.dll build/cross/sqlite3.dll "$tmp/$target/"
        cp -R build/cross/third_party/win-libs "$tmp/$target/third_party/"
    fi
    chmod 755 "$tmp/$target/$exe" "$tmp/$target/install.sh"
    (
        cd "$tmp"
        if [ "$exe" = norf.exe ]; then
            zip -Xqr "archives/$target.zip" "$target"
        else
            pack_tar "archives/$target.tar.gz" "$target"
        fi
    )
}

if [ "$input" = --release ]; then
    for target in linux-x86_64 linux-aarch64 macos-x86_64 macos-aarch64; do
        package "$target" "build/cross/$target"
    done
    package windows-x86_64 build/cross/windows-x86_64.exe
    python3 scripts/checksums.py "$tmp/archives"
    mkdir -p build/stage
    for target in linux-x86_64 linux-aarch64 macos-x86_64 macos-aarch64 windows-x86_64; do
        stage="build/stage/$name-$target"
        if [ -e "$stage" ]; then
            # Preserve previous staging trees instead of removing unknown user files.
            archive=$(mktemp -d "build/stage/.previous.XXXXXXXX")
            mv "$stage" "$archive/"
        fi
        mv "$tmp/$name-$target" "$stage"
    done
else
    os=$(uname -s | tr '[:upper:]' '[:lower:]')
    package "$os-$(uname -m)-local${2:-}" "$binary"
fi
for file in "$tmp"/archives/*; do
    printf '%s/%s\n' "$dest" "${file##*/}"
    mv "$file" "$dest/"
done
