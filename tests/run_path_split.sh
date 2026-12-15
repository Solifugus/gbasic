#!/usr/bin/env bash
# `stem` -- the one third of path splitting that was really missing, and the
# interior-NUL door the same function left open for four of its six names.
#
# WHAT WAS ACTUALLY ABSENT. docs/etl_files_design.md §1 listed path splitting --
# "basename/dirname/stem" -- among the gaps for the ETL book. Measured, two
# thirds of it had been shipped for months under other names: `file_name` is
# basename, `directory_name` is dirname, `extension` is the suffix. Only `stem`
# did not exist. That is the SECOND item in that one list to turn out already
# present (`modified`, which is `file_modified`, was the first), and both were
# found by RUNNING the tree rather than by reading it.
#
# Tiers:
#   SEMANTICS  the self-checking fixture. Self-checking rather than golden and
#              here it is forced: every defect `stem` can have returns an
#              ORDINARY FILENAME. The first implementation answered `stem("..")`
#              = "." and `stem("a.")` = "a", both of which a golden records as
#              expected and then defends.
#   ORACLE     python3's `posixpath.splitext` recomputing the SAME battery --
#              an independent implementation, which is what catches a cut that
#              is self-consistently wrong where the fixture states values that
#              the same hands wrote. 17 of the 18 agree; THE ONE THAT DIFFERS
#              IS ASSERTED BY NAME WITH ITS REASON, so the divergence can
#              neither grow nor quietly vanish.
#   REFUSAL    the NUL refusal UNCAUGHT: located, nonzero, and nothing after it
#              ran. The fixture proves it is catchable; this proves what an
#              ordinary program sees.
#   MIGRATION  `edgar.bas` hand-rolled `directory_name` as a 14-line segment
#              walk. The builtin replaces it and the GOLDEN MUST NOT MOVE,
#              which is the only thing that says the replacement cuts the same
#              way rather than merely compiling.
#   NORMAL     (2026-11-28, gBASIC Studio's ask) normal_path, is_absolute_path
#              and same_path over 3000 generated paths, judged by python3's
#              posixpath.normpath and isabs (two leading slashes the one
#              stated difference: gBASIC writes one); same_path by hand where it
#              must answer FALSE (another file, a link spelled two ways, since
#              it is lexical) and true across relative/absolute; case is the
#              FILESYSTEM's answer (premise_case_sensitive_fs), so the
#              expectation flips where `f` and `F` are one file
#   DATADIR    user_data_dir(name) under XDG_DATA_HOME absolute, relative
#              (ignored, as the spec says), only HOME, and neither (unknown)
#   VALGRIND   `stem` is a new allocation path, and the NUL check moved.
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
. "$(dirname "$0")/premise.sh"      # is this filesystem case-sensitive? can it make a link?
set -euo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

printf 'TIER semantics: the invariant, the awkward names, the refusals\n'
if ! timeout -k 5 60 ./gbasic tests/path_split_test.bas >"$work/out" 2>"$work/err"; then
    cat "$work/err"; fail "the fixture did not run"
elif grep -q 'MISMATCH\|BROKEN' "$work/out"; then
    grep 'MISMATCH\|BROKEN' "$work/out"; fail "the fixture disagreed with itself"
elif ! grep -qx 'mismatches: 0' "$work/out"; then
    fail "the fixture did not finish"
else
    n=$(sed -n 's/^checks: //p' "$work/out")
    if [ -z "$n" ] || [ "$n" -lt 30 ]; then
        fail "only ${n:-0} checks ran, wanted at least 30"
    else
        pass "$n checks"
    fi
fi

printf 'TIER oracle: an independent implementation cuts the same battery\n'
# The battery is dumped by the fixture, so there is ONE copy of it and the
# oracle cannot drift onto an easier set of names. python keeps the DOT in its
# extension where gBASIC's `extension` is documented as dotless, so the
# comparison strips python's leading dot -- and that difference of convention
# is exactly what forces our only divergence, below.
if ! command -v python3 >/dev/null 2>&1; then
    pass "SKIP (python3 unavailable -- NOTHING was cross-checked against an outside implementation)"
else
    grep '^BATTERY|' "$work/out" > "$work/battery" || true
    lines=$(wc -l < "$work/battery")
    if [ "$lines" -lt 15 ]; then
        fail "the fixture dumped only $lines battery lines -- the oracle measured nothing"
    else
        python3 - "$work/battery" > "$work/oracle" <<'PY'
import posixpath, sys
agree = 0
diffs = []
for raw in open(sys.argv[1], encoding='utf-8'):
    _, path, name, stem, ext = raw.rstrip('\n').split('|', 4)
    # python's basename does not tolerate a trailing slash, which gBASIC's
    # file_name does, so the oracle strips them the way the builtin documents.
    trimmed = path
    while len(trimmed) > 1 and trimmed.endswith('/'):
        trimmed = trimmed[:-1]
    p_name = posixpath.basename(trimmed) if trimmed != '/' else ''
    p_stem, p_ext = posixpath.splitext(p_name)
    p_ext = p_ext[1:] if p_ext.startswith('.') else p_ext
    if (p_name, p_stem, p_ext) == (name, stem, ext):
        agree += 1
    else:
        diffs.append(f"{path}: gbasic({name!r},{stem!r},{ext!r}) python({p_name!r},{p_stem!r},{p_ext!r})")
print(f"agree {agree}")
for d in diffs:
    print("differ " + d)
PY
        agree=$(sed -n 's/^agree //p' "$work/oracle")
        ndiff=$(grep -c '^differ ' "$work/oracle" || true)
        if [ "$agree" -lt 15 ]; then
            cat "$work/oracle"; fail "only $agree of $lines agreed with posixpath"
        else
            pass "$agree of $lines agree with python's posixpath.splitext"
        fi
        # THE ONE DIVERGENCE, PINNED. `extension` reports the suffix WITHOUT
        # the dot, so an extension that is ONLY a dot has no representation and
        # "" is the only honest answer -- at which point `stem` must keep the
        # dot or the two disagree about the boundary. python can answer
        # ext="." because it keeps the dot, and its own answer is what shows
        # the alternative convention. Asserted by name so that a change of
        # convention has to come here and say so.
        if [ "$ndiff" = "1" ] && grep -q "^differ a.: gbasic('a.','a.','') python('a.','a','')" "$work/oracle"; then
            pass "the single divergence is the trailing dot, and it is the dotless-extension rule"
        elif [ "$ndiff" = "0" ]; then
            fail "the trailing-dot divergence is GONE -- either extension now keeps the dot or the oracle stopped asking"
        else
            grep '^differ ' "$work/oracle"
            fail "$ndiff divergences from posixpath, wanted exactly the one"
        fi
    fi
fi

printf 'TIER refusal: what an ordinary program sees when it does not catch it\n'
# The fixture proves the refusal is CATCHABLE. This proves the other half: a
# program that does not arm `on error` is told where, told why, and stopped --
# the three things run_silent_traps.sh established for this family, and the
# reason a bare printed line is not an acceptable answer.
printf 'p = "/a/b" + chr(0) + "x/c.txt"\nprint "before"\nn = stem(p)\nprint "after " + n\n' > "$work/nul.bas"
set +e
out=$(./gbasic "$work/nul.bas" 2>&1); rc=$?
set -e
case "$out" in
    *"runtime error at"*"stem: a path cannot contain an interior NUL byte"*) pass "located and named" ;;
    *) printf '%s\n' "$out"; fail "the refusal was not located or not named" ;;
esac
[ "$rc" != "0" ] && pass "nonzero exit ($rc)" || fail "exited 0 over a refused path"
grep -q '^after ' <<<"$out" && fail "execution continued past the refusal" || pass "nothing after it ran"
grep -qx 'before' <<<"$out" && pass "and what came before it did" || fail "the statement before the refusal did not run"

printf 'TIER migration: edgar stops hand-rolling directory_name\n'
# The hand-rolled walk is gone from the library; its goldens are what say the
# builtin cuts the same way, and they are asserted by run_examples/run_edgar
# rather than restated here. What this tier can see is that the walk has not
# come back: dead code that still works is how a retired construct returns.
if grep -q '_parent_dir' stdlib/edgar.bas; then
    if grep -A3 'function _parent_dir' stdlib/edgar.bas | grep -q 'directory_name'; then
        pass "_parent_dir delegates to the builtin"
    else
        fail "_parent_dir still hand-rolls the split"
    fi
else
    pass "_parent_dir is gone entirely"
fi

printf 'TIER program_file: where the running program is (gbasic-books G30)\n'
# `read` resolves against the working directory, so a program could not find
# a file beside itself. The answer must be the same from two working
# directories, absolute, the real file behind a link, a file value (so it
# composes), and unknown at the prompt. Checked against the path the shell
# knows the program by, never against gBASIC's own answer.
mkdir -p "$work/pf/conf" "$work/elsewhere"
printf 'p = program_file()\nprint p\nprint type(p)\nprint read({file}join_path(directory_name(p), "conf/spec.txt"))\n' \
    > "$work/pf/prog.bas"
printf 'beside the program\n' > "$work/pf/conf/spec.txt"
real=$(cd "$work/pf" && pwd -P)/prog.bas
# TWO SPELLINGS OF ONE PATH. gBASIC answers `C:/...` where MSYS's `pwd -P` says
# `/c/...`, so the comparison read as a mismatch about program_file when it was
# only about who was spelling the path (win11, 2026-12-14; the same seam
# run_relocatable and the same_path tier below already use). On Linux there is
# no cygpath and nothing changes.
if command -v cygpath >/dev/null 2>&1; then
    real="$(cygpath -m "$real")"
fi
want=$(printf '%s\nfile\nbeside the program' "$real")
a=$(cd "$work/pf" && "$OLDPWD/gbasic" prog.bas 2>&1) || true
b=$(cd "$work/elsewhere" && "$OLDPWD/gbasic" ../pf/prog.bas 2>&1) || true
[ "$a" = "$want" ] && pass "from the program's own folder" || { printf '%s\n' "$a"; fail "own folder"; }
[ "$b" = "$want" ] && pass "from another folder, by a relative path" || { printf '%s\n' "$b"; fail "another folder"; }
# A REAL LINK OR NOTHING. Where `ln -s` copies (MSYS by default), link.bas is
# a second COPY of the program in `elsewhere`, whose folder holds no
# `conf/spec.txt` -- so the read raises and the tier reports that program_file
# does not follow a link, which is a false failure about gBASIC from a fact
# about `ln -s` (win11, 2026-12-14). The same_path tier below skips for this
# reason already.
if premise_real_symlink && ln -s "$work/pf/prog.bas" "$work/elsewhere/link.bas" 2>/dev/null; then
    c=$(cd "$work/elsewhere" && "$OLDPWD/gbasic" link.bas 2>&1) || true
    [ "$c" = "$want" ] && pass "through a symbolic link: the real file's folder" || { printf '%s\n' "$c"; fail "link"; }
else
    pass "SKIP through a symbolic link (\`ln -s\` makes no link here -- the real file's folder was NOT measured)"
fi
d=$(printf 'print program_file()\n' | ./gbasic --repl 2>&1 | grep -c '^unknown$') || true
[ "$d" = "1" ] && pass "unknown at the prompt" || fail "the prompt answered a file"
printf 'print program_file(1)\n' > "$work/pf/arg.bas"
e=$(./gbasic "$work/pf/arg.bas" 2>&1) || true
case "$e" in *"program_file expects no arguments"*) true ;; *) false ;; esac \
    && pass "an argument is refused" || fail "an argument was accepted"

printf 'TIER normal: normal_path, is_absolute_path, same_path\n'
if command -v python3 >/dev/null; then
    python3 -I tests/path_normal_oracle.py gen 3000 7 >"$work/paths.txt"
    ./gbasic tests/path_normal_test.bas "$work/paths.txt" "$PWD" >"$work/ans.txt" 2>"$work/ans.err" || true
    verdict=$(python3 -I tests/path_normal_oracle.py judge "$work/paths.txt" "$work/ans.txt" 2>&1) || true
    [ "$verdict" = "paths 3000, differences 0" ] && pass "$verdict (posixpath)" \
        || { printf '%s\n' "$verdict" | tail -12; head -3 "$work/ans.err"; fail "normal_path against posixpath"; }
else
    pass "SKIP oracle (no python3: normal_path was NOT held to posixpath)"
fi
mkdir -p "$work/sp/real"
: >"$work/sp/real/f.txt"
# gBASIC names a path as the PLATFORM spells it, and `pwd` as MSYS does, so a
# path handed in from the shell is converted where cygpath exists; on Linux
# there is none and nothing changes.
here="$PWD"
if command -v cygpath >/dev/null 2>&1; then
    here="$(cygpath -m "$here")"
fi
# CASE IS THE FILESYSTEM'S ANSWER, not the platform's (tests/premise.sh). Where
# `f.txt` and `F.txt` are one file -- NTFS, a CIFS or FAT mount, macOS's
# default -- same_path must say TRUE of them, which is the OPPOSITE expectation
# and not a skipped one. Both answers are right about their own filesystem.
if premise_case_sensitive_fs; then case_want=false; else case_want=true; fi
cat >"$work/same.bas" <<EOS
print same_path("tests/../README.md", "$here/README.md")
print same_path("README.md", "CHANGELOG.md")
print same_path("$work/sp/real/f.txt", "$work/sp/real/F.txt")
print same_path("/a/b/", "/a//b")
EOS
got=$(./gbasic "$work/same.bas" 2>&1 | tr '\n' ' ')
[ "$got" = "true false $case_want true " ] \
    && pass "same_path: relative and absolute true; another file false; case $case_want, as this filesystem reads it" \
    || fail "same_path by hand: $got (wanted true false $case_want true)"

# THE LINK HALF needs a REAL link: MSYS `ln -s` copies by default, and a copy
# satisfies "they are two different files" vacuously, which is the whole reason
# premise_real_symlink exists.
if premise_real_symlink && ln -s "$work/sp/real" "$work/sp/link" 2>/dev/null \
   && [ -L "$work/sp/link" ]; then
    cat >"$work/samelink.bas" <<EOS
print same_path("$work/sp/link/f.txt", "$work/sp/real/f.txt")
print same_path(real_path("$work/sp/link/f.txt"), "$work/sp/real/f.txt")
EOS
    got=$(./gbasic "$work/samelink.bas" 2>&1 | tr '\n' ' ')
    [ "$got" = "false true " ] \
        && pass "same_path: a link spelled two ways is false, since it is lexical; real_path settles it" \
        || fail "same_path through a link: $got (wanted false true)"
else
    printf '  SKIP the link half of same_path (`ln -s` makes no link here -- NOT measured)\n'
fi

printf 'TIER datadir: user_data_dir\n'
printf 'print user_data_dir("studio")\n' >"$work/dd.bas"
# WHAT A CLEARED ENVIRONMENT ALSO CLEARS. `env -i` takes PATH with it, and a
# dynamically-linked gbasic.exe then cannot find its own DLLs: the run ended
# 127, and under `set -e` an unguarded `$(...)` took the whole suite with it
# with nothing printed after this line (win11, 2026-12-14 -- the exit code the
# gate reported, FAIL(127), was the only clue). What the tier is about is which
# NAMES user_data_dir reads, so the run keeps what the LOADER needs and clears
# every name in question. On Linux `dd_keep` is empty and `env -i` is unchanged.
dd_keep=
case "$(uname -s 2>/dev/null)" in MINGW*|MSYS*|CYGWIN*) dd_keep=yes ;; esac
dd_prog="$work/dd.bas"
dd_run() {
    if [ -n "$dd_keep" ]; then
        env -i PATH="$PATH" SYSTEMROOT="${SYSTEMROOT:-${SystemRoot:-C:\\Windows}}" \
            "$@" ./gbasic "$dd_prog" 2>&1
    else
        env -i "$@" ./gbasic "$dd_prog" 2>&1
    fi
}
a=$(dd_run HOME=/home/u XDG_DATA_HOME=/xdg/data) || true
b=$(dd_run HOME=/home/u XDG_DATA_HOME=rel/data) || true
c=$(dd_run HOME=/home/u) || true
d=$(dd_run) || true
if [ "$(uname)" = Darwin ]; then
    pass "SKIP (macOS answers Application Support; the XDG cases are not its)"
elif [ -n "$dd_keep" ]; then
    # WINDOWS DOES NOT READ XDG_DATA_HOME, so those cases are not its either --
    # but its own ORDER is, and that is ASSERTED rather than skipped, since the
    # premise (a program asking where to keep its data) is one Windows can build
    # perfectly well: LOCALAPPDATA decides where it is set, HOME is the
    # fallback, and with neither the answer is unknown
    # (src/eval.c user_data_dir_utility).
    e=$(dd_run HOME=/home/u LOCALAPPDATA='C:/Users/u/AppData/Local') || true
    # THE SPELLING THE BINARY RECEIVES, NOT THE ONE THE SHELL WROTE. MSYS2
    # translates a POSIX path in a known variable when it launches a NATIVE
    # program, so `HOME=/home/u` reaches gbasic.exe as `C:\msys64\home\u` and
    # the tier failed holding gBASIC to a prefix nothing had sent it
    # (win11, 2026-12-15: got `C:\msys64\home\u/.local/share/studio`). That is
    # the shell rewriting the premise in transit, and the question here is only
    # WHICH NAME WINS, so the fallback's prefix is asked of the binary under
    # exactly the environment the case uses.
    dd_prog="$work/dd_home.bas"
    printf 'print env("HOME")\n' >"$dd_prog"
    home_seen=$(dd_run HOME=/home/u) || true
    dd_prog="$work/dd.bas"
    case "$home_seen" in
        ""|unknown|*" "*)
            fail "the fallback premise: HOME reached the binary as [$home_seen], so the comparison below would be vacuous" ;;
    esac
    want_home="$home_seen/.local/share/studio"
    if [ "$a|$b|$c|$d|$e" = "$want_home|$want_home|$want_home|unknown|C:/Users/u/AppData/Local/studio" ]; then
        pass "LOCALAPPDATA decides, HOME is the fallback ($want_home), XDG_DATA_HOME is not read, neither unknown"
    else
        fail "user_data_dir: $a | $b | $c | $d | $e (HOME reached the binary as '$home_seen')"
    fi
elif [ "$a|$b|$c|$d" = "/xdg/data/studio|/home/u/.local/share/studio|/home/u/.local/share/studio|unknown" ]; then
    pass "XDG_DATA_HOME, a relative one ignored, HOME alone, neither unknown"
else
    fail "user_data_dir: $a | $b | $c | $d"
fi

printf 'TIER valgrind\n'
if vg_available; then
    head -300 "$work/paths.txt" 2>/dev/null >"$work/paths300.txt" || printf 'a/../b\n' >"$work/paths300.txt"
    if vg_run ./gbasic tests/path_split_test.bas >/dev/null 2>"$work/vg.err" &&
       vg_run ./gbasic tests/path_normal_test.bas "$work/paths300.txt" "$PWD" >/dev/null 2>"$work/vg.err" &&
       vg_run ./gbasic "$work/same.bas" >/dev/null 2>"$work/vg.err"; then
        pass "no definite leak or invalid access (stem, normal_path, same_path)"
    else
        tail -30 "$work/vg.err"; fail "valgrind objected"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

exit $status
