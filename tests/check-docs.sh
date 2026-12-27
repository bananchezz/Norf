#!/bin/sh
# Run all Norf snippets in the GitHub guide in a clean, temporary directory.
set -eu

norf=${1:-./norf}
case "$norf" in
    /*) ;;
    *) norf="$PWD/$norf" ;;
esac
tmp=$(mktemp -d "${TMPDIR:-/tmp}/norf-docs.XXXXXXXXXX")
trap 'rm -rf -- "$tmp"' 0
trap 'exit 1' HUP INT TERM

awk -v dir="$tmp" '
    /^```go[[:space:]]*$/ {
        if (snippet) exit 1
        name = FILENAME
        gsub("/", "-", name)
        snippet = dir "/" name "-" FNR ".norf"
        count++
        next
    }
    snippet && /^```[[:space:]]*$/ {
        close(snippet)
        snippet = ""
        next
    }
    snippet { print > snippet }
    END { if (snippet || !count) exit 1 }
' README.md README.en.md INSTALL.md INSTALL.en.md docs/*.md

(
    cd "$tmp"
    count=0
    for path in ./*.norf; do
        "$norf" "$path" </dev/null >/dev/null
        count=$((count + 1))
    done
    printf 'Documentation examples passed: %d\n' "$count"
)
