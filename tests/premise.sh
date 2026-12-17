# tests/premise.sh -- CAN THIS MACHINE BUILD THE PREMISE A TIER NEEDS?
#
# Sourced, like tests/portable.sh and tests/valgrind_tier.sh:
#     . "$(dirname "$0")/premise.sh"
#
# NAMED FOR THE WORDS THESE TIERS ALREADY USE -- "a tier that cannot create its
# own premise must say so rather than fail or pass". It was `capabilities.sh`
# for an hour and renamed before it shipped, being one character from
# `tests/run_capabilities.sh`, which is about the unrelated `gbasic
# --capabilities` flag; this tree renamed `scoring` away from `scorecard` for
# the same reason.
#
# WHY THIS EXISTS. Six suites failed on Windows for reasons that were facts
# about the HARNESS and not about gBASIC (docs/windows_port_status.md §30):
# `chmod 000` does not bite where permissions are ACLs, `/usr/bin/time -f %M`
# is not installed, and the stack size is the linker's rather than `ulimit`'s.
# (The entry that read "`mkfifo` does not exist" was wrong, and measured so on
# 2026-12-15: MSYS2's `mkfifo` makes a real FIFO -- `prw-rw-rw-`, `test -p`
# yes, `stat` says `fifo`. What it cannot do is show it to a NATIVE program,
# which is a different premise and belongs to the tier that needs it; see
# run_metadata's `other` tier.) A suite that fails for the wrong reason is
# one people learn to ignore, which is the failure every tripwire in this tree
# exists to prevent -- and a tier that cannot create its own premise must SAY SO
# rather than fail or pass, which is the rule run_dir_builtins and
# run_web_routes already follow in their own words.
#
# THE PROBES ASK THE MACHINE, NOT `platform()`, and that is deliberate rather
# than lazy. It is also stronger: `chmod 000` fails to bite on a Linux FAT or
# CIFS mount and under any root shell, a container may ship no `/usr/bin/time`,
# and MSYS `ln -s` silently makes a COPY -- so a test on the platform NAME would
# be right about Windows and wrong about all four. `platform()` is for the
# LANGUAGE's own divergences, where the answer really is which platform this is;
# a harness probes the capability it needs.
#
# ON A FULL LINUX MACHINE EVERY PROBE ANSWERS YES, so sourcing this changes
# nothing here -- the same property portable.sh has, and the reason adding it to
# a suite is a safe edit rather than a behavioural one.
#
# NOT THE SAME QUESTION AS tests/build_has.sh, and the two must not be merged.
# `build_has` asks what THIS BINARY can do -- which modules are compiled in,
# which platform features it will refuse -- and says in as many words why it
# asks the binary and not the machine. This file asks what the MACHINE AND ITS
# FILESYSTEM can demonstrate, which is a fact about neither the binary nor the
# language. A tier usually needs both: `build_has sqlite` to know the feature
# exists, `premise_mode_bits` to know the premise can be built.
#
# Each answers 0 for "yes", so a caller reads `if premise_mode_bits; then`. Each
# caches its answer, probes in a directory of its own and leaves nothing behind.
#
# AND THE CACHE IS THE WAY THE SKIP PATH GETS PROVEN, which matters because on
# the machine these were written on every probe answers yes, so every skip is
# UNREACHABLE and therefore untested -- the shape this tree distrusts most. Each
# reads its cache from the environment, so forcing one exercises the branch:
#
#     _premise_rss=no       ./tests/run_read_at.sh     # the memory tiers skip
#     _premise_mode_bits=no ./tests/run_metadata.sh    # the permission tiers skip
#
# That is a deliberate seam, not a side effect, and it is how every skip added
# with these was checked to say the right thing rather than merely to compile.

# Does `chmod` actually govern who may read a file? NO under root (which
# bypasses the bits), and no on a filesystem whose permissions are an ACL or
# which has none at all.
premise_mode_bits() {
    if [ -z "${_premise_mode_bits:-}" ]; then
        _premise_mode_bits=no
        if [ "$(id -u)" != "0" ]; then
            _premise_probe="$(mktemp -d)"
            printf 'x' > "$_premise_probe/f"
            chmod 000 "$_premise_probe/f" 2>/dev/null
            [ -r "$_premise_probe/f" ] || _premise_mode_bits=yes
            chmod 644 "$_premise_probe/f" 2>/dev/null
            rm -rf "$_premise_probe"
        fi
    fi
    [ "$_premise_mode_bits" = yes ]
}

# May a tier assert a SPEED here? Not where GATE_TIME_SCALE says the machine is
# slower than the ones the figures came from (portable.sh): a ceiling measured on
# an x86 desktop is no claim about riscv64 under QEMU. A tier asks this and
# SKIPS, naming the figure that went unmeasured. Ratios measured on the machine
# itself (4x rows -> about 4x time) stay asserted everywhere.
premise_time_claims() {
    case "${GATE_TIME_SCALE:-}" in
        ''|1|1.0) return 0 ;;
    esac
    awk -v s="$GATE_TIME_SCALE" 'BEGIN { exit !(s <= 1) }'
}

# LeakSanitizer scans a process's memory as it exits, in a forked helper that
# holds the process stopped until it is done: milliseconds on x86, seconds on
# the Orange Pi RV (2026-11-11). The G-SQL owner tiers end owners in bursts --
# a race round is 24 clients of which 23 lose and exit at once -- and there the
# scans fell behind: 958 waiting processes held 3 GB, and the board stopped
# answering until it was power-cycled. So on a machine GATE_TIME_SCALE calls
# slow, a suite that runs ASan turns the leak scan off and SAYS so; ASan's
# other checks (overflow, use after free) stay on. Call after setting SAN.
premise_leak_scan() {
    case "${SAN:-}" in *address*) ;; *) return 0 ;; esac
    premise_time_claims && return 0
    export ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0"
    printf 'NOTE leaks are not checked at GATE_TIME_SCALE=%s: LeakSanitizer'"'"'s scan at every exit is too slow here (ASan'"'"'s other checks stay on)\n' "$GATE_TIME_SCALE"
}

# Was THIS build linked with KSyntaxHighlighting? Read from the build's own
# link line, never from what gBASIC answers: a highlighter that broke on a
# build that has one must fail, not skip. Absent on riscv64's Ubuntu 24.04,
# which has no KF6 (2026-11-11).
premise_highlighter_built() {
    make -s print-ldlibs 2>/dev/null | tr ' ' '\n' | grep -qx -- -lKF6SyntaxHighlighting
}

# Can a tier read a process's peak resident size from outside? This is the only
# way a memory claim can be measured at all -- a program cannot watch its own
# high-water mark -- so where it is absent the claim is NOT measured and the
# tier must say which claim went unchecked.
premise_rss_meter() {
    if [ -z "${_premise_rss:-}" ]; then
        _premise_rss=no
        # MSYS2 has a /usr/bin/time, and what it reports for a native program
        # is its own wrapper's memory: measured, a control that should grow by
        # megabytes read 6020 -> 6024 kB. So there it is not a meter at all.
        case "$(uname -s)" in
            MINGW*|MSYS*|CYGWIN*) ;;
            *) if /usr/bin/time -f '%M' true >/dev/null 2>&1; then
                   _premise_rss=yes
               fi ;;
        esac
    fi
    [ "$_premise_rss" = yes ]
}

# A named pipe, which several tiers use to hold a child's stdin open.
premise_fifo() {
    if [ -z "${_premise_fifo:-}" ]; then
        _premise_fifo=no
        _premise_probe="$(mktemp -d)"
        if mkfifo "$_premise_probe/p" 2>/dev/null \
           && [ -p "$_premise_probe/p" ]; then
            _premise_fifo=yes
        fi
        rm -rf "$_premise_probe"
    fi
    [ "$_premise_fifo" = yes ]
}

# A REAL symlink, and this one is the trap rather than the convenience. MSYS
# `ln -s` COPIES by default, so a tier asserting that something does not follow
# a link gets handed a copy and PASSES VACUOUSLY -- deleting a copy leaves the
# original alone, which is exactly what such a tier concludes. Asking whether
# the thing made is a link is the whole probe, and the same question has to be
# asked of each link a tier makes, not just of this one.
premise_real_symlink() {
    if [ -z "${_premise_symlink:-}" ]; then
        _premise_symlink=no
        _premise_probe="$(mktemp -d)"
        printf 'x' > "$_premise_probe/target"
        if ln -s "$_premise_probe/target" "$_premise_probe/link" 2>/dev/null \
           && [ -L "$_premise_probe/link" ]; then
            _premise_symlink=yes
        fi
        rm -rf "$_premise_probe"
    fi
    [ "$_premise_symlink" = yes ]
}

# DOES THIS FILESYSTEM DISTINGUISH CASE? Not a question about the platform: a
# Linux CIFS or FAT mount does not, macOS's default does not, and NTFS does not
# either (it can be told to, per directory). Where it does not, `f.txt` and
# `F.txt` ARE one file, so a tier about naming must assert the OPPOSITE answer
# rather than skip -- `same_path` of those two is true there and false here,
# and both are right.
premise_case_sensitive_fs() {
    if [ -z "${_premise_case:-}" ]; then
        _premise_case=no
        _premise_probe="$(mktemp -d)"
        printf 'x' > "$_premise_probe/case"
        if [ ! -e "$_premise_probe/CASE" ]; then
            _premise_case=yes
        fi
        rm -rf "$_premise_probe"
    fi
    [ "$_premise_case" = yes ]
}

# Can this shell lower AND raise the stack limit, with the value TAKEN? Where
# it cannot -- Windows, where the reserve is set by the linker -- a tier about
# recursion depth is measuring the machine's default and not the bound it names.
#
# THE READ-BACK MUST BE MADE BY ANOTHER PROCESS, and it took two tries to get
# this right -- both failures said yes on the one platform the probe exists for.
#
#   1. Asking whether `ulimit -s 65536` SUCCEEDED. MSYS2's bash answers 0 and
#      changes nothing.
#   2. Asking the SAME SHELL what the limit is afterwards. Measured on the
#      win11 VM (2026-12-12):
#
#          asked  65536: same shell says 65536    child says 2032
#          asked   2048: same shell says 2048     child says 2032
#
#      The shell reports its own bookkeeping, not the operating system's. A
#      CHILD process reports what a program will actually get -- 2032 either
#      way there -- which is what every tier resting on this needs to know. A
#      gBASIC fixture recursed exactly as deep at 2 MB as at 8 MB, which is the
#      same fact from the other side.
#
# Takes the size a tier is about, in KB, since a shell may take one value and
# not another: a tier that runs at 64 MB asks `premise_stack_limit 65536`.
# The cache is per SIZE, so the forcing seam every other probe has still works:
# `_premise_stack_65536=no premise_stack_limit 65536` takes the skip path.
premise_stack_limit() {
    _premise_stack_kb=${1:-8192}
    eval "_premise_stack_was=\${_premise_stack_$_premise_stack_kb:-}"
    if [ -z "$_premise_stack_was" ]; then
        # `sh`, not "$SHELL": the variable may be unset or name something that
        # is not a shell, and `ulimit -s` is a builtin of every shell here.
        if [ "$( ( ulimit -s "$_premise_stack_kb" 2>/dev/null; sh -c 'ulimit -s' ) 2>/dev/null )" \
             = "$_premise_stack_kb" ]; then
            _premise_stack_was=yes
        else
            _premise_stack_was=no
        fi
        eval "_premise_stack_$_premise_stack_kb=\$_premise_stack_was"
    fi
    [ "$_premise_stack_was" = yes ]
}

# A PSEUDO-TERMINAL FROM PYTHON, which is how every tier here drives a program
# that reads keys: tests/repl_pty.py, tests/term/drive.py, the kernel's driver.
# Python's `pty` module is POSIX-only and is simply absent on Windows (measured:
# `import pty` fails there), so a tier that needs one cannot be built at all and
# must say which behaviour went unmeasured. ConPTY is Windows' own answer and
# nothing here speaks it yet.
premise_pty() {
    if [ -z "${_premise_pty:-}" ]; then
        _premise_pty=no
        if command -v python3 >/dev/null 2>&1 \
           && python3 -c 'import pty, os; pid, fd = pty.fork(); os._exit(0) if pid == 0 else os.close(fd)' \
                >/dev/null 2>&1; then
            _premise_pty=yes
        fi
    fi
    [ "$_premise_pty" = yes ]
}

# `os.statvfs` FROM PYTHON, the independent oracle for disk_space(). Absent on
# Windows (measured), where the same numbers come from GetDiskFreeSpaceExW and
# an oracle would have to call that -- which is the call under test, so it would
# be no oracle at all.
premise_statvfs() {
    if [ -z "${_premise_statvfs:-}" ]; then
        _premise_statvfs=no
        if command -v python3 >/dev/null 2>&1 \
           && python3 -c 'import os; os.statvfs(".")' >/dev/null 2>&1; then
            _premise_statvfs=yes
        fi
    fi
    [ "$_premise_statvfs" = yes ]
}

# CAN THIS SHELL HAND THE BINARY A NAMED ZONE IN `TZ`? The ninth instance of
# the premise hazard this file exists for, and the sharpest: an MSYS2 shell
# DELETES a slash-bearing TZ on the way to a native program. Measured on win11,
# 2026-12-16, by asking gbasic.exe itself:
#
#     TZ=Asia/Kolkata  -> env("TZ") is nothing
#     TZ=EST5EDT       -> "EST5EDT"
#     TZ=HELLO         -> "HELLO"
#     GBTEST=Asia/Kolkata -> "Asia/Kolkata"
#
# so it is TZ specifically, and only when the value holds a `/`: Cygwin owns TZ,
# resolves a named zone against a zoneinfo directory MSYS2 does not ship, and
# drops what it cannot read. `MSYS2_ENV_CONV_EXCL=TZ` does not change it, that
# being the path-conversion switch and this not being a path conversion.
#
# WHY THIS IS WORSE THAN A MISSED SKIP. The zone tiers of run_utc_clock and
# run_dates set TZ and compare; with TZ deleted they were reading the MACHINE's
# own zone every time, so `America/New_York` PASSED on a machine already at -4
# while `Asia/Kolkata` failed -- a green check measuring nothing, which is the
# one outcome this file is here to prevent. The product was right the whole
# time: launched by cmd.exe with no Cygwin shell in between, the same binary
# answers 5h30 for Kolkata, 13h45 for Pacific/Chatham and -2h30 for
# America/St_Johns, and refuses `Not/AZone` in the words §50.7 settled on.
#
# SO THE PROBE ASKS THE DOER, in the spelling the doer must receive, and a tier
# that cannot get its zone through says nothing was measured rather than
# reporting on the machine's own clock.
#
# SUPERSEDED, 2026-12-17, BY A ROUTE RATHER THAN A VERDICT. A probe that can
# only answer yes or no leaves a platform's whole zone surface unmeasured when
# it answers no, and §50.7 left exactly that owed: the Windows rows of the
# matrix were gathered BY HAND, through cmd.exe. `gb_tz` (tests/portable.sh)
# sets the zone on the far side of the boundary instead and `gb_tz_route` says
# which way it got there -- `direct`, `launcher`, or `none`, which is the only
# answer that still means nothing can be measured. This wrapper remains for a
# caller that really does need "the shell itself carries TZ", which the
# POSIX-explicit-path control does.
premise_tz_env() { [ "$(gb_tz_route)" = direct ]; }

# CAN A RUNNING PROCESS'S RESIDENT MEMORY BE READ FROM OUTSIDE, RIGHT NOW?
# Not the same question as premise_rss_meter, which asks about `/usr/bin/time`
# and therefore about a process that has ALREADY FINISHED. A sustained-workload
# tier has to watch memory while the server is still serving, which `time`
# cannot do and gBASIC cannot either: `process.info(pid)` answers
# `{ pid, alive, started, command }` and nothing about memory, and
# `peak_memory` exists only for a reaped child that was given a limit. So the
# meter is the platform's own, and this asks WHETHER THERE IS ONE -- of this
# shell, which is a process known to be alive. That is not the same as asking
# whether the tier's own subject can be read: under MSYS2 this shell is a
# Cygwin process with a /proc and the server it starts is a native .exe without
# one, and for a day run_web_sustained reported a server that had died. A
# caller must take one reading of its OWN subject before it trusts the rest.
premise_live_rss() {
    if [ -z "${_premise_live_rss:-}" ]; then
        _premise_live_rss=no
        if [ -r "/proc/$$/status" ] \
           && grep -q '^VmRSS:' "/proc/$$/status" 2>/dev/null; then
            _premise_live_rss=yes
        elif command -v tasklist >/dev/null 2>&1; then
            _premise_live_rss=yes
        fi
    fi
    [ "$_premise_live_rss" = yes ]
}

# The resident kilobytes of a live pid, or nothing when it cannot be read --
# including when the process has gone, which a caller sampling over time must
# tell from a reading of zero.
#
# TWO METERS, BECAUSE A PID DOES NOT MEAN ONE THING ON BOTH PLATFORMS. Under
# MSYS2 the shell is a Cygwin process with a /proc of its own, so the probe
# above passes -- but a server it starts is a NATIVE .exe, and the pid that
# server reports of ITSELF (`process.self().pid`, which is what a runner that
# cannot use `$!` must go by) is the Windows one, which /proc has no entry for.
# Windows' own tasklist reads that pid directly, and its Mem Usage column is the
# working set: the quantity VmRSS names. Measured on 2026-12-17 against one
# gbasic serving: 16640 kB through /proc by its Cygwin pid, 16,620 K through
# tasklist by its Windows pid.
premise_rss_kb() {
    if [ -r "/proc/$1/status" ]; then
        sed -n 's/^VmRSS:[[:space:]]*\([0-9]*\).*/\1/p' "/proc/$1/status" 2>/dev/null
        return
    fi
    command -v tasklist >/dev/null 2>&1 || return
    # MSYS2 rewrites an argument that looks like a POSIX path, so `/FI` reaches
    # tasklist as C:/msys64/FI and it refuses the whole call by name.
    # A filter matching nothing prints one INFO sentence, which has no `","` in
    # it and so leaves no field 5 to read.
    MSYS2_ARG_CONV_EXCL='*' tasklist /FI "PID eq $1" /FO CSV /NH 2>/dev/null |
        tr -d '\r' |
        awk -F'","' 'NF >= 5 { gsub(/[^0-9]/, "", $5); if ($5 != "") { print $5; exit } }'
}
