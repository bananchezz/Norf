#!/bin/sh
# Install the adjacent Norf executable for this user, without sudo.
set -eu

usage() {
    cat <<'HELP'
Usage: sh install.sh [--prefix DIR] [--no-path]
       sh install.sh --help

Install or update Norf at DIR/bin/norf. DIR defaults to $HOME/.local.
If needed, add DIR/bin to the shell startup files for this user.
  --prefix DIR    choose the installation prefix
  --no-path       leave shell startup files unchanged
  --help, -h      show this help
HELP
}

die() {
    printf 'install.sh: %s\n' "$*" >&2
    exit 1
}

prefix=
update_path=yes
while [ "$#" -gt 0 ]; do
    case $1 in
        --prefix)
            [ "$#" -ge 2 ] || die 'Missing DIR after --prefix. See --help.'
            shift
            case $1 in ''|-*) die 'Expected a directory after --prefix.' ;; esac
            prefix=$1 ;;
        --no-path) update_path=no ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option: $1. See --help." ;;
    esac
    shift
done

if [ -z "$prefix" ] || [ "$update_path" = yes ]; then
    case ${HOME-} in /*) ;; *) die 'Set HOME, or use --prefix DIR --no-path.' ;; esac
fi
prefix=${prefix:-$HOME/.local}
case $prefix in /*) ;; *) prefix=$PWD/$prefix ;; esac
case $prefix in
    *:*|*'
'*) die 'Choose a prefix without colons or line breaks.' ;;
esac
bindir=${prefix%/}/bin
target=$bindir/norf
case $0 in
    /*) source_dir=${0%/*} ;;
    */*) source_dir=$PWD/${0%/*} ;;
    *) source_dir=$PWD ;;
esac
binary=$source_dir/norf
[ -f "$binary" ] || die "Missing $binary. Build with make first or unpack a binary release."
mkdir -p "$bindir" || die 'Choose a writable directory with --prefix DIR.'
if [ -L "$target" ] || { [ -e "$target" ] && [ ! -f "$target" ]; }; then
    die "Refusing to replace a symlink or special file at $target. Choose another --prefix."
fi

# Check the staged binary before atomically replacing an earlier version.
tmp=$(mktemp "$bindir/.norf.XXXXXXXX")
trap 'rm -f "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
cp "$binary" "$tmp"
chmod 755 "$tmp"
version=$("$tmp" --version) || die 'Cannot run Norf here. Check your OS, CPU and directory permissions.'
case $version in 'Norf '[0-9]*) ;; *) die 'Unexpected Norf version output.' ;; esac
if [ ! -x "$target" ] || ! cmp -s "$tmp" "$target"; then
    mv -f "$tmp" "$target"
fi
# Reuse the temporary path after moving the interpreter, never the live file.
if [ -f "$source_dir/norf-pkg" ]; then
    pkg="$bindir/norf-pkg"
    if [ -L "$pkg" ] || { [ -e "$pkg" ] && [ ! -f "$pkg" ]; }; then
        die "Refusing to overwrite $pkg"
    fi
    rm -f "$tmp"
    tmp=$(mktemp "$bindir/.norf-pkg.XXXXXXXX")
    cp "$source_dir/norf-pkg" "$tmp"
    chmod 755 "$tmp"
    mv -f "$tmp" "$pkg"
fi
printf '%s installed at %s\n' "$version" "$target"

case :${PATH-}: in
    *:"$bindir":*|*:"$bindir/":*)
        if [ "$(command -v norf || :)" = "$target" ]; then
            printf '%s\n' 'Ready. Try: norf --version'
            exit 0
        fi
        printf '%s\n' 'Another norf may come first in PATH. Put this directory first to use this version.'
        update_path=no ;;
esac

# Single-quote user paths so that shell metacharacters remain literal on startup.
escaped=$(printf '%s\n' "$bindir" | sed "s/'/'\\\\''/g")
export_line="export PATH='$escaped'\"\${PATH:+:\$PATH}\""

add_path() {
    file=$1
    if [ -f "$file" ] && grep -Fqx "    *) $export_line ;;" "$file"; then
        printf 'Already configured in %s\n' "$file"
        return
    fi
    if { [ -e "$file" ] || [ -L "$file" ]; } && [ ! -f "$file" ]; then
        printf 'Skipped non-regular file %s\n' "$file" >&2
        configured=no
        return
    fi
    if cat >>"$file" <<BLOCK

# >>> Norf PATH >>>
case ":\${PATH-}:" in
    *:'$escaped':*|*:'$escaped/':*) ;;
    *) $export_line ;;
esac
# <<< Norf PATH <<<
BLOCK
    then
        printf 'Added PATH entry to %s\n' "$file"
    else
        printf 'Could not change %s.\n' "$file" >&2
        configured=no
    fi
}

if [ "$update_path" = yes ]; then
    configured=yes
    case ${SHELL-} in
        */zsh|zsh)
            config=${ZDOTDIR:-$HOME}
            case $config in /*) ;; *) config=$PWD/$config ;; esac
            if mkdir -p "$config"; then
                add_path "$config/.zshrc"
            else
                configured=no
            fi ;;
        */bash|bash)
            add_path "$HOME/.bashrc"
            # Bash reads only the first available login profile.
            for profile in .bash_profile .bash_login .profile; do
                if [ -f "$HOME/$profile" ] || [ "$profile" = .profile ]; then
                    add_path "$HOME/$profile"
                    break
                fi
            done ;;
        *) add_path "$HOME/.profile" ;;
    esac
    if [ "$configured" = yes ]; then
        printf '%s\n' 'Open a new terminal, or run the following in this shell:'
    else
        printf '%s\n' 'Run the export line below and add it to your shell startup file manually:'
    fi
else
    printf '%s\n' 'Shell files unchanged. To use Norf in this shell, run:'
fi
printf '%s\n' "$export_line" 'norf --version'
