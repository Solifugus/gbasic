# tests/portable.sh -- GNU coreutils behaviour on a machine that ships BSD tools.
#
# Sourced, like tests/valgrind_tier.sh:  . "$(dirname "$0")/portable.sh"
#
# WHY THIS EXISTS. `timeout` appears in 90 of 154 suites and is GNU coreutils --
# it is NOT on a stock macOS. Measured before writing anything: the other real
# gaps are `stat -c` (four format specifiers, three files) and `sha256sum` (four
# files, one identical shape). `ls --long-option` looked like an 18-file problem
# and is a FALSE POSITIVE -- those are `ls` followed by a `-----` separator line
# in a suite's own output.
#
# PYTHON READS AND WRITES TEXT IN THE LOCALE'S ENCODING, and on Windows that is
# a code page, not UTF-8. A helper that opens a source file -- the tree's files
# are UTF-8 -- then dies with a UnicodeDecodeError where cp1252 has no character
# for a byte: measured on the win11 VM 2026-12-11, where tests/make_deps_check.py
# died on every object AND ON ITS OWN CONTROLS, so the suite reported a failure
# that said nothing and could not have reported a real gap. UTF-8 mode is the
# shim, installed only where the platform needs it, so that the rule above --
# this file defines NOTHING on Linux -- still holds.
#
# A TEMPORARY DIRECTORY IN A FORM BOTH WORLDS READ, for the same reason. 247 of
# the 289 suites take theirs from `mktemp -d`, which on MSYS answers
# /tmp/tmp.XXXXXX -- a path only MSYS knows, since it is MSYS's own mount of
# C:\msys64\tmp. A suite then WRITES THAT PATH INTO A FIXTURE'S SOURCE, where
# no tool can convert it, and gbasic.exe, a native Windows program with no
# mount table, cannot find the file: measured on the win11 VM 2026-12-11 as
# "permissions could not read /tmp/...", "file_modified could not read ...",
# "SQLite connection failed: unable to open database file", "xlsx.open: cannot
# read ...", across a dozen suites, one of which reported it as "an exact
# integer parameter lost a digit". MSYS's own tools read the C:/... form too,
# so pointing TMPDIR at it makes `mktemp -d` answer a path BOTH sides
# understand and leaves every suite unchanged.
case "$(uname -s 2>/dev/null)" in
    MINGW*|MSYS*|CYGWIN*)
        export PYTHONUTF8=1
        if [ -z "${GB_TMPDIR_NATIVE:-}" ] && command -v cygpath >/dev/null 2>&1; then
            _gb_tmp="$(cygpath -m "${TMPDIR:-/tmp}" 2>/dev/null || true)"
            if [ -n "$_gb_tmp" ] && [ -d "$_gb_tmp" ]; then
                TMPDIR="$_gb_tmp"
                export TMPDIR GB_TMPDIR_NATIVE=1
            fi
            unset _gb_tmp
        fi
        ;;
esac

# ON LINUX THIS FILE DEFINES NOTHING. Every shim is installed only when the
# native tool is ABSENT, so sourcing it on a machine with coreutils changes
# nothing at all -- which is what makes adding it to 90 suites a safe edit
# rather than a behavioural one. run_portable.sh asserts that.
#
# THE LOAD-BEARING RULE IS THAT `timeout` MAY NEVER BECOME A NO-OP. Most of
# those 90 uses exist because A HANG IS NOT A FAILURE: without a bound a hung
# fixture sits there until run_all.sh's per-suite cap, reporting nothing, which
# is the third way this gate can go quiet (the others being a suite that SKIPS
# and a discovery pass that SHRINKS). A shim that quietly ran the command
# unbounded would be worse than no shim, because the suite would still print
# PASS. So if no bound can be provided, this REFUSES.
#
# GB_PORTABLE_FORCE names a shim to install even where the native tool exists,
# which is the only way to exercise the fallback on the machine we develop on.
# A fallback that has never run is a fallback that does not work.

GB_PORTABLE_SHIMS=""
_gb_portable_forced() {
    case ":${GB_PORTABLE_FORCE:-}:" in (*":$1:"*) return 0 ;; esac
    return 1
}
_gb_portable_need() {   # $1 = tool name -- true when a shim must be installed
    _gb_portable_forced "$1" && return 0
    command -v "$1" >/dev/null 2>&1 && return 1
    return 0
}
_gb_portable_note() { GB_PORTABLE_SHIMS="${GB_PORTABLE_SHIMS:+$GB_PORTABLE_SHIMS }$1"; }

# --- timeout ------------------------------------------------------------------
# Accepts the two shapes this tree uses: `timeout SECS cmd...` and
# `timeout -k KILL_AFTER SECS cmd...`. The -k form is not decoration: this
# interpreter installs a SIGTERM handler for pool drain, so a bound that might
# not fire is not a bound.
#
# THE TIMEOUT IS REPORTED BY A MARKER, NOT BY GUESSING FROM THE EXIT STATUS.
# Mapping 143 (128+SIGTERM) to GNU's 124 would call every command a caller
# legitimately SIGTERMs a timeout, and this tree has suites that do exactly
# that on purpose.
if _gb_portable_need timeout; then
    if command -v gtimeout >/dev/null 2>&1 && ! _gb_portable_forced timeout_shell; then
        timeout() { gtimeout "$@"; }
        _gb_portable_note "timeout=gtimeout"
    else
        timeout() {
            local kill_after="" dur fired status=0 cmd_pid wd_pid
            while [ $# -gt 0 ]; do
                case "$1" in
                    -k)  kill_after="$2"; shift 2 ;;
                    -k*) kill_after="${1#-k}"; shift ;;
                    --)  shift; break ;;
                    -*)  shift ;;
                    *)   break ;;
                esac
            done
            dur="$1"; shift
            [ $# -gt 0 ] || { echo "portable.sh: timeout: no command given" >&2; return 125; }
            fired="$(mktemp)" || { echo "portable.sh: timeout: no mktemp -- refusing to run unbounded" >&2; return 125; }
            rm -f "$fired"
            "$@" & cmd_pid=$!
            (
                sleep "$dur"
                kill -0 "$cmd_pid" 2>/dev/null || exit 0
                : > "$fired"
                kill -TERM "$cmd_pid" 2>/dev/null
                if [ -n "$kill_after" ]; then
                    sleep "$kill_after"
                    kill -KILL "$cmd_pid" 2>/dev/null
                fi
            ) & wd_pid=$!
            wait "$cmd_pid" 2>/dev/null || status=$?
            # ITS SLEEP FIRST: killing only the watchdog subshell left the sleep
            # running out the bound, holding whatever output pipe it inherited.
            pkill -TERM -P "$wd_pid" 2>/dev/null
            kill -TERM "$wd_pid" 2>/dev/null
            wait "$wd_pid" 2>/dev/null || :
            if [ -e "$fired" ]; then rm -f "$fired"; return 124; fi
            rm -f "$fired"
            return "$status"
        }
        _gb_portable_note "timeout=shell"
    fi
fi

# --- stat ---------------------------------------------------------------------
# Only the four specifiers this tree uses, named for what they MEAN rather than
# wrapping `stat` itself: BSD stat spells the format differently AND orders its
# arguments differently, so a wrapper pretending to be `stat -c` would be a
# second thing to get wrong.
if _gb_portable_need stat || _gb_portable_forced stat; then
    gb_stat_mode()   { stat -f '%Lp' "$1"; }
    gb_stat_device() { stat -f '%d'  "$1"; }
    gb_stat_inode()  { stat -f '%i'  "$1"; }
    gb_stat_size()   { stat -f '%z'  "$1"; }
    _gb_portable_note "stat=bsd"
else
    gb_stat_mode()   { stat -c '%a' "$1"; }
    gb_stat_device() { stat -c '%d' "$1"; }
    gb_stat_inode()  { stat -c '%i' "$1"; }
    gb_stat_size()   { stat -c '%s' "$1"; }
fi

# --- sha256sum ----------------------------------------------------------------
if _gb_portable_need sha256sum; then
    if command -v shasum >/dev/null 2>&1; then
        sha256sum() { shasum -a 256 "$@"; }
        _gb_portable_note "sha256sum=shasum"
    elif command -v openssl >/dev/null 2>&1; then
        # openssl prints "SHA2-256(file)= hex"; the callers all take field 1 of
        # `cut -d' ' -f1`, so the hex must come FIRST.
        sha256sum() { for f in "$@"; do printf '%s  %s\n' "$(openssl dgst -sha256 -r "$f" | cut -d' ' -f1)" "$f"; done; }
        _gb_portable_note "sha256sum=openssl"
    else
        sha256sum() { echo "portable.sh: no sha256 tool (sha256sum, shasum, openssl)" >&2; return 127; }
        _gb_portable_note "sha256sum=MISSING"
    fi
fi

# --- MSYS2's argument conversion ----------------------------------------------
# MSYS2 rewrites an argument that LOOKS like a POSIX path into a Windows one on
# its way to a native program, and an X.509 subject is such an argument:
# `openssl req -subj "/CN=localhost"` reached openssl as
# 'C:/msys64/CN=localhost' and was refused, so every certificate-making tier
# failed before it tested anything (block_tls, 2026-11-12). Subjects are
# excluded by their prefix; exported so a helper script inherits it.
case "$(uname -s 2>/dev/null)" in
    MSYS_NT*|MINGW*)
        case ";${MSYS2_ARG_CONV_EXCL:-};" in
            *";/CN=;"*) ;;
            *) export MSYS2_ARG_CONV_EXCL="${MSYS2_ARG_CONV_EXCL:+$MSYS2_ARG_CONV_EXCL;}/CN=;/O=" ;;
        esac
        ;;
esac

# --- pgrep -f / pkill -f, on Windows --------------------------------------------
# MSYS2 HAS NEITHER, and the suites that use them tolerate a missing one by
# design (`2>/dev/null || true`), so a fixture they meant to kill was left
# running and the check that it had gone passed WITHOUT LOOKING. Measured on
# run_qt_dialog, 2026-11-14: a gBASIC process holding a modal dialog outlived
# the suite and locked gbasic.exe against the next build. Native processes are
# Windows', not MSYS's, so they are asked of Windows (Win32_Process) and ended
# with taskkill. The command line is matched as a POSIX one would read: quotes
# removed, `\` as `/`, and `.exe` dropped, so `pgrep -f "gbasic tests/x.bas"`
# finds `C:\...\gbasic.exe tests/x.bas`. Only `-f PATTERN` (and pkill's signal,
# which is always a kill here) is supported; anything else is refused aloud.
case "$(uname -s 2>/dev/null)" in
    MSYS_NT*|MINGW*|CYGWIN*)
        if _gb_portable_need pgrep; then
            _gb_win_pgrep() {   # ERE -> Windows pids whose command line matches
                powershell.exe -NoProfile -Command "Get-CimInstance Win32_Process | ForEach-Object { [string]\$_.ProcessId + ' ' + \$_.CommandLine }" \
                    2>/dev/null | tr -d '\r' | sed -e 's/"//g' -e 's|\\|/|g' -e 's/\.exe\b//Ig' \
                    | grep -E -- "^[0-9]+ .*$1" | grep -vE -- "powershell|pgrep|pkill|grep " | cut -d' ' -f1
            }
            pgrep() {
                [ "${1:-}" = -f ] && [ $# = 2 ] || { echo "portable.sh: pgrep: only -f PATTERN is supported" >&2; return 2; }
                local pids
                pids=$(_gb_win_pgrep "$2")
                [ -n "$pids" ] || return 1
                printf '%s\n' "$pids"
            }
            pkill() {
                case "${1:-}" in -[A-Z0-9]*) shift ;; esac
                [ "${1:-}" = -f ] && [ $# = 2 ] || { echo "portable.sh: pkill: only [-SIGNAL] -f PATTERN is supported" >&2; return 2; }
                local pids p
                pids=$(_gb_win_pgrep "$2")
                [ -n "$pids" ] || return 1
                for p in $pids; do taskkill //F //PID "$p" >/dev/null 2>&1; done
                return 0
            }
            _gb_portable_note "pgrep=windows pkill=windows"
        fi
        ;;
esac

# --- /proc ---------------------------------------------------------------------
# NOT SHIMMED, DELIBERATELY. Six suites read /proc to measure something about a
# live process -- a peak RSS from VmHWM, an open-descriptor audit, a pid's
# status. Those are not tool differences, they are a different mechanism (macOS
# needs proc_pidinfo or ps), and a shim returning a plausible wrong number is
# how a measurement tier starts measuring nothing. A suite asks this and SKIPS
# with a reason, which run_all.sh already reports separately from a pass.
# Forceable (GB_PORTABLE_FORCE=noproc) for the same reason every shim here is:
# the branch that matters runs only on a machine we do not have, and a branch
# that has never run does not work.
# MSYS2/Cygwin HAS a /proc, and it is the same trap one level down: it
# describes MSYS processes, so a NATIVE interpreter's VmHWM and descriptors are
# not in it -- xml_bigfile "never sampled VmHWM" and the fd audit would count
# nothing. Cygwin marks its emulation with /proc/self/winpid, so that answers no.
gb_have_proc() {
    _gb_portable_forced noproc && return 1
    [ -r /proc/self/status ] && [ ! -e /proc/self/winpid ]
}

# --- GATE_TIME_SCALE: a slow machine -----------------------------------------------
# A machine slower than the ones these bounds were measured on -- riscv64 under
# QEMU runs this interpreter about 48x slower than an x86 desktop (2026-11-11) --
# fails on TIME rather than on answers: 13 of the 29 failures of the first
# riscv64 gate. GATE_TIME_SCALE=N (N > 1) multiplies every `timeout` bound, the
# -k grace with it, so a hang is still caught and only the patience changes.
# Ceilings that assert a speed (a "40k rows in 1200 ms") are NOT scaled: a
# figure from one machine is not a claim about another, so premise_time_claims
# (premise.sh) makes those tiers skip, saying so. Unset or 1: nothing changes,
# which run_portable asserts.
gb_time_scale() {   # the scale, or 1
    case "${GATE_TIME_SCALE:-}" in
        ''|*[!0-9.]*) echo 1 ;;
        *) awk -v s="$GATE_TIME_SCALE" 'BEGIN { print (s > 1 ? s : 1) }' ;;
    esac
}
_gb_scale_duration() {   # 120 | 5s | 0.5 | 2m -> scaled, in seconds
    awk -v d="$1" -v s="$(gb_time_scale)" 'BEGIN {
        u = substr(d, length(d)); m = 1
        if (u == "s") { d = substr(d, 1, length(d) - 1) }
        else if (u == "m") { d = substr(d, 1, length(d) - 1); m = 60 }
        else if (u == "h") { d = substr(d, 1, length(d) - 1); m = 3600 }
        else if (u == "d") { d = substr(d, 1, length(d) - 1); m = 86400 }
        printf "%d\n", d * m * s + 0.999 }'
}
# ONCE: run_all.sh sources this, exports the wrapper, and every suite sources
# it again -- where `timeout` is already the wrapper, and wrapping it again made
# the inner call the wrapper itself, recursing for ever (riscv64's first scaled
# gate sat 90 minutes in its first suite, 2026-11-11).
if [ "$(gb_time_scale)" != 1 ] && [ "$(type -t _gb_timeout_inner)" = function ]; then
    _gb_portable_note "timeout*$(gb_time_scale)"
elif [ "$(gb_time_scale)" != 1 ]; then
    if [ "$(type -t timeout)" = function ]; then
        eval "$(declare -f timeout | sed '1s/^timeout/_gb_timeout_inner/')"
    else
        _gb_timeout_inner() { command timeout "$@"; }
    fi
    # TERM a process and everything below it. STOPPED FIRST, top down, so none
    # can start a child between being listed and being killed: on s390x a kill
    # that came while the shell fallback was still starting left its watchdog
    # (forked after its parent was listed) running out the bound (2026-11-15).
    # Then TERM deepest first, each continued so the signal lands.
    _gb_term_tree() {
        local c
        kill -STOP "$1" 2>/dev/null
        for c in $(pgrep -P "$1" 2>/dev/null); do _gb_term_tree "$c"; done
        kill -TERM "$1" 2>/dev/null
        kill -CONT "$1" 2>/dev/null
    }
    timeout() {
        local args=()
        while [ $# -gt 0 ]; do
            case "$1" in
                -k|-s)  args+=("$1"); [ "$1" = -k ] && args+=("$(_gb_scale_duration "$2")") || args+=("$2"); shift 2 ;;
                -k*)    args+=(-k "$(_gb_scale_duration "${1#-k}")"); shift ;;
                --)     shift; break ;;
                -*)     args+=("$1"); shift ;;
                *)      break ;;
            esac
        done
        args+=("$(_gb_scale_duration "$1")"); shift
        if [ "${BASHPID:-$$}" = "$$" ]; then
            _gb_timeout_inner "${args[@]}" "$@"
            return
        fi
        # IN A SUBSHELL, which is what `timeout ... &` makes: its $! is this
        # subshell, not `timeout`, and a kill of it once left the real timeout
        # and its command running for the whole scaled bound (run_net left five
        # servers per run on s390x, 2026-11-14). So the command runs behind it
        # and a TERM, INT or HUP is passed on -- to everything below it, since
        # a backgrounded function is one subshell more and the shell fallback
        # puts its watchdog's sleep one deeper still. `<&0` keeps standard
        # input, which bash replaces with /dev/null for a background command.
        local child rc saved
        saved=$(trap -p TERM INT HUP)
        _gb_timeout_inner "${args[@]}" "$@" <&0 &
        child=$!
        trap '_gb_term_tree "$child"' TERM INT HUP
        while :; do
            wait "$child"; rc=$?
            kill -0 "$child" 2>/dev/null || break
        done
        trap - TERM INT HUP
        eval "$saved"
        return "$rc"
    }
    export -f timeout _gb_timeout_inner _gb_term_tree _gb_scale_duration gb_time_scale
    _gb_portable_note "timeout*$(gb_time_scale)"
fi

export GB_PORTABLE_SHIMS

# ---------------------------------------------------------------------------
# RUNNING THE BINARY WITH A NAMED ZONE IN `TZ`, ON A PLATFORM THAT DELETES IT
#
# `TZ=Asia/Kolkata ./gbasic prog.bas` does not do that from an MSYS2 shell.
# Cygwin owns `TZ`, honours a named zone for its OWN processes, and DELETES a
# slash-bearing value on the way to a native program whose C runtime would
# misread an IANA name -- measured 2026-12-16 by asking gbasic.exe itself, which
# received nothing for `TZ=Asia/Kolkata` while `TZ=EST5EDT`, `TZ=HELLO` and
# `GBTEST=Asia/Kolkata` all arrived intact. `MSYS2_ENV_CONV_EXCL` does not
# change it: that is the path-conversion switch and this is not one.
#
# With `TZ` gone the zone tiers read the MACHINE's own zone, so on a machine
# already at -4 `America/New_York` PASSED while `Asia/Kolkata` was quietly
# wrong. §50.7 of docs/windows_port_status.md records the product side as
# already correct -- launched by cmd.exe the same gbasic.exe answers
# `5 hours 30 minutes` for Kolkata, `13 hours 45 minutes` for Chatham -- and
# leaves this owed: the Windows rows of the matrix were gathered BY HAND,
# through cmd.exe, rather than by the suites.
#
# This is that launcher. The value is set on the far side of the boundary, by a
# .cmd the shell writes, so the zone reaches the binary by the same route a
# person at a command prompt would use. Where the shell can hand `TZ` over
# directly -- every POSIX platform -- nothing is launched and the direct form
# is used, so Linux runs exactly the command it ran before.
#
#   gb_tz Asia/Kolkata prog.bas arg...      # ./gbasic with TZ set
#   GB_TZ_TIMEOUT=60 gb_tz ... ; GB_TZ_BIN=./other
#
# A `timeout` cannot wrap a shell function, so the bound is an argument.
gb_tz_route() {
    if [ -z "${_gb_tz_route:-}" ]; then
        _gb_tz_route=none
        local d; d="$(mktemp -d)"
        printf 'print env("TZ")\n' > "$d/tz.bas"
        local bin="${GB_TZ_BIN:-./gbasic}"
        if [ -x "$bin" ] || [ -x "$bin.exe" ]; then
            if [ "$(TZ=Asia/Kolkata "$bin" "$d/tz.bas" 2>/dev/null | tr -d '\r')" \
                 = "Asia/Kolkata" ]; then
                _gb_tz_route=direct
            elif command -v cmd.exe >/dev/null 2>&1 \
                 && command -v cygpath >/dev/null 2>&1 \
                 && [ "$(_gb_tz_launch Asia/Kolkata "$d/tz.bas" 2>/dev/null | tr -d '\r')" \
                      = "Asia/Kolkata" ]; then
                _gb_tz_route=launcher
            fi
        fi
        rm -rf "$d"
    fi
    printf '%s\n' "$_gb_tz_route"
}

_gb_tz_launch() { # zone args... -- through a .cmd, for a shell that strips TZ
    local zone="$1"; shift
    local d; d="$(mktemp -d)"
    local bin="${GB_TZ_BIN:-./gbasic}"
    [ -x "$bin" ] || bin="$bin.exe"
    # CRLF, because cmd.exe reads a .cmd line by line and a bare LF leaves the
    # trailing character in the value it just set.
    {   printf '@echo off\r\n'
        printf 'set TZ=%s\r\n' "$zone"
        printf '"%s" %%*\r\n' "$(cygpath -w -- "$bin")"
    } > "$d/gbtz.cmd"
    local wargs=() a
    for a in "$@"; do
        # Only a path that EXISTS is translated: an argument like `-240` is a
        # number, and cygpath would make a path of it.
        if [ -e "$a" ]; then wargs+=("$(cygpath -w -- "$a")"); else wargs+=("$a"); fi
    done
    local rc=0 t=()
    [ -n "${GB_TZ_TIMEOUT:-}" ] && t=(timeout "$GB_TZ_TIMEOUT")
    MSYS2_ARG_CONV_EXCL='*' "${t[@]}" cmd.exe /c "$(cygpath -w -- "$d/gbtz.cmd")" \
        "${wargs[@]}" || rc=$?
    rm -rf "$d"
    return $rc
}

gb_tz() { # zone args...
    local zone="$1"; shift
    if [ "$(gb_tz_route)" = launcher ]; then
        _gb_tz_launch "$zone" "$@"
        return
    fi
    local t=(); [ -n "${GB_TZ_TIMEOUT:-}" ] && t=(timeout "$GB_TZ_TIMEOUT")
    "${t[@]}" env TZ="$zone" "${GB_TZ_BIN:-./gbasic}" "$@"
}
