#!/usr/bin/env bash
# GATE-LANE: serial -- the concurrency tier states four clients as a RATIO against its own single-client baseline, and propagation and failover time a revocation and a recovery from out here against stated bounds; under parallel load every one of those measures the machine instead. Measured: run in the parallel lane by accident on 2026-12-28 (this marker carried no reason, so run_all.sh read it as parallel), idle expiry took 8s where it takes 3s and the modes tier lost a race it wins alone.
# `identity`, `identity_authority` and `identity_store_gsql` -- G-Integrator's
# authority (docs/identity_1_1_design.md §3-§7, increment 2).
#
# THE LIBRARIES ARE JOBS KEPT APART, and §5 and §6 together are why they are not
# one file: the store driver writes every statement and makes no policy; the core
# holds the policy and the CLOCK; the key provider holds the key a factor's
# secret is sealed under, outside the database, and is the FIRST provider rather
# than the interface; and `identity`, the only one an application loads, holds
# none of it and names no table. A single file could satisfy §6's prose and none
# of its substance.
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
#   ACCOUNTS   registration, password sign-in and §15's automatic rehash, with
#              the uniform answer of §11 compared as serialize's BYTES, since a
#              check reading one field would pass while another differed.
#   RATELIMIT  both ceilings -- one per account, one per source, because either
#              alone locks somebody out -- the CORRECT password refused while
#              throttled, and a window waited out to show a throttled attempt
#              adds no rows.
#   UNIFORM    the same two answers compared as TIME, stated as a ratio in a
#              band, with the decoy verification cut out of a copy of the core
#              as the control.
#   FACTORS    TOTP enrollment in TWO calls (a factor that went live when its
#              secret was handed out would lock out everybody who failed to
#              finish), the code that confirmed an enrollment refused as a
#              replay, the session identifier rotated on the privilege change,
#              a live factor undisturbed by an enrollment in flight, and the
#              lockout that makes six digits enough.
#   REPLAY     §12's control for step 2: TWO PROCESSES, one store, ONE code
#              their parent computed, released together by a gate file --
#              exactly one must win. The sequential refusal in `factors` stays
#              green against read-compare-write; this does not. Control: with
#              `last_counter < :counter` cut out of the store's UPDATE, both
#              win.
#   RECOVERY   ten 128-bit codes, hashed individually and shown once; the whole
#              previous set invalidated by regeneration; every OTHER session
#              revoked and a notice recorded; and the rule Matthew settled on
#              2026-12-29 -- replacing a factor or a recovery set needs FRESH
#              PROOF of the factor, or recovery completed, because a recently
#              authenticated session is what having the password buys.
#   KEYS       §5's "encrypted at rest, which is itself a key, with its own
#              rotation". The interesting checks are the REFUSALS: a key file
#              others can read (assumed read, so refused and not repaired), a
#              version a sealed secret names and the file does not hold (never
#              minted -- a replacement key decrypts nothing), a backup from
#              BEFORE a rotation that therefore restores nothing, and a freshly
#              minted key beside sealed credentials, which REFUSES TO START.
#              The control for the last is a store holding nothing sealed.
#   CONSUMER   §13.2's single-site proof, RUN IN BOTH MODES: one site, one
#              authority, one realm -- a local account and an external identity
#              on the same person, the account page listing both (the local one
#              is IN that list, a local credential being a linked identity),
#              linking refused when the identity is already somebody else's,
#              the LAST way in refused for removal since that closes an account
#              by accident, sign-out per device and everywhere, and closure --
#              whose claim is not its counts but that the password no longer
#              signs anybody in afterwards. SINGLE SITE, NO BROKER: nothing in
#              the middle, no cross-site session, nobody else told who signed in.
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
#   CONCURRENCY four clients against one service, stated as a RATIO against the
#              single-client baseline with a floor of 0.5 -- never an absolute
#              figure, which is what run_profile's absolute bound cost a gate
#              for on 2026-12-25.
#   PROPAGATION two authorities over ONE store, each on its own socket: revoke
#              at A and time from OUT HERE until B denies. Control: with the
#              revocation check cut out, the same session is valid again.
#   FAILOVER   SIGKILL to the G-SQL owner -- found by asking the kernel who is
#              listening on the database's socket, not by guessing a process
#              name -- and §12's four assertions in §12's order: never a wrong
#              answer, a privileged verb denied, a public one still served,
#              recovery measured. The owner is KEPT gone (the directory made
#              unreadable) because G-SQL starts a new one on the next call, so
#              the window is otherwise one request; that makes this a
#              measurement of a storage outage rather than of a crash, which is
#              worth knowing when reading it.
#   VALGRIND   the store, the core and the crypto under it.
#
#   TRUST      §9b's application-credential rows, UNCOVERED FROM INCREMENT 2
#              UNTIL INCREMENT 4 STEP 2 and named as such in this header the
#              whole time, because there was no application identity to attach a
#              grant to. There is one now: an administrative verb from an
#              application that CAN reach the socket -- it is talking over it --
#              is refused without a credential, with the wrong credential, with
#              an expired one, and with a right credential but no grant; and it
#              works with the grant, and is refused again once that is revoked.
#              The control is that ordinary work needs none, since a gate that
#              made everything administrative would pass every row above and
#              break every application.
#
# AND THE OPERATOR'S BOOTSTRAP IS PART OF IT: the first application cannot be
# enrolled over the socket, which would need a credential that does not exist
# yet, so it is enrolled EMBEDDED by whoever owns the store -- which is who an
# operator is. Every local-mode administrative call in this suite goes through
# that credential and its grant from the `modes` tier onward.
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
# §12 asks that in the local-service run the application have NO ACCESS to the
# database directory at all. The application and the service run as the SAME
# uid here, so a mode bit cannot tell them apart: `chmod 000` on the store,
# which is how this tier did it until 2026-12-28, takes the directory away from
# the SERVICE too. Its already-open files keep working, which is why it passed
# when run alone -- but the moment a commit needs a NEW file in that directory
# the service fails, and under the gate's parallel load on 2026-12-28 it did:
# "the engine answered IO, and nothing was written". The denial has to apply to
# ONE PROCESS, so it is a mount and not a mode: the application runs with a
# mode-000 tmpfs over the store directory, which the service, outside that
# namespace, never sees. The store on disk is untouched, so nothing in here
# depends on which files G-SQL happened to have created by then.
sandbox_denying() {   # directory, then the command and its arguments
    local dir="$1"; shift
    bwrap --dev-bind / / --perms 0000 --tmpfs "$dir" "$@"
}

# The premise is the DOER's: whether a sandbox can really deny a read here, not
# whether bwrap is installed. The probe also checks the file survived outside,
# since a denial that emptied the directory would measure something else.
premise_sandbox() {
    if [ -z "${_premise_sandbox:-}" ]; then
        _premise_sandbox=no
        if command -v bwrap >/dev/null 2>&1; then
            _sandbox_probe="$(mktemp -d /tmp/gbid-probe.XXXXXX)"
            printf 'x' > "$_sandbox_probe/f"
            if ! sandbox_denying "$_sandbox_probe" /bin/cat "$_sandbox_probe/f" >/dev/null 2>&1; then
                [ "$(cat "$_sandbox_probe/f")" = x ] && _premise_sandbox=yes
            fi
            rm -rf "$_sandbox_probe"
        fi
    fi
    [ "$_premise_sandbox" = yes ]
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
       stdlib/accounts.bas stdlib/otp.bas stdlib/identity_keys_local.bas \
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

printf 'TIER accounts\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/accounts_test.bas "$run/accounts-db" \
    >"$run/accounts.out" 2>&1 || rc=$?
sed -n 's/^  \(ok\|FAIL\)  /    \1  /p' "$run/accounts.out" >/dev/null
checks=$(sed -n 's/^checks: //p' "$run/accounts.out")
failed=$(sed -n 's/^failed: //p' "$run/accounts.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/accounts.out" | sed 's/^/    /' | head -8
    fail "registration and password sign-in (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 30 ]; then
    # A FLOOR, because a fixture that stops early prints `failed: 0` too.
    fail "the accounts fixture made only ${checks:-0} checks; it makes at least 30"
else
    pass "registration, password sign-in, the uniform answer and §15's rehash: $checks checks"
    grep -E "THE UNIFORM ANSWER|SAME BYTES|REHASHED|NOT reset|NOT rewritten" "$run/accounts.out" \
        | sed 's/^ *//; s/^/    /'
fi

printf 'TIER ratelimit\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/ratelimit_test.bas "$run/ratelimit-db" \
    >"$run/ratelimit.out" 2>&1 || rc=$?
checks=$(sed -n 's/^checks: //p' "$run/ratelimit.out")
failed=$(sed -n 's/^failed: //p' "$run/ratelimit.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/ratelimit.out" | sed 's/^/    /' | head -8
    fail "per-attempt rate limiting (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 10 ]; then
    fail "the rate-limit fixture made only ${checks:-0} checks; it makes at least 10"
else
    pass "per-attempt rate limiting, both ceilings: $checks checks"
    grep -E "CORRECT password is refused|NO rows|signs in again|another source" "$run/ratelimit.out" \
        | sed 's/^ *//; s/^/    /'
fi

# ---------------------------------------------------------------- uniform
# §11 asks that an unknown account and a wrong password be indistinguishable.
# The `accounts` tier compares the two ANSWERS as bytes; this one compares the
# two TIMINGS, because an answer that takes a tenth of the time is an account
# oracle whatever it says. Stated as a RATIO with a band, never as a figure:
# the absolute cost is the machine's and a bound on it has no defence against
# load (run_profile's instance of that lesson cost a gate on 2026-12-25).
printf 'TIER uniform\n'
ratio_of() {   # path, db
    rm -rf "$2"
    GBASIC_PATH="$1" timeout -k 5 300 ./gbasic tests/identity/timing_test.bas "$2" 15 \
        >"$run/timing-$(basename "$2").out" 2>&1 || return 1
    sed -n 's/^ratio //p' "$run/timing-$(basename "$2").out"
}
real_ratio=$(ratio_of stdlib "$run/timing-db")
if [ -z "$real_ratio" ]; then
    sed 's/^/    /' "$run/timing-timing-db.out" | head -6
    fail "the timing fixture did not report a ratio"
else
    if awk -v r="$real_ratio" 'BEGIN { exit !(r > 0.5 && r < 2.0) }'; then
        pass "an unknown account costs the same as a wrong password: ratio $real_ratio (band 0.5-2.0)"
    else
        fail "an unknown account and a wrong password differ in TIME: ratio $real_ratio, outside 0.5-2.0"
    fi
    # THE CONTROL, and the reason the line above is evidence rather than a
    # number: with the decoy verification cut out of the core, an unknown
    # account is answered without hashing anything at all, and the same
    # measurement must then fall OUT of the band. Measured at 0.009 on
    # 2026-12-29 -- the unknown account answered 108 times faster, which is an
    # account-enumeration oracle readable with a stopwatch.
    if plant "$work/nodecoy" identity_authority.bas \
        'credential = _decoy(core)|return accounts.denied()' "decoy"; then
        bare=$(ratio_of "$work/nodecoy" "$run/timing-nodecoy-db")
        if [ -z "$bare" ]; then
            fail "the decoy control did not report a ratio"
        elif awk -v r="$bare" 'BEGIN { exit !(r > 0.5 && r < 2.0) }'; then
            fail "with the decoy REMOVED the ratio was still $bare, so this tier is not measuring the decoy"
        else
            pass "  and with the decoy cut out it is $bare, outside the band -- so the band is the decoy's doing"
        fi
    fi
fi

printf 'TIER factors\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/factors_test.bas "$run/factors-db" \
    >"$run/factors.out" 2>&1 || rc=$?
checks=$(sed -n 's/^checks: //p' "$run/factors.out")
failed=$(sed -n 's/^failed: //p' "$run/factors.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/factors.out" | sed 's/^/    /' | head -8
    sed 's/^/    /' "$run/factors.out" | grep -E 'runtime error' | head -3
    fail "TOTP enrollment and presentation (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 45 ]; then
    fail "the factors fixture made only ${checks:-0} checks; it makes at least 45"
else
    pass "TOTP enrollment, presentation and the replay refusal: $checks checks"
    grep -E "CANNOT THEN BE PRESENTED|IDENTIFIER CHANGED|OLD FACTOR STILL WORKS|THROTTLED|CORRECT CODE IS REFUSED" \
        "$run/factors.out" | sed 's/^ *//; s/^/    /'
fi

# ---------------------------------------------------------------- replay
# §12's own control for increment 3 step 2: "two concurrent presentations of the
# same TOTP code, one of which must lose." The fixture above refuses a code
# presented twice IN SEQUENCE, which the stored counter decides -- and that
# check stays green against the defect this tier exists to catch, which is the
# idiom read-compare-write. Correct in one process; in two, a whole presentation
# of the same code fits between the read and the write.
#
# So: two processes, one store, ONE code their parent computed, released
# together by a gate file. Everything expensive happens before the gate, so what
# follows it is the presentation alone.
printf 'TIER replay\n'
race() {   # libraries, db, tag, kind -- prints the two answers
    local path="$1" db="$2" tag="$3" kind="${4:-totp}"
    local st="$run/replay-$tag.json" gate="$run/replay-$tag.gate"
    local pa pb
    rm -rf "$db" "$db-keys" "$st" "$gate" "$run/replay-$tag-a.txt" "$run/replay-$tag-b.txt" \
           "$run/replay-$tag-a.txt.ready" "$run/replay-$tag-b.txt.ready"
    GBASIC_PATH="$path" timeout -k 5 120 ./gbasic tests/identity/replay_test.bas \
        setup "$db" "$st" "$kind" >"$run/replay-$tag-setup.out" 2>&1 || return 1
    GBASIC_PATH="$path" timeout -k 5 120 ./gbasic tests/identity/replay_test.bas \
        present "$db" "$st" a "$gate" "$run/replay-$tag-a.txt" \
        >"$run/replay-$tag-a.log" 2>&1 &
    pa=$!
    GBASIC_PATH="$path" timeout -k 5 120 ./gbasic tests/identity/replay_test.bas \
        present "$db" "$st" b "$gate" "$run/replay-$tag-b.txt" \
        >"$run/replay-$tag-b.log" 2>&1 &
    pb=$!
    # RELEASED ON A FACT, NOT A CLOCK. This was `sleep 2`, which cannot fail:
    # a child that had not reached its wait yet simply presented late, the two
    # presentations SERIALISED, and the loser was refused for the ordinary
    # sequential reason while the tier passed -- a control that quietly stops
    # being a race is worse than one that breaks, and this is the tier whose
    # whole purpose is to catch what a sequential test cannot. Each child now
    # writes its ready file immediately before it begins waiting.
    local ready=no i=0
    while [ "$i" -lt 600 ]; do
        if [ -s "$run/replay-$tag-a.txt.ready" ] && [ -s "$run/replay-$tag-b.txt.ready" ]; then
            ready=yes
            break
        fi
        sleep 0.1
        i=$((i + 1))
    done
    if [ "$ready" != yes ]; then
        # Said rather than released anyway: releasing the gate at a child that
        # is not there measures a sequence and reports a race.
        kill "$pa" "$pb" 2>/dev/null
        wait "$pa" 2>/dev/null
        wait "$pb" 2>/dev/null
        printf 'NOT-READY\n'
        return 1
    fi
    : > "$gate"
    wait "$pa"
    wait "$pb"
    printf '%s %s\n' "$(cat "$run/replay-$tag-a.txt" 2>/dev/null)" \
                     "$(cat "$run/replay-$tag-b.txt" 2>/dev/null)"
}
got=$(race stdlib "$run/replay-db" real)
case "$got" in
    "ok REPLAYED"|"REPLAYED ok")
        pass "two processes presented ONE code at once and exactly one won: $got"
        # AND THE COUNTER MOVED ONCE. Two winners would be caught above; a
        # counter left where it was would mean the winner was answered `ok`
        # without the write that earns it.
        timeout -k 5 60 env GBASIC_PATH=stdlib ./gbasic tests/identity/replay_test.bas \
            counter "$run/replay-db" "$run/replay-real.json" >"$run/replay-counter.out" 2>&1
        stored=$(sed -n 's/^counter: //p' "$run/replay-counter.out")
        wanted=$(sed -n 's/^wanted: //p' "$run/replay-counter.out")
        if [ -n "$stored" ] && [ "$stored" = "$wanted" ]; then
            pass "  and the stored counter is the code's own, so the win was the write: $stored"
        else
            fail "the counter after the race is [$stored], and the code's own is [$wanted]"
        fi
        ;;
    *)
        sed 's/^/    /' "$run/replay-real-a.log" "$run/replay-real-b.log" 2>/dev/null | head -8
        fail "two concurrent presentations of one code answered [$got]; exactly one must win"
        ;;
esac
# THE CONTROL, and the reason the line above is evidence rather than a race that
# happened to go that way: with `last_counter < :counter` cut out of the store's
# UPDATE, both processes write and BOTH are answered ok -- a code usable twice,
# by two people, which is the whole failure a second factor exists to prevent.
if plant "$work/nolock" identity_store_gsql.bas \
    'and last_counter < :counter|and last_counter >= 0' "conditional counter write"; then
    bare=$(race "$work/nolock" "$run/replay-nolock-db" nolock)
    if [ "$bare" = "ok ok" ]; then
        pass "  and with the condition cut out of that UPDATE BOTH won ($bare) -- so the condition is what decides it"
    else
        fail "with the condition removed the same race answered [$bare]; this tier is not measuring that write"
    fi
fi

# THE SAME DISCIPLINE FOR A RECOVERY CODE (Matthew, 2026-12-29). Two mechanisms,
# one shape: the winner is decided in the WHERE of an UPDATE and the row count is
# the decision. The loser may answer REPLAYED or NO_SESSION, and BOTH are losing:
# spending a recovery code revokes the principal's other sessions, which is the
# loser's, so whether it reaches the consume or finds its session already gone
# depends on where in its own call the revocation lands. What must never happen
# is two winners.
got=$(race stdlib "$run/recovery-race-db" rcrace recovery)
case "$got" in
    "ok REPLAYED"|"REPLAYED ok"|"ok NO_SESSION"|"NO_SESSION ok")
        pass "two processes presented ONE recovery code at once and exactly one spent it: $got"
        timeout -k 5 60 env GBASIC_PATH=stdlib ./gbasic tests/identity/replay_test.bas \
            counter "$run/recovery-race-db" "$run/replay-rcrace.json" >"$run/recovery-counter.out" 2>&1
        stored=$(sed -n 's/^counter: //p' "$run/recovery-counter.out")
        wanted=$(sed -n 's/^wanted: //p' "$run/recovery-counter.out")
        if [ -n "$stored" ] && [ "$stored" = "$wanted" ]; then
            pass "  and exactly one of the ten was spent: $stored left"
        else
            fail "after the recovery race [$stored] codes are unspent, and [$wanted] must be"
        fi
        ;;
    *)
        sed 's/^/    /' "$run/replay-rcrace-a.log" "$run/replay-rcrace-b.log" 2>/dev/null | head -8
        fail "two concurrent presentations of one recovery code answered [$got]; exactly one must win"
        ;;
esac
if plant "$work/nolock2" identity_store_gsql.bas \
    'where id = :id and consumed_at is null|where id = :id' "single-use consume"; then
    bare=$(race "$work/nolock2" "$run/recovery-nolock-db" rcnolock recovery)
    if [ "$bare" = "ok ok" ]; then
        pass "  and with the single-use condition cut out of that UPDATE BOTH spent it ($bare)"
    else
        fail "with the single-use condition removed the recovery race answered [$bare]; this tier is not measuring that write"
    fi
fi

printf 'TIER recovery\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/recovery_test.bas "$run/recovery-db" \
    >"$run/recovery.out" 2>&1 || rc=$?
checks=$(sed -n 's/^checks: //p' "$run/recovery.out")
failed=$(sed -n 's/^failed: //p' "$run/recovery.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/recovery.out" | sed 's/^/    /' | head -8
    grep -E 'runtime error' "$run/recovery.out" | sed 's/^/    /' | head -3
    fail "recovery codes (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 50 ]; then
    fail "the recovery fixture made only ${checks:-0} checks; it makes at least 50"
else
    pass "ten codes, hashed, shown once, spent once: $checks checks"
    grep -E "EVERY OTHER SESSION|OLD SET NO LONGER|AUTHORIZE DENIES IT|RESTRICTION IS LIFTED|NOTHING FOR A RESTRICTED ONE|STILL MAY NOT BE REPLACED|A REAL CODE IS REFUSED" \
        "$run/recovery.out" | sed 's/^ *//; s/^/    /'
fi

# ---------------------------------------------------------------- keys
# §5's row -- "TOTP secrets: encrypted at rest, which is itself a key, with its
# own rotation" -- settled by Matthew on 2026-12-29 and required before
# increment 3 is complete. The interesting checks are the REFUSALS: a key file
# others can read, a version a sealed secret names and the file does not hold,
# and a freshly minted key beside credentials that are already encrypted, which
# is the one way a key provider can quietly destroy data.
printf 'TIER keys\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/keys_test.bas "$run/keys-db" \
    >"$run/keys.out" 2>&1 || rc=$?
checks=$(sed -n 's/^checks: //p' "$run/keys.out")
failed=$(sed -n 's/^failed: //p' "$run/keys.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/keys.out" | sed 's/^/    /' | head -8
    grep -E 'runtime error' "$run/keys.out" | sed 's/^/    /' | head -3
    fail "keys at rest (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 22 ]; then
    fail "the keys fixture made only ${checks:-0} checks; it makes at least 22"
else
    pass "sealed secrets, rotation, backup and the refusals: $checks checks"
    grep -E "REFUSES TO START|RIGHT BACKUP RESTORED|STILL WORKS|owner-only|database backup" \
        "$run/keys.out" | sed 's/^ *//; s/^/    /'
fi
# AND THE KEY FILE IS READ FROM OUT HERE, not from the library that wrote it:
# the fixture asks `permissions`, which is the same process; this asks the
# filesystem from a different one, as the socketmode tier does for the socket.
key_file="$run/keys-db-keys/keys.json"
if [ -f "$key_file" ]; then
    mode=$(stat -c '%a' "$key_file" 2>/dev/null || stat -f '%Lp' "$key_file" 2>/dev/null)
    if [ "$mode" = "600" ]; then
        pass "  the key file's mode read from OUTSIDE the interpreter is $mode"
    else
        fail "the key file's mode is $mode, and a key other accounts can read is a key assumed read"
    fi
    if [ -d "$run/keys-db" ] && [ -f "$run/keys-db/keys.json" ]; then
        fail "a key file is inside the database directory, so a database backup carries the keys"
    else
        pass "  and no key file is inside the database directory"
    fi
    # INDEPENDENT VERIFICATION OF THE DACL, on the platform where the DACL is
    # the protection and the mode is not (Matthew, 2026-12-29).
    #
    # RUN ON WINDOWS 2026-12-30 (the win11 VM, gBASIC 0.12.0, which postdates the
    # runtime's DACL work): the provider wrote its key file and Get-Acl answered
    # `OWNERONLY 1 rule(s)` -- inheritance blocked, one rule, the owner's --
    # while `permissions` on that same file answered 0666, which is exactly the
    # defect the platform branch exists to avoid. PowerShell is
    # the SUITE's dependency and never the library's -- `identity_keys_local`
    # names no external program -- and the point is that the protection is
    # checked by something other than the code that applied it. Gated on the
    # PLATFORM and not merely on a `pwsh` being installed: PowerShell on Linux
    # has no DACLs to report, so asking it here would measure its absence.
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*|Windows*)
            if command -v powershell.exe >/dev/null 2>&1; then
                powershell.exe -NoProfile -ExecutionPolicy Bypass \
                    -File tests/identity/key_acl.ps1 "$key_file" >"$run/key-acl.out" 2>&1
                acl_rc=$?
                acl_out="$(cat "$run/key-acl.out")"
                if [ "$acl_rc" -eq 0 ]; then
                    pass "  and Get-Acl agrees the DACL is protected and owner-only: $acl_out"
                else
                    fail "the key file's DACL is not owner-only: $acl_out"
                fi
            else
                fail "on Windows the key file's protection IS the DACL and there is no powershell.exe here to read it: IT WAS NOT MEASURED"
            fi
            ;;
        *)
            # NOT A SKIP OF SOMETHING OPTIONAL: on this platform the mode above
            # IS the protection, and the DACL is Windows's half. Said rather
            # than left silent, as `socketmode` says what the platform gave it.
            pass "  (the DACL half is Windows's; on this platform the mode above is the control, and NO ACL WAS INSPECTED)"
            ;;
    esac
else
    fail "no key file was made at $key_file"
fi

# ---------------------------------------------------------------- organization
# THE NATIVE ORGANIZATION PROOF (§12 increment 4, Draft 0.2 §13.1): a tenant, a
# local user, a native service and scoped access, with NO Google, NO GitHub and
# NO GCorp anywhere in the run. The fixture asserts that no provider is even
# configured, since a fixture that merely declined to use one would prove
# nothing.
printf 'TIER organization\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/organization_test.bas "$run/org-db" \
    >"$run/org.out" 2>&1 || rc=$?
checks=$(sed -n 's/^checks: //p' "$run/org.out")
failed=$(sed -n 's/^failed: //p' "$run/org.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/org.out" | sed 's/^/    /' | head -8
    grep -E 'runtime error' "$run/org.out" | sed 's/^/    /' | head -3
    fail "the native organization proof (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 28 ]; then
    fail "the organization fixture made only ${checks:-0} checks; it makes at least 28"
else
    pass "a tenant, local people, a native service and scoped access: $checks checks"
    grep -E "TENANT CANNOT LIVE IN A CONSUMER REALM|does not know cannot be made|ONCE GRANTED|AND NOT ANOTHER ONE|removed from the tenant|not even available" \
        "$run/org.out" | sed 's/^ *//; s/^/    /'
fi
# THE CONTROL, and the reason the tier is evidence rather than a green fixture:
# §1's invariant is that identity is not membership, so a principal who belongs
# to nothing -- or who was removed from the tenant -- must be denied on that
# ground alone, whatever grants they hold. The perturbation PLANTS a membership
# where the lookup found none, so the grants decide by themselves and the
# fixture must then fail ON THAT CHECK.
#
# The first attempt at this control simply cut the denial out, and the perturbed
# run died of a runtime error instead -- `m` was then `nothing` and the next line
# read a field off it. That proved the check EXISTS, not that it decides, and a
# control that cannot tell those apart is the thing this suite exists not to do.
if plant "$work/nomember" identity_authority.bas \
    'if is_nothing(m) then|m = { role: "planted", added_at: now() }\n        if false then' \
    "membership check"; then
    rm -rf "$run/org-nomember-db" "$run/org-nomember-db-keys"
    GBASIC_PATH="$work/nomember" timeout -k 5 300 ./gbasic \
        tests/identity/organization_test.bas "$run/org-nomember-db" \
        >"$run/org-nomember.out" 2>&1
    if grep -qE '^ *FAIL +removed from the tenant' "$run/org-nomember.out"; then
        pass "  and with a membership PLANTED where the lookup found none, the proof fails on exactly that check"
    else
        grep -E '^ *FAIL|runtime error' "$run/org-nomember.out" | sed 's/^/    /' | head -4
        fail "the membership control did not fail on the removal check, so the tier is measuring grants and calling it membership"
    fi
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
# The embedded run needs no application credential -- there the calling
# application IS the process (§9b) -- but it is PASSED the same arguments so the
# two transcripts stay byte-identical. Embedded ignores them entirely.
timeout -k 5 120 ./gbasic tests/identity/modes_test.bas "$work/prov" "$run/embedded.gbn" \
    none none >"$run/modes-embedded.out" 2>"$run/modes-embedded.err" || rc=$?
if [ "$rc" -ne 0 ]; then
    sed 's/^/    /' "$run/modes-embedded.err" | head -6
    fail "the embedded run of the modes fixture exited $rc"
elif ! start_service "$run/local.gbn" "$run/ready.txt"; then
    fail "the authority would not start as a service"
else
    service_a_pid="$service_pid"
    pass "the authority is serving $(cat "$run/ready.txt")"
    # THE OPERATOR'S BOOTSTRAP (§9b, increment 4 step 2). Administrative verbs
    # over the socket now need an administrative grant on the calling
    # application, and the first application cannot be enrolled over the socket
    # -- that would need a credential that does not exist yet. So it is enrolled
    # EMBEDDED, by whoever owns the store, which is who an operator is. Every
    # local-mode administrative call in this suite goes through the credential
    # and the grant from here on, which is §9b exercised rather than described.
    timeout -k 5 60 ./gbasic tests/identity/bootstrap_test.bas "$run/service-db" \
        site another-realm tedderland >"$run/bootstrap.out" 2>&1
    app_id=$(sed -n 's/^APPLICATION //p' "$run/bootstrap.out")
    app_secret=$(sed -n 's/^SECRET //p' "$run/bootstrap.out")
    if [ -z "$app_id" ] || [ -z "$app_secret" ]; then
        sed 's/^/    /' "$run/bootstrap.out" | head -6
        fail "the operator bootstrap enrolled no application, so no local administrative call can be made"
    else
        pass "  and an application is enrolled for the administrative calls (§9b)"
    fi
    # §12: "in the local-service run the application has NO ACCESS to the
    # database directory at all." Taken away here rather than asserted in
    # prose, with the control immediately below: the same configuration run
    # EMBEDDED against an unreadable store must fail, or this proves nothing.
    shut=no
    if premise_sandbox; then
        shut=yes
    else
        pass "SKIP (no sandbox can deny one process a directory here: the application's lack of access to the store was NOT measured)"
    fi
    rc=0
    if [ "$shut" = yes ]; then
        sandbox_denying "$run/service-db" \
            timeout -k 5 120 ./gbasic tests/identity/modes_test.bas "$work/prov" "$run/local.gbn" \
            "$app_id" "$app_secret" \
            >"$run/modes-local.out" 2>"$run/modes-local.err" || rc=$?
    else
        timeout -k 5 120 ./gbasic tests/identity/modes_test.bas "$work/prov" "$run/local.gbn" \
            "$app_id" "$app_secret" \
            >"$run/modes-local.out" 2>"$run/modes-local.err" || rc=$?
    fi
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$run/modes-local.err" | head -6
        sed 's/^/    /' "$run/service.log" | head -6
        fail "the local-service run of the modes fixture exited $rc"
    else
        if [ "$shut" = yes ]; then
            pass "it signed a person in with the store directory taken away from it entirely, which it could not open"
            # THE CONTROL FOR THAT, and the reason the line above is evidence:
            # the same fixture under the SAME denial against the EMBEDDED
            # configuration, whose store the application must open itself, has
            # to fail. Were the mount not what kept the other one out, this
            # would sign a person in too.
            crc=0
            sandbox_denying "$run/embedded-db" \
                timeout -k 5 60 ./gbasic tests/identity/modes_test.bas "$work/prov" \
                "$run/embedded.gbn" none none >"$run/modes-control.out" 2>&1 || crc=$?
            if [ "$crc" -eq 0 ]; then
                fail "an EMBEDDED application opened a store it had no access to, so the denial is not what kept the other one out"
            else
                # Named by its own code rather than by a sentence: the grep
                # here looked for 'Permission denied' until 2026-12-28 and NEVER
                # matched, so this row printed its fallback word and read like
                # evidence. G-SQL answers an unreachable directory NO_OWNER
                # ("the engine answered IO"), which is also how it answers mode
                # 000 -- measured side by side -- and is distinct from the
                # NOT_FOUND an absent database gets.
                pass "and embedded under the same denial fails, as it must: $(grep -o '\[[A-Z_]*\]' "$run/modes-control.out" | head -1 || echo 'refused')"
            fi
        fi
        # THE CONTROL THE WHOLE TIER TURNS ON. Two embedded runs would also
        # diff clean, so each fixture states its transport on standard error
        # and both are read back here.
        said_embedded=$(sed -n 's/^transport: \([a-z]*\).*/\1/p' "$run/modes-embedded.err")
        said_local=$(sed -n 's/^transport: \([a-z]*\).*/\1/p' "$run/modes-local.err")
        if [ "$said_embedded" = embedded ] && [ "$said_local" = local ]; then
            pass "the two runs really were different modes: $said_embedded, then $said_local"
            # AND §9b's CLAIM, from those same two runs: a credential is
            # required over the socket and not embedded. It is the one
            # capability that MUST differ by mode, which is why it is read from
            # here rather than from the diffed transcript -- putting it in the
            # transcript made the two runs differ and this tier say so, which
            # was the tier working rather than a defect.
            emb_cred=$(sed -n 's/^application credential required: //p' "$run/modes-embedded.err")
            loc_cred=$(sed -n 's/^application credential required: //p' "$run/modes-local.err")
            if [ "$emb_cred" = "false" ] && [ "$loc_cred" = "true" ]; then
                pass "  and §9b holds in both: a credential embedded=$emb_cred, over the socket=$loc_cred"
            else
                fail "§9b's credential requirement reads embedded=[$emb_cred] local=[$loc_cred]; it must be false and true"
            fi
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

# A SECOND AUTHORITY OVER THE SAME STORE, and an embedded view of it. §12's
# propagation tier is about two processes disagreeing or not, so there have to
# be two; `shared.gbn` is the same store reached embedded, which is how a
# perturbed library gets a look at it without a third service.
sock_b="$run/authority-b.sock"
python3 -I tests/identity/make_config.py "$work/prov" "$run/local-b.gbn" \
    local "$sock_b" "$run/service-db" >/dev/null
python3 -I tests/identity/make_config.py "$work/prov" "$run/shared.gbn" \
    embedded "" "$run/service-db" >/dev/null

# ---------------------------------------------------------------- trust
# §9b's table, the rows this suite has been naming as UNCOVERED since increment
# 2 because there was no application identity to attach a grant to. There is one
# now (increment 4 step 2), so the claim can be measured: an application that can
# REACH the socket -- and this one is talking over it -- may still only do an
# administrative thing if its own identity carries that grant.
#
# The service started by the `modes` tier is still running here, which is why
# this tier sits between them.
printf 'TIER trust\n'
rc=0
timeout -k 5 300 ./gbasic tests/identity/trust_test.bas \
    "$run/local.gbn" "$run/service-db" >"$run/trust.out" 2>&1 || rc=$?
checks=$(sed -n 's/^checks: //p' "$run/trust.out")
failed=$(sed -n 's/^failed: //p' "$run/trust.out")
if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
    grep -E "^ *FAIL" "$run/trust.out" | sed 's/^/    /' | head -8
    grep -E 'runtime error' "$run/trust.out" | sed 's/^/    /' | head -3
    fail "§9b's application-credential rows (exit $rc, $failed failed)"
elif [ "${checks:-0}" -lt 14 ]; then
    fail "the trust fixture made only ${checks:-0} checks; it makes at least 14"
else
    pass "an application credential, its grant, and reachability that is not authority: $checks checks"
    grep -E "over the socket it is REQUIRED|UNGRANTED OPERATION|expired application|revoked, the same call|still sign in over this socket" \
        "$run/trust.out" | sed 's/^ *//; s/^/    /'
fi

# ---------------------------------------------------------------- consumer
# THE SINGLE-SITE CONSUMER PROOF (§12 increment 5, Draft 0.2 §13.2): one site,
# one authority, one realm -- a local account and an external identity on the
# same person, the account page listing both, sign-out per device and
# everywhere, and closure. SINGLE SITE, NO BROKER: no accounts.tedderland.com in
# the middle, no cross-site session, nobody else told who signed in.
#
# RUN IN BOTH MODES, which §13.2 asks for by name: embedded against a store of
# its own, and over the socket against the service the `modes` tier started --
# where the external exchange happens INSIDE the service, which is §10's whole
# point.
printf 'TIER consumer\n'
consumer_ok=yes
for consumer_mode in embedded local; do
    rc=0
    if [ "$consumer_mode" = embedded ]; then
        rm -rf "$run/consumer-db" "$run/consumer-db-keys"
        timeout -k 5 300 ./gbasic tests/identity/consumer_test.bas "$work/prov" \
            embedded "$run/consumer-db" none none \
            >"$run/consumer-embedded.out" 2>&1 || rc=$?
        out="$run/consumer-embedded.out"
    else
        timeout -k 5 300 ./gbasic tests/identity/consumer_test.bas "$work/prov" \
            local "$run/local.gbn" "$app_id" "$app_secret" \
            >"$run/consumer-local.out" 2>&1 || rc=$?
        out="$run/consumer-local.out"
    fi
    checks=$(sed -n 's/^checks: //p' "$out")
    failed=$(sed -n 's/^failed: //p' "$out")
    if [ "$rc" -ne 0 ] || [ "${failed:-1}" != "0" ]; then
        grep -E "^ *FAIL" "$out" | sed 's/^/    /' | head -6
        grep -E 'runtime error' "$out" | sed 's/^/    /' | head -2
        fail "the consumer proof in $consumer_mode mode (exit $rc, $failed failed)"
        consumer_ok=no
    elif [ "${checks:-0}" -lt 26 ]; then
        fail "the consumer proof made only ${checks:-0} checks in $consumer_mode mode; it makes at least 26"
        consumer_ok=no
    else
        pass "a local account and an external one, one page, sign-out, closure -- $consumer_mode: $checks checks"
    fi
done
if [ "$consumer_ok" = yes ]; then
    grep -E "THE LAST ONE CANNOT|already somebody's|PASSWORD NO LONGER" \
        "$run/consumer-local.out" | sed 's/^ *//; s/^/    /'
fi

printf 'TIER concurrency\n'
# TWO SESSIONS: a live one and a revoked one. Every pass asks about both,
# because §12 orders the failover assertions "never a wrong answer" FIRST and a
# tier that only ever asks about a good session cannot discover that pressure
# turned a revoked one into a valid one.
rc=0
timeout -k 5 120 ./gbasic tests/identity/setup_test.bas "$work/prov" "$run/local.gbn" \
    "$app_id" "$app_secret" \
    >"$run/setup.out" 2>&1 || rc=$?
live=$(sed -n 's/^LIVE //p' "$run/setup.out")
revoked=$(sed -n 's/^REVOKED //p' "$run/setup.out")
if [ "$rc" -ne 0 ] || [ -z "$live" ] || [ -z "$revoked" ]; then
    sed 's/^/    /' "$run/setup.out" | head -6
    fail "two sessions could not be made over the service's store"
else
    pass "a live session and a revoked one, both minted by the authority"
    # LONG ENOUGH TO MEASURE. At 250 passes the baseline was 0.079s and
    # process startup dominated it, which is no measurement of a service.
    passes=2000
    # THE BASELINE, from outside: one client.
    t0=$(date +%s.%N)
    rc=0
    timeout -k 5 180 ./gbasic tests/identity/pressure_test.bas "$run/local.gbn" \
        "$live" "$revoked" "$passes" >"$run/press-1.out" 2>&1 || rc=$?
    t1=$(date +%s.%N)
    base=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.3f", b - a }')
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$run/press-1.out" | head -6
        fail "the single-client baseline exited $rc"
    else
        pass "baseline: $passes passes in ${base}s, p99 $(sed -n 's/^p99_seconds: //p' "$run/press-1.out")s a pass"
        # FOUR AT ONCE. One process answers them all, so the honest claim is
        # that concurrency does not COLLAPSE throughput -- a ratio against the
        # baseline, never an absolute figure, which is the lesson run_profile's
        # absolute bound cost a gate for on 2026-12-25.
        workers=4
        t0=$(date +%s.%N)
        wpids=""
        for w in $(seq 1 $workers); do
            timeout -k 5 300 ./gbasic tests/identity/pressure_test.bas "$run/local.gbn" \
                "$live" "$revoked" "$passes" >"$run/press-c$w.out" 2>&1 &
            wpids="$wpids $!"
        done
        wrc=0
        for wp in $wpids; do wait "$wp" || wrc=$?; done
        t1=$(date +%s.%N)
        conc=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.3f", b - a }')
        if [ "$wrc" -ne 0 ]; then
            for w in $(seq 1 $workers); do grep -h FAIL "$run/press-c$w.out" | sed 's/^/    /'; done
            fail "a client under concurrency exited $wrc"
        else
            bad=0
            for w in $(seq 1 $workers); do
                [ "$(sed -n 's/^validated: //p' "$run/press-c$w.out")" = "$passes" ] || bad=$((bad + 1))
            done
            if [ "$bad" -ne 0 ]; then
                fail "$bad of $workers clients did not validate every pass"
            else
                ratio=$(awk -v b="$base" -v c="$conc" -v w="$workers" \
                    'BEGIN { if (c <= 0) { print "0"; exit } printf "%.2f", (w * b) / c }')
                # A FLOOR, stated: four clients must together get at least half
                # the throughput one gets. Below that the service is
                # serializing badly -- which is exactly what a `data` handler
                # that answered one request per event would do.
                if awk -v r="$ratio" 'BEGIN { exit !(r >= 0.5) }'; then
                    pass "$workers clients at once: ${conc}s for ${workers}x the work, throughput ${ratio}x the single-client baseline (floor 0.5)"
                else
                    fail "concurrency collapsed throughput to ${ratio}x the baseline (floor 0.5): ${base}s for one client, ${conc}s for $workers"
                fi
            fi
        fi
    fi
fi

printf 'TIER propagation\n'
if [ -z "${live:-}" ]; then
    fail "SKIP: no session to revoke, so propagation was not measured"
elif ! start_service "$run/local-b.gbn" "$run/ready-b.txt"; then
    fail "a second authority would not start over the same store"
else
    service_b_pid="$service_pid"
    # `start_service` overwrote the pid it tracks; the first service is still
    # running and is still the one `stop_service` must end, so put it back.
    service_pid="${service_a_pid:-}"
    pass "a second authority is serving $(cat "$run/ready-b.txt") over the SAME store"
    rc=0
    timeout -k 5 60 ./gbasic tests/identity/setup_test.bas "$work/prov" "$run/local-b.gbn" \
        "$app_id" "$app_secret" \
        >"$run/setup-b.out" 2>&1 || rc=$?
    live2=$(sed -n 's/^LIVE //p' "$run/setup-b.out")
    if [ -z "$live2" ]; then
        sed 's/^/    /' "$run/setup-b.out" | head -5
        fail "the second authority could not sign anybody in"
    else
        # It is ONE store: a session minted at B is known at A.
        seen=$(timeout -k 5 60 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" validate "$live2" 2>&1)
        case "$seen" in
            VALID*) pass "a session minted at B validates at A, so it is one store and not two" ;;
            *)      fail "a session minted at B is $seen at A -- the two are not sharing a store" ;;
        esac
        # REVOKE AT A, and time from OUT HERE until B denies.
        t0=$(date +%s.%N)
        revoked_at=$(timeout -k 5 60 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" revoke "$live2" 2>&1)
        denied=""
        for _ in $(seq 1 50); do
            a=$(timeout -k 5 30 ./gbasic tests/identity/ask_test.bas "$run/local-b.gbn" validate "$live2" 2>&1)
            case "$a" in
                DENIED*) denied=yes; break ;;
            esac
            sleep 0.1
        done
        t1=$(date +%s.%N)
        took=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.2f", b - a }')
        if [ "$denied" != yes ]; then
            fail "B still validated a session A revoked ($revoked_at), after ${took}s"
        elif awk -v t="$took" 'BEGIN { exit !(t <= 10) }'; then
            pass "revoked at A, denied at B in ${took}s (bound: 10s, which is the suite's own, stated here and nowhere else)"
        else
            fail "B took ${took}s to deny what A revoked; the bound this suite states is 10s"
        fi
        # THE CONTROL. With the revocation check cut out, the same sequence
        # must stop working: a library that ignores `revoked_at` keeps
        # answering, which is how we know the pass above was that check.
        if plant "$work/norevoke" identity_authority.bas \
                'if not is_nothing(s.revoked_at) then|if false then' \
                "revocation check"; then
            a=$(GBASIC_PATH="$work/norevoke" timeout -k 5 60 ./gbasic \
                tests/identity/ask_test.bas "$run/shared.gbn" validate "$live2" 2>&1)
            case "$a" in
                VALID*) pass "with the revocation check removed, the same revoked session is VALID again -- so the tier measures that check" ;;
                *)      printf '    %s\n' "$a"; fail "removing the revocation check changed nothing, so propagation proves nothing" ;;
            esac
        fi
    fi
    kill -TERM "$service_b_pid" 2>/dev/null
    wait "$service_b_pid" 2>/dev/null
    if [ -e "$sock_b" ]; then
        fail "the second authority's socket outlived it"
    else
        pass "and it stopped in order, taking its own socket with it"
    fi
fi

printf 'TIER failover\n'
# THE G-SQL OWNER, found by asking the kernel who is listening on the
# database's own socket rather than by guessing at a process name. §12 asks
# that this build on G-SQL's lease and lost-owner machinery rather than
# inventing a second one, and this is that machinery being used.
owner=""
if command -v ss >/dev/null 2>&1; then
    owner=$(ss -xlp 2>/dev/null | grep -F "$run/service-db/" | sed -n 's/.*pid=\([0-9]*\).*/\1/p' | head -1)
fi
if [ -z "${live:-}" ]; then
    fail "SKIP: no session, so failover was not measured"
elif [ -z "$owner" ]; then
    pass "SKIP (the G-SQL owner's pid could not be read from \`ss -xlp\`: FAILOVER WAS NOT MEASURED)"
else
    pass "the store's G-SQL owner is pid $owner"
    before=$(timeout -k 5 30 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" capabilities 2>&1)
    case "$before" in
        ANSWERED*) pass "  before: capabilities answers ($before)" ;;
        *) fail "  before: capabilities did not answer ($before)" ;;
    esac
    kill -9 "$owner" 2>/dev/null
    # AND KEPT GONE, deliberately: G-SQL starts a new owner on the next call,
    # so "while the owner is gone" is otherwise a window of one request and
    # §12's middle two assertions have nothing to be asserted about. With the
    # directory unreadable no new owner can start, which is the state a real
    # storage outage leaves.
    kept=no
    if premise_mode_bits; then
        chmod 000 "$run/service-db" 2>/dev/null && kept=yes
    fi
    # 1. NEVER A WRONG ANSWER. This is first in §12's order and first here.
    v=$(timeout -k 5 60 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" validate "$revoked" 2>&1)
    case "$v" in
        VALID*) fail "  a REVOKED session validated while the storage was gone -- the one outcome that must never happen" ;;
        *)      pass "  a revoked session is not validated with the storage gone ($v)" ;;
    esac
    v=$(timeout -k 5 60 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" validate "$live" 2>&1)
    case "$v" in
        "REFUSED STORAGE") pass "  and a live session is REFUSED by name, not denied: a storage failure read as \`nothing\` would sign people out for a disk" ;;
        DENIED*)           fail "  a live session came back DENIED with the storage gone, which is indistinguishable from 'no such session'" ;;
        VALID*)            [ "$kept" = yes ] && fail "  a validate answered although the storage was unreachable" || pass "  (the owner restarted before the question arrived; the directory could not be shut)" ;;
        *)                 fail "  a live session answered '$v' with the storage gone" ;;
    esac
    # 2. A PRIVILEGED REQUEST DENIED, 3. A PUBLIC ONE STILL SERVED.
    if [ "$kept" = yes ]; then
        a=$(timeout -k 5 60 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" administer "another-realm" \
            "$app_id" "$app_secret" 2>&1)
        case "$a" in
            REFUSED*) pass "  an administrative verb is refused while the storage is gone ($a)" ;;
            *)        fail "  an administrative verb answered '$a' with no storage" ;;
        esac
        a=$(timeout -k 5 30 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" capabilities 2>&1)
        case "$a" in
            ANSWERED*) pass "  while capabilities, the row refused NEVER, still answers ($a)" ;;
            *)         fail "  capabilities stopped answering with the storage gone ($a); it needs none" ;;
        esac
        chmod 700 "$run/service-db" 2>/dev/null
    else
        pass "  SKIP (chmod does not govern reads here: the denied-while-gone rows were NOT measured)"
    fi
    # 4. RECOVERY, TIMED FROM OUT HERE.
    t0=$(date +%s.%N)
    back=""
    for _ in $(seq 1 60); do
        a=$(timeout -k 5 30 ./gbasic tests/identity/ask_test.bas "$run/local.gbn" validate "$live" 2>&1)
        case "$a" in
            VALID*) back=yes; break ;;
        esac
        sleep 0.2
    done
    t1=$(date +%s.%N)
    took=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.2f", b - a }')
    if [ "$back" = yes ]; then
        pass "  recovered in ${took}s: a new owner started on the next call, and the same session validates again"
    else
        fail "  the authority never recovered after ${took}s"
    fi
    # AND THE WHOLE RUN AGAIN UNDER PRESSURE, so the invariant is held over
    # many passes rather than one: a revoked session that validated once in
    # 2000 passes ends the fixture at once.
    rc=0
    timeout -k 5 180 ./gbasic tests/identity/pressure_test.bas "$run/local.gbn" \
        "$live" "$revoked" 2000 survive >"$run/press-after.out" 2>&1 || rc=$?
    if [ "$rc" -eq 0 ]; then
        pass "  and 2000 further passes after recovery: $(sed -n 's/^validated: //p' "$run/press-after.out") validated, $(sed -n 's/^storage_refusals: //p' "$run/press-after.out") storage refusals, no revoked session ever validated"
    else
        grep FAIL "$run/press-after.out" | sed 's/^/    /' | head -4
        fail "  the pressure run after recovery exited $rc"
    fi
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
