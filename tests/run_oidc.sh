#!/usr/bin/env bash
# `oidc` -- the OAuth 2.0 / OpenID Connect CLIENT's protocol (stdlib/oidc.bas,
# docs/identity_1_1_design.md increment 1). G-Integrator 1.1.
#
# WHY THE FIXTURE BUILDS ITS OWN TOKENS rather than talking to a provider: a
# live issuer only ever hands a verifier VALID tokens, and this library exists
# for the invalid ones. Every token below is assembled in the fixture from a key
# made in the fixture, so the attacks -- an algorithm the verifier did not
# choose, a token for somebody else, a replayed nonce, an ACCESS token where an
# ID token belongs -- can each be produced deliberately and refused BY NAME. A
# refusal suite that cannot generate what it refuses has measured nothing.
#
# THE PKCE ORACLE IS PUBLISHED AND EXTERNAL: RFC 7636 Appendix B gives a
# verifier and its challenge, so the tier asserts what the specification says
# rather than what we emitted.
#
# Tiers:
#   VECTORS    RFC 7636 Appendix B's own verifier and challenge, and that a
#              generated pair is self-consistent at the length §4.1 asks for.
#   VALIDATION a correctly signed token is accepted -- the control without
#              which "refuses everything" would pass the next tier.
#   REFUSALS   twelve, each beside the valid token it differs from by one
#              field, and each matched on the WORDS of its own message so a
#              refusal for the wrong reason fails.
#   URL        the authorization request is percent-encoded per RFC 3986, since
#              gBASIC has no percent encoder and this library carries its own.
#   VALGRIND   the crypto path: sha256, rsa_verify, base64url both ways.
#
# Not here, and deliberately: discovery, the token exchange and the JWKS fetch
# touch the network and belong to the AUTHORITY (design §10), which is
# increment 2. This library is pure by construction -- a caller passes the
# metadata, the keys and the instant -- which is what makes the above testable
# at all.
. "$(dirname "$0")/portable.sh"
set -euo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
. tests/build_has.sh
if ! build_has crypto; then
    printf 'SKIP tests/run_oidc.sh (this build has no libcrypto, which RSA and SHA-256 need)\n'
    exit 0
fi
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

printf 'TIER vectors, validation, refusals, url\n'
if ! timeout -k 5 180 ./gbasic tests/oidc/validate_test.bas >"$work/out" 2>"$work/err"; then
    sed 's/^/    /' "$work/err" | head -5
    sed 's/^/    /' "$work/out" | grep FAIL | head -8 || true
    fail "tests/oidc/validate_test.bas did not pass"
else
    sed 's/^/  /' "$work/out" | grep -E '^  (-|  ok|  FAIL)' | head -30 || true
    checks=$(sed -n 's/^checks: //p' "$work/out")
    # A FLOOR, so a fixture that silently stops early fails rather than passes.
    if [ "${checks:-0}" -lt 17 ]; then
        fail "only ${checks:-0} checks ran; at least 17 are expected"
    else
        pass "$checks checks, every refusal matched on its own words"
    fi
fi

printf 'TIER valgrind\n'
if vg_available; then
    if vg_run ./gbasic tests/oidc/validate_test.bas >/dev/null 2>"$work/vg.err"; then
        pass "no definite leak or invalid access"
    else
        sed 's/^/    /' "$work/vg.err" | head -12
        fail "valgrind"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

[ "$status" -ne 0 ] && exit 1
printf 'PASS tests/run_oidc.sh\n'
