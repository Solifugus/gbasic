#!/usr/bin/env bash
# `oidc` -- the OAuth 2.0 / OpenID Connect CLIENT's protocol (stdlib/oidc.bas,
# docs/identity_1_1_design.md increment 1). G-Integrator 1.1.
#
# WHY THE FIXTURES BUILD THEIR OWN TOKENS rather than talking to a provider: a
# live issuer only ever hands a verifier VALID tokens, and this library exists
# for the invalid ones. Every attack below -- an algorithm the verifier did not
# choose, a token for somebody else, a replayed nonce, an ACCESS token where an
# ID token belongs -- is produced deliberately and refused BY NAME. A refusal
# suite that cannot generate what it refuses has measured nothing.
#
# AND EVERY TIER HERE HAS SOMETHING OUTSIDE IT TO ANSWER TO. PKCE is held to RFC
# 7636 Appendix B's published vector; the tokens of the oracle tier are signed
# by python3's `cryptography` and independently judged by PyJWT; the
# percent-encoder, which gBASIC has no builtin for, is held to Python's
# urllib.parse.quote over 232 samples. Where PyJWT and an OIDC client must
# legitimately differ -- `nonce` and `azp` are OpenID Connect's, not JWT's --
# the case prints the difference instead of hiding it.
#
# Tiers:
#   VECTORS    RFC 7636 Appendix B's own verifier and challenge, and that a
#              generated pair is self-consistent at the length §4.1 asks for.
#   VALIDATION a correctly signed token is accepted -- the control without
#              which "refuses everything" would pass the next tier.
#   REFUSALS   twelve, each beside the valid token it differs from by one
#              field, and each matched on the WORDS of its own message so a
#              refusal for the wrong reason fails.
#   ORACLE     a python3 fixture issuer: a discovery document, a four-key JWKS
#              and twenty real signatures (RSA and all three EC curves), each
#              verdict matched against PyJWT's own.
#   URL        the authorization request, encoded against Python's quote.
#   FLOW       the login transaction: §8's browser binding, replay, and §10's
#              boundary -- the secret belongs to the exchange and nowhere else.
#   CONTROLS   the two perturbations that make the above fail on purpose: the
#              binding check cut out (§8's control -- cases 2 and 3 must then
#              COMPLETE), and the client secret planted into the authorization
#              URL (the boundary's -- it must then be FOUND).
#   VALGRIND   the crypto path: sha256, rsa_verify, ecdsa_verify, base64url.
#
# Not here, and deliberately: fetching the discovery document, the JWKS and the
# token endpoint touches the network and belongs to the AUTHORITY (design §10),
# which is increment 2 -- a loopback server here would exercise `webclient`
# rather than this library. The documents are therefore produced by the fixture
# issuer and read from disk; what is measured is the judging, which is all this
# library does. The application-facing half of the boundary tier -- an
# application process that cannot reach the secret at all -- lands with
# increment 2's `modes` tier, where there is a process to keep it from.
. "$(dirname "$0")/portable.sh"
set -euo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
. tests/build_has.sh
if ! build_has crypto; then
    printf 'SKIP tests/run_oidc.sh (this build has no libcrypto, which RSA, ECDSA and SHA-256 need)\n'
    exit 0
fi
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

# Every fixture is run with its output REDIRECTED AND ITS STATUS TAKEN ON THE
# NEXT LINE, never through a pipe: a filter between a command and its verdict
# is how four measurements were lost on 2026-12-25 (CLAUDE.md, "Capture the
# verdict before you shape the output").
run_fixture() {   # name, floor, out-file, fixture, args...
    local what="$1" floor="$2" out="$3"; shift 3
    local rc=0
    timeout -k 5 300 ./gbasic "$@" >"$out" 2>"$out.err" || rc=$?
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$out.err" | head -5
        grep FAIL "$out" | sed 's/^/    /' | head -8 || true
        fail "$what: $* exited $rc"
        return 1
    fi
    local checks
    checks=$(sed -n 's/^checks: //p' "$out")
    # A FLOOR, so a fixture that silently stops early fails rather than passes.
    if [ "${checks:-0}" -lt "$floor" ]; then
        fail "$what: only ${checks:-0} checks ran; at least $floor are expected"
        return 1
    fi
    pass "$what: $checks checks"
    return 0
}

printf 'TIER vectors, validation, refusals\n'
if run_fixture "the twelve refusals and their valid neighbours" 17 \
        "$work/validate.out" tests/oidc/validate_test.bas; then
    grep -E '^  (ok|FAIL)' "$work/validate.out" | head -4 | sed 's/^/  /' || true
fi

printf 'TIER oracle\n'
if ! command -v python3 >/dev/null 2>&1; then
    pass "SKIP (no python3: nothing was measured against an independent issuer or client)"
elif ! python3 -I -c 'import jwt, cryptography' >/dev/null 2>&1; then
    pass "SKIP (python3 has no PyJWT or cryptography: no independent verdict was taken)"
else
    rc=0
    python3 -I tests/oidc/issuer.py "$work/oracle" >"$work/issuer.out" 2>&1 || rc=$?
    if [ "$rc" -ne 0 ]; then
        sed 's/^/    /' "$work/issuer.out" | head -8
        fail "the fixture issuer and PyJWT disagree about tokens the issuer itself built"
    else
        sed 's/^/  /' "$work/issuer.out"
        if run_fixture "every token judged, and PyJWT agreed" 31 \
                "$work/oracle.out" tests/oidc/oracle_test.bas "$work/oracle"; then
            # The known differences are PRINTED, not buried: a disagreement
            # nobody can see is one nobody will remember.
            grep -c 'PyJWT accepts it' "$work/oracle.out" | {
                read -r n
                pass "$n cases where PyJWT accepts and we refuse, each with its reason"
            }
        fi
    fi
fi

printf 'TIER url\n'
if ! command -v python3 >/dev/null 2>&1; then
    pass "SKIP (no python3: the percent-encoder was not held to an outside one)"
else
    rc=0
    python3 -I tests/oidc/url_oracle.py "$work/url" ./gbasic >"$work/url.out" 2>&1 || rc=$?
    sed 's/^/  /' "$work/url.out" | head -12
    [ "$rc" -eq 0 ] || fail "the authorization request's encoding"
fi

printf 'TIER flow (binding, replay, boundary)\n'
run_fixture "the transaction, its binding, its replays and its boundary" 49 \
    "$work/flow.out" tests/oidc/flow_test.bas || true
sed -n 's/^VERDICT /  /p' "$work/flow.out" || true

# §8: "the control is the point". A binding test that cannot be made to fail is
# not evidence, so the check is CUT OUT of a copy of the library and the same
# fixture run again: cases 2 and 3 must stop being refused.
printf 'TIER controls\n'
mkdir -p "$work/nobinding"
cp stdlib/oidc.bas "$work/nobinding/oidc.bas"
sed -i 's|if _opt(c, "binding", "") = "" then|if false then|' "$work/nobinding/oidc.bas"
sed -i 's|if not byte_equal(_hash(c.binding), txn.binding) then|if false then|' "$work/nobinding/oidc.bas"
if cmp -s stdlib/oidc.bas "$work/nobinding/oidc.bas"; then
    fail "the control perturbation changed nothing -- the two checks it removes have been renamed"
else
    rc=0
    GBASIC_PATH="$work/nobinding" timeout -k 5 120 ./gbasic tests/oidc/flow_test.bas \
        >"$work/nobinding.out" 2>&1 || rc=$?
    ok=0
    for case in "case2 correct state, NO cookie completed" \
                "case3 correct state, another browser's cookie completed"; do
        if grep -qF "VERDICT $case" "$work/nobinding.out"; then
            ok=$((ok + 1))
        else
            fail "with the binding check removed, '$case' did NOT start completing -- the tier was measuring something else"
        fi
    done
    [ "$ok" -eq 2 ] && pass "binding removed: cases 2 and 3 complete, so the real run's refusals are the binding's"
    # And the cases that are NOT the binding's must be unmoved by its removal.
    for case in "case4 correct cookie, a consumed transaction refused" \
                "case6 another transaction's state refused"; do
        grep -qF "VERDICT $case" "$work/nobinding.out" \
            || fail "removing the binding check also moved '$case', so the two are entangled"
    done
    pass "and the state and single-use refusals are unmoved by it"
fi

# §10's boundary: the same fixture against a library that leaks the secret.
mkdir -p "$work/leak"
cp stdlib/oidc.bas "$work/leak/oidc.bas"
sed -i 's|"code_challenge_method=S256"\]|"code_challenge_method=S256", "cs=" + _opt(p, "client_secret", "")]|' "$work/leak/oidc.bas"
if cmp -s stdlib/oidc.bas "$work/leak/oidc.bas"; then
    fail "the boundary perturbation changed nothing -- authorization_url no longer has that line"
else
    rc=0
    GBASIC_PATH="$work/leak" timeout -k 5 120 ./gbasic tests/oidc/flow_test.bas \
        >"$work/leak.out" 2>&1 || rc=$?
    if grep -qF "VERDICT secret-in-location found" "$work/leak.out"; then
        pass "secret planted in the authorization URL: the boundary check finds it"
    else
        fail "a client secret planted in the authorization URL went UNNOTICED -- the boundary tier proves nothing"
    fi
fi

# The source side of the same fact: one function takes a client secret.
# Comment lines are left out on purpose: §9a's `providers:` is DESCRIBED in a
# comment above the two adapters, and a tripwire that cannot tell a mention from
# a use would have to be loosened until it stopped meaning anything.
secret_fns=$(awk '/^ *'"'"'/{next} /^    function /{fn=$2} /client_secret/{if (fn != "") print fn}' stdlib/oidc.bas | sort -u)
if [ "$secret_fns" = "token_request(" ]; then
    pass "token_request is the only function in the library that names a client secret"
else
    fail "these functions name a client secret, and only token_request may: $secret_fns"
fi

printf 'TIER valgrind\n'
if vg_available; then
    rc=0
    vg_run ./gbasic tests/oidc/validate_test.bas >/dev/null 2>"$work/vg1.err" || rc=$?
    vg_run ./gbasic tests/oidc/flow_test.bas >/dev/null 2>"$work/vg2.err" || rc=$?
    if [ -d "$work/oracle" ]; then
        vg_run ./gbasic tests/oidc/oracle_test.bas "$work/oracle" >/dev/null 2>"$work/vg3.err" || rc=$?
    fi
    if [ "$rc" -eq 0 ]; then
        pass "no definite leak or invalid access"
    else
        for f in "$work"/vg*.err; do sed 's/^/    /' "$f" | head -8; done
        fail "valgrind"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

[ "$status" -ne 0 ] && exit 1
printf 'PASS tests/run_oidc.sh\n'
