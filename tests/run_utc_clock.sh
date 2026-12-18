#!/usr/bin/env bash
# Every instant gBASIC makes is UTC (2026-11-10, Matthew: "The default is
# UTC"): now(), from_epoch(), file_modified and a directory entry's `modified`,
# and to_epoch(dt)/number(dt)/set_modified read a datetime as UTC. The zone is
# chosen at the edges -- now(zone), to_zone, from_zone, zone_offset(dt), with
# "local" naming the system's own -- and pg sends a datetime parameter with
# "+00", so a timestamptz column stores the same instant.
#
# Before, all of these were LOCAL while a datetime read from a text with an
# offset was UTC, and a program holding both was wrong by the machine's
# offset. The ordinary gate runs in one zone, which is how that went unseen,
# so this suite runs the same program under five.
#
# Tiers:
#   1. ZONES -- tests/utc_clock_test.bas under TZ = UTC, America/New_York,
#      Asia/Kolkata, Pacific/Chatham (+13:45) and America/St_Johns (-03:30).
#      The system offset it is held to is Python's zoneinfo's, not gBASIC's.
#   2. STABLE -- the "-- stable" block prints the same bytes in every zone,
#      and its UTC values are Python's (datetime.fromtimestamp(tz=utc)).
#   3. STAT -- the file the program stamped has the mtime `stat` reports.
#   4. TRIPWIRE -- the only local-time calls in src/eval.c are in the zone
#      helpers (zone_local_offset_at, zone_localtime, zone_resolve_instants).
#      A new one is either an edge that names "local" or the old defect back.
#   5. VALGRIND, over tier 1 in one zone.
#
# Tiers 1-2 hold the offset to Python and skip without python3.
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -u
cd "$(dirname "$0")/.."
. "$(dirname "$0")/valgrind_tier.sh"
. "$(dirname "$0")/premise.sh"
export GBASIC_PATH=stdlib

if ! make >/dev/null 2>&1; then
    printf 'FAIL run_utc_clock: build failed\n'
    exit 1
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
status=0
fail() { printf 'FAIL %s\n' "$1"; status=1; }

zones="UTC America/New_York Asia/Kolkata Pacific/Chatham America/St_Johns"
# gb_tz (tests/portable.sh) delivers the zone by whichever route this platform
# has, because `TZ=Asia/Kolkata ./gbasic` is not one of them everywhere: an
# MSYS2 shell DELETES a slash-bearing TZ on the way to a native program, and
# with it gone the binary read the MACHINE's zone -- so `America/New_York`
# PASSED on a machine already at -4 while `Asia/Kolkata` failed, a green check
# measuring nothing (win11, 2026-12-16). There the zone is set on the far side
# of the boundary instead, by a .cmd, which is the route a person at a command
# prompt uses; `gb_tz_route` says which one is in use and `none` means neither.
tz_route="$(gb_tz_route)"
printf -- '-- the zone reaches the binary: %s\n' "$tz_route"
if [ "$tz_route" = none ]; then
    printf 'SKIP zones, stable and the IANA half of tz_env: no route on this machine delivers a named zone to the binary, so NOTHING about named zones was measured -- not even the ones that would have agreed\n'
elif command -v python3 >/dev/null 2>&1 && python3 -I -c 'import zoneinfo; zoneinfo.ZoneInfo("Pacific/Chatham")' 2>/dev/null; then
    printf -- '-- zones\n'
    for tz in $zones; do
        # `| tr -d '\r'`, HERE AND BELOW: python3's stdout is TEXT MODE on
        # Windows, so every line it prints ends CRLF. Command substitution
        # strips the newline and leaves the carriage return, which would reach
        # the fixture inside its argument; and the block below compared
        # unequal against ten lines that looked identical (win11, 2026-12-17 --
        # the third instance of this class in this tree, §51.1).
        off=$(python3 -I -c 'import sys, datetime, zoneinfo
t = datetime.datetime(2027, 4, 6, 12, 52, tzinfo=datetime.timezone.utc)
print(int(t.astimezone(zoneinfo.ZoneInfo(sys.argv[1])).utcoffset().total_seconds() // 60))' "$tz" | tr -d '\r')
        d="$work/$(printf '%s' "$tz" | tr '/' '_')"
        mkdir -p "$d"
        out=$(GB_TZ_TIMEOUT=60 gb_tz "$tz" tests/utc_clock_test.bas "$d" "$off" \
                  2>"$work/err" | tr -d '\r')
        printf '%s\n' "$out" >"$d.out"
        n=$(printf '%s\n' "$out" | sed -n 's/^checks: \([0-9]*\)$/\1/p')
        if [ "$(printf '%s\n' "$out" | tail -1)" = "mismatches: 0" ] && [ "${n:-0}" -ge 11 ] && [ ! -s "$work/err" ]; then
            printf 'PASS zone %s (offset %s min, %s checks)\n' "$tz" "$off" "$n"
        else
            printf '%s\n' "$out" | grep -v '^ok ' | head -20
            head -5 "$work/err"
            fail "zone $tz (floor 11 checks, stderr empty)"
        fi
        # stat, from outside: the stamped file's mtime is the epoch printed
        want=$(printf '%s\n' "$out" | sed -n 's/^stamped //p')
        got=$(stat -c %Y "$d/stamped.txt" 2>/dev/null)
        [ -n "$want" ] && [ "$want" = "$got" ] || fail "zone $tz: stat reads mtime $got, the program stamped $want"
        sed -n '/^-- stable$/,/^$/p' "$d.out" >"$d.stable"
    done

    printf -- '-- stable across zones, and held to Python\n'
    first=""
    same=1
    for tz in $zones; do
        s="$work/$(printf '%s' "$tz" | tr '/' '_').stable"
        if [ -z "$first" ]; then
            first=$s
        elif ! cmp -s "$first" "$s"; then
            diff "$first" "$s" | head -6
            fail "the stable block differs under TZ=$tz"
            same=0
        fi
    done
    python3 -I - "$first" <<'EOF' | tr -d '\r' >"$work/py.txt"
import sys, datetime
u = datetime.timezone.utc
f = lambda n: datetime.datetime.fromtimestamp(n, u).strftime("%Y-%m-%d %H:%M:%S")
e = lambda *a: int(datetime.datetime(*a, tzinfo=u).timestamp())
print("-- stable")
print(f(0)); print(f(1700000000)); print(f(1772951400))
print(e(2000, 1, 1)); print(e(2026, 3, 8, 7, 30)); print(e(2026, 11, 1, 6, 30))
print(1793511000)
print(f(e(2027, 4, 6, 12, 52)))
print("2027-04-06 21:52:00")
EOF
    # the first nine lines are Python's; the rest are checked by tier 1
    if head -10 "$first" | cmp -s - "$work/py.txt"; then
        [ "$same" = 1 ] && printf 'PASS stable (identical under %s zones; the instants are Python'"'"'s)\n' "$(echo $zones | wc -w)"
    else
        diff <(head -10 "$first") "$work/py.txt"
        fail "the stable block's instants are not Python's"
    fi
else
    printf 'SKIP zones and stable (no python3 zoneinfo with Pacific/Chatham: no outside offset to hold to)\n'
fi

printf -- '-- tz_env: a TZ that names no zone is refused, never quietly UTC\n'
# RULED 2026-12-15 (docs/windows_port_status.md §50.7): an invalid zone must
# never silently produce a valid-looking but incorrect time. glibc's tzset
# falls back to UTC in SILENCE on a TZ it cannot read, and the refusal written
# for a MISSPELLED ARGUMENT was never asked of TZ itself -- so `TZ=America/
# Chigaco` made every "local" answer +0 and looked like a real offset
# (measured on Linux, 2026-12-15; Windows fell back to the machine's own zone
# instead, which is how `America/New_York` passed there BY COINCIDENCE).
tz_prog="$work/tz_env.bas"
cat > "$tz_prog" <<'EOF'
program main( args )
    t = from_epoch(1765000000)
    on error goto next
    print "offset=" + string(zone_offset(t))
    if error then
        print "refused=" + error.message
        error.clear()
    end if
    print "named=" + string(zone_offset(t, "Asia/Kolkata"))
end program
EOF
if [ "$tz_route" = none ]; then
    printf '  SKIP the three checks whose TZ holds a `/` (Mars/Olympus, Asia/Kolkata, :/etc/localtime): no route here delivers such a TZ to the binary, so each would report on the machine own zone instead -- the refusal, the valid-name control and the explicit-path control were NOT measured\n'
fi
tz_bad=$(gb_tz Mars/Olympus "$tz_prog" 2>&1 | tr -d '\r') || true
if [ "$tz_route" != none ]; then
case "$tz_bad" in
    *"names no time zone: 'Mars/Olympus'"*) printf 'PASS tz_env: a TZ naming no zone is refused, and says which\n' ;;
    *) printf '  %s\n' "$tz_bad"; fail "an unreadable TZ was not refused" ;;
esac
# AND ONLY THE SYSTEM ZONE IS AFFECTED: a zone named outright still answers,
# because TZ has nothing to do with it.
case "$tz_bad" in
    *"named=5 hours 30 minutes"*) printf 'PASS tz_env: a zone named outright still answers under a bad TZ\n' ;;
    *) printf '  %s\n' "$tz_bad"; fail "a bad TZ broke an explicitly named zone too" ;;
esac
fi
# THE THREE CONTROLS THAT MUST NOT MOVE. A POSIX-STYLE SPEC IS THE ONE THAT
# MATTERS: the check admits anything without a `/`, precisely so a spec like
# EST5EDT or `<+0530>-5:30` keeps reaching the platform untouched (Matthew
# asked for this regression to be ruled out by name).
if [ "$tz_route" != none ]; then
    tz_good=$(gb_tz Asia/Kolkata "$tz_prog" 2>&1 | tr -d '\r') || true
    case "$tz_good" in
        "offset=5 hours 30 minutes"*) printf 'PASS tz_env: CONTROL: a valid IANA TZ is the system zone\n' ;;
        *) printf '  %s\n' "$tz_good"; fail "a valid IANA TZ stopped working" ;;
    esac
fi
tz_posix=$(gb_tz EST5EDT "$tz_prog" 2>&1 | tr -d '\r') || true
case "$tz_posix" in
    "offset=-5 hours"*) printf 'PASS tz_env: CONTROL: a POSIX-style TZ spec still reaches the platform\n' ;;
    *) printf '  %s\n' "$tz_posix"; fail "a POSIX-style TZ spec was broken by the new check" ;;
esac
tz_unset=$(env -u TZ ./gbasic "$tz_prog" 2>&1 | tr -d '\r') || true
case "$tz_unset" in
    offset=*) printf 'PASS tz_env: CONTROL: with TZ unset the zone the operating system is set to is used\n' ;;
    *) printf '  %s\n' "$tz_unset"; fail "TZ unset stopped answering" ;;
esac
# A PATH IS NOT A NAME. POSIX allows `TZ=:/etc/localtime`, which contains a
# slash and must NOT be read as a misspelled IANA name.
if [ "$tz_route" != direct ]; then
    # Said once in the combined SKIP above where there is no route at all. The
    # launcher cannot carry this one either: `:/etc/localtime` names a POSIX
    # file, and the program it reaches through cmd.exe is native, where no such
    # path exists -- so the control would measure the absence, not the rule.
    :
elif [ -e /etc/localtime ]; then
    tz_path=$(gb_tz :/etc/localtime "$tz_prog" 2>&1 | tr -d '\r') || true
    case "$tz_path" in
        offset=*) printf 'PASS tz_env: CONTROL: TZ as an explicit path is passed through, not judged as a name\n' ;;
        *) printf '  %s\n' "$tz_path"; fail "the explicit-path form of TZ was refused" ;;
    esac
else
    printf '  SKIP the explicit-path form (no /etc/localtime here)\n'
fi

printf -- '-- tripwire: local time only in the zone helpers\n'
calls=$(awk '
    /^(static |int |long |double |char |Value |void )[^;]*\(/ { fn = $0; sub(/\(.*/, "", fn); n = split(fn, w, /[ *]+/); fn = w[n] }
    /gb_localtime\(|gb_mktime\(|[^_a-z]mktime\(|localtime_r\(/ && !/^ *\*/ && !/^ *\/\*/ { print fn }
' src/eval.c | sort | uniq -c | sed 's/^ *//')
want_calls=$'1 zone_local_offset_at\n1 zone_localtime\n4 zone_resolve_instants'
if [ "$calls" = "$want_calls" ]; then
    printf 'PASS tripwire (local time is read only by the zone helpers)\n'
else
    printf '%s\n' "$calls"
    fail "tripwire: a local-time call outside the zone helpers in src/eval.c; every instant is UTC, and local time is an edge (now(\"local\"), to_zone)"
fi

if vg_available; then
    if TZ=America/New_York timeout 600 bash -c '. tests/valgrind_tier.sh; vg_run ./gbasic tests/utc_clock_test.bas "$1" -240' _ "$work" >/dev/null 2>"$work/vg"; then
        printf 'PASS valgrind tests/utc_clock_test.bas\n'
    else
        printf 'FAIL valgrind\n'; head -20 "$work/vg"; status=1
    fi
else
    printf 'SKIP valgrind (not installed)\n'
fi

exit $status
