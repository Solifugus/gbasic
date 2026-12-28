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
#   MODES      the same sign-in embedded and over a socket, with the two
#              transcripts diffed BYTE FOR BYTE -- and the application's view of
#              the database directory taken away for the local run, since "the
#              authority owns the storage" is otherwise a seating arrangement
#              rather than a boundary. The control the tier turns on is that
#              each run PROVED WHICH MODE IT WAS IN: two embedded runs would
#              also diff clean, so each fixture says its transport on standard
#              error and the runner checks both.
#   CONFIGURED one program, three configurations, no rebuild: embedded, local
#              and a malformed one, with ./gbasic and the program file
#              CHECKSUMMED either side of all three runs. Without that the tier
#              would prove nothing about recompilation, which is the whole
#              claim of §9a.
#   NOFALLBACK §9d: a configured local authority that is not running, and
#              afterwards NO DATABASE FILE. A fallback leaves one; its absence
#              is the evidence. The control is the same configuration with the
#              service up, so the refusal is not merely unconditional.
#   SOCKETMODE the socket's mode read FROM THE FILESYSTEM rather than from the
#              library that asked for it, its directory not world-writable, and
#              what the platform gave as peer identity recorded rather than
#              assumed (§9c).
#   VALGRIND   the store, the core and the crypto under it.
#
# STILL NOT HERE, and named so the gap is known rather than assumed covered:
# §12's concurrency, propagation and failover tiers, which need a worker pool
# and a killed owner rather than a transport, and the `trust` tier's
# application-credential rows, which need an application credential to exist
# (§9b). They are step 3 of this increment.
. "$(dirname "$0")/portable.sh"
set -uo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
. tests/premise.sh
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
# A SEPARATE, SHORT DIRECTORY FOR SOCKETS. A Unix socket path cannot exceed 107
# bytes and a temporary directory under a session's own scratch tree is already
# longer than that -- the first local-mode run refused with exactly that
# message. run_gsql_owner keeps its runtime directory under /tmp for the same
# reason.
run="$(mktemp -d /tmp/gbid.XXXXXX)"
provider_pid=""
service_pid=""
stop_service() {
    [ -n "$service_pid" ] || return 0
    kill -TERM "$service_pid" 2>/dev/null
    wait "$service_pid" 2>/dev/null
    service_pid=""
}
cleanup() {
    stop_service
    [ -n "$provider_pid" ] && kill "$provider_pid" 2>/dev/null
    chmod -R u+rwX "$run" 2>/dev/null
    rm -rf "$work" "$run"
}
trap cleanup EXIT

# Starts the authority as a process and WAITS FOR THE FACT of its socket: the
# service writes the path into a ready file once it is listening, so nothing
# here sleeps and hopes.
start_service() {   # config, ready-file
    rm -f "$2"
    timeout -k 5 300 ./gbasic tests/identity/service_main.bas "$1" "$2" 240 \
        >"$run/service.log" 2>&1 &
    service_pid=$!
    local i=0
    while [ "$i" -lt 150 ]; do
        [ -s "$2" ] && return 0
        kill -0 "$service_pid" 2>/dev/null || break
        sleep 0.2
        i=$((i + 1))
    done
    sed 's/^/    /' "$run/service.log" | head -10
    service_pid=""
    return 1
}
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
       stdlib/identity_store_gsql.bas stdlib/identity_deployment.bas \
       stdlib/identity_local.bas stdlib/identity_service.bas \
       stdlib/oidc.bas stdlib/notation.bas "$dir/"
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

# THE ONE DISPATCH TABLE. `identity` reaches a verb by name in both modes, so
# the table and the list of verbs must not drift, and a verb the authority does
# not have must be refused by name rather than ignored.
run_fixture "the dispatch table, and an unknown verb refused by name" 13 \
    "$work/verb.out" tests/identity/verb_test.bas "$work/verb-db" || true
sed -n 's/^  ok   an unknown/  an unknown/p' "$work/verb.out"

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
# WHAT IT MAY LOAD, exactly. The old probe asked only that `identity.bas` never
# name `gsql`, which left it free to load anything else -- and after the
# transport arrived it needed a seam to the deployment, so the honest rule is
# an allowlist rather than one forbidden word. `identity_deployment` is the one
# file that knows both that a store implementation exists and that a transport
# does; `identity` knows neither.
loads=$(code stdlib/identity.bas | sed -n 's/^ *load  *\([a-z_]*\).*/\1/p' | sort -u | paste -sd, -)
if [ "$loads" = "identity_deployment" ]; then
    pass "stdlib/identity.bas loads exactly identity_deployment, and nothing else"
else
    fail "stdlib/identity.bas loads $loads; §6 rule 1 admits identity_deployment alone"
fi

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
# And the allowlist's own control: a load nobody admitted must be caught.
cp stdlib/identity.bas "$work/planted_load.bas"
printf '    load webclient\n' >>"$work/planted_load.bas"
planted_loads=$(code "$work/planted_load.bas" | sed -n 's/^ *load  *\([a-z_]*\).*/\1/p' | sort -u | paste -sd, -)
if [ "$planted_loads" = "identity_deployment" ]; then
    fail "a planted extra load was NOT seen, so the allowlist proves nothing"
else
    controls=$((controls + 1))
fi
[ "$controls" -eq 4 ] && pass "all four planted source violations are caught"
# The fourth control is behavioural: a verb that hands back a connection.
if plant "$work/handle" identity.bas \
        'return _call(auth, "health", nothing)|return auth._link.handle.store.handle' \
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

# The configurations. They are WRITTEN rather than committed because two of
# their values -- the fixture provider's port and this run's directory -- are
# chosen at run time; the SPELLING is not written here, it is notation's own
# (`socket {file}:`, the tag after the key), so what the reader reads is what a
# deployment would hand it.
sock="$run/authority.sock"
python3 -I tests/identity/make_config.py "$work/prov" "$run/embedded.gbn" \
    embedded "" "$run/embedded-db" >/dev/null || fail "writing the embedded configuration"
python3 -I tests/identity/make_config.py "$work/prov" "$run/local.gbn" \
    local "$sock" "$run/service-db" >/dev/null || fail "writing the local configuration"
# A configuration that is not readable, for the `configured` tier's third run.
printf '{\n  transport: "local",\n  socket {file}: "%s"\n  application: "oops"\n}\n' \
    "$sock" >"$run/malformed.gbn"

printf 'TIER modes\n'
rc=0
timeout -k 5 120 ./gbasic tests/identity/modes_test.bas "$work/prov" "$run/embedded.gbn" \
    >"$run/modes-embedded.out" 2>"$run/modes-embedded.err" || rc=$?
if [ "$rc" -ne 0 ]; then
    sed 's/^/    /' "$run/modes-embedded.err" | head -6
    fail "the embedded run of the modes fixture exited $rc"
elif ! start_service "$run/local.gbn" "$run/ready.txt"; then
    fail "the authority would not start as a service"
else
    pass "the authority is serving $(cat "$run/ready.txt")"
    # §12: "in the local-service run the application has NO ACCESS to the
    # database directory at all." Taken away here rather than asserted in
    # prose, with the control immediately below: the same configuration run
    # EMBEDDED against an unreadable store must fail, or this proves nothing.
    shut=no
    if premise_mode_bits; then
        chmod 000 "$run/service-db" 2>/dev/null
        if ls "$run/service-db" >/dev/null 2>&1; then
            chmod 700 "$run/service-db" 2>/dev/null
            fail "the store directory stayed readable at mode 000, so the application's lack of access is not measured"
        else
            shut=yes
        fi
    else
        pass "SKIP (chmod does not govern reads here: the application's lack of access to the store was NOT measured)"
    fi
    rc=0
    timeout -k 5 120 ./gbasic tests/identity/modes_test.bas "$work/prov" "$run/local.gbn" \
        >"$run/modes-local.out" 2>"$run/modes-local.err" || rc=$?
    [ "$shut" = yes ] && chmod 700 "$run/service-db" 2>/dev/null
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$run/modes-local.err" | head -6
        sed 's/^/    /' "$run/service.log" | head -6
        fail "the local-service run of the modes fixture exited $rc"
    else
        if [ "$shut" = yes ]; then
            pass "it signed a person in with the database directory at mode 000, which it could not open"
            # THE CONTROL FOR THAT, and the reason the line above is evidence:
            # the same fixture against the EMBEDDED configuration, whose store
            # the application must open itself, has to fail the same way.
            chmod 000 "$run/embedded-db" 2>/dev/null
            crc=0
            timeout -k 5 60 ./gbasic tests/identity/modes_test.bas "$work/prov" \
                "$run/embedded.gbn" >"$run/modes-control.out" 2>&1 || crc=$?
            chmod 700 "$run/embedded-db" 2>/dev/null
            if [ "$crc" -eq 0 ]; then
                fail "an EMBEDDED application opened a store at mode 000, so mode 000 is not what kept the other one out"
            else
                pass "and embedded against the same mode 000 fails, as it must: $(grep -o 'Permission denied' "$run/modes-control.out" | head -1 || echo 'refused')"
            fi
        fi
        # THE CONTROL THE WHOLE TIER TURNS ON. Two embedded runs would also
        # diff clean, so each fixture states its transport on standard error
        # and both are read back here.
        said_embedded=$(sed -n 's/^transport: \([a-z]*\).*/\1/p' "$run/modes-embedded.err")
        said_local=$(sed -n 's/^transport: \([a-z]*\).*/\1/p' "$run/modes-local.err")
        if [ "$said_embedded" = embedded ] && [ "$said_local" = local ]; then
            pass "the two runs really were different modes: $said_embedded, then $said_local"
            if diff -q "$run/modes-embedded.out" "$run/modes-local.out" >/dev/null; then
                pass "and their transcripts are BYTE-IDENTICAL ($(wc -l <"$run/modes-embedded.out") lines)"
            else
                diff "$run/modes-embedded.out" "$run/modes-local.out" | sed 's/^/    /' | head -12
                fail "embedded and local-service answered differently"
            fi
        else
            fail "the runs reported transports '$said_embedded' and '$said_local'; an identical diff would prove nothing"
        fi
    fi
fi

printf 'TIER socketmode\n'
if [ -S "$sock" ]; then
    # READ FROM THE FILESYSTEM, not from the library that asked for it.
    mode=$(stat -c '%a' "$sock" 2>/dev/null || stat -f '%OLp' "$sock" 2>/dev/null)
    if [ "$mode" = 600 ]; then
        pass "the socket was created owner-only (mode $mode, read from the filesystem)"
    else
        fail "the socket's mode is $mode, not 600"
    fi
    dmode=$(stat -c '%a' "$run" 2>/dev/null || stat -f '%OLp' "$run" 2>/dev/null)
    case "$dmode" in
        *[2367])  fail "the socket's directory is world-writable (mode $dmode)" ;;
        *)        pass "and its directory is not world-writable (mode $dmode)" ;;
    esac
    # WHAT THE PLATFORM GAVE, recorded rather than assumed (§9c). On POSIX the
    # kernel answers a uid; on Windows there is no uid at all and the pid is
    # reusable, so it is logged and never trusted as authorization. The
    # service writes which it got, so this is a measurement of the platform.
    if grep -q 'identified by uid' "$run/service.log"; then
        pass "peer identity here is a uid: $(grep -o 'identified by uid (pid [0-9]*, uid [0-9]*)' "$run/service.log" | head -1)"
    elif grep -q 'identified by pid' "$run/service.log"; then
        pass "peer identity here is a PID ONLY, which is reusable: authorization rests on the socket's ACL and, when it exists, §9b's application credential"
    else
        sed 's/^/    /' "$run/service.log" | head -6
        fail "the service recorded nothing about who called it"
    fi
else
    fail "there is no socket at $sock to read a mode from"
fi

printf 'TIER configured\n'
# ONE BINARY, THREE CONFIGURATIONS. The checksums are the control: a tier that
# rebuilt between the runs would have proved nothing about recompilation, which
# is the whole claim of §9a.
#
# The embedded run happens TWICE, against a store the modes tier already made,
# because a store that cannot be REOPENED is a service that cannot restart --
# and that was a real defect: the schema probe asked for a catalog table G-SQL
# does not have, inside a catch, so every open created the schema again and the
# second open refused with "there is already a table realm". This tier was the
# first thing in the suite to open one store twice.
before="$(cksum ./gbasic tests/identity/answers_test.bas)"
rc=0
timeout -k 5 60 ./gbasic tests/identity/answers_test.bas "$run/embedded.gbn" \
    >"$run/ans-reopen.out" 2>"$run/ans-reopen.err" || rc=$?
if [ "$rc" -eq 0 ]; then
    pass "a store the modes tier already made is REOPENED, not created again"
else
    sed 's/^/    /' "$run/ans-reopen.err" | head -4
    fail "an existing store could not be reopened, so a service could never restart"
fi
rc=0
timeout -k 5 60 ./gbasic tests/identity/answers_test.bas "$run/embedded.gbn" \
    >"$run/ans-embedded.out" 2>"$run/ans-embedded.err" || rc=$?
[ "$rc" -eq 0 ] || { sed 's/^/    /' "$run/ans-embedded.err" | head -4; fail "the embedded configuration"; }
rc=0
timeout -k 5 60 ./gbasic tests/identity/answers_test.bas "$run/local.gbn" \
    >"$run/ans-local.out" 2>"$run/ans-local.err" || rc=$?
[ "$rc" -eq 0 ] || { sed 's/^/    /' "$run/ans-local.err" | head -4; fail "the local configuration"; }
rc=0
timeout -k 5 60 ./gbasic tests/identity/answers_test.bas "$run/malformed.gbn" \
    >"$run/ans-bad.out" 2>"$run/ans-bad.err" || rc=$?
if [ "$rc" -eq 0 ]; then
    fail "a malformed configuration STARTED"
elif grep -qE 'line [0-9]+, column [0-9]+' "$run/ans-bad.err"; then
    pass "a malformed configuration is refused with its place: $(grep -o 'is not a readable configuration.*' "$run/ans-bad.err" | head -1 | cut -c1-110)"
else
    sed 's/^/    /' "$run/ans-bad.err" | head -4
    fail "a malformed configuration was refused, but without its line and column"
fi
after="$(cksum ./gbasic tests/identity/answers_test.bas)"
if [ "$before" != "$after" ]; then
    fail "./gbasic or the program changed between the three runs, so nothing was proved about recompilation"
elif diff -q "$run/ans-embedded.out" "$run/ans-local.out" >/dev/null; then
    e=$(sed -n 's/^transport: \([a-z]*\).*/\1/p' "$run/ans-embedded.err")
    l=$(sed -n 's/^transport: \([a-z]*\).*/\1/p' "$run/ans-local.err")
    if [ "$e" = embedded ] && [ "$l" = local ]; then
        pass "one unchanged binary and program answered identically in $e and $l mode"
    else
        fail "the two runs reported '$e' and '$l'; an identical answer would prove nothing"
    fi
else
    diff "$run/ans-embedded.out" "$run/ans-local.out" | sed 's/^/    /' | head -8
    fail "the same program answered differently under the two configurations"
fi

printf 'TIER nofallback\n'
# THE CONTROL FIRST, so the refusal below is not merely unconditional: with the
# service up, this same configuration starts.
rc=0
timeout -k 5 60 ./gbasic tests/identity/unreachable_test.bas "$run/local.gbn" \
    >"$run/reach.out" 2>&1 || rc=$?
if [ "$rc" -eq 0 ] && grep -q 'STARTED local' "$run/reach.out"; then
    pass "with the service up, the configured local authority starts"
else
    sed 's/^/    /' "$run/reach.out" | head -4
    fail "the control: the configured local authority would not start WITH a service running"
fi
stop_service
# A stop is an orderly one, and the listener takes its path with it.
if [ -e "$sock" ]; then
    fail "the socket outlived the service that made it"
else
    pass "SIGTERM stopped it in order and the socket path went with it"
fi
# Now the thing itself: a configuration naming a socket nobody is listening on,
# and a store path that must NOT exist afterwards.
python3 -I tests/identity/make_config.py "$work/prov" "$run/orphan.gbn" \
    local "$run/nobody.sock" "$run/must-not-exist" >/dev/null
rc=0
timeout -k 5 60 ./gbasic tests/identity/unreachable_test.bas "$run/orphan.gbn" \
    >"$run/orphan.out" 2>&1 || rc=$?
if [ "$rc" -eq 0 ]; then
    sed 's/^/    /' "$run/orphan.out" | head -4
    fail "an application STARTED against a local authority that is not running"
elif ! grep -q "$run/nobody.sock" "$run/orphan.out"; then
    sed 's/^/    /' "$run/orphan.out" | head -4
    fail "the refusal does not name the socket it could not reach"
elif ! grep -q 'not a reason to start an embedded one' "$run/orphan.out"; then
    sed 's/^/    /' "$run/orphan.out" | head -4
    fail "the refusal names the socket but not what it refuses to do instead"
else
    pass "it refuses by name: $(grep -o 'identity: the configured local authority.*' "$run/orphan.out" | head -1 | cut -c1-120)"
fi
# THE EVIDENCE. A fallback leaves a database behind; its absence is the only
# thing a fallback could not have avoided.
if [ -e "$run/must-not-exist" ]; then
    ls -la "$run/must-not-exist" | sed 's/^/    /' | head -5
    fail "a database exists at the configured store path, which is what a silent fallback leaves"
else
    pass "and no database exists at $run/must-not-exist -- nothing fell back"
fi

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
