#!/usr/bin/env bash
# gBASIC AS A DISTRIBUTION'S PACKAGE: a .deb or an .rpm of gbasic itself, for
# one distribution release, built in a fresh container of that release and
# installed into a second one to be tried (Matthew, 2026-12-08: in 1.0 beside
# the tarball and the MSIX).
#
#   TARGET=ubuntu-24.04 tools/build-linux-package.sh     -> dist/gbasic_<v>-1_amd64.deb
#   TARGET=debian-13 | fedora-42 | almalinux-10
#
# WHY PER RELEASE, NOT PER FORMAT: a package names the libraries it needs by
# the release's own package names, which change between releases (Ubuntu
# 24.04 renamed libcurl4 to libcurl4t64), so a .deb is "a .deb for Ubuntu
# 24.04". Unlike the tarball, which links what it can statically and sets a
# glibc floor, a package links the release's own libraries and lets its
# package manager bring them, Qt among them -- which is what the tarball
# cannot do and gBASIC Studio, bundled after 1.0, needs.
#
# THE DEPENDENCIES ARE READ FROM THE BINARY, NOT WRITTEN BY HAND:
# dpkg-shlibdeps for a .deb, rpmbuild's automatic requirements for an .rpm,
# so they cannot drift from what is linked. The one they cannot see is LLVM,
# which `--build` and the compiler open with dlopen: its package, and a C
# compiler for `--build`'s link, are RECOMMENDED (a server may leave them out;
# `--build` then says what is missing).
#
# Every optional module is built, Qt included: a package is for a desktop or
# a server that wants gBASIC whole, and its manager brings what that costs.
# The build packages come from ./install.sh, which reads tools/deps.list, the
# one list of each distribution's names.
set -euo pipefail
cd "$(dirname "$0")/.."

# --show prints what this run WOULD do -- the target, its image, its format,
# whether it carries the highlighter, and the two versions -- and exits before
# any container. tests/run_linux_package.sh asks every target that, so the
# decisions above are checked with no download; a target added without a
# KSYNTAX decision, or a version this script cannot read, fails there.
show=0
[ "${1:-}" = --show ] && show=1
TARGET="${TARGET:-ubuntu-24.04}"
OUT="${OUT:-dist}"
case "$TARGET" in
    ubuntu-24.04) IMAGE=ubuntu:24.04;   FORMAT=deb; KSYNTAX=1 ;;
    debian-13)    IMAGE=debian:13;      FORMAT=deb; KSYNTAX=1 ;;
    fedora-42)    IMAGE=fedora:42;      FORMAT=rpm; KSYNTAX=1 ;;
    # ALMALINUX IS BUILT WITHOUT KSYNTAXHIGHLIGHTING ON PURPOSE (Matthew,
    # 2026-12-19). RHEL 10 and its rebuilds keep the KF6 package in CodeReady
    # Builder and EPEL, which the build container enables and a plain system has
    # not, so a binary linked against it made a package the install tier could
    # not install -- the one thing a build cannot tell you, and the first thing
    # that tier found. The Qt editor there has no colours; the terminal still
    # highlights, src/ksyntax.c being KDE rules in plain C with no library.
    # Revisitable: an EPEL dependency, or the 2 MB MIT library linked
    # statically, would give the colours back (he left AlmaLinux open).
    almalinux-10) IMAGE=almalinux:10;   FORMAT=rpm; KSYNTAX=0 ;;
    *) echo "FAIL: TARGET is one of ubuntu-24.04, debian-13, fedora-42, almalinux-10, not '$TARGET'" >&2; exit 1 ;;
esac
runtime=""
if [ "$show" = 0 ]; then
    for c in podman docker; do command -v "$c" >/dev/null 2>&1 && { runtime="$c"; break; }; done
    [ -n "$runtime" ] || { echo "FAIL: need podman or docker" >&2; exit 1; }
fi
. "$(dirname "$0")/net-premise.sh"
[ "$show" = 1 ] || gb_require_net_for_packages || exit 1
version="$(sed -n 's/.*printf("gBASIC (Good BASIC) \([0-9][^%\\]*\).*/\1/p' src/main.c | head -1)"
[ -n "$version" ] || { echo "FAIL: could not read the version from src/main.c" >&2; exit 1; }
# A PRE-RELEASE MUST NOT CARRY A HYPHEN INTO A PACKAGE (2026-12-18, cutting
# 1.0.0-rc1). dpkg sorts `1.0.0-rc1` ABOVE `1.0.0` -- measured, `dpkg
# --compare-versions 1.0.0-rc1 gt 1.0.0` is true -- so a candidate would
# outrank the release it precedes and block the upgrade to it. rpm is worse
# than wrong: it separates name, version and release with `-`, so a Version
# holding one is not a version. The tilde is both managers' own answer:
# `1.0.0~rc1` sorts BELOW `1.0.0` (measured) and is legal in each. The
# PACKAGE carries the tilde; the binary keeps the hyphen it reports.
pkgversion="${version//-/\~}"
if [ "$show" = 1 ]; then
    printf 'target=%s image=%s format=%s ksyntax=%s version=%s pkgversion=%s\n' \
        "$TARGET" "$IMAGE" "$FORMAT" "$KSYNTAX" "$version" "$pkgversion"
    exit 0
fi
# one directory a release: a .deb for Ubuntu 24.04 and one for Debian 13 have
# the same name
OUT="$OUT/$TARGET"
mkdir -p "$OUT"
# THE SOURCE ALONE goes in: the tracked files and any new ones not ignored,
# as they stand. A copy of the whole checkout carried this machine's build
# products, and its qt_backend.moc, made by a newer Qt's moc, included a
# header Ubuntu 24.04's Qt does not have (2026-12-08).
srcdir="$(mktemp -d)"
trap 'rm -rf "$srcdir"' EXIT
git ls-files -co --exclude-standard -z | tar --null -czf "$srcdir/src.tgz" -T -

if [ "$pkgversion" != "$version" ]; then
    echo "== gbasic $version packages as $pkgversion (a pre-release takes a tilde, not a hyphen) =="
fi
echo "== building gbasic $version for $TARGET ($FORMAT) in $IMAGE =="
# The source goes in as a tarball (above): nothing here writes the checkout,
# so it can run beside a gate (tools/cross-build-windows.sh did not, 2026-12-08).
"$runtime" run --rm -v "$srcdir":/src:ro -v "$PWD/$OUT":/out:Z -e VERSION="$pkgversion" -e FORMAT="$FORMAT" \
    -e TARGET="$TARGET" -e KSYNTAX="$KSYNTAX" "$IMAGE" bash -euo pipefail -c '
mkdir -p /build && tar -xzf /src/src.tgz -C /build && cd /build
if [ "$FORMAT" = deb ]; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq >/dev/null
    apt-get install -y -qq git sudo dpkg-dev >/dev/null
else
    dnf -y -q install git sudo rpm-build findutils >/dev/null
    # RHEL and its rebuilds keep the -devel packages of some libraries in
    # CodeReady Builder, which ./install.sh names when it is missing
    if [ "$TARGET" = almalinux-10 ]; then dnf -y -q install dnf-plugins-core epel-release >/dev/null && dnf config-manager --set-enabled crb; fi
fi
./install.sh --qt --yes --no-install >/tmp/install.log 2>&1 || { tail -30 /tmp/install.log; echo "FAIL: build dependencies"; exit 1; }
# the stdlib path is compiled in, so the build is made for /usr
make clean >/dev/null 2>&1 || true
# the same BUILD_HINT to the install, which would otherwise rebuild main.o
# without it (it is in the build-switch stamp)
hint="the gbasic-build package, which brings the compiler, LLVM and the development files of each library"
# The highlighter switched off BY THIS TARGET (see the case above): a
# command-line assignment overrides the Makefile own detection, which would
# otherwise find the headers install.sh brought from CRB. It is in
# BUILD_SWITCH_SIG, so every object compiled with CFLAGS is rebuilt against it,
# and the make install below must carry it too or main.o is remade without it.
ksw=""
if [ "$KSYNTAX" = 0 ]; then
    ksw="KSYNTAX_AVAILABLE=0"
    echo "KSyntaxHighlighting: left out for $TARGET on purpose (CRB/EPEL would make the package uninstallable)"
fi
make -j"$(nproc)" PREFIX=/usr BUILD_HINT="$hint" $ksw >/tmp/make.log 2>&1 || { tail -30 /tmp/make.log; echo "FAIL: make"; exit 1; }
n=$(grep -c "warning:" /tmp/make.log || true); echo "built: $n warning(s); $(./gbasic --version)"; { grep -B2 -A3 "warning:" /tmp/make.log || true; } | head -30
./gbasic --modules | awk "{printf \"%s=%s \", \$1, \$2} END {print \"\"}"
# NOT A MODULE, SO --modules DOES NOT SHOW IT, and it differs BY RELEASE:
# syntax highlighting in the Qt source widget needs KF6 KSyntaxHighlighting
# (HAVE_KSYNTAX is a Qt-only define); the terminal needs nothing, highlighting
# with src/ksyntax.c, which is KDE rules in plain C. Debian 13 and Fedora 42
# have the KF6 package, Ubuntu 24.04 does NOT (it ships KF5 only, and
# tools/deps.list names the KF6 one), and AlmaLinux 10 keeps it where this
# script will not take it from (the case above). So one ./install.sh --qt
# builds a different product per release, and until 2026-12-19 nothing said
# which one. Printed here so the difference is on the record of every build
# rather than found by a user whose editor has no colours.
#
# WHAT THE BINARY LINKS, not what an API says about itself:
# asked of ldd because ui.can("highlighting") DOES NOT ANSWER IT: that reports
# the capability GROUP, which Qt declares either way, and it said true on this
# very build -- whose binary ldd shows is not linked against the library at
# all (2026-12-19, after three probes in a row asked the wrong thing).
if ldd ./gbasic | grep -qi syntaxhighlighting; then
    echo "qt source highlighting: yes (links KF6 KSyntaxHighlighting)"
    [ "$KSYNTAX" = 0 ] && { echo "FAIL: $TARGET is built without KSyntaxHighlighting and the binary links it"; exit 1; }
else
    echo "qt source highlighting: NO (not linked; the terminal still highlights)"
fi
rm -rf /stage && make install PREFIX=/usr BUILD_HINT="$hint" $ksw DESTDIR=/stage >/tmp/install2.log 2>&1 || { tail -20 /tmp/install2.log; echo "FAIL: make install"; exit 1; }
# the LLVM library --build opens, as the Makefile found it; empty without LLVM
llvm_lib=$(make -s --no-print-directory -f Makefile -f - gb-pkg-llvm-lib PREFIX=/usr $ksw <<<"gb-pkg-llvm-lib: ; @echo \$(LLVM_LIB)" 2>/dev/null || true)
echo "LLVM for --build: ${llvm_lib:-none}"
# WHAT THE LINK OF --build NEEDS, read here: each library the link names (-lX, as
# the Makefile gives it to a built program) by its development file, libX.so,
# whose package the package manager names. The runtime libraries are the
# Depends of gbasic; these, the compiler and LLVM go in gbasic-build, so a server
# installing gbasic does not get hundreds of MB of headers (the Windows
# ruling of Matthew, 2026-12-08, the same shape: the build tools apart).
owner() {
    if [ "$FORMAT" = deb ]; then dpkg -S "$1" 2>/dev/null | head -1 | cut -d: -f1
    else rpm -qf --qf "%{NAME}\n" "$1" 2>/dev/null | head -1; fi
}
build_pkgs=""
# $ksw IS PASSED HERE TOO, and leaving it out is RC3 finding 18. This make
# asks what the LINK needs, and without the switch it answers for a DIFFERENT
# build from the one just made: on AlmaLinux 10, where the highlighter is left
# out on purpose, it still named -lKF6SyntaxHighlighting, so gbasic-build
# required kf6-syntax-highlighting-devel -- a package the stock image cannot
# resolve, which made the add-on uninstallable for exactly the users it is for.
# A query about a build must be asked of THAT build.
for l in $(make -s --no-print-directory -f Makefile -f - print-ldlibs PREFIX=/usr $ksw <<<"gb-pkg-ldlibs: ; @echo \$(LDFLAGS) \$(LDLIBS)" | tr " " "\n" | grep "^-l" | sort -u); do
    f=$(gcc -print-file-name="lib${l#-l}.so")
    [ "$f" = "lib${l#-l}.so" ] && continue
    pk=$(owner "$(realpath -s "$f")"); [ -n "$pk" ] || pk=$(owner "$(readlink -f "$f")")
    [ -n "$pk" ] && build_pkgs="$build_pkgs $pk"
done
build_pkgs="$(echo gcc $build_pkgs | tr " " "\n" | sort -u | tr "\n" " ")"
echo "gbasic-build brings: $build_pkgs"
# AND THE TRIPWIRE, because the line above is a list nobody reads until an
# install fails: a target built WITHOUT the highlighter may not require its
# development files, however the list came to hold them.
if [ "$KSYNTAX" = 0 ] && echo "$build_pkgs" | grep -qi syntax; then
    echo "FAIL: $TARGET is built without KSyntaxHighlighting and gbasic-build requires it: $build_pkgs"
    exit 1
fi
if [ "$FORMAT" = deb ]; then
    arch=$(dpkg --print-architecture)
    mkdir -p /pkgctl/debian && cd /pkgctl
    printf "Source: gbasic\nPackage: gbasic\n" > debian/control
    deps=$(dpkg-shlibdeps -O -e/stage/usr/bin/gbasic 2>/dev/null | sed -n "s/^shlibs:Depends=//p")
    llvm_pkg=$([ -n "$llvm_lib" ] && owner "$llvm_lib")
    mkdir -p /stage/DEBIAN
    cat > /stage/DEBIAN/control <<EOF
Package: gbasic
Version: ${VERSION}-1
Architecture: $arch
Maintainer: Matthew C. Tedder <matthewct@gmail.com>
Depends: $deps
Suggests: gbasic-build
Section: devel
Priority: optional
Homepage: https://github.com/solifugus/gbasic
Description: gBASIC (Good BASIC), a modern BASIC for business programming
 The gbasic interpreter and compiler, its standard library and the notices
 that ship with it. Records, typed money, dates and durations, actors, a web
 server, G-SQL, SQLite, PostgreSQL and ODBC, spreadsheets, a native GUI.
EOF
    deb=gbasic_${VERSION}-1_${arch}.deb
    dpkg-deb --root-owner-group --build /stage /out/$deb >/dev/null
    echo "built: /out/$deb"; echo "  Depends: $deps"
    mkdir -p /stage2/DEBIAN
    bdeps="gbasic (= ${VERSION}-1)$(for p in $build_pkgs $llvm_pkg; do printf ", %s" "$p"; done)"
    {
        echo "Package: gbasic-build"
        echo "Version: ${VERSION}-1"
        echo "Architecture: $arch"
        echo "Maintainer: Matthew C. Tedder <matthewct@gmail.com>"
        echo "Depends: $bdeps"
        echo "Section: devel"
        echo "Priority: optional"
        echo "Description: what gbasic --build needs to make an executable"
        echo " The C compiler, LLVM and the development files of each library a built"
        echo " gBASIC (Good BASIC) program links. Nothing of its own: it brings them."
    } > /stage2/DEBIAN/control
    dpkg-deb --root-owner-group --build /stage2 /out/gbasic-build_${VERSION}-1_${arch}.deb >/dev/null
    echo "built: /out/gbasic-build_${VERSION}-1_${arch}.deb"; echo "  Depends: $bdeps"
else
    llvm_pkg=$([ -n "$llvm_lib" ] && owner "$llvm_lib")
    mkdir -p /rpm/SPECS
    { echo "Name: gbasic"; echo "Version: ${VERSION}"; echo "Release: 1"
      echo "Summary: gBASIC (Good BASIC), a modern BASIC for business programming"
      echo "License: Apache-2.0"; echo "URL: https://github.com/solifugus/gbasic"
      echo "Suggests: gbasic-build"
      echo "%description"; echo "The gbasic interpreter and compiler, its standard library and its notices."
      echo "%install"; echo "cp -a /stage/. %{buildroot}/"
      echo "%files"; (cd /stage && find . -type f -o -type l | sed "s|^\.||")
    } > /rpm/SPECS/gbasic.spec
    rpmbuild --define "_topdir /rpm" --define "debug_package %{nil}" -bb /rpm/SPECS/gbasic.spec >/tmp/rpm.log 2>&1 \
        || { tail -20 /tmp/rpm.log; echo "FAIL: rpmbuild"; exit 1; }
    f=$(find /rpm/RPMS -name "gbasic-[0-9]*.rpm" | head -1); cp "$f" /out/
    echo "built: /out/$(basename "$f")"; rpm -qpR "$f" | grep -v "^rpmlib" | tr "\n" " "; echo
    { echo "Name: gbasic-build"; echo "Version: ${VERSION}"; echo "Release: 1"
      echo "Summary: what gbasic --build needs to make an executable"
      echo "License: Apache-2.0"; echo "Requires: gbasic = ${VERSION}-1"
      for p in $build_pkgs $llvm_pkg; do echo "Requires: $p"; done
      echo "%description"; echo "The C compiler, LLVM and the development files of each library a built gBASIC program links."
      echo "%files"
    } > /rpm/SPECS/gbasic-build.spec
    rpmbuild --define "_topdir /rpm" -bb /rpm/SPECS/gbasic-build.spec >/tmp/rpm2.log 2>&1 || { tail -20 /tmp/rpm2.log; echo "FAIL: rpmbuild gbasic-build"; exit 1; }
    f=$(find /rpm/RPMS -name "gbasic-build-*.rpm" | head -1); cp "$f" /out/
    echo "built: /out/$(basename "$f")"; rpm -qpR "$f" | tr "\n" " "; echo
fi
'

# --- INSTALLED INTO A SECOND CONTAINER, AND TRIED -----------------------------
# The header of this file has promised since 2026-12-08 that the package is
# "installed into a second one to be tried", and until 2026-12-18 it stopped at
# the build: there was no second container and nothing was installed. A package
# that has been BUILT is not a package that WORKS -- the dependencies are read
# from the binary by dpkg-shlibdeps and rpm, so the one thing a build cannot
# tell you is whether that list is complete, which is exactly what an install
# into a machine holding none of them answers.
#
# Nothing of the build is carried over: a fresh container of the same release,
# the packages mounted read only, and the package manager asked to bring what
# the package says it needs.
echo "== installing into a fresh $IMAGE and trying it =="
"$runtime" run --rm -v "$PWD/$OUT":/out:ro -e FORMAT="$FORMAT" -e VERSION="$pkgversion" \
    -e TARGET="$TARGET" -e KSYNTAX="$KSYNTAX" "$IMAGE" bash -euo pipefail -c '
fail() { echo "FAIL: $*"; exit 1; }
if [ "$FORMAT" = deb ]; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq >/dev/null
    # `apt-get install ./x.deb` resolves the Depends the package declares,
    # which is the half a build cannot check.
    apt-get install -y -qq /out/gbasic_"$VERSION"-1_*.deb >/tmp/inst.log 2>&1 \
        || { tail -20 /tmp/inst.log; fail "installing the package"; }
else
    dnf -y -q install /out/gbasic-"$VERSION"-1.*.rpm >/tmp/inst.log 2>&1 \
        || { tail -20 /tmp/inst.log; fail "installing the package"; }
fi
echo "installed: $(gbasic --version)"

# 1. IT RUNS AT ALL, from the PATH, with no environment set.
cat > /tmp/t1.gbas <<"EOF"
print "ran " + string(6 * 7)
EOF
out="$(gbasic /tmp/t1.gbas)" || fail "running a program"
[ "$out" = "ran 42" ] || fail "a program printed [$out]"

# 2. THE STDLIB IS FOUND WITH NO GBASIC_PATH -- the compiled-in path, which is
#    the whole reason PREFIX=/usr was used for the build. A tree-local stdlib
#    cannot mask it here: there is no tree.
#    The answer asserted is the TYPE, not a value: finance.pv returns a
#    negative present value by convention (money out), and a check that
#    guesses a sign tests the guess. `money` proves the library was found, the
#    function ran, and a typed value came back.
cat > /tmp/t2.gbas <<"EOF"
load finance
p = finance.pv(0.1, 1, {USD}"100.00")
print "loaded " + type(p)
EOF
out="$(gbasic /tmp/t2.gbas 2>&1)" || fail "loading a stdlib library: $out"
case "$out" in "loaded money") ;; *) fail "the stdlib did not load: [$out]" ;; esac

# 3. THE MODULES THE PACKAGE CLAIMS ARE REALLY IN IT. A module whose library
#    the Depends list forgot is a module that reports built and then raises.
built="$(gbasic --modules | awk "\$2 == \"built\" {printf \"%s \", \$1}")"
echo "modules built: ${built:-none}"
# And the capability that is not a module (see the build above).
# The same question of the INSTALLED binary (see the build above): what it
# links, not what it says about itself.
if ldd "$(command -v gbasic)" | grep -qi syntaxhighlighting; then
    echo "qt source highlighting: yes (links KF6 KSyntaxHighlighting)"
    [ "$KSYNTAX" = 0 ] && fail "$TARGET is built without KSyntaxHighlighting and the installed binary links it"
else
    echo "qt source highlighting: NO (not linked; the terminal still highlights)"
fi
[ -n "$built" ] || fail "no module reports built"
for m in $built; do
    # VERIFIED AGAINST THE BINARY, not guessed: `sqlite.open` does not exist
    # (it is `connect`), a native module still needs its `load`, and `ui` must
    # NOT have one -- it is part of gbasic, not a library file, and says so.
    case "$m" in
        sqlite) { echo "load sqlite"
                  echo "db = sqlite.connect(\":memory:\")"
                  echo "sqlite.exec(db, \"create table t(a)\")"
                  echo "print \"sqlite ok\""; } > /tmp/m.gbas ;;
        ui)     echo "print \"ui \" + string(ui.can_display())" > /tmp/m.gbas ;;
        *)      continue ;;
    esac
    o="$(gbasic /tmp/m.gbas 2>&1)" || fail "module $m reports built and failed: $o"
    echo "  $m: $o"
done

# 4. AND THE ADD-ON, which nothing installed until RC3 finding 18: the runtime
#    package installed and worked while `gbasic-build` could not be installed at
#    all, because its dependency list was collected from a build that had the
#    highlighter and this one does not. The hint the runtime prints sends
#    users straight at it, so "the runtime installs" was never the whole
#    question. --build is then RUN, since a dependency list that resolves and a
#    link that works are two different facts.
if [ "$FORMAT" = deb ]; then
    apt-get install -y -qq /out/gbasic-build_"$VERSION"-1_*.deb >/tmp/inst2.log 2>&1         || { tail -30 /tmp/inst2.log; fail "installing gbasic-build (the compiler add-on)"; }
else
    dnf -y -q install /out/gbasic-build-"$VERSION"-1.*.rpm >/tmp/inst2.log 2>&1         || { tail -30 /tmp/inst2.log; fail "installing gbasic-build (the compiler add-on)"; }
fi
echo "installed: gbasic-build"
cat > /tmp/t4.gbas <<"EOF"
program main( args )
    print "built " + string(6 * 7)
end program
EOF
gbasic --build /tmp/t4.gbas -o /tmp/t4 >/tmp/build.log 2>&1     || { tail -20 /tmp/build.log; fail "--build with the add-on installed"; }
out="$(/tmp/t4)" || fail "running what --build made"
[ "$out" = "built 42" ] || fail "the built program printed [$out]"
echo "  --build: $out"
echo "TRIED OK"
' || { echo "FAIL: the package does not work in a fresh $IMAGE"; exit 1; }
