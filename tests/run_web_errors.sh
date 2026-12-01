#!/usr/bin/env bash
# Every error a server block makes, one way (docs/web_openapi_console_design.md
# §7): an RFC 9457 problem (application/problem+json) for a program, a page for
# a browser (its Accept names text/html), the status kept either way. The page
# is the program's own (`error_page: fn`), else a designer's file
# (`error_pages:`, slots HTML-escaped), else the built-in one in the server's
# `branding:`; one that cannot be drawn falls back to the built-in one.
#
# Tiers:
#   offline   tests/web_errors/errors.bas through web.dispatch against
#             errors.out (by hand): no route, the wrong verb, a 400, a
#             handler's own 404, a raise, in both forms; a planted <script> in
#             the path escaped; a status raised from a helper warned of once
#   refusals  the options' load-time refusals, and at start a designer's file
#             that is not there and an error_page naming no function
#   live      over curl: JSON and HTML by Accept, the 405's Allow
#   native    the errors the webserver makes before any handler (a request it
#             cannot read, a Transfer-Encoding it does not do, one too large,
#             one too slow) through the same renderer, over a raw socket
#   raise     a handler that raises answers a 500 whose reference is on stderr
#             with the trace, and then the worker dies as it always has
#             (Matthew, 2026-12-01: the most informative answer, then the death)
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
dir=tests/web_errors

# ---------------------------------------------------------------- offline
printf 'TIER offline\n'
./gbasic $dir/errors.bas >"$scratch/o.out" 2>"$scratch/o.err" \
    || fail "offline (exit $?: $(head -3 "$scratch/o.err"))"
diff -u $dir/errors.out "$scratch/o.out" >"$scratch/o.diff" \
    || fail "offline (differs from errors.out: $(head -30 "$scratch/o.diff"))"
[ "$(grep -cE '^web: GET /boom \[[0-9a-f]{12}\]: the handler raised: the handler exploded$' "$scratch/o.err")" = 3 ] \
    || fail "offline (want three raises, each under a reference: $(cat "$scratch/o.err"))"
[ "$(grep -c 'answered 451, which its OpenAPI document does not list' "$scratch/o.err")" = 1 ] \
    || fail "offline (an undocumented 451 is said once for two answers: $(cat "$scratch/o.err"))"
grep -qF 'web: error_page raised (the page renderer exploded); the built-in page answered instead' "$scratch/o.err" \
    || fail "offline (the raising error_page's fallback is not said: $(cat "$scratch/o.err"))"
grep -q 'exploded' "$scratch/o.out" && fail "offline (a raise's message reached a client)"
printf 'PASS offline (as errors.out: %s cases)\n' "$(grep -c ' -> ' $dir/errors.out)"

# ---------------------------------------------------------------- refusals
printf 'TIER refusals\n'
if ./gbasic $dir/refuse.bas >/dev/null 2>"$scratch/r.err"; then
    fail "refusals (refuse.bas ran)"
fi
for want in \
    "server 'a': branding has no option 'colour' (title, logo, accent)" \
    "server 'b': branding's accent is a colour written #rgb or #rrggbb" \
    "server 'c': error_pages are named by an error status, 400 to 599, or default, not '302'" \
    "server 'c': error_pages are named by an error status, 400 to 599, or default, not 'nope'" \
    "server 'd': error_pages' 404 must be a string literal" \
    "server 'e': option 'error_page' must be the name of a function"; do
    grep -qF "$want" "$scratch/r.err" || fail "refusals (missing: $want; got: $(cat "$scratch/r.err"))"
done
if timeout 20 ./gbasic $dir/missing_page.bas >"$scratch/m.out" 2>"$scratch/m.err"; then
    fail "refusals (a missing designer page started a server: $(cat "$scratch/m.out"))"
fi
grep -qF "error_pages' 404 page tests/web_errors/no_such_page.html cannot be read" "$scratch/m.err" \
    || fail "refusals (missing page: $(cat "$scratch/m.err"))"
grep -q '^PORT' "$scratch/m.out" && fail "refusals (listened before refusing the missing page)"
if timeout 20 ./gbasic $dir/missing_fn.bas >"$scratch/f.out" 2>"$scratch/f.err"; then
    fail "refusals (an error_page naming nothing started a server)"
fi
grep -qF "error_page names no_such_renderer, and no function of that name is declared" "$scratch/f.err" \
    || fail "refusals (missing function: $(cat "$scratch/f.err"))"
printf 'PASS refusals (6 at load time, 2 when the server starts)\n'

. tests/build_has.sh
if ! build_has listen || ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP live, native, raise (this platform cannot listen, or curl is not installed)\n'
else
    start() { # server name -> sets srv, port, log files
        ./gbasic --line-buffered $dir/errors.bas serve "$1" >"$scratch/$1.log" 2>"$scratch/$1.err" &
        srv=$!
        port=""
        for _ in $(seq 1 200); do
            port="$(sed -n 's/^PORT //p' "$scratch/$1.log" | head -1)"
            [ -n "$port" ] && return 0
            sleep 0.05
        done
        fail "$1 (no port announced: $(cat "$scratch/$1.err"))"
    }
    stop() { kill "$srv" 2>/dev/null || true; wait "$srv" 2>/dev/null || true; srv=""; }
    get() { : >"$scratch/h"; : >"$scratch/b"; curl -s -m 5 -D "$scratch/h" -o "$scratch/b" "$@" || true; }
    status_is() { head -1 "$scratch/h" | grep -q "^HTTP/1.1 $1 " || fail "$2 (status: $(head -1 "$scratch/h"))"; }
    type_is() { grep -qi "^content-type: $1" "$scratch/h" || fail "$2 (type: $(grep -i content-type "$scratch/h"))"; }

    # ------------------------------------------------------------ live
    printf 'TIER live\n'
    start plain
    base="http://127.0.0.1:$port"
    get "$base/nope"
    status_is 404 "live json"; type_is 'application/problem+json' "live json"
    grep -qF '"code":"NOT_FOUND"' "$scratch/b" || fail "live json (body: $(cat "$scratch/b"))"
    get -H 'accept: text/html,*/*;q=0.8' "$base/nope"
    status_is 404 "live html"; type_is 'text/html' "live html"
    grep -qF '<h1>Not Found</h1>' "$scratch/b" || fail "live html (body: $(head -c 300 "$scratch/b"))"
    get -X POST "$base/item/1"
    status_is 405 "live 405"; grep -qi '^allow: GET' "$scratch/h" || fail "live 405 (no Allow: $(cat "$scratch/h"))"
    printf 'PASS live (404 as JSON and as a page by Accept, 405 with its Allow)\n'

    # ------------------------------------------------------------ native
    printf 'TIER native\n'
    raw() { # request bytes, accept-html? -> the answer in $scratch/raw
        exec 3<>"/dev/tcp/127.0.0.1/$port"
        printf '%b' "$1" >&3
        timeout 5 cat <&3 >"$scratch/raw" || true
        exec 3<&- 3>&-
    }
    raw 'GARBAGE\r\n\r\n'
    head -1 "$scratch/raw" | grep -q '^HTTP/1.1 400 ' || fail "native 400 ($(head -1 "$scratch/raw"))"
    grep -qF '"detail":"the request could not be read as HTTP"' "$scratch/raw" \
        || fail "native 400 (not a problem: $(cat "$scratch/raw"))"
    raw 'POST /item/1 HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\nAccept: text/html\r\n\r\n'
    head -1 "$scratch/raw" | grep -q '^HTTP/1.1 501 ' || fail "native 501 ($(head -1 "$scratch/raw"))"
    grep -qF '<h1>Not Implemented</h1>' "$scratch/raw" || fail "native 501 (not a page for Accept text/html: $(cat "$scratch/raw"))"
    raw 'POST /item/1 HTTP/1.1\r\nHost: x\r\nContent-Length: 99999999\r\n\r\n'
    head -1 "$scratch/raw" | grep -q '^HTTP/1.1 413 ' || fail "native 413 ($(head -1 "$scratch/raw"))"
    grep -qF '"status":413' "$scratch/raw" || fail "native 413 (not a problem: $(cat "$scratch/raw"))"
    raw 'GET /item/1 HTTP/1.1\r\nAccept: text/html\r\n'
    head -1 "$scratch/raw" | grep -q '^HTTP/1.1 408 ' || fail "native 408 ($(head -1 "$scratch/raw"))"
    grep -qF 'the request did not arrive in time' "$scratch/raw" || fail "native 408 (page: $(cat "$scratch/raw"))"
    get "$base/item/7"
    status_is 200 "native (still serving after them)"
    printf 'PASS native (400, 501 as a page, 413, 408 as a page, and still serving)\n'

    # ------------------------------------------------------------ raise
    printf 'TIER raise\n'
    get "$base/boom"
    status_is 500 "raise"; type_is 'application/problem+json' "raise"
    ref="$(sed -n 's/.*reference \([0-9a-f]\{12\}\).*/\1/p' "$scratch/b")"
    [ -n "$ref" ] || fail "raise (no reference: $(cat "$scratch/b"))"
    for _ in $(seq 1 100); do
        kill -0 "$srv" 2>/dev/null || break
        sleep 0.05
    done
    if kill -0 "$srv" 2>/dev/null; then
        fail "raise (the worker kept serving after a raise: let-it-crash is gone)"
    fi
    rc=0; wait "$srv" || rc=$?; srv=""
    [ "$rc" != 0 ] || fail "raise (the worker that raised exited 0)"
    grep -qF "[$ref]: the handler raised: the handler exploded" "$scratch/plain.err" \
        || fail "raise (reference $ref not on stderr: $(cat "$scratch/plain.err"))"
    grep -qE '^    in plain\.get /boom@' "$scratch/plain.err" || fail "raise (no trace under the reference)"
    printf 'PASS raise (a 500 with reference %s on stderr and the trace, then the worker died, exit %s)\n' "$ref" "$rc"
fi

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
. tests/valgrind_tier.sh
if ! vg_available; then
    printf 'SKIP valgrind (not installed)\n'
else
    vg_run ./gbasic $dir/errors.bas >"$scratch/vg.out" 2>"$scratch/vg.err" \
        || fail "valgrind ($(grep -E 'definitely|Invalid|FILE DESCRIPTORS' "$scratch/vg.err" | head -5))"
    sed -E 's/reference [0-9a-f]{12}/reference REF/' "$scratch/vg.out" | diff -q <(sed -E 's/reference [0-9a-f]{12}/reference REF/' $dir/errors.out) - >/dev/null \
        || fail "valgrind (output differs under valgrind)"
    printf 'PASS valgrind (no definite leak, no invalid access)\n'
fi

printf 'run_web_errors: all tiers passed\n'
