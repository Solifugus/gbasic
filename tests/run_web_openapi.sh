#!/usr/bin/env bash
# Handlers written with locks, and the OpenAPI document made from them
# (docs/web_openapi_console_design.md, increment 1).
#
#   get "/invoices/{id}"( req, id:number, limit:number = 50 ):invoice
#
# Each parameter after the request is filled from the path, the query string,
# or (for `body`) the JSON body, and converted by its lock as a function's
# argument is; what does not convert is a 400 problem (RFC 9457) naming the
# field, and the handler never runs. A declared type's answer is the JSON its
# schema describes; one that does not convert is a 500 whose reason is on
# stderr under a reference the client is given.
#
# Tiers:
#   typed     every case through web.dispatch, no socket, against
#             tests/web_openapi/billing.out (worked by hand)
#   refusals  what could never take effect refused at load time, all at once
#   live      the same server over curl: headers, bodies, a 500's reference
#             the same on the wire and on stderr, still serving after it
#   valgrind  the typed fixture
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null
export GBASIC_PATH=stdlib
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }
dir=tests/web_openapi

# ---------------------------------------------------------------- typed
printf 'TIER typed\n'
./gbasic $dir/billing.bas >"$scratch/typed.out" 2>"$scratch/typed.err" \
    || fail "typed (exit $?: $(head -3 "$scratch/typed.err"))"
diff -u $dir/billing.out "$scratch/typed.out" >"$scratch/typed.diff" \
    || fail "typed (differs from billing.out: $(head -20 "$scratch/typed.diff"))"
# the two 500s said on stderr, each under a reference and never to the client
n="$(grep -cE '^web: GET /invoices/\{id\} \[[0-9a-f]{12}\]: it answers invoice, and ' "$scratch/typed.err" || true)"
[ "$n" = 2 ] || fail "typed (want two 500 reasons on stderr, got: $(cat "$scratch/typed.err"))"
grep -qF 'invoice.customer is missing, which the published schema requires' "$scratch/typed.err" \
    || fail "typed (the missing field's reason: $(cat "$scratch/typed.err"))"
grep -qF 'invoice.total: money text is not a number' "$scratch/typed.err" \
    || fail "typed (the unconverted field's reason: $(cat "$scratch/typed.err"))"
grep -qF 'missing' "$scratch/typed.out" && fail "typed (a 500's reason reached the client)"
printf 'PASS typed (%s answers as billing.out says)\n' "$(wc -l <$dir/billing.out | tr -d ' ')"

# ---------------------------------------------------------------- refusals
printf 'TIER refusals\n'
if ./gbasic $dir/refuse.bas >"$scratch/r.out" 2>"$scratch/r.err"; then
    fail "refusals (the program ran)"
fi
for want in \
    'get "/a/{id}": the first parameter, req, is the request, so it takes no type' \
    'get "/b/{id}": the first parameter, req, is the request, so it takes no default' \
    'get "/c/{id}": id is captured from the path, which always has it, so it cannot have a default' \
    'get "/d/{id}": id is captured from the path as text, which cannot convert into thing, a shape' \
    'get "/e": a get request has no body to give body; a body comes with post, put, patch or delete' \
    'post "/f": q comes from the query string as text, which cannot convert into thing, a shape; a shape comes in the body, as body:thing' \
    'stream "/g": a stream takes ( req ) and answers what it emits' \
    'stream "/h": a stream takes ( req ) and answers what it emits' \
    'get "/i": a handler takes the request first, as ( req )'; do
    grep -qF "$want" "$scratch/r.err" || fail "refusals (missing: $want; got: $(cat "$scratch/r.err"))"
done
[ "$(grep -c 'syntax error' "$scratch/r.err")" = 9 ] \
    || fail "refusals (want exactly 9: $(cat "$scratch/r.err"))"
printf 'PASS refusals (9, reported together, nothing run)\n'

# ---------------------------------------------------------------- live
printf 'TIER live\n'
. tests/build_has.sh
if ! build_has listen; then
    printf 'SKIP live (this platform cannot listen)\n'
elif ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP live (curl not installed)\n'
else
    ./gbasic --line-buffered $dir/billing.bas serve >"$scratch/live.log" 2>"$scratch/live.err" &
    srv=$!
    port=""
    for _ in $(seq 1 200); do
        port="$(sed -n 's/^PORT //p' "$scratch/live.log" | head -1)"
        [ -n "$port" ] && break
        sleep 0.05
    done
    [ -n "$port" ] || fail "live (no port announced: $(cat "$scratch/live.err"))"
    base="http://127.0.0.1:$port"
    get() { curl -s -m 5 -D "$scratch/h" -o "$scratch/b" "$@"; }

    get "$base/invoices/7?limit=3&paid=true"
    grep -qi '^HTTP/1.1 200' "$scratch/h" || fail "live (GET status: $(head -1 "$scratch/h"))"
    grep -qi '^content-type: application/json' "$scratch/h" || fail "live (GET type: $(cat "$scratch/h"))"
    [ "$(cat "$scratch/b")" = '{"id":7,"customer":3,"total":"1.50","due":"2026-12-01","issued":"2026-11-30T14:02:11Z","term":"1 week 2 days","cutoff":"09:30:00","status":"paid","memo":null}' ] \
        || fail "live (GET body: $(cat "$scratch/b"))"

    get -X POST -H 'content-type: application/json' \
        --data '{"customer": "88", "due": "2026-12-01", "note": "rush", "first": {"sku": "z%20", "qty": 1}}' "$base/invoices"
    grep -qi '^HTTP/1.1 200' "$scratch/h" || fail "live (POST status: $(head -1 "$scratch/h"))"
    [ "$(cat "$scratch/b")" = '{"id":1042,"customer":88,"total":"12.125","due":"2026-12-01","issued":"2026-11-30T14:02:11Z","term":"30 days","cutoff":"17:00:00","status":"open","memo":{"lines":["z%20"],"note":"rush"}}' ] \
        || fail "live (POST body: $(cat "$scratch/b"))"

    get "$base/invoices/x%20y"
    grep -qi '^HTTP/1.1 400' "$scratch/h" || fail "live (400 status: $(head -1 "$scratch/h"))"
    grep -qi '^content-type: application/problem+json' "$scratch/h" || fail "live (400 type: $(cat "$scratch/h"))"
    grep -qF '"field":"id","code":"INVALID_FIELD"' "$scratch/b" || fail "live (400 body: $(cat "$scratch/b"))"

    get "$base/invoices/404"
    grep -qi '^HTTP/1.1 404' "$scratch/h" || fail "live (404 status: $(head -1 "$scratch/h"))"

    get "$base/invoices/500"
    grep -qi '^HTTP/1.1 500' "$scratch/h" || fail "live (500 status: $(head -1 "$scratch/h"))"
    ref="$(sed -n 's/.*reference \([0-9a-f]\{12\}\).*/\1/p' "$scratch/b")"
    [ -n "$ref" ] || fail "live (500 body has no reference: $(cat "$scratch/b"))"
    grep -qF "[$ref]: it answers invoice" "$scratch/live.err" \
        || fail "live (reference $ref not on stderr: $(cat "$scratch/live.err"))"

    get "$base/count/4"
    [ "$(cat "$scratch/b")" = 8 ] || fail "live (still serving after the 500: $(cat "$scratch/b"))"
    kill "$srv" 2>/dev/null || true
    wait "$srv" 2>/dev/null || true
    printf 'PASS live (200, 400, 404, 500 with its reference on stderr, still serving)\n'
fi

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
. tests/valgrind_tier.sh
if ! vg_available; then
    printf 'SKIP valgrind (not installed)\n'
else
    vg_run ./gbasic $dir/billing.bas >"$scratch/vg.out" 2>"$scratch/vg.err" \
        || fail "valgrind ($(grep -E 'definitely|Invalid|FILE DESCRIPTORS' "$scratch/vg.err" | head -5))"
    diff -q $dir/billing.out "$scratch/vg.out" >/dev/null || fail "valgrind (output differs under valgrind)"
    vg_run ./gbasic $dir/refuse.bas >/dev/null 2>"$scratch/vg.err" || [ $? != "$VG_EXIT" ] \
        || fail "valgrind refusals ($(grep -E 'definitely|Invalid' "$scratch/vg.err" | head -5))"
    printf 'PASS valgrind (typed and refusals: no definite leak, no invalid access)\n'
fi

printf 'run_web_openapi: all tiers passed\n'
