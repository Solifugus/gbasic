#!/usr/bin/env bash
# auth: { scheme, check } on a server block (docs/web_openapi_console_design.md
# §6.4, §11; Matthew's rulings 2026-11-29 and 2026-12-01): every route answered
# only for a request the check function names a principal for, the handler run
# `with principal(p)`; a route marked `public` after its header answered for
# anyone; the OpenAPI document and Swagger UI public unless
# `openapi: { public: false }`; a server's files behind the login too.
#
# Tiers:
#   offline   tests/web_auth/auth.bas through web.dispatch against auth.out
#             (by hand): 401 with its challenge, a stranger never told how a
#             body is read (401 before 400), 404 and 405 still first, a
#             public route, principal() in the handler and nothing outside, a
#             raising check and one answering text each a 500 named on stderr
#   refusals  nine at load time, all together; a check naming no function
#             when the server starts
#   schemes   basic, cookie and client_cert as the document names them and
#             their 401s; documentation kept behind the login when asked
#   document  the security parts held to the OpenAPI 3.1 specification
#             (openapi_spec_validator): securitySchemes, security, a public
#             route's security: [], a protected route's 401
#   live      over curl: the challenge header, a token answered, a stream
#             opened only for a login and run under its principal, a file
#             behind the login, the document public
#   valgrind  the offline fixture
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null
export GBASIC_PATH=stdlib
scratch="$(mktemp -d)"
srv=""
trap '[ -n "$srv" ] && kill "$srv" 2>/dev/null; rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }
dir=tests/web_auth

# ---------------------------------------------------------------- offline
printf 'TIER offline\n'
./gbasic $dir/auth.bas >"$scratch/o.out" 2>"$scratch/o.err" || fail "offline (exit $?: $(head -3 "$scratch/o.err"))"
diff -u $dir/auth.out "$scratch/o.out" >"$scratch/o.diff" || fail "offline ($(head -30 "$scratch/o.diff"))"
grep -qE "^web: GET /me \[[0-9a-f]{12}\]: auth's check raised: the token store is down$" "$scratch/o.err" \
    || fail "offline (the raising check is not named on stderr: $(cat "$scratch/o.err"))"
grep -qF "auth's check answered a string; a principal is a record" "$scratch/o.err" \
    || fail "offline (the check answering text: $(cat "$scratch/o.err"))"
grep -q 'token store' "$scratch/o.out" && fail "offline (a check's reason reached a client)"
printf 'PASS offline (%s answers as auth.out says)\n' "$(wc -l <$dir/auth.out | tr -d ' ')"

# ---------------------------------------------------------------- refusals
printf 'TIER refusals\n'
if ./gbasic $dir/refuse.bas >/dev/null 2>"$scratch/r.err"; then
    fail "refusals (refuse.bas ran)"
fi
for want in \
    "server 'a': auth's scheme is \"bearer\", \"basic\", \"cookie\" or \"client_cert\", not \"oauth\"" \
    "server 'b': auth needs its scheme" \
    "server 'c': auth needs check, the function answering who a request is" \
    "server 'd': a cookie scheme names its cookie" \
    "server 'e': auth's check must be the name of a function" \
    "server 'f': auth has no option 'realm' (scheme, check, cookie)" \
    "server 'g': get \"/x\" is public, and the server asks for no login" \
    "server 'h': auth's cookie is for the cookie scheme, and this one is \"basic\"" \
    "server 'i': openapi's public is true or false"; do
    grep -qF "$want" "$scratch/r.err" || fail "refusals (missing: $want; got: $(cat "$scratch/r.err"))"
done
[ "$(grep -c 'syntax error' "$scratch/r.err")" = 9 ] || fail "refusals (want exactly 9: $(cat "$scratch/r.err"))"
if timeout 20 ./gbasic $dir/missing_check.bas >"$scratch/m.out" 2>"$scratch/m.err"; then
    fail "refusals (a check naming nothing started a server)"
fi
grep -qF "auth's check names no_such_check, and no function of that name is declared" "$scratch/m.err" \
    || fail "refusals (missing check: $(cat "$scratch/m.err"))"
grep -q '^PORT' "$scratch/m.out" && fail "refusals (listened before refusing the missing check)"
printf 'PASS refusals (9 at load time, together; a missing check when the server starts)\n'

# ---------------------------------------------------------------- schemes
printf 'TIER schemes\n'
./gbasic $dir/schemes.bas >"$scratch/s.out" 2>"$scratch/s.err" || fail "schemes (exit $?: $(head -3 "$scratch/s.err"))"
diff -u $dir/schemes.out "$scratch/s.out" >"$scratch/s.diff" || fail "schemes ($(cat "$scratch/s.diff"))"
printf 'PASS schemes (basic, cookie and client_cert named and refused as they should be; private documentation)\n'

# ---------------------------------------------------------------- document
printf 'TIER document\n'
./gbasic $dir/auth.bas document >"$scratch/doc.json" 2>"$scratch/doc.err" || fail "document ($(head -3 "$scratch/doc.err"))"
if python3 -c 'import openapi_spec_validator' 2>/dev/null; then
    python3 - "$scratch/doc.json" <<'PYEOF' >"$scratch/doc.out" 2>&1 || fail "document ($(cat "$scratch/doc.out"))"
import json, sys
from openapi_spec_validator import validate
d = json.load(open(sys.argv[1]))
validate(d)
assert d["security"] == [{"bearer": []}], d["security"]
assert d["components"]["securitySchemes"] == {"bearer": {"type": "http", "scheme": "bearer"}}
ops = {(v, p): op for p, o in d["paths"].items() for v, op in o.items()}
for key in [("get", "/health"), ("get", "/count/{n}")]:
    assert ops[key].get("security") == [], f"{key} is public and says {ops[key].get('security')}"
    assert "401" not in ops[key]["responses"], f"{key} is public and lists a 401"
for key in [("get", "/me"), ("post", "/invoices"), ("get", "/events")]:
    assert "security" not in ops[key], f"{key} should inherit the document's security"
    assert "401" in ops[key]["responses"], f"{key} is protected and lists no 401"
print("ok")
PYEOF
    said="valid OpenAPI 3.1; public routes security: [], protected ones a 401"
else
    said="openapi_spec_validator not installed: the specification check was not made"
fi
printf 'PASS document (%s)\n' "$said"

# ---------------------------------------------------------------- live
. tests/build_has.sh
if ! build_has listen || ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP live (this platform cannot listen, or curl is not installed)\n'
else
    printf 'TIER live\n'
    ./gbasic --line-buffered $dir/auth.bas serve >"$scratch/live.log" 2>"$scratch/live.err" &
    srv=$!
    port=""
    for _ in $(seq 1 200); do
        port="$(sed -n 's/^PORT //p' "$scratch/live.log" | head -1)"
        [ -n "$port" ] && break
        sleep 0.05
    done
    [ -n "$port" ] || fail "live (no port announced: $(cat "$scratch/live.err"))"
    base="http://127.0.0.1:$port"
    get() { : >"$scratch/h"; : >"$scratch/b"; curl -s -m 5 -D "$scratch/h" -o "$scratch/b" "$@" || true; }
    status_is() { head -1 "$scratch/h" | grep -q "^HTTP/1.1 $1 " || fail "live $2 (status: $(head -1 "$scratch/h"))"; }
    get "$base/me"
    status_is 401 "no token"
    grep -qi '^www-authenticate: Bearer realm="books"' "$scratch/h" || fail "live (no challenge: $(cat "$scratch/h"))"
    get -H 'authorization: Bearer ann-token' "$base/me"
    status_is 200 "a token"
    [ "$(cat "$scratch/b")" = "you are ann, a clerk" ] || fail "live (the principal: $(cat "$scratch/b"))"
    get "$base/health"
    status_is 200 "public"
    get "$base/secret.txt"
    status_is 401 "a file without a login"
    get -H 'authorization: Bearer ann-token' "$base/secret.txt"
    [ "$(cat "$scratch/b")" = "the ledger" ] || fail "live (the file with a login: $(cat "$scratch/b"))"
    get "$base/events"
    status_is 401 "a stream without a login"
    curl -s -m 2 -H 'authorization: Bearer ann-token' -o /dev/null "$base/events" || true
    for _ in $(seq 1 40); do
        grep -q '^stream for ann$' "$scratch/live.log" && break
        sleep 0.05
    done
    grep -q '^stream for ann$' "$scratch/live.log" || fail "live (the stream did not run under its principal: $(cat "$scratch/live.log"))"
    get "$base/openapi.json"
    status_is 200 "the document, public"
    kill "$srv" 2>/dev/null || true
    wait "$srv" 2>/dev/null || true
    srv=""
    printf 'PASS live (challenge, token, public, file and stream behind the login, the stream under its principal)\n'
fi

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
. tests/valgrind_tier.sh
if ! vg_available; then
    printf 'SKIP valgrind (not installed)\n'
else
    vg_run ./gbasic $dir/auth.bas >"$scratch/vg.out" 2>"$scratch/vg.err" \
        || fail "valgrind ($(grep -E 'definitely|Invalid' "$scratch/vg.err" | head -5))"
    diff -q $dir/auth.out "$scratch/vg.out" >/dev/null || fail "valgrind (output differs under valgrind)"
    printf 'PASS valgrind (no definite leak, no invalid access)\n'
fi

printf 'run_web_auth: all tiers passed\n'
