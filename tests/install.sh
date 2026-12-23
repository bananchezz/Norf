#!/bin/sh
# Run from the project root. All installer invocations use a temporary HOME.
set -eu
binary=${1:?pass the path to norf}
case $binary in /*) ;; *) binary=$PWD/$binary ;; esac
tmp=$(mktemp -d "${TMPDIR:-/tmp}/norf-install.XXXXXXXX")
case $tmp in /*) ;; *) tmp=$PWD/$tmp ;; esac
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
unset CDPATH BASH_ENV ENV ZDOTDIR
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
export HOME="$tmp/User's дом [test] \$value"
export SHELL=/bin/bash
pkg="$tmp/Norf release"
mkdir "$pkg" "$HOME"
cp install.sh "$pkg/install.sh"
cp norf-pkg "$pkg/"
cd "$tmp"

install_norf() {
    sh "$pkg/install.sh" "$@" >"$tmp/output"
}

expect_error() {
    if install_norf "$@" 2>"$tmp/error"; then
        printf 'Unexpected success: install.sh %s\n' "$*" >&2
        exit 1
    fi
    test -s "$tmp/error"
}

install_norf --help
grep -q 'Usage' "$tmp/output"
expect_error --unknown
expect_error --prefix
expect_error --prefix --no-path
expect_error --prefix bad:path
expect_error
test ! -e "$HOME/.local"
cp "$binary" "$pkg/norf"
chmod 644 "$pkg/norf"

# Respect Bash's login-file precedence and preserve a final unterminated line.
printf 'export KEPT=yes' >"$HOME/.bashrc"
touch "$HOME/.bash_login" "$HOME/.profile"
install_norf
target=$HOME/.local/bin/norf
test -x "$HOME/.local/bin/norf-pkg"
cmp "$pkg/norf-pkg" "$HOME/.local/bin/norf-pkg"
test -x "$target"
cmp "$binary" "$target"
test ! -e "$HOME/.bash_profile"
test ! -s "$HOME/.profile"
grep -q 'Norf PATH' "$HOME/.bash_login"
cp "$HOME/.bashrc" saved-rc
cp "$HOME/.bash_login" saved-login
install_norf
cmp saved-rc "$HOME/.bashrc"
cmp saved-login "$HOME/.bash_login"
bash --noprofile --norc -ec '
    previous=$PATH
    . "$HOME/.bashrc"
    . "$HOME/.bash_login"
    test "$PATH" = "$HOME/.local/bin:$previous"
    test "$KEPT" = yes
    test "$(command -v norf)" = "$HOME/.local/bin/norf"
    test "$(norf -e "print(2+3)")" = 5
'

# Upgrades replace the file atomically and leave a working version on failure.
printf 'old binary\n' >"$target"
install_norf
cmp "$binary" "$target"
printf '#!/bin/sh\nexit 1\n' >"$pkg/norf"
expect_error
cmp "$binary" "$target"
cp "$binary" "$pkg/norf"

# Setting ZDOTDIR takes precedence over HOME for interactive zsh.
SHELL=/bin/zsh
ZDOTDIR="$tmp/zsh directory"
export ZDOTDIR
install_norf
test ! -e "$HOME/.zshrc"
cp "$ZDOTDIR/.zshrc" saved-zsh
install_norf
cmp saved-zsh "$ZDOTDIR/.zshrc"
if command -v zsh >/dev/null 2>&1; then
    zsh -fec '
        previous=$PATH
        . "$ZDOTDIR/.zshrc"
        . "$ZDOTDIR/.zshrc"
        test "$PATH" = "$HOME/.local/bin:$previous"
        test "$(command -v norf)" = "$HOME/.local/bin/norf"
    '
fi

unset ZDOTDIR
PATH="$HOME/.local/bin:$PATH" sh "$pkg/install.sh" >"$tmp/output"
test ! -e "$HOME/.zshrc"
install_norf --no-path --prefix "$tmp/custom dir"
cmp "$binary" "$tmp/custom dir/bin/norf"
test ! -e "$HOME/.zshrc"
install_norf
test -f "$HOME/.zshrc"

SHELL=/bin/sh
install_norf --prefix 'relative prefix'
test -f "$HOME/.profile"
sh -ec '
    . "$HOME/.profile"
    test "$(command -v norf)" = "$PWD/relative prefix/bin/norf"
'

# Never follow a symlink to overwrite an unrelated file.
mkdir -p link/bin
printf 'keep\n' >unrelated
ln -s "$tmp/unrelated" link/bin/norf
expect_error --prefix link
test "$(cat unrelated)" = keep
test -L link/bin/norf
printf '%s\n' 'Installer, upgrades, isolated Bash, zsh and profile checks passed'
