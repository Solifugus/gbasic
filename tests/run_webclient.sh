#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail

cd "$(dirname "$0")/.."

if [[ "${GBASIC_WEBCLIENT_TEST:-1}" != "1" ]]; then
    printf 'SKIP tests/webclient_integration.bas (GBASIC_WEBCLIENT_TEST is disabled)\n'
    exit 0
fi

if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP tests/webclient_integration.bas (python3 is unavailable)\n'
    exit 0
fi

make

. tests/build_has.sh
if ! build_has webclient; then
    printf 'SKIP tests/webclient_integration.bas (this build has no webclient)\n'
    exit 0
fi

ready_file="$(mktemp)"
server_error="$(mktemp)"
stdout_file="$(mktemp)"
stderr_file="$(mktemp)"
server_pid=""

cleanup() {
    if [[ -n "$server_pid" ]]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
    fi
    rm -f "$ready_file" "$server_error" "$stdout_file" "$stderr_file"
}
trap cleanup EXIT

python3 tests/webclient_fixture.py --port 18765 >"$ready_file" 2>"$server_error" &
server_pid=$!

for _ in {1..50}; do
    if grep -q '^READY$' "$ready_file"; then
        break
    fi
    if ! kill -0 "$server_pid" 2>/dev/null; then
        printf 'SKIP tests/webclient_integration.bas (loopback networking unavailable)\n'
        exit 0
    fi
    sleep 0.05
done

if ! grep -q '^READY$' "$ready_file"; then
    printf 'SKIP tests/webclient_integration.bas (fixture server did not start)\n'
    exit 0
fi

if ./gbasic tests/webclient_integration.bas >"$stdout_file" 2>"$stderr_file"; then
    if diff -u tests/webclient_integration.out "$stdout_file"; then
        printf 'PASS tests/webclient_integration.bas\n'
    else
        exit 1
    fi
else
    status=$?
    cat "$stderr_file"
    exit "$status"
fi

# TIER downgrade (docs/compatibility_1_0.md §5.2 question 7, ruled 2026-12-03):
# a request begun over https follows redirects only to https, in webclient and
# in http. It followed one to http, and the plain server received the request
# (measured), a 307's body included. tests/downgrade/servers.py serves https
# with a certificate made here (trusted through GBASIC_TEST_CA_FILE) beside a
# plain server that LOGS every request it gets: the log must hold only the one
# requests the program sent to http itself (/up twice, as http: and HTTP:,
# an upgrade, still followed).
printf 'TIER downgrade\n'
if ! command -v openssl >/dev/null 2>&1; then
    printf 'SKIP downgrade: no openssl to make a certificate\n'
else
    dg="$(mktemp -d)"
    dg_pid=""
    dg_cleanup() {
        if [[ -n "$dg_pid" ]]; then kill "$dg_pid" 2>/dev/null || true; wait "$dg_pid" 2>/dev/null || true; fi
        rm -rf "$dg"
        cleanup
    }
    trap dg_cleanup EXIT
    openssl req -x509 -newkey rsa:2048 -nodes -keyout "$dg/key.pem" -out "$dg/cert.pem" -days 1 \
        -subj /CN=127.0.0.1 -addext subjectAltName=IP:127.0.0.1 2>/dev/null
    python3 tests/downgrade/servers.py "$dg/ports" "$dg/cert.pem" "$dg/key.pem" "$dg/plain.log" 2>"$dg/server.err" &
    dg_pid=$!
    for _ in {1..100}; do [[ -e "$dg/ports" ]] && break; sleep 0.05; done
    if [[ ! -e "$dg/ports" ]]; then
        printf 'FAIL downgrade: the fixture servers did not start: %s\n' "$(head -3 "$dg/server.err")"
        exit 1
    fi
    read -r hs hp < "$dg/ports"
    HTTPS_PORT="$hs" HTTP_PORT="$hp" GBASIC_TEST_CA_FILE="$dg/cert.pem" \
        ./gbasic tests/downgrade/downgrade.bas >"$dg/out" 2>"$dg/err" || true
    sed -e "s/127\.0\.0\.1:$hs/<https>/g" -e "s/127\.0\.0\.1:$hp/<http>/g" "$dg/out" >"$dg/out.norm"
    if diff -u tests/downgrade/downgrade.out "$dg/out.norm" && [[ ! -s "$dg/err" ]]; then
        printf 'ok   downgrade: refused in both clients, naming follow: false; https->https and http->https followed\n'
    else
        printf 'FAIL downgrade: output differs or stderr: %s\n' "$(head -3 "$dg/err")"
        exit 1
    fi
    if [[ "$(cat "$dg/plain.log")" == $'GET /up \nGET /up ' ]]; then
        printf 'ok   downgrade: the plain server received only the request sent to it (no secret in clear text)\n'
    else
        printf 'FAIL downgrade: the plain server received:\n%s\n' "$(cat "$dg/plain.log")"
        exit 1
    fi
fi
