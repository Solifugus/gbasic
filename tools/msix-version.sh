#!/usr/bin/env bash
# THE FOUR NUMBERS A WINDOWS PACKAGE IS IDENTIFIED BY, worked out from the
# version gbasic.exe reports. Prints `A.B.C.D`, or refuses on stderr.
#
# ITS OWN SCRIPT SO THE RULE CAN BE RUN. tools/build-msix.sh needs an MSYS2
# CLANG64 shell, a Windows SDK, a rebuild and a tag before it reaches this
# mapping, so nothing on the gate could ever exercise it -- and the first draft
# shipped with a pattern that matched more than it meant: a `case` glob of
# `[0-9]*` is "a digit followed by ANYTHING", so `1.0.0-rc3a` passed the guard
# written to refuse it and produced `1.0.0.3a`. Held by tests/run_packaging.sh,
# which runs anywhere.
#
# THE FOURTH NUMBER CARRIES THE CANDIDATE (Matthew's ruling, 2026-12-24). It was
# `.0` for everything, so rc1, rc2 and 1.0.0 itself all packaged as 1.0.0.0 --
# and Windows compares package identity by those four numbers, so one build of a
# version could never replace another: `0x80073D19 ... the same identity as an
# already-installed package but the contents are different`. Two costs, measured
# rather than predicted: a user who installs a candidate is never offered the
# release, and testing successive builds needs a remove-and-reinstall at a
# console each time (Remove-AppxPackage works over ssh, Add-AppxPackage does
# not).
#
# A CANDIDATE MUST SORT BELOW ITS RELEASE, which is why the obvious reading --
# release at `.0`, candidates above it -- is backwards and was the advice given
# on 2026-12-20. So rcN takes `.N` and the release takes `.99`: monotonic,
# needing no lookahead, with room for 98 candidates, and `.99` reads as final.
#
# WHAT IT DOES NOT FIX, stated because it bit us on 2026-12-24: two BUILDS of
# the same candidate still collide, since nothing in four numbers can carry
# `+3cf9f424`. A rebuilt rc3 is still 1.0.0.3 and still needs the old one
# removed first.
#
# Only `-rcN` is understood. Another spelling is refused rather than guessed at,
# because guessing here produces a number that silently sorts wrong.
set -euo pipefail

reported="${1:-}"
if [ -z "$reported" ]; then
    echo "usage: msix-version.sh REPORTED-VERSION   (e.g. 1.0.0-rc3 or 1.0.0+3cf9f42)" >&2
    exit 2
fi

# a build that is not a clean release tag says 1.0.0+<rev>; MSIX wants numbers
pre="${reported%%+*}"
version="${pre%%-*}"
# EVERY PATTERN HERE REJECTS WHAT IT MUST, rather than accepting what it
# recognises: `[0-9]*.[0-9]*.[0-9]*` alone admits `1.0.0abc` and `1.0.0.0`,
# since each `[0-9]*` runs to the end of whatever follows.
case "$version" in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *) echo "msix-version: cannot read a three-part version from '$reported'" >&2; exit 1 ;;
esac
case "$version" in
    *[!0-9.]*|*.*.*.*|*..*|.*|*.)
        echo "msix-version: cannot read a three-part version from '$reported'" >&2; exit 1 ;;
esac

case "$pre" in
    *-rc*)
        build_number="${pre##*-rc}"
        # 1 to 98, as two exact shapes. A numeric comparison is not used to
        # decide this: `[ 3a -ge 99 ]` fails with an error, and the error was
        # being swallowed.
        case "$build_number" in
            [1-9]|[1-9][0-9]) ;;
            *)
                echo "msix-version: '$reported' is not rc1-rc98 -- the release itself takes .99," >&2
                echo "              so a candidate outside that range would sort wrong against it." >&2
                exit 1 ;;
        esac
        if [ "$build_number" -ge 99 ]; then
            echo "msix-version: rc$build_number collides with the release's own .99; the convention allows rc1-rc98" >&2
            exit 1
        fi
        ;;
    *-*)
        echo "msix-version: '$reported' has a pre-release suffix this does not understand (only -rcN)," >&2
        echo "              and guessing a fourth number would sort wrong against the release's .99." >&2
        exit 1
        ;;
    *) build_number=99 ;;
esac

printf '%s.%s\n' "$version" "$build_number"
