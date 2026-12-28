#!/usr/bin/env bash
# GATE-LANE: serial
# `identity`, `identity_authority` and `identity_store_gsql` -- G-Integrator's
# authority (docs/identity_1_1_design.md §3-§7, increment 2).
#
# THE THREE LIBRARIES ARE THREE JOBS, and §5 and §6 together are why they are
# not one file: the store driver writes every statement and makes no policy;
# the core holds the policy and the CLOCK; and `identity`, the only one an
# application loads, holds neither and names no table. A single file could
# satisfy §6's prose and none of its substance.
#
# THE PROVIDER IS REALLY LISTENING. Increment 1's oracle wrote its documents to
# disk on purpose, because fetching them is the authority's job rather than the
# pure library's -- and this is that job, so tests/identity/provider.py serves a
# token endpoint that checks what a provider checks: the client id, the client
# secret, the redirect_uri, and the PKCE verifier against the challenge the
# authorization request carried. A defect in what the authority sends comes back
# as a refusal from the other end instead of passing unnoticed.
#
# Tiers:
#   INTERFACE  an authority reporting an unknown major is refused BY NAME, with
#              a perturbed core reporting interface 2 as the control.
#   SURFACE    §6's tripwire over stdlib/identity.bas -- no SQL, no table, no
#              module of its own, no deadline from its own clock -- with FOUR
#              PLANTED VIOLATIONS as the control; plus the behavioural half,
#              which puts every verb's answer through `serialize`, because
#              "a value can cross a socket and the others cannot" is literally
#              what that builtin decides.
#   FLOW       the whole external sign-in against the live provider: begin,
#              the browser binding, the exchange, validation, the claim
#              reference, authenticate, validate, rotate, revoke, authorize --
#              and every single-use thing used twice.
#   LIFECYCLE  idle and absolute expiry, the waiting done inside and the TIMING
#              done out here, since gBASIC's clock has second resolution. The
#              two deadlines are told apart rather than measured together.
#   VALGRIND   the store, the core and the crypto under it.
#
# NOT HERE YET, and named so the gap is known rather than assumed covered: the
# modes, concurrency, propagation, failover, configured, nofallback and
# socketmode tiers of §12 all need the local-service transport, which is step 2
# of this increment. `identity.authority({ transport: "local" })` refuses by
# name today rather than pretending, and §9d's "no silent fallback" is that
# refusal -- the tier that measures the absent database file arrives with the
# service.
. "$(dirname "$0")/portable.sh"
set -uo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
. tests/build_has.sh
# G-SQL is not in build_has's table (it is a module with no `load` refusal of
# its own), so it is asked the way run_gsql_module.sh asks: by loading it.
probe_dir="$(mktemp -d)"
printf 'load gsql\nprint "loaded"\n' > "$probe_dir/probe.bas"
if ! probe=$(./gbasic "$probe_dir/probe.bas" 2>&1) || [ "$probe" != loaded ]; then
    rm -rf "$probe_dir"
    printf 'SKIP tests/run_identity.sh (this build has no G-SQL: %s -- the store driver was NOT measured)\n' "$probe"
    exit 0
fi
rm -rf "$probe_dir"
if ! build_has crypto; then
    printf 'SKIP tests/run_identity.sh (this build has no libcrypto, which the ID-token path needs)\n'
    exit 0
fi
if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP tests/run_identity.sh (no python3: there is no provider to exchange a code with)\n'
    exit 0
fi
if ! python3 -I -c 'import cryptography' >/dev/null 2>&1; then
    printf 'SKIP tests/run_identity.sh (python3 has no cryptography: the provider cannot sign a token)\n'
    exit 0
fi

export GBASIC_PATH=stdlib
work="$(mktemp -d)"
provider_pid=""
cleanup() {
    [ -n "$provider_pid" ] && kill "$provider_pid" 2>/dev/null
    rm -rf "$work"
}
trap cleanup EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

# The provider, with its port READ rather than guessed.
mkdir -p "$work/prov"
python3 -I tests/identity/provider.py "$work/prov" >"$work/prov/port.txt" 2>"$work/prov/err.txt" &
provider_pid=$!
for _ in $(seq 1 60); do
    [ -s "$work/prov/provider.json" ] && break
    sleep 0.2
done
if [ ! -s "$work/prov/provider.json" ]; then
    sed 's/^/    /' "$work/prov/err.txt" | head -8
    printf 'FAIL tests/run_identity.sh: the fixture provider never came up\n'
    exit 1
fi
pass "fixture provider listening on port $(cat "$work/prov/port.txt")"

# Output REDIRECTED and the status taken on the NEXT LINE, never through a
# pipe (CLAUDE.md, "Capture the verdict before you shape the output").
run_fixture() {   # label, floor, out, fixture, args...
    local what="$1" floor="$2" out="$3"; shift 3
    local rc=0
    timeout -k 5 300 ./gbasic "$@" >"$out" 2>"$out.err" || rc=$?
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$out.err" | head -6
        grep FAIL "$out" | sed 's/^/    /' | head -8
        fail "$what exited $rc"
        return 1
    fi
    local checks
    checks=$(sed -n 's/^checks: //p' "$out")
    if [ "${checks:-0}" -lt "$floor" ]; then
        fail "$what: only ${checks:-0} checks ran; at least $floor are expected"
        return 1
    fi
    pass "$what: $checks checks"
    return 0
}

# A copy of the libraries, for the perturbations below. Each control asserts
# the copy really differs first: a sed that matched nothing is a green control
# that measured nothing.
plant() {   # dir, file, sed-expression, what
    local dir="$1" file="$2" expr="$3" what="$4"
    mkdir -p "$dir"
    cp stdlib/identity.bas stdlib/identity_authority.bas \
       stdlib/identity_store_gsql.bas stdlib/oidc.bas "$dir/"
    sed -i "s|$expr|" "$dir/$file"
    if cmp -s "stdlib/$file" "$dir/$file"; then
        fail "the $what perturbation changed nothing -- what it plants into no longer exists"
        return 1
    fi
    return 0
}

printf 'TIER interface\n'
# The control is an authority that REPORTS another major, which is the case
# §3 describes -- not a core built against another store, which refuses one
# layer down for its own reason.
if plant "$work/iface" identity_authority.bas \
        'interface: core.interface,|interface: 2,' \
        "an authority of another major"; then
    out="$work/iface.out"; rc=0
    GBASIC_PATH="$work/iface" timeout -k 5 60 ./gbasic tests/identity/surface_test.bas \
        "$work/prov" "$work/iface-db" >"$out" 2>&1 || rc=$?
    if [ "$rc" -eq 0 ]; then
        fail "an authority reporting interface 2 was ACCEPTED by a library that knows 1"
    elif grep -q "speaks interface 2; this library knows 1" "$out"; then
        pass "an authority of an unknown major is refused by name: $(grep -o 'identity: this authority speaks[^"]*' "$out" | head -1)"
    else
        sed 's/^/    /' "$out" | head -6
        fail "interface 2 was refused, but not by name"
    fi
fi
# And the capability a caller asks for and does not get is refused, not assumed.
cat >"$work/cap.gbas" <<'EOF'
load identity as id
load identity_store_gsql as store
program main( args )
    auth = id.authority({ store: store.open(args[0], { create: true }) })
    c = id.capabilities(auth)
    ' Draft 0.2's descriptor idea: an application ASKS. 1.1 issues no tokens
    ' and synchronizes nothing, and says so rather than failing later.
    if c.issues_tokens then
        print "FAIL this authority claims to issue tokens"
        exit(1)
    end if
    if c.synchronizes then
        print "FAIL this authority claims to synchronize"
        exit(1)
    end if
    if is_nothing(find(c.operations, "validate")) then
        print "FAIL it does not offer validate"
        exit(1)
    end if
    print "asked and answered: operations " + join(c.operations, ", ")
end program
EOF
rc=0
timeout -k 5 60 ./gbasic "$work/cap.gbas" "$work/cap-db" >"$work/cap.out" 2>&1 || rc=$?
if [ "$rc" -eq 0 ]; then
    pass "$(tail -1 "$work/cap.out")"
else
    sed 's/^/    /' "$work/cap.out" | head -5
    fail "the capability record"
fi

printf 'TIER surface\n'
# Comment lines are left out: §6 is DESCRIBED at the head of the file, and a
# tripwire that cannot tell a mention from a use has to be loosened until it
# stops meaning anything.
code() { grep -vE "^\s*'" "$1"; }
check_source() {   # file, label, pattern, description
    local f="$1" label="$2" pat="$3" desc="$4"
    if code "$f" | grep -qiE "$pat"; then
        printf '%s' "violated"
    else
        printf '%s' "clean"
    fi
}
for probe in "names a table:\\b(realm|principal|credential|linked_identity|session|login_transaction|claim|audit)\\b *(\\(|=)? *(from|into|update)" \
             "writes SQL:(select +[a-z_*]|insert +into|update +[a-z_]+ +set|delete +from)" \
             "names a store module:gsql" \
             "reads the clock:now\\(\\)"; do
    desc="${probe%%:*}"; pat="${probe#*:}"
    if [ "$(check_source stdlib/identity.bas "$desc" "$pat" "$desc")" = "clean" ]; then
        pass "stdlib/identity.bas never $desc"
    else
        code stdlib/identity.bas | grep -inE "$pat" | sed 's/^/    /' | head -3
        fail "stdlib/identity.bas $desc"
    fi
done
# THE FOUR PLANTED CONTROLS. Each must be CAUGHT by the check above it.
controls=0
for c in "writes SQL:        rows = query(\"select id from session\")" \
         "names a store module:        load gsql" \
         "reads the clock:        deadline = from_epoch(to_epoch(now()) + 1800)"; do
    desc="${c%%:*}"; line="${c#*:}"
    cp stdlib/identity.bas "$work/planted.bas"
    printf '%s\n' "$line" >>"$work/planted.bas"
    case "$desc" in
        "writes SQL") pat="(select +[a-z_*]|insert +into|update +[a-z_]+ +set|delete +from)" ;;
        "names a store module") pat="gsql" ;;
        *) pat="now\\(\\)" ;;
    esac
    if [ "$(check_source "$work/planted.bas" "$desc" "$pat" "$desc")" = "violated" ]; then
        controls=$((controls + 1))
    else
        fail "a planted '$desc' was NOT caught, so that check proves nothing"
    fi
done
[ "$controls" -eq 3 ] && pass "all three planted source violations are caught"
# The fourth control is behavioural: a verb that hands back a connection.
if plant "$work/handle" identity.bas \
        'return core.health(auth._core)|return auth._core.store.handle' \
        "returned handle"; then
    rc=0
    GBASIC_PATH="$work/handle" timeout -k 5 120 ./gbasic tests/identity/surface_test.bas \
        "$work/prov" "$work/handle-db" >"$work/handle.out" 2>&1 || rc=$?
    if [ "$rc" -ne 0 ] && grep -q "cannot cross a socket" "$work/handle.out"; then
        pass "a verb planted to return a connection is caught: $(grep 'cannot cross' "$work/handle.out" | head -1 | sed 's/^ *//')"
    else
        sed 's/^/    /' "$work/handle.out" | head -6
        fail "a verb returning a connection went UNNOTICED, so rule 2 is not measured"
    fi
fi
run_fixture "every verb's answer crosses a socket" 17 "$work/surface.out" \
    tests/identity/surface_test.bas "$work/prov" "$work/surface-db" || true

printf 'TIER flow\n'
if run_fixture "the whole external sign-in" 55 "$work/flow.out" \
        tests/identity/flow_test.bas "$work/prov" "$work/flow-db"; then
    grep -E '^  ok   (a forged|the SAME|one external|the absolute|evidence)' "$work/flow.out" \
        | sed 's/^/  /' | head -6
fi

printf 'TIER lifecycle\n'
# TIMED FROM OUT HERE. The fixture reports what it saw; the wall clock is bash's.
for mode in idle absolute; do
    began=$(date +%s)
    rc=0
    timeout -k 5 60 ./gbasic tests/identity/expiry_test.bas "$work/prov" \
        "$work/exp-$mode" "$mode" >"$work/exp-$mode.out" 2>&1 || rc=$?
    ended=$(date +%s)
    elapsed=$((ended - began))
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$work/exp-$mode.out" | head -6
        fail "the $mode deadline fixture exited $rc"
        continue
    fi
    if ! grep -q "valid=false" "$work/exp-$mode.out"; then
        sed 's/^/    /' "$work/exp-$mode.out" | head -6
        fail "the $mode deadline did not end the session"
        continue
    fi
    if [ "$elapsed" -lt 3 ]; then
        fail "the $mode deadline test took ${elapsed}s of wall clock, which is too few for the policy it set"
        continue
    fi
    if [ "$mode" = "absolute" ]; then
        # The isolation: when it stopped validating, the IDLE deadline was
        # still in the future, so only the absolute one can account for it.
        last=$(sed -n 's/^LAST-IDLE \([0-9]*\) ABSOLUTE \([0-9]*\)$/\1 \2/p' "$work/exp-absolute.out")
        set -- $last
        if [ -n "${1:-}" ] && [ "${1:-0}" -gt "${2:-0}" ]; then
            pass "absolute expiry, isolated: the idle deadline was $(( $1 - $2 ))s PAST the absolute one when the session ended (${elapsed}s wall)"
        else
            fail "the absolute tier did not isolate: idle=${1:-?} absolute=${2:-?}"
        fi
    else
        pass "idle expiry: an untouched session stopped validating (${elapsed}s wall)"
    fi
done

printf 'TIER valgrind\n'
if vg_available; then
    rc=0
    vg_run ./gbasic tests/identity/surface_test.bas "$work/prov" "$work/vg-db" \
        >/dev/null 2>"$work/vg.err" || rc=$?
    if [ "$rc" -eq 0 ]; then
        pass "no definite leak or invalid access"
    else
        sed 's/^/    /' "$work/vg.err" | head -12
        fail "valgrind"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

[ "$status" -ne 0 ] && exit 1
printf 'PASS tests/run_identity.sh\n'
