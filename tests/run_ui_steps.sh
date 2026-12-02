#!/usr/bin/env bash
# A number stepped or slid (docs/ui_widgets_1_0.md §3 #4, #5, 2026-12-01): a
# `field` declaring `step:` is a spin box, one declaring `slider: true` a
# slider, each holding a number between `min` and `max` (a slider 0 to 100,
# a spin box any number, until told), to as many decimals as the step, `min`
# or `max` was written with; a slider's number is always on its places (min,
# min + step, ...). Read and written as a number (held within its bounds),
# `changed` when it moves -- a program's move too, and a bound or step that
# moves it -- bound by a form as a number. Up/Down a step, PgUp/PgDn ten; a
# slider's Left/Right and Home/End too. Qt's QDoubleSpinBox and a QSlider
# keeping its places' numbers; the terminal's field with ▲▼, and
# `├───●───┤ 42`.
#
# Tiers:
#   [C] same      tests/ui_steps/steps.bas against steps.out on every backend
#                 (it found Qt not saying `changed` when a new step moved a
#                 slider's number but not its place)
#   [C] refusals  tests/ui_steps/refuse/*.bas, each its sentence (expected.txt)
#   [T] screen    the terminal's spin boxes and sliders, against screen.txt
#   [T] mouse     tests/ui_steps/mouse.py in a real pty: ▲/▼ step, a press on
#                 the track puts the knob there (it found a focused slider
#                 swallowing every key, Ctrl-Q too); skips without python3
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
dir=tests/ui_steps

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/steps.bas >"$work/s.out" 2>"$work/s.err"
if diff -u $dir/steps.out "$work/s.out" >"$work/s.diff"; then
    pass "steps.out on $(ui_backend_now): bounds, decimals, places, written, keys, typed, bound"
else
    fail "steps.out on $(ui_backend_now): $(head -16 "$work/s.diff") $(head -3 "$work/s.err")"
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
    GBASIC_UI=tui GBASIC_TUI_SCREEN=60x8 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/steps.bas >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: two spin boxes with ▲▼, two sliders with their knobs and numbers"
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
        if printf '%s\n' "$out" | grep -q FAIL || ! printf '%s\n' "$out" | grep -q "PASS Ctrl-Q"; then
            fail "mouse: $(printf '%s\n' "$out" | grep -v '^PASS' | head -6)"
        else
            pass "mouse: $(printf '%s\n' "$out" | grep -c '^PASS') checks: ▲/▼ stepped, the track pressed at three places, Ctrl-Q closed"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/steps.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/steps.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/steps.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
