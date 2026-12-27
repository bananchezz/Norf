#!/bin/sh
# Use only the already verified archives and trees, without rebuilding Norf.
set -eu
target=${1:?expected linux, windows, macos or vscode}
version=${2:-0.3.0}
case "$version" in ''|*[!0-9.]*) exit 2 ;; esac
export LC_ALL=C COPYFILE_DISABLE=1
stage=$PWD/build/stage
dist=$PWD/dist
prefix=norf-$version
mkdir -p "$dist" build
tmp=$(mktemp -d "$PWD/build/installer.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

layout() {
    input=$1
    dest=$2
    mkdir -p "$dest/bin" "$dest/share/licenses/norf"
    install -m755 "$input/norf" "$input/norf-pkg" "$dest/bin/"
    install -m644 "$input/LICENSE" "$dest/share/licenses/norf/"
    cp -R "$input/third_party" "$dest/share/licenses/norf/"
}

linux_packages() {
    for pair in x86_64:amd64 aarch64:arm64; do
        cpu=${pair%:*}
        deb=${pair#*:}
        name=$prefix-linux-$cpu
        root=$tmp/$cpu
        layout "$stage/$name" "$root/usr"
        size=$(du -sk "$root/usr" | cut -f1)
        mkdir -p "$root/DEBIAN" "$root/usr/share/doc/norf"
        cp "$stage/$name/LICENSE" "$root/usr/share/doc/norf/copyright"
        cat > "$root/DEBIAN/control" <<CONTROL
Package: norf
Version: $version
Architecture: $deb
Maintainer: Norf contributors <368330866+bananchezz@users.noreply.github.com>
Section: interpreters
Priority: optional
Installed-Size: $size
Depends: libc6 (>= 2.28), libcurl4 (>= 7.66.0) | libcurl4t64, libsqlite3-0, libssl3 | libssl3t64 | libssl1.1, ca-certificates
Homepage: https://github.com/bananchezz/Norf
Description: Norf scripting language and command-line tools
 Compact bytecode interpreter for automation, libraries and network applications.
CONTROL
        dpkg-deb --build --root-owner-group -Zxz "$root" "$tmp/$name.deb"
        test "$(dpkg-deb -f "$tmp/$name.deb" Architecture)" = "$deb"
        dpkg-deb -x "$tmp/$name.deb" "$tmp/verify-$deb"
        cmp "$stage/$name/norf" "$tmp/verify-$deb/usr/bin/norf"
    done
    # Arch Linux and CachyOS x86_64. The PKGBUILD pins the portable asset.
    name=$prefix-linux-x86_64
    test -s "$dist/$name.tar.gz"
    sha=$(sha256sum "$dist/$name.tar.gz")
    sed -e "s/@VERSION@/$version/g" -e "s/@HASH@/${sha%% *}/g" packaging/arch/PKGBUILD.in > "$tmp/PKGBUILD"
    root=$tmp/arch
    layout "$stage/$name" "$root/usr"
    size=$(du -sb "$root/usr" | cut -f1)
    (
        cd "$root"
        cat > .PKGINFO <<INFO
pkgname = norf-bin
pkgbase = norf-bin
pkgver = $version-1
pkgdesc = Norf scripting language and command-line tools
url = https://github.com/bananchezz/Norf
builddate = ${SOURCE_DATE_EPOCH:-$(date +%s)}
packager = Norf contributors
size = $size
arch = x86_64
license = MIT
depend = glibc
depend = curl
depend = sqlite
depend = openssl
depend = ca-certificates
provides = norf=$version
conflict = norf
INFO
        bsdtar --uid 0 --gid 0 --uname root --gname root -cf "$tmp/data.tar" .PKGINFO usr
        bsdtar -cf "$tmp/manifest" --format=mtree --options='!all,type,uid,gid,mode,time,size,sha256' @"$tmp/data.tar"
        gzip -n -c "$tmp/manifest" > .MTREE
        bsdtar --uid 0 --gid 0 --uname root --gname root --zstd -cf "$tmp/$name.pkg.tar.zst" .MTREE .PKGINFO usr
        bsdtar -xOf "$tmp/$name.pkg.tar.zst" usr/bin/norf > "$tmp/verify-arch"
        cmp "$tmp/verify-arch" usr/bin/norf
    )
    mv "$tmp/PKGBUILD" "$tmp/"*.pkg.tar.zst "$tmp/"*.deb "$dist/"
}

case "$target" in
    linux) linux_packages ;;
    windows)
        name=$prefix-windows-x86_64
        # Bundle notices in one file, so uninstall never removes unknown files.
        find "$stage/$name/third_party" -type f -exec sh -c 'for f do printf "\n%s\n" "${f##*/}"; cat "$f"; done' sh {} + > "$tmp/THIRD_PARTY.txt"
        test -s "$tmp/THIRD_PARTY.txt"
        LC_ALL=C.UTF-8 makensis -V2 "-DNOTICES=$tmp/THIRD_PARTY.txt" "-DVERSION=$version" "-DINPUT=$stage/$name" "-DOUTPUT=$tmp/$name-setup.exe" packaging/windows/setup.nsi
        mv "$tmp/$name-setup.exe" "$dist/"
        ;;
    macos)
        for cpu in x86_64 aarch64; do
            name=$prefix-macos-$cpu
            layout "$stage/$name" "$tmp/$cpu"
            pkgbuild --root "$tmp/$cpu" --identifier "io.github.bananchezz.norf" \
                --version "$version" --install-location /usr/local --ownership recommended "$tmp/$name.pkg"
            pkgutil --expand-full "$tmp/$name.pkg" "$tmp/verify-$cpu"
            cmp "$tmp/verify-$cpu/Payload/bin/norf" "$stage/$name/norf"
        done
        mv "$tmp/"*.pkg "$dist/"
        ;;
    vscode)
        python3 editors/vscode/package.py "$tmp/$prefix.vsix" "$version"
        mv "$tmp/$prefix.vsix" "$dist/"
        ;;
    *) echo "Expected linux, windows, macos or vscode" >&2; exit 2 ;;
esac
