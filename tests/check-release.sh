#!/bin/sh
# Verify the distribution from the project root without installing it.
set -eu
version=$(awk -F '"' '/^#define NORF_VERSION / {print $2}' src/norf.h)
test -n "$version"
name=norf-$version
work=$(mktemp -d "${TMPDIR:-/tmp}/norf-verify.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 1' HUP INT TERM
case "$work" in /*) ;; *) work=$PWD/$work ;; esac

# Compute the manifest from the expected filenames, without trusting arbitrary
# paths from the manifest itself. Both missing and extra records are errors.
(
    cd dist
    sha256sum "$name-linux-aarch64.tar.gz" "$name-linux-x86_64.tar.gz" \
        "$name-macos-aarch64.tar.gz" "$name-macos-x86_64.tar.gz" \
        "$name-src.tar.gz" "$name-src.zip" "$name-windows-x86_64.zip" >"$work/sums"
    diff -u SHA256SUMS "$work/sums"
)
echo "All seven archive checksums match"

mkdir "$work/src" "$work/zip"
tar -xzf "dist/$name-src.tar.gz" -C "$work/src"
unzip -q "dist/$name-src.zip" -d "$work/zip"
source_root=$work/src/$name
diff -qr "$source_root" "$work/zip/$name"
for path in .github .gitignore .gitattributes Makefile CMakeLists.txt README.md README.en.md CHANGELOG.md \
    BUILDING.md INSTALL.md RELEASE_NOTES.md LICENSE third_party \
    main.norf install.sh install.ps1 norf-pkg norf-pkg.cmd lib docs examples tests benchmarks scripts src; do
    diff -qr "$path" "$source_root/$path"
done
test ! -e "$source_root/norf" && test ! -e "$source_root/norf.exe" || exit 1
echo 'Both source archives match this project'

for target in linux-aarch64 linux-x86_64 macos-aarch64 macos-x86_64 windows-x86_64; do
    package=$name-$target
    root=$work/$package
    case "$target" in
        windows-*)
            unzip -q "dist/$package.zip" -d "$work"
            binary=norf.exe
            build=build/cross/$target.exe
            ;;
        *)
            tar -xzf "dist/$package.tar.gz" -C "$work"
            binary=norf
            build=build/cross/$target
            test -x "$root/$binary" && test -x "$root/install.sh" || exit 1
            ;;
    esac
    test -s "$root/$binary"
    if [ -f "$build" ]; then cmp "$build" "$root/$binary"; fi
    # Compare every other file to the source distribution.
    mv "$root/$binary" "$work/$target.bin"
    diff -qr "$source_root" "$root"
    mv "$work/$target.bin" "$root/$binary"
    printf 'Verified %s\n' "$package"
done

case "$(uname -s)-$(uname -m)" in
    Linux-x86_64|Linux-aarch64)
        cd "$work/$name-linux-$(uname -m)"
        sh ./install.sh --prefix "$work/installed locally" --no-path
        export PATH="$work/installed locally/bin:$PATH"
        test "$(command -v norf)" = "$work/installed locally/bin/norf"
        test "$(norf --version)" = "Norf $version"
        norf main.norf >"$work/result"
        diff -u tests/examples/hello.out "$work/result"
        echo 'Installed archive passes norf --version and norf main.norf'
        ;;
esac
