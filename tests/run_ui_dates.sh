#!/usr/bin/env bash
# Date, time and datetime entry (docs/ui_widgets_1_0.md §3 #2, 2026-12-01): a
# `field` whose `type:` is {date}, {time} or {datetime} is the toolkit's own
# entry -- Qt's QDateEdit/QTimeEdit/QDateTimeEdit with its calendar, the
# terminal's field taking only that kind, a date's month opened by F4 --
# reading and writing gBASIC's text for the kind, so a form binds it as a
# typed field. A value bound as `nothing` is shown empty (never the word) and
# read back as `nothing`; every instant is UTC, so no machine's zone moves it.
#
# Tiers:
#   [C] same      tests/ui_dates/dates.bas against dates.out on every
#                 backend: bound, captions, written, refused (a day February
#                 lacks, a foreign order, a time of day in a date, an hour
#                 past 23), normalized, emptied, the subject read back
#   [C] zones     the same answers under UTC, New York, Kolkata and UTC+14
#                 (in Kolkata a date read back a day early through local
#                 midnight, before the edits held UTC)
#   [T] calendar  the terminal's month by keys against calendar.out, and
#                 drawn, against calendar.txt
#   [T] press     tests/ui_dates/press.py in a pty: a press on the field's ▾
#                 opens the month (it found the press's own release, landing
#                 outside the month, closing it at once)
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
dir=tests/ui_dates
run() { QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic "$@"; }

printf 'TIER [C] same: one program, every backend, one answer\n'
if [ -z "$(ui_backends)" ]; then
    printf '  SKIP (this build has no GUI backend -- NOT measured)\n'
else
    run $dir/dates.bas >"$work/d.out" 2>"$work/d.err"
    if diff -u $dir/dates.out "$work/d.out" >"$work/d.diff"; then
        pass "dates.out on $(ui_backend_now): bound, refused, normalized, emptied, read back"
    else
        fail "dates.out on $(ui_backend_now): $(head -20 "$work/d.diff") $(head -3 "$work/d.err")"
    fi

    printf 'TIER [C] zones: no machine'"'"'s zone moves a date\n'
    bad=""
    for tz in UTC America/New_York Asia/Kolkata Pacific/Kiritimati; do
        TZ=$tz run $dir/dates.bas >"$work/z.out" 2>/dev/null
        cmp -s $dir/dates.out "$work/z.out" || bad="$bad $tz"
    done
    if [ -z "$bad" ]; then
        pass "the same answers in UTC, New York, Kolkata and UTC+14"
    else
        fail "the answers moved in:$bad"
    fi
fi

printf 'TIER [T] calendar: the terminal'"'"'s month, by keys\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    GBASIC_UI=tui GBASIC_TUI_SCREEN=60x16 GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/calendar.bas x \
        >"$work/c.out" 2>&1
    if diff -u $dir/calendar.out "$work/c.out" >"$work/c.diff"; then
        pass "calendar.out: a day, a week, a month by keys; Enter picks; Escape leaves it; a datetime keeps its time"
    else
        fail "calendar.out: $(head -12 "$work/c.diff")"
    fi
    GBASIC_UI=tui GBASIC_TUI_SCREEN=40x14 GBASIC_TUI_DUMP="$work/cal.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/calendar.bas open >/dev/null 2>&1
    if cmp -s "$work/cal.txt" $dir/calendar.txt; then
        pass "calendar.txt: the month drawn, Monday first"
    else
        fail "calendar.txt: $(diff $dir/calendar.txt "$work/cal.txt" | head -12)"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [T] press: a press on the ▾ opens the month\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    if ! command -v python3 >/dev/null; then
        printf '  SKIP (no python3 -- NOT measured)\n'
    else
        out=$(timeout 60 python3 -B $dir/press.py "$PWD/gbasic" "$PWD/$dir/press.bas" 2>&1)
        if grep -q FAIL <<<"$out" || ! grep -q "PASS Ctrl-Q" <<<"$out"; then
            fail "press: $(printf '%s\n' "$out" | grep -v '^PASS' | head -6)"
        else
            pass "press: ▾ opened the month, Right and Enter picked (it found the press's own release closing the month)"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if [ -n "$(ui_backends)" ] && ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/dates.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/dates.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/dates.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (no backend, valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
