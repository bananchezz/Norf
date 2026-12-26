#!/bin/sh
# Use a private, disposable Wine profile. No host registry or default prefix.
set -eu
setup=${1:?pass the path to the NSIS installer}
version=${2:-0.3.0}
case $setup in /*) ;; *) setup=$PWD/$setup ;; esac
test -s "$setup"
work=$(mktemp -d "${TMPDIR:-/tmp}/norf-wine.XXXXXXXX")
export WINEPREFIX="$work/profile" WINEDEBUG=-all
mkdir "$WINEPREFIX"
cleanup() {
    wineserver -k >/dev/null 2>&1 || true
    wineserver -w
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
wineserver -p60 >"$work/server.log" 2>&1
wine reg add 'HKCU\Environment' /v PATH /t REG_EXPAND_SZ /d 'C:\Tools;C:\Another folder' /f >"$work/startup.log" 2>&1 || {
    tail -30 "$work/startup.log" >&2
    exit 1
}
read_path() {
    wine reg query 'HKCU\Environment' /v PATH >"$work/value"
    tr -d '\r' <"$work/value" | sed -n 's/^.*REG_EXPAND_SZ  *//p'
}
before=$(read_path)
test "$before" = 'C:\Tools;C:\Another folder'
for pass in 1 2; do
    wine "$setup" /S
    uninstaller=$(find "$WINEPREFIX/drive_c/users" -path '*/AppData/Local/Norf/Uninstall.exe' -print)
    test -f "$uninstaller"
    base=${uninstaller%/*}
    winpath=$(winepath -w "$base")
    test "$(read_path)" = "$before;$winpath\bin"
    for file in norf.exe libcurl-x64.dll sqlite3.dll norf-pkg.cmd; do
        test -s "$base/bin/$file"
    done
    wine "$base/bin/norf.exe" --version >"$work/version"
    test "$(tr -d '\r' <"$work/version")" = "Norf $version"
    printf 'print(6 * 7)\n' >"$base/пример с пробелами.norf"
    wine "$base/bin/norf.exe" "$winpath\пример с пробелами.norf" >"$work/result"
    test "$(tr -d '\r' <"$work/result")" = 42
done
# Run in place so the check can wait for NSIS uninstallation to complete.
wine "$uninstaller" /S "_?=$winpath"
test ! -e "$base/bin/norf.exe"
test -f "$base/пример с пробелами.norf"
test "$(read_path)" = "$before"
echo "Wine setup, PATH, upgrade, script, removal and user data checks passed"
