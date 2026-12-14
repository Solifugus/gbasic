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
#   signals    what gBASIC changed is undone and what it was given is passed
#              on, as a shell's exec does: a datagram socket makes it ignore
#              SIGPIPE (read from /proc before the exec, the control), and the
#              command does not; the launcher's ignored SIGHUP (nohup) and
#              blocked SIGUSR1 reach the command
#   status     the command's exit status is the program's, and a command
#              killed by a signal dies by it
#   order      what the program printed before the exec comes out first, with
#              stdout a pipe (block-buffered)
#   failed     a command that cannot run raises, catchably, and puts back the
#              environment and directory it changed for the command
#   refuse     an unknown option is refused by name
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -uo pipefail
cd "$(dirname "$0")/.."
make >/dev/null

scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
status=0
pass() { printf 'PASS %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; status=1; }
F=tests/process_exec/exec.bas

# THE BINARY IS ASKED WHETHER IT CAN DO THIS AT ALL. `process.exec` is compiled
# in everywhere and refused at run time where the platform cannot provide it --
# Windows has no `execve`, and the whole premise of this suite is a process that
# BECOMES another one. Without this gate every tier failed there with the same
# refusal quoted back (win11, 2026-12-14: eight FAILs, each saying `process.exec
# is not available on Windows yet`), which is a red suite reporting a correct
# build. Asked of the binary, not the platform name, for the reason
# tests/build_has.sh gives in its own words.
. "$(dirname "$0")/build_has.sh"
if ! build_has exec; then
    printf 'SKIP tests/run_process_exec.sh (this build refuses process.exec -- becoming the command, its descriptors, signals and status were NOT measured)\n'
    exit 0
fi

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
grep -q "never reached" <<<"$out" && fail "same: the program went on after the exec"

# ---- signals
# bit N-1 of a /proc status mask is signal N; the gate may hand this runner
# other signals ignored too (SIGINT, SIGQUIT in a background job), so each
# claim reads one bit
bit() { # mask-line signal
    local hex; hex=$(printf '%s\n' "$1" | awk '{ print $NF }')
    echo $(( (16#$hex >> ($2 - 1)) & 1 ))
}
HUP=1; PIPE=13; USR1=10
got=$(python3 -I tests/process_exec/launch.py ./gbasic "$F" signals x)
before=$(printf '%s\n' "$got" | grep '^before SigIgn')
ign=$(printf '%s\n' "$got" | grep '^SigIgn')
blk=$(printf '%s\n' "$got" | grep '^SigBlk')
if [ -z "$before" ] || [ "$(bit "$before" $PIPE)" != 1 ] || [ "$(bit "$before" $HUP)" != 1 ]; then
    fail "signals: the program did not hold SIGPIPE and SIGHUP ignored before the exec, so nothing was measured ($got)"
elif [ "$(bit "$ign" $PIPE)" = 0 ] && [ "$(bit "$ign" $HUP)" = 1 ] && [ "$(bit "$blk" $USR1)" = 1 ]; then
    pass "signals: gBASIC's own ignored SIGPIPE is undone; the launcher's ignored SIGHUP and blocked SIGUSR1 are passed on, as exec does"
else
    fail "signals: $got"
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
if [ "$rc" != 0 ] && grep -q "shell" <<<"$got"; then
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
