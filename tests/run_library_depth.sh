#!/usr/bin/env bash
# WHERE A LIBRARY MAY COME FROM: beside the loading file, never below it.
#
# The directory holding the file that issues a `load` used to be searched
# RECURSIVELY, and a match there WON, so a stray `chart.bas` three directories
# under that file replaced the standard library. Reported by gdash, for whom
# the exposed names include `crypto` -- every password hash and session secret
# -- and `web`, the server.
#
# THE ASYMMETRY IS WHAT MADE IT WORTH CHANGING. Two libraries claiming one name
# are REFUSED at parse time; a function shadowing a builtin gets a NOTE; a whole
# standard library being replaced by a file several directories below the one
# that asked for it was the QUIETEST of the three and the highest-consequence.
#
# A file BESIDE the loader is a project layout somebody designed, so that still
# overrides -- which is the CONTROL here, and without it this suite would be
# satisfied by a change that simply stopped local libraries working.
#
# AND THE DEEP MATCH IS STILL FOUND AND REPORTED, because dropping it silently
# would be the same class of defect one level along: a project that relied on it
# must be told, with the remedy, rather than quietly served a different library.
# Measured before the change: across the whole gate, ZERO libraries resolved via
# the recursive search, so this cost the tree nothing.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail
cd "$(dirname "$0")/.."
gb="$PWD/gbasic"

make >/dev/null
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
status=0
tier_ok=1
# `fail` clears the CURRENT tier's flag, and a tier's PASS is printed only
# through `tier_pass`. Written this way because the alternative -- remembering
# to guard each printf -- has been got wrong three times in this tree, and a
# tier that prints FAIL and then PASS is how a red suite reads as green.
fail() { printf 'FAIL %s\n' "$1"; status=1; tier_ok=0; }
tier() { tier_ok=1; }
tier_pass() { [ "$tier_ok" = 1 ] && printf 'PASS %s\n' "$1"; return 0; }

mk() {  # mk <dir-for-the-stray> <what it says>
    rm -rf "$work/p"; mkdir -p "$work/p/lib/deep/deeper"
    cat > "$work/p/lib/mod.bas" <<'BAS'
library mod
    load chart
    function ask()
        return chart.line_xy([1, 2], [3, 4])
    end function
end library
BAS
    printf 'program main(args)\n    load mod from "lib/mod.bas"\n    print left(mod.ask(), 4)\nend program\n' > "$work/p/prog.bas"
    if [ -n "$1" ]; then
        mkdir -p "$work/p/$1"
        cat > "$work/p/$1/chart.bas" <<BAS
library chart
    function line_xy(a, b)
        return "$2"
    end function
end library
BAS
    fi
}

# THIS TREE's stdlib, beside the binary under test. It was "$PWD/../../../stdlib"
# with PWD already $work/p -- under mktemp that is /stdlib, which exists nowhere,
# so these tiers passed only on a machine with gBASIC INSTALLED (chart then came
# from the installed copy) and failed everywhere else, WSL and Windows included.
run() { ( cd "$work/p" && GBASIC_PATH="${gb%/gbasic}/stdlib" "$gb" prog.bas 2>"$work/err.txt" ); }

# --- 1. a stray BELOW the loading file must NOT be used ----------------------
tier
mk "lib/deep/deeper" "STRAY"
out="$(run || true)"
# left(...,4) -- comparing against the whole word here would never match and the
# check would be vacuous, which is exactly what it was.
[ "$out" = "STRA" ] && fail "a library three directories below the loader was used"
grep -q "was NOT used: it is below the file that loaded it" "$work/err.txt" \
    || { cat "$work/err.txt"; fail "the demoted deep match was not reported"; }
grep -q "for that file to see it" "$work/err.txt" \
    || fail "the warning does not carry the remedy"
tier_pass 'deep (a library below the loader is not used, and is named with the fix)'

# --- 2. THE CONTROL: beside the loading file it still overrides ---------------
# Without this, everything above is satisfied by a change that broke local
# libraries altogether.
tier
mk "lib" "BESIDE"
out="$(run || true)"
[ "$out" = "BESI" ] || { cat "$work/err.txt"; fail "a library beside the loader no longer overrides (got '$out')"; }
tier_pass 'beside (a library next to the loading file still overrides)'

# --- 3. and with no stray at all, the real library is used -------------------
tier
mk "" ""
out="$(run || true)"
[ "$out" = "<svg" ] || { cat "$work/err.txt"; fail "the standard chart library was not used (got '$out')"; }
[ -s "$work/err.txt" ] && { cat "$work/err.txt"; fail "an ordinary load warned about something"; }
tier_pass 'ordinary (with no local copy, the standard library is used, silently)'

# --- 4. a project that RELIED on the deep search is told, not left guessing ---
tier
rm -rf "$work/q"; mkdir -p "$work/q/lib/nested"
cat > "$work/q/lib/nested/mylib.bas" <<'BAS'
library mylib
    function greet()
        return "nested"
    end function
end library
BAS
cat > "$work/q/lib/mod.bas" <<'BAS'
library mod
    load mylib
    function ask()
        return mylib.greet()
    end function
end library
BAS
printf 'program main(args)\n    load mod from "lib/mod.bas"\n    print mod.ask()\nend program\n' > "$work/q/prog.bas"
( cd "$work/q" && "$gb" prog.bas >/dev/null 2>"$work/err2.txt" ) && fail "a load that can no longer resolve still succeeded"
grep -q "library not found: mylib" "$work/err2.txt" || fail "the failure is not reported as a missing library"
grep -q "was NOT used: it is below" "$work/err2.txt" \
    || { cat "$work/err2.txt"; fail "the file that WOULD have matched is not named"; }
tier_pass 'relied-on (the error says what failed; the warning says why and where)'

# --- A BROKEN FILE IN THE DIRECTORY IS NOT THE ANSWER (DOGFOOD 42) ---------
# The walk parses every `.bas` beside the loader looking for a `library` block
# with the name. A file it could not parse used to ABORT that walk and become
# the message, so with any half-written program in the directory `load money`
# answered `could not parse library file: ./broken.bas` -- naming a file that
# has nothing to do with `money`, and losing the real answer. Hit for real in a
# scratch directory of sixty throwaway files, which is exactly a beginner's
# directory. A file that does not parse does not define the library being
# looked for, which is all the search needs to know.
rm -rf "$work/r"; mkdir -p "$work/r"
printf 'a = [1, 2]\na[5\n' > "$work/r/broken.bas"
printf 'program main(args)\n    load no_such_library_anywhere\n    print "x"\nend program\n' > "$work/r/prog.bas"
( cd "$work/r" && "$gb" prog.bas >/dev/null 2>"$work/err3.txt" ) && fail "a missing library still resolved"
grep -q "library not found: no_such_library_anywhere" "$work/err3.txt" \
    || { cat "$work/err3.txt"; fail "the missing library is not what was reported"; }
grep -q "broken.bas" "$work/err3.txt" \
    && { cat "$work/err3.txt"; fail "an unrelated unparsable file was named"; }
tier_pass 'unparsable neighbour (the answer is the missing library, not the broken file)'

# THE FIRST CONTROL: the walk must not merely STOP at the broken file either.
# A real library sitting beside it has to still be found, or "skip what does
# not parse" would be indistinguishable from "give up on the first failure".
printf 'library zebra\n    function hi()\n        return "z"\n    end function\nend library\n' > "$work/r/zebra.bas"
printf 'program main(args)\n    load zebra\n    print zebra.hi()\nend program\n' > "$work/r/uses.bas"
( cd "$work/r" && "$gb" uses.bas >"$work/out3.txt" 2>&1 ) \
    || { cat "$work/out3.txt"; fail "a real library beside the broken file was not found"; }
grep -qx "z" "$work/out3.txt" || { cat "$work/out3.txt"; fail "the real library did not answer"; }
tier_pass 'the walk continues past it (a real library beside it is still found)'

# THE SECOND CONTROL, and the one that keeps this from being "never report a
# bad file": a file the caller NAMED must still fail loudly, because there the
# author said which file they meant.
printf 'program main(args)\n    load b from "broken.bas"\n    print "x"\nend program\n' > "$work/r/named.bas"
( cd "$work/r" && "$gb" named.bas >/dev/null 2>"$work/err4.txt" ) && fail "a named broken file was accepted"
grep -q "could not parse library file" "$work/err4.txt" \
    || { cat "$work/err4.txt"; fail "a NAMED broken file must still fail loudly"; }
tier_pass 'a named file still fails loudly (the caller said which file they meant)'

# THE THIRD CONTROL, and the gate found it rather than the design: a file named
# AFTER THE LIBRARY is not an innocent bystander. `watchers.bas` failing to
# parse while `load watchers` is what asked went from a parse error naming the
# file to `library not found` -- which hides the author's own syntax error
# behind a sentence about something else. Naming the file after the library is
# how you say which file you meant, the same as `from "..."`, so it fails
# loudly too. Caught by run_warning_model's collision tier, which loads a
# library file it deliberately makes unparsable; asserted here, where the rule
# lives, rather than left to a suite that meets it by accident.
rm -rf "$work/s"; mkdir -p "$work/s"
printf 'library brokenlib\n    function f(\nend library\n' > "$work/s/brokenlib.bas"
printf 'program main(args)\n    load brokenlib\n    print "x"\nend program\n' > "$work/s/prog.bas"
( cd "$work/s" && "$gb" prog.bas >/dev/null 2>"$work/err5.txt" ) && fail "an unparsable brokenlib.bas was accepted"
grep -q "brokenlib.bas" "$work/err5.txt" \
    || { cat "$work/err5.txt"; fail "the file named after the library was not named"; }
grep -q "library not found" "$work/err5.txt" \
    && { cat "$work/err5.txt"; fail "its syntax error was hidden behind 'library not found'"; }
tier_pass 'the file named after the library still fails loudly (it is the file you meant)'

# --- VENDORED DEPENDENCIES: libs/<name>/<name>.bas (2026-10-02) --------------
#
# `load producer` resolves a vendored library without the project writing a
# path, which is the spelling `load dates` already has for an installed one.
#
# IT IS A CONVENTION LOOKUP, NOT A DIRECTORY SCAN, and the privacy tier below is
# why. A library's own dependencies are SIBLINGS inside its directory, at the
# SAME DEPTH as the library file, so no depth-limited scan of `libs/` could tell
# a public library from a private copy -- measured, and the reason the obvious
# implementation was abandoned. Asking for exactly `libs/X/X.bas` can only find
# what the project itself vendored.
vend="$work/vendor"
mkdir -p "$vend/libs/producer"
cat >"$vend/libs/producer/c.bas" <<'EOF'
library c
	function tag()
		return "private-c"
	end function
end library
EOF
cat >"$vend/libs/producer/producer.bas" <<'EOF'
library producer
	load c
	function report()
		return "producer sees " + c.tag()
	end function
end library
EOF
printf 'load producer\nprint producer.report()\n' >"$vend/app.bas"
tier_ok=1
got="$( (cd "$vend" && "$OLDPWD/gbasic" app.bas 2>/dev/null) || true )"
[ "$got" = "producer sees private-c" ] \
    || fail "bare \`load producer\` did not resolve libs/producer/producer.bas: [$got]"
tier_pass 'a bare load resolves libs/<name>/<name>.bas, and the library finds its sibling dep with a bare load too'

# THE PRIVACY TIER, and it is the load-bearing one: the program must NOT be able
# to reach another library's private dependency. Without it, "vendored libraries
# resolve" is satisfied by a recursive search that also exposes every private
# copy in the tree.
tier_ok=1
printf 'load c\nprint c.tag()\n' >"$vend/leak.bas"
leak="$( (cd "$vend" && "$OLDPWD/gbasic" leak.bas 2>&1) || true )"
grep -q "library not found: c" <<<"$leak" \
    || fail "the program reached producer's PRIVATE dependency: [$leak]"
tier_pass "a library's private dependency is invisible to the program"

# PRECEDENCE, all three rungs. A vendored copy must beat the stdlib -- that is
# what makes a committed libs/ a reproducible build rather than a suggestion --
# and a file BESIDE the loader must still beat the vendored copy.
tier_ok=1
mkdir -p "$vend/libs/dates"
cat >"$vend/libs/dates/dates.bas" <<'EOF'
library dates
	function dayname(d)
		return "VENDORED"
	end function
end library
EOF
printf 'load dates\nd {date}= "2026-03-15"\nprint dates.dayname(d)\n' >"$vend/p.bas"
got="$( (cd "$vend" && GBASIC_PATH="$OLDPWD/stdlib" "$OLDPWD/gbasic" p.bas 2>/dev/null) || true )"
[ "$got" = "VENDORED" ] || fail "a vendored copy did not beat the stdlib: [$got]"
cat >"$vend/dates.bas" <<'EOF'
library dates
	function dayname(d)
		return "BESIDE"
	end function
end library
EOF
got="$( (cd "$vend" && GBASIC_PATH="$OLDPWD/stdlib" "$OLDPWD/gbasic" p.bas 2>/dev/null) || true )"
[ "$got" = "BESIDE" ] || fail "a file beside the loader did not beat the vendored copy: [$got]"
rm -f "$vend/dates.bas" "$vend/libs/dates/dates.bas"
got="$( (cd "$vend" && GBASIC_PATH="$OLDPWD/stdlib" "$OLDPWD/gbasic" p.bas 2>/dev/null) || true )"
[ "$got" = "Sunday" ] || fail "with no vendored copy it did not fall through to the stdlib: [$got]"
tier_pass 'precedence: beside the loader, then libs/<name>/<name>.bas, then the stdlib'

# ONE FILE IS ONE MATCH, and a library found on GBASIC_PATH is not looked for
# again in the installed stdlib (2026-11-09, met writing stdlib/pdf.bas, which
# loads `ocr` by name). A sibling found beside the loading library and again on
# GBASIC_PATH under another spelling was reported "ALSO FOUND and not used:"
# naming the same file; and since the list did not grow, the installed stdlib
# was searched too and its copy reported the same way. The installed stdlib is
# made here: a copy of the binary in <prefix>/bin finds <prefix>/share/gbasic/
# stdlib, and that holds a DECOY `b` that must be neither used nor named.
tier_ok=1
two="$work/two"
mkdir -p "$two/sl" "$two/inst/bin" "$two/inst/share/gbasic/stdlib"
printf 'library a\n    load b\n    function f()\n        return b.g()\n    end function\nend library\n' >"$two/sl/a.bas"
printf 'library b\n    function g()\n        return "SIBLING"\n    end function\nend library\n' >"$two/sl/b.bas"
printf 'library b\n    function g()\n        return "DECOY"\n    end function\nend library\n' >"$two/inst/share/gbasic/stdlib/b.bas"
printf 'load a\nprint a.f()\n' >"$two/prog.bas"
cp "$gb" "$two/inst/bin/gbasic"
# THE LIST SEPARATOR IS THE PLATFORM'S, as it is in PATH: `;` on Windows,
# where a `:` is part of `C:/...` (include/platform.h's GB_PATH_LIST_SEP, which
# gBASIC has always had). Written `:` here, the whole thing was ONE entry
# spelled `sl:C:/Users/...`, which names no directory, so the tier was about
# nothing (win11, 2026-12-11).
case "$(uname -s 2>/dev/null)" in
    MINGW*|MSYS*|CYGWIN*) path_sep=';' ;;
    *)                    path_sep=':' ;;
esac
got="$( (cd "$two" && GBASIC_PATH="sl$path_sep$two/sl" "$gb" prog.bas 2>&1) || true )"
[ "$got" = "SIBLING" ] || fail "one file on GBASIC_PATH under two spellings was not one match: [$got]"
got="$( (cd "$two" && GBASIC_PATH="sl" inst/bin/gbasic prog.bas 2>&1) || true )"
[ "$got" = "SIBLING" ] || fail "a sibling found on GBASIC_PATH still consulted the installed stdlib: [$got]"
# the control: with nothing on GBASIC_PATH, that installed stdlib IS found
mkdir -p "$two/d"
printf 'load b\nprint b.g()\n' >"$two/d/direct.bas"
got="$( (cd "$two/d" && env -u GBASIC_PATH ../inst/bin/gbasic direct.bas 2>&1) || true )"
[ "$got" = "DECOY" ] || fail "the made install layout's stdlib was not found at all, so the check above proves nothing: [$got]"
tier_pass 'one file is one match, and a library GBASIC_PATH found is not looked for in the installed stdlib'

# --- WHAT A LIBRARY FILE MAY BE CALLED (2026-12-12, Matthew's ruling) ---------
# `.gbas` is the default and `.bas` is read for good, so `load util` looks for
# `util.gbas` and then `util.bas` (include/source_ext.h). Both halves are
# asserted, and so is the order -- which is the part that could be wrong
# invisibly, since the directory walk returns entries in the FILESYSTEM's order
# and the loader must not: with both files present the preference, not readdir,
# decides, and the loser is named by warning 2103 exactly as a stdlib copy
# shadowed by a local one is.
#
# AND THE LIMIT, asserted so it cannot drift silently: `.gb` still RUNS as a
# program and is still highlighted, but it is not a library spelling -- it never
# was -- so `load util` does not find `util.gb` and says the library is missing.
tier
ext="$work/ext"
rm -rf "$ext"; mkdir -p "$ext"
printf 'load util
print util.hi()
' >"$ext/prog.gbas"
ext_run() { (cd "$ext" && "$gb" prog.gbas 2>"$ext/err.txt") || true; }
mk_util() { printf 'library util
    function hi()
        return "%s"
    end function
end library
' "$2" >"$ext/util.$1"; }

mk_util gbas GBAS
out="$(ext_run)"
[ "$out" = GBAS ] || { cat "$ext/err.txt"; fail "a .gbas library was not found by name (got '$out')"; }
[ -s "$ext/err.txt" ] && { cat "$ext/err.txt"; fail "loading a .gbas library warned about something"; }

mk_util bas BAS
out="$(ext_run)"
[ "$out" = GBAS ] || { cat "$ext/err.txt"; fail ".gbas does not win over .bas beside it (got '$out')"; }
grep -qF 'ALSO FOUND and not used' "$ext/err.txt" && grep -qF 'util.bas' "$ext/err.txt"     || { cat "$ext/err.txt"; fail "the .bas it did not use was not named (2103)"; }

rm -f "$ext/util.gbas"
out="$(ext_run)"
[ "$out" = BAS ] || { cat "$ext/err.txt"; fail "a .bas library is no longer found by name (got '$out')"; }

# a .bas PROGRAM reads a .gbas library, and the other way round: the program's
# own extension decides nothing
mk_util gbas GBAS
printf 'load util
print util.hi()
' >"$ext/old.bas"
out="$( (cd "$ext" && "$gb" old.bas 2>/dev/null) || true )"
[ "$out" = GBAS ] || fail "a .bas program could not load a .gbas library (got '$out')"

# the limit: .gb is not a library spelling
rm -f "$ext/util.gbas" "$ext/util.bas"
mk_util gb GB
out="$(ext_run)"
case "$(cat "$ext/err.txt")" in
    *"library"*"util"*) : ;;
    *) cat "$ext/err.txt"; fail "a util.gb was taken as the library (got '$out')" ;;
esac
[ "$out" = GB ] && fail "a util.gb was loaded by name, which is not a library spelling"
tier_pass 'spellings (.gbas first, .bas still read, the order is the preference not readdir, and .gb is not a library name)'

exit $status
