#!/bin/sh
# Run from the source root, with the path to the interpreter as argument.
set -eu
norf=${1:-./norf}
case "$norf" in /*) ;; *) norf="$PWD/$norf";; esac
tmp=$(mktemp -d "${TMPDIR:-/tmp}/norf-test.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
count=0
fail=0
for path in tests/cases/*.norf examples/*.norf; do
    case "$path" in
        examples/*) base="tests/${path%.norf}" ;;
        *) base=${path%.norf} ;;
    esac
    status=0
    "$norf" "$path" </dev/null >"$tmp/out" 2>"$tmp/err" || status=$?
    ok=false
    if [ -f "$base.err" ]; then
        if [ "$status" -eq 1 ] && grep -Fq -- "$(cat "$base.err")" "$tmp/err" &&
            ! grep -Eq 'Sanitizer|runtime error: .*overflow:|SUMMARY:' "$tmp/err"; then
            ok=true
        fi
    elif [ -f "$base.out" ] && [ "$status" -eq 0 ] && [ ! -s "$tmp/err" ] &&
        diff -u "$base.out" "$tmp/out"; then
        ok=true
    fi
    count=$((count + 1))
    if [ "$ok" != true ]; then
        printf 'FAIL %s (status %d)\n' "$path" "$status" >&2
        cat "$tmp/err" >&2
        fail=$((fail + 1))
    fi
done
printf 'Programs and examples: %d passed, %d failed\n' "$((count - fail))" "$fail"
test "$fail" -eq 0

"$norf" --version | grep -Eq '^Norf [0-9]+\.[0-9]+\.[0-9]+$'
"$norf" --help | grep -q 'Usage'
printf 'print(1/0)\n' | "$norf" --check - >"$tmp/check"
test ! -s "$tmp/check"
test "$(printf 'print(40 + 2)' | "$norf" -)" = 42
test "$(printf 'print(42)' | "$norf")" = 42
test "$(printf 'test\n' | "$norf" -e 'print(input(), input())')" = 'test nil'
test "$("$norf" -e 'import "os"; print(os.args)' 'a b' z)" = '["-e", "a b", "z"]'
printf '\357\273\277print(42)\r\n' >"$tmp/bom.norf"
test "$("$norf" "$tmp/bom.norf")" = 42
printf 'print(1)\000print(2)' >"$tmp/nul.norf"
printf '\300\200' >"$tmp/invalid.norf"

expect_failure() {
    expected=$1
    msg=$2
    shift 2
    status=0
    "$norf" "$@" >"$tmp/out" 2>"$tmp/err" || status=$?
    test "$status" -eq "$expected"
    grep -Fq -- "$msg" "$tmp/err"
}
expect_failure 1 UTF-8 "$tmp/nul.norf"
expect_failure 1 UTF-8 "$tmp/invalid.norf"
expect_failure 1 'at f (<eval>:1)' -e 'func f() { print(1 / 0) }; f()'
grep -Fq 'hint: Check that the divisor' "$tmp/err"
printf '%s\n' 'print(f"ёж {1 + }")' >"$tmp/diagnostic.norf"
expect_failure 1 'diagnostic.norf:1:17: syntax error: expected expression' --check "$tmp/diagnostic.norf"
grep -Fq 'print(f"ёж {1 + }")' "$tmp/err"
grep -Fxq '                  ^' "$tmp/err"
grep -Fq 'hint: Provide a value' "$tmp/err"
expect_failure 2 Usage --check
expect_failure 2 Usage --unknown
expect_failure 2 missing.norf "$tmp/missing.norf"
printf 'func add(a,b) {\nreturn a+b\n}\n1/0\nadd(2, 3)\n:quit\n' |
    "$norf" --repl >"$tmp/console" 2>"$tmp/err"
grep -q '>>> 5' "$tmp/console"
grep -q 'division by zero' "$tmp/err"
root=$PWD
(
    cd "$tmp"
    "$norf" "$root/examples/convert.norf" >converted
    diff -u "$root/tests/examples/convert.out" converted
    "$norf" -e '
        import "io"
        p := "тест с пробелами.txt"
        assert(!io.exists(p))
        io.write(p, "первый\n")
        assert(io.exists(p))
        io.append(p, "второй\u0000!")
        assert(io.read(p) == "первый\nвторой\u0000!")
        io.write(p, "")
        assert(io.read(p) == "")
    '
)
printf 'CLI, diagnostics, REPL and file I/O passed\n'
sh tests/check-docs.sh "$norf"
"$norf" main.norf >"$tmp/main"
diff -u tests/examples/hello.out "$tmp/main"
sh tests/install.sh "$norf"
