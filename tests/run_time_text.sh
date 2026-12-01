#!/usr/bin/env bash
# Time written outside gBASIC, read in (Matthew, 2026-12-01; DOGFOOD
# 2026-11-30): a fraction of a second in a {time} or {datetime}'s text is
# accepted, dropped towards zero and said once a site (2123, as a database
# timestamp's already is), since gBASIC's time stops at whole seconds on
# purpose; and {duration} reads ISO 8601 (`P1DT2H`, `-P1Y`, `PT1.5S`) beside
# its own words, which it cannot be mistaken for.
#
# Tiers:
#   by_hand   tests/time_text/by_hand.bas against by_hand.out, worked by
#             hand: forms, refusals each with its own cause (a fraction of a
#             MINUTE refused, not read as seconds; a bad date keeping "28
#             days"), and the warnings, one a site
#   oracle    3000 ISO durations judged by isodate (zeep's reader), a third
#             broken in a named way that must be refused, and 3000 RFC 3339
#             datetimes with 1 to 9 fraction digits and a zone judged by
#             Python's datetime (tests/time_text/oracle.py)
#   valgrind  the by-hand fixture
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }
dir=tests/time_text

# ---------------------------------------------------------------- by_hand
printf 'TIER by_hand\n'
./gbasic $dir/by_hand.bas >"$scratch/h.out" 2>"$scratch/h.err" || fail "by_hand (exit $?: $(head -3 "$scratch/h.err"))"
diff -u $dir/by_hand.out "$scratch/h.out" >"$scratch/h.diff" || fail "by_hand ($(head -20 "$scratch/h.diff"))"
for want in '`{datetime}`: 2026-12-01T10:00:00.5Z has a fraction of a second' \
            '`{time}`: 10:00:00.5 has a fraction of a second' \
            '`{datetime}`: 2026-12-01T10:00:00.75Z has a fraction of a second' \
            '`{duration}`: PT1.5S has a fraction of a second'; do
    grep -qF "$want" "$scratch/h.err" || fail "by_hand (no warning: $want; got $(cat "$scratch/h.err"))"
done
[ "$(grep -c '\[2123\]' "$scratch/h.err")" = 4 ] || fail "by_hand (want 4 warnings, one a site: $(cat "$scratch/h.err"))"
printf 'PASS by_hand (%s lines, 4 warnings, one a site)\n' "$(wc -l <$dir/by_hand.out | tr -d ' ')"

# ---------------------------------------------------------------- oracle
printf 'TIER oracle\n'
if ! python3 -c 'import isodate' 2>/dev/null; then
    printf 'SKIP oracle (python3 isodate not installed: sudo apt install python3-isodate -- nothing was judged)\n'
else
    python3 $dir/oracle.py make "$scratch" 3000 20261201
    ./gbasic $dir/read_each.bas duration "$scratch/durations.txt" >"$scratch/durations.got" 2>/dev/null \
        || fail "oracle (the duration reader failed)"
    ./gbasic $dir/read_each.bas datetime "$scratch/datetimes.txt" >"$scratch/datetimes.got" 2>/dev/null \
        || fail "oracle (the datetime reader failed)"
    python3 $dir/oracle.py judge "$scratch" >"$scratch/judge.out" || fail "oracle ($(head -6 "$scratch/judge.out"))"
    read -r _ valid _ refused _ fractions _ negative _ <"$scratch/judge.out"
    [ "$valid" -ge 1500 ] && [ "$refused" -ge 500 ] && [ "$fractions" -ge 100 ] && [ "$negative" -ge 200 ] \
        || fail "oracle (floors: $(cat "$scratch/judge.out"))"
    printf 'PASS oracle (%s)\n' "$(cat "$scratch/judge.out")"
fi

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
. tests/valgrind_tier.sh
if ! vg_available; then
    printf 'SKIP valgrind (not installed)\n'
else
    vg_run ./gbasic $dir/by_hand.bas >"$scratch/vg.out" 2>"$scratch/vg.err" \
        || fail "valgrind ($(grep -E 'definitely|Invalid' "$scratch/vg.err" | head -5))"
    diff -q $dir/by_hand.out "$scratch/vg.out" >/dev/null || fail "valgrind (output differs under valgrind)"
    printf 'PASS valgrind (no definite leak, no invalid access)\n'
fi

printf 'run_time_text: all tiers passed\n'
