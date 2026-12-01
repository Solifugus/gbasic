#!/usr/bin/env bash
# A table's current cell (Studio, for Matthew's data view, 2026-12-01: "deep
# down in the rows, I cannot easily tell what column my cursor is on"):
# ui.current(win, table) answers { row, column } from 0, or unknown;
# ui.select(win, table, row, column) moves it; a move along a row is a
# `chosen`, as a row's is, and one move says it once, the cell already right.
# An asking table (`to ask`) the same, a million rows deep -- on Qt it had no
# `chosen` event at all before this.
#
# Tiers:
#   [C] same      tests/ui_current/current.bas and asking.bas against their
#                 .out on every backend: selected, moved along a row, by keys,
#                 refused (a column past the end, a part that is no table)
#   [C] valgrind  current.bas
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
dir=tests/ui_current

printf 'TIER [C] same: one program, every backend, one answer\n'
if [ -z "$(ui_backends)" ]; then
    printf '  SKIP (this build has no GUI backend -- NOT measured)\n'
else
    for f in current asking; do
        QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/$f.bas >"$work/$f.out" 2>"$work/$f.err"
        if diff -u $dir/$f.out "$work/$f.out" >"$work/$f.diff"; then
            pass "$f.out on $(ui_backend_now): $(grep -c 'chosen:' $dir/$f.out) chosen, each once, the cell right"
        else
            fail "$f.out on $(ui_backend_now): $(head -16 "$work/$f.diff") $(head -3 "$work/$f.err")"
        fi
    done
fi

printf 'TIER [C] valgrind\n'
if [ -n "$(ui_backends)" ] && ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/current.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/current.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/current.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (no backend, valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
