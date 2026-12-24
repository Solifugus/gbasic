#!/usr/bin/env bash
# Build gBASIC's MSIX package (docs/windows_port_status.md §23). Run from an
# "MSYS2 CLANG64" shell at the repository root, with the Windows SDK installed
# (makeappx.exe, signtool.exe).
#
# CLANG64, not UCRT64, since 2026-12-10 (§42, docs/aot_windows_design.md §7):
# the build tools need clang. This header still said UCRT64 on 2026-12-18 and
# following it failed at `src/eval.c:70: libpq-fe.h: No such file or directory`,
# that environment not having the headers CLANG64 has -- a stale instruction in
# the script that builds the shipped package.
#
#   tools/build-msix.sh                 # test build, self-signed (see below)
#   MSIX_SIGN=azure tools/build-msix.sh # RELEASE build, Azure Artifact Signing
#   MSIX_PUBLISHER="CN=..." MSIX_PFX=... MSIX_PFX_PASSWORD=... tools/build-msix.sh
#
# RELEASE SIGNING (MSIX_SIGN=azure) uses the account in
# packaging/msix/release-signing.env through Microsoft's signtool plug-in
# (tools/fetch-signing-client.sh), authenticated by `az login` and nothing
# else -- IN THE SAME INTERACTIVE SESSION, which is not a detail: the refresh
# token belongs to the Windows token broker and the logon session it was made
# in, so this script run over SSH fails with "Please run 'az login' to set up
# account" after a login that really happened at the desktop (2026-12-19,
# windows_port_status.md §53.3). Unattended signing needs a service principal. Both gbasic.exe and the package are signed and timestamped, and the
# build then READS THE SUBJECT BACK from the signed package and fails unless it
# is the manifest's Publisher and the signature is Valid -- a mismatch is a
# package Windows refuses to install, found here instead of by a user.
#
# THE LAYOUT IS `make install`'s: bin\gbasic.exe beside share\gbasic\stdlib,
# which gb_exe_relative_stdlib finds with no GBASIC_PATH. Plus LICENSE, NOTICE,
# LICENSING.md and THIRD-PARTY-NOTICES.txt (tools/make-notices.sh), since the package IS a
# distribution of them.
#
# SIGNING. With no MSIX_PFX the package is signed with a SELF-SIGNED test
# certificate (packaging/msix/make-test-cert.ps1) in the current user's store;
# it installs only where someone has chosen to trust that certificate. The
# PUBLISHER must equal the signing certificate's subject or Windows refuses the
# package -- so a Store build uses the publisher Partner Center assigns, and a
# winget/website build the subject of a publicly trusted certificate.
#
# Output: build/msix/gbasic-<version>-x64.msix (and the test .cer beside it).
set -euo pipefail
cd "$(dirname "$0")/.."

sdk_bin="$(ls -d "/c/Program Files (x86)/Windows Kits/10/bin/"10.*/x64 2>/dev/null | sort -V | tail -1)"
if [ -z "$sdk_bin" ] || [ ! -x "$sdk_bin/makeappx.exe" ]; then
    echo "build-msix: no Windows SDK (makeappx.exe) found" >&2
    exit 1
fi
makeappx="$sdk_bin/makeappx.exe"
signtool="$sdk_bin/signtool.exe"

# THE ENVIRONMENT DECIDES WHAT GOES IN THE PACKAGE, so it is checked rather
# than assumed (2026-12-19). tools/build-msix-tools.sh has always refused a
# shell that is not CLANG64; this script did not, and it also never set
# WINDOWS_QT -- which on Windows is what keeps Qt (Makefile: `ifneq
# ($(WINDOWS_QT),1) QT_AVAILABLE := 0`, an ENVIRONMENT switch because every Qt
# suite runs make itself and a plain one silently rebuilt gbasic.exe without
# Qt). So a release built from an ordinary shell packaged and SIGNED a gBASIC
# with no GUI: 89 files and 17.5 MB against October's 122 and 104 MB, `ui` left
# out and not one Qt DLL in it. Set here rather than demanded of the reader,
# since there is no Windows release that wants it off.
case "${MSYSTEM:-}" in
    CLANG64) ;;
    *) echo "build-msix: run this in an MSYS2 CLANG64 shell (MSYSTEM=${MSYSTEM:-unset}); the toolchain has been CLANG64 since 2026-12-10" >&2; exit 1 ;;
esac
export WINDOWS_QT=1
make >/dev/null
# AND THE BINARY IS ASKED WHAT IT IS, which is the half an environment check
# cannot cover: a library absent for any other reason leaves a module out just
# as quietly, and `--modules` is the binary's own answer about itself. This is
# the MSIX's form of what tools/build-linux-package.sh learned by installing
# into a second container -- a package that BUILT is not a package that holds
# what it claims. A RELEASE refuses; a test build says so and goes on, because
# a developer machine may genuinely lack a library.
left_out="$(./gbasic.exe --modules | awk -F'\t' '$2 == "left out" { printf "%s (%s) ", $1, $3 }')"
if [ -n "$left_out" ]; then
    if [ "${MSIX_SIGN:-test}" = azure ] && [ "${MSIX_ALLOW_PARTIAL:-}" != 1 ]; then
        echo "build-msix: this gbasic.exe is missing modules, so the package would be incomplete:" >&2
        echo "  $left_out" >&2
        echo "A release package carries every module. Install what is missing, or set MSIX_ALLOW_PARTIAL=1 if that is really meant." >&2
        exit 1
    fi
    echo "build-msix: NOT A COMPLETE BUILD -- modules left out: $left_out"
fi
# the last word: `gBASIC (Good BASIC) 0.12.0+<rev>`
reported="$(./gbasic.exe --version | awk '{print $NF}')"
version="$reported"
# a build that is not a clean release tag says 0.10.0+<rev>; MSIX wants the numbers
version="${version%%+*}"
# AND WHICH TREE IT CAME FROM, asked of the binary for the same reason
# `--modules` is (2026-12-24). The module guard above answers what is IN the
# package; this answers what COMMIT it is. Nothing else does: on 2026-12-24
# Matthew nearly built a release in ~/development/gbasic, an old windows-port
# checkout, instead of ~/development/gbclang -- and the signing would have
# succeeded, producing a perfectly valid, correctly signed package of a tree
# three weeks stale, with none of the work the release exists to carry. The
# completeness check cannot see it: that tree has every module too.
#
# THE BINARY ALREADY KNOWS. GBASIC_REVISION is empty exactly when
# `git describe --tags --exact-match HEAD` succeeds (Makefile), so `--version`
# reporting a bare `1.0.0-rc2` means a tag and `1.0.0-rc2+3cf9f424` means a
# snapshot of something. A release package is cut from a tag or it is not a
# release.
#
# A MODIFIED TRACKED FILE IS THE SAME HAZARD AND THE BINARY CANNOT SEE IT: the
# revision follows the COMMIT and says nothing about edits on top of it (the
# Makefile's own comment explains why -- a marker that came and went mid-gate
# rebuilt main.o under the suites), so a tagged tree with an edited file reports
# a clean version while shipping something else. Asked of git, and only tracked
# files: a build product like src/embed_gen.exe sits untracked in that tree and
# is not a reason to refuse.
#
# As with the module guard, a RELEASE refuses and a test build says so and goes
# on -- the verification build of this very fix was deliberately untagged.
if [ "${MSIX_SIGN:-test}" = azure ] && [ "${MSIX_ALLOW_UNTAGGED:-}" != 1 ]; then
    case "$reported" in
        *+*)
            echo "build-msix: this gbasic.exe reports $reported -- the +suffix means its tree is NOT a tag," >&2
            echo "            so the package would carry a snapshot signed as a release. Check out the tag" >&2
            echo "            you mean to ship, rebuild, or set MSIX_ALLOW_UNTAGGED=1 for a test build." >&2
            exit 1
            ;;
    esac
    dirty="$(git status --porcelain --untracked-files=no 2>/dev/null)"
    if [ -n "$dirty" ]; then
        echo "build-msix: the tree has modified tracked files, which the reported version cannot show:" >&2
        printf '%s\n' "$dirty" | sed 's/^/              /' >&2
        echo "            Commit, stash or revert them, or set MSIX_ALLOW_UNTAGGED=1 for a test build." >&2
        exit 1
    fi
fi
# A PRE-RELEASE SUFFIX TOO: `1.0.0-rc1` passes the glob below (its third
# `[0-9]*` matches `0-rc1`) and then fails inside makeappx as `1.0.0-rc1.0`,
# which is not a version. MSIX has no way to say "rc", so the package carries
# the numbers and the TAG carries the candidate (2026-12-18).
version="${version%%-*}"
case "$version" in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *) echo "build-msix: cannot read a version from ./gbasic.exe --version" >&2; exit 1 ;;
esac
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
# WHAT IT DOES NOT FIX, stated because it bit us today: two BUILDS of the same
# candidate still collide, since nothing in four numbers can carry `+3cf9f424`.
# A rebuilt rc3 is still 1.0.0.3 and still needs the old one removed first.
#
# Only `-rcN` is understood. Another spelling is refused rather than guessed at,
# because guessing here produces a number that silently sorts wrong.
pre="${reported%%+*}"
case "$pre" in
    *-rc[0-9]*)
        build_number="${pre##*-rc}"
        case "$build_number" in
            [0-9]*) ;;
            *) echo "build-msix: cannot read a candidate number from $reported" >&2; exit 1 ;;
        esac
        if [ "$build_number" -ge 99 ] 2>/dev/null; then
            echo "build-msix: rc$build_number collides with the release's own .99; the convention allows rc1-rc98" >&2
            exit 1
        fi
        ;;
    *-*)
        echo "build-msix: $reported has a pre-release suffix this does not understand (only -rcN)," >&2
        echo "            and guessing a fourth number would sort wrong against the release's .99." >&2
        exit 1
        ;;
    *) build_number=99 ;;
esac
msix_version="$version.$build_number"            # MSIX wants four parts

out=build/msix
# MSIX_PACKAGE=tools: the BUILD TOOLS' optional package instead
# (docs/aot_windows_design.md §8), staged and checked by
# tools/build-msix-tools.sh, packed and signed below as gbasic's is
package="${MSIX_PACKAGE:-main}"
case "$package" in
    main) stage="$out/stage" ;;
    tools) stage=build/msix-tools/stage ;;
    *) echo "build-msix: MSIX_PACKAGE must be main or tools, not '$package'" >&2; exit 1 ;;
esac
if [ "$package" = tools ]; then
    bash tools/build-msix-tools.sh
    mkdir -p "$stage/licenses"
    cp LICENSE NOTICE LICENSING.md "$stage/licenses/"
    NOTICES_TOOLS="$stage" bash tools/make-notices.sh "$stage/licenses/THIRD-PARTY-NOTICES.txt" >/dev/null
else
rm -rf "$stage"
mkdir -p "$stage/bin" "$stage/share/gbasic" "$stage/licenses"

cp gbasic.exe "$stage/bin/gbasic.exe"
strip "$stage/bin/gbasic.exe"
# The language server, so an editor finds `gbasic-lsp` once gBASIC is
# installed (the VS Code extension looks for it on PATH).
make gbasic-lsp >/dev/null
cp gbasic-lsp.exe "$stage/bin/gbasic-lsp.exe"
strip "$stage/bin/gbasic-lsp.exe"
cp -r stdlib "$stage/share/gbasic/stdlib"
# A gbasic.exe BUILT WITH QT (WINDOWS_QT=1) needs Qt's DLLs, the C++
# runtime's and theirs beside it, and Qt's plugins in the folders Qt looks in:
# the same closure `gbasic --build` places beside a program that opens a
# window (src/main.c's build_place_beside), which then finds them here, beside
# the installed gbasic.exe. Read from each file's import table; a DLL that is
# not in MSYS2's bin is Windows' own.
place_dlls() {   # FILE: every DLL it imports that MSYS2 has, into bin\, and theirs
    local dll
    for dll in $(objdump -p "$1" | sed -n 's/.*DLL Name: //p' | tr -d '\r'); do
        [ -f "${MINGW_PREFIX:-/ucrt64}/bin/$dll" ] || continue
        [ -f "$stage/bin/$dll" ] && continue
        cp "${MINGW_PREFIX:-/ucrt64}/bin/$dll" "$stage/bin/$dll"
        place_dlls "${MINGW_PREFIX:-/ucrt64}/bin/$dll"
    done
}
if objdump -p "$stage/bin/gbasic.exe" | grep -qi 'DLL Name: Qt6'; then
    place_dlls "$stage/bin/gbasic.exe"
    plugins="$(cygpath -u "$(qtpaths6 --plugin-dir)")"
    for p in platforms/qwindows.dll styles/qmodernwindowsstyle.dll imageformats/qsvg.dll imageformats/qjpeg.dll \
             imageformats/qgif.dll imageformats/qico.dll iconengines/qsvgicon.dll; do
        [ -f "$plugins/$p" ] || continue
        mkdir -p "$stage/bin/$(dirname "$p")"
        cp "$plugins/$p" "$stage/bin/$p"
        place_dlls "$plugins/$p"
    done
    [ -f "$stage/bin/platforms/qwindows.dll" ] || { echo "build-msix: gbasic.exe uses Qt but no qwindows.dll was found" >&2; exit 1; }
fi
cp LICENSE NOTICE LICENSING.md "$stage/licenses/"
# Every statically linked library's licence, generated from what the linker
# actually used; it fails the build if one has no entry (tools/make-notices.sh).
bash tools/make-notices.sh "$stage/licenses/THIRD-PARTY-NOTICES.txt" >/dev/null

# THE PORTABLE ZIP, FROM THIS SAME STAGE (Matthew, 2026-12-24). Until now the
# MSIX was the ONLY Windows download, so a machine without the Microsoft Store
# could not install gBASIC at all -- App Installer is what handles .msix and
# .appinstaller, and Windows 11 Enterprise LTSC ships without the Store, as do
# many locked-down corporate images. Linux has had an extract-and-run tarball
# since 0.2.0; this is its counterpart, and the question that raised it was
# Matthew asking what LTSC was.
#
# BUILT HERE RATHER THAN BY A SCRIPT OF ITS OWN, because the hard part is
# already done above: which Qt DLLs to carry, found from the binary's own import
# table, and the platforms/qwindows.dll plugin without which a window cannot
# open. A second script would have to repeat that and would drift from it. The
# layout needs nothing added -- bin\gbasic.exe beside share\gbasic\stdlib is
# what gb_exe_relative_stdlib already finds with no GBASIC_PATH, which is the
# same arrangement the MSIX installs.
#
# TAKEN AT THIS POINT ON PURPOSE: the manifest and the Assets are written after
# it, so the stage here holds bin, share and licenses and nothing a package
# needs that a plain directory does not.
#
# The name carries the candidate suffix but not the revision, which is exactly
# what gbasic-<v>-linux-x86_64.tar.gz does (it takes its version from
# src/main.c, so it never sees a +rev); only the MSIX is forced into four
# numbers. Directory inside, like the tarball, so extracting does not scatter
# files.
zip_name="gbasic-${pre}-windows-x64"
rm -f "$out/$zip_name.zip"
( cd "$out" && mv stage "$zip_name" \
  && zip -q -r "$zip_name.zip" "$zip_name" \
  && mv "$zip_name" stage ) || { echo "build-msix: could not make $out/$zip_name.zip" >&2; exit 1; }
printf 'built %s/%s.zip (%s bytes), the portable download -- no installer, no Store\n' \
    "$out" "$zip_name" "$(stat -c %s "$out/$zip_name.zip")"
fi

stage_win="$(cygpath -w "$stage")"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File packaging/msix/make-assets.ps1 \
    -OutDir "$stage_win\\Assets"

sign_mode="${MSIX_SIGN:-test}"
case "$sign_mode" in
    azure)
        . packaging/msix/release-signing.env
        publisher="$MSIX_PUBLISHER"
        dlib="${ARTIFACT_SIGNING_DLIB:-build/signing/client/bin/x64/Azure.CodeSigning.Dlib.dll}"
        if [ ! -f "$dlib" ]; then
            echo "build-msix: no signing client at $dlib -- run tools/fetch-signing-client.sh" >&2
            exit 1
        fi
        # Azure CLI credentials ONLY: of the client's ten ways to find a
        # credential, the rest either do not apply here or would sign as
        # whatever identity they happened to find first.
        meta="$out/artifact-signing.json"
        cat > "$meta" <<JSON
{
  "Endpoint": "$ARTIFACT_SIGNING_ENDPOINT",
  "CodeSigningAccountName": "$ARTIFACT_SIGNING_ACCOUNT",
  "CertificateProfileName": "$ARTIFACT_SIGNING_PROFILE",
  "ExcludeCredentials": [
    "EnvironmentCredential",
    "ManagedIdentityCredential",
    "WorkloadIdentityCredential",
    "SharedTokenCacheCredential",
    "VisualStudioCredential",
    "VisualStudioCodeCredential",
    "AzurePowerShellCredential",
    "AzureDeveloperCliCredential",
    "InteractiveBrowserCredential"
  ]
}
JSON
        ;;
    test)
        publisher="${MSIX_PUBLISHER:-CN=gBASIC Test Build}"
        if [ -z "${MSIX_PFX:-}" ]; then
            MSIX_PFX_PASSWORD="gbasic-test"
            powershell.exe -NoProfile -ExecutionPolicy Bypass -File packaging/msix/make-test-cert.ps1 \
                -OutDir "$(cygpath -w "$out")" -Subject "$publisher" -Password "$MSIX_PFX_PASSWORD" >/dev/null
            MSIX_PFX="$out/gbasic-test.pfx"
        fi
        ;;
    *)
        echo "build-msix: MSIX_SIGN must be test or azure, not '$sign_mode'" >&2
        exit 1
        ;;
esac

# One signing call for both modes. Azure signing is timestamped by Microsoft's
# own authority, so a signature outlives the short-lived certificate behind it.
sign_files() {
    if [ "$sign_mode" = azure ]; then
        "$signtool" sign /q /fd SHA256 /tr "http://timestamp.acs.microsoft.com" /td SHA256 \
            /dlib "$(cygpath -w "$dlib")" /dmdf "$(cygpath -w "$meta")" "$@"
    else
        "$signtool" sign /q /fd SHA256 /f "$(cygpath -w "$MSIX_PFX")" /p "$MSIX_PFX_PASSWORD" "$@"
    fi
}

template=packaging/msix/AppxManifest.xml.in
pkg="$out/gbasic-$version-x64.msix"
if [ "$package" = tools ]; then
    template=packaging/msix/BuildTools.xml.in
    pkg="$out/gbasic-build-tools-$version-x64.msix"
fi
sed -e "s|@IDENTITY_NAME@|${MSIX_IDENTITY_NAME:-gBASIC.gbasic}|" \
    -e "s|@MAIN_IDENTITY@|${MSIX_IDENTITY_NAME:-gBASIC.gbasic}|" \
    -e "s|@PUBLISHER@|$publisher|" \
    -e "s|@PUBLISHER_DISPLAY@|${MSIX_PUBLISHER_DISPLAY:-gBASIC}|" \
    -e "s|@VERSION@|$msix_version|" \
    "$template" > "$stage/AppxManifest.xml"
rm -f "$pkg"
# MSYS2 rewrites any argument that looks like a POSIX path -- including the
# SDK tools' own switches, /o /d /p -- before a native program sees it.
export MSYS2_ARG_CONV_EXCL='*'
if [ "$sign_mode" = azure ]; then
    # The exes too, for anywhere they travel without the package around them.
    if [ "$package" = main ]; then
        sign_files "$(cygpath -w "$stage/bin/gbasic.exe")" "$(cygpath -w "$stage/bin/gbasic-lsp.exe")"
    fi
fi
if ! "$makeappx" pack /o /d "$stage_win" /p "$(cygpath -w "$pkg")" > "$out/makeappx.log" 2>&1; then
    cat "$out/makeappx.log" >&2
    exit 1
fi
if ! sign_files "$(cygpath -w "$pkg")"; then
    # Measured: signtool REFUSES a package whose manifest Publisher is not the
    # certificate's subject, and says only "SignerSign() failed ... 0x8007000b"
    # / "An unexpected internal error". Name the likely cause.
    printf 'build-msix: signing the package failed. If signtool said 0x8007000b, the\n' >&2
    printf 'manifest Publisher is not the certificate subject. Publisher was:\n  %s\n' "$publisher" >&2
    exit 1
fi
unset MSYS2_ARG_CONV_EXCL

# What Windows will compare against the manifest is the certificate the
# signature actually carries, so ask the signed file rather than trusting the
# preview the portal showed.
got="$(powershell.exe -NoProfile -Command \
    "(Get-AuthenticodeSignature '$(cygpath -w "$pkg")').SignerCertificate.Subject" | tr -d '\r')"
if [ "$got" != "$publisher" ]; then
    printf 'build-msix: the package is signed by\n  %s\nbut the manifest says\n  %s\n' "$got" "$publisher" >&2
    exit 1
fi
if [ "$sign_mode" = azure ]; then
    status="$(powershell.exe -NoProfile -Command \
        "(Get-AuthenticodeSignature '$(cygpath -w "$pkg")').Status" | tr -d '\r')"
    if [ "$status" != "Valid" ]; then
        echo "build-msix: the release signature is not Valid ($status)" >&2
        exit 1
    fi
fi
printf 'built %s (%s bytes), signed (%s) by %s\n' "$pkg" "$(stat -c %s "$pkg")" "$sign_mode" "$publisher"
