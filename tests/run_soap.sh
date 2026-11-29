#!/bin/bash
# The soap client (stdlib/soap.bas, docs/soap_design.md), increment 1: SOAP
# 1.1 and 1.2 envelopes posted to a service, the Body's first element back, a
# Fault raised with its parts. No SOAP server: a gBASIC program serves REST.
#
# THE SERVICE IS NOT OURS: tests/soap/service.py is spyne, a SOAP
# implementation in Python, serving the same operations as 1.1 and 1.2 and
# validating every request against its own schema, so an envelope we get
# wrong is refused rather than read generously (the fixture's control sends
# an element the schema lacks, and unqualified children, and both must be
# refused). Its /raw endpoint answers canned replies spyne never would and
# records what it was sent.
#
# TIERS:
#   service   the fixture against spyne, by hand: every operation both
#             versions (eight texts echoed exactly: markup, quotes, spaces,
#             accents, a newline, "]]>", empty), a complex answer, a fault's
#             parts, the bytes and headers sent (SOAPAction quoted for 1.1,
#             the action in the content type for 1.2, Header blocks), a 1.2
#             fault's code/subcode/reason/node/detail, six answers that are
#             not what was asked, and the refusals
#   zeep      the same calls made by zeep, an independent client, from the
#             services' WSDL: every answer must be zeep's
#   valgrind  the fixture, no invalid access, no definite leak
# Skips without python3's spyne or zeep, or a build without libxml2 or
# libcurl (xml and webclient, which soap loads).
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/valgrind_tier.sh"
cd "$(dirname "$0")/.."

status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

if ! make -s gbasic >/dev/null 2>&1; then
    printf 'run_soap: FAILED (./gbasic did not build)\n'
    exit 1
fi
export GBASIC_PATH=stdlib
printf 'load soap\nprint "loaded"\n' > "/tmp/soap_probe.$$.bas"
probe=$(./gbasic "/tmp/soap_probe.$$.bas" 2>&1)
rm -f "/tmp/soap_probe.$$.bas"
if [ "$probe" != loaded ]; then
    printf 'SKIP run_soap (soap does not load in this build: %s -- SOAP was NOT measured)\n' "$probe"
    exit 0
fi
if ! command -v python3 >/dev/null 2>&1 || ! python3 -I -c 'import spyne, zeep' 2>/dev/null; then
    printf 'SKIP run_soap (no python3 spyne and zeep: sudo apt install python3-spyne python3-zeep -- SOAP was NOT measured)\n'
    exit 0
fi

work=$(mktemp -d /tmp/soap_test.XXXXXX)
svc_pid=""
cleanup() { [ -n "$svc_pid" ] && kill "$svc_pid" 2>/dev/null; wait "$svc_pid" 2>/dev/null; rm -rf "$work"; }
trap cleanup EXIT
mkdir -p "$work/rec"
python3 -I tests/soap/service.py "$work/rec" >"$work/port" 2>"$work/service.err" &
svc_pid=$!
for _ in $(seq 1 100); do
    [ -s "$work/port" ] && break
    sleep 0.1
done
port=$(head -1 "$work/port")
if [ -z "$port" ]; then
    cat "$work/service.err"
    printf 'run_soap: FAILED (the spyne service did not start)\n'
    exit 1
fi

verdict() { # label file floor
    local checks
    checks=$(sed -n 's/^checks: //p' "$2")
    if grep -qx 'mismatches: 0' "$2" && [ -n "$checks" ] && [ "$checks" -ge "$3" ]; then
        pass "$1 ($checks checks)"
    else
        grep '^MISMATCH\|runtime error' "$2" | head -12
        fail "$1: ${checks:-no} checks, or a mismatch (floor $3)"
    fi
}

printf 'TIER service: the client against spyne, by hand\n'
timeout -k 5 120 ./gbasic tests/soap/soap_test.bas "$port" "$work/rec" >"$work/out" 2>"$work/err"
verdict "service" "$work/out" 61
if [ -s "$work/err" ]; then
    head -5 "$work/err"
    fail "service: the fixture wrote to stderr"
fi

printf 'TIER zeep: every answer is the independent client'"'"'s\n'
if timeout -k 5 120 python3 -I tests/soap/zeep_oracle.py "$port" "$work/out" >"$work/zeep" 2>&1; then
    pass "zeep: $(tail -1 "$work/zeep")"
else
    head -12 "$work/zeep"
    fail "zeep"
fi

printf 'TIER valgrind: the fixture\n'
if vg_available; then
    vg_run ./gbasic tests/soap/soap_test.bas "$port" "$work/rec" >"$work/vg.out" 2>"$work/vg.err"
    vgst=$?
    if [ "$vgst" = 0 ] && grep -qx 'mismatches: 0' "$work/vg.out"; then
        pass "valgrind: clean over $(sed -n 's/^checks: //p' "$work/vg.out") checks"
    elif [ "$vgst" = "$VG_EXIT" ]; then
        grep -m8 'Invalid\|definitely lost\|uninitialised' "$work/vg.err"
        fail "valgrind objected"
    else
        fail "valgrind: exit $vgst"
    fi
else
    pass "SKIP valgrind (unavailable)"
fi

[ "$status" -ne 0 ] && { printf 'run_soap: FAILED\n'; exit 1; }
printf 'PASS tests/run_soap.sh\n'
