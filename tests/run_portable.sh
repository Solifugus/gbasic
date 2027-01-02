#!/usr/bin/env bash
# tests/portable.sh -- the shims that let this gate run on a machine without GNU
# coreutils, and the reason each one is shaped the way it is.
#
# THIS SUITE EXISTS BECAUSE THE SHIMS CANNOT OTHERWISE RUN HERE. On Linux
# portable.sh installs NOTHING by design, so every fallback in it is dead code
# on the machine it was written on -- and a fallback that has never run is a
# fallback that does not work. GB_PORTABLE_FORCE exists for this suite.
#
# THE LOAD-BEARING TIER IS "NEVER UNBOUNDED". 90 suites pass `timeout` a bound
# because a hung fixture otherwise sits until run_all.sh's per-suite cap while
# reporting nothing -- and a shim that quietly ran the command unbounded would
# still print PASS. So the hang tier is itself bounded by the REAL timeout, and
# it fails if the shim lets a hang through.
set -uo pipefail
cd "$(dirname "$0")/.."
# portable.sh is tested under conditions this suite sets: a gate run with
# GATE_TIME_SCALE would otherwise change what every tier below asserts. The
# scale has its own tier, which sets it.
unset GATE_TIME_SCALE
# ...and the wrapper a scaled gate exported to this shell (export -f), which
# unsetting the variable leaves in place: every child bash would inherit it,
# and the first tier would see a function where the real binary should be.
unset -f timeout _gb_timeout_inner _gb_term_tree _gb_scale_duration gb_time_scale 2>/dev/null

pass=0; fail=0
ok()   { printf '  ok   %s\n' "$1"; pass=$((pass+1)); }
bad()  { printf '  FAIL %s\n' "$1"; fail=$((fail+1)); }
is()   { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1: got [$2], want [$3]"; fi }

# WHAT portable.sh MAY SHIM IS WHAT THIS MACHINE DOES NOT HAVE, and on a GNU
# machine that is nothing at all -- the claim the first tier exists to hold, and
# what makes adding a source line to 209 suites a no-op. MSYS2 has GNU coreutils
# but NOT procps, so pgrep and pkill are shimmed there, behind
# `_gb_portable_need pgrep`, which keeps it a statement about the MACHINE and not
# about the platform. Four tiers wrote the expected list as "[]" or
# "[timeout*50]" by hand, and all four called that shim a defect on the one
# platform it was written for (measured on the win11 VM, 2026-12-11). So the
# expectation is built: this machine's own shims, then whatever the tier asked
# for, in the order portable.sh notes them.
# COMPARED AS A SET, not in order: portable.sh notes each shim where it installs
# it, so this machine's own sit WHERE THEY FALL among the ones a tier asks for
# (timeout=shell before pgrep, the scale after both) -- writing them as a prefix
# got the forced-shell tier wrong, which is what reading the order off one
# platform's output does.
base_shims=""
command -v pgrep >/dev/null 2>&1 || base_shims="pgrep=windows pkill=windows"
set_of() { printf '%s' "$1" | tr -d '[]' | tr ' ' '\n' | sort | tr '\n' ' '; }
shims() { set_of "${base_shims:+$base_shims }$*"; }

echo "TIER on this machine portable.sh must change nothing"
# Adding a source line to 90 suites is only safe if it is a no-op here.
out="$(bash -c '. tests/portable.sh; echo "[$GB_PORTABLE_SHIMS]"; type -t timeout')"
is "no shim is installed where the native tool exists" "$(set_of "$(printf '%s' "$out" | head -1)")" "$(shims)"
is "timeout is still the real binary, not a function" "$(printf '%s' "$out" | tail -1)" "file"

echo "TIER the shell timeout fallback"
run_forced() { GB_PORTABLE_FORCE="timeout:timeout_shell" bash -c '. tests/portable.sh; '"$1"'; echo "status=$?"'; }

is "a command that finishes keeps its own exit status" \
   "$(run_forced 'timeout 10 true')" "status=0"
is "and a nonzero status is passed through, not swallowed" \
   "$(run_forced 'timeout 10 sh -c "exit 7"')" "status=7"
is "the shim is actually a function when forced" \
   "$(GB_PORTABLE_FORCE=timeout:timeout_shell bash -c '. tests/portable.sh; type -t timeout')" "function"

# A HANG MUST BE KILLED AND REPORTED AS 124, like GNU timeout. Bounded by the
# REAL timeout, because if the shim is broken this is exactly a hang.
got="$(timeout 30 env GB_PORTABLE_FORCE=timeout:timeout_shell \
        bash -c '. tests/portable.sh; timeout 1 sleep 60; echo "status=$?"' 2>/dev/null)"
is "a hang is killed and reported 124" "$got" "status=124"

# -k, for a child that ignores SIGTERM. Without it the bound is advisory, which
# matters here because this interpreter installs a SIGTERM handler.
got="$(timeout 30 env GB_PORTABLE_FORCE=timeout:timeout_shell \
        bash -c '. tests/portable.sh; timeout -k 1 1 sh -c "trap \"\" TERM; sleep 60"; echo "status=$?"' 2>/dev/null)"
is "-k kills a child that ignores SIGTERM" "$got" "status=124"

echo "TIER it refuses rather than running unbounded"
is "no command given is a refusal, not a silent success" \
   "$(run_forced 'timeout 5' 2>/dev/null)" "status=125"

echo "TIER a timeout is reported by what HAPPENED, not guessed from the status"
# THE PRECISION POINT, and the reason this shim uses a marker file. Mapping exit
# 143 to GNU's 124 would call every command a caller deliberately SIGTERMs a
# timeout -- and this tree has suites that SIGTERM a child on purpose
# (run_lock_signal, run_web_pool's drain, run_stream's mid-output kill).
got="$(timeout 30 env GB_PORTABLE_FORCE=timeout:timeout_shell bash -c '
    . tests/portable.sh
    timeout 30 sh -c "kill -TERM \$\$" ; echo "status=$?"' 2>/dev/null)"
is "a command SIGTERMed by someone else is NOT called a timeout" "$got" "status=143"

echo "TIER GATE_TIME_SCALE: a slow machine's patience, nothing else"
# riscv64 under QEMU runs ~48x slower (2026-11-11); the scale multiplies every
# bound and keeps every other property of `timeout`
sc() { GATE_TIME_SCALE="$1" bash -c '. tests/portable.sh; '"$2"; }
is "durations are multiplied, rounded up to whole seconds" \
   "$(sc 50 'echo $(_gb_scale_duration 120) $(_gb_scale_duration 0.2) $(_gb_scale_duration 2m)')" "6000 10 6000"
got="$(sc 1 'echo "[$GB_PORTABLE_SHIMS] $(type -t timeout)"')"
is "a scale of 1 installs nothing" "$(set_of "${got% *}") ${got##* }" "$(shims) file"
is "a scale below 1 is no scale" "$(set_of "$(sc 0.5 'echo "[$GB_PORTABLE_SHIMS]"')")" "$(shims)"
is "and nonsense is no scale" "$(set_of "$(sc abc 'echo "[$GB_PORTABLE_SHIMS]"')")" "$(shims)"
is "a scale says so among the shims" "$(set_of "$(sc 50 'echo "[$GB_PORTABLE_SHIMS]"')")" "$(shims 'timeout*50')"
is "a command that finishes keeps its own exit status" "$(sc 50 'timeout 1 sh -c "exit 7"; echo "status=$?"')" "status=7"
# the bound is real, and later: 0.02 s x 50 is 1 s, and a 1 s kill still comes
t0=$(date +%s%N)
got="$(sc 50 'timeout 0.02 sleep 30; echo "status=$?"')"
ms=$(( ($(date +%s%N) - t0) / 1000000 ))
is "a hang is still killed and reported 124" "$got" "status=124"
if [ "$ms" -ge 900 ] && [ "$ms" -lt 10000 ]; then ok "and only after the scaled bound (${ms}ms for 0.02s x 50)"
else bad "the scaled bound fired after ${ms}ms, wanting about 1000"; fi
# GNU timeout answers 137 when -k had to KILL (124 is for a TERM that worked)
t0=$(date +%s%N)
got="$(sc 50 'timeout -k 0.02 0.02 sh -c "trap \"\" TERM; exec sleep 30"; echo "status=$?"')"
ms=$(( ($(date +%s%N) - t0) / 1000000 ))
is "-k still kills what ignores TERM" "$got" "status=137"
if [ "$ms" -ge 1800 ] && [ "$ms" -lt 10000 ]; then ok "and its grace is scaled too (${ms}ms for 0.02s + 0.02s, x 50)"
else bad "the scaled -k fired after ${ms}ms, wanting about 2000"; fi
# KILLED IN THE BACKGROUND, the shape `timeout 120 ./gbasic ... & pid=$!` then
# `kill $pid` has in run_net and others: $! is then a SUBSHELL running this
# function, not `timeout`, and killing it once left the real timeout and its
# child orphaned (run_net left five servers per run on s390x, 2026-11-14).
# EVERY DURATION HERE IS UNIQUE to this run (a tag), because the gate runs
# suites in parallel and another one's `sleep 3000` once read as this one's
# leftover; and a leftover is waited for, up to 20 s, rather than looked for
# once after a fixed pause an emulated CPU may not finish the kill in.
tag=$((4000 + RANDOM % 5000))
export TAG="$tag"
# gone_within PATTERN: "gone" once nothing matches, "left" after 20 s.
gone_within='gone_within() { local i=0; while pgrep -f "$1" >/dev/null; do i=$((i+1)); [ $i -ge 200 ] && { echo left; return; }; sleep 0.1; done; echo gone; }; '
# (Off the capture pipe: an orphan holding it would hang this tier, not fail it.)
got="$(sc 50 "$gone_within"'timeout 60 sleep $TAG.5 >/dev/null 2>&1 & p=$!; sleep 0.5; kill $p; wait $p 2>/dev/null
              gone_within "^sleep $TAG.5$"')"
pkill -f "^sleep $tag.5\$" 2>/dev/null
is "a backgrounded timeout killed by its \$! leaves nothing behind" "$got" "gone"
# AND UNDER THE SHELL FALLBACK, whose watchdog's sleep is one level deeper:
# it once outlived both the command and the kill, holding the caller's pipe.
# The bounds are the tag, so each watchdog sleeps a number no other suite does
# (tag x 50, and tag+1 x 50 for the command that finishes by itself -- in a
# pipeline, the shape that left it: in the main shell it went, 2026-11-15).
got="$(GB_PORTABLE_FORCE=timeout:timeout_shell sc 50 "$gone_within"'timeout $TAG sleep $TAG.5 >/dev/null 2>&1 & p=$!; sleep 0.5
              kill $p; wait $p 2>/dev/null
              gone_within "^sleep ($TAG.5|$((TAG * 50)))$"
              echo x | timeout $((TAG + 1)) cat >/dev/null; gone_within "^sleep $(((TAG + 1) * 50))$"')"
pkill -f "^sleep ($tag.5|$((tag * 50))|$(((tag + 1) * 50)))\$" 2>/dev/null
is "  and under the shell fallback, neither the command nor its watchdog" "$(echo $got)" "gone gone"
is "  and in a subshell, standard input still reaches the command" \
   "$(sc 50 'out=$(echo piped | timeout 5 cat); echo "$out"')" "piped"
is "  an exit status still comes back" "$(sc 50 '(timeout 1 sh -c "exit 7"; echo "status=$?")')" "status=7"
is "  and so does 124 for a hang" "$(sc 50 '(timeout 0.02 sleep 30; echo "status=$?")')" "status=124"
is "  and 137 for one that ignored TERM" \
   "$(sc 50 '(timeout -k 0.02 0.02 sh -c "trap \"\" TERM; exec sleep 30"; echo "status=$?")')" "status=137"
is "children of the suite's shell see it too" "$(sc 50 'bash -c "type -t timeout"')" "function"
# SOURCED TWICE, as run_all.sh and then each suite do: the inherited wrapper must
# not be wrapped again, which recursed for ever. Bounded by the real timeout.
is "sourced again in a child, it wraps once and still works" \
   "$(command timeout 20 env GATE_TIME_SCALE=50 bash -c '. tests/portable.sh; bash -c ". tests/portable.sh; timeout 1 sh -c \"exit 7\"; echo status=\$?"')" "status=7"
is "the shell fallback is scaled as well" \
   "$(set_of "$(GB_PORTABLE_FORCE=timeout:timeout_shell sc 50 'echo "[$GB_PORTABLE_SHIMS]"')")" "$(shims 'timeout=shell timeout*50')"
is "premise_time_claims holds unscaled" "$(bash -c '. tests/premise.sh; premise_time_claims && echo yes || echo no')" "yes"
is "and not at a scale" "$(GATE_TIME_SCALE=50 bash -c '. tests/premise.sh; premise_time_claims && echo yes || echo no')" "no"

echo "TIER stat helpers"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
printf '12345' > "$tmp/f"; chmod 640 "$tmp/f"
eval "$(bash -c '. tests/portable.sh; declare -f gb_stat_size gb_stat_mode gb_stat_inode gb_stat_device')"
is "gb_stat_size"  "$(gb_stat_size "$tmp/f")"  "5"
# 640 is the premise, and chmod does not set it everywhere (under MSYS2 the
# file stays 644). Where it did not take, the helper is held to `stat` itself,
# which is what it wraps -- and the skipped premise is said, not passed.
if [ "$(stat -c '%a' "$tmp/f")" = "640" ]; then
    is "gb_stat_mode"  "$(gb_stat_mode "$tmp/f")"  "640"
else
    printf '  SKIP gb_stat_mode = 640 (chmod is not honoured here)\n'
    is "gb_stat_mode agrees with stat" "$(gb_stat_mode "$tmp/f")" "$(stat -c '%a' "$tmp/f")"
fi
is "gb_stat_inode" "$(gb_stat_inode "$tmp/f")" "$(stat -c '%i' "$tmp/f")"
is "gb_stat_device" "$(gb_stat_device "$tmp/f")" "$(stat -c '%d' "$tmp/f")"

echo "TIER sha256sum fallbacks agree with the real thing"
want="$(sha256sum "$tmp/f" | cut -d' ' -f1)"
for forced in sha256sum; do
    if command -v openssl >/dev/null 2>&1; then
        got="$(GB_PORTABLE_FORCE="$forced" bash -c '. tests/portable.sh
                 command -v shasum >/dev/null 2>&1 || true
                 sha256sum "$1" | cut -d" " -f1' _ "$tmp/f")"
        is "the fallback hash equals sha256sum's" "$got" "$want"
    else
        printf '  SKIP sha256 fallback (no openssl/shasum)\n'
    fi
done

echo "TIER /proc is asked about, never shimmed"
# BOTH FUNCTIONS, because `gb_have_proc` CALLS the other one. Extracted alone
# it printed `_gb_portable_forced: command not found` on every run and then
# answered correctly BY LUCK -- the missing call returns 127, the `&&`
# short-circuits, and the real test below it runs. So the answer was right, the
# noise was real, and `GB_PORTABLE_FORCE=noproc` could not be exercised here at
# all, which is the half this tier would have needed to check the Cygwin branch.
eval "$(bash -c '. tests/portable.sh; declare -f gb_have_proc _gb_portable_forced')"
# A real procfs answers yes; Cygwin's emulation (marked by /proc/self/winpid)
# answers no, because it cannot see a native process (tests/portable.sh).
if [ -e /proc/self/winpid ]; then
    if gb_have_proc; then bad "gb_have_proc is true under Cygwin's /proc"; else ok "gb_have_proc is false under Cygwin's /proc, which cannot see a native process"; fi
elif [ -r /proc/self/status ]; then
    if gb_have_proc; then ok "gb_have_proc is true on this machine"; else bad "gb_have_proc false with a real /proc"; fi
else
    if gb_have_proc; then bad "gb_have_proc is true with no /proc"; else ok "gb_have_proc is false with no /proc"; fi
fi
# AND NOW THE FORCE CAN BE EXERCISED, which is what the missing helper cost:
# the Cygwin branch above only runs on Cygwin, so without this the "answers no"
# half of gb_have_proc is unreachable on every machine in the gate.
if ( GB_PORTABLE_FORCE=noproc; gb_have_proc ); then
    bad "GB_PORTABLE_FORCE=noproc did not make gb_have_proc answer no"
else
    ok "GB_PORTABLE_FORCE=noproc makes it answer no, so the no-/proc branch is reachable here"
fi

# --- tests/premise.sh: the OTHER harness file, and the hazard it adds ----
#
# `portable.sh` supplies a missing TOOL; `premise.sh` answers whether this
# machine can DEMONSTRATE a premise (does `chmod` govern reading, is there a
# `mkfifo`, a peak-RSS meter, a real symlink, a settable stack). It exists
# because six suites failed on Windows for reasons that were facts about the
# harness and not about gBASIC (docs/windows_port_status.md §30), and a suite
# that fails for the wrong reason is one people learn to ignore.
#
# THE HAZARD IS THE REASON THESE CHECKS ARE HERE, and it is a SILENT SHRINK
# rather than a failure: a suite that CALLS a probe without SOURCING the file
# gets 127, which `if ! premise_x` reads as "cannot", so every guarded tier SKIPS
# and the suite stays GREEN while measuring nothing. Demonstrated, not reasoned.
. "$(dirname "$0")/premise.sh"

for p in premise_mode_bits premise_rss_meter premise_fifo premise_real_symlink premise_stack_limit \
         premise_pty premise_statvfs premise_case_sensitive_fs; do
    if ! command -v "$p" >/dev/null 2>&1; then
        bad "$cap is not defined by premise.sh"
    fi
done
ok "premise.sh defines all eight probes"

# EVERY CALLER MUST SOURCE IT. The grep is for a CALL in command position, so a
# mention in a comment does not count.
#
# IT CAUGHT ITS OWN STALE PATTERN WITHIN THE HOUR, which is the best
# endorsement available: the file was renamed from `capabilities.sh` and the
# sweep that renamed every reference could not match THIS line, the filename
# being spelled `premise\.sh` inside a regex. So the one place the rename
# missed was the check, and the check reported it by name.
# A MENTION IS NOT A SOURCE LINE, and that is not a hypothetical: a comment
# added above a guard saying "(premise.sh, measured on the win11 VM)" satisfied
# a `grep -q 'premise\.sh'` while the file sourced nothing, and the guard died
# with "premise_rss_meter: command not found" -- which `if !` reads as "cannot",
# so the tier skipped (2026-12-11, found by this very check being too loose).
# The pattern now wants the `.`/`source` command that actually defines them.
missing=""
for f in tests/run_*.sh; do
    if grep -qE '^[[:space:]]*(if ! |if |elif ! |elif )?premise_[a-z_]+' "$f" \
       && ! grep -qE '^[[:space:]]*(\.|source)[[:space:]].*premise\.sh' "$f"; then
        missing="$missing $f"
    fi
done
if [ -n "$missing" ]; then
    bad "these suites call a probe without sourcing premise.sh:$missing"
else
    ok "every suite that calls a probe sources premise.sh"
fi
# ITS VACUITY CONTROL: a scanner that matched nothing would pass that too.
probe_dir="$(mktemp -d)"
printf 'if ! premise_mode_bits; then
  :
fi
' > "$probe_dir/run_planted.sh"
if grep -qE '^[[:space:]]*(if ! |if |elif ! |elif )?premise_[a-z_]+' "$probe_dir/run_planted.sh"; then
    ok "CONTROL: the scanner really does match a planted call"
else
    bad "the scanner found nothing even in a planted file"
fi
rm -rf "$probe_dir"

# ON A FULL MACHINE EVERY PROBE ANSWERS YES, so nothing here is silently
# skipping. If one of these goes to SKIP on this machine, a suite somewhere has
# quietly stopped measuring something and this is where it shows.
for p in premise_mode_bits premise_rss_meter premise_fifo premise_real_symlink premise_stack_limit \
         premise_pty premise_statvfs premise_case_sensitive_fs; do
    if $p; then ok "$p answers yes here"; else printf '  SKIP %s answers no on this machine -- the tiers resting on it measure NOTHING here\n' "$p"; fi
done

# THE FORCING SEAM, which is how a skip path gets proven at all: on a machine
# where every probe answers yes, every skip is UNREACHABLE and therefore
# untested. Each probe reads its cache from the environment.
if ( _premise_mode_bits=no; premise_mode_bits ); then
    bad "the forcing seam does not work, so no skip path can be proven"
else
    ok "a probe can be forced to no, which is how each skip was checked to say the right thing"
fi

echo "TIER a suite's own messages do not run the shell"
# A BACKTICK INSIDE A DOUBLE-QUOTED STRING IS COMMAND SUBSTITUTION, and this
# tree has produced ELEVEN instances -- a message quoting a name the way this
# project quotes names (`load`, `ui.confirm`, `unreachable`) and the shell
# running it. IT IS INVISIBLE WHERE IT IS WRITTEN: the substitution usually
# fails quietly, so the line prints with the quoted word MISSING and reads as an
# ordinary sentence, and in a `fail` message it only surfaces on the day a tier
# legitimately goes red. FOUR WERE LIVE when this tier was added and none was
# written by the session that found them, which is the argument for a scanner
# over another paragraph -- the release script's own backtick tripwire has
# covered its container string since the third instance and could never see
# these. Sited here because a suite's message is part of the harness.
#
# IT WAS WIDENED AT THE TWELFTH INSTANCE, which is a measured correction to
# itself: a new suite wrote three offenders and the scanner caught the two on
# `pass`/`fail` lines and missed the one on its own `refuse` helper. Nearly
# every suite here has such a helper, and its first argument IS the message --
# so the four names were never the boundary of the class, only the names that
# had been noticed. It reads every function THE FILE DEFINES now, derived
# rather than listed, and the selftest below asserts that half separately.
if python3 tools/scan_shell_backticks.py tests/*.sh tools/*.sh > "$tmp/backticks.txt" 2>&1; then
    ok "no suite or tool message hands a quoted name to the shell"
else
    head -8 "$tmp/backticks.txt"
    bad "a message would run a quoted name as a command"
fi
# ITS OWN VACUITY CONTROL, because "no offenders" is equally satisfied by a
# scanner that reads nothing: the selftest plants one and requires the two safe
# spellings beside it to stay silent.
if python3 tools/scan_shell_backticks.py --selftest >/dev/null 2>&1; then
    ok "CONTROL: and it still flags a planted one while leaving the safe spellings alone"
else
    python3 tools/scan_shell_backticks.py --selftest 2>&1 | head -4
    bad "CONTROL: the scanner's selftest failed, so it is measuring nothing"
fi

# A `set -e` IN A FILE THAT NEVER ASKED FOR ONE. The `set +e` ... `set -e` pair
# is a save/restore only where the header really is `set -euo pipefail`; copied
# into a suite whose header is `set -uo pipefail` it does not restore anything,
# it TURNS THE MODE ON -- and the only thing that then fires is an unguarded
# command that FAILS, which on a red path is a `grep` finding nothing. So the
# cost is paid exactly when a suite is going red: it dies mid-tier with no
# verdict and no FAIL line, which reads as still running.
#
# MEASURED 2026-10-19 on four suites (three written that day), bitten in one of
# them by a line added to IMPROVE a failure report. Sited here for the reason
# the backtick tripwire above gives: how a suite reports is part of the harness.
# THE FLAG WORDS ONLY, NOT THE WHOLE LINE, which the control below caught: a
# header of `set -uo pipefail` CONTAINS the letter `e` -- in "pipefail" -- so a
# `case "$hdr" in *e*)` skipped every file in the tree and the check above it
# passed while reading nothing. Each DASH-PREFIXED word is tested instead.
declares_e() {                  # $1 = the file's `set` line
    local w
    for w in $1; do
        case "$w" in -*e*) return 0;; esac
    done
    return 1
}
nmode=0
for f in tests/run_*.sh tests/lsp/run_*.sh; do
    [ -f "$f" ] || continue
    hdr=$(grep -m1 '^set -' "$f" 2>/dev/null || true)
    declares_e "$hdr" && continue
    if grep -qE '^[[:space:]]*set -e[[:space:]]*$' "$f"; then
        printf '    %s declares %s and then turns -e on\n' "$f" "${hdr:-<no set line>}"
        nmode=$((nmode + 1))
    fi
done
if [ "$nmode" = "0" ]; then
    ok "no suite turns -e on in a file whose header left it off"
else
    bad "$nmode suite(s) arm -e by accident, so a red path can die with no verdict"
fi
# ITS VACUITY CONTROL, because "none found" is equally satisfied by a scan that
# reads nothing: a planted copy must be flagged.
mkdir -p "$tmp/modescan"
printf '#!/usr/bin/env bash\nset -uo pipefail\nset +e\nfoo\nset -e\n' \
    > "$tmp/modescan/run_planted.sh"
planted=0
hdr=$(grep -m1 '^set -' "$tmp/modescan/run_planted.sh")
if ! declares_e "$hdr"; then
    grep -qE '^[[:space:]]*set -e[[:space:]]*$' \
        "$tmp/modescan/run_planted.sh" && planted=1
fi
# AND THE OTHER HALF OF THE CONTROL: a file that really does declare `-e` must
# be SKIPPED, or the scan would report every suite using the idiom correctly.
printf '#!/usr/bin/env bash\nset -euo pipefail\nset +e\nfoo\nset -e\n' \
    > "$tmp/modescan/run_legit.sh"
legit=1
hdr2=$(grep -m1 '^set -' "$tmp/modescan/run_legit.sh")
declares_e "$hdr2" && legit=0
if [ "$legit" = "0" ]; then
    ok "CONTROL: a suite that really declares -e is left alone"
else
    bad "CONTROL: the scan would flag a suite using the save/restore correctly"
fi
if [ "$planted" = "1" ]; then
    ok "CONTROL: and a planted one is flagged"
else
    bad "CONTROL: the scan missed a planted mode change, so it is measuring nothing"
fi

echo "TIER no printf piped into grep -q"
# Under `set -o pipefail`, `grep -q` leaves at its first match, and a printf
# still writing then dies of SIGPIPE: the pipeline fails though the text
# matched, once the text is past a pipe's buffer. Every such check was
# rewritten as `grep -q ... <<<"$x"` (Matthew, 2026-12-01; 241 sites), and
# this keeps it so. A comment is not code, and this file holds the planted
# example, so it is left out of the scan.
pipe_scan() {   # pipe_scan DIR... -> offending lines
    # `command grep -q` IS THE SAME HAZARD AND WAS INVISIBLE HERE until
    # 2027-01-01: `command` sat between the pipe and `grep`, so the pattern
    # below never matched it. Eleven sites existed, six of them in a suite
    # written that day whose author had just read this rule and still wrote
    # it -- and one in tests/run_all.sh's new narrow-gate stamp, where the
    # pipeline failing would have read as "the mandatory suite did NOT skip"
    # and written a stamp that authorizes a push. The optional group is the
    # whole fix; the planted control below carries one of each spelling.
    grep -rnE "(^|[[:space:];&|(!])printf[[:space:]][^|#]*\|[[:space:]]*(command[[:space:]]+)?grep[[:space:]]+-[A-Za-z]*q" "$@" --include='*.sh' \
        --exclude=run_portable.sh 2>/dev/null \
        | grep -vE ':[0-9]+:[^#]*#.*printf' || true
    # NOT `^[^:]+:[0-9]+:`, WHICH SAYS "A FILENAME HAS NO COLON IN IT". On
    # Windows grep -rn prints `C:/msys64/tmp/.../run_planted.sh:1:...`, so
    # `[^:]+` matched just `C`, the `[0-9]+` after it met `/msys64` and the
    # exclusion never fired -- the planted COMMENT was flagged along with the
    # planted code and this suite's own control failed (win11 sweep,
    # 2026-12-16). Anchoring on `:LINE:` alone needs no filename at all.
    #
    # THE FIFTH TIME THIS EXACT FACT BIT in one day: `000*.patch` took 9 of 11
    # commits, `${pair##*:}` ate a drive letter in run_ldap, curl's `--cert`
    # read `C` as the certificate, a regex without digits hid
    # ldap_err2string -- and now this, in the suite whose whole job is making
    # the harness portable. The question worth asking of any pattern here:
    # does it split on a character a Windows path contains?
}
found=$(pipe_scan tests tools)
if [ -z "$found" ]; then
    ok "no printf | grep -q in tests/ or tools/"
else
    bad "printf | grep -q is back (write grep -q PATTERN <<<\"\$x\"):
$found"
fi
mkdir -p "$tmp/pipescan"
printf '%s\n' "if printf '%s' \"\$out\" | grep -qx ok; then :; fi" \
    "if printf '%s' \"\$out\" | command grep -qx ok; then :; fi" \
    "x=1   # printf '%s' \"\$a\" | grep -q b, in a comment" >"$tmp/pipescan/run_planted.sh"
planted=$(pipe_scan "$tmp/pipescan")
# TWO planted code lines since 2027-01-01, one per spelling, and still the one
# planted COMMENT that must not be flagged -- so the count is the assertion as
# much as the match is: widening the pattern to catch `command grep -q` could
# have caught the comment too.
n_planted="$(grep -c . <<<"$planted")"
if [ "$n_planted" = 2 ] &&
   grep -q '| grep -qx ok' <<<"$planted" &&
   grep -q '| command grep -qx ok' <<<"$planted"; then
    ok "CONTROL: both planted spellings are flagged, and only the code lines"
else
    bad "CONTROL: the scan found $n_planted of the two planted lines: $planted"
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" = "0" ]
