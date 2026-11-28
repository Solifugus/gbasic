#!/usr/bin/env bash
# process.exec(options): the program BECOMES the command (gBASIC Studio's ask,
# Matthew 2026-11-28), so a launcher written in gBASIC can hand over to what it
# starts, as a shell's `exec` does.
#
# TIERS:
#   same       the command IS the process that ran the program: the pid a
#              python3 launcher started is the pid the command reports
#   inherit    the command holds only descriptors 0-2 (a `with lock` held at
#              the exec is free to another process), gets `env:` and `cwd:`
#   signals    started with SIGPIPE ignored and SIGUSR1 blocked, the command
#              sees neither -- beside the control, grep started the same way
#              without gBASIC, which sees both
#   status     the command's exit status is the program's, and a command
#              killed by a signal dies by it
#   order      what the program printed before the exec comes out first, with
#              stdout a pipe (block-buffered)
#   failed     a command that cannot run raises, catchably, and puts back the
#              environment and directory it changed for the command
#   refuse     an unknown option is refused by name
set -uo pipefail
cd "$(dirname "$0")/.."
make >/dev/null

scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
status=0
pass() { printf 'PASS %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; status=1; }
F=tests/process_exec/exec.bas

if ! command -v python3 >/dev/null; then
    printf 'SKIP tests/run_process_exec.sh (no python3: the pid, descriptors and signals were NOT measured)\n'
    exit 0
fi

# ---- same, inherit
out=$(python3 -I tests/process_exec/launch.py ./gbasic "$F" probe "$scratch/held.lock" "$PWD" 2>&1)
launched=$(printf '%s\n' "$out" | sed -n 's/^launched //p')
reported=$(printf '%s\n' "$out" | sed -n 's/^pid //p')
if [ -n "$launched" ] && [ "$launched" = "$reported" ]; then
    pass "same: the command is process $launched, the one that ran the program"
else
    fail "same: launched '$launched', the command said '$reported' ($out)"
fi
line() { printf '%s\n' "$out" | grep "^$1" | head -1; }
[ "$(line 'before exec')" = "before exec" ] && [ "$(line fds)" = "fds " ] \
    && pass "inherit: only descriptors 0-2 reach the command" \
    || fail "inherit: descriptors ($(line fds)) or the line before ($out)"
[ "$(line lock)" = "lock free" ] \
    && pass "inherit: a with lock held at the exec is released" \
    || fail "inherit: the lock ($(line lock))"
[ "$(line env)" = "env carried" ] && [ "$(line cwd)" = "cwd /" ] \
    && pass "inherit: env: and cwd: reach the command" \
    || fail "inherit: env/cwd ($(line env); $(line cwd))"
printf '%s\n' "$out" | grep -q "never reached" && fail "same: the program went on after the exec"

# ---- signals
ctl=$(python3 -I tests/process_exec/launch.py grep -E '^Sig(Ign|Blk)' /proc/self/status)
got=$(python3 -I tests/process_exec/launch.py ./gbasic "$F" signals x)
if printf '%s\n' "$ctl" | grep -q 'SigIgn:.*1000$' && printf '%s\n' "$ctl" | grep -q 'SigBlk:.*200$'; then
    if printf '%s\n' "$got" | grep -qE 'SigIgn:\s+0+$' && printf '%s\n' "$got" | grep -qE 'SigBlk:\s+0+$'; then
        pass "signals: SIGPIPE ignored and SIGUSR1 blocked before, neither in the command (the control saw both)"
    else
        fail "signals: the command inherited them ($got)"
    fi
else
    fail "signals: the control did not set them up ($ctl), so nothing was measured"
fi

# ---- status
./gbasic "$F" status x; rc=$?
[ "$rc" = 7 ] && pass "status: the command's exit 7 is the program's" || fail "status: exit $rc, not 7"
sig=$(python3 -I -c 'import subprocess,sys; print(subprocess.run(sys.argv[1:]).returncode)' ./gbasic "$F" signal x 2>&1)
[ "$sig" = "-15" ] && pass "status: a command killed by SIGTERM dies by it" || fail "status: returncode $sig, not -15"

# ---- order
got=$(./gbasic "$F" order x | cat)
[ "$got" = "$(printf 'printed before exec\nthe command'"'"'s own line')" ] \
    && pass "order: output printed before the exec comes first, through a pipe" \
    || fail "order: $got"

# ---- failed
got=$(GB_EXEC_X= ./gbasic "$F" failed x 2>&1)
want=$(printf '%s\n' "process.exec: could not execute 'gbasic-no-such-command': No such file or directory" \
    "env after: " "cwd kept: true" "and then it ran")
got_unset=$(env -u GB_EXEC_X ./gbasic "$F" failed x 2>&1)
want_unset="${want/env after: /env after: unknown}"
if [ "$got" = "$want" ] && [ "$got_unset" = "$want_unset" ]; then
    pass "failed: raised, caught, the environment and directory put back, and a later exec ran"
else
    fail "failed: $(printf '%s\n--\n%s' "$got" "$got_unset")"
fi

# ---- refuse
got=$(./gbasic "$F" refuse x 2>&1); rc=$?
if [ "$rc" != 0 ] && printf '%s' "$got" | grep -q "shell"; then
    pass "refuse: an unknown option is named ($(printf '%s' "$got" | sed 's/.*: //' | head -1))"
else
    fail "refuse: exit $rc, $got"
fi

if [ "$status" = 0 ]; then
    printf 'PASS tests/run_process_exec.sh\n'
else
    printf 'FAIL tests/run_process_exec.sh\n'
fi
exit "$status"
