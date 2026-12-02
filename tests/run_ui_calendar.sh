#!/usr/bin/env bash
# The `calendar` part (docs/ui_widgets_1_0.md §3 #3, 2026-12-01): a month
# always shown, holding a date as a date field does -- read and written as
# gBASIC writes one (refusing what is not a date), `changed` when it moves (a
# program's move too), bound by a form as a date, the arrows moving a day and
# a week and PgUp/PgDn a month, today in UTC until told otherwise. Qt's
# QCalendarWidget (its keys reach its month view, its focus proxy); the
# terminal draws the month the date field's popup draws.
#
# Tiers:
#   [C] same      tests/ui_calendar/calendar.bas against calendar.out on every
#                 backend
#   [T] screen    the terminal's month, captioned in a form, against screen.txt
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
dir=tests/ui_calendar

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/calendar.bas >"$work/c.out" 2>"$work/c.err"
if diff -u $dir/calendar.out "$work/c.out" >"$work/c.diff"; then
    pass "calendar.out on $(ui_backend_now): bound, written, refused, moved by keys, read back"
else
    fail "calendar.out on $(ui_backend_now): $(head -16 "$work/c.diff") $(head -3 "$work/c.err")"
fi

printf 'TIER [T] screen: the terminal draws the month\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    GBASIC_UI=tui GBASIC_TUI_SCREEN=60x14 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/calendar.bas >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: April 2027 under its caption, Monday first"
    else
        fail "screen.txt: $(diff $dir/screen.txt "$work/screen.txt" | head -12)"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/calendar.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/calendar.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/calendar.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
