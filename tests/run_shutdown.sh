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

echo "TIER status: what the real wait status says, which the shell cannot"
if ! command -v python3 >/dev/null 2>&1; then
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

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" = 0 ]
