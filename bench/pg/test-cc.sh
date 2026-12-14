#!/bin/sh
# Native wrapper C dispatch (bench/pg/cc): C goes to vcc ($VPP), a failure is logged whole and
# no fallback compiler runs when VCC_PG_FALLBACK=0.  A fake vpp fails with 9 + 10000 bytes of
# stderr, a fake clang says it must not be called.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
td=$(mktemp -d "${TMPDIR:-/tmp}/pg-cc-test.XXXXXX")
trap 'rm -rf "$td"' EXIT
cat > "$td/vpp" <<'F'
#!/bin/sh
printf 'vpp-only:' >&2
head -c 10000 /dev/zero | tr '\0' x >&2
exit 7
F
printf '#!/bin/sh\necho unexpected-clang >&2\nexit 0\n' > "$td/clang"
chmod +x "$td/vpp" "$td/clang"
export VPP="$td/vpp" VCC_PG_CLANG="$td/clang" VCC_PG_LOG="$td/fail.jsonl" VCC_PG_FALLBACK=0
fail() { echo "pg-cc-test: $*" >&2; exit 1; }
check() {
	rc=0
	printf 'int x;' | "$here/cc" "$@" 2> "$td/err" > /dev/null || rc=$?
	[ "$rc" = 7 ] || fail "status $rc for $*"
	! grep -q unexpected-clang "$td/err" || fail "clang ran for $*"
	[ "$(wc -c < "$td/err")" -eq 10009 ] || fail "stderr is $(wc -c < "$td/err") bytes for $*"
}
check -c probe.c -o x.o
check -c -x c - -o x.o
check -S probe.c -o x.s
[ "$(wc -l < "$td/fail.jsonl")" -eq 3 ] || fail "log has $(wc -l < "$td/fail.jsonl") rows"
[ "$(grep -c '"fallback": false' "$td/fail.jsonl")" -eq 3 ] || fail "a row says fallback"
[ "$(grep -c 'x\{10000\}' "$td/fail.jsonl")" -eq 3 ] || fail "a row lacks the whole error"
echo "pg-cc-test: ok"
