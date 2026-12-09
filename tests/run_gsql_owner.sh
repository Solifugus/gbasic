#!/bin/bash
# G-SQL's OWNER AND PROTOCOL (include/gsql_wire.h, include/gsql_owner.h,
# include/gsql_client.h; src/gsql/wire.c, owner.c, client.c;
# docs/gsql_owner_design.md), Phase 1's second increment: the one process that
# opens a database and serves every client over a local socket
# (docs/gsql_design.md §6.1, §6.5), and the client side that reaches it or
# starts it.
#
# THE OWNER IS GIVEN A SERVICE FOR ITS STATEMENTS, and there is no SQL layer
# yet, so tests/gsql/owner_test.c supplies a trivial one (put, get, scan...)
# that is never shipped. What is under test is everything the OWNER does
# around it: the handshake, transactions, the one writer and its queue,
# cursors and batches, CANCEL, timeouts, a dropped connection, a half-sent
# frame, a client that never reads, a race to become the owner, symlinks,
# stale sockets, a runtime directory someone else could reach, the owner
# killed, and how long an owner lives (gsql_owner_lifetime_design.md).
#
# Each tier runs real processes: an owner is the test binary re-executed,
# detached from the client that started it, and stopping by itself once it
# has had no connection for its linger. The runtime directory is a
# short one under /tmp, because a local socket's path is limited to 108 bytes
# and a suite's work directory need not be (the owner refuses a longer one by
# name, which the paths tier asserts). The suite ends by asserting that NO
# owner outlived it.
#
# The cost tier reports the round trip against the same point read in
# process; §6.1's gate is about 20 us added, asserted only with
# GSQL_OWNER_COST_STRICT=1, since an absolute bound under a parallel gate
# measures the machine.
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"   # premise_time_claims, premise_leak_scan
set -uo pipefail
cd "$(dirname "$0")/.."

work="$(mktemp -d)"
rt="$(mktemp -d /tmp/gsql-rt.XXXXXX)"
chmod 700 "$rt"
# Nothing here kills by pattern: an owner stops by itself after its linger.
# That is the property under test, so the last tier asserts it rather than a
# cleanup papering over it.
cleanup() {
    rm -rf "$work" "$rt"
}
trap cleanup EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

CC=${CC:-cc}
if ! command -v "$CC" >/dev/null 2>&1; then
    printf 'SKIP run_gsql_owner (no C compiler -- the owner was NOT measured)\n'
    exit 0
fi
FLAGS="-std=c11 -Wall -Wextra -Wpedantic -Werror -Iinclude -Isrc/gsql"
ENGINE="src/gsql/lsm.c src/gsql/lease.c src/gsql/store_common.c src/gsql/store_util.c src/gsql/io.c src/gsql/io_sim.c"
# WINDOWS (MSYS2): platform_win32.c and Windows' libraries, and the tiers'
# children are the test run again rather than forked (tests/gsql/owner_test.c,
# "processes, pipes and sockets"). An owner is a native process MSYS's pgrep
# cannot see, so the leftovers tier asks Windows, as run_gsql_sql does.
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) native_win=1 ;; *) native_win=0 ;; esac
if [ "$native_win" = 1 ]; then
    PLATFORM_SRC=src/platform_win32.c
    WINLIBS=$(make -s print-ldlibs)
else
    PLATFORM_SRC=src/platform_posix.c
    WINLIBS=""
fi
LAYER="src/gsql/owner.c src/gsql/client.c src/gsql/wire.c src/gsql/v3.c src/gsql/table.c src/gsql/hnsw.c src/gsql/xsort.c src/gsql/key.c $PLATFORM_SRC"
SAN=""
printf 'int main(void){return 0;}\n' > "$work/probe.c"
# A SANITIZER MUST RUN, NOT ONLY BUILD: on riscv64 GCC 13's AddressSanitizer
# builds and then cannot start any program on a kernel using sv48 (its shadow
# assumes sv39), and every tier died in the sanitizer's own start-up as
# "the sanitizers objected" (2026-11-10). So the probe is run, and without a
# working ASan this says so and keeps UBSan.
if "$CC" -fsanitize=address,undefined -o "$work/probe" "$work/probe.c" 2>/dev/null &&
   "$work/probe" >/dev/null 2>&1; then
    SAN="-fsanitize=address,undefined -fno-omit-frame-pointer"
elif "$CC" -fsanitize=undefined -o "$work/probe" "$work/probe.c" 2>/dev/null &&
     "$work/probe" >/dev/null 2>&1; then
    SAN="-fsanitize=undefined -fno-omit-frame-pointer"
    printf 'NOTE AddressSanitizer cannot run a program here, so memory errors are not measured (UBSan only)\n'
fi
premise_leak_scan
bounded() { timeout -k 5 "$1" "${@:2}"; }

printf 'TIER build: the owner, the client and their test, -Wpedantic -Werror\n'
# shellcheck disable=SC2086
if "$CC" $FLAGS -g -O1 $SAN -o "$work/owner_test" tests/gsql/owner_test.c $LAYER $ENGINE -lm $WINLIBS 2> "$work/build.err" &&
   "$CC" $FLAGS -O2 -o "$work/owner_cost" tests/gsql/owner_test.c $LAYER $ENGINE -lm $WINLIBS 2>> "$work/build.err"; then
    pass "owner_test${SAN:+ (under ASan and UBSan)} and owner_cost (-O2)"
else
    head -8 "$work/build.err"
    fail "the owner did not compile cleanly"
    printf 'run_gsql_owner: FAILED (nothing below was run)\n'
    exit 1
fi

export XDG_RUNTIME_DIR="$rt"

# one tier: a mode, what it claims, and its bound
tier() {
    local mode=$1 claim=$2 limit=$3; shift 3
    local dir="$work/$mode"
    mkdir -p "$dir"
    printf 'TIER %s: %s\n' "$mode" "$claim"
    local out rc
    # to a FILE, not a command substitution: an owner that outlived its test
    # process would hold the substitution's pipe open, and the suite would
    # wait on it for ever instead of reporting the leak below
    bounded "$limit" "$work/owner_test" "$mode" "$dir" "$@" >"$work/$mode.out" 2>"$work/$mode.err"
    rc=$?
    out=$(cat "$work/$mode.out")
    local last
    last=$(printf '%s\n' "$out" | tail -1)
    if grep -q 'runtime error\|ERROR: AddressSanitizer\|ERROR: LeakSanitizer' "$work/$mode.err"; then
        grep -m3 'runtime error\|ERROR: AddressSanitizer\|ERROR: LeakSanitizer' "$work/$mode.err"
        fail "$mode: the sanitizers objected"
    fi
    if [ "$rc" = 124 ] || [ "$rc" = 137 ]; then
        printf '%s\n' "$out" | grep MISMATCH | head -10
        fail "$mode: did not finish within ${limit}s -- a hang, reported as one"
        return
    fi
    case "$last" in
        "ok "*" 0 mismatches") pass "$mode: $last" ;;
        *) printf '%s\n' "$out" | grep MISMATCH | head -10; fail "$mode: $last" ;;
    esac
    printf '%s\n' "$out" | grep -v '^ok \|^MISMATCH' | sed 's/^/       /'
}

printf 'TIER wire: frames split at every byte, coalesced, at the limit and past it\n'
bounded 60 "$work/owner_test" wire >"$work/wire.out" 2>&1
out=$(cat "$work/wire.out")
last=$(printf '%s\n' "$out" | tail -1)
case "$last" in
    "ok "*" 0 mismatches") pass "wire: $last" ;;
    *) printf '%s\n' "$out" | grep MISMATCH | head -10; fail "wire: $last" ;;
esac

tier protocol "the handshake, transactions, the writer queue, CANCEL, cursors, pipelining, refusals" 120
tier noservice "an owner with no SQL layer refuses statements by name and still runs transactions" 60
tier timeouts "an idle writer, snapshot and cursor are ended, each beside one that is kept alive" 60
tier stall "half a frame and an unread backlog stall nobody, and nothing is lost" 120
tier race "24 clients find no owner at once, 20 times over, and each time exactly one owner results" 300 24 20
tier paths "the socket is in the database directory: a symlink finds the same owner, a stale socket is replaced, a long path works, a filesystem with no sockets falls back to the checked runtime directory" 60
tier handoff "the owner killed: the transaction fails, commits survive, nothing is retried; SIGTERM replays nothing" 60
tier lifetime "an owner outlives the program that started it while anybody uses it, then stops after its linger" 90
# THROUGHPUT AGAINST A 5 MS SYNC is a speed claim: where the CPU is ~50x
# slower the CPU's share swamps the sync's and the ratio is the machine's
if ! premise_time_claims; then
    printf 'TIER group: SKIP at GATE_TIME_SCALE=%s -- how far commits share syncs was NOT measured\n' "$GATE_TIME_SCALE"
else
tier group "commits share syncs: eight clients at 5 ms a sync make several times one client's commits, one client waits for nothing more, and a failed sync fails every commit it covered" 120
fi
tier lease "where the flock is local to each machine: a second machine is refused, takes a dead lease only after watching it, and an owner whose lease was taken writes nothing" 120
tier window "a client that connects while an owner stops (its socket gone, its lock still held) is served when that owner finishes, not after a 10 s wait" 120
tier busygone "a client told busy whose winner then went is served at once, a connect and close is not a new owner's first client, and six lost starts in a row are retried rather than given up on (G20-15, each made to happen)" 60
if [ "$native_win" = 1 ]; then
    # forked readers are POSIX's; on Windows the owner answers every read
    # itself (docs/gsql_windows_design.md §6), so there is nothing to test
    printf 'TIER readers\n  SKIP readers (Windows: no forked readers, the owner answers every read -- NOT measured here)\n'
else
    tier readers "a read still working after its first slice is finished by a forked reader the client cannot tell from the owner: the owner stays free beside it, CANCEL and a closed cursor kill it, a killed reader is LOST for its one read, its snapshot is the fork, a read in a transaction stays sliced, the reader dies with a stopped or killed owner, and the cap slices what is past it" 120
fi
tier churn "eight clients open, ping and close 100 times each at linger 0, owners coming and going under them: every open is served within 2 s (gdash's G20-15 waited 10 s for an owner that had gone)" 120 8 100

printf 'TIER cost: the round trip against the same point read in process (-O2, no sanitizers)\n'
mkdir -p "$work/costdir"
bounded 120 "$work/owner_cost" cost "$work/costdir" 20000 >"$work/cost.out" 2>&1
out=$(cat "$work/cost.out")
last=$(printf '%s\n' "$out" | tail -1)
case "$last" in
    "ok "*" 0 mismatches") pass "cost: $(printf '%s\n' "$out" | grep '^cost' | sed 's/^cost //')" ;;
    *) printf '%s\n' "$out" | grep MISMATCH | head -5; fail "cost: $last" ;;
esac

printf 'TIER leftovers: no owner outlives the suite\n'
# an owner stops by itself once its linger (3 s by default) has passed with
# nobody connected, so this waits for that rather than a moment
find_left() {   # owner_test processes whose command line names this run's work directory
    if [ "$native_win" = 1 ]; then
        # an owner's command line holds the path as the client gave it, in
        # either spelling
        local wwork
        wwork=$(cygpath -m "$work")
        powershell.exe -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='owner_test.exe'\" | ForEach-Object { [string]\$_.ProcessId + ' ' + (\$_.CommandLine -replace '\"','') }" \
            2>/dev/null | tr -d '\r' | grep -F -e "$work/" -e "$wwork/" | cut -d' ' -f1 | tr '\n' ' '
    else
        pgrep -f "$work/" | tr '\n' ' '
    fi
}
left=""
# each Windows look starts PowerShell, about a second, so it looks less often
# over the same ten seconds
if [ "$native_win" = 1 ]; then looks=10 pause=1; else looks=100 pause=0.1; fi
for _ in $(seq 1 "$looks"); do
    left=$(find_left)
    [ -z "${left// /}" ] && left="" && break
    sleep "$pause"
done
if [ -z "$left" ]; then
    pass "no owner process is left"
else
    fail "owner processes outlived their clients: $left (killed now, by these PIDs, after the failure is recorded)"
    # a stuck owner never stops by itself, and one left behind spun for 35
    # hours under every timing tier that ran after it (2026-11-02)
    for pid in $left; do
        if [ "$native_win" = 1 ]; then
            taskkill.exe //F //PID "$pid" >/dev/null 2>&1
        else
            kill -9 "$pid" 2>/dev/null
        fi
    done
fi

if [ "$status" = 0 ]; then
    printf 'run_gsql_owner: all checks passed\n'
else
    printf 'run_gsql_owner: FAILED\n'
fi
exit "$status"
