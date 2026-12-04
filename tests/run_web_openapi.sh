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
#   document  web.openapi(billing) against billing.openapi.json (read line
#             by line), held to the OpenAPI 3.1 specification by
#             openapi_spec_validator; the `openapi:` option's refusals
#   live      the same server over curl: headers, bodies, a 500's reference
#             the same on the wire and on stderr, still serving after it, and
#             /openapi.json the document byte for byte
#   oracle    THE SPECIFICATION CANNOT LIE: 2000 bodies generated from the
#             published schema, half of them near misses, judged by jsonschema
#             and sent to the live server: what the schema admits answered
#             (and the answer held to its schema), what it refuses a 400
#             problem (tests/web_openapi/oracle.py)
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
# a body's fields its shape does not name are dropped (§5.2 question 8), each
# said once as 2126 at its handler's line, the route named -- four, though
# /lines is sent its three twice -- and never by shape_convert inside web.bas
n="$(grep -c '\[2126\]' "$scratch/typed.err" || true)"
[ "$n" = 4 ] || fail "typed (want four 2126 warnings, one a dropped field, got $n: $(grep 2126 "$scratch/typed.err"))"
for want in 'POST /invoices: body.extra is not a field of invoice_in, so it was dropped .* at tests/web_openapi/billing.bas:52:5 \[2126\]' \
            'POST /lines: body.v2 is not a field of invoice_in, so it was dropped .* at tests/web_openapi/billing.bas:[0-9]*:5 \[2126\]' \
            'POST /lines: body.first.colour is not a field of line_in, so it was dropped' \
            'POST /lines: body.extra is not a field of invoice_in, so it was dropped'; do
    grep -qE "$want" "$scratch/typed.err" || fail "typed (no warning matching: $want)"
done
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

# ---------------------------------------------------------------- document
printf 'TIER document\n'
./gbasic $dir/billing.bas document >"$scratch/doc.json" 2>"$scratch/doc.err" \
    || fail "document (exit $?: $(head -3 "$scratch/doc.err"))"
cmp -s $dir/billing.openapi.json "$scratch/doc.json" \
    || fail "document (differs from billing.openapi.json: $(diff <(python3 -m json.tool $dir/billing.openapi.json) <(python3 -m json.tool "$scratch/doc.json") | head -20))"
if python3 -c 'import openapi_spec_validator' 2>/dev/null; then
    python3 -c 'import json,sys; from openapi_spec_validator import validate; validate(json.load(open(sys.argv[1])))' \
        "$scratch/doc.json" 2>"$scratch/osv.err" \
        || fail "document (not valid OpenAPI 3.1: $(tail -3 "$scratch/osv.err"))"
    said="valid OpenAPI 3.1 by openapi_spec_validator"
else
    said="openapi_spec_validator not installed: the specification check was not made"
fi
if ./gbasic $dir/refuse_openapi.bas >/dev/null 2>"$scratch/ro.err"; then
    fail "document (refuse_openapi ran)"
fi
for want in \
    "server 'a': openapi has no option 'colour' (title, version, description, path, ui, public)" \
    "server 'b': openapi's version must be a string literal" \
    "server 'c': openapi's path is where the document is served, such as \"/openapi.json\", not \"docs.json\"" \
    "server 'd': option 'openapi' must be a record of text literals"; do
    grep -qF "$want" "$scratch/ro.err" || fail "document (missing: $want; got: $(cat "$scratch/ro.err"))"
done
printf 'PASS document (as billing.openapi.json; %s; 4 option refusals)\n' "$said"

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
        --data '{"customer": 88, "due": "2026-12-01", "note": "rush", "first": {"sku": "z%20", "qty": 1}}' "$base/invoices"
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

    get "$base/openapi.json"
    grep -qi '^content-type: application/json' "$scratch/h" || fail "live (document type: $(cat "$scratch/h"))"
    [ "$(cat "$scratch/b")" = "$(cat $dir/billing.openapi.json)" ] \
        || fail "live (the served document is not web.openapi's: $(head -c 200 "$scratch/b"))"
    printf 'PASS live (200, 400, 404, 500 with its reference on stderr, still serving, /openapi.json)\n'

    printf 'TIER oracle\n'
    if ! python3 -c 'import jsonschema, openapi_spec_validator' 2>/dev/null; then
        printf 'SKIP oracle (python3 jsonschema or openapi_spec_validator not installed: nothing was judged)\n'
    else
        python3 $dir/oracle.py "$base" 2000 20261201 >"$scratch/oracle.out" 2>&1 \
            || fail "oracle ($(head -8 "$scratch/oracle.out"))"
        read -r _ admitted _ refused <"$scratch/oracle.out"
        [ "$admitted" -ge 600 ] && [ "$refused" -ge 600 ] \
            || fail "oracle (floors: admitted $admitted, refused $refused, want 600 of each)"
        printf 'PASS oracle (%s bodies the schema admits answered, %s it refuses refused)\n' "$admitted" "$refused"
    fi
    kill "$srv" 2>/dev/null || true
    wait "$srv" 2>/dev/null || true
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
