#!/usr/bin/env bash
# A list with one or many chosen (docs/ui_widgets_1_0.md §3 #7, 2026-12-01),
# and a table as a checklist (scifi-writer's findings, 2026-11-28): a table
# declared `multi: true` keeps a set of chosen rows -- Qt's MultiSelection, a
# press or Space toggling a row, the terminal's marks (✓) in a gutter --
# `ui.selected` answering a list and `ui.select` taking one. A boolean is a
# check box in its cell (QTableWidgetItem's check state; `[x]`), ticked by a
# press or Space where the table takes editing. A cell reads back as its
# column's kind (the fold's rule), `ui.cell(win, table, row, column, value)`
# puts one, a held table says `changed` when a cell moves (a person's edit or
# a program's put, never an open or a refresh), and `ui.subject` takes a
# table's name.
#
# Tiers:
#   [C] same      tests/ui_chosen/chosen.bas against chosen.out on every
#                 backend (it found a `to show` table folded over a `to edit`
#                 one on the same subject, putting the capture back over the
#                 edits, and the terminal's ui.select on a table choosing many
#                 moving the cursor without choosing)
#   [C] refusals  tests/ui_chosen/refuse/*.bas, each its sentence
#   [T] screen    the terminal's marks and check boxes, against screen.txt
#   [T] mouse     tests/ui_chosen/mouse.py in a real pty: presses toggle rows
#                 and tick boxes, Space too, Ctrl-Q still closes; skips
#                 without python3
#   [T] cells     tests/ui_chosen/cells.py in a real pty: a held `to edit`
#                 table's text cells typed into (2026-12-02; they took no
#                 typing on the terminal before): a key starts the cell over,
#                 F2 starts with it, Enter puts it in, Escape leaves it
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
dir=tests/ui_chosen

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/chosen.bas >"$work/s.out" 2>"$work/s.err"
if diff -u $dir/chosen.out "$work/s.out" >"$work/s.diff"; then
    pass "chosen.out on $(ui_backend_now): many chosen, keys, a click, turned, cells by kind, put, ticked, subject, refreshed"
else
    fail "chosen.out on $(ui_backend_now): $(head -16 "$work/s.diff") $(head -3 "$work/s.err")"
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
    GBASIC_UI=tui GBASIC_TUI_SCREEN=56x8 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/screen.bas >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: two rows marked ✓ in the gutter, a checklist's boxes [x] and [ ]"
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
            pass "mouse: $(printf '%s\n' "$out" | grep -c '^PASS') checks: presses toggled rows and ticked a box, Space both, Ctrl-Q closed"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [T] cells: typing into a cell in a real terminal\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    if ! command -v python3 >/dev/null; then
        printf '  SKIP (no python3 -- NOT measured)\n'
    else
        out=$(timeout 60 python3 -B $dir/cells.py "$PWD/gbasic" "$PWD/$dir/cells.bas" 2>&1)
        if grep -q FAIL <<<"$out" || ! grep -q "PASS Ctrl-Q" <<<"$out"; then
            fail "cells: $(printf '%s\n' "$out" | grep -v '^PASS' | head -6)"
        else
            pass "cells: typed over and put in, F2 and Backspace, a number column, Escape"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/chosen.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/chosen.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/chosen.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
