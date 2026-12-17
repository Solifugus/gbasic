#!/usr/bin/env bash
# `mcp` -- publishing a toolset over the Model Context Protocol.
# Step 6 of docs/gbasic_ai_reference_and_primitives.md (§1.11).
#
# TWO TRANSPORTS, ONE DISPATCHER. `mcp.handle` turns a JSON-RPC request into a
# reply and does no I/O, so the stdio loop and an HTTP `server` block are thin
# wrappers over it. The PROTOCOL tier therefore needs neither transport, and
# the transport tiers test only what a transport can get wrong.
#
# Tiers:
#   PROTOCOL  the self-checking fixture. The distinction it exists for is
#             between a TOOL that failed (a result with isError -- the model
#             asked for something reasonable and can react) and a PROTOCOL
#             error (the client is malformed and cannot fix that by retrying).
#             Collapsing the two either way produces a well-formed reply that
#             means the wrong thing, so both are asserted.
#   STDIO     a real session down a pipe, the way a desktop client runs it.
#   DEADLOCK  THE SAME SESSION WITHOUT `--line-buffered`, which must TIME OUT.
#             This is a difference, not an assertion: block-buffered, the reply
#             sits in the pipe while the client waits for it and the server
#             waits for the client. Without this tier the flag looks like a
#             detail rather than the thing that makes the transport work.
#   HTTP      the same request over a `server` block must give a BYTE-IDENTICAL
#             reply to the stdio one -- which is what "one dispatcher" means,
#             and is not implied by both merely working.
#   CEILING   covered in the fixture: the mapped principal is the leak surface,
#             so a mapping wider than its declared ceiling refuses to start.
#   CONSUME   the other direction, gBASIC to gBASIC over both transports. Its
#             load-bearing check is the DECLARATION MEETING THE SERVER at
#             connect time rather than at the first call hours later, with the
#             control that a declaration the server MEETS connects.
#   VALGRIND
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -euo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
. tests/build_has.sh
if ! build_has webclient; then
    printf 'SKIP tests/run_mcp.sh (this build has no webclient, which mcp loads)\n'
    exit 0
fi
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

printf 'TIER the protocol, with no transport at all\n'
if timeout -k 5 120 ./gbasic tests/mcp_test.bas >"$work/p.out" 2>"$work/p.err"; then
    checks="$(sed -n 's/^checks: //p' "$work/p.out")"
    if ! grep -q '^mismatches: 0$' "$work/p.out"; then
        grep '^MISMATCH' "$work/p.out" || true
        fail "the fixture disagreed with itself"
    elif [ -z "$checks" ] || [ "$checks" -lt 120 ]; then
        fail "only ${checks:-0} checks ran"
    else
        pass "$checks checks"
    fi
    [ -s "$work/p.err" ] && { cat "$work/p.err"; fail "unexpected stderr"; } || true
else
    cat "$work/p.err"; fail "the fixture did not run to completion"
fi

if ! command -v python3 >/dev/null 2>&1; then
    printf '  SKIP transport tiers (needs python3)\n'
else
    printf 'TIER a real stdio session\n'
    if timeout -k 5 90 python3 tests/mcp/client.py --line-buffered >"$work/s.out" 2>"$work/s.err"; then
        if grep -q '"protocolVersion": "2025-03-26"' "$work/s.out" &&
           grep -q '^tools: get_balance,whoami,boom$' "$work/s.out" &&
           grep -q '42.00 for a1' "$work/s.out" &&
           grep -q '"text": "alice"' "$work/s.out" &&
           grep -q '^after a blank line: .*"id": 5.*alice' "$work/s.out" &&
           grep -q '^exit: 0$' "$work/s.out"; then
            pass "initialize, tools/list, tools/call, the mapped principal, a blank line skipped, exit at the end of input"
        else
            cat "$work/s.out" "$work/s.err"
            fail "the stdio session did not complete"
        fi
    else
        cat "$work/s.out" "$work/s.err"
        fail "the stdio client failed"
    fi

    printf 'TIER the same session WITHOUT --line-buffered deadlocks\n'
    # Demonstrated, not asserted. Every request must time out, and if any of
    # them answers then the flag is not doing what the transport needs it for
    # -- which would mean this whole tier had been proving nothing.
    if timeout -k 5 120 python3 tests/mcp/client.py none 2 >"$work/d.out" 2>"$work/d.err"; then
        answered=$(grep -c '"result"' "$work/d.out" || true)
        timeouts=$(grep -c 'TIMEOUT' "$work/d.out" || true)
        if [ "$answered" != "0" ]; then
            cat "$work/d.out"
            fail "block-buffered, $answered request(s) were answered; if the flag is not required then the stdio transport was never buffer-bound and this tier proves nothing"
        elif [ "$timeouts" -lt 3 ]; then
            cat "$work/d.out"
            fail "expected every request to time out, saw $timeouts"
        else
            pass "$timeouts requests timed out with no reply -- the flag is what makes the transport work"
        fi
    else
        cat "$work/d.out" "$work/d.err"
        fail "the deadlock probe did not finish"
    fi
fi

has_listen=1; build_has listen || has_listen=0
if ! command -v curl >/dev/null 2>&1 || ! command -v python3 >/dev/null 2>&1; then
    printf '  SKIP http tier (needs curl and python3)\n'
elif [ "$has_listen" = 0 ]; then
    printf '  SKIP http tier (this platform cannot listen: webserver.listen is refused)\n'
else
    printf 'TIER the HTTP transport gives the identical reply\n'
    hport="$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')"
    MCP_HTTP_PORT="$hport" timeout -k 5 60 ./gbasic --line-buffered tests/mcp/http_server.bas \
        >"$work/h.out" 2>"$work/h.err" &
    hsrv=$!
    req='{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"get_balance","arguments":{"id":"a1"}}}'
    up=0
    for _ in $(seq 1 300); do
        if curl -s -m 2 -X POST -d "$req" "http://127.0.0.1:$hport/rpc" -o "$work/http.reply" 2>/dev/null &&
           [ -s "$work/http.reply" ]; then
            up=1
            break
        fi
        sleep 0.05
    done
    kill "$hsrv" 2>/dev/null || true
    wait "$hsrv" 2>/dev/null || true
    # The same request answered by the stdio transport, for a byte comparison.
    printf '%s\n\n' "$req" | GBASIC_PATH=stdlib timeout -k 5 30 ./gbasic --line-buffered \
        tests/mcp/http_reference.bas >"$work/stdio.reply" 2>"$work/ref.err" || true
    if [ "$up" != "1" ]; then
        cat "$work/h.err" 2>/dev/null || true
        fail "the HTTP server never answered, so this tier tested nothing"
    elif [ ! -s "$work/stdio.reply" ]; then
        cat "$work/ref.err" 2>/dev/null || true
        fail "the stdio reference produced nothing to compare against"
    elif ! diff -u <(tr -d '\n' <"$work/stdio.reply") <(tr -d '\n' <"$work/http.reply") >"$work/diff" 2>&1; then
        cat "$work/diff"
        fail "the two transports gave DIFFERENT replies to one request; they are meant to share a dispatcher"
    else
        pass "the same request over HTTP and over stdio gives byte-identical JSON"
    fi
fi

printf 'TIER consuming: gBASIC as an MCP client\n'
# The other direction, tested gBASIC-to-gBASIC: our own publisher launched as a
# subprocess, and our own HTTP server. Nothing external, no network beyond
# loopback.
#
# The load-bearing check is the DECLARATION MEETING THE SERVER AT CONNECT TIME
# -- a tool the caller declared and the server does not advertise must fail when
# the connection is made, not at the first call hours later. Its control is a
# declaration the server does meet, without which "connect refuses" is satisfied
# by a client that refuses everything.
consume_url=""
chsrv=""
if [ "$has_listen" = 1 ] && command -v curl >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1; then
    cport="$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')"
    MCP_HTTP_PORT="$cport" timeout -k 5 120 ./gbasic --line-buffered tests/mcp/http_server.bas \
        >"$work/ch.out" 2>"$work/ch.err" &
    chsrv=$!
    for _ in $(seq 1 300); do
        if curl -s -m 2 -o /dev/null -X POST -d '{}' "http://127.0.0.1:$cport/rpc" 2>/dev/null; then
            consume_url="http://127.0.0.1:$cport/rpc"
            break
        fi
        sleep 0.05
    done
fi
# MCP_URL is set ONLY when there is a server: the fixture asks is_string(), and
# an empty variable is still a string -- so passing MCP_URL="" sent it to
# connect to an empty URL on every machine where the server did not come up.
mcp_url_env=()
[ -n "$consume_url" ] && mcp_url_env=(MCP_URL="$consume_url")
if env "${mcp_url_env[@]}" timeout -k 5 180 ./gbasic tests/mcp/consume_test.bas \
        >"$work/c.out" 2>"$work/c.err"; then
    cchecks="$(sed -n 's/^checks: //p' "$work/c.out")"
    want=19
    [ -n "$consume_url" ] && want=22
    if ! grep -q '^mismatches: 0$' "$work/c.out"; then
        grep '^MISMATCH' "$work/c.out" || true
        fail "the consume fixture disagreed with itself"
    elif [ -z "$cchecks" ] || [ "$cchecks" -lt "$want" ]; then
        fail "only ${cchecks:-0} consume checks ran, wanted at least $want"
    else
        if [ -n "$consume_url" ]; then
            pass "$cchecks checks over BOTH transports, gBASIC consuming gBASIC"
        else
            pass "$cchecks checks over stdio (http skipped: no curl/python3, or no listener on this platform)"
        fi
    fi
else
    grep '^MISMATCH' "$work/c.out" 2>/dev/null || true
    cat "$work/c.err"
    fail "the consume fixture did not run to completion"
fi
[ -n "$chsrv" ] && { kill "$chsrv" 2>/dev/null || true; wait "$chsrv" 2>/dev/null || true; }

printf 'TIER streamable HTTP: sessions across two workers, a bearer header, Origin\n'
# Transward §7.4 and §7.5 together, over a real `server` block with
# workers: 2. A session issued by one worker must be accepted by the other,
# which only a signed id allows; the client sends the bearer token from its
# spec's headers, and the session id and version it kept from initialize.
if [ "$has_listen" = 1 ] && command -v curl >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1; then
    sport="$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')"
    token="t-$RANDOM-$RANDOM"
    MCP_HTTP_PORT="$sport" MCP_TOKEN="$token" MCP_SECRET="test-secret-of-at-least-32-bytes!!" \
        timeout -k 5 120 ./gbasic --line-buffered tests/mcp/streamable_server.bas >"$work/st.out" 2>"$work/st.err" &
    ssrv=$!
    surl="http://127.0.0.1:$sport/mcp"
    up=0
    for _ in $(seq 1 300); do
        code="$(curl -s -m 2 -o /dev/null -w '%{http_code}' -X POST -d '{}' "$surl" 2>/dev/null || true)"
        [ "$code" = "401" ] && { up=1; break; }
        sleep 0.05
    done
    if [ "$up" != 1 ]; then
        cat "$work/st.err"
        fail "the streamable server never answered, so this tier tested nothing"
    else
        # The floor is 8, not 9, and the two-worker claim is asked for by name
        # instead. It is the one check the fixture may decline to make -- where
        # the operating system gives every serial call to the same acceptor it
        # says so rather than failing (see streamable_client.bas) -- and a floor
        # of 9 turned that honest skip back into a red suite on Windows. The
        # floor still does its own job, which is to catch a fixture that stops
        # part way, and requiring the line to be EITHER the check or the skip
        # stops the claim disappearing in silence.
        if MCP_URL="$surl" MCP_TOKEN="$token" timeout -k 5 120 ./gbasic tests/mcp/streamable_client.bas \
                >"$work/sc.out" 2>"$work/sc.err" &&
           grep -q '^mismatches: 0$' "$work/sc.out" &&
           sc_checks="$(sed -n 's/^checks: //p' "$work/sc.out")" &&
           [ "${sc_checks:-0}" -ge 8 ] &&
           { grep -q 'two workers served the one session' "$work/sc.out" ||
             grep -q '^SKIP two workers' "$work/sc.out"; }; then
            if grep -q '^SKIP two workers' "$work/sc.out"; then
                pass "$sc_checks client checks: one session, the header sent (two workers UNMEASURED here, said so)"
            else
                pass "$sc_checks client checks: two workers, one session, the header sent"
            fi
        else
            grep MISMATCH "$work/sc.out" || true
            cat "$work/sc.err"
            fail "the streamable client did not pass"
        fi
        init='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"curl","version":"1"}}}'
        line="$(curl -s -i -m 5 -X POST -H "Authorization: Bearer $token" -H 'Origin: https://evil.example' \
                -d "$init" "$surl" | head -1 | tr -d '\r')"
        [ "$line" = "HTTP/1.1 403 Forbidden" ] && pass "a browser origin not allowed: $line" \
            || fail "an origin not allowed answered '$line', not 403 Forbidden"
        line="$(curl -s -i -m 5 -X POST -H "Authorization: Bearer $token" -H 'Origin: https://app.example' \
                -d "$init" "$surl" | tr -d '\r' | grep -i '^mcp-session-id:' | head -1)"
        [ -n "$line" ] && pass "an allowed origin is served, and given a session" \
            || fail "an allowed origin got no session id"
        sidv="${line#*: }"
        line="$(curl -s -i -m 5 -X POST -H "Authorization: Bearer $token" -H "Mcp-Session-Id: $sidv" \
                -d '{"jsonrpc":"2.0","method":"notifications/initialized"}' "$surl" | head -1 | tr -d '\r')"
        [ "$line" = "HTTP/1.1 202 Accepted" ] && pass "a notification: $line" \
            || fail "a notification answered '$line', not 202 Accepted"
        line="$(curl -s -i -m 5 -H "Authorization: Bearer $token" "$surl" | head -1 | tr -d '\r')"
        [ "$line" = "HTTP/1.1 405 Method Not Allowed" ] && pass "GET: $line" \
            || fail "GET answered '$line', not 405"

        # §51.2's OWED CHECK, in the shape that needs no distribution at all.
        # The claim is that a session is a SIGNED ID WITH NO SERVER-SIDE TABLE,
        # checked by whoever gets the request. The two-worker form of it cannot
        # be REQUIRED: where the operating system hands every serial call to
        # whichever acceptor is ready, that is the same one 500 times running,
        # and the fixture above rightly reports it unmeasured (win11,
        # 2026-12-16). A RESTART asks the identical question and answers it
        # every time -- a server process that has NEVER SEEN this session must
        # still accept it -- so the claim is now checked on every platform.
        kill "$ssrv" 2>/dev/null || true
        wait "$ssrv" 2>/dev/null || true
        ssrv=""
        note='{"jsonrpc":"2.0","method":"notifications/initialized"}'
        restart_says() {    # secret -> the status line a kept session gets
            local port pid code
            port="$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')"
            MCP_HTTP_PORT="$port" MCP_TOKEN="$token" MCP_SECRET="$1" \
                timeout -k 5 120 ./gbasic --line-buffered tests/mcp/streamable_server.bas \
                    >"$work/re.out" 2>"$work/re.err" &
            pid=$!
            for _ in $(seq 1 300); do
                code="$(curl -s -m 2 -o /dev/null -w '%{http_code}' -X POST -d '{}' \
                        "http://127.0.0.1:$port/mcp" 2>/dev/null || true)"
                [ "$code" = "401" ] && break
                sleep 0.05
            done
            if [ "$code" != "401" ]; then printf 'NOTUP\n'
            else
                curl -s -i -m 5 -X POST -H "Authorization: Bearer $token" \
                     -H "Mcp-Session-Id: $sidv" -d "$note" \
                     "http://127.0.0.1:$port/mcp" | head -1 | tr -d '\r'
            fi
            kill "$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
        }
        line="$(restart_says 'test-secret-of-at-least-32-bytes!!')"
        [ "$line" = "HTTP/1.1 202 Accepted" ] \
            && pass "a session issued by a process that is GONE is accepted by one that never saw it: $line" \
            || fail "a restarted server answered '$line', not 202 Accepted -- a signed session is being kept in a table somewhere"
        # THE CONTROL, without which "accepted" could mean "never checked":
        # the same id presented to a server signing with a different key.
        line="$(restart_says 'ANOTHER-secret-of-at-least-32-bytes!')"
        [ "$line" = "HTTP/1.1 404 Not Found" ] \
            && pass "CONTROL: the same id under another signing key is refused: $line" \
            || fail "CONTROL: another signing key answered '$line', not 404 -- the signature is not being checked"
    fi
    [ -n "${ssrv:-}" ] && { kill "$ssrv" 2>/dev/null || true; wait "$ssrv" 2>/dev/null || true; }
else
    printf '  SKIP streamable HTTP (needs a listener, curl and python3 -- NOT measured)\n'
fi

printf 'TIER valgrind\n'
if vg_available; then
    if vg_run ./gbasic tests/mcp_test.bas >/dev/null 2>"$work/vg.err"; then
        pass "no definite leak or invalid access"
    else
        cat "$work/vg.err"; fail "valgrind"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

[ "$status" -ne 0 ] && exit 1
printf 'PASS tests/run_mcp.sh\n'
