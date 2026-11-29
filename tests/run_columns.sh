#!/bin/bash
# The packed column (docs/columnar_analytics_design.md §8), increment 1
# (2026-11-28): `column(values)`, a value kind holding numbers, text or
# booleans packed, immutable and shared, whose every element reads back as
# exactly the value it was made from; elementwise + - * / done as the operator
# does them; sum and the aggregates over it.
#
# TIERS:
#   basics   tests/columns/basics.bas against basics.out, worked by hand, in
#            both lanes: printing, indexing, looping, absences, text, the
#            comparisons, serialize (a column comes back an array), refusals
#   oracle   tests/columns/oracle.bas: random arrays of exact integers,
#            decimals, doubles, unknowns and integers near 2^62, every + - * /
#            as column with column, with one value and one value with column,
#            and sum, each answer held to the operator's own element by element
#            as serialize's bytes (which tell 3 from 3.0 from 3e0); a census of
#            the kinds generated, with a floor on each, since the first draft's
#            generator was stuck on unknown and agreed 2400 times
#   speed    a million numbers multiplied and summed ten times: the columns at
#            least 4x the loop (measured ~16x)
#   frames   increment 2: a frame, a record of equal columns or arrays, answers
#            `t[.cond]` as an array of records does (tests/columns/frames.bas:
#            random frames, fifteen-odd conditions covering every shape the
#            mask works -- comparisons, a field alone, and/or/not, NaN, an
#            exact integer past 2^53 against a double, number against text --
#            and the row-by-row fallback, each held to the rows' own answer as
#            serialize's bytes; the first draft compared exact with double as
#            doubles, and this tier found it), and a filter pass over a million
#            rows at least 2x the same filter over an array of records
#   typed    increment 4 (2026-11-29): money and datetimes. tests/columns/
#            typed.bas: random money in dollars, yen and dinars (minor units 2,
#            0 and 3; sub-cent amounts, amounts near money's edge, absences)
#            and datetimes of every precision and times of day, read back, every
#            operator a column takes three ways (a date less a date answers an
#            array of durations, as no column holds one), sum/min/max, and a
#            frame's conditions with every kept cell, each held to the arrays'
#            answer as serialize's bytes, with floors on the census. Five
#            perturbations (the exponent, a time of day, the tags a filter keeps,
#            an absence's tag, a second's bits) each found; three of them passed
#            the first draft, which made only dollars, no times, and compared
#            only the kept row numbers
#   valgrind basics, an oracle round and a typed round
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/valgrind_tier.sh"
set -u
cd "$(dirname "$0")/.."
status=0
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

echo "TIER basics"
for lane in 0 all; do
    if GBASIC_COMPILE=$lane timeout -k 5 60 ./gbasic tests/columns/basics.bas >"$work/b.out" 2>&1 </dev/null &&
       cmp -s "$work/b.out" tests/columns/basics.out; then
        pass "basics.bas by hand (GBASIC_COMPILE=$lane)"
    else
        diff tests/columns/basics.out "$work/b.out" | head -10
        fail "basics.bas (GBASIC_COMPILE=$lane)"
    fi
done

echo "TIER oracle"
for seed in 7 11 2026; do
    out=$(timeout -k 5 600 ./gbasic tests/columns/oracle.bas "$seed" 200 2>&1 </dev/null)
    last=$(printf '%s\n' "$out" | tail -1)
    census=$(printf '%s\n' "$out" | grep '^kinds ' | tail -1)
    floors=$(printf '%s\n' "$census" | python3 -c 'import sys,json
try:
    k = json.loads(sys.stdin.read()[len("kinds "):])
    print("ok" if all(k[x] >= 100 for x in ("unknown", "exact", "decimal", "double")) else "low " + str(k))
except Exception as e:
    print("unread " + str(e))' 2>/dev/null || echo "no python3")
    case "$last" in
        "checks "*", 0 differences")
            if [ "$floors" = ok ] || [ "$floors" = "no python3" ]; then
                pass "seed $seed: $last; $census"
            else
                fail "seed $seed: the generator made too few of a kind: $floors"
            fi ;;
        *) printf '%s\n' "$out" | grep '^DIFF' | head -8; fail "seed $seed: ${last:-no verdict}" ;;
    esac
done

echo "TIER typed"
for seed in 7 11 2026; do
    out=$(timeout -k 5 600 ./gbasic tests/columns/typed.bas "$seed" 120 2>&1 </dev/null)
    last=$(printf '%s\n' "$out" | tail -1)
    census=$(printf '%s\n' "$out" | grep '^census ' | tail -1)
    floors=$(printf '%s\n' "$census" | python3 -c 'import sys,json
try:
    k = json.loads(sys.stdin.read()[len("census "):])
    print("ok" if all(k[x] >= 90 for x in ("money", "datetime", "absent", "answered", "refused")) and k["durations"] >= 50 and k["packed"] == 480 else "low " + str(k))
except Exception as e:
    print("unread " + str(e))' 2>/dev/null || echo "no python3")
    case "$last" in
        "checks "*", 0 differences")
            if [ "$floors" = ok ] || [ "$floors" = "no python3" ]; then
                pass "seed $seed: $last; $census"
            else
                fail "seed $seed: the generator made too few of a kind: $floors"
            fi ;;
        *) printf '%s\n' "$out" | grep '^DIFF' | head -8; fail "seed $seed: ${last:-no verdict}" ;;
    esac
done

echo "TIER speed"
# Each process timed three times and the BEST taken: under the gate's
# parallel load one slow run is noise, and a ratio of single runs measured the
# load (3.5x in a full gate, against ~16x alone; 2026-11-29). Echoes seconds;
# the fixture's answer goes to $work/best.out (a $(...) cannot set a variable).
best3() { # cmd...
    local best="" t0 t1 d
    for _ in 1 2 3; do
        t0=$(date +%s.%N)
        timeout -k 5 300 "$@" >"$work/best.out" 2>&1 </dev/null
        t1=$(date +%s.%N)
        d=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.4f", b - a }')
        best=$(awk -v x="$best" -v d="$d" 'BEGIN { print (x == "" || d < x) ? d : x }')
    done
    echo "$best"
}
# The ratio is per repetition: ten for the loop, 200 for the columns. With ten
# each the columns' work was ~0.1 s on a ~1.1 s baseline (building the input),
# so a tenth of a second of load in either run swung the ratio from ~18x to
# ~1x (1.2x and 3.6x in the two lanes of a full gate, 2026-11-29); at 200 it
# is ~2 s, and the baseline's noise is a small share of both.
tl=$(best3 ./gbasic tests/columns/speed.bas loop 1000000 10); lr=$(cat "$work/best.out")
tb=$(best3 ./gbasic tests/columns/speed.bas none 1000000)
tc=$(best3 ./gbasic tests/columns/speed.bas column 1000000 200)
tc10=$(./gbasic tests/columns/speed.bas column 1000000 10 2>&1)
if [ -n "$lr" ] && [ "$lr" = "$tc10" ]; then
    ratio=$(awk -v l="$tl" -v b="$tb" -v c="$tc" 'BEGIN {
        loop = (l - b) / 10; col = (c - b) / 200
        if (col < 0.0005) col = 0.0005
        printf "%.1f", loop / col }')
    if awk -v r="$ratio" 'BEGIN { exit !(r >= 4) }'; then
        pass "a million numbers multiplied and summed: a pass of the columns ${ratio}x a pass of the loop (floor 4x), both $lr"
    else
        fail "the columns only ${ratio}x the loop (floor 4x): loop ${tl}s for 10, columns ${tc}s for 200, baseline ${tb}s"
    fi
else
    fail "the loop answered '$lr' and the columns '$tc10'"
fi

echo "TIER frames"
for seed in 5 13; do
    out=$(timeout -k 5 600 ./gbasic tests/columns/frames.bas "$seed" 200 2>&1 </dev/null)
    last=$(printf '%s\n' "$out" | tail -1)
    kept=$(printf '%s\n' "$out" | sed -n 's/^rows kept //p')
    case "$last" in
        "checks "*", 0 differences")
            if [ "${kept:-0}" -ge 5000 ]; then
                pass "seed $seed: $last, $kept rows kept"
            else
                fail "seed $seed: only ${kept:-0} rows kept (floor 5000): the conditions kept too little to test"
            fi ;;
        *) printf '%s\n' "$out" | grep '^DIFF' | head -6; fail "seed $seed: ${last:-no verdict}" ;;
    esac
done
# Seconds a filter pass: the difference between 1 pass and 1 + EXTRA, over
# EXTRA, each the best of three (best3, above). The program's setup (a million elements built) is the same both ways
# and cancels, but its NOISE does not, so EXTRA must make the passes outweigh
# it: a frame's pass is milliseconds, and with 5 extra under the gate's load
# the setup's jitter was the measurement (1.7x one run, 53x another, alone).
per_pass() { # mode extra
    local a b one more
    a=$(best3 ./gbasic tests/columns/frame_speed.bas "$1" 1000000 1); one=$(cat "$work/best.out")
    b=$(best3 ./gbasic tests/columns/frame_speed.bas "$1" 1000000 $((1 + $2))); more=$(cat "$work/best.out")
    [ "$one" = 100000 ] && [ "$more" = 100000 ] || { echo "-1"; return; }
    awk -v a="$a" -v b="$b" -v n="$2" 'BEGIN { d = (b - a) / n; if (d < 0.0005) d = 0.0005; printf "%.4f", d }'
}
fp=$(per_pass frame 100)
rp=$(per_pass rows 20)
if [ "$fp" = "-1" ] || [ "$rp" = "-1" ]; then
    fail "the speed fixture did not keep 100000 rows both ways"
else
    ratio=$(awk -v f="$fp" -v r="$rp" 'BEGIN { printf "%.1f", r / f }')
    if awk -v x="$ratio" 'BEGIN { exit !(x >= 2) }'; then
        pass "a filter pass over a million rows: a frame ${fp}s, records ${rp}s, ${ratio}x (floor 2x)"
    else
        fail "a frame's filter only ${ratio}x the records' (${fp}s against ${rp}s; floor 2x)"
    fi
fi

echo "TIER valgrind"
if vg_available; then
    if vg_run ./gbasic tests/columns/basics.bas >"$work/vg.out" 2>"$work/vg.err" </dev/null &&
       cmp -s "$work/vg.out" tests/columns/basics.out; then
        pass "basics: no definite leak or invalid access"
    else
        grep -E 'Invalid|definitely' "$work/vg.err" | head -5
        fail "basics under valgrind"
    fi
    if vg_run ./gbasic tests/columns/frames.bas 5 10 >"$work/vgf.out" 2>"$work/vgf.err" </dev/null &&
       tail -1 "$work/vgf.out" | grep -q ', 0 differences$'; then
        pass "a frames round: no definite leak or invalid access ($(tail -1 "$work/vgf.out"))"
    else
        grep -E 'Invalid|definitely' "$work/vgf.err" | head -5
        fail "the frames differential under valgrind"
    fi
    if vg_run ./gbasic tests/columns/oracle.bas 7 20 >"$work/vgo.out" 2>"$work/vgo.err" </dev/null &&
       tail -1 "$work/vgo.out" | grep -q ', 0 differences$'; then
        pass "an oracle round: no definite leak or invalid access ($(tail -1 "$work/vgo.out"))"
    else
        grep -E 'Invalid|definitely' "$work/vgo.err" | head -5
        fail "the oracle under valgrind"
    fi
    if vg_run ./gbasic tests/columns/typed.bas 7 12 >"$work/vgt.out" 2>"$work/vgt.err" </dev/null &&
       tail -1 "$work/vgt.out" | grep -q ', 0 differences$'; then
        pass "a typed round: no definite leak or invalid access ($(tail -1 "$work/vgt.out"))"
    else
        grep -E 'Invalid|definitely' "$work/vgt.err" | head -5
        fail "the typed differential under valgrind"
    fi
else
    printf '  SKIP valgrind (not installed -- memory was NOT measured)\n'
fi

if [ "$status" = 0 ]; then
    printf 'PASS tests/run_columns.sh\n'
else
    printf 'FAIL tests/run_columns.sh\n'
fi
exit "$status"
