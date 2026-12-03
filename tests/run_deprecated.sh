#!/usr/bin/env bash
# Warning 2130, deprecated (docs/compatibility_1_0.md §6 question 3, ruled
# 2026-12-02): a name that works in every 1.x release and goes in 2.0, said
# once a site with what to write instead. Built before 1.0 and unused: the
# list (src/deprecated.c) is empty, so every tier but `none` deprecates real
# names through GBASIC_TEST_DEPRECATE ("old=new" a certain rename, "old~new"
# advice only).
#
# Tiers:
#   none      the list is empty, and docs/reference.md's Deprecated section
#             says so: `gbasic --doc deprecated` against the section's rows,
#             both ways; with nothing marked, calls.bas is silent.
#   run       tests/deprecated/calls.bas: a builtin, a library's function, an
#             advice-only builtin and a module's verb through a handle, each
#             warned once at its own call (a loop's three runs one warning),
#             each still answering; against the same run unmarked.
#   modes     `on warning ignore` silences it, `on warning stop` ends the run
#             at the call; a function the program declares under the name is
#             its own (shadow.bas: no 2130).
#   check     --check reports each call, nothing run, with a fix only for a
#             certain rename; the shadowing program reports none.
#   fix       every fix applied from the printed numbers alone (python3), and
#             the result is clean under --check and prints what the original
#             printed.
#   doc       --doc of a marked name says so and names the replacement.
#   valgrind  calls.bas marked, under memcheck.
# Headless, no network; fix skips without python3, valgrind without valgrind.
. "$(dirname "$0")/portable.sh"
set -u
cd "$(dirname "$0")/.."
make >/dev/null 2>&1 || { echo "FAIL run_deprecated: build failed"; exit 1; }

status=0
pass() { printf 'ok   %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; status=1; }
skip() { printf 'SKIP %s\n' "$1"; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
G="$(pwd)/gbasic"
D=tests/deprecated
MARK="len=byte_count,util.twice=util.double,left~slice,process.wait~process.poll"
export GBASIC_PATH="$(pwd)/stdlib"

echo "--- TIER none ---"
doc=$("$G" --doc deprecated)
grep -q "^### Deprecated" docs/reference.md || fail "docs/reference.md has no Deprecated section"
rows=$(awk '/^### Deprecated/ { on = 1; next } on && /^#/ { exit }
            on && /^\| `/ { split($0, c, "`"); print c[2] }' docs/reference.md)
listed=$(printf '%s\n' "$doc" | sed -n 's/^  \([^ ]*\) .*/\1/p')
if [ "$rows" = "$listed" ]; then
    pass "the reference's Deprecated rows are the binary's list ($( [ -z "$rows" ] && echo empty || echo "$rows" | tr '\n' ' '))"
else
    fail "reference rows [$rows] but the binary lists [$listed]"
fi
if [ -z "$rows" ] && printf '%s\n' "$doc" | grep -q "^nothing is deprecated"; then
    pass "--doc deprecated: nothing is deprecated"
elif [ -n "$rows" ]; then
    pass "--doc deprecated lists $(printf '%s\n' "$rows" | wc -l) names"
else
    fail "--doc deprecated with an empty list said: $doc"
fi
"$G" "$D/calls.bas" >"$work/plain.out" 2>"$work/plain.err"
if [ ! -s "$work/plain.err" ]; then
    pass "calls.bas unmarked: nothing on stderr"
else
    fail "calls.bas unmarked wrote: $(head -2 "$work/plain.err")"
fi

echo "--- TIER run ---"
GBASIC_TEST_DEPRECATE="$MARK" "$G" "$D/calls.bas" >"$work/run.out" 2>"$work/run.err"
rc=$?
if [ "$rc" = 0 ] && cmp -s "$work/plain.out" "$work/run.out"; then
    pass "marked: exit 0, output the unmarked run's"
else
    fail "marked: exit $rc, output differs: $(diff "$work/plain.out" "$work/run.out" | head -4)"
fi
if diff -u "$D/calls.err" "$work/run.err" >"$work/diff"; then
    pass "marked: calls.err (one warning a site, at the call, naming the replacement)"
else
    fail "marked: calls.err differs: $(head -12 "$work/diff")"
fi
n=$(grep -c "\[2130\]" "$work/run.err")
[ "$n" = 6 ] && pass "six sites, six warnings (len's loop of three said once; util.size's len at util.bas)" \
             || fail "wanted 6 warnings, got $n"

echo "--- TIER modes ---"
GBASIC_TEST_DEPRECATE="$MARK" "$G" "$D/modes.bas" >"$work/modes.out" 2>"$work/modes.err"
rc=$?
if [ "$rc" != 0 ] && [ "$(cat "$work/modes.out")" = "5" ] && ! grep -q "not reached" "$work/modes.out" &&
   grep -q "modes.bas:6:[0-9]*: \`len\` is deprecated" "$work/modes.err" && ! grep -q ":4:" "$work/modes.err"; then
    pass "ignore: line 4 silent; stop: the run ends at line 6 (exit $rc)"
else
    fail "modes: exit $rc, out [$(tr '\n' ' ' <"$work/modes.out")], err [$(head -3 "$work/modes.err")]"
fi
GBASIC_TEST_DEPRECATE="$MARK" "$G" "$D/shadow.bas" >"$work/shadow.out" 2>"$work/shadow.err"
if [ "$(cat "$work/shadow.out")" = "99" ] && ! grep -q 2130 "$work/shadow.err"; then
    pass "a program's own len is its own: 99, no 2130"
else
    fail "shadow: out [$(cat "$work/shadow.out")], err [$(head -2 "$work/shadow.err")]"
fi

echo "--- TIER check ---"
GBASIC_TEST_DEPRECATE="$MARK" "$G" --check "$D/calls.bas" >"$work/check.json"
rc=$?
n=$(grep -c '"subcode":2130' "$work/check.json")
fixes=$(grep '"subcode":2130' "$work/check.json" | grep -c '"fix"')
if [ "$rc" = 0 ] && [ "$n" = 5 ] && [ "$fixes" = 4 ]; then
    pass "--check: 4 calls reported (len twice, util.twice, left; h.wait() is a handle's, said only at run time), 3 with a fix, exit 0"
else
    fail "--check: exit $rc, $n reported, $fixes with a fix: $(head -3 "$work/check.json")"
fi
if grep -q '"subcode":2130' "$work/check.json" && ! grep '"subcode":2130' "$work/check.json" | grep -q 'left.*"fix"'; then
    pass "--check: no fix offered for advice (left~slice)"
else
    fail "--check: a fix offered for left, or nothing reported"
fi
GBASIC_TEST_DEPRECATE="$MARK" "$G" --check "$D/shadow.bas" >"$work/shadow.json"
if ! grep -q '"subcode":2130' "$work/shadow.json"; then
    pass "--check: a program's own len is not reported"
else
    fail "--check reported shadow.bas: $(grep 2130 "$work/shadow.json")"
fi

echo "--- TIER fix ---"
if command -v python3 >/dev/null 2>&1; then
    cp "$D/calls.bas" "$D/util.bas" "$work/"
    python3 - "$work/check.json" "$work/calls.bas" <<'PY'
import json, sys
diags = [json.loads(l) for l in open(sys.argv[1]) if l.strip()]
fixes = [d["fix"] for d in diags if d.get("subcode") == 2130 and "fix" in d
         and d["path"].endswith("/calls.bas")]
lines = open(sys.argv[2], "rb").read().split(b"\n")
# right to left within a line, so earlier columns stay good
for f in sorted(fixes, key=lambda f: (f["start"]["line"], f["start"]["column"]), reverse=True):
    s, e = f["start"], f["end"]
    assert s["line"] == e["line"]
    row = lines[s["line"] - 1]
    lines[s["line"] - 1] = row[:s["column"] - 1] + f["text"].encode() + row[e["column"] - 1:]
open(sys.argv[2], "wb").write(b"\n".join(lines))
PY
    GBASIC_TEST_DEPRECATE="$MARK" "$G" --check "$work/calls.bas" >"$work/fixed.json"
    left=$(grep '"subcode":2130' "$work/fixed.json" | grep 'calls.bas' | grep -vc '`left`')
    (cd "$work" && "$G" calls.bas >fixed.out 2>fixed.err)
    if [ "$left" = 0 ] && cmp -s "$work/plain.out" "$work/fixed.out" && [ ! -s "$work/fixed.err" ]; then
        pass "fixes applied: only the advice remains under --check, and it prints what the original printed"
    else
        fail "fixed: $left fixable left, $(diff "$work/plain.out" "$work/fixed.out" | head -3) $(head -2 "$work/fixed.err")"
    fi
else
    skip "fix: no python3"
fi

echo "--- TIER doc ---"
out=$(GBASIC_TEST_DEPRECATE="$MARK" "$G" --doc len)
if printf '%s\n' "$out" | grep -q "^deprecated: use byte_count instead"; then
    pass "--doc len names its replacement"
else
    fail "--doc len: $(printf '%s\n' "$out" | tail -2)"
fi
out=$(GBASIC_TEST_DEPRECATE="$MARK" "$G" --doc deprecated)
if printf '%s\n' "$out" | grep -q "^  len  *byte_count" && printf '%s\n' "$out" | grep -q "^  left  *slice"; then
    pass "--doc deprecated lists the marked names"
else
    fail "--doc deprecated marked: $out"
fi

echo "--- TIER valgrind ---"
if command -v valgrind >/dev/null 2>&1; then
    GBASIC_TEST_DEPRECATE="$MARK" valgrind --error-exitcode=99 --leak-check=full \
        --errors-for-leak-kinds=definite "$G" "$D/calls.bas" >/dev/null 2>"$work/vg"
    rc=$?
    [ "$rc" = 0 ] && pass "valgrind: calls.bas marked (no definite leak or invalid access)" \
                  || fail "valgrind: exit $rc: $(grep -m3 'Invalid\|definitely' "$work/vg")"
else
    skip "valgrind: not installed"
fi

[ "$status" = 0 ] && echo "PASS tests/run_deprecated.sh" || echo "FAIL tests/run_deprecated.sh"
exit "$status"
