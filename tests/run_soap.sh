#!/bin/bash
# The soap client (stdlib/soap.bas, docs/soap_design.md), increments 1-2: SOAP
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
#   wsdl      increment 2 (§2): soap.service's reading of six WSDLs (spyne's
#             1.1 and 1.2 by URL; .NET's, its schemas imported three deep,
#             each port, from a file and by URL; Java's, unqualified, with
#             choice, attributes, simpleContent, group and element refs,
#             any, an extension, a list) held line for line to zeep's
#             (tests/soap/wsdl_oracle.py); then by hand what zeep cannot
#             judge (enumerations), the port options, imports from text,
#             and every refusal by its words
#   calls     200 random orders sent by svc.call and by zeep to spyne, the
#             answers compared (tests/soap/calls.py; SOAP_SEED to vary): every
#             built-in type, an enumeration, a nested array, an extension,
#             both versions. Two readings differ by design and are allowed,
#             both an element that is there and empty, which zeep reads as
#             None: a complex one (ours a record of empty fields) and an
#             xs:string (ours the empty text)
#   invoke    by hand (tests/soap/invoke_test.bas): answers spyne never gives
#             (an offset, a fraction of a second, no offset, a value outside
#             an enumeration, an undeclared element, xsi:type, a negative
#             duration, INF/NaN, a value not of its type, one twice, another
#             element), each warning by its words; a bare call of two parts by
#             its bytes; every refusal made before anything is sent, and the
#             service recording none of them
#   valgrind  the fixtures, no invalid access, no definite leak
# A gBASIC side of a tier that writes to stderr fails it.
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
svc2_pid=""
cleanup() {
    for p in $svc_pid $svc2_pid; do
        kill "$p" 2>/dev/null
        wait "$p" 2>/dev/null
    done
    rm -rf "$work"
}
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

printf 'TIER wsdl: soap.service reads a WSDL as zeep does\n'
# Each WSDL described by soap.describe and by tests/soap/wsdl_oracle.py
# (zeep's reading, never ours), compared line for line. zeep does not read an
# enumeration's values, so they are taken off both sides here and held by
# hand in tests/soap/wsdl_test.bas.
wsdls=(
    "http://127.0.0.1:$port/soap11?wsdl -"
    "http://127.0.0.1:$port/soap12?wsdl -"
    "tests/soap/wsdl/dotnet.wsdl BasicHttpBinding_ICustomerService"
    "tests/soap/wsdl/dotnet.wsdl WSHttpBinding_ICustomerService"
    "http://127.0.0.1:$port/files/dotnet.wsdl BasicHttpBinding_ICustomerService"
    "tests/soap/wsdl/java.wsdl -"
)
for w in "${wsdls[@]}"; do
    set -- $w
    pname=""
    [ "$2" != - ] && pname=$2
    timeout -k 5 60 python3 -I tests/soap/wsdl_oracle.py "$1" $pname >"$work/wz" 2>&1
    timeout -k 5 60 ./gbasic tests/soap/describe.bas "$1" "$2" >"$work/wg" 2>&1
    n=$(wc -l <"$work/wg")
    if [ "$n" -lt 20 ]; then
        head -5 "$work/wg"
        fail "wsdl $1 $2: only $n lines described"
    elif diff <(sed 's/ ([^)]*|[^)]*)//' "$work/wz") <(sed 's/ ([^)]*|[^)]*)//' "$work/wg") >"$work/wd"; then
        pass "wsdl $1 $2: $n lines, as zeep reads it"
    else
        head -12 "$work/wd"
        fail "wsdl $1 $2: not as zeep reads it"
    fi
done
timeout -k 5 120 ./gbasic tests/soap/wsdl_test.bas "$port" >"$work/wout" 2>"$work/werr"
verdict "wsdl by hand (enumerations, ports, imports, refusals)" "$work/wout" 22
if [ -s "$work/werr" ]; then
    head -5 "$work/werr"
    fail "wsdl: the fixture wrote to stderr"
fi

printf 'TIER calls: a call made from the WSDL answers as zeep'"'"'s does\n'
# 200 random orders (every built-in type the WSDL names, an enumeration, a
# nested array, an extension), half SOAP 1.1 and half 1.2, sent by svc.call
# and by zeep to spyne (which validates each request against its schema),
# the answers compared in tests/soap/calls.py's canonical form.
python3 -I tests/soap/calls.py gen 200 "${SOAP_SEED:-20261130}" >"$work/cases.json"
timeout -k 5 300 ./gbasic tests/soap/calls.bas "$port" "$work/cases.json" >"$work/answers" 2>"$work/answers.err"
if [ -s "$work/answers.err" ]; then
    head -5 "$work/answers.err"
    fail "calls: the gBASIC side wrote to stderr"
fi
if timeout -k 5 300 python3 -I tests/soap/calls.py check "$port" "$work/cases.json" "$work/answers" >"$work/calls" 2>&1; then
    pass "calls: $(tail -1 "$work/calls")"
else
    head -14 "$work/calls"
    fail "calls"
fi

printf 'TIER invoke: answers spyne never gives, the bytes sent, refusals\n'
mkdir -p "$work/rec2"
python3 -I tests/soap/service.py "$work/rec2" >"$work/port2" 2>"$work/service2.err" &
svc2_pid=$!
for _ in $(seq 1 100); do
    [ -s "$work/port2" ] && break
    sleep 0.1
done
port2=$(head -1 "$work/port2")
timeout -k 5 120 ./gbasic tests/soap/invoke_test.bas "$port2" "$work/rec2" >"$work/iout" 2>"$work/ierr"
verdict "invoke" "$work/iout" 44
if [ -s "$work/ierr" ]; then
    head -5 "$work/ierr"
    fail "invoke: the fixture wrote to stderr"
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
    rm -rf "$work/rec2"/*
    vg_run ./gbasic tests/soap/invoke_test.bas "$port2" "$work/rec2" >"$work/vgi.out" 2>"$work/vgi.err"
    vgst=$?
    if [ "$vgst" = 0 ] && grep -qx 'mismatches: 0' "$work/vgi.out"; then
        pass "valgrind: clean over $(sed -n 's/^checks: //p' "$work/vgi.out") checks of a call made from a WSDL"
    elif [ "$vgst" = "$VG_EXIT" ]; then
        grep -m8 'Invalid\|definitely lost\|uninitialised' "$work/vgi.err"
        fail "valgrind objected to invoke_test"
    else
        fail "valgrind: invoke_test exit $vgst"
    fi
else
    pass "SKIP valgrind (unavailable)"
fi

[ "$status" -ne 0 ] && { printf 'run_soap: FAILED\n'; exit 1; }
printf 'PASS tests/run_soap.sh\n'
