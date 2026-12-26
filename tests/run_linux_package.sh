#!/usr/bin/env bash
# gBASIC AS A DISTRIBUTION'S PACKAGE (Matthew, 2026-12-08: in 1.0 beside the
# tarball and the MSIX). tools/build-linux-package.sh builds a .deb or an .rpm
# of gbasic itself in a fresh container of one release, then installs it into a
# SECOND fresh container of that release and runs programs with it. Until
# 2026-12-19 that script was called by nothing, so nothing here noticed when it
# stopped working or when a target was added without a decision.
#
#   targets  [no download] every target the script accepts answers --show with
#            an image, a format and a decision about the highlighter, and an
#            unknown target is refused BY NAME. This is where a target added
#            without a KSYNTAX decision fails -- the one that, unmade, made the
#            AlmaLinux package uninstallable.
#   version  [no download] the version the script reads from src/main.c is the
#            version THIS binary reports (a fifth version site would part them),
#            and a pre-release takes a TILDE, not a hyphen, for the reason it
#            takes one: dpkg sorts `1.0.0~rc1` BELOW `1.0.0` and `1.0.0-rc1`
#            ABOVE it, so the hyphen form is the control and must sort the wrong
#            way, here, on this machine's own dpkg.
#   packages [LINUX_PACKAGE_TEST=1, downloads images and packages] each target
#            built and tried for real: the script's own install-and-try
#            container must reach TRIED OK. LINUX_PACKAGE_TARGETS names which
#            (default: all four); about 10 minutes each.
#
# WHAT THE STATIC TIERS CANNOT TELL YOU: whether the dependencies the package
# declares are complete. They are read from the binary by dpkg-shlibdeps and
# rpm, so only an install into a machine holding none of them answers, which is
# the opt-in tier, and is what found AlmaLinux.
#
# GATE-LANE: exclusive -- CONSERVATIVELY, AND THE REASON IS WORTH READING: this
# suite executes tools/build-linux-package.sh, whose `make clean` and rebuilding
# `make` run INSIDE A CONTAINER, on a tarball of the source, and cannot touch this
# tree -- the script writes only dist/ and mounts the source read only. The lane
# scan in run_all.sh reads the tool TEXT and has no way to tell that, so it would
# demand this lane anyway; declaring it is honest and costs almost nothing (the
# default run is the two static tiers, about a second), where invoking the tool
# through a variable would have hidden it from the scan instead, which is the one
# blind spot that scan writes down about itself. With LINUX_PACKAGE_TEST=1 the
# container builds use most of the machine anyway, so alone is right.
# GATE-ROUTINE: when ^tools/build-linux-package\.sh$ ^install\.sh$ ^tools/deps ^Makefile$ ^src/main\.c$ ^tests/run_linux_package\.sh$ -- the script, what it installs, what it builds and where the version is read
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD
set -u
cd "$(dirname "$0")/.." || exit 1
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
skip() { printf '  skip %s\n' "$1"; }

script=tools/build-linux-package.sh
[ -x "$script" ] || { echo "FAIL $script is not executable"; exit 1; }

# --- TIER targets -------------------------------------------------------------
echo "--- TIER targets ---"
# the targets are the case in the script, read from the script
targets=$(sed -n 's/^    \([a-z0-9.-]*\)) *IMAGE=.*/\1/p' "$script")
[ -n "$targets" ] || fail "no target read from $script"
for t in $targets; do
    line=$(TARGET="$t" tools/build-linux-package.sh --show 2>&1) || { fail "$t: --show failed: $line"; continue; }
    img=$(printf '%s' "$line" | sed -n 's/.*image=\([^ ]*\).*/\1/p')
    fmt=$(printf '%s' "$line" | sed -n 's/.*format=\([^ ]*\).*/\1/p')
    ks=$(printf '%s' "$line" | sed -n 's/.*ksyntax=\([^ ]*\).*/\1/p')
    case "$img" in
        *:*) ;;
        *) fail "$t: image is [$img], not a NAME:TAG"; continue ;;
    esac
    case "$fmt" in
        deb|rpm) ;;
        *) fail "$t: format is [$fmt], not deb or rpm"; continue ;;
    esac
    case "$ks" in
        0|1) ;;
        *) fail "$t: no decision about KSyntaxHighlighting (ksyntax=[$ks]); every target must make one"; continue ;;
    esac
    pass "$t: $img, $fmt, $([ "$ks" = 1 ] && echo "with" || echo "WITHOUT") the Qt highlighter"
done
# AND REFUSED BY NAME: a misspelled target must not quietly build another one's
unknown=$(TARGET=ubuntu-24.05 tools/build-linux-package.sh --show 2>&1); rc=$?
if [ "$rc" = 0 ]; then
    fail "an unknown target was accepted: $unknown"
elif ! grep -q "ubuntu-24.05" <<<"$unknown"; then
    fail "an unknown target was refused without naming it: $unknown"
else
    missing=""
    for t in $targets; do grep -q -- "$t" <<<"$unknown" || missing="$missing $t"; done
    if [ -n "$missing" ]; then
        fail "the refusal does not list every target it accepts (missing:$missing)"
    else
        pass "an unknown target is refused by name, and the refusal lists all $(printf '%s\n' $targets | wc -l | tr -d ' ')"
    fi
fi

# --- TIER version ---------------------------------------------------------------
echo "--- TIER version ---"
line=$(TARGET=ubuntu-24.04 tools/build-linux-package.sh --show 2>&1)
sv=$(printf '%s' "$line" | sed -n 's/.*[^g]version=\([^ ]*\).*/\1/p')
pv=$(printf '%s' "$line" | sed -n 's/.*pkgversion=\([^ ]*\).*/\1/p')
# `+<commit>` is semver build metadata this build adds; the package's version is
# the release's, so it is cut here rather than asserted away.
bv=$(./gbasic --version 2>/dev/null | sed -n 's/.*(Good BASIC) *//p'); bv="${bv%%+*}"
if [ -z "$bv" ]; then
    skip "./gbasic --version did not answer, so the version the script reads was NOT held to the binary"
elif [ "$sv" != "$bv" ]; then
    fail "the script reads version [$sv] from src/main.c and the binary reports [$bv]"
else
    pass "the version the script packages is the binary's own ($sv)"
fi
want=$(printf '%s' "$sv" | tr -- - '~')
if [ "$pv" != "$want" ]; then
    fail "the package version is [$pv], and a hyphen becomes a tilde, so it should be [$want]"
else
    pass "the package version is [$pv]"
fi
# THE REASON FOR THE TILDE, measured, with the hyphen as the control. Only a
# pre-release has one to measure; on a final version the pair is asserted with
# the suffix this release candidate carries, so the rule stays checked.
probe_rel="${sv%%-*}"
probe_pre="${sv#*-}"; [ "$probe_pre" = "$sv" ] && probe_pre=rc1
if ! command -v dpkg >/dev/null 2>&1; then
    skip "no dpkg here, so the tilde's ORDER was not measured (only its spelling)"
elif ! dpkg --compare-versions "$probe_rel~$probe_pre" lt "$probe_rel" 2>/dev/null; then
    fail "dpkg does not sort $probe_rel~$probe_pre below $probe_rel, which is the whole reason for the tilde"
elif dpkg --compare-versions "$probe_rel-$probe_pre" lt "$probe_rel" 2>/dev/null; then
    fail "the control failed: dpkg sorts $probe_rel-$probe_pre below $probe_rel too, so this machine cannot show why the hyphen is wrong"
else
    pass "dpkg: $probe_rel~$probe_pre sorts BELOW $probe_rel, and the hyphen form sorts above it (the control)"
fi
# rpm's objection is structural rather than an ordering: `-` separates name,
# version and release, so a Version holding one is not a version. Nothing here
# can ask rpm that without rpmbuild, and the build containers are where it is
# asked -- said, not skipped silently.
echo "  note rpm refuses a hyphen in a Version structurally; that is answered in the build container, not here"

# --- TIER devdeps ---------------------------------------------------------------
echo "--- TIER devdeps ---"
# WHAT gbasic-build SAYS IT NEEDS is collected by asking make what the link
# names, and that question was asked of a DIFFERENT build from the one being
# packaged: the runtime build gets KSYNTAX_AVAILABLE=0 for a target that leaves
# the highlighter out, and the query did not, so on AlmaLinux 10 the add-on
# required kf6-syntax-highlighting-devel -- which the stock image cannot resolve,
# making the compiler add-on uninstallable for exactly the users it exists for
# (RC3 finding 18). The runtime package installed and worked throughout.
#
# Measurable HERE, with no container: the query is a make invocation, and the
# rule is that a build without the highlighter must not name its library. This
# machine must HAVE the library for the check to mean anything, so the control
# comes first and the tier skips when it cannot be made.
ldlibs() { # extra make assignments
    make -s --no-print-directory -f Makefile -f - print-ldlibs PREFIX=/usr "$@" \
        <<<"gb-pkg-ldlibs: ; @echo \$(LDFLAGS) \$(LDLIBS)" 2>/dev/null | tr ' ' '\n'
}
if ! ldlibs | grep -qi -- '-l.*syntax'; then
    skip "this machine's build does not link KSyntaxHighlighting, so the switch's effect on the dev dependencies was NOT measured"
else
    pass "CONTROL: an ordinary build here links KSyntaxHighlighting, so the switch has something to remove"
    if ldlibs KSYNTAX_AVAILABLE=0 | grep -qi -- '-l.*syntax'; then
        fail "KSYNTAX_AVAILABLE=0 still names a syntax-highlighting library, so gbasic-build would require its headers on a target built without it"
    else
        pass "KSYNTAX_AVAILABLE=0 removes it, so the dev dependencies follow the build that was made"
    fi
    # AND THE SCRIPT ASKS WITH THE SWITCH. The rule above is only kept if the
    # packaging script passes it -- which is the line that was missing.
    if grep -q 'print-ldlibs PREFIX=/usr \$ksw' tools/build-linux-package.sh; then
        pass "tools/build-linux-package.sh asks the ldlibs query with the build's own switch"
    else
        fail "tools/build-linux-package.sh asks the ldlibs query WITHOUT \$ksw, so it answers for a build it did not make"
    fi
fi

# --- TIER packages --------------------------------------------------------------
echo "--- TIER packages ---"
if [ "${LINUX_PACKAGE_TEST:-}" != 1 ]; then
    printf '  skip (LINUX_PACKAGE_TEST=1 runs it; it downloads images and packages) -- NO package was built, installed or tried\n'
else
    engine=$(command -v podman || command -v docker || true)
    if [ -z "$engine" ]; then
        fail "LINUX_PACKAGE_TEST=1 but no podman or docker"
    else
        # THE LOGS ARE KEPT, in a directory named on the way out: on success this
        # loop deleted them, so the only record of what each package declared
        # and installed was the two lines printed here -- and when one of those
        # greps matched the wrong line, the evidence was simply gone.
        keep="${LINUX_PACKAGE_LOGS:-$(mktemp -d)}"
        mkdir -p "$keep"
        for t in ${LINUX_PACKAGE_TARGETS:-$targets}; do
            log="$keep/$t.log"
            if TARGET="$t" tools/build-linux-package.sh >"$log" 2>&1; then
                if grep -q "^TRIED OK" "$log"; then
                    pass "$t: built, installed into a fresh container and tried -- $(grep -c '^built: /out/' "$log") packages"
                    printf '    %s\n' "$(grep -m1 'qt source highlighting:' "$log")"
                    printf '    %s\n' "$(grep -m1 'modules built:' "$log")"
                    # THE ADD-ON'S OWN EVIDENCE, printed rather than left in a
                    # log this loop deletes: `gbasic-build` was never installed
                    # by anything until RC3 finding 18, so what it brings and
                    # that --build RAN are the lines worth keeping per target.
                    printf '    %s\n' "$(grep -m1 'gbasic-build brings:' "$log")"
                    # ANCHORED, because `--build:` alone matches the BUILD
                    # phase's own "LLVM for --build:" line first and reported
                    # that instead -- the add-on's evidence, which is what this
                    # line exists for, never appeared (2026-12-25).
                    printf '    add-on: %s\n' "$(grep -m1 '^  --build: ' "$log" | sed 's/^ *//')"
                else
                    fail "$t: the script succeeded without reaching TRIED OK"
                    tail -20 "$log" | sed 's/^/    /'
                fi
            else
                fail "$t: $script failed"
                tail -25 "$log" | sed 's/^/    /'
            fi
        done
        printf '  the per-target build and install logs are in %s\n' "$keep"
    fi
fi

if [ "$status" = 0 ]; then echo "PASS tests/run_linux_package.sh"; else echo "FAIL tests/run_linux_package.sh"; fi
exit $status
