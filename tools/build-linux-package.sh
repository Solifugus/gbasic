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

TARGET="${TARGET:-ubuntu-24.04}"
OUT="${OUT:-dist}"
case "$TARGET" in
    ubuntu-24.04) IMAGE=ubuntu:24.04;   FORMAT=deb ;;
    debian-13)    IMAGE=debian:13;      FORMAT=deb ;;
    fedora-42)    IMAGE=fedora:42;      FORMAT=rpm ;;
    almalinux-10) IMAGE=almalinux:10;   FORMAT=rpm ;;
    *) echo "FAIL: TARGET is one of ubuntu-24.04, debian-13, fedora-42, almalinux-10, not '$TARGET'" >&2; exit 1 ;;
esac
runtime=""
for c in podman docker; do command -v "$c" >/dev/null 2>&1 && { runtime="$c"; break; }; done
[ -n "$runtime" ] || { echo "FAIL: need podman or docker" >&2; exit 1; }
version="$(sed -n 's/.*printf("gBASIC (Good BASIC) \([0-9][^%\\]*\).*/\1/p' src/main.c | head -1)"
[ -n "$version" ] || { echo "FAIL: could not read the version from src/main.c" >&2; exit 1; }
mkdir -p "$OUT"

echo "== building gbasic $version for $TARGET ($FORMAT) in $IMAGE =="
# The tree goes in read-only and is copied: nothing here writes the checkout,
# so it can run beside a gate (tools/cross-build-windows.sh did not, 2026-12-08).
"$runtime" run --rm -v "$PWD":/src:ro -v "$PWD/$OUT":/out:Z -e VERSION="$version" -e FORMAT="$FORMAT" \
    -e TARGET="$TARGET" "$IMAGE" bash -euo pipefail -c '
mkdir -p /build && cp -a /src/. /build/ && cd /build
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
make -j"$(nproc)" PREFIX=/usr >/tmp/make.log 2>&1 || { tail -30 /tmp/make.log; echo "FAIL: make"; exit 1; }
n=$(grep -c "warning:" /tmp/make.log || true); echo "built: $n warning(s); $(./gbasic --version)"
./gbasic --modules | awk "{printf \"%s=%s \", \$1, \$2} END {print \"\"}"
rm -rf /stage && make install PREFIX=/usr DESTDIR=/stage >/tmp/install2.log 2>&1 || { tail -20 /tmp/install2.log; echo "FAIL: make install"; exit 1; }
# the LLVM library --build opens, as the Makefile found it; empty without LLVM
llvm_lib=$(make -s --no-print-directory -f Makefile -f - print-llvm-lib PREFIX=/usr <<<"print-llvm-lib: ; @echo \$(LLVM_LIB)" 2>/dev/null || true)
echo "LLVM for --build: ${llvm_lib:-none}"
if [ "$FORMAT" = deb ]; then
    arch=$(dpkg --print-architecture)
    mkdir -p /pkgctl/debian && cd /pkgctl
    printf "Source: gbasic\nPackage: gbasic\n" > debian/control
    deps=$(dpkg-shlibdeps -O -e/stage/usr/bin/gbasic 2>/dev/null | sed -n "s/^shlibs:Depends=//p")
    rec="gcc"
    [ -n "$llvm_lib" ] && rec="$rec, $(dpkg -S "$llvm_lib" 2>/dev/null | cut -d: -f1 | head -1)"
    mkdir -p /stage/DEBIAN
    cat > /stage/DEBIAN/control <<EOF
Package: gbasic
Version: ${VERSION}-1
Architecture: $arch
Maintainer: Matthew C. Tedder <matthewct@gmail.com>
Depends: $deps
Recommends: $rec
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
    echo "built: /out/$deb"; echo "  Depends: $deps"; echo "  Recommends: $rec"
else
    rec="gcc"
    [ -n "$llvm_lib" ] && rec="$rec, $(rpm -qf --qf "%{NAME}\n" "$llvm_lib" 2>/dev/null | head -1)"
    mkdir -p /rpm/SPECS
    { echo "Name: gbasic"; echo "Version: ${VERSION}"; echo "Release: 1"
      echo "Summary: gBASIC (Good BASIC), a modern BASIC for business programming"
      echo "License: Apache-2.0"; echo "URL: https://github.com/solifugus/gbasic"
      for r in $(echo "$rec" | tr "," " "); do echo "Recommends: $r"; done
      echo "%description"; echo "The gbasic interpreter and compiler, its standard library and its notices."
      echo "%install"; echo "cp -a /stage/. %{buildroot}/"
      echo "%files"; (cd /stage && find . -type f -o -type l | sed "s|^\.||")
    } > /rpm/SPECS/gbasic.spec
    rpmbuild --define "_topdir /rpm" --define "debug_package %{nil}" -bb /rpm/SPECS/gbasic.spec >/tmp/rpm.log 2>&1 \
        || { tail -20 /tmp/rpm.log; echo "FAIL: rpmbuild"; exit 1; }
    f=$(find /rpm/RPMS -name "*.rpm" | head -1); cp "$f" /out/
    echo "built: /out/$(basename "$f")"; rpm -qpR "$f" | grep -v "^rpmlib" | tr "\n" " "; echo
    echo "  Recommends: $rec"
fi
'
