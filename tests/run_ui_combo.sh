#!/usr/bin/env bash
# An editable choice (docs/ui_widgets_1_0.md §3 #8, 2026-12-01): a `choice`
# declaring `editable: true` is typed into as well as picked from its list.
# Its text is what is typed or picked -- an item of the list makes that item
# the one chosen (`index`), anything else none (-1) -- written and set as any
# text, bound by a form as text, and `changed` when the text moves, typing
# too. Qt's QComboBox made editable (NoInsert: Enter adds nothing to the
# list, which is data; `changed` follows currentTextChanged); the terminal's
# choice typed into as a field is, its ▾ at the end, Down/Up along the list
# and F4 opening it, as Qt's keys.
#
# Tiers:
#   [C] same      tests/ui_combo/combo.bas against combo.out on every backend
#                 (it found Qt silent when a write emptied the text, its index
#                 change having been made quietly)
#   [C] refusals  tests/ui_combo/refuse/*.bas, each its sentence
#   [T] screen    the terminal's typed and picked text, against screen.txt
#   [T] keys      tests/ui_combo/keys.py in a real pty: typing, F4 and Enter,
#                 Down, typing onto a pick, Ctrl-Q; skips without python3
#   [C] valgrind  the fixture
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"
set -uo pipefail
cd "$(dirname "$0")/.."
source tests/build_has.sh
source tests/ui_backend.sh
ui_each_backend "$0" "$@"
source tests/valgrind_tier.sh
make >/dev/null

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
dir=tests/ui_combo

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/combo.bas >"$work/s.out" 2>"$work/s.err"
if diff -u $dir/combo.out "$work/s.out" >"$work/s.diff"; then
    pass "combo.out on $(ui_backend_now): opened, written, set, typed, keys, refilled, bound"
else
    fail "combo.out on $(ui_backend_now): $(head -16 "$work/s.diff") $(head -3 "$work/s.err")"
fi

printf 'TIER [C] refusals: each its sentence\n'
: >"$work/refused.txt"
for f in $dir/refuse/*.bas; do
    QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 30 ./gbasic "$f" 2>&1 >/dev/null |
        grep -E '^(runtime|syntax) error' | sed 's|^[a-z]* error at .*/||' >>"$work/refused.txt"
done
if diff -u $dir/refuse/expected.txt "$work/refused.txt" >"$work/r.diff"; then
    pass "$(wc -l <$dir/refuse/expected.txt | tr -d ' ') refusals on $(ui_backend_now), each naming its cause"
else
    fail "refusals on $(ui_backend_now): $(head -12 "$work/r.diff")"
fi

printf 'TIER [T] screen: the terminal draws them\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    GBASIC_UI=tui GBASIC_TUI_SCREEN=40x5 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/screen.bas >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: a picked item and typed text, each with its ▾, the caret after the text"
    else
        fail "screen.txt: $(diff $dir/screen.txt "$work/screen.txt" | head -12)"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [T] keys: typing and the list in a real terminal\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    if ! command -v python3 >/dev/null; then
        printf '  SKIP (no python3 -- NOT measured)\n'
    else
        out=$(timeout 60 python3 -B $dir/keys.py "$PWD/gbasic" "$PWD/$dir/keys.bas" 2>&1)
        if grep -q FAIL <<<"$out" || ! grep -q "PASS Ctrl-Q" <<<"$out"; then
            fail "keys: $(printf '%s\n' "$out" | grep -v '^PASS' | head -6)"
        else
            pass "keys: $(printf '%s\n' "$out" | grep -c '^PASS') checks: typed, F4 and Enter picked, Down moved, typed onto the pick, Ctrl-Q closed"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/combo.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/combo.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/combo.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
