#!/usr/bin/env bash
# GATE-LANE: serial -- drives 4400 requests and watches the server's resident
# memory while it serves, which wants a machine that is not thrashing: the
# readings are this process's own, but the batches' timeouts are not
# THE SUSTAINED SERVER WORKLOAD (Matthew's release criteria, 2026-12-15:
# "sustained server workload testing", docs/windows_port_status.md §50.8).
#
# THE CLAIM: a gBASIC web server's memory stabilises after warm-up. Strings,
# arrays, records and request contexts are built and dropped on every request,
# thousands of times over, and what the runtime gives back it must give back
# for good.
#
# WHO DOES THE MEASURING, and why it is not gBASIC. A program cannot watch its
# own resident memory here: `process.info(pid)` answers
# `{ pid, alive, started, command }` and nothing about memory, and
# `peak_memory` exists only for a child that was REAPED and had a limit --
# neither of which describes a server that is still serving. So the meter is
# the platform's (premise_live_rss), and a machine without one says nothing was
# measured rather than guessing.
#
# AND THE CONTROL IS NOT OPTIONAL. A harness that watches memory and sees none
# growing has proved nothing until it has been shown growing memory and
# reported it: tests/web_sustained/leak.bas is app.bas with one difference --
# every request's work is KEPT -- and the same sampling and the same bound must
# call it a leak. If it does not, the bound is too loose and the green above it
# means nothing.
#
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"
set -uo pipefail

cd "$(dirname "$0")/.."

make >/dev/null
export GBASIC_PATH=stdlib
status=0
pass() { printf 'PASS %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; status=1; }

if ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP run_web_sustained (needs curl to drive the load)\n'
    exit 0
fi
. tests/build_has.sh
if ! build_has listen; then
    printf 'SKIP run_web_sustained (this platform cannot listen: webserver.listen is refused)\n'
    exit 0
fi
if ! premise_live_rss; then
    printf 'SKIP run_web_sustained (no meter for a LIVE process on this machine, so a server that is still serving cannot be watched -- nothing about sustained memory was measured)\n'
    exit 0
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# One curl call per batch, many URLs, so the cost is the server's and not the
# shell's: 2000 curl spawns took longer than the whole measurement.
batch_urls() { # port count path... -> the URL list
    local port="$1" n="$2"; shift 2
    local i p
    for i in $(seq 1 "$n"); do
        for p in "$@"; do
            printf 'http://127.0.0.1:%s/%s\n' "$port" "$p"
        done
    done
}

# Returns: the samples, one resident-kB reading per batch, on stdout.
run_load() { # fixture label -> samples
    local fixture="$1" label="$2"
    local log="$work/$label.log" err="$work/$label.err"
    timeout 300 ./gbasic --line-buffered "$fixture" >"$log" 2>"$err" &
    local srv=$! port="" pid="" i
    for i in $(seq 1 200); do
        port="$(sed -n 's/^PORT //p' "$log" | tr -d '\r' | head -1)"
        pid="$(sed -n 's/^PID //p' "$log" | tr -d '\r' | head -1)"
        [ -n "$port" ] && [ -n "$pid" ] && break
        sleep 0.05
    done
    if [ -z "$port" ] || [ -z "$pid" ]; then
        kill "$srv" 2>/dev/null
        printf 'NOPORT\n'
        return
    fi
    # THE TIER'S OWN PREMISE, asked of the thing it will measure: one reading
    # of THIS server before any load. premise_live_rss asks whether the SHELL
    # can be metered, and on Windows the shell is a Cygwin process that can
    # while the native server it started is a different question entirely --
    # so without this, a meter that cannot see the server reported a server
    # that had died, which is a defect in gBASIC and was not one.
    if [ -z "$(premise_rss_kb "$pid")" ]; then
        kill "$srv" 2>/dev/null
        wait "$srv" 2>/dev/null
        printf 'NOMETER\n'
        return
    fi
    batch_urls "$port" 50 text list record mixed >"$work/$label.urls"
    # warm-up: the first allocations grow arenas that are then reused, so a
    # reading taken before them would call ordinary start-up a leak.
    # `-o /dev/null` applies to the FIRST url only; with 200 of them the other
    # 199 bodies went to stdout and were read as memory samples. The shell's
    # own redirection covers them all.
    curl -s -m 120 $(cat "$work/$label.urls") >/dev/null 2>&1
    curl -s -m 120 $(cat "$work/$label.urls") >/dev/null 2>&1
    for i in $(seq 1 10); do
        curl -s -m 120 $(cat "$work/$label.urls") >/dev/null 2>&1
        local kb
        # THE SERVER'S OWN PID, which it announced: `$!` is `timeout`'s, and
        # sampling that gave ten identical readings and called the deliberate
        # leak flat.
        kb="$(premise_rss_kb "$pid")"
        if [ -z "$kb" ]; then
            printf 'DIED\n'
            break
        fi
        printf '%s\n' "$kb"
    done
    kill "$srv" 2>/dev/null
    wait "$srv" 2>/dev/null
}

# growth, as a percentage of the first half's mean, from the samples on stdin
growth_pct() {
    awk '{ v[NR] = $1 } END {
        if (NR < 6) { print "SHORT"; exit }
        h = int(NR / 2); a = 0; b = 0
        for (i = 1; i <= h; i++) a += v[i]
        for (i = h + 1; i <= NR; i++) b += v[i]
        a /= h; b /= (NR - h)
        printf "%d %d %d\n", a, b, (a > 0 ? (b - a) * 100 / a : 0)
    }'
}

printf -- '-- the workload: strings, arrays, records and request contexts, 2200 requests\n'
samples="$(run_load tests/web_sustained/app.bas app)"
case "$samples" in
    *NOPORT*)  cat "$work/app.err"; fail "the server never announced its port"; samples="" ;;
    *NOMETER*) printf 'SKIP run_web_sustained (the meter here cannot read pid %s, the server\x27s own -- nothing about sustained memory was measured)\n' \
                   "$(sed -n 's/^PID //p' "$work/app.log" | tr -d '\r' | head -1)"
               exit 0 ;;
    *DIED*)    cat "$work/app.err"; fail "the server died during the load"; samples="" ;;
esac
app_pct=""
if [ -n "$samples" ]; then
    read -r app_a app_b app_pct <<<"$(printf '%s\n' "$samples" | growth_pct)"
    printf '   resident kB per batch: %s\n' "$(printf '%s' "$samples" | tr '\n' ' ')"
    printf '   first half mean %s kB, second half mean %s kB, growth %s%%\n' "$app_a" "$app_b" "$app_pct"
    # The bound is generous on purpose: an allocator may hold arenas and a
    # reading moves with the machine. What it must exclude is growth that keeps
    # going, which the control below shows at many times this.
    if [ "${app_pct:-999}" -le 10 ]; then
        pass "sustained workload (memory stabilised after warm-up: ${app_pct}% over the measured window)"
    else
        fail "sustained workload (memory grew ${app_pct}% across the window, from ${app_a} to ${app_b} kB)"
    fi
fi

printf -- '-- CONTROL: the same sampling against a server that keeps every request\n'
leak="$(run_load tests/web_sustained/leak.bas leak)"
case "$leak" in
    *NOPORT*|*DIED*|*NOMETER*) cat "$work/leak.err"; fail "the control server did not run, so the bound above is unproven"; leak="" ;;
esac
if [ -n "$leak" ]; then
    read -r leak_a leak_b leak_pct <<<"$(printf '%s\n' "$leak" | growth_pct)"
    printf '   resident kB per batch: %s\n' "$(printf '%s' "$leak" | tr '\n' ' ')"
    printf '   first half mean %s kB, second half mean %s kB, growth %s%%\n' "$leak_a" "$leak_b" "$leak_pct"
    if [ "${leak_pct:-0}" -gt 10 ]; then
        pass "CONTROL (a leak of the same shape is reported: ${leak_pct}%, against the ${app_pct:-?}% above)"
    else
        fail "CONTROL (a server that keeps every request was called flat at ${leak_pct}%, so the bound cannot see a leak and the result above means nothing)"
    fi
fi

exit $status
