#!/usr/bin/env bash
# Ahead-of-time compiling (docs/aot_design.md; Matthew's rulings 2026-12-05):
# `gbasic --build FILE [-o OUT]` writes an executable carrying the program's
# text, every library it loads, and each reachable body compiled at build
# time, linked with this gbasic's runtime (libgbasic.a) by the system's C
# compiler. A built program must answer exactly as `gbasic FILE` does, and
# under GBASIC_AOT_STRICT=1 a body it would run interpreted ends it (status
# 70), so no tier here can pass on a fallback.
#
# Tiers:
#   built      `--modules` has a `compile` row; without LLVM, --build refuses
#              with a sentence and the rest skips.
#   same       each fixture interpreted and built, run strictly: stdout,
#              stderr and status identical. tests/aot/top.bas (the top level,
#              no program block), callbacks.bas (functions handed across two
#              libraries, a root function named as a library's), selected.bas
#              (targets chosen at run time: a conditional, a list, a returned
#              function, a method, bound, a record's field), the compiler's
#              own fixtures (tests/jit), rules (tests/rules_test.bas: rules
#              evaluated from compiled callers) and an actor
#              (tests/inbox_receive.bas: spawn runs the executable again).
#   strict     the control: a body left out of the build on purpose
#              (GBASIC_AOT_TEST_OMIT) ends a strict run naming it, and a run
#              without strict still answers the same.
#   gsql       G-SQL from compiled callers (tests/gsql/blocks_test.bas, in an
#              empty directory; the owner is the executable started again).
#   carried    built from a copy whose directory is then deleted, run from
#              elsewhere with GBASIC_PATH unset: the program's libraries come
#              from the executable.
#   data       a library's data directory (X/ beside X.bas) travels with
#              it: web's Swagger UI served by a built server whose stdlib
#              copy was deleted, byte for byte.
#   here       here() is the directory of the file a call is written in: the
#              root's, a library's (also when another library calls it back,
#              and in a method it declares), interpreted and built, from
#              another working directory, and built again once the library
#              and its data are deleted; a program's own `here` still wins.
#   args       every argument is the program's, `--actor` and `--gsql-owner`
#              included; GBASIC_JSON_DIAGNOSTICS gives a raise as JSON.
#   glibc      gb_fmod is libm's fmod bit for bit (tests/aot/fmod_oracle.c),
#              nothing calls fmod, and a built program imports none: glibc
#              2.38's new fmod version was the one symbol a 24.04-linked
#              program needed beyond a 22.04-compiled runtime's.
#   licenses   `gbasic --licenses` holds the sections this build compiled in,
#              and every third-party library whose symbols are DEFINED in a
#              built executable (compiled in, so redistributed) is named there.
#   qt         Qt only when used (Matthew, 2026-12-09): a program that opens no
#              window is linked with libgbasic-noqt.a and imports no Qt, one
#              that declares one links the full runtime and does -- both
#              directions, so a link that always took one runtime fails
#   installed  `make install DESTDIR=...` (the default prefix, so nothing in
#              this tree is relinked), then --build by the installed gbasic.
#   valgrind   a built program under memcheck.
#
# (the parallel lane, the default: it writes only under its own temporary directory)
set -u
cd "$(dirname "$0")/.." || exit 1
make -s >/dev/null || { echo "FAIL build"; exit 1; }
. tests/portable.sh
. tests/valgrind_tier.sh
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
root=$PWD
export GBASIC_PATH=stdlib

echo "--- TIER built ---"
row=$(./gbasic --modules | awk -F'\t' '$1 == "compile" { print $2 }')
case "$row" in
    built) pass "--modules: compile built" ;;
    "left out")
        ./gbasic --build tests/aot/top.bas -o "$tmp/top" >/dev/null 2>"$tmp/err"
        if [ $? != 0 ] && grep -q 'not built: --build needs LLVM 18 or later, and this gbasic was built without it (a prebuilt download is)' "$tmp/err" && grep -q 'install.sh' "$tmp/err"; then
            pass "a build without LLVM refuses --build, saying why"
        else
            fail "a build without LLVM: --build said: $(head -2 "$tmp/err")"
        fi
        printf 'SKIP same, strict, gsql, carried, args, licenses, installed, valgrind: this build has no LLVM\n'
        [ "$status" = 0 ] && echo "PASS tests/run_aot.sh" || echo "FAIL tests/run_aot.sh"
        exit $status ;;
    *) fail "--modules has no compile row (got '${row}')" ;;
esac

# same FILE [DIR]: interpreted and built, from DIR (default the tree's root)
same() {
    local f=$1 dir=${2:-$root} b
    b=$(basename "$f" .bas)
    if ! ./gbasic --build "$f" -o "$tmp/$b" >"$tmp/$b.build" 2>&1; then
        fail "$f: not built: $(tail -2 "$tmp/$b.build")"
        return
    fi
    (cd "$dir" && GBASIC_COMPILE=0 timeout 120 "$root/gbasic" "$f" >"$tmp/$b.iout" 2>"$tmp/$b.ierr" </dev/null; echo $? >"$tmp/$b.irc")
    (cd "$dir" && GBASIC_AOT_STRICT=1 timeout 120 "$tmp/$b" >"$tmp/$b.aout" 2>"$tmp/$b.aerr" </dev/null; echo $? >"$tmp/$b.arc")
    if cmp -s "$tmp/$b.iout" "$tmp/$b.aout" && cmp -s "$tmp/$b.ierr" "$tmp/$b.aerr" &&
       cmp -s "$tmp/$b.irc" "$tmp/$b.arc"; then
        pass "$f: built strictly, the interpreter's stdout, stderr and status $(cat "$tmp/$b.arc") ($(sed -n 's/^built [^:]*: \([0-9]* of [0-9]*\) bodies.*/\1 bodies/p' "$tmp/$b.build"))"
    else
        fail "$f: status $(cat "$tmp/$b.arc") against $(cat "$tmp/$b.irc"); $(diff "$tmp/$b.iout" "$tmp/$b.aout" | head -4) $(diff "$tmp/$b.ierr" "$tmp/$b.aerr" | head -4)"
    fi
}

echo "--- TIER same ---"
for f in tests/aot/top.bas tests/aot/callbacks.bas tests/aot/selected.bas \
         tests/jit/flow.bas tests/jit/held.bas tests/jit/calls.bas tests/jit/loops.bas \
         tests/jit/values.bas tests/jit/top.bas tests/rules_test.bas tests/inbox_receive.bas; do
    case "$f" in
        tests/aot/*) same "$f" ;;
        tests/jit/*) same "$f" ;;
        *) same "$f" ;;
    esac
done
# the fixtures must have run: a fixture that stops early is the same both ways
grep -q '^qualified value: 49$' "$tmp/callbacks.aout" &&
    grep -q '^from a record: 2 10$' "$tmp/selected.aout" &&
    grep -q '^checks: 146$' "$tmp/rules_test.aout" &&
    grep -q '^receive still blocks and still returns$' "$tmp/inbox_receive.aout" &&
    pass "the fixtures ran to their last lines" ||
    fail "a fixture stopped short: $(tail -1 "$tmp/callbacks.aout") / $(tail -1 "$tmp/selected.aout") / $(tail -1 "$tmp/rules_test.aout")"

echo "--- TIER strict ---"
if GBASIC_AOT_TEST_OMIT=add_one ./gbasic --build tests/aot/selected.bas -o "$tmp/omit" >/dev/null 2>&1; then
    GBASIC_AOT_STRICT=1 timeout 60 "$tmp/omit" >"$tmp/omit.out" 2>"$tmp/omit.err" </dev/null; rc=$?
    if [ "$rc" = 70 ] && grep -q '^aot: add_one (line [0-9]*) has no compiled code and would run interpreted$' "$tmp/omit.err"; then
        pass "CONTROL: a body left out ends a strict run (status 70, naming add_one)"
    else
        fail "CONTROL: a body left out: status $rc, $(head -2 "$tmp/omit.err")"
    fi
    timeout 60 "$tmp/omit" >"$tmp/omit2.out" 2>/dev/null </dev/null
    if cmp -s "$tmp/omit2.out" "$tmp/selected.iout"; then
        pass "without strict, the same program answers as the interpreter (the body interpreted)"
    else
        fail "without strict: $(diff "$tmp/selected.iout" "$tmp/omit2.out" | head -4)"
    fi
else
    fail "CONTROL: the omitting build failed"
fi

echo "--- TIER gsql ---"
if ./gbasic --modules | awk -F'\t' '$1 == "gsql" { exit !($2 == "built") }'; then
    mkdir -p "$tmp/g1" "$tmp/g2"
    ./gbasic --build tests/gsql/blocks_test.bas -o "$tmp/blocks" >/dev/null 2>"$tmp/blocks.build" ||
        fail "blocks_test not built: $(tail -2 "$tmp/blocks.build")"
    (cd "$tmp/g1" && GBASIC_COMPILE=0 GBASIC_PATH="$root/stdlib" timeout 120 "$root/gbasic" "$root/tests/gsql/blocks_test.bas" >../g.i 2>&1 </dev/null; echo "status $?" >>../g.i)
    (cd "$tmp/g2" && GBASIC_AOT_STRICT=1 timeout 120 "$tmp/blocks" >../g.a 2>&1 </dev/null; echo "status $?" >>../g.a)
    # the interpreted run names the file by the path it was given; the built
    # one by the build's, so each message's path is put aside
    sed "s#$root/##g" "$tmp/g.i" >"$tmp/g.i2"
    if cmp -s "$tmp/g.i2" "$tmp/g.a" && grep -q '^status 0$' "$tmp/g.a"; then
        pass "G-SQL blocks from compiled callers: the interpreter's answers, the owner the executable again"
    else
        fail "gsql: $(diff "$tmp/g.i2" "$tmp/g.a" | head -6)"
    fi
else
    printf '  SKIP gsql: this build has no G-SQL -- G-SQL from compiled callers was NOT measured\n'
fi

echo "--- TIER carried ---"
mkdir -p "$tmp/src" "$tmp/run"
cp tests/aot/callbacks.bas tests/aot/cblib.bas tests/aot/cbtwo.bas "$tmp/src/"
(cd "$tmp/src" && "$root/gbasic" --build callbacks.bas -o "$tmp/carried" >/dev/null 2>&1)
rm -rf "$tmp/src"
(cd "$tmp/run" && env -u GBASIC_PATH GBASIC_AOT_STRICT=1 timeout 60 "$tmp/carried" >"$tmp/carried.out" 2>/dev/null </dev/null)
if [ -s "$tmp/carried.out" ] && cmp -s "$tmp/carried.out" "$tmp/callbacks.iout"; then
    pass "its sources deleted and GBASIC_PATH unset, the program runs from what it carries"
else
    fail "carried: $(diff "$tmp/callbacks.iout" "$tmp/carried.out" | head -4)"
fi

echo "--- TIER data ---"
# a library's data directory travels with it: web's Swagger UI, read when a
# server starts, from a stdlib copy deleted before the program runs
if command -v curl >/dev/null 2>&1 && ./gbasic --modules | awk -F'\t' '$1 == "webserver" { exit !($2 == "built") }'; then
    cp -r stdlib "$tmp/stdcopy"
    GBASIC_PATH="$tmp/stdcopy" ./gbasic --build tests/web_swagger/branded.bas -o "$tmp/branded" >/dev/null 2>&1
    rm -rf "$tmp/stdcopy"
    (cd "$tmp/run" && env -u GBASIC_PATH GBASIC_LINE_BUFFERED=1 timeout 30 "$tmp/branded" >"$tmp/branded.out" 2>&1 </dev/null &)
    port=""
    for _ in $(seq 1 50); do
        port=$(sed -n 's/^PORT //p' "$tmp/branded.out")
        [ -n "$port" ] && break
        sleep 0.2
    done
    if [ -z "$port" ]; then
        fail "data: the built server said no port (GBASIC_LINE_BUFFERED=1): $(head -3 "$tmp/branded.out")"
    else
        bundle=$(curl -s "http://127.0.0.1:$port/api/docs" | grep -o '/api/docs/[0-9.]*/swagger-ui-bundle.js')
        curl -s -o "$tmp/bundle.js" "http://127.0.0.1:$port$bundle"
        if [ -n "$bundle" ] && cmp -s "$tmp/bundle.js" stdlib/web/swagger-ui/swagger-ui-bundle.js; then
            pass "data: web's Swagger UI served from the executable, its stdlib deleted, byte for byte (and GBASIC_LINE_BUFFERED streamed the port)"
        else
            fail "data: the bundle at '$bundle' was not Swagger UI's ($(wc -c <"$tmp/bundle.js") bytes)"
        fi
    fi
else
    printf '  SKIP data: needs curl and the webserver module -- a library'"'"'s data travelling was NOT measured\n'
fi

echo "--- TIER here ---"
# here() (Matthew, 2026-12-06): the directory of the file a call is written
# in, a library's own even when another library calls it back; the same
# fixture interpreted and built, from another working directory, and the
# built copy again once the library and its data directory are deleted
mkdir -p "$tmp/hrun"
cp -r tests/aot/here "$tmp/h"
(cd "$tmp/h" && "$root/gbasic" --build main.bas -o "$tmp/hbin" >/dev/null 2>"$tmp/h.build") ||
    fail "here: not built: $(tail -2 "$tmp/h.build")"
(cd "$tmp/hrun" && GBASIC_COMPILE=0 timeout 60 "$root/gbasic" "$tmp/h/main.bas" >"$tmp/h.i" 2>&1 </dev/null; echo "status $?" >>"$tmp/h.i")
(cd "$tmp/hrun" && GBASIC_AOT_STRICT=1 timeout 60 "$tmp/hbin" >"$tmp/h.a1" 2>&1 </dev/null; echo "status $?" >>"$tmp/h.a1")
rm -rf "$tmp/h/lib"
(cd "$tmp/hrun" && GBASIC_AOT_STRICT=1 timeout 60 "$tmp/hbin" >"$tmp/h.a2" 2>&1 </dev/null; echo "status $?" >>"$tmp/h.a2")
want="the program's own: h h
the library's: lib
its data: hello from the library's own data
deeper data: two levels down
a callback: lib
the root's, called back: h
a method it declared: lib
status 0"
if [ "$(cat "$tmp/h.i")" = "$want" ]; then
    pass "here: interpreted from another directory, every call the right file's (worked by hand)"
else
    fail "here interpreted: $(diff <(printf '%s\n' "$want") "$tmp/h.i" | head -6)"
fi
if cmp -s "$tmp/h.i" "$tmp/h.a1" && cmp -s "$tmp/h.i" "$tmp/h.a2"; then
    pass "here: built, the same from another directory, and again with lib/ and its data deleted"
else
    fail "here built: $(diff "$tmp/h.i" "$tmp/h.a1" | head -4) / after deleting: $(diff "$tmp/h.i" "$tmp/h.a2" | head -4)"
fi
for f in shadow shadow_var; do
    same "tests/aot/here/$f.bas"
done
# program_file() in a built program is the executable: what ships beside it
printf 'print program_file()\n' >"$tmp/pf.bas"
./gbasic --build "$tmp/pf.bas" -o "$tmp/pfbin" >/dev/null 2>&1
got=$(cd "$tmp/hrun" && timeout 30 "$tmp/pfbin" </dev/null)
[ "$got" = "$tmp/pfbin" ] && pass "program_file() in a built program is its executable" ||
    fail "program_file() in a built program: '$got', want '$tmp/pfbin'"
grep -q "^the program's own here$" "$tmp/shadow.aout" && grep -q "^a variable's function$" "$tmp/shadow_var.aout" &&
    pass "here: a program's own function or variable named here still wins" ||
    fail "here: the program's own here did not win: $(cat "$tmp/shadow.aout" "$tmp/shadow_var.aout")"

echo "--- TIER args ---"
printf 'program main(args)\n    print args\n    x = 1 / 0\nend program\n' >"$tmp/args.bas"
./gbasic --build "$tmp/args.bas" -o "$tmp/args" >/dev/null 2>&1
got=$(timeout 30 "$tmp/args" --actor x --gsql-owner --line-buffered 2>/dev/null </dev/null)
if [ "$got" = '["--actor","x","--gsql-owner","--line-buffered"]' ]; then
    pass "every argument is the program's: $got"
else
    fail "args: got $got"
fi
GBASIC_JSON_DIAGNOSTICS=1 timeout 30 "$tmp/args" >/dev/null 2>"$tmp/json.err" </dev/null
if python3 -I -c 'import json,sys; d=json.loads(open(sys.argv[1]).read().splitlines()[-1]); sys.exit(0 if "message" in d else 1)' "$tmp/json.err" 2>/dev/null; then
    pass "GBASIC_JSON_DIAGNOSTICS=1: the raise is a JSON line"
elif ! command -v python3 >/dev/null 2>&1; then
    printf '  SKIP json: no python3\n'
else
    fail "GBASIC_JSON_DIAGNOSTICS=1 gave: $(head -2 "$tmp/json.err")"
fi

echo "--- TIER glibc ---"
# glibc 2.38 versioned fmod anew, and an unversioned reference binds to the
# linking machine's newest: a program built on 24.04 needed GLIBC_2.38 for
# that one symbol even with a runtime compiled on 22.04 (docs/aot_design.md
# §6), so the runtime calls gb_fmod (remainder() underneath) instead
if ${CC:-cc} -O1 -Iinclude -o "$tmp/fmod_oracle" tests/aot/fmod_oracle.c -lm 2>"$tmp/fmod.cc"; then
    got=$("$tmp/fmod_oracle")
    case "$got" in
        *" 0 differ") pass "gb_fmod is libm's fmod bit for bit: $got" ;;
        *) fail "gb_fmod differs from fmod: $got" ;;
    esac
else
    fail "the fmod oracle did not build: $(head -2 "$tmp/fmod.cc")"
fi
calls=$(grep -rn '\bfmod[[:space:]]*(' src include --include=*.c --include=*.h --include=*.cpp |
        grep -v '^include/gb_fmod.h:' | grep -vE '^[^:]+:[0-9]+:[[:space:]]*(\*|/\*|//)' || true)
[ -z "$calls" ] && pass "no source calls libm's fmod" || fail "fmod called: $calls"
if command -v objdump >/dev/null 2>&1; then
    if objdump -T "$tmp/callbacks" | grep -qw 'fmod'; then
        fail "a built program imports fmod"
    else
        pass "a built program imports no fmod"
    fi
fi

echo "--- TIER licenses ---"
./gbasic --licenses >"$tmp/lic" 2>&1
want="gBASIC -- Apache License 2.0|NOTICE|Unicode data"
./gbasic --modules | awk -F'\t' '$1 == "xml" { exit !($2 == "built") }' && want="$want|KDE syntax-highlighting themes"
miss=""
IFS='|'; for s in $want; do grep -qx "$s" "$tmp/lic" || miss="$miss [$s]"; done; unset IFS
[ -z "$miss" ] && pass "--licenses holds every section this build compiled in" || fail "--licenses lacks:$miss"
if command -v nm >/dev/null 2>&1; then
    nm --defined-only "$tmp/callbacks" | awk '{print $NF}' | sort -u >"$tmp/defined"
    nm --undefined-only "$tmp/callbacks" | awk '{print $NF}' | sed 's/@.*//' | sort -u >"$tmp/undefined"
    carried_libs=0 checked=0
    # a symbol each library's code defines, and the word its notice names it by
    for probe in "xmlCtxtReadMemory libxml2" "inflate zlib" "sqlite3_prepare_v2 SQLite" \
                 "pcre2_compile_8 PCRE2" "yescrypt_kdf yescrypt" "PQconnectdb PostgreSQL"; do
        set -- $probe
        if grep -qx "$1" "$tmp/defined"; then
            carried_libs=$((carried_libs + 1))
            grep -qi "$2" "$tmp/lic" || fail "$2 is compiled INTO a built program ($1 defined) and --licenses does not name it"
        fi
        grep -qx "$1" "$tmp/defined" || grep -qx "$1" "$tmp/undefined" && checked=$((checked + 1))
    done
    [ "$checked" -ge 2 ] || fail "the probes found too few of the libraries at all ($checked): the check is vacuous"
    pass "a built program: $carried_libs third-party libraries compiled in, each named by --licenses; $checked probes seen"
else
    printf '  SKIP the symbol check: no nm\n'
fi

echo "--- TIER qt ---"
if ./gbasic --modules | awk -F'\t' '$1 == "ui" { exit !($2 == "built" && $3 ~ /Qt/) }'; then
    make -s libgbasic-noqt.a >/dev/null 2>"$tmp/noqt.err" || fail "make libgbasic-noqt.a: $(head -2 "$tmp/noqt.err")"
    printf 'print "plain"\n' >"$tmp/plain.bas"
    printf 'window w( title: "x" )\n    button b( text: "ok" )\nend window\nprint ui.can_display() or true\n' >"$tmp/gui.bas"
    imports() {   # the shared libraries a built program names, one a line
        if command -v ldd >/dev/null 2>&1 && ! ldd "$1" 2>&1 | grep -q "not a dynamic"; then ldd "$1" | awk '{print $1}'
        else objdump -p "$1" | sed -n 's/.*DLL Name: //p'; fi
    }
    for f in plain gui; do
        GBASIC_AOT_DEBUG=1 ./gbasic --build "$tmp/$f.bas" -o "$tmp/$f" >/dev/null 2>"$tmp/$f.err"
        imports "$tmp/$f" >"$tmp/$f.libs" 2>/dev/null
    done
    if grep -q "libgbasic-noqt.a" "$tmp/plain.err" && ! grep -qi "qt6" "$tmp/plain.libs" &&
       [ "$("$tmp/plain" 2>&1)" = plain ] &&
       grep -q "/libgbasic.a" "$tmp/gui.err" && grep -qi "qt6" "$tmp/gui.libs" && [ -x "$tmp/gui" ]; then
        pass "a program that opens no window links no Qt ($(wc -l < "$tmp/plain.libs") libraries); one that declares a window links Qt's"
    else
        fail "qt: plain $(grep -o 'linked with .*' "$tmp/plain.err") Qt $(grep -ci qt6 "$tmp/plain.libs"); gui $(grep -o 'linked with .*' "$tmp/gui.err") Qt $(grep -ci qt6 "$tmp/gui.libs")"
    fi
else
    printf '  SKIP qt (this gbasic has no Qt, so every program links without it -- NOT measured)\n'
fi

echo "--- TIER installed ---"
if make -s install DESTDIR="$tmp/inst" >/dev/null 2>"$tmp/inst.err"; then
    gb=$(find "$tmp/inst" -path '*/bin/gbasic' -type f | head -1)
    (cd "$tmp" && env -u GBASIC_PATH "$gb" --build "$root/tests/aot/selected.bas" -o "$tmp/inst_sel" >/dev/null 2>"$tmp/inst_build.err")
    (cd "$root" && env -u GBASIC_PATH GBASIC_AOT_STRICT=1 timeout 60 "$tmp/inst_sel" >"$tmp/inst_sel.out" 2>/dev/null </dev/null)
    if cmp -s "$tmp/inst_sel.out" "$tmp/selected.iout"; then
        pass "installed with DESTDIR, the installed gbasic builds a program that answers the same"
    else
        fail "installed: $(head -2 "$tmp/inst_build.err") $(diff "$tmp/selected.iout" "$tmp/inst_sel.out" | head -3)"
    fi
else
    fail "make install DESTDIR failed: $(head -3 "$tmp/inst.err")"
fi

echo "--- TIER valgrind ---"
if vg_available; then
    (cd tests/aot && vg_run "$tmp/callbacks" >/dev/null 2>"$tmp/vg.err" </dev/null); vgst=$?
    if [ "$vgst" = "$VG_EXIT" ]; then
        sed 's/^/  /' "$tmp/vg.err" | tail -30; fail "valgrind: a built program"
    else
        pass "valgrind: callbacks built (no definite leak or invalid access)"
    fi
else
    printf 'SKIP valgrind (unavailable)\n'
fi

[ "$status" = 0 ] && echo "PASS tests/run_aot.sh" || echo "FAIL tests/run_aot.sh"
exit $status
