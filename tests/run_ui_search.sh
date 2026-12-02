#!/usr/bin/env bash
# A search field (docs/ui_widgets_1_0.md §3 #12, 2026-12-02): a `field`
# declaring `clearable: true` has a clear button at its end while it holds
# text, and Escape empties it too -- an empty one leaves Escape to the window
# (a modal one is rejected by it). `changed` when emptied; `clearable` read
# and set. Qt's QLineEdit clear button and an event filter for Escape; the
# terminal's × in the field's last cell.
#
# Tiers:
#   [C] same      tests/ui_search/search.bas against search.out on every backend
#   [C] refusals  tests/ui_search/refuse/*.bas, each its sentence
#   [T] screen    the terminal's × on a field holding text, none on an empty one
#   [T] mouse     tests/ui_search/mouse.py in a real pty: a press on × empties
#                 it, one on its text does not; skips without python3
#   [Q] picture   Qt's clear button drawn (tests/ui_search/button.py, PIL),
#                 captured in the running loop since Qt fades it in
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
dir=tests/ui_search

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/search.bas >"$work/s.out" 2>"$work/s.err"
if diff -u $dir/search.out "$work/s.out" >"$work/s.diff"; then
    pass "search.out on $(ui_backend_now): Escape empties, an empty one is left, set, bound"
else
    fail "search.out on $(ui_backend_now): $(head -16 "$work/s.diff") $(head -3 "$work/s.err")"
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
    GBASIC_UI=tui GBASIC_TUI_SCREEN=30x4 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/screen.bas >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: × at the end of a field holding text, none on an empty one"
    else
        fail "screen.txt: $(diff $dir/screen.txt "$work/screen.txt" | head -12)"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [T] mouse: presses in a real terminal\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    if ! command -v python3 >/dev/null; then
        printf '  SKIP (no python3 -- NOT measured)\n'
    else
        out=$(timeout 60 python3 -B $dir/mouse.py "$PWD/gbasic" "$PWD/$dir/mouse.bas" 2>&1)
        if grep -q FAIL <<<"$out" || ! grep -q "PASS Ctrl-Q" <<<"$out"; then
            fail "mouse: $(printf '%s\n' "$out" | grep -v '^PASS' | head -6)"
        else
            pass "mouse: $(printf '%s\n' "$out" | grep -c '^PASS') checks: a press on × emptied it, one on the text did not, Ctrl-Q closed"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [Q] picture: Qt draws its clear button\n'
if ui_tier_qt && ui_tier_needs figures; then
    if ! python3 -c 'import PIL' 2>/dev/null; then
        printf '  SKIP (python3 PIL not installed -- NOT measured)\n'
    else
        QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/picture.bas "$work" >/dev/null 2>&1
        if out=$(python3 -B $dir/button.py "$work/with.png" "$work/without.png" 2>&1); then
            pass "picture: ${out#PASS }"
        else
            fail "picture: $out"
        fi
    fi
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/search.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/search.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/search.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
