#!/usr/bin/env bash
# The response-shape error surface, reached the way a USER reaches it: from a
# handler inside a `server` block.
#
# `webserver_validate_response_value` has eighteen refusals. Two of them have
# negative-suite cases, and both drive the OLD path --
# `append(server.responses, {...})` -- where the raise is correct: the program
# made the mistake in its own frame and the error names that line. WEB-5
# pointed the same validator at a new caller without re-asking what its raises
# now mean. From a handler there is no such frame, `docs/reference.md` promises
# "a 500 named on stderr, and serving continues", and `workers: 1` -- the
# default -- has no supervisor to restart anything.
#
# So every case here asserts THREE things, and the third is the one no
# existing test makes:
#
#   1. the client gets 500
#   2. the reason is named on stderr
#   3. the server answers the NEXT request
#
# A failure of (3) reports which malformed response killed the listener.
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null
. tests/build_has.sh
if ! build_has listen; then
    printf 'SKIP tests/run_web_handler_errors.sh (this platform cannot listen: webserver.listen is refused)\n'
    exit 0
fi

export GBASIC_PATH=stdlib
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }

if ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP tests/web_handler_errors (curl not installed)\n'
    exit 0
fi

wait_port() { # logfile name
    local port="" i
    for i in $(seq 1 200); do
        port="$(sed -n 's/^PORT //p' "$1" | head -1)"
        [ -n "$port" ] && { printf '%s' "$port"; return 0; }
        sleep 0.05
    done
    fail "$2 (no port announced)"
}

log="$scratch/bad.log"
err="$scratch/bad.err"
timeout 120 ./gbasic --line-buffered tests/web_handler_errors/bad_responses.bas \
    >"$log" 2>"$err" &
srv=$!
port="$(wait_port "$log" bad_responses)"

# Every route, with the reason its refusal must name on stderr.
cases=(
    "body-type|webserver response body must be a string"
    "status-type|webserver response status must be an integer HTTP status"
    "status-range|webserver response status must be an integer HTTP status"
    "id-type|webserver response id must be a positive integer"
    "id-unknown|webserver response id does not match a pending request"
    "stream-type|webserver response stream must be true or false"
    "file-type|webserver response file must be a path string"
    "body-and-file|webserver response cannot carry both body and file"
    "stream-body|a stream:true response opens the connection"
    "headers-type|webserver response headers must be a record"
    "header-name|webserver response header name is invalid"
    "header-value-type|webserver response header values must be strings"
    "header-crlf|webserver response header value is invalid"
    "cookies-type|webserver response cookies must be an array"
    "cookie-type|webserver response cookie values must be strings"
    "cookie-crlf|webserver response cookie value is invalid"
    "not-a-record|not a response record"
)

# A sanity check before the matrix: the server is answering at all.
[ "$(curl -s -m 5 "http://127.0.0.1:$port/ok")" = "fine" ] \
    || fail "bad_responses (/ok did not answer before the matrix ran)"

for entry in "${cases[@]}"; do
    route="${entry%%|*}"
    want="${entry#*|}"

    code="$(curl -s -m 5 -o /dev/null -w '%{http_code}' \
        "http://127.0.0.1:$port/$route" || printf 'dead')"
    [ "$code" = "500" ] \
        || fail "/$route (expected 500 on the wire, got $code)"

    # (3) -- the assertion the suite did not have. A malformed response is the
    # handler's mistake; it must not be the listener's death.
    alive="$(curl -s -m 5 "http://127.0.0.1:$port/ok" || printf '')"
    [ "$alive" = "fine" ] \
        || fail "/$route KILLED THE LISTENER (the next request went unanswered)"

    grep -qF "$want" "$err" \
        || fail "/$route (stderr never named the reason: $want)"

    printf 'PASS /%s (500, named, still serving)\n' "$route"
done

# The refusals must not be silent AND must not be the only thing on stderr --
# a listener that logged nothing would pass every check above by accident if
# the responses were being sent malformed instead of refused.
[ "$(grep -c 'refusing an invalid response' "$err")" -ge 16 ] \
    || fail "stderr (expected one refusal line per malformed record, got: $(grep -c 'refusing an invalid response' "$err"))"

# --- a handler's status goes out with ITS reason phrase. Every status but
# --- ten went out as "OK" -- `404 OK`, `403 OK` -- until 2026-11-06, found
# --- by measuring MCP's transport, which sends 202, 403, 404 and 405. A
# --- status RFC 9110 does not name gets no phrase, which HTTP allows.
for entry in "200|OK" "202|Accepted" "204|No Content" "401|Unauthorized" "403|Forbidden" \
             "404|Not Found" "405|Method Not Allowed" "409|Conflict" "429|Too Many Requests" \
             "502|Bad Gateway" "299|"; do
    c="${entry%%|*}"
    want="HTTP/1.1 $c ${entry#*|}"
    got="$(curl -s -m 5 -i "http://127.0.0.1:$port/status?c=$c" | head -1 | tr -d '\r')"
    [ "$got" = "$want" ] || fail "status line for $c (got '$got', want '$want')"
done
printf 'PASS status lines (11 statuses, each with its reason phrase)\n'

kill "$srv" 2>/dev/null || true
wait "$srv" 2>/dev/null || true

# --- the adversarial crossing: a refusal a CLIENT can trigger ---------------
# Echoing a query parameter into a header is ordinary handler code. The CRLF
# refusal is the response-splitting control; surviving it is what stops the
# control from being a remote kill switch on the default `workers: 1`.
log="$scratch/echo.log"
err="$scratch/echo.err"
timeout 60 ./gbasic --line-buffered tests/web_handler_errors/echo_header.bas \
    >"$log" 2>"$err" &
srv=$!
port="$(wait_port "$log" echo_header)"

hdr="$(curl -s -m 5 -D - -o /dev/null "http://127.0.0.1:$port/echo?v=plain" \
    | tr -d '\r' | sed -n 's/^[Xx]-[Ee]cho: //p')"
[ "$hdr" = "plain" ] \
    || fail "echo_header (a benign value did not reach the header: got '$hdr')"
printf 'PASS echo_header/benign (the value is echoed)\n'

# %0d%0a -- the split attempt. Refused, and NOT on the wire as a second header.
raw="$(curl -s -m 5 -D - -o /dev/null "http://127.0.0.1:$port/echo?v=a%0d%0aevil:%201" || true)"
grep -qi '^evil:' <<<"$raw" \
    && fail "echo_header (RESPONSE SPLIT: an injected header reached the wire)"
grep -q '500' <<<"$raw" \
    || fail "echo_header (expected 500 for the CRLF value, got: $(printf '%s' "$raw" | head -1))"
[ "$(curl -s -m 5 "http://127.0.0.1:$port/ok")" = "fine" ] \
    || fail "echo_header (a CRLF query value KILLED THE LISTENER -- remote kill switch)"
printf 'PASS echo_header/crlf (refused, not split, still serving)\n'


kill "$srv" 2>/dev/null || true
wait "$srv" 2>/dev/null || true

# --- the crossing the design's error model was never tested at: a raise
# --- inside a handler, under a supervisor that has to put it back ----------
log="$scratch/pool.log"
err="$scratch/pool.err"
timeout 120 ./gbasic --line-buffered tests/web_handler_errors/crash_pool.bas \
    >"$log" 2>"$err" &
srv=$!
port="$(wait_port "$log" crash_pool)"

# THE SAME DEFECT CLASS, found by load-testing this suite after the gate failure
# above: the port is listening before the worker pool is, and this was the one
# check here that did not wait for the fact -- the respawn check below already
# retries 50 times. At 22 busy processes on this machine it failed 3 of 3 runs.
ok_ready=""
for _ in $(seq 1 50); do
    if [ "$(curl -s -m 5 "http://127.0.0.1:$port/ok" 2>/dev/null || printf '')" = "fine" ]; then
        ok_ready=yes
        break
    fi
    sleep 0.2
done
[ -n "$ok_ready" ] \
    || fail "crash_pool (/ok did not answer before the crash)"

# Crash MORE workers than the pool has. Killing one proves nothing -- the
# survivor answers /ok instantly and a supervisor that respawns nothing looks
# identical. Outliving the pool size is what requires a replacement to have
# been made, and it is exactly where an unsupervised pool runs out of workers
# and the service goes dark for good.
# Each crash answers first (Matthew, 2026-12-01: the most informative answer,
# then the death): a 500 problem whose reference is on stderr with the trace.
answered=0
for _ in 1 2 3 4; do
    code="$(curl -s -m 5 -o "$scratch/crash.body" -w '%{http_code}' "http://127.0.0.1:$port/crash" 2>/dev/null || true)"
    if [ "$code" = 500 ] && grep -q '"code":"INTERNAL"' "$scratch/crash.body"; then
        ref="$(sed -n 's/.*reference \([0-9a-f]\{12\}\).*/\1/p' "$scratch/crash.body")"
        grep -qF "[$ref]: the handler raised: handler exploded" "$err" && answered=$((answered + 1))
    fi
    sleep 0.8
done
[ "$answered" = 4 ] \
    || fail "crash_pool (each crash answers a 500 problem with its reference on stderr first: $answered of 4; $(cat "$err"))"

grep -qF "worker died" "$err" \
    || fail "crash_pool (the supervisor never reported a death: $(cat "$err"))"

# The service must still be there, on workers that only exist because they
# were put back.
alive=""
for _ in $(seq 1 50); do
    if [ "$(curl -s -m 5 "http://127.0.0.1:$port/ok" 2>/dev/null || printf '')" = "fine" ]; then
        alive=yes
        break
    fi
    sleep 0.2
done
[ -n "$alive" ] \
    || fail "crash_pool (the pool ran out of workers -- nothing was respawned)"
printf 'PASS crash_pool (let-it-crash %d times, each answered first, and the pool puts them back)\n' 4

kill "$srv" 2>/dev/null || true
wait "$srv" 2>/dev/null || true

# A RESPONSE FOR A CLIENT THAT HAS GONE. Every case above is a response the
# program got WRONG; this is one it got right, for a request whose peer is no
# longer there -- and until 2026-12-16 it raised from the queue pump, with no
# source position, and took the listener down. On Linux that needed the request
# deadline to expire first, because a client awaiting a response is polled with
# `events = 0` and the close is never seen; on Windows WSAPoll reports POLLHUP
# for that same slot, so an ORDINARY disconnect did it, which is how a person
# pressing Stop ended a gBASIC web server there (it is what made run_tools and
# run_mcp red). The id that was never issued still raises -- that is the
# `id-unknown` case above, and the two together are what this tier asserts.
dep_log="$scratch/departed.log"
dep_err="$scratch/departed.err"
GBASIC_WEBSERVER_TIMEOUT=1 timeout 120 ./gbasic --line-buffered \
    tests/web_handler_errors/departed.bas >"$dep_log" 2>"$dep_err" &
dep_srv=$!
dep_port="$(wait_port "$dep_log" departed)"
# The tool sleeps 1.5s against a 1s deadline, so this client is reaped with a
# 504 and its slot is gone before the answer arrives.
dep_code="$(curl -s -m 20 -o /dev/null -w '%{http_code}' "http://127.0.0.1:$dep_port/?q=one" || true)"
# ... and the listener must still be there afterwards, which is the whole claim.
dep_second="$(curl -s -m 20 -o /dev/null -w '%{http_code}' "http://127.0.0.1:$dep_port/?q=two" || true)"
# WAIT FOR THE FACT, don't race the kill. The handler answers through a worker,
# so its `answered` line arrives after the request did -- that lateness IS what
# this tier is about -- and killing the server at a fixed point and then looking
# for the line measures the machine's spare capacity. Under the gate's parallel
# load on 2026-12-29 (lane 2, GBASIC_COMPILE=all) the margin went and the tier
# reported "the handler never appended its answer"; the same suite passed 8 of 8
# alone. Bounded, so a server that really never answers still fails.
for _ in $(seq 1 100); do
    grep -q '^answered ' "$dep_log" && break
    sleep 0.1
done
kill "$dep_srv" 2>/dev/null || true
wait "$dep_srv" 2>/dev/null || true
if [ "$dep_code" != "504" ]; then
    fail "departed (the first client should be reaped with 504, got $dep_code)"
elif [ -s "$dep_err" ]; then
    # STDERR FIRST, because the refusal can arrive by either road and the two
    # read differently: from the pump it has no source position, and from the
    # program's own `append` it names that line -- which is what happens while
    # another client is still connected, since the append path only checks at
    # all when the server has clients. Either way the raise is the finding, and
    # checking for the missing answer first reported it as "never appended".
    cat "$dep_err"
    fail "departed (answering a client that left must not raise)"
elif ! grep -q '^answered ' "$dep_log"; then
    cat "$dep_log"
    fail "departed (the handler never appended its answer, so nothing was measured)"
elif [ "$dep_second" = "000" ]; then
    cat "$dep_log" "$dep_err"
    fail "departed (the listener died after answering a client that had left)"
else
    printf 'PASS departed (a response for a client that left is dropped, and the listener keeps serving)\n'
fi

printf 'run_web_handler_errors: %d response cases + 3 crossings passed\n' "${#cases[@]}"
