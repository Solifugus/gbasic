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
#   scratch    where --build puts its scratch: the platform's temp directory
#              (TMPDIR, GetTempPathW), not a hardcoded /tmp. rc5's packaged
#              Windows build refused every --build with "no scratch
#              directory" because /tmp there means C:\tmp.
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
#   manifest   Windows: a built program carries src/program.manifest, so it reads
#              its strings as UTF-8 (a file named with a Greek pi), as gbasic.exe;
#              and a path with a space reaches the compiler whole.
#   licenses   `gbasic --licenses` holds the sections this build compiled in,
#              and every third-party library whose symbols are DEFINED in a
#              built executable (compiled in, so redistributed) is named there.
#   qt         Qt only when used (Matthew, 2026-12-09): a program that opens no
#              window is linked with libgbasic-noqt.a and imports no Qt, one
#              that declares one links the full runtime and does -- both
#              directions, so a link that always took one runtime fails;
#              on Windows the window program, built into a folder of its own,
#              opens its window with PATH only Windows' folders (Qt's DLLs and
#              plugins placed beside it by --build)
#   installed  `make install DESTDIR=...` (the default prefix, so nothing in
#              this tree is relinked), then --build by the installed gbasic.
#   valgrind   a built program under memcheck.
#
# (the parallel lane, the default: it writes only under its own temporary directory)
set -u
cd "$(dirname "$0")/.." || exit 1
make -s >/dev/null || { echo "FAIL build"; exit 1; }
# A PROGRAM THAT OPENS NO WINDOW LINKS libgbasic-noqt.a, which `all` does not
# make: made here, first, or every tier before qt links a stale one (on
# Windows a fix to the G-SQL client read as not working, 2026-12-09)
if ./gbasic --modules | awk -F'\t' '$1 == "ui" { exit !($2 == "built" && $3 ~ /Qt/) }'; then
    make -s libgbasic-noqt.a >/dev/null || { echo "FAIL build: libgbasic-noqt.a"; exit 1; }
fi
. tests/portable.sh
. tests/valgrind_tier.sh
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
root=$PWD
export GBASIC_PATH=stdlib
exe=""   # what the linker adds to a built program's name
case "$(uname -s)" in MINGW*|MSYS*) exe=.exe ;; esac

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

echo "--- TIER scratch ---"
# WHERE --build PUTS ITS SCRATCH -- rc5's clean-Windows finding, 2026-12-26.
# The directory came from a hardcoded "/tmp/gbasic-build-XXXXXX", and on
# Windows that path means C:\tmp, which an install has no reason to have: on a
# machine holding only the MSIX, EVERY `--build` refused with "no scratch
# directory". Linux always has /tmp and the build VM happened to have a C:\tmp,
# so nothing here or there could show it. The property asserted is the one that
# was missing -- the scratch directory is the PLATFORM's (gb_make_temp_dir:
# TMPDIR then /tmp on POSIX, GetTempPathW on Windows) -- and it is asserted
# BOTH WAYS, because the old code did not merely prefer /tmp, it never asked.
mkdir -p "$tmp/scratchroot"
if TMPDIR="$tmp/scratchroot" "$root/gbasic" --build tests/aot/top.bas -o "$tmp/scr_top" >"$tmp/scr.log" 2>&1; then
    pass "scratch: a build with TMPDIR set to a directory of its own succeeds"
else
    fail "scratch: TMPDIR set to a real directory refused the build: $(head -2 "$tmp/scr.log")"
fi
if TMPDIR="$tmp/scratchroot/missing" "$root/gbasic" --build tests/aot/top.bas -o "$tmp/scr_none" >"$tmp/scr2.log" 2>&1; then
    fail "scratch: TMPDIR pointing nowhere still BUILT, so the scratch directory is not the platform's"
elif grep -q "no scratch directory" "$tmp/scr2.log"; then
    pass "scratch: a TMPDIR that does not exist is refused by name, so the platform is what is asked"
else
    fail "scratch: refused, but not for the scratch directory: $(head -2 "$tmp/scr2.log")"
fi
if "$root/gbasic" --build tests/aot/top.bas -o "$tmp/scr_plain" >"$tmp/scr3.log" 2>&1 && [ -x "$tmp/scr_plain$exe" ]; then
    pass "scratch: CONTROL -- with no TMPDIR at all the default still builds"
else
    fail "scratch: no TMPDIR: $(head -2 "$tmp/scr3.log")"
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
want="$tmp/pfbin"
[ -n "$exe" ] && want=$(cygpath -m "$tmp/pfbin$exe")   # gBASIC's paths on Windows: C:/... with '/'
[ "$got" = "$want" ] && pass "program_file() in a built program is its executable" ||
    fail "program_file() in a built program: '$got', want '$want'"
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

echo "--- TIER pool ---"
# A BUILT PROGRAM'S WORKER POOL. `web.serve` with `workers: 2` spawns copies of
# the program, and it built the command as the INTERPRETER takes it --
# `--line-buffered <script> <args...>` -- while a built executable takes every
# argument as the program's (the args tier above). So the flag was not consumed
# and the executable was never line buffered: the worker's READY line sat in a
# block buffer until the supervisor gave up at its 10 s deadline, exit 1, on
# every build and every package, so `workers: 2` could not start at all (RC3
# finding 16). The flag and the script path ALSO arrived as program arguments,
# so a handler reading its own saw `["--line-buffered", "/tmp/.../serve.gbas",
# "north"]` instead of `["north"]` (finding 17). One cause, one tier.
#
# THE PORT IS CHOSEN HERE rather than announced, because a built supervisor's
# stdout is block-buffered like the interpreter's and `PORT n` would sit in the
# buffer while it serves -- which is a separate matter from whether the pool
# starts, and mixing the two is how this tier first measured nothing.
if command -v curl >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1; then
    cat >"$tmp/serve.gbas" <<'BAS'
server demo( port: 0, workers: 2 )
    get "/args"( req )
        return { body: encode(process.self().args) }
    end get
end server

program main( args )
    ' configure RETURNS the updated server; dropping it loses the port (2101)
    sv = web.configure(demo, { port: number(args[0]) })
    h = web.serve(sv)
end program
BAS
    pool_port=$(python3 -I -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')
    if ./gbasic --build "$tmp/serve.gbas" -o "$tmp/site" >/dev/null 2>"$tmp/build.err"; then
        # No override of any kind: that is the whole point of finding 16.
        ( cd "$tmp" && exec env -u GBASIC_LINE_BUFFERED ./site "$pool_port" north \
             >"$tmp/site.out" 2>"$tmp/site.err" ) &
        site_pid=$!
        body=""
        for _ in $(seq 1 80); do
            body=$(curl -sS --max-time 2 "http://127.0.0.1:$pool_port/args" 2>/dev/null) && [ -n "$body" ] && break
            kill -0 "$site_pid" 2>/dev/null || break
            sleep 0.25
        done
        if [ "$body" = "[\"$pool_port\",\"north\"]" ]; then
            pass "a built worker answers, seeing only the program's arguments: $body"
        else
            fail "pool: a worker answered <$body>, want [\"$pool_port\",\"north\"] ($(tail -2 "$tmp/site.err" 2>/dev/null))"
        fi
        # AND IT IS STILL UP: the failure was the supervisor exiting 1 at its
        # own readiness deadline, so a build that answered once and then died
        # would satisfy the check above alone.
        if kill -0 "$site_pid" 2>/dev/null; then
            pass "and the supervisor is still up, with nothing on stderr"
        else
            fail "pool: the supervisor exited: $(tail -3 "$tmp/site.err" 2>/dev/null)"
        fi
        if [ -s "$tmp/site.err" ]; then
            fail "pool: the supervisor wrote to stderr: $(tail -2 "$tmp/site.err")"
        fi
        kill -TERM "$site_pid" 2>/dev/null
        wait "$site_pid" 2>/dev/null
        # THE CONTROL: the same program under the INTERPRETER, which is the
        # arrangement that always worked -- without it the checks above are
        # satisfied by a pool that refuses every spelling.
        ctl_port=$(python3 -I -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')
        ( cd "$tmp" && exec "$root/gbasic" serve.gbas "$ctl_port" north \
             >"$tmp/int.out" 2>"$tmp/int.err" ) &
        int_pid=$!
        body=""
        for _ in $(seq 1 80); do
            body=$(curl -sS --max-time 2 "http://127.0.0.1:$ctl_port/args" 2>/dev/null) && [ -n "$body" ] && break
            kill -0 "$int_pid" 2>/dev/null || break
            sleep 0.25
        done
        if [ "$body" = "[\"$ctl_port\",\"north\"]" ]; then
            pass "CONTROL: the interpreter's pool answers the same"
        else
            fail "pool control: the interpreter answered <$body> ($(tail -2 "$tmp/int.err" 2>/dev/null))"
        fi
        kill -TERM "$int_pid" 2>/dev/null
        wait "$int_pid" 2>/dev/null
    else
        fail "pool: --build failed: $(tail -3 "$tmp/build.err")"
    fi
else
    printf '  SKIP pool (no curl or no python3: the built worker pool was NOT measured)\n'
fi

echo "--- TIER manifest ---"
if [ -n "$exe" ]; then
    # a built program reads its strings as UTF-8, as gbasic.exe does: without
    # the manifest gbasic-program.res.o carries, a file named with a Greek pi
    # was made as two Latin-1 characters (2026-12-09); the interpreter is the
    # control, and the name is read back by ls, not by the program
    mkdir -p "$tmp/u8i" "$tmp/u8b"
    for d in u8i u8b; do
        printf 'write("%s/\317\200.txt", "x")\n' "$(cygpath -m "$tmp/$d")" >"$tmp/$d.bas"
    done
    ./gbasic "$tmp/u8i.bas" >/dev/null 2>&1
    ./gbasic --build "$tmp/u8b.bas" -o "$tmp/u8b_prog" >/dev/null 2>&1 && "$tmp/u8b_prog$exe" >/dev/null 2>&1
    if [ "$(ls "$tmp/u8i")" = "$(printf '\317\200.txt')" ] && [ "$(ls "$tmp/u8b")" = "$(ls "$tmp/u8i")" ]; then
        pass "a built program names a file in UTF-8, as the interpreter does"
    else
        fail "manifest: the interpreter made '$(ls "$tmp/u8i")', the built program '$(ls "$tmp/u8b")'"
    fi
    # a SPACE in a path the compiler is given: _spawnvp joins arguments
    # unquoted, and the build tools installed under C:\Program Files reached
    # clang split in two (2026-12-10); the output's folder has one here
    mkdir -p "$tmp/a space"
    printf 'print "spaced"\n' >"$tmp/a space/s.bas"
    if ./gbasic --build "$tmp/a space/s.bas" -o "$tmp/a space/s" >"$tmp/space.err" 2>&1 &&
       [ "$("$tmp/a space/s$exe" 2>&1)" = spaced ]; then
        pass "a program and its output in a folder with a space in its name build and run"
    else
        fail "space: $(tail -2 "$tmp/space.err")"
    fi
else
    printf '  SKIP manifest (Windows only: elsewhere a program reads its strings as UTF-8 with no manifest)\n'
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
if [ -n "$exe" ]; then
    printf '  SKIP a built program imports no fmod (Windows: its C runtime is part of Windows, so no version of it is the question)\n'
elif command -v objdump >/dev/null 2>&1; then
    if objdump -T "$tmp/callbacks" | grep -qw 'fmod'; then
        fail "a built program imports fmod"
    else
        pass "a built program imports no fmod"
    fi
fi

echo "--- TIER licenses ---"
lic_gbasic=./gbasic
if [ -n "$exe" ]; then
    # Windows links its libraries INTO gbasic.exe and every built program, so
    # the claim is the package's: its gbasic.exe in bin\ beside licenses\
    # holding what tools/make-notices.sh wrote (as tools/build-msix.sh lays it out)
    if [ -f build/notices/THIRD-PARTY-NOTICES.txt ]; then
        mkdir -p "$tmp/pkg/bin" "$tmp/pkg/licenses"
        cp gbasic.exe "$tmp/pkg/bin/" && cp build/notices/THIRD-PARTY-NOTICES.txt "$tmp/pkg/licenses/"
        lic_gbasic="$tmp/pkg/bin/gbasic.exe"
    else
        printf '  SKIP the libraries a built program carries, named by --licenses (Windows: no build/notices/THIRD-PARTY-NOTICES.txt, which tools/make-notices.sh writes) -- NOT measured\n'
        lic_unmeasured=1
    fi
fi
"$lic_gbasic" --licenses >"$tmp/lic" 2>&1
want="gBASIC -- Apache License 2.0|NOTICE|Unicode data"
./gbasic --modules | awk -F'\t' '$1 == "xml" { exit !($2 == "built") }' && want="$want|KDE syntax-highlighting themes"
miss=""
IFS='|'; for s in $want; do grep -qx "$s" "$tmp/lic" || miss="$miss [$s]"; done; unset IFS
[ -z "$miss" ] && pass "--licenses holds every section this build compiled in" || fail "--licenses lacks:$miss"
if [ -z "${lic_unmeasured:-}" ] && command -v nm >/dev/null 2>&1; then
    nm --defined-only "$tmp/callbacks$exe" | awk '{print $NF}' | sort -u >"$tmp/defined"
    nm --undefined-only "$tmp/callbacks$exe" | awk '{print $NF}' | sed 's/@.*//' | sort -u >"$tmp/undefined"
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
    case "$(uname -s)" in
    MINGW*|MSYS*)
        # on Windows Qt's DLLs, the C++ runtime's and Qt's plugins are placed
        # beside a program that opens a window: it opens one with nothing on
        # PATH but Windows' own folders, so nothing is found anywhere else
        mkdir -p "$tmp/carry"
        printf 'window w( title: "x" )\n    button b( text: "ok" )\nend window\nui.open(w)\nui.close(w)\nprint "opened"\n' >"$tmp/carry.bas"
        ./gbasic --build "$tmp/carry.bas" -o "$tmp/carry/carry" >/dev/null 2>"$tmp/carry.err"
        sys=$(cygpath -u "$SYSTEMROOT")
        got=$(cd "$tmp" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH PATH="$sys/System32:$sys" ./carry/carry.exe 2>"$tmp/carry.run.err")
        if [ "$got" = opened ] && [ -f "$tmp/carry/platforms/qwindows.dll" ] && ! grep -q "placed beside" "$tmp/plain.err"; then
            pass "on Windows a window program opens one with only what was placed beside it ($(ls "$tmp/carry" | grep -ci '\.dll$') DLLs, $(grep -o 'placed beside it [0-9]*' "$tmp/carry.err"))"
        else
            fail "carry: '$got' $(head -c 300 "$tmp/carry.run.err") / $(tail -2 "$tmp/carry.err")"
        fi
        ;;
    esac
else
    printf '  SKIP qt (this gbasic has no Qt, so every program links without it -- NOT measured)\n'
fi

echo "--- TIER installed ---"
if make -s install DESTDIR="$tmp/inst" >/dev/null 2>"$tmp/inst.err"; then
    gb=$(find "$tmp/inst" -path "*/bin/gbasic$exe" -type f | head -1)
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
