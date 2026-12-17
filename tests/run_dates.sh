#!/usr/bin/env bash
# THE DIFFERENCE OF TWO CIVIL DATETIMES, RUN IN SEVERAL TIMEZONES.
#
# WHY A SUITE OF ITS OWN: the assertion cannot live inside one process. The zone
# is chosen before gBASIC starts, and a golden captured in one zone agrees with
# itself -- which is exactly how this shipped. The local gate runs in whatever
# zone the developer's box is set to; CI runs UTC; nobody compared them.
#
# WHAT IT PINS: a gBASIC `datetime` is CIVIL and carries no zone, which is why
# `to_epoch(dt, zone)` exists and takes one. So `b - a` is calendar arithmetic and
# the machine's zone has no business in it. It was in it -- the subtraction used
# `mktime` with `tm_isdst = -1` -- so an interval spanning a spring-forward
# transition came out AN HOUR SHORT:
#
#   dates.between({date}"2026-02-01", {date}"2026-04-02", "days")
#     America/New_York 59.958333        UTC 60
#
# AND IT WAS A WRONG ANSWER IN A FINANCE LIBRARY. `stdlib/credit.bas`'s
# delinquency ladder tests `days >= 60`, so in a US timezone a loan SIXTY DAYS
# PAST DUE was bucketed `dpd_30` -- one step too healthy, silently, and
# differently in different offices. `examples/credit_cookbook/02_delinquency.out`
# had the New York answer committed as expected, which is what a golden does to a
# defect it was captured under.
#
# THE ZONES ARE CHOSEN, NOT COLLECTED. Each one asks a different question:
#   UTC                no transitions at all -- the control
#   America/New_York   spring-forward in the middle of the measured interval
#   Europe/London      a DIFFERENT transition date, so a fix tuned to US rules fails
#   Asia/Kolkata       +05:30, a NON-WHOLE-HOUR offset, which rounds differently
#   Pacific/Kiritimati +14:00, the largest offset there is
#   Australia/Lord_Howe  +10:30/+11:00, a THIRTY-MINUTE DST step rather than an hour
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

. "$(dirname "$0")/premise.sh"

make >/dev/null
status=0

ZONES="UTC America/New_York Europe/London Asia/Kolkata Pacific/Kiritimati Australia/Lord_Howe"

echo "--- TIER 1: the same answers in every zone ---"
# TIER 3 below asks the same question the hard way and is kept: it compares
# real offsets, which is a stronger claim than "TZ arrived". This gate is here
# so TIER 1 cannot print six green lines FIRST on a machine where every zone is
# the same zone -- which is what it did on win11 until 2026-12-16, an MSYS2
# shell having deleted each slash-bearing TZ on its way to the binary.
first=""
# gb_tz (tests/portable.sh) sets the zone by whichever route this platform has:
# directly where the shell will carry it, and through a .cmd on Windows, where
# an MSYS2 shell deletes it instead.
tz_route="$(gb_tz_route)"
if [ "$tz_route" = none ]; then
    printf 'SKIP TIER 1 and TIER 2: no route on this machine delivers a named zone to the binary, so every zone below would be ONE zone and agreement would mean nothing\n'
    ZONES=""
fi
for z in $ZONES; do
    out="$({ GBASIC_PATH=stdlib GB_TZ_TIMEOUT=60 gb_tz "$z" tests/dates/civil_difference_test.bas 2>&1 </dev/null | tr -d '\r' || true; })"
    bad="$(printf '%s\n' "$out" | sed -n 's/^mismatches: //p')"
    checks="$(printf '%s\n' "$out" | sed -n 's/^checks: //p')"
    if [ "${bad:-1}" != "0" ] || [ -z "$checks" ]; then
        printf 'FAIL %s\n' "$z"
        printf '%s\n' "$out" | grep -E '^MISMATCH|error' | head -4 | sed 's/^/  /'
        status=1
        continue
    fi
    # A COVERAGE FLOOR per zone: a run that stopped asserting also reports zero
    # mismatches, and a tzdata without the zone would silently fall back to UTC.
    if [ "$checks" -lt 11 ]; then
        printf 'FAIL %s (only %s checks ran)\n' "$z" "$checks"; status=1; continue
    fi
    printf 'ok   %-20s %s checks\n' "$z" "$checks"
    # AND THE ANSWERS MUST BE IDENTICAL ACROSS ZONES, not merely each-zone-correct:
    # that is the property, and per-zone passes alone would be satisfied by a
    # fixture whose expectations were somehow zone-aware.
    body="$(printf '%s\n' "$out" | grep '^ok  ' | sed 's/ *$//')"
    if [ -z "$first" ]; then
        first="$body"
    elif [ "$body" != "$first" ]; then
        printf 'FAIL %s produced different output from the first zone\n' "$z"
        diff <(printf '%s\n' "$first") <(printf '%s\n' "$body") | head -6 | sed 's/^/  /'
        status=1
    fi
done

echo "--- TIER 2: the credit recipe, which is where it bit ---"
# THE END-TO-END CASE, through the real library and its real golden. Tier 1 asserts
# the primitive; this asserts that the thing the primitive broke is fixed, and it
# is the check that would have caught the original defect with no knowledge of
# timezones at all.
cred_first=""
for z in ${ZONES:+UTC America/New_York Asia/Kolkata}; do
    out="$({ TZ="$z" GBASIC_PATH=stdlib timeout -k 5 120 ./gbasic examples/credit_cookbook/02_delinquency.bas 2>&1 </dev/null || true; })"
    if [ -z "$cred_first" ]; then
        cred_first="$out"
        if ! diff -q <(printf '%s\n' "$out") examples/credit_cookbook/02_delinquency.out >/dev/null 2>&1; then
            printf 'FAIL the recipe does not match its golden in %s\n' "$z"
            diff examples/credit_cookbook/02_delinquency.out <(printf '%s\n' "$out") | head -8 | sed 's/^/  /'
            status=1
        else
            printf 'ok   %-20s matches the committed golden\n' "$z"
        fi
    elif [ "$out" != "$cred_first" ]; then
        printf 'FAIL the recipe answers differently in %s\n' "$z"
        diff <(printf '%s\n' "$cred_first") <(printf '%s\n' "$out") | head -8 | sed 's/^/  /'
        status=1
    else
        printf 'ok   %-20s same answer\n' "$z"
    fi
done

echo "--- TIER 3: tzdata is really installed, or this suite measures nothing ---"
# WITHOUT THIS THE WHOLE SUITE IS VACUOUS. An unknown TZ silently falls back to
# UTC, so on a machine with no tzdata every zone above would agree -- perfectly,
# and about nothing. Asserted by requiring a zone to CHANGE something the
# interpreter reports: `zone_offset` of a fixed instant.
# A REAL FILE, not /dev/stdin -- the trap run_bound.sh records in as many words:
# written that way the probe reported nothing at all and this tier printed no
# lines and exited 0, which reads exactly like a pass in scroll-back. Measured
# while writing it.
probe_src="$(mktemp)"
trap 'rm -f "$probe_src"' EXIT
cat >"$probe_src" <<'BAS'
d {datetime}= "2026-07-01 12:00:00"
print string(zone_offset(d))
BAS
probe() { GBASIC_PATH=stdlib gb_tz "$1" "$probe_src" 2>&1 | tr -d '\r'; }
u="$(probe UTC)"
k="$(probe Asia/Kolkata)"
n="$(probe America/New_York)"
if [ "$u" != "$k" ] && [ "$u" != "$n" ] && [ "$k" != "$n" ]; then
    printf 'ok   tzdata present: UTC=%s Kolkata=%s New_York=%s all differ\n' "$u" "$k" "$n"
elif [ "$tz_route" = none ]; then
    # NOT A DEFECT, and not this suite's to report as one: no route here
    # delivers a named zone to the binary, so all three answers are the
    # machine's own.
    printf 'SKIP tzdata check: no route here delivers a named zone to the binary (all three read the machine own zone: %s), so nothing about named zones was measured\n' "$u"
else
    printf 'FAIL the zones do not differ (UTC=%s Kolkata=%s New_York=%s)\n' "$u" "$k" "$n"
    printf '     TZ reaches the binary, so the zone database is what is missing,\n'
    printf '     and TIER 1 would agree about nothing\n'
    status=1
fi

echo "--- TIER 4: days_between against python3's datetime ---"
# It walked a day at a time until 2026-11-25 (DOGFOOD); now it is the days of
# b - a. The oracle is Python's date arithmetic, not gBASIC's own: random
# pairs over 1900-2119 both ways, spans of 0, 1, -1, 28, 29, a year either
# side and up to 82 years, and the leap days and century turns by hand.
if command -v python3 >/dev/null 2>&1; then
    pairs="$(mktemp)"
    trap 'rm -f "$probe_src" "$pairs"' EXIT
    python3 - "$pairs" <<'PY'
import random, sys, datetime
random.seed(20261125)
base = datetime.date(1900, 1, 1)
out = []
for _ in range(3000):
    a = base + datetime.timedelta(days=random.randint(0, 80000))
    b = a + datetime.timedelta(days=random.choice([0, 1, -1, 28, 29, -365, 366, random.randint(-30000, 30000)]))
    out.append((a, b))
for a, b in [("2024-02-28", "2024-03-01"), ("2023-02-28", "2023-03-01"), ("1999-12-31", "2000-01-01"),
             ("2000-03-01", "2000-02-28"), ("1900-02-28", "1900-03-01"), ("2026-11-25", "2026-11-25")]:
    out.append((datetime.date.fromisoformat(a), datetime.date.fromisoformat(b)))
# newline="\n": Python's text mode writes CRLF on Windows, so the third
# field reached gBASIC as "5\r" and number() refused it (win11, 2026-12-16).
with open(sys.argv[1], "w", encoding="ascii", newline="\n") as f:
    for a, b in out:
        f.write(f"{a} {b} {(b - a).days}\n")
PY
    out="$({ DAYS_PAIRS="$pairs" GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic tests/dates/days_between_test.bas 2>&1 </dev/null || true; })"
    bad="$(printf '%s\n' "$out" | sed -n 's/^mismatches: //p')"
    checks="$(printf '%s\n' "$out" | sed -n 's/^checks: //p')"
    if [ "${bad:-1}" = 0 ] && [ "${checks:-0}" -ge 3006 ]; then
        printf 'ok   %s pairs, each the days python3 counts\n' "$checks"
    else
        printf 'FAIL days_between: %s checks, %s wrong\n' "${checks:-none}" "${bad:-?}"
        printf '%s\n' "$out" | head -4 | sed 's/^/  /'
        status=1
    fi
else
    printf 'SKIP days_between oracle (no python3)\n'
fi

echo "--- TIER 5: days_between costs the same over 30 years as over 10 days ---"
# A ratio of two runs of one program, so it holds on a slower machine. The
# day-at-a-time loop made the 11,000-day run about a thousand times the
# 10-day one; the bound is 3.
span_time() {
    local t0 t1
    t0=$(date +%s%N)
    DAYS_SPAN="$1" GBASIC_PATH=stdlib timeout -k 5 120 ./gbasic tests/dates/days_between_cost.bas >/dev/null 2>&1 </dev/null
    t1=$(date +%s%N)
    echo $(( (t1 - t0) / 1000 ))
}
short="$(span_time 10)"; long="$(span_time 11000)"
if [ "$long" -le $(( short * 3 )) ]; then
    printf 'ok   2000 calls: %s us over 10 days, %s us over 11000\n' "$short" "$long"
else
    printf 'FAIL 2000 calls: %s us over 10 days, %s us over 11000 (more than 3x)\n' "$short" "$long"
    status=1
fi

exit $status
