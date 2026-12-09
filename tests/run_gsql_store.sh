#!/bin/bash
# G-SQL's STORAGE ENGINE AND VERSION STORE under the gate (include/gsql_store.h,
# src/gsql/lsm.c, include/gsql_version.h, src/gsql/version.c;
# docs/gsql_storage_design.md §1, §2.C, §4, §5.3 and §6 step 5).
#
# §2.C, the log-structured merge tree, was chosen on 2026-10-29 (§6 step 4) and
# moved here from research/gsql in step 5. Research code was deliberately NOT
# gated (§1); the chosen engine is, from the day it moved. The harnesses that
# chose it moved with it (tests/gsql/store_test.c, tests/gsql/crash_store.c),
# so the gate and research/gsql/run.sh -- which still runs 2.B, the fallback,
# beside it -- hold the engine to ONE test, not two that could drift.
#
# FOUR TIERS:
#   build    every source under -std=c11 -Wpedantic -Werror. The research build
#            did not ask for -Wpedantic, and moving the engine found an
#            unsigned __int128 in its blob collector: a GCC extension, not ISO
#            C, and absent from MSVC, so a Windows build of the engine would
#            not have compiled. Replaced with a portable 64x64 product.
#   store    the §1 interface against a model under ASan and UBSan, five seeds
#            on the simulated disk and one on the real filesystem.
#   version  the version store against a model holding every value every row
#            ever had, AS OF every id that matters and every second, with the
#            clock stepped back, rows removed and re-made, transactions
#            aborted, commits left unsynced, and reopens. It is the first
#            consumer of the engine's `txn_id` (added in step 5), and checks
#            the property that makes it usable: past every earlier commit id,
#            at most its own.
#   crash    the §5.3 gate: process crash, power loss, torn writes, a failed
#            sync and a full disk, every recovery crashed too, each mode at
#            least 10,000 crashes with ZERO violations. The gate runs a
#            reduced seed range, each mode floored well past 10,000; the hot
#            specs include seed 35, the one at which a manifest recording an
#            undurable death failed 1 crash in 403,033 (Test 3).
#            GSQL_GATE_SCALE=full runs research/gsql's full ranges, about
#            25 minutes for 2.C alone (measured 2026-10-29: 181-211 s per
#            512-byte mode).
#
# `flush` freezes into an EMPTY spare log when the paced one is not ready
# (it was 64 MB of zeros, about 34 ms however little it moved). The crash
# workloads below never reach that path -- their spare is always ready by
# the time they flush, measured with a probe -- so store_test builds power
# losses around it directly: after the flush, and after commits into the
# short log.
#
# Perturbations proven red (2026-10-29), each against the version tier:
# history kept under the new id rather than the old (16,389 of 37,789 checks),
# a removal that records nothing (3,616), no clamp on a stepped-back clock
# (250), the current value answered whatever the AS OF (16,559), and txn_id
# one low (1,199). ONE WENT GREEN AND IS DOCUMENTED AS SUCH: keeping a value
# the transaction itself made is unobservable, since it sits at that
# transaction's own id, so the guard against it is a saving, not a rule.
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"    # premise_leak_scan
set -uo pipefail
cd "$(dirname "$0")/.."

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

CC=${CC:-cc}
if ! command -v "$CC" >/dev/null 2>&1; then
    printf 'SKIP run_gsql_store (no C compiler -- the storage engine was NOT measured)\n'
    exit 0
fi
FLAGS="-std=c11 -Wall -Wextra -Wpedantic -Werror -Iinclude -Isrc/gsql"
ENGINE="src/gsql/lsm.c src/gsql/lease.c src/gsql/store_common.c src/gsql/store_util.c src/gsql/io.c src/gsql/io_sim.c"
SAN=""
probe="$work/probe.c"
printf 'int main(void){return 0;}\n' > "$probe"
# A SANITIZER MUST RUN, NOT ONLY BUILD: on riscv64 GCC 13's AddressSanitizer
# builds and then cannot start any program on a kernel using sv48 (its shadow
# assumes sv39), and every tier died in the sanitizer's own start-up as
# "the sanitizers objected" (2026-11-10). So the probe is run, and without a
# working ASan this says so and keeps UBSan.
if "$CC" -fsanitize=address,undefined -o "$work/probe" "$probe" 2>/dev/null &&
   "$work/probe" >/dev/null 2>&1; then
    SAN="-fsanitize=address,undefined -fno-omit-frame-pointer"
elif "$CC" -fsanitize=undefined -o "$work/probe" "$probe" 2>/dev/null &&
     "$work/probe" >/dev/null 2>&1; then
    SAN="-fsanitize=undefined -fno-omit-frame-pointer"
    printf 'NOTE AddressSanitizer cannot run a program here, so memory errors are not measured (UBSan only)\n'
fi
premise_leak_scan

printf 'TIER build: the engine, the version store and the harnesses, -Wpedantic -Werror\n'
built=1
for spec in "store_test:-g -O1 $SAN:tests/gsql/store_test.c $ENGINE" \
            "version_test:-g -O1 $SAN:tests/gsql/version_test.c src/gsql/version.c $ENGINE" \
            "format_test:-g -O1 $SAN:tests/gsql/format_test.c $ENGINE" \
            "crash_store:-g -O2:tests/gsql/crash_store.c src/gsql/crash.c $ENGINE"; do
    name=${spec%%:*}; rest=${spec#*:}; flags=${rest%%:*}; srcs=${rest#*:}
    # shellcheck disable=SC2086
    if "$CC" $FLAGS $flags -o "$work/$name" $srcs 2> "$work/$name.err"; then
        pass "$name"
    else
        head -8 "$work/$name.err"
        fail "$name did not compile cleanly"
        built=0
    fi
done
if [ "$built" = 0 ]; then printf 'run_gsql_store: FAILED (nothing below was run)\n'; exit 1; fi
[ -n "$SAN" ] || printf '  note the compiler has no ASan/UBSan: the model tiers run without them\n'

# A hang is not a failure: every run is bounded.
bounded() { timeout -k 5 "$1" "${@:2}"; }

# The model runs and the crash specs are independent, so each tier starts
# them together and reads the verdicts in order: measured serial, the suite
# took 7m39s on this machine, most of it waiting on one process at a time.
#
# ...as many together as memory allows. A store_test under ASan peaks at
# about 1.1 GB (x86, 2026-11-11), so the store tier's ten processes need
# 5.6 GB at once: on the Orange Pi RV's 3.8 GB they took the board down until
# it was power-cycled. `launch MB cmd...` starts a job only while the jobs
# running, at their measured peaks, fit in 60% of MemAvailable (the rest is
# for whatever runs beside this suite); one job always starts, so a small
# machine runs them one at a time rather than not at all. Without
# /proc/meminfo there is no budget and everything starts at once, as before.
declare -A job_mb=()
mem_budget=""
if [ -r /proc/meminfo ]; then
    mem_budget=$(awk '/^MemAvailable:/ { printf "%d", $2 / 1024 * 0.6 }' /proc/meminfo)
fi
launch() {
    local mb=$1 used p; shift
    while [ -n "$mem_budget" ]; do
        used=0
        for p in "${!job_mb[@]}"; do
            if kill -0 "$p" 2>/dev/null; then used=$((used + job_mb[$p])); else unset "job_mb[$p]"; fi
        done
        if [ "${#job_mb[@]}" -eq 0 ] || [ $((used + mb)) -le "$mem_budget" ]; then break; fi
        sleep 0.2
    done
    "$@" &
    job_mb[$!]=$mb
}
budget_note() {   # budget_note TIER TOTAL_MB
    if [ -n "$mem_budget" ] && [ "$2" -gt "$mem_budget" ]; then
        printf '  note %s needs about %d MB at once and %d MB is the budget: its jobs run in turns\n' "$1" "$2" "$mem_budget"
    fi
}
printf 'TIER store: the interface against a model%s\n' "${SAN:+, under ASan and UBSan}"
mkdir -p "$work/real" "$work/vreal"
budget_note "the store tier" $((6 * 1200 + 4 * 260))
for seed in 1 2 3 4 5; do launch 1200 bounded 300 "$work/store_test" lsm "$seed" > "$work/store.$seed" 2>&1; done
launch 1200 bounded 300 "$work/store_test" lsm 9 real "$work/real" > "$work/store.real" 2>&1
for seed in 1 2 3; do launch 260 bounded 300 "$work/version_test" "$seed" > "$work/version.$seed" 2>&1; done
launch 260 bounded 300 "$work/version_test" 4 real "$work/vreal" > "$work/version.real" 2>&1
wait
for seed in 1 2 3 4 5; do
    last=$(tail -1 "$work/store.$seed")
    case "$last" in ok*) pass "seed $seed (simulated disk): $last" ;;
        *) grep -E 'MISMATCH|ERROR|check:' "$work/store.$seed" | head -6; fail "seed $seed: $last" ;; esac
done
last=$(tail -1 "$work/store.real")
case "$last" in ok*) pass "real filesystem: $last" ;; *) fail "real filesystem: $last" ;; esac

printf 'TIER version: the version store against a model, on the engine'"'"'s own commit ids\n'
for seed in 1 2 3 real; do
    last=$(tail -1 "$work/version.$seed")
    n=$(printf '%s' "$last" | sed -n 's/^ok \([0-9]*\) checks/\1/p')
    where="seed $seed (simulated disk)"; [ "$seed" = real ] && where="real filesystem"
    if [ -n "$n" ] && [ "$n" -ge 20000 ]; then pass "$where: $n checks"
    elif [ -n "$n" ]; then fail "$where: only $n checks ran"
    else grep MISMATCH "$work/version.$seed" | head -6; fail "$where: $last"; fi
done

printf 'TIER format: format 1 is fixed -- the committed database opens, an independent reader agrees, the refusals hold\n'
# a COPY: an open sweeps, salts and may write, and the fixture is committed
cp -r tests/gsql/format1 "$work/fixture"
out=$(bounded 120 "$work/format_test" read "$work/fixture" 2>&1)
case "$(printf '%s\n' "$out" | tail -1)" in
    ok*) pass "the committed format-1 database reads back exactly: $(printf '%s\n' "$out" | tail -1)" ;;
    *) printf '%s\n' "$out" | grep -E 'MISMATCH|check:' | head -8
       fail "the committed format-1 database (tests/gsql/format1) no longer reads: this build changed the format" ;;
esac
mkdir -p "$work/refuse"
out=$(bounded 120 "$work/format_test" refuse "$work/refuse" 2>&1)
case "$(printf '%s\n' "$out" | tail -1)" in
    ok*) pass "another database's file, a renumbered one, sealed and newer-format units refused, each beside its control: $(printf '%s\n' "$out" | tail -1)" ;;
    *) printf '%s\n' "$out" | grep MISMATCH | head -8; fail "the format's refusals" ;;
esac
if command -v python3 >/dev/null 2>&1; then
    # every other check reads the store back through the engine's own reader,
    # so a writer and reader agreeing on a wrong layout pass them all
    for which in committed busy; do
        if [ "$which" = busy ]; then
            if ! bounded 300 "$work/format_test" busy "$work/busy" > "$work/busy.out" 2>&1; then
                head -5 "$work/busy.out"; fail "the busy store did not write"; continue
            fi
            dir="$work/busy"
        else
            dir=tests/gsql/format1
        fi
        out=$(python3 tests/gsql/format_check.py "$dir" 2>&1)
        census=$(printf '%s\n' "$out" | grep '^census' | sed 's/^census //')
        if [ "$(printf '%s\n' "$out" | tail -1)" = ok ]; then
            pass "format_check.py decodes the $which store from the design's own layout ($census)"
        else
            printf '%s\n' "$out" | grep MISMATCH | head -8
            fail "format_check.py disagrees with the $which store"
        fi
    done
else
    printf '  SKIP the independent reader (no python3): the layout was cross-checked by NOTHING but the engine'"'"'s own reader\n'
fi

printf 'TIER crash: the §5.3 gate, at least 10,000 crashes per mode, zero violations\n'
if [ "${GSQL_GATE_SCALE:-gate}" = full ]; then
    P="1-28" L="1-16" F="1-200" D="1-16" H="1-64"
else
    P="1-4" L="1-2" F="1-24" D="1-8" H="30-40"
fi
specs=("process $P 40 200 8 2000 1 60 512" "power $L 40 200 8 2000 1 60 512"
       "torn $L 40 200 8 2000 1 60 512" "failed-sync $F 40 200 8 2000 1 60 512"
       "full-disk $D 40 200 8 2000 1 60 512" "torn 1-8 60 3000 24 2000 0 120 4096"
       "process $H 300 6 3 40 1 60 512" "power $H 300 6 3 40 1 60 512"
       "bigmem power $L 40 200 8 2000 1 60 512"
       "refuse power $L 40 200 8 2000 1 60 512" "refuse process $P 40 200 8 2000 1 60 512")
# `refuse`: every rename onto an existing name is refused (EACCES), as NTFS
# refuses one over a manifest the System process holds (windows_port_status.md
# §34), so every manifest write takes the two-step replace -- the old manifest
# moved aside, the new one renamed in, the old one deleted -- and a crash
# between the steps must leave a store recovery restores, never an empty one.
# `bigmem`: a 1 MiB memtable. The 2,000-byte default flushes the memtable,
# and so fsyncs the log, on nearly every commit, which MASKS a sync that does
# nothing: a no-op `flush` passed every spec above, and passes this one too
# under the old sampler (46,187 crashes, 0 violations); with the sampler's
# just-after-a-sync points it is caught (131 violations).
for i in "${!specs[@]}"; do
    spec=${specs[$i]} tune="" refuse=0
    case "$spec" in
        bigmem\ *) spec=${spec#bigmem }; tune=1048576 ;;
        refuse\ *) spec=${spec#refuse }; refuse=1 ;;
    esac
    # shellcheck disable=SC2086
    # only when wanted: an EMPTY GS_TUNE_A reads as 0, which is the engine's
    # own 32 MiB default, not the adapter's 2,000 bytes
    if [ -n "$tune" ]; then
        GS_CRASH_REFUSE_REPLACE=$refuse GS_TUNE_A=$tune GSQL_CRASH_REPORTS=5 launch 170 bounded 3600 "$work/crash_store" lsm $spec > "$work/crash.$i" 2>&1
    else
        GS_CRASH_REFUSE_REPLACE=$refuse GSQL_CRASH_REPORTS=5 launch 170 bounded 3600 "$work/crash_store" lsm $spec > "$work/crash.$i" 2>&1
    fi
done
wait
for i in "${!specs[@]}"; do
    big=""; spec=${specs[$i]}
    case "$spec" in
        bigmem\ *) spec=${spec#bigmem }; big=", 1 MiB memtable" ;;
        refuse\ *) spec=${spec#refuse }; big=", every replace refused" ;;
    esac
    # shellcheck disable=SC2086
    set -- $spec
    last=$(tail -1 "$work/crash.$i")
    crashes=$(printf '%s' "$last" | sed -n 's/.*crashes=\([0-9]*\).*/\1/p')
    violations=$(printf '%s' "$last" | sed -n 's/.*violations=\([0-9]*\).*/\1/p')
    if [ "${violations:-1}" != "0" ]; then
        grep VIOLATION "$work/crash.$i" | head -5
        fail "$1 (pages $9): $last"
    elif [ "$9" = 512 ] && [ "${crashes:-0}" -lt 10000 ]; then
        fail "$1 (seeds $2): only ${crashes:-0} crashes, short of the 10,000 the gate asks"
    else
        pass "$1 (pages $9, seeds $2$big): $crashes crashes, 0 violations"
    fi
done

[ "$status" = 0 ] && printf 'run_gsql_store: all checks passed\n' || printf 'run_gsql_store: FAILED\n'
exit "$status"
