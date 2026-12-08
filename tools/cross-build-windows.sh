#!/usr/bin/env bash
# WHAT WOULD A WINDOWS BUILD COST? -- measured, not estimated.
#
#   ./tools/cross-build-windows.sh           report the surface
#   ./tools/cross-build-windows.sh --ratchet fail if it got WORSE
#   CROSS_LOG=FILE ./tools/cross-build-windows.sh   keep the compiler's log
#
# Needs mingw-w64: `sudo apt install gcc-mingw-w64-x86-64`. Skips with a reason
# when it is absent, and says what is NOT being measured rather than printing
# nothing -- a silent skip reads exactly like a pass.
#
# THIS IS A PROBE, NOT A BUILD. It cannot produce a usable gbasic.exe and must
# not look as though it could:
#
#   * The shim headers below are WRITTEN INTO A TEMP DIRECTORY BY THIS SCRIPT
#     and thrown away. Some are honest (poll.h really is WSAPoll; sys/socket.h
#     really is winsock2), and some ARE LIES kept deliberately -- termios.h is
#     empty and regex.h is an API-shaped stub that does nothing. Committing
#     those to include/ would let somebody build a binary that COMPILES AND DOES
#     NOT WORK, which is the single worst artifact this port could produce.
#   * IT COMPILES. IT DOES NOT LINK, AND IT SAYS NOTHING ABOUT RUNNING.
#
# THE BIGGEST COST IS INVISIBLE TO THIS SCRIPT AND IS STATED IN ITS OUTPUT: on
# Windows A SOCKET IS NOT A FILE DESCRIPTOR. `read`/`write`/`close` on a socket
# fail at RUNTIME while compiling perfectly happily, and this tree does that in
# ~37 places. A falling error count here does not mean the port is closer if
# that seam has not moved.
#
# WHY A RATCHET rather than a pass/fail gate: the port is not done, so "does it
# compile" can only answer no for a long time. A number that may not RISE turns
# an unfinished port into something a gate can hold -- the same shape as a
# negative control.
set -uo pipefail
cd "$(dirname "$0")/.."

BASELINE_FILE="$PWD/tools/cross-build-windows.baseline"
CC_WIN="${CC_WIN:-x86_64-w64-mingw32-gcc}"

if ! command -v "$CC_WIN" >/dev/null 2>&1; then
    echo "SKIP cross-build-windows: $CC_WIN not installed"
    echo "     (sudo apt install gcc-mingw-w64-x86-64) -- the Windows surface is NOT measured"
    exit 0
fi

# A COUNT IS A FACT ABOUT A COMPILER, not only about the source. Measured
# 2026-10-02 on one tree: Ubuntu's mingw gcc 13 (MSVCRT) reports 82 errors and
# MSYS2's gcc 16 (UCRT) 123 -- gcc 14 made implicit declarations and pointer
# mismatches ERRORS by default (43 of them), and UCRT takes %z where MSVCRT
# does not (18 warnings vs 0). So the baseline records the toolchain it was
# measured with, and a different toolchain is refused rather than compared.
# Major version only: a minor update does not change which diagnostics are
# errors, a major one demonstrably can.
crt=$(printf '#include <_mingw.h>\n#ifdef _UCRT\nucrt\n#else\nmsvcrt\n#endif\n' \
      | "$CC_WIN" -E -P -x c - 2>/dev/null | tail -n 1)
toolchain="gcc$("$CC_WIN" -dumpversion | cut -d. -f1) $("$CC_WIN" -dumpmachine) ${crt:-unknown-crt}"

shim="$(mktemp -d)"
trap 'rm -rf "$shim"' EXIT
mkdir -p "$shim/sys" "$shim/arpa" "$shim/netinet"

# Honest shims: these are what a real port would use.
printf '#pragma once\n#include <winsock2.h>\n#define poll WSAPoll\n'          > "$shim/poll.h"
printf '#pragma once\n#include <winsock2.h>\n#include <ws2tcpip.h>\n'         > "$shim/sys/socket.h"
printf '#pragma once\n#include <winsock2.h>\n#include <ws2tcpip.h>\n'         > "$shim/netinet/in.h"
printf '#pragma once\n#include <ws2tcpip.h>\n'                                > "$shim/arpa/inet.h"
printf '#pragma once\n#include <winsock2.h>\n#include <ws2tcpip.h>\n'         > "$shim/netinet/tcp.h"
# Deliberate lies, so the compiler gets past them and shows what is BEHIND them.
for lie in termios.h netdb.h sys/wait.h sys/select.h sys/ioctl.h sys/file.h sys/un.h; do
    printf '#pragma once\n/* PROBE STUB -- empty on purpose. A real port replaces this. */\n' > "$shim/$lie"
done
cat > "$shim/regex.h" <<'EOF'
#pragma once
/* PROBE STUB: API-shaped so eval.c compiles. It does NOT implement anything.
   A real port bundles an ERE engine -- Windows has no POSIX regex. */
#include <stddef.h>
typedef struct { size_t re_nsub; void *opaque; } regex_t;
typedef long regoff_t;
typedef struct { regoff_t rm_so, rm_eo; } regmatch_t;
#define REG_EXTENDED 1
#define REG_ICASE    2
#define REG_NEWLINE  4
#define REG_NOSUB    8
#define REG_NOTBOL  16
#define REG_NOTEOL  32
#define REG_NOMATCH  1
int regcomp(regex_t *, const char *, int);
int regexec(const regex_t *, const char *, size_t, regmatch_t *, int);
size_t regerror(int, const regex_t *, char *, size_t);
void regfree(regex_t *);
EOF
# PCRE2 (the regex engine since 2026-11-03) is a real dependency of the
# Windows build too (MSYS2 ships it). A cross toolchain without it stops eval.c
# at line 20, so the HOST's pcre2.h is borrowed when there is one: it is
# declarations only and portable C, and this probe compiles without linking.
if [ ! -f "$($CC_WIN -print-sysroot 2>/dev/null)/include/pcre2.h" ] && [ -f /usr/include/pcre2.h ] &&
   ! printf '#include <pcre2.h>\n' | $CC_WIN -DPCRE2_CODE_UNIT_WIDTH=8 -E -x c - >/dev/null 2>&1; then
    cp /usr/include/pcre2.h "$shim/pcre2.h"
fi

log="$(mktemp)"
# IN A COPY OF THE TREE, NEVER THE TREE (2026-12-08): this ran `make` with
# mingw in the checkout and its scrub deleted src/*.o, ./gbasic and
# libgbasic.a -- run during a gate, it pulled the binary out from under the
# suites. The copy is the tracked files and any new ones not ignored, as they
# stand now, so uncommitted work is measured too; it goes with the shims.
mkdir -p "$shim/tree"
git ls-files -co --exclude-standard -z | tar --null -cf - -T - | tar -xf - -C "$shim/tree"
cd "$shim/tree"
# CLEAN WITHOUT `make clean`, for three measured reasons (2026-10-02):
#   * `make clean` without PLATFORM_OBJ removes platform_posix.o and LEAVES
#     platform_win32.o, so every run left one Windows object behind -- which
#     a later run with no working make then counted as "compiled";
#   * with make absent, `make clean` does nothing at all;
#   * it deletes src/parser.tab.c/.h, which are COMMITTED, so every run left
#     the checkout showing two deleted files. They are kept aside and put back.
mkdir -p "$shim/keep"
for f in src/parser.tab.c src/parser.tab.h; do [ -f "$f" ] && cp -p "$f" "$shim/keep/"; done
scrub() {
    rm -f src/*.o src/modules/*.o gbasic gbasic.exe libgbasic.a .stdlibdir-stamp
    rm -f src/parser.tab.c src/parser.tab.h
    for f in "$shim"/keep/*; do [ -f "$f" ] && cp -p "$f" src/; done
}
trap '[ -n "${CROSS_LOG:-}" ] && cp "$log" "$CROSS_LOG"; rm -rf "$shim" "$log"' EXIT
# THE SWITCHES THE MAKEFILE DEFINES, every one: CFLAGS given on make's command
# line replaces the Makefile's `CFLAGS +=` lines, which is where each HAVE_*
# gets its 0 or 1, so a `#if HAVE_X` read 0 and code using one as a VALUE
# (`--modules`' table) was "undeclared" -- half the causes listed on
# 2026-12-08, none of them about Windows. Each optional module off, as the
# *_AVAILABLE=0 below asks; G-SQL on, since its files are measured.
switches=""
for d in $(grep -oE -- '-D(HAVE_[A-Z0-9_]+)=' Makefile | sort -u | sed 's/^-D//; s/=$//'); do
    switches="$switches -D$d=0"
done
switches="$switches -DGBASIC_GSQL=1 -DGBASIC_TERM=0"
echo "== cross-compiling for Windows with $($CC_WIN -dumpversion) =="
scrub
# TERM_OBJS empty, as the Makefile makes it on Windows: src/term.c is termios,
# and the Windows console is its own increment (docs/tui_design.md §7), so a
# Windows build leaves it out and the `term` module answers that it cannot.
# CFLAGS given here replaces the Makefile's, so GBASIC_TERM is unset, which
# is 0: the module's Windows stub is what gets compiled.
make -k CC="$CC_WIN" PLATFORM_OBJ=src/platform_win32.o TERM_OBJS= \
     CFLAGS="-std=c11 -Wall -Iinclude -I$shim -g -D_WIN32_WINNT=0x0601 $switches" \
     LIBPQ_AVAILABLE=0 ODBC_AVAILABLE=0 \
     LDAP_AVAILABLE=0 LIBCURL_AVAILABLE=0 LIBXCRYPT_AVAILABLE=0 LIBXML2_AVAILABLE=0 \
     LIBCRYPTO_AVAILABLE=0 LIBSSL_AVAILABLE=0 SQLITE3_AVAILABLE=0 ZLIB_AVAILABLE=0 \
     > "$log" 2>&1
errors=$(grep -c 'error:' "$log")
objs=$(ls src/*.o 2>/dev/null | wc -l)

# ZERO OBJECTS IS NOT ZERO ERRORS. With `make` or `bison` absent, make never
# reaches the compiler, the log holds "command not found" and no `error:`
# line, and this script used to report "improved 82 -> 0" and PASS the
# ratchet -- measured 2026-10-02 on a WSL Ubuntu that had mingw but not make.
# Every object that compiles at all is portable C (ast.c, lexer.c, ...), so a
# real run always produces some; none means the probe did not run.
if [ "$objs" -eq 0 ]; then
    echo "FAIL nothing compiled, so nothing was measured. Last lines of the build log:"
    tail -n 5 "$log" | sed 's/^/   /'
    exit 1
fi

echo
echo "-- objects that cross-compile UNMODIFIED: $objs --"
ls src/*.o 2>/dev/null | xargs -n1 basename 2>/dev/null | tr '\n' ' '; echo
echo
echo "-- errors by file --"
grep -oE "^[a-z/._]*\.c:[0-9]+:[0-9]+: error" "$log" | cut -d: -f1 | sort | uniq -c | sort -rn
echo
# A FATAL ERROR STOPS ITS FILE AT THAT LINE, and is not an `error:` line, so a
# file that never compiled added NOTHING to the count. Measured 2026-11-05:
# from the PCRE2 change (2026-11-03) eval.c stopped at its first include on a
# toolchain without pcre2.h, and with it every module, so the count measured
# only the G-SQL files beside it and looked like a smaller surface.
fatal=$(grep -E "fatal error:" "$log" | sed -E 's/^([^:]*):[0-9]+:[0-9]+: fatal error: (.*)/\1: \2/' | sort -u)
fatal_count=$(printf '%s' "$fatal" | grep -c . || true)
if [ "$fatal_count" -gt 0 ]; then
    echo "-- FILES THAT DID NOT COMPILE AT ALL: nothing after the line below was measured --"
    printf '%s\n' "$fatal" | sed 's/^/   /'
    echo
fi
echo "-- distinct causes --"
# gcc quotes names with ‘’ in a UTF-8 locale and with plain ' otherwise (MSYS2
# by default), so accept both -- matching only one printed an EMPTY list there.
q="(‘|')"; qe="(’|')"
grep -E "error" "$log" \
  | grep -oE "${q}[A-Za-z_0-9]+${qe} undeclared|unknown type name ${q}[A-Za-z_0-9]+${qe}|too many arguments to function ${q}[a-z_]+${qe}|invalid use of undefined type ${q}[a-z_ ]+${qe}" \
  | sed -E "s/${q}([^’']*)${qe}/\2/" | sort -u | sed 's/^/   /'
echo
echo "-- %z, which MSVCRT's printf does not take (a wrong Content-Length is one of these) --"
echo "   $(grep -cE "unknown conversion type character (‘z’|'z')" "$log") warnings from $(grep -c '%zu' src/*.c | awk -F: '{t+=$2} END {print t}') occurrences in src/"
echo
echo "-- NOT MEASURED HERE --"
echo "   a socket is not a file descriptor on Windows: read/write/close on one"
echo "   fail at RUNTIME and compile cleanly, and no error count above will ever"
echo "   notice. The webserver already uses recv/send, and the seam for the rest"
echo "   is gb_sock_* in include/platform.h -- but every new socket call site is"
echo "   a chance to forget."
echo "   The event loop itself is ALL SOCKETS (measured), so WSAPoll serves it."
echo "   process.run and process.poll poll a child's PIPES in their own calls and"
echo "   need a Windows mechanism of their own -- two functions, not the loop."
echo
echo "TOTAL ERRORS: $errors   (toolchain: $toolchain)"
[ "$fatal_count" -gt 0 ] && echo "INCOMPLETE: $fatal_count file(s) stopped at a fatal error, so the total is a floor, not the surface"

# Baseline file: line 1 the count, line 2 the toolchain it was measured with.
if [ "${1:-}" = "--ratchet" ]; then
    [ -f "$BASELINE_FILE" ] || { printf '%s\n%s\n' "$errors" "$toolchain" > "$BASELINE_FILE"; echo "baseline recorded: $errors ($toolchain)"; exit 0; }
    base=$(sed -n 1p "$BASELINE_FILE")
    base_tc=$(sed -n 2p "$BASELINE_FILE")
    if [ "$base_tc" != "$toolchain" ]; then
        echo "FAIL NOT COMPARED: the baseline was measured with '${base_tc:-an unrecorded toolchain}'"
        echo "     and this run used '$toolchain'. Different compilers count differently"
        echo "     (gcc 13/MSVCRT 82 vs gcc 16/UCRT 123 on the same tree), so the two"
        echo "     numbers say nothing about each other. Run with the baseline's toolchain"
        echo "     (CC_WIN=...), or re-baseline deliberately in its own commit."
        exit 1
    fi
    if [ "$fatal_count" -gt 0 ]; then
        echo "FAIL NOT COMPARED: $fatal_count file(s) did not compile at all, so the count is not the surface"
        exit 1
    fi
    if [ "$errors" -gt "$base" ]; then
        echo "FAIL the Windows surface GREW: $base -> $errors"
        echo "     (if that is intended, update $BASELINE_FILE in the same commit)"
        exit 1
    fi
    [ "$errors" -lt "$base" ] && echo "note: improved $base -> $errors; update $BASELINE_FILE to hold the gain"
    echo "PASS not worse than the recorded $base"
fi
exit 0
