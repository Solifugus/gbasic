#!/usr/bin/env bash
# A UTF-8 byte-order mark (docs/compatibility_1_0.md §5.2 question 3, ruled
# 2026-12-02): skipped at the start of text read as text -- json_decode,
# decode, try_decode, webclient's json (run_webclient), read_lines, `for each
# line` -- and said once a site, 2132; `read(f)` keeps the bytes; a mark
# anywhere else is content. Tiers: golden (tests/bom/bom.out, stdout and the
# warnings, each read by hand), compiled (the same under GBASIC_COMPILE=all),
# valgrind. Headless, never skips (bar valgrind).
. "$(dirname "$0")/portable.sh"
set -u
cd "$(dirname "$0")/.."
make >/dev/null 2>&1 || { echo "FAIL run_bom: build failed"; exit 1; }
status=0
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
printf '\xef\xbb\xbf{"a": 1}' >"$work/bom.json"
printf '\xef\xbb\xbfid,name\r\n1,x\r\n' >"$work/bom.txt"
printf '\xef\xbb\xbf' >"$work/onlybom.txt"
printf 'first\n\xef\xbb\xbfsecond\n' >"$work/mid.txt"

echo "--- TIER golden ---"
./gbasic tests/bom/bom.bas "$work" >"$work/out" 2>"$work/err"
sed "s|$work|DIR|g" "$work/err" >>"$work/out"
if diff -u tests/bom/bom.out "$work/out" >"$work/diff"; then
    echo "ok   bom.out: every reader skips it, once a site; read keeps it; a later mark is content"
else
    echo "FAIL bom.out:"; cat "$work/diff"; status=1
fi

echo "--- TIER compiled ---"
GBASIC_COMPILE=all ./gbasic tests/bom/bom.bas "$work" >"$work/cout" 2>"$work/cerr"
sed "s|$work|DIR|g" "$work/cerr" >>"$work/cout"
if cmp -s tests/bom/bom.out "$work/cout"; then
    echo "ok   compiled: the same"
else
    echo "FAIL compiled differs: $(diff tests/bom/bom.out "$work/cout" | head -5)"; status=1
fi

echo "--- TIER valgrind ---"
if command -v valgrind >/dev/null 2>&1; then
    if valgrind --error-exitcode=99 --leak-check=full --errors-for-leak-kinds=definite \
        ./gbasic tests/bom/bom.bas "$work" >/dev/null 2>"$work/vg"; then
        echo "ok   valgrind (no definite leak or invalid access)"
    else
        echo "FAIL valgrind: $(grep -m3 'Invalid\|definitely' "$work/vg")"; status=1
    fi
else
    echo "SKIP valgrind: not installed"
fi
[ "$status" = 0 ] && echo "PASS tests/run_bom.sh" || echo "FAIL tests/run_bom.sh"
exit "$status"
