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
#   wsse      increment 3 (§3), WS-Security: UsernameTokens (text, digest)
#             byte for byte zeep's after C14N for the same nonce and time, a
#             fresh digest recomputed from the profile's formula; signed
#             requests (SHA-256, SHA-512, with a token, SOAP 1.2) verified by
#             python3-xmlsec, and refused by it with a byte of the Body or the
#             Timestamp changed or another certificate; answers the service
#             signed with xmlsec read (SHA-256, SHA-1), and refused: changed,
#             a signature over the Timestamp alone, two wrappings, expired,
#             unsigned, another certificate, encrypted, and two whose digests
#             are right and whose signature is not (another key carrying the
#             pinned certificate; a byte of the value flipped); the option's
#             refusals.
#             Keys made per run by openssl; skips without it or xmlsec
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
# the probe in an empty directory of its own: in /tmp itself it saw any
# suite's stdlib copy below it (run_rules lifts one) and skipped on 2103
probe_dir="$(mktemp -d)"
printf 'load soap\nprint "loaded"\n' > "$probe_dir/probe.bas"
probe=$(./gbasic "$probe_dir/probe.bas" 2>&1)
rm -f "$probe_dir/probe.bas"; rmdir "$probe_dir"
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
svc3_pid=""
cleanup() {
    for p in $svc_pid $svc2_pid $svc3_pid; do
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

printf 'TIER wsse: WS-Security held to zeep and xmlsec\n'
svc3_pid=""
if ! command -v openssl >/dev/null 2>&1 || ! python3 -I -c 'import xmlsec' 2>/dev/null; then
    pass "SKIP wsse (no openssl or python3's xmlsec: sudo apt install python3-xmlsec -- WS-Security was NOT measured)"
else
    for who in client service other; do
        openssl req -x509 -newkey rsa:2048 -nodes -keyout "$work/$who.key" -out "$work/$who.pem" -days 2 \
            -subj "/CN=$who" >/dev/null 2>&1
    done
    mkdir -p "$work/rec3"
    SOAP_SIGN_KEY="$work/service.key" SOAP_SIGN_CERT="$work/service.pem" \
        OTHER_SOAP_SIGN_KEY="$work/other.key" OTHER_SOAP_SIGN_CERT="$work/other.pem" \
        python3 -I tests/soap/service.py "$work/rec3" >"$work/port3" 2>"$work/service3.err" &
    svc3_pid=$!
    for _ in $(seq 1 100); do
        [ -s "$work/port3" ] && break
        sleep 0.1
    done
    port3=$(head -1 "$work/port3")
    timeout -k 5 120 ./gbasic tests/soap/wsse_test.bas "$port3" "$work/rec3" "$work/client.key" "$work/client.pem" \
        "$work/service.pem" "$work/other.key" >"$work/wout3" 2>"$work/werr3"
    verdict "wsse by hand (tokens, a timestamp, signed answers read and refused, the option's refusals)" "$work/wout3" 30
    if [ -s "$work/werr3" ]; then
        head -5 "$work/werr3"
        fail "wsse: the fixture wrote to stderr"
    fi
    # the UsernameToken zeep makes for the same values, Exclusive C14N
    for kind in text digest; do
        ours=$(sed -n "s/^TOKEN $kind //p" "$work/wout3")
        theirs=$(python3 -I tests/soap/wsse_check.py zeep acme "s3 <cret>" 0123456789abcdef 2027-01-02T03:04:05Z "$kind" 2>&1)
        if [ -n "$ours" ] && [ "$ours" = "$theirs" ]; then
            pass "wsse: the $kind UsernameToken is zeep's, byte for byte after C14N"
        else
            printf '    ours:  %s\n    zeep:  %s\n' "$ours" "$theirs"
            fail "wsse: the $kind UsernameToken"
        fi
    done
    d=$(python3 -I tests/soap/wsse_check.py digest "$work/rec3/fresh.json" pw 2>&1)
    [ "$d" = "digest ok" ] && pass "wsse: a fresh digest recomputed from the profile's formula" || fail "wsse: $d"
    # every signed request verified by xmlsec, and refused once a byte of what
    # it signed is changed
    for c in sign256 sign512 signuser sign12; do
        v=$(python3 -I tests/soap/wsse_check.py verify "$work/client.pem" "$work/rec3/$c.json" 2>&1)
        if [ "$v" = "verified #id-Body #TS-1" ]; then
            pass "wsse: $c verified by xmlsec over the Body and the Timestamp"
        else
            fail "wsse: $c: $v"
        fi
        for t in body timestamp; do
            v=$(python3 -I tests/soap/wsse_check.py verify "$work/client.pem" "$work/rec3/$c.json" "$t" 2>&1)
            case "$v" in
                refused*) pass "wsse: $c with its $t changed, refused by xmlsec" ;;
                *) fail "wsse: $c with its $t changed: $v" ;;
            esac
        done
    done
    v=$(python3 -I tests/soap/wsse_check.py verify "$work/other.pem" "$work/rec3/sign256.json" 2>&1)
    case "$v" in
        refused*) pass "wsse: another certificate does not verify it" ;;
        *) fail "wsse: another certificate: $v" ;;
    esac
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
    if [ -n "$svc3_pid" ]; then
        vg_run ./gbasic tests/soap/wsse_test.bas "$port3" "$work/rec3" "$work/client.key" "$work/client.pem" \
            "$work/service.pem" "$work/other.key" >"$work/vgw.out" 2>"$work/vgw.err"
        vgst=$?
        if [ "$vgst" = 0 ] && grep -qx 'mismatches: 0' "$work/vgw.out"; then
            pass "valgrind: clean over $(sed -n 's/^checks: //p' "$work/vgw.out") checks of WS-Security"
        elif [ "$vgst" = "$VG_EXIT" ]; then
            grep -m8 'Invalid\|definitely lost\|uninitialised' "$work/vgw.err"
            fail "valgrind objected to wsse_test"
        else
            fail "valgrind: wsse_test exit $vgst"
        fi
    fi
else
    pass "SKIP valgrind (unavailable)"
fi

[ "$status" -ne 0 ] && { printf 'run_soap: FAILED\n'; exit 1; }
printf 'PASS tests/run_soap.sh\n'
