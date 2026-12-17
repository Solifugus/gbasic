#!/usr/bin/env bash
# Build gBASIC's App Installer file: the one-step install of gBASIC AND its
# build tools (docs/aot_windows_design.md §9, Matthew 2026-12-10 -- "options
# are good but installing together is a convenience worth having, as well").
# Each piece stays its own package; this file offers them together.
#
#   GBASIC_RELEASE=1 tools/build-appinstaller.sh   # the official address, from
#                                                  # packaging/distribution.conf
#   APPINSTALLER_BASE=https://host/dir tools/build-appinstaller.sh   # or by hand
#   tools/build-appinstaller.sh                    # a LOCAL file for testing
#
# Run from an MSYS2 shell at the repository root AFTER both packages are built:
#
#   tools/build-msix.sh                       # gBASIC.gbasic
#   MSIX_PACKAGE=tools tools/build-msix.sh    # gBASIC.BuildTools
#
# WHAT GOES IN IT IS READ FROM THE PACKAGES, never written by hand. Windows
# compares the Name, Publisher, Version and ProcessorArchitecture here against
# each package's own AppxManifest.xml and FAILS THE INSTALL on any difference,
# so each is unpacked and asked. The identities are then held against each
# other too: the optional package must name this main package in its
# uap3:MainPackageDependency, and both must be the same version from the same
# publisher, or what this file offers is not one release.
#
# APPINSTALLER_BASE is where the three files will be SERVED FROM, and there is
# no default for a release: the root element's own Uri must be the address this
# very file will be fetched from, and nothing in this tree knows that. Without
# it the file is written with local paths -- installable at this machine's own
# desktop, which is how it is tested, and useless anywhere else.
#
# Output: build/msix/gbasic-<version>.appinstaller
set -euo pipefail
cd "$(dirname "$0")/.."

sdk_bin="$(ls -d "/c/Program Files (x86)/Windows Kits/10/bin/"10.*/x64 2>/dev/null | sort -V | tail -1)"
if [ -z "$sdk_bin" ] || [ ! -x "$sdk_bin/makeappx.exe" ]; then
    echo "build-appinstaller: no Windows SDK (makeappx.exe) found" >&2
    exit 1
fi
makeappx="$sdk_bin/makeappx.exe"

out=build/msix
main=""
tools=""
for f in "$out"/gbasic-[0-9]*-x64.msix; do [ -f "$f" ] && main="$f"; done
for f in "$out"/gbasic-build-tools-[0-9]*-x64.msix; do [ -f "$f" ] && tools="$f"; done
[ -n "$main" ] || { echo "build-appinstaller: no main package in $out -- run tools/build-msix.sh" >&2; exit 1; }
[ -n "$tools" ] || { echo "build-appinstaller: no build-tools package in $out -- run MSIX_PACKAGE=tools tools/build-msix.sh" >&2; exit 1; }

work="$out/appinstaller-work"
rm -rf "$work"; mkdir -p "$work"
export MSYS2_ARG_CONV_EXCL='*'   # the SDK's own /o /d /p switches are not paths

# --- each package's identity, from the package ---------------------------------
# An <Identity .../> attribute, whatever ORDER and however many LINES they are
# written over -- the templates write the four one to a line, which a
# line-at-a-time sed reads as only the first.
attr() {
    tr '\n' ' ' < "$1" |
        sed -n 's/.*<Identity\([^>]*\)>.*/\1/p' |
        sed -n 's/.*[[:space:]]'"$2"'="\([^"]*\)".*/\1/p' | head -1
}
declare -A id
for which in main tools; do
    pkg=$([ "$which" = main ] && echo "$main" || echo "$tools")
    d="$work/$which"
    mkdir -p "$d"
    if ! "$makeappx" unpack /o /nv /p "$(cygpath -w "$pkg")" /d "$(cygpath -w "$d")" > "$work/$which.log" 2>&1; then
        cat "$work/$which.log" >&2
        echo "build-appinstaller: could not unpack $pkg" >&2
        exit 1
    fi
    m="$d/AppxManifest.xml"
    [ -f "$m" ] || { echo "build-appinstaller: $pkg has no AppxManifest.xml" >&2; exit 1; }
    for a in Name Publisher Version ProcessorArchitecture; do
        v="$(attr "$m" "$a")"
        [ -n "$v" ] || { echo "build-appinstaller: $pkg's manifest has no Identity $a" >&2; exit 1; }
        id[$which.$a]="$v"
    done
    # what the package is signed by is what Windows compares, not the manifest's word
    got="$(powershell.exe -NoProfile -Command \
        "(Get-AuthenticodeSignature '$(cygpath -w "$pkg")').SignerCertificate.Subject" | tr -d '\r')"
    if [ "$got" != "${id[$which.Publisher]}" ]; then
        printf 'build-appinstaller: %s is signed by\n  %s\nbut its manifest says\n  %s\n' \
            "$pkg" "$got" "${id[$which.Publisher]}" >&2
        exit 1
    fi
done

# --- the two must be one release ----------------------------------------------
dep="$(sed -n 's/.*<uap3:MainPackageDependency[^>]*Name="\([^"]*\)".*/\1/p' "$work/tools/AppxManifest.xml" | head -1)"
if [ "$dep" != "${id[main.Name]}" ]; then
    printf 'build-appinstaller: the build tools depend on main package "%s", not "%s"\n' \
        "$dep" "${id[main.Name]}" >&2
    exit 1
fi
if [ "${id[main.Publisher]}" != "${id[tools.Publisher]}" ]; then
    printf 'build-appinstaller: the two packages have different publishers:\n  %s\n  %s\n' \
        "${id[main.Publisher]}" "${id[tools.Publisher]}" >&2
    exit 1
fi
if [ "${id[main.Version]}" != "${id[tools.Version]}" ]; then
    printf 'build-appinstaller: the two packages are different versions (%s and %s), so this file would not offer one release\n' \
        "${id[main.Version]}" "${id[tools.Version]}" >&2
    exit 1
fi

version="${id[main.Version]}"              # already four parts, from the manifest
short="${version%.*}"                      # 0.12.0.0 -> 0.12.0, as the file names read
name="gbasic-$short.appinstaller"
file="$out/$name"

# --- where the three files will be served from --------------------------------
# GBASIC_RELEASE=1 takes the official address from packaging/distribution.conf,
# which is the one place it is written (Matthew 2026-12-16). An explicit
# APPINSTALLER_BASE still wins, for a migration or a staging host, and neither
# is consulted for a local test -- so a development build never depends on a
# domain being reachable, or existing.
if [ -z "${APPINSTALLER_BASE:-}" ] && [ "${GBASIC_RELEASE:-0}" = 1 ]; then
    conf="$(dirname "$0")/../packaging/distribution.conf"
    [ -f "$conf" ] || { echo "build-appinstaller: GBASIC_RELEASE=1 but $conf is missing" >&2; exit 1; }
    conf_base="$(sed -n 's/^base=//p' "$conf" | tail -1)"
    conf_rel="$(sed -n 's/^releases=//p' "$conf" | tail -1)"
    [ -n "$conf_base" ] || { echo "build-appinstaller: no base= in $conf" >&2; exit 1; }
    APPINSTALLER_BASE="${conf_base%/}${conf_rel}"
    printf 'build-appinstaller: official base from %s (%s)\n' "${conf#*/}" "$APPINSTALLER_BASE"
fi
if [ -n "${APPINSTALLER_BASE:-}" ]; then
    base="${APPINSTALLER_BASE%/}"
    sep=/
    case "$base" in
        https://*) ;;
        http://*) echo "build-appinstaller: APPINSTALLER_BASE is http, and an update check over http is not one worth making" >&2; exit 1 ;;
        *) echo "build-appinstaller: APPINSTALLER_BASE must be an https URL" >&2; exit 1 ;;
    esac
else
    # LOCAL: the folder the packages are in, in Windows' own spelling. App
    # Installer takes a path as well as a URL, which is what makes a desktop
    # test possible without hosting anything.
    base="$(cygpath -w "$(cd "$out" && pwd)")"
    base="${base%\\}"
    sep='\'
    printf 'build-appinstaller: no APPINSTALLER_BASE, so this is a LOCAL file for testing (%s)\n' "$base"
fi
join() { printf '%s%s%s' "$base" "$sep" "$1"; }

# --- the file ------------------------------------------------------------------
# The 2017/2 schema: OptionalPackages is the original 2017 namespace (Windows
# 10 1709) and HoursBetweenUpdateChecks came with 1803, which 2017/2 is. Both
# are under the packages' own 1903 floor, so the schema is not what decides who
# can install this. MainPackage comes before OptionalPackages and
# UpdateSettings last, the order the schema reference's child-element list
# gives (its syntax block says any order; this one satisfies both).
{
    printf '<?xml version="1.0" encoding="utf-8"?>\n'
    printf '<!--\n'
    printf '  gBASIC and its build tools, installed together: section 9 of\n'
    printf '  docs/aot_windows_design.md. Generated by tools/build-appinstaller.sh from\n'
    printf '  the packages themselves (TWO HYPHENS IN A ROW END AN XML COMMENT, so\n'
    printf '  this one has none):\n'
    printf '  every identity below is read from the package it names, because Windows\n'
    printf '  compares them and refuses the install on a difference. Do not edit by hand.\n'
    printf -- '-->\n'
    printf '<AppInstaller\n'
    printf '    xmlns="http://schemas.microsoft.com/appx/appinstaller/2017/2"\n'
    printf '    Version="%s"\n' "$version"
    printf '    Uri="%s">\n' "$(join "$name")"
    printf '\n'
    printf '  <MainPackage\n'
    printf '      Name="%s"\n' "${id[main.Name]}"
    printf '      Publisher="%s"\n' "${id[main.Publisher]}"
    printf '      Version="%s"\n' "${id[main.Version]}"
    printf '      ProcessorArchitecture="%s"\n' "${id[main.ProcessorArchitecture]}"
    printf '      Uri="%s" />\n' "$(join "$(basename "$main")")"
    printf '\n'
    printf '  <OptionalPackages>\n'
    printf '    <Package\n'
    printf '        Name="%s"\n' "${id[tools.Name]}"
    printf '        Publisher="%s"\n' "${id[tools.Publisher]}"
    printf '        Version="%s"\n' "${id[tools.Version]}"
    printf '        ProcessorArchitecture="%s"\n' "${id[tools.ProcessorArchitecture]}"
    printf '        Uri="%s" />\n' "$(join "$(basename "$tools")")"
    printf '  </OptionalPackages>\n'
    printf '\n'
    printf '  <UpdateSettings>\n'
    printf '    <OnLaunch HoursBetweenUpdateChecks="24" />\n'
    printf '  </UpdateSettings>\n'
    printf '\n'
    printf '</AppInstaller>\n'
} > "$file"

# --- read it back -------------------------------------------------------------
# WELL FORMED AT ALL, asked of a parser and not of these eyes: the comment
# above was written with two hyphens in a row in its first draft, which ENDS an
# XML comment (the same trap packaging/msix/BuildTools.xml.in carries a warning
# about), and every attribute check below still passed.
if ! powershell.exe -NoProfile -Command \
        "try { [xml](Get-Content -Raw '$(cygpath -w "$file")') | Out-Null; 'ok' } catch { \"bad: \$(\$_.Exception.Message)\" }" |
        tr -d '\r' | grep -qx ok; then
    powershell.exe -NoProfile -Command \
        "try { [xml](Get-Content -Raw '$(cygpath -w "$file")') | Out-Null } catch { \$_.Exception.Message }" >&2
    echo "build-appinstaller: the file it wrote is not well-formed XML" >&2
    exit 1
fi
# ASCII only, no escapes: the schema's own remark about this file.
if LC_ALL=C grep -q '[^[:print:][:space:]]' "$file"; then
    echo "build-appinstaller: the file has a byte outside printable ASCII, which the schema does not accept" >&2
    exit 1
fi
bad=0
for a in Name Publisher Version ProcessorArchitecture; do
    got="$(sed -n '/<MainPackage/,/\/>/p' "$file" | sed -n 's/.*'"$a"'="\([^"]*\)".*/\1/p' | head -1)"
    [ "$got" = "${id[main.$a]}" ] || { printf 'build-appinstaller: MainPackage %s is "%s", not the package'"'"'s "%s"\n' "$a" "$got" "${id[main.$a]}" >&2; bad=1; }
    got="$(sed -n '/<OptionalPackages>/,/<\/OptionalPackages>/p' "$file" | sed -n 's/.*'"$a"'="\([^"]*\)".*/\1/p' | head -1)"
    [ "$got" = "${id[tools.$a]}" ] || { printf 'build-appinstaller: the optional package'"'"'s %s is "%s", not "%s"\n' "$a" "$got" "${id[tools.$a]}" >&2; bad=1; }
done
# every Uri it names must be a file that is actually there, where it is local
if [ -z "${APPINSTALLER_BASE:-}" ]; then
    for n in "$name" "$(basename "$main")" "$(basename "$tools")"; do
        [ -f "$out/$n" ] || { printf 'build-appinstaller: it names %s, which is not in %s\n' "$n" "$out" >&2; bad=1; }
    done
fi
[ "$bad" = 0 ] || exit 1
rm -rf "$work"

printf 'built %s (%s bytes): %s %s with %s, from %s\n' \
    "$file" "$(stat -c %s "$file")" "${id[main.Name]}" "$version" "${id[tools.Name]}" "$base"
