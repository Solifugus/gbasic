#!/usr/bin/env bash
# GATE-LANE: serial -- sends signals to children and reads their wait status
#
# `watch(process.stopping)` (docs/shutdown_design.md §4, Matthew's ruling of
# 2026-12-16): a program learns that an orderly shutdown was asked for without
# knowing which operating system asked.
#
# WHY A WATCH AND NOT A PREDICATE, because that is what this suite's control
# measures. For any predicate to answer true, something must install a signal
# handler -- and installing one stops the process dying on SIGTERM. So a bare
# `process.stopping()` would have turned "dies when asked" into "ignores being
# asked" for every program that merely CALLED it once, silently, with nothing
# in the program's text to say so. Registering a watch is the declaration
# instead: the handler goes in because the program said it takes
# responsibility, and `unwatch` hands it back.
#
# THE CONTROL IS THE SUITE. `plain.bas` has the same shape with no stop watch
# and must still die BY the signal; `unwatched.bas` watches and then unwatches
# and must do the same. If either ever reports an exit status instead, the
# regression has happened.
#
# AND IT CANNOT BE CHECKED FROM THE SHELL: bash reports 143 in `$?` both for a
# process killed by SIGTERM and for one that chose `exit(143)`, which is why
# tests/lock_signal_probe.py exists and is reused here. A shell-level check of
# this property measures nothing -- the first draft of this suite did exactly
# that and called it proven.
set -u
cd "$(dirname "$0")/.."
. "$(dirname "$0")/portable.sh"

pass=0; fail=0
ok()  { printf '  ok   %s\n' "$1"; pass=$((pass + 1)); }
bad() { printf '  FAIL %s\n' "$1"; fail=$((fail + 1)); }

[ -x ./gbasic ] || { echo "SKIP run_shutdown (no ./gbasic)"; exit 0; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export GBASIC_PATH=stdlib

# THE STATUS TIER IS POSIX'S, and saying so is the point. Python's
# `send_signal(SIGTERM)` on Windows is `TerminateProcess` -- a FORCED kill, not
# the orderly request this feature is about -- so running it there would measure
# the opposite of the property and report a pass or a fail about nothing. The
# orderly road on Windows is CTRL_BREAK, which needs a new process group, and
# `process.stop` already sends it: the operator tier below carries both the
# property AND its control on every platform.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) posix_signals=0 ;;
    *)                    posix_signals=1 ;;
esac

echo "TIER status: what the real wait status says, which the shell cannot"
if [ "$posix_signals" = 0 ]; then
    echo "  SKIP (no Windows process dies by a signal and python's send_signal"
    echo "        is TerminateProcess here, which is a FORCED kill -- the"
    echo "        orderly road is CTRL_BREAK, measured by TIER operator below)"
elif ! command -v python3 >/dev/null 2>&1; then
    echo "  SKIP (no python3 for the waitpid probe -- a shell cannot tell death"
    echo "        by SIGTERM from exit(143), so NOTHING here was measured)"
else
    got="$(python3 tests/lock_signal_probe.py tests/shutdown/watched.bas 15 2>&1)"
    case "$got" in
        "exit 0") ok "a watched program stops in order and exits 0" ;;
        *) bad "a watched program: got [$got], want [exit 0]" ;;
    esac

    # THE CONTROL.
    got="$(python3 tests/lock_signal_probe.py tests/shutdown/plain.bas 15 2>&1)"
    case "$got" in
        "signal 15") ok "a program that never watches still DIES BY SIGTERM" ;;
        *) bad "the control: got [$got], want [signal 15] -- the watch has"
           bad "  changed the disposition of a program that never asked" ;;
    esac

    got="$(python3 tests/lock_signal_probe.py tests/shutdown/unwatched.bas 15 2>&1)"
    case "$got" in
        "signal 15") ok "unwatch hands the process back: by the signal again" ;;
        *) bad "after unwatch: got [$got], want [signal 15]" ;;
    esac
fi

echo "TIER order: the body runs once, and the program finishes after it"
if [ "$posix_signals" = 0 ]; then
    echo "  SKIP (sends SIGTERM with kill; the operator tier reads the same"
    echo "        body's output on this platform)"
else
# DRIVEN HERE, NOT BY THE PROBE: the probe reads the fixture's readiness line
# and then never reads the pipe again, so everything the fixture prints after
# it is lost. Asking the probe for the output got `exit 0` -- its own verdict --
# and the tier failed while the behaviour was right. The status question and
# the output question need different drivers.
out="$work/order.out"
./gbasic --line-buffered tests/shutdown/watched.bas > "$out" 2>&1 &
child=$!
for _ in $(seq 1 100); do grep -q ready "$out" 2>/dev/null && break; sleep 0.1; done
kill -TERM "$child" 2>/dev/null
wait "$child" 2>/dev/null || true
if [ "$(grep -c 'asked to stop' "$out")" = 1 ] \
   && [ "$(grep -n 'finished in order' "$out" | cut -d: -f1)" \
        -gt "$(grep -n 'asked to stop' "$out" | cut -d: -f1)" ]; then
    ok "the handler ran once, and the program finished after it"
else
    bad "the sequence: [$(tr '\n' '|' < "$out")]"
fi
fi

echo "TIER operator: process.stop's polite form, whichever platform's it is"
log="$work/child.log"
if ./gbasic tests/shutdown/supervisor.bas ./gbasic tests/shutdown/watched.bas "$log" \
       > "$work/sup.out" 2>&1; then
    code="$(sed -n 's/^exit_code=//p' "$work/sup.out")"
    if [ "$code" = "0" ]; then
        ok "stopped by process.stop, the child exited 0"
    else
        bad "process.stop: exit_code=[$code] want 0 -- $(tr '\n' '|' < "$work/sup.out")"
    fi
    if grep -q 'asked to stop' "$log" 2>/dev/null; then
        ok "and its body ran, with no signal named in the program"
    else
        bad "the child's log: [$(tr '\n' '|' < "$log" 2>/dev/null)]"
    fi
else
    bad "the supervisor itself failed: $(tr '\n' '|' < "$work/sup.out")"
fi

# THE CONTROL, ON EVERY PLATFORM: the same stop, asked of a program that never
# watched, must not end in a chosen success. On POSIX that is death by the
# signal; on Windows the system's own status for a console event. Either way it
# is not 0, and 0 is what would mean the watch had changed a program that never
# asked for it.
if ./gbasic tests/shutdown/supervisor.bas ./gbasic tests/shutdown/plain.bas \
       "$work/plain.log" > "$work/sup2.out" 2>&1; then
    code="$(sed -n 's/^exit_code=//p' "$work/sup2.out")"
    sig="$(sed -n 's/^signal=//p' "$work/sup2.out")"
    if [ "$code" != "0" ] || [ "$sig" != "0" ]; then
        ok "a program that never watches is still ended by it [exit_code=$code signal=$sig]"
    else
        bad "the control exited 0 cleanly -- the stop handler is installed for a"
        bad "  program that never asked, which is the regression this guards"
    fi
else
    bad "the control's supervisor failed: $(tr '\n' '|' < "$work/sup2.out")"
fi

echo "TIER outcomes: the three ends of §5, each distinguishable from the others"
# EVERY ONE OF THESE RUNS THROUGH process.stop, so the tier measures the road an
# operator uses and works on both platforms -- a shell cannot send the orderly
# stop on Windows at all.
if ! command -v curl >/dev/null 2>&1; then
    echo "  SKIP (no curl to put a request in flight -- the grace period, which"
    echo "        needs a drain that cannot finish, was NOT measured)"
else
    # ROW 1 is the operator tier above: drained, finished, exit 0.
    # ROW 2: a drain with work it can never finish, cut off by the grace period.
    log="$work/stuck.log"; rm -f "$log"
    if GBASIC_SHUTDOWN_GRACE=1 timeout 120 ./gbasic tests/shutdown/grace_supervisor.bas \
           ./gbasic tests/shutdown/stuck.bas "$log" request > "$work/g.out" 2>&1; then
        code="$(sed -n 's/^exit_code=//p' "$work/g.out")"
        sig="$(sed -n 's/^signal=//p' "$work/g.out")"
        if ! grep -q '^GOT ' "$log" 2>/dev/null; then
            bad "the grace tier's premise: no request ever reached the server, so"
            bad "  the drain had nothing to wait for -- nothing was measured"
        elif [ "$code" = "124" ] && [ "$sig" = "0" ]; then
            ok "a drain that ran out of time EXITS 124, it is not killed"
        else
            bad "grace expiry: exit_code=[$code] signal=[$sig], want 124 and 0"
        fi
    else
        bad "the grace supervisor failed: $(tr '\n' '|' < "$work/g.out")"
    fi

    # ROW 3: forced. The system's own termination must come through UNTRANSLATED
    # -- never 124, which would claim the program chose its end when it did not.
    #
    # ITS PREMISE IS ASSERTED, which the first draft did only for the row above
    # and which is the whole reason this row ever read green on Linux and FAILED
    # on Windows: a forced end needs a child that will NOT stop politely, and if
    # the drain finishes the child exits 0 by right. `exit_code=0` here never
    # meant "a forced kill reported success" -- every TerminateProcess in
    # src/platform_win32.c passes 1 -- it meant the force never happened.
    log="$work/forced.log"; rm -f "$log"
    GBASIC_SHUTDOWN_GRACE=600 timeout 120 ./gbasic tests/shutdown/grace_supervisor.bas \
        ./gbasic tests/shutdown/stuck.bas "$log" hold > "$work/f.out" 2>&1 || true
    code="$(sed -n 's/^exit_code=//p' "$work/f.out")"
    sig="$(sed -n 's/^signal=//p' "$work/f.out")"
    if ! grep -q '^GOT ' "$log" 2>/dev/null; then
        bad "the forced tier's premise: no request reached the server, so the"
        bad "  drain finished by right and nothing was forced"
    elif [ "$code" = "124" ]; then
        bad "a FORCED end reported 124 -- the chosen status has been applied to a"
        bad "  death the program did not choose"
    elif [ "$sig" != "0" ] || { [ "$code" != "0" ] && [ -n "$code" ]; }; then
        ok "a forced end keeps the system's own report [exit_code=$code signal=$sig]"
    else
        bad "nothing forced it: exit_code=$code signal=$sig, child log"
        bad "  [$(tr '\n' '|' < "$log" 2>/dev/null)]"
    fi
fi

echo "TIER chosen: an application's own status survives its shutdown"
log="$work/chose.log"; rm -f "$log"
if timeout 60 ./gbasic tests/shutdown/supervisor.bas ./gbasic tests/shutdown/chose.bas \
       "$log" > "$work/c.out" 2>&1; then
    code="$(sed -n 's/^exit_code=//p' "$work/c.out")"
    if [ "$code" = "3" ]; then
        ok "exit(3) during an orderly stop is still 3, not 0 and not 124"
    else
        bad "the program's own status: exit_code=[$code], want 3"
    fi
else
    bad "the chosen-status supervisor failed: $(tr '\n' '|' < "$work/c.out")"
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" = 0 ]
