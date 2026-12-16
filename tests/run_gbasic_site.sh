#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail

cd "$(dirname "$0")/.."

if [[ "${GBASIC_SITE_TEST:-1}" != "1" ]]; then
    printf 'SKIP examples/gbasic_site/site.bas (GBASIC_SITE_TEST is disabled)\n'
    exit 0
fi

if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP examples/gbasic_site/site.bas (python3 is unavailable)\n'
    exit 0
fi

make
. tests/build_has.sh
if ! build_has listen; then
    printf 'SKIP tests/run_gbasic_site.sh (this platform cannot listen: webserver.listen is refused)\n'
    exit 0
fi

port_file="examples/gbasic_site/tmp_port.txt"
server_port_file="examples/gbasic_site/server_port.txt"
server_port_backup="$(mktemp)"
had_server_port=0
server_stdout="$(mktemp)"
server_stderr="$(mktemp)"
client_stdout="$(mktemp)"
client_stderr="$(mktemp)"
launcher_out="$(mktemp)"
stop_marker="$(mktemp -u)"
server_pid=""

cleanup() {
    if [[ -n "$server_pid" ]]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
    fi
    if [[ "$had_server_port" == "1" ]]; then
        cp "$server_port_backup" "$server_port_file"
    else
        rm -f "$server_port_file"
    fi
    rm -f "$port_file" "$server_stdout" "$server_stderr" "$client_stdout" "$client_stderr"
    rm -f "$server_port_backup" "$launcher_out" "$stop_marker"
}
trap cleanup EXIT

if [[ -e "$server_port_file" ]]; then
    cp "$server_port_file" "$server_port_backup"
    had_server_port=1
fi
rm -f "$port_file"
# THE SERVER IS STARTED BY A SUPERVISOR, not by this shell, because the stop
# below is `process.stop` -- the language's own verb -- rather than the shell's
# signal. `kill -TERM` is the supported road on POSIX only and is still asserted
# in its own phase at the end; on Windows Cygwin cannot deliver a signal to a
# native .exe, so MSYS2's `kill` calls TerminateProcess and this suite was
# asserting that an UNSUPPORTED stop is graceful (exit 143, measured on win11
# 2026-12-16). The supervisor road holds on both, which is what makes it the
# primary assertion. The launcher inherits this environment and merges nothing.
GBASIC_SITE_PORT=0 GBASIC_WEBSERVER_TIMEOUT=0.2 GBASIC_PATH=stdlib \
    ./gbasic tests/gbasic_site_launcher.bas \
    ./gbasic "$server_stdout" "$server_stderr" "$stop_marker" \
    >"$launcher_out" 2>&1 &
server_pid=$!

for _ in {1..100}; do
    if [[ -s "$port_file" ]]; then
        break
    fi
    if ! kill -0 "$server_pid" 2>/dev/null; then
        printf 'FAIL examples/gbasic_site/site.bas (server exited before publishing its port)\n'
        cat "$server_stderr"
        exit 1
    fi
    sleep 0.05
done

if [[ ! -s "$port_file" ]]; then
    printf 'FAIL examples/gbasic_site/site.bas (server did not publish its port)\n'
    exit 1
fi

port="$(cat "$port_file")"
if ! python3 tests/gbasic_site_client.py "$port" >"$client_stdout" 2>"$client_stderr"; then
    cat "$client_stderr"
    exit 1
fi

# THE STOP IS A SIGNAL, NOT A ROUTE, and that is the half this tier gained when
# the site moved onto a `server` block. It used to be shut down by an
# unauthenticated GET /shutdown -- a remote kill switch, in the file people are
# most likely to copy. A block server's supported soft stop is SIGTERM: the
# `on drain` hook runs and the process exits ITSELF with code 0. All three are
# asserted, because a server killed by the trap would look identical to one
# that drained, and a hook that never ran would too.
: > "$stop_marker"
if wait "$server_pid"; then :; fi
server_pid=""

# The supervisor prints the child's own status, so this reads what the SERVER
# did rather than what the shell saw happen to it.
server_status="$(sed -n 's/^exit_code=//p' "$launcher_out" | tr -d '\r')"
if [[ "$server_status" != "0" ]]; then
    printf 'FAIL examples/gbasic_site/site.bas (process.stop gave exit %s, want 0)\n' "${server_status:-<nothing printed>}"
    cat "$launcher_out"
    cat "$server_stderr"
    exit 1
fi

if ! grep -q 'gbasic_site draining' "$server_stdout"; then
    printf 'FAIL examples/gbasic_site/site.bas (the on drain hook did not run)\n'
    cat "$server_stdout"
    exit 1
fi

if [[ -s "$server_stderr" ]]; then
    cat "$server_stderr"
    exit 1
fi

# A golden mismatch must FAIL. `if diff ...; then PASS; fi` prints the diff and
# then exits 0, because `set -e` does not fire on a command in an `if`
# condition -- so this suite reported OK to run_all.sh on a moved golden, which
# is a gate that cannot go red.
if ! diff -u tests/gbasic_site_client.out "$client_stdout"; then
    printf 'FAIL examples/gbasic_site/site.bas (output does not match the golden)\n'
    exit 1
fi
# AND THE SIGNAL ROAD, WHERE THERE IS ONE. SIGTERM draining a block server is a
# documented POSIX contract and was this suite's only assertion until
# 2026-12-16; it is kept, as its own phase, so moving the primary assertion to
# `process.stop` does not quietly drop it. Windows is left out because it has no
# POSIX signal for a native binary to catch -- a divergence of the PLATFORM, not
# a capability of this machine, which is the one case tests/premise.sh's own
# header says to answer by asking which platform this is. No client traffic
# here: what is under test is the stop, and the serving is proven above.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        printf 'SKIP the SIGTERM phase (no POSIX signal reaches a native binary here, so `kill` would be TerminateProcess and a graceful stop could not be told from a killed one)\n'
        ;;
    *)
        rm -f "$port_file"
        : > "$server_stdout"
        : > "$server_stderr"
        GBASIC_SITE_PORT=0 GBASIC_WEBSERVER_TIMEOUT=0.2 GBASIC_PATH=stdlib \
            ./gbasic --line-buffered examples/gbasic_site/site.bas \
            >"$server_stdout" 2>"$server_stderr" &
        server_pid=$!
        for _ in $(seq 1 200); do
            [[ -s "$port_file" ]] && break
            kill -0 "$server_pid" 2>/dev/null || break
            sleep 0.05
        done
        if [[ ! -s "$port_file" ]]; then
            printf 'FAIL the SIGTERM phase (the server did not publish its port)\n'
            cat "$server_stderr"
            exit 1
        fi
        kill -TERM "$server_pid"
        term_status=0
        wait "$server_pid" || term_status=$?
        server_pid=""
        if [[ "$term_status" != "0" ]]; then
            printf 'FAIL the SIGTERM phase (exit %s, want 0: the drain hook exits the process itself)\n' "$term_status"
            cat "$server_stderr"
            exit 1
        fi
        if ! grep -q 'gbasic_site draining' "$server_stdout"; then
            printf 'FAIL the SIGTERM phase (the on drain hook did not run)\n'
            cat "$server_stdout"
            exit 1
        fi
        printf 'PASS the SIGTERM phase (drained and exited 0 by itself)\n'
        ;;
esac

printf 'PASS examples/gbasic_site/site.bas\n'
