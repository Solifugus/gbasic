#!/usr/bin/env bash
# GATE-LANE: exclusive -- runs packaging/build-deb.sh, which does `make clean` and a LEAN rebuild IN THIS TREE, so every other suite's plain `make` then relinks the binary back under it
# GATE-ROUTINE: when ^packaging/ ^Makefile$ ^install\.sh$ ^tools/build- ^tools/msix-version\.sh$ ^tests/run_packaging\.sh$ -- builds a package with a lean rebuild; a routine gate runs it when packaging or the build moved
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -uo pipefail

# The shipping path: source -> lean interpreter -> .deb -> a running service.
#
# This exists because the packaging work was verified BY HAND and nothing
# re-ran it. A build script that has produced a working service exactly once,
# on the machine where it was written, is a hypothesis -- and packaging rots
# silently, because nobody rebuilds a .deb until the day they need to ship.
#
# The suite never needs root. `build-deb.sh` takes a RUNTIME override, which
# exists precisely so the whole path can be exercised somewhere writable: the
# package is built rooted in a temp directory, extracted, and RUN. That is the
# same code path a real package takes, with one variable different.
#
# Tiers:
#   BUILD      the package is produced, and its lean build really is lean
#   STRUCTURE  control metadata, conffiles, maintainer scripts, permissions
#   SUBSTITUTE no @RUNTIME@ token survives into the shipped sources
#   RUN        the extracted service starts, answers /health, stores and
#              returns data -- the only tier that proves the package works
#   QUIET      startup writes no warning; unused-result on `serve` would land
#              in an operator's journal on every start
#   SHADOW     the library-search hazard: a stray NAME.bas beneath an app
#              REPLACES the shipped library, and loading by absolute path is
#              what stops it. Both halves asserted, because a defence nobody
#              proves is a comment.
#
# Skips cleanly without dpkg-deb or curl.

cd "$(dirname "$0")/.."
root="$(pwd)"

if ! command -v dpkg-deb >/dev/null 2>&1; then
    printf 'SKIP run_packaging (dpkg-deb not installed)\n'
    exit 0
fi
if ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP run_packaging (curl not installed)\n'
    exit 0
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"; [ -n "${svc_pid:-}" ] && kill "$svc_pid" 2>/dev/null' EXIT
svc_pid=""

failures=0
checks=0
pass() { checks=$((checks + 1)); printf '  ok   %s\n' "$1"; }
fail() { checks=$((checks + 1)); failures=$((failures + 1)); printf '  FAIL %s\n' "$1"; }

RT="$work/rt"
DEB="$root/packaging/notesd_0.1.0_$(dpkg --print-architecture).deb"

printf 'TIER build\n'
if RUNTIME="$RT" ./packaging/build-deb.sh packaging/example-app >"$work/build.log" 2>&1; then
    pass 'build-deb.sh produced a package'
else
    fail 'build-deb.sh produced a package'
    tail -20 "$work/build.log"
    printf 'FAIL tests/run_packaging.sh (%d of %d)\n' "$failures" "$checks"
    exit 1
fi

# The lean build is the reason a shipped app does not drag a desktop toolkit
# onto a server. Asserted as a CEILING, not an exact count: the number moves
# with the distribution's own transitive deps, but "fewer than twenty" is the
# claim, and the full build is ~48.
libs=$(command grep -oE 'links [0-9]+ shared' "$work/build.log" | command grep -oE '[0-9]+' || echo 999)
if [ "$libs" -lt 20 ]; then
    pass "the lean interpreter links $libs shared libraries (full build is ~48)"
else
    fail "the lean interpreter links $libs shared libraries, expected under 20"
fi

# EVERY OPTIONAL SWITCH MUST BE DECIDED, NOT DEFAULTED. `BUILD_FLAGS` in
# package.conf is an ENUMERATION of what to compile out, so an optional
# dependency the Makefile gains later is ON by default in a build called lean --
# and whether it links at all then depends on what the build machine happens to
# have installed, which is not a property anybody declared.
#
# THAT IS NOT HYPOTHETICAL, it is what this check was written for. The list
# named six switches of thirteen, and the other five were off only because CI
# had no unixODBC or libldap. The day CI installed them the ceiling above went
# 15 -> 23 -- but the ceiling was only catching it INCIDENTALLY, and what it was
# incidentally catching was worse than a count: the package declared `libc6,
# libsqlite3-0, zlib1g` while its binary linked eleven libraries, so installing
# it on a machine without libldap, libodbc, libsasl2, libltdl, libcrypto,
# libssl or libcrypt would have produced a service that did not start.
#
# So the LIST is asserted rather than its consequence: every `*_AVAILABLE` the
# Makefile knows about must be named in BUILD_FLAGS, unless the package declares
# it in DEPENDS. A new optional dependency then fails HERE, naming itself, until
# somebody decides which it is -- which is the whole difference between a
# decision and a default.
conf="$root/packaging/example-app/package.conf"
# shellcheck source=/dev/null
flags="$(. "$conf" >/dev/null 2>&1; printf '%s' "$BUILD_FLAGS")"
deps="$(. "$conf" >/dev/null 2>&1; printf '%s' "$DEPENDS")"
undecided=""
for sw in $(command grep -oE '^[A-Z0-9_]+_AVAILABLE' "$root/Makefile" | sort -u); do
    case " $flags " in *" $sw=0 "*) continue ;; esac
    # Kept on purpose: the switch's library must be one DEPENDS names. The map is
    # short and explicit, because "SQLITE3" and "libsqlite3-0" are not the same
    # string and guessing between them is how a check like this goes quietly
    # wrong in the permissive direction.
    keep=0
    case "$sw" in
        SQLITE3_AVAILABLE) printf '%s' "$deps" | command grep -q 'libsqlite3' && keep=1 ;;
        ZLIB_AVAILABLE)    printf '%s' "$deps" | command grep -q 'zlib1g'     && keep=1 ;;
    esac
    [ "$keep" = "1" ] && continue
    undecided="$undecided $sw"
done
if [ -z "$undecided" ]; then
    pass "every optional switch is either compiled out or declared in DEPENDS"
else
    fail "BUILD_FLAGS decides neither way about:$undecided -- a lean build must not inherit a dependency from the build machine"
fi

printf 'TIER structure\n'
ctl="$(dpkg-deb -I "$DEB" 2>/dev/null)"
for field in "Package: notesd" "Architecture:" "Depends:" "Maintainer:"; do
    if printf '%s' "$ctl" | command grep -q "$field"; then
        pass "control has $field"
    else
        fail "control has $field"
    fi
done
if dpkg-deb -I "$DEB" conffiles 2>/dev/null | command grep -q '/etc/notesd/notesd.conf'; then
    pass 'the config file is a conffile (dpkg will not clobber operator edits)'
else
    fail 'the config file is a conffile'
fi
contents="$(dpkg-deb -c "$DEB")"
# The package root must be traversable. mktemp -d gives 0700, and a package
# built from it installs a directory nobody but root can enter.
if printf '%s' "$contents" | command grep -qE '^drwxr-xr-x .* \./$'; then
    pass 'the package root is world-traversable'
else
    fail 'the package root is world-traversable'
    printf '%s\n' "$contents" | head -2
fi
for want in "/lib/systemd/system/notesd.service" "/app/notesd.bas" "/stdlib/stats.bas"; do
    # A here-string, not `printf | grep -q`: under pipefail, grep -q leaving at
    # its first match kills printf with SIGPIPE when the listing is past a
    # pipe's buffer, and a FOUND entry fails -- the earliest one, now and then
    # (a routine gate, 2026-11-30).
    if command grep -q -- "$want" <<<"$contents"; then
        pass "package contains $want"
    else
        fail "package contains $want"
    fi
done

printf 'TIER substitution\n'
dpkg-deb -x "$DEB" "$work/x"
appsrc="$work/x$RT/app/notesd.bas"
if [ -f "$appsrc" ]; then
    if command grep -q '@RUNTIME@' "$appsrc"; then
        fail 'no @RUNTIME@ token survives into the shipped sources'
    else
        pass 'no @RUNTIME@ token survives into the shipped sources'
    fi
else
    fail "the application source is at the expected path ($appsrc)"
fi

printf 'TIER modules: the lean binary says which modules it left out, truthfully\n'
mkdir -p "$RT" "$work/state"
cp -r "$work/x$RT/." "$RT/" 2>/dev/null
# THE LEFT-OUT DIRECTION, which only a lean build can show: --modules is what
# install.sh reports, and every row must be what a probe finds the binary
# doing (tests/modules_check.sh). run_capabilities.sh holds the built rows.
left=$("$RT/gbasic" --modules 2>/dev/null | awk -F'\t' '$2 == "left out"' | wc -l)
if mc=$(bash tests/modules_check.sh "$RT/gbasic" 2>&1) && [ "$left" -ge 8 ]; then
    pass "--modules agrees with the lean binary, $left rows left out: $(printf '%s' "$mc" | tail -1)"
else
    printf '%s\n' "$mc" | sed 's/^/     /'
    fail "--modules and the lean binary disagree ($left rows left out, wanted at least 8)"
fi

# A BINARY WITHOUT LLVM (this one: LLVM_AVAILABLE=0, as a prebuilt download
# is) refuses --build saying how to get a gbasic that can (Matthew, 2026-12-06),
# before it reads the program, and writes nothing
printf 'program main(args)\n    print 1\nend program\n' >"$work/one.bas"
"$RT/gbasic" --build "$work/one.bas" -o "$work/one" >/dev/null 2>"$work/build.err"; brc=$?
if [ "$brc" = 1 ] && [ ! -e "$work/one" ] &&
   command grep -q 'not built: --build needs LLVM 18 or later, and this gbasic was built without it (a prebuilt download is)' "$work/build.err" &&
   command grep -q 'install.sh' "$work/build.err" && command grep -q 'apt.llvm.org' "$work/build.err"; then
    pass "a gbasic without LLVM refuses --build, saying how to get one that can"
else
    fail "a gbasic without LLVM and --build: status $brc, $(head -2 "$work/build.err")"
fi

printf 'TIER run\n'

# PORT 0: the kernel assigns. A fixed port made this suite unrepeatable and,
# worse, made it talk to a STRANGER -- a previous run's process still holding
# the port answered /health while its database had already been deleted, so the
# POST failed with a 500 that had nothing to do with the package. The port is
# read back from the service's own startup line, which also exercises the
# `port: 0` path an operator uses behind a reverse proxy.
printf 'port = 0\ndatabase = %s/state/notes.db\n' "$work" > "$work/notesd.conf"
# `exec`, and the `&` on the SUBSHELL rather than inside it. Without both, `$!`
# is the PID of the wrapper subshell and not of gbasic, so the teardown below
# kills the wrapper and leaves the server running with its parent gone. That is
# not hypothetical: it leaked one orphan PER RUN, and 64 were found alive on
# this machine, the oldest after two days (2026-08-30). `exec` makes the
# subshell BECOME gbasic, so the recorded pid is the one that must die.
( cd / && export NOTESD_CONF="$work/notesd.conf" \
  && exec "$RT/gbasic" --line-buffered "$RT/app/notesd.bas" ) \
    >"$work/svc.log" 2>&1 &
svc_pid=$!
sleep 1

port=""
for _ in 1 2 3 4 5 6 7 8 9 10; do
    port="$(command grep -oE 'listening on 127\.0\.0\.1:[0-9]+' "$work/svc.log" 2>/dev/null \
            | command grep -oE '[0-9]+$' | head -1)"
    [ -n "$port" ] && break
    sleep 0.5
done
if [ -z "$port" ]; then
    fail 'the packaged service reports the port it bound'
    cat "$work/svc.log"
    printf 'FAIL tests/run_packaging.sh (%d of %d checks failed)\n' "$failures" "$checks"
    exit 1
fi
pass "the service reports its OS-assigned port ($port)"

ready=0
for _ in 1 2 3 4 5 6 7 8 9 10; do
    if [ "$(curl -s --max-time 2 "http://127.0.0.1:$port/health" 2>/dev/null)" = "ok" ]; then
        ready=1
        break
    fi
    sleep 0.5
done
if [ "$ready" = "1" ]; then
    pass 'the packaged service starts and answers /health'
else
    fail 'the packaged service starts and answers /health'
    cat "$work/svc.log"
fi

code="$(curl -s -o /dev/null -w '%{http_code}' --max-time 3 \
        -d 'body=packaged+and+running' "http://127.0.0.1:$port/notes" 2>/dev/null)"
if [ "$code" = "303" ]; then
    pass 'a POST is accepted and redirects'
else
    fail "a POST is accepted and redirects (got HTTP $code)"
    # A handler failure is reported on the service's own stderr; a test that
    # says only "500" makes the reader reproduce it by hand.
    printf '    --- service log ---\n'; sed 's/^/    /' "$work/svc.log"
fi
if curl -s --max-time 3 "http://127.0.0.1:$port/" 2>/dev/null | command grep -q 'packaged and running'; then
    pass 'the stored value comes back -- sqlite works from the packaged runtime'
else
    fail 'the stored value comes back'
fi

printf 'TIER quiet startup\n'
# Two informational lines on stderr and nothing else. A warning here would
# reach an operator's journal on every single service start.
if command grep -qE 'warning:' "$work/svc.log"; then
    fail 'startup emits no warning'
    command grep -E 'warning:' "$work/svc.log" | head -3
else
    pass 'startup emits no warning'
fi

# Wait for it to actually go. `kill` returns immediately, and a lingering
# process is what created the stranger problem above.
kill "$svc_pid" 2>/dev/null
for _ in 1 2 3 4 5 6 7 8 9 10; do
    kill -0 "$svc_pid" 2>/dev/null || break
    sleep 0.2
done
svc_pid=""

printf 'TIER library-shadowing defence\n'
# THE HAZARD IS NARROWER THAN IT WAS, and this tier is where that was recorded.
# It used to assert that a stray `stats.bas` ANYWHERE under the app's tree won
# over the shipped one, because a bare `load` searched the loading file's
# directory RECURSIVELY and first. gdash reported the consequence -- for them
# the exposed names include `crypto` and `web` -- and the recursive half was
# removed on 2026-09-14: a library BESIDE the loading file may still override,
# one BELOW it may not, and the demoted file is named rather than dropped in
# silence.
#
# So this tier now asserts BOTH halves, because either alone is misleading: the
# hazard that remains is real and worth packaging against, and the one that is
# gone must not go on being advertised.
mkdir -p "$work/shadow/app/vendor/deep"
cat > "$work/shadow/app/vendor/deep/stats.bas" <<'EOF'
library stats
    function sharpe_ratio(r, rf, periods)
        return 999
    end function
end library
EOF
cat > "$work/shadow/app/bare.bas" <<'EOF'
load stats
print string(stats.sharpe_ratio([0.01, 0.02, -0.01], 0, 252))
EOF
cat > "$work/shadow/app/pinned.bas" <<EOF
load stats from "$RT/stdlib/stats.bas"
print string(stats.sharpe_ratio([0.01, 0.02, -0.01], 0, 252))
EOF
deep_out="$(cd / && "$RT/gbasic" "$work/shadow/app/bare.bas" 2>"$work/shadow/deep.err")"
if [ "$deep_out" != "999" ] && [ -n "$deep_out" ]; then
    pass "a stray in a SUBDIRECTORY no longer wins (got $deep_out, not the stray's 999)"
else
    fail "a stray in a subdirectory still won (got '$deep_out')"
fi
# And it is NAMED rather than dropped quietly, so an app that relied on it is
# told rather than served a different library.
if grep -q 'below the file that loaded it' "$work/shadow/deep.err"; then
    pass 'and the demoted file is named, with the remedy'
else
    cat "$work/shadow/deep.err"
    fail 'the demoted file was dropped without a word'
fi
# THE HAZARD THAT REMAINS: beside the loading file, a stray still wins. This is
# the half packaging must still defend against, so it is asserted rather than
# assumed gone.
cp "$work/shadow/app/vendor/deep/stats.bas" "$work/shadow/app/stats.bas"
beside="$(cd / && "$RT/gbasic" "$work/shadow/app/bare.bas" 2>/dev/null)"
if [ "$beside" = "999" ]; then
    pass 'the hazard is real: a stray stats.bas BESIDE the program wins over the shipped one'
else
    fail "the hazard is real (bare load returned '$beside', expected the stray's 999)"
fi
pinned="$(cd / && "$RT/gbasic" "$work/shadow/app/pinned.bas" 2>/dev/null)"
if [ "$pinned" != "999" ] && [ -n "$pinned" ]; then
    pass "loading by absolute path is immune (got $pinned, not the stray's 999)"
else
    fail "loading by absolute path is immune (got '$pinned')"
fi

# --- MSIXVER: the four numbers a Windows package is identified by ---------------
# tools/build-msix.sh needs an MSYS2 CLANG64 shell, a Windows SDK, a rebuild and
# a tag before it reaches its version mapping, so for the six days the mapping
# existed NOTHING could exercise it -- and it shipped with a `case` glob of
# `[0-9]*`, which is "a digit followed by ANYTHING": `1.0.0-rc3a` passed the
# guard written to refuse it and produced the version `1.0.0.3a`, and `rc0`
# produced `.0`, the number the first candidates were already published under.
# The rule now lives in tools/msix-version.sh, which runs anywhere, and this is
# what runs it.
printf -- '-- MSIXVER (the mapping from a reported version to four numbers)\n'
msixver() { # reported want   ('REFUSE' to require a refusal)
    local reported=$1 want=$2 got rc
    got="$(tools/msix-version.sh "$reported" 2>&1)"; rc=$?
    if [ "$want" = REFUSE ]; then
        if [ "$rc" != 0 ]; then
            pass "$reported is refused"
        else
            fail "$reported mapped to $got, and must be refused"
        fi
    elif [ "$rc" = 0 ] && [ "$got" = "$want" ]; then
        pass "$reported -> $want"
    else
        fail "$reported -> '$got' (exit $rc), want $want"
    fi
}

# A CANDIDATE SORTS BELOW ITS RELEASE, which is the whole point of the mapping.
msixver 1.0.0-rc1       1.0.0.1
msixver 1.0.0-rc3       1.0.0.3
msixver 1.0.0-rc98      1.0.0.98
msixver 1.0.0           1.0.0.99
# A snapshot's +revision is cut; the candidate still decides the number.
msixver 1.0.0+3cf9f424  1.0.0.99
msixver 1.0.0-rc3+abc   1.0.0.3
# Each refusal is a number that would SORT WRONG if it were guessed at, which is
# why none of these may map to anything.
msixver 1.0.0-rc3a      REFUSE      # the glob that matched more than it meant
msixver 1.0.0-rc0       REFUSE      # .0, which rc1 and rc2 already published as
msixver 1.0.0-rc99      REFUSE      # collides with the release's own .99
msixver 1.0.0-beta      REFUSE      # a suffix with no place in the convention
msixver 1.0.0-rcx       REFUSE
msixver 1.0.0.0         REFUSE      # four parts in, four parts guessed out
msixver 1.0             REFUSE
msixver 1.0.0abc        REFUSE
# AND THE ORDER IS ASSERTED, not just the numbers: sort -V over the mapped
# versions must put every candidate below the release, or the convention is
# satisfied in words and broken in fact.
mapped=""
for v in 1.0.0-rc1 1.0.0-rc2 1.0.0-rc3 1.0.0-rc98 1.0.0; do
    mapped="$mapped$(tools/msix-version.sh "$v")
"
done
if [ "$(printf '%s' "$mapped" | sort -V | tail -1)" = "1.0.0.99" ] &&
   [ "$(printf '%s' "$mapped" | sort -V | head -1)" = "1.0.0.1" ]; then
    pass "every candidate sorts below the release"
else
    fail "the mapped versions do not sort candidates below the release: $(printf '%s' "$mapped" | sort -V | tr '\n' ' ')"
fi

# --- MSIXDRY: the packaging script's own naming, run ----------------------------
# MSIXVER above tests tools/msix-version.sh, which is a SCRIPT because
# build-msix.sh could not be run here. That left the rest of build-msix.sh
# exercised by nothing -- and it broke in exactly that region, twice in one day:
# first a `case` glob that matched more than it meant (RC3 finding 19), then the
# fix for it deleted the line defining `pre` while `${pre}` still named the
# portable zip 90 lines below. Under `set -u` that is fatal, so 1.0.0-rc4 could
# not build a Windows artifact AT ALL, and nothing knew until someone tried.
#
# `MSIX_DRY_RUN=1` resolves the names from `MSIX_DRY_REPORTED` and stops before
# the first Windows-only step, so THE REAL SCRIPT runs here. What it covers is
# the naming; the packaging below the stop is still only exercised by a real
# build on Windows, and stubbing six Windows tools to pretend otherwise would be
# fiction that drifts.
printf -- '-- MSIXDRY (build-msix.sh resolves its own names)\n'
dry() { # reported  -> prints "pre|version|msix_version|zip_name", or the error
    MSIX_DRY_RUN=1 MSIX_DRY_REPORTED="$1" bash tools/build-msix.sh 2>&1
}
dry_field() { printf '%s\n' "$1" | sed -n "s/^$2=//p"; }

for spec in "1.0.0-rc4|1.0.0-rc4|1.0.0|1.0.0.4" \
            "1.0.0-rc5|1.0.0-rc5|1.0.0|1.0.0.5" \
            "1.0.0|1.0.0|1.0.0|1.0.0.99" \
            "1.0.0-rc4+65cb64ba|1.0.0-rc4|1.0.0|1.0.0.4"; do
    IFS='|' read -r rep want_pre want_ver want_msix <<EOF
$spec
EOF
    out="$(dry "$rep")"
    got_pre="$(dry_field "$out" pre)"
    got_ver="$(dry_field "$out" version)"
    got_msix="$(dry_field "$out" msix_version)"
    got_zip="$(dry_field "$out" zip_name)"
    if [ "$got_pre" = "$want_pre" ] && [ "$got_ver" = "$want_ver" ] \
       && [ "$got_msix" = "$want_msix" ] && [ "$got_zip" = "gbasic-$want_pre-windows-x64" ]; then
        pass "$rep -> zip $got_zip, msix $got_msix"
    else
        fail "$rep -> pre '$got_pre' version '$got_ver' msix '$got_msix' zip '$got_zip' (want $want_pre / $want_ver / $want_msix); script said: $(printf '%s' "$out" | head -2 | tr '\n' ' ')"
    fi
done

# EVERY NAME THE SCRIPT USES IS ONE IT DEFINES. The guard above sees a variable
# that is empty; this sees one that is not defined at all, anywhere in the file,
# which is what `pre` became -- and `set -u` turns that into an abort at the use
# site, a hundred lines from the deletion that caused it.
# The files it SOURCES define names too, so they are harvested as well.
sourced="$(sed -n 's/^[ \t]*\(\.\|source\) \+\([^ ;&|]*\).*/\2/p' tools/build-msix.sh | sort -u)"
undef="$(awk -v extra="$sourced" '
    function note_assign(v) { sub(/=.*/, "", v); if (v != "") have[v] = 1 }
    {
        # A COMMENT IS NOT AN EXPANSION. Without this, a comment explaining
        # `${pre}` is itself reported as a use of it -- which happened, naming
        # the right variable at a line that only talks about it.
        if ($0 ~ /^[ \t]*#/) { line[NR] = ""; next }
        line[NR] = $0
        # an assignment anywhere a word can start: line start, after ;, &, |,
        # ( or a case arm like `main) stage=...`
        s2 = $0
        while (match(s2, /(^|[;&|()\t ])[A-Za-z_][A-Za-z0-9_]*=/)) {
            v = substr(s2, RSTART, RLENGTH); sub(/^[^A-Za-z_]*/, "", v); note_assign(v)
            s2 = substr(s2, RSTART + RLENGTH)
        }
        if ($1 == "for" && $3 == "in") have[$2] = 1
        if ($1 == "local" || $1 == "read" || $1 == "export") for (i = 2; i <= NF; i++) note_assign($i)
    }
    END {
        # names the sourced files define
        n = split(extra, files, "\n")
        for (f = 1; f <= n; f++) {
            if (files[f] == "") continue
            while ((getline l < files[f]) > 0) {
                if (match(l, /^[ \t]*[A-Za-z_][A-Za-z0-9_]*=/)) {
                    v = substr(l, RSTART, RLENGTH); sub(/^[ \t]*/, "", v); note_assign(v)
                }
            }
            close(files[f])
        }
        for (m = 1; m <= NR; m++) {
            t = line[m]
            while (match(t, /\$\{?[A-Za-z_][A-Za-z0-9_]*/)) {
                v = substr(t, RSTART, RLENGTH); sub(/^\$\{?/, "", v)
                rest = substr(t, RSTART + RLENGTH, 2)
                if (rest !~ /^(:-|:\?|:=|\?})/ && !(v in have) && !(v in seen)) {
                    seen[v] = 1; printf "%s (line %d)\n", v, m
                }
                t = substr(t, RSTART + RLENGTH)
            }
        }
    }' tools/build-msix.sh |
    # awk built-ins inside this script\'s own embedded awk programs are not shell
    # expansions; the shell never sees them. The limit is stated rather than
    # parsed around: this is a lint for the unbound-variable CLASS, not a shell.
    grep -vwE 'PWD|HOME|PATH|IFS|RANDOM|OLDPWD|MSYSTEM|MINGW_PREFIX|LINENO|BASH_SOURCE|FUNCNAME|NF|NR|RSTART|RLENGTH|FS|OFS|FILENAME' || true)"
if [ -z "$undef" ]; then
    pass "every variable build-msix.sh reads is one it defines (or supplies a default for)"
else
    printf '     %s\n' "$undef"
    fail "build-msix.sh reads a variable nothing defines -- set -u aborts at the use site"
fi

rm -f "$DEB"

if [ "$failures" -gt 0 ]; then
    printf 'FAIL tests/run_packaging.sh (%d of %d checks failed)\n' "$failures" "$checks"
    exit 1
fi
printf 'PASS tests/run_packaging.sh (%d checks)\n' "$checks"
