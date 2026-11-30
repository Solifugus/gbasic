#!/bin/bash
# `gbasic --kernel` (docs/kernel_design.md, increment 1, 2026-11-29; Studio's
# live session): the prompt's session as a protocol, newline-delimited JSON
# requests on stdin, replies on stdout.
#
# TIERS:
#   protocol  tests/kernel/drive.py, as a notebook drives it: a ready line;
#             chunks against one scope (a variable, a function and a shape
#             declared again replace); a bare expression answered; stdout and
#             stderr framed apart with the request's id; diagnostics at the
#             DOCUMENT's lines, runtime and parse; refusals; the program
#             unable to touch the protocol (text that looks like a reply,
#             input() reading nothing, a child's inherited output framed,
#             bytes not UTF-8 sent as bytes exactly); 20,000 lines all before
#             `done`; SIGINT stopping a busy chunk and keeping the scope;
#             exit(n), shutdown and end of input; a database in one chunk and
#             its sql block in the next. Every reply line must be JSON alone.
#   valgrind  the same, the kernel under valgrind
# Skips without python3.
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/valgrind_tier.sh"
cd "$(dirname "$0")/.."

status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

if ! make -s gbasic >/dev/null 2>&1; then
    printf 'run_kernel: FAILED (./gbasic did not build)\n'
    exit 1
fi
if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP run_kernel (no python3 -- the kernel was NOT measured)\n'
    exit 0
fi
export GBASIC_PATH="$PWD/stdlib"
work=$(mktemp -d /tmp/kernel_test.XXXXXX)
trap '[ -n "$KEEP_KERNEL_WORK" ] || rm -rf "$work"' EXIT

verdict() { # label file floor
    local checks
    checks=$(sed -n 's/^checks: //p' "$2")
    if grep -qx 'mismatches: 0' "$2" && [ -n "$checks" ] && [ "$checks" -ge "$3" ]; then
        pass "$1 ($checks checks)"
    else
        grep '^MISMATCH\|Traceback\|Error' "$2" | head -12
        fail "$1: ${checks:-no} checks, or a mismatch (floor $3)"
    fi
}

printf 'TIER protocol: a notebook'"'"'s requests\n'
mkdir -p "$work/p"
timeout -k 5 180 python3 -I tests/kernel/drive.py "$PWD/gbasic" "$work/p" >"$work/p.out" 2>&1
verdict protocol "$work/p.out" 40

printf 'TIER valgrind: the kernel under valgrind\n'
if vg_available; then
    mkdir -p "$work/v"
    # --fair-sched: valgrind runs one thread at a time, and by default a busy
    # chunk can keep the request thread from ever running, so an `interrupt`
    # is never read (2 runs in 3 lost it before this)
    # interpreted under valgrind unless asked, as vg_run runs every other
    # suite: lane 2's GBASIC_COMPILE=all put LLVM under valgrind, too slow
    # for the driver's waits (the full gate, 2026-11-30)
    cat >"$work/vg_gbasic" <<WRAP
#!/bin/sh
GBASIC_COMPILE='$(vg_compile)'
export GBASIC_COMPILE
exec valgrind -q --fair-sched=yes --error-exitcode=$VG_EXIT --leak-check=full --errors-for-leak-kinds=definite --log-file="$work/vg.%p.log" "$PWD/gbasic" "\$@"
WRAP
    chmod +x "$work/vg_gbasic"
    timeout -k 5 900 python3 -I tests/kernel/drive.py "$work/vg_gbasic" "$work/v" >"$work/v.out" 2>&1
    # exit(3) is the fixture's own status, so valgrind's verdict is its logs
    if grep -lq 'Invalid\|definitely lost\|uninitialised' "$work"/vg.*.log 2>/dev/null; then
        grep -h -m8 'Invalid\|definitely lost\|uninitialised' "$work"/vg.*.log
        fail "valgrind objected"
    else
        verdict "valgrind: no invalid access, no definite leak, and" "$work/v.out" 40
    fi
else
    pass "SKIP valgrind (unavailable)"
fi

[ "$status" -ne 0 ] && { printf 'run_kernel: FAILED\n'; exit 1; }
printf 'PASS tests/run_kernel.sh\n'
