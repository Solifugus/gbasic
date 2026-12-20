#!/usr/bin/env bash
# Stage gBASIC's BUILD TOOLS for Windows: what `gbasic --build` needs on a
# machine with nothing else installed (docs/aot_windows_design.md §8), the
# content of the optional MSIX package gBASIC.BuildTools. Run from an "MSYS2
# CLANG64" shell at the repository root, after `make`:
#
#   tools/build-msix-tools.sh        # stage into build/msix-tools/stage, then check it
#
# THE CONTENTS ARE WHAT A BUILD READS, not a list kept by hand: two programs
# (one plain, one opening a window) are built with clang's -H (every header)
# and lld's --reproduce (every file the link took), and each file read is
# staged at its place under /clang64, so the staged clang finds its resource
# directory and the mingw-w64 runtime beside itself exactly as /clang64's does.
# Beside them: clang.exe and ld.lld.exe with every DLL they load (LLVM's among
# them, which gbasic.exe's compiler opens too), clang's own headers whole, and
# gBASIC's runtime in lib\gbasic\.
#
# THE CHECK builds the same two programs with the staged tools ALONE: PATH is
# Windows' own folders and the stage's bin\, CC is unset, GBASIC_BUILD_TOOLS
# names the stage, and each program must run and print.
set -euo pipefail
cd "$(dirname "$0")/.."

case "${MSYSTEM:-}" in
    CLANG64) ;;
    *) echo "build-msix-tools: run this in an MSYS2 CLANG64 shell (MSYSTEM=${MSYSTEM:-unset})" >&2; exit 1 ;;
esac
prefix="$MINGW_PREFIX"

make >/dev/null
# NOT `[ -f ... ] ||`, WHICH ACCEPTED A STALE ONE (2026-12-19). The library was
# built on 2026-12-18 against a tree that HAD libcurl; the link line compiled
# into main.o came from a build on the 19th that had not. Because the file
# existed, make was never asked, and the traced build below failed with twenty
# undefined curl symbols referenced by eval-noqt.o -- a library and a link line
# from different build-switch states. make already knows whether it is stale
# (.buildswitch-stamp is a prerequisite), so let it decide.
make libgbasic-noqt.a >/dev/null
./gbasic.exe --modules | awk -F'\t' '$1 == "compile" { exit !($2 == "built") }' ||
    { echo "build-msix-tools: this gbasic.exe has no --build (LLVM)" >&2; exit 1; }

out=build/msix-tools
stage="$out/stage"
work="$out/work"
rm -rf "$stage" "$work"
mkdir -p "$stage/bin" "$stage/lib/gbasic" "$work"
work_m="$(cygpath -m "$PWD/$work")"

printf 'print "plain"\n' > "$work/plain.bas"
printf 'window w( title: "x" )\n    button b( text: "ok" )\nend window\nprint "window"\n' > "$work/gui.bas"

# --- what a build reads -------------------------------------------------------
: > "$work/read"
for p in plain gui; do
    CCC_OVERRIDE_OPTIONS="# +-Wl,--reproduce=$work_m/$p.tar +-H" \
        ./gbasic.exe --build "$work/$p.bas" -o "$work/$p" > "$work/$p.log" 2>&1 ||
        { cat "$work/$p.log" >&2; echo "build-msix-tools: the traced build of $p failed" >&2; exit 1; }
    grep -E '^\.+ ' "$work/$p.log" | sed -E 's/^\.+ //' >> "$work/read"
    # a member is <name>/<drive letter>/<path>: C/msys64/... is /c/msys64/...
    tar tf "$work/$p.tar" | grep -v '/$' | grep -vE '/(response|version)\.txt$' |
        sed -E 's#^[^/]+/##; s#^([A-Za-z])/#/\L\1/#' >> "$work/read"
done
# compared in Windows' form: the tar names /c/msys64/clang64/..., -H names
# C:/msys64/clang64/..., and MSYS2 calls both /clang64/...
root="$(cygpath -m "$prefix")"   # C:/msys64/clang64
staged=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    u="$(realpath -m "$(cygpath -u "$f")")"
    [ -f "$u" ] || continue
    w="$(cygpath -m "$u")"
    case "$w" in
        "$root"/*)
            rel="${w#"$root"/}"
            mkdir -p "$stage/$(dirname "$rel")"
            cp -n "$u" "$stage/$rel" ;;
        */libgbasic.a|*/libgbasic-noqt.a|*/gbasic-program.res.o)
            cp -n "$u" "$stage/lib/gbasic/" ;;
        */libcurl.a)
            cp -n "$u" "$stage/lib/libcurl.a" ;;
        "$(cygpath -m "$PWD/$work")"/*) continue ;;   # the programs' own objects
        *) echo "build-msix-tools: a build read $u, which is neither CLANG64's nor gBASIC's" >&2; exit 1 ;;
    esac
    staged=$((staged + 1))
done < <(sort -u "$work/read")
# the manifest a program links when it is beside the runtime (src/main.c)
[ -f gbasic-program.res.o ] && cp gbasic-program.res.o "$stage/lib/gbasic/"

# --- the tools, their DLLs, and clang's own headers -----------------------------
place_dlls() {   # FILE: each CLANG64 DLL it imports, into bin\, and theirs
    local dll
    for dll in $(objdump -p "$1" | sed -n 's/.*DLL Name: //p' | tr -d '\r'); do
        [ -f "$prefix/bin/$dll" ] || continue
        [ -f "$stage/bin/$dll" ] && continue
        cp "$prefix/bin/$dll" "$stage/bin/$dll"
        place_dlls "$prefix/bin/$dll"
    done
}
for t in clang.exe ld.lld.exe; do
    cp "$prefix/bin/$t" "$stage/bin/$t"
    place_dlls "$prefix/bin/$t"
done
# clang answers C:/msys64/clang64/lib/clang/22: placed as lib/clang/22
resource="$(cygpath -m "$(clang -print-resource-dir)")"
rel="${resource#"$root"/}"
case "$rel" in lib/clang/*) ;; *) echo "build-msix-tools: clang's resource directory $resource is not under $root" >&2; exit 1 ;; esac
mkdir -p "$stage/$rel"
cp -r "$resource/include" "$stage/$rel/"
llvm_dll="$(basename "$(ls "$prefix"/bin/libLLVM-*.dll | head -1)")"
[ -f "$stage/bin/$llvm_dll" ] || { echo "build-msix-tools: $llvm_dll is not among clang's DLLs" >&2; exit 1; }

echo "staged: $staged files a build read, $(ls "$stage/bin" | wc -l) in bin, $(du -sh "$stage" | cut -f1) in all"

# --- the check: the stage alone -------------------------------------------------
# gbasic.exe needs its own DLLs (Qt's) to start: those of the main package,
# placed beside a copy of it, as tools/build-msix.sh places them
run="$work/run"
mkdir -p "$run"
cp gbasic.exe "$run/"
sys="$(cygpath -u "$SYSTEMROOT")"
tools_m="$(cygpath -m "$PWD/$stage")"
copy_closure() {   # FILE DIR: what FILE imports from CLANG64, into DIR
    local dll
    for dll in $(objdump -p "$1" | sed -n 's/.*DLL Name: //p' | tr -d '\r'); do
        [ -f "$prefix/bin/$dll" ] || continue
        [ -f "$2/$dll" ] && continue
        cp "$prefix/bin/$dll" "$2/$dll"
        copy_closure "$prefix/bin/$dll" "$2"
    done
}
copy_closure gbasic.exe "$run"
plugins="$(cygpath -u "$(qtpaths6 --plugin-dir 2>/dev/null || true)")"
if [ -f "$plugins/platforms/qwindows.dll" ]; then
    mkdir -p "$run/platforms"; cp "$plugins/platforms/qwindows.dll" "$run/platforms/"
fi
fail=0
for p in plain gui; do
    rm -f "$work/${p}_check.exe"
    got="$(cd "$work" && env -u CC -u GBASIC_PATH GBASIC_BUILD_TOOLS="$tools_m" \
        PATH="$sys/System32:$sys" ./run/gbasic.exe --build "$p.bas" -o "${p}_check" 2>&1 &&
        env -u GBASIC_PATH PATH="$sys/System32:$sys" "./${p}_check.exe" 2>&1)" || true
    want=$([ $p = plain ] && echo plain || echo window)
    if [ "$(printf '%s' "$got" | tail -1 | tr -d '\r')" = "$want" ]; then
        echo "check $p: built with the staged tools alone, and it ran"
    else
        echo "check $p FAILED: $got" >&2
        fail=1
    fi
done
exit $fail
