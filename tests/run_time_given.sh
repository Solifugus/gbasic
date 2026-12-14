#!/usr/bin/env bash
# A time is a number of seconds or a duration, wherever a program gives one
# (docs/compatibility_1_0.md §5.2 question 9, ruled 2026-12-03): sleep,
# timer.after/every, process.run's and process.wait's timeout, receive's,
# `wait until ... for`, webclient's and http.start's timeout, http.wait,
# webserver.listen's and smtp.send's. Some took a number only, each with its
# own words; receive and process.wait read a month as 30 days. One helper now
# (time_given, src/eval.c): a month is refused, text is refused, each in one
# wording. `receive(x)` alone still reads a number as a TAG, so a lone timeout
# is a duration there.
#
# Tiers:
#   answers   every site with 1, `1 seconds`, `1 months` and "soon", each in
#             its own run (tests/time_given/case.bas), against answers.out,
#             read by hand; a number and a duration must answer alike.
#   timed     the sites that wait, timed from outside (the interpreter's clock
#             has second resolution): the number and the duration each take at
#             least 0.9 s (the time was honoured, not ignored), and under 4 s
#             where premise_time_claims allows a speed claim.
#   valgrind  a refusal and a duration honoured.
# tests/time_given/hang.py holds requests unanswered for webclient and http.
# Headless; needs python3 for hang.py (the two web sites skip without it).
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"
. "$(dirname "$0")/valgrind_tier.sh"
set -u
cd "$(dirname "$0")/.."
make >/dev/null 2>&1 || { echo "FAIL run_time_given: build failed"; exit 1; }
status=0
work=$(mktemp -d)
hang_pid=""
cleanup() {
    if [ -n "$hang_pid" ]; then kill "$hang_pid" 2>/dev/null; wait "$hang_pid" 2>/dev/null; fi
    rm -rf "$work"
}
trap cleanup EXIT
export GBASIC_PATH="$(pwd)/stdlib"
CASES="sleep timer process.run process.wait receive wait webclient http.start http.wait webserver.listen smtp"
WAITS="sleep timer process.run process.wait receive wait webclient http.start http.wait"

if command -v python3 >/dev/null 2>&1; then
    python3 tests/time_given/hang.py "$work/port" &
    hang_pid=$!
    for _ in $(seq 100); do [ -e "$work/port" ] && break; sleep 0.05; done
fi
export HANG_PORT="$(cat "$work/port" 2>/dev/null || echo 1)"
[ -e "$work/port" ] || echo "NOTE no python3: webclient and http are asked of a closed port"

# one case: "<case> <given>: <its line>", its milliseconds in $work/ms
run_case() {
    local s e out
    s=$(date +%s%N)
    out=$(timeout 30 ./gbasic tests/time_given/case.bas "$1" "$2" 2>&1 | tr '\n' ' ' | sed 's/ $//')
    e=$(date +%s%N)
    echo $(( (e - s) / 1000000 )) >"$work/ms"
    # LIBCURL'S OWN WORDING IS NORMALISED, not pinned: what this tier is about
    # is that gBASIC read the timeout, and a connect failure's sentence belongs
    # to whichever libcurl and backend are underneath. The millisecond count and
    # "Couldn't"/"Could not" were already normalised for that reason; the
    # address form joined them on 2026-12-14, when Windows' Schannel build said
    # `127.0.0.1:1` where this one says `127.0.0.1 port 1` and two lines of the
    # golden moved for a difference that is not gBASIC's.
    printf '%s %s: %s\n' "$1" "$2" "$out" | sed -e 's/after [0-9]* milliseconds/after N milliseconds/' -e 's/after [0-9]* ms:/after N ms:/' \
        -e "s/Couldn't connect to server/Could not connect to server/" \
        -e 's/Failed to connect to \([0-9.]*\):\([0-9]*\) after/Failed to connect to \1 port \2 after/'
}

echo "--- TIER answers + timed ---"
: >"$work/answers"
for c in $CASES; do
    for g in 1 "1 seconds" month text; do
        run_case "$c" "$g" >>"$work/answers"
        ms=$(cat "$work/ms")
        case " $WAITS " in *" $c "*) ;; *) continue ;; esac
        case "$g" in 1|"1 seconds") ;; *) continue ;; esac
        if [ "$c" != webclient ] && [ "$c" != http.start ] && [ "$c" != http.wait ] || [ -n "$hang_pid" ]; then
            if [ "$ms" -lt 900 ]; then
                echo "FAIL timed: $c given $g returned in $ms ms, before the second it was given"; status=1
            elif premise_time_claims && [ "$ms" -ge 4000 ]; then
                echo "FAIL timed: $c given $g took $ms ms for a second"; status=1
            else
                echo "ok   timed: $c given $g took $ms ms"
            fi
        fi
    done
done
if diff -u tests/time_given/answers.out "$work/answers" >"$work/diff"; then
    echo "ok   answers.out: each site takes a number and a duration alike, and refuses a month and text in one wording"
else
    echo "FAIL answers.out:"; cat "$work/diff"; status=1
fi
# a number and a duration must answer alike, site by site
while read -r c; do
    a=$(grep "^$c 1: " "$work/answers" | sed "s/^$c 1: //")
    b=$(grep "^$c 1 seconds: " "$work/answers" | sed "s/^$c 1 seconds: //")
    [ "$a" = "$b" ] || { echo "FAIL $c: 1 answered [$a], 1 seconds [$b]"; status=1; }
done < <(printf '%s\n' $CASES)

echo "--- TIER valgrind ---"
if vg_available; then
    if vg_run ./gbasic tests/time_given/case.bas process.wait month >/dev/null 2>"$work/vg1" &&
       vg_run ./gbasic tests/time_given/case.bas receive "1 seconds" >/dev/null 2>"$work/vg2"; then
        echo "ok   valgrind: a month refused, a duration honoured (no definite leak or invalid access)"
    else
        echo "FAIL valgrind: $(grep -hm3 'Invalid\|definitely' "$work/vg1" "$work/vg2")"; status=1
    fi
else
    echo "SKIP valgrind: not installed"
fi
[ "$status" = 0 ] && echo "PASS tests/run_time_given.sh" || echo "FAIL tests/run_time_given.sh"
exit "$status"
