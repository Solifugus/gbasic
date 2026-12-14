#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -uo pipefail

# A library's unqualified call resolves to its OWN function first.
#
# Until 2026-08-31 it went through the same backward scan every caller uses --
# last registration wins -- so a library's internals were rewired by whatever
# was LOADED AFTER it. Measured: `alpha` and `beta` both define `helper`, and
# `alpha.outer` calls `helper` unqualified. Loading alpha then beta made
# alpha.outer return BETA's helper; the other order did not. A library could
# not call itself reliably, and which one it got depended on a load order it
# does not control.
#
# THE FIX NEEDED TWO SITES, and the second was invisible until a root program
# happened to define the same name: `function_resolve` is not the only path --
# an earlier dispatch consults `function_find_local` DIRECTLY and would
# otherwise hand a root-program function to a library calling itself. Fixing
# only the general resolver left exactly that hole, and the first version of
# this work shipped it until the root case was tried.
#
# THE CONTROL IS WHAT STOPS THIS FROM SEALING LIBRARIES OFF: a library calling
# a name it does NOT define must still reach the global table, and the root
# program must still get its own function. Both asserted, plus that qualified
# calls are untouched.
#
# SELF-CHECKING, because the failure returns a perfectly good string from the
# wrong function -- a golden would have recorded "beta" as the expected answer
# to alpha.outer() and defended it.
#
# Headless, GI-independent, never skips (bar valgrind).

cd "$(dirname "$0")/.."
. "$(dirname "$0")/valgrind_tier.sh"
make >/dev/null 2>&1 || { echo "FAIL build"; exit 1; }

scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT

checks=0; failures=0
pass() { checks=$((checks+1)); printf '  ok   %s\n' "$1"; }
fail() { checks=$((checks+1)); failures=$((failures+1)); printf '  FAIL %s\n' "$1"; }

printf 'TIER semantics\n'
if ( cd tests && GBASIC_PATH=. ../gbasic library_scope_test.bas ) \
        >"$scratch/out" 2>"$scratch/err"; then
    pass "library_scope_test exits 0"
else
    fail "library_scope_test exits 0 ($(head -1 "$scratch/err"))"
fi
if grep -q "^mismatches: 0$" "$scratch/out"; then
    pass "reports no mismatch"
else
    fail "reports no mismatch"; grep MISMATCH "$scratch/out" | head -5
fi
ran=$(sed -n 's/^checks: //p' "$scratch/out")
if [ "${ran:-0}" -ge 6 ]; then
    pass "ran at least 6 checks (ran ${ran:-0})"
else
    fail "ran at least 6 checks (ran ${ran:-0})"
fi
for label in \
    "a library calls its own function, not a later library's" \
    "nor the root program's function of the same name" \
    'a library still reaches outside for a name it does not define' \
    'the root program gets its own function'
do
    command grep -Fq "ok   $label" "$scratch/out" && pass "asserted: $label" || fail "asserted: $label"
done

printf 'TIER load order does not decide\n'
# The property in one line: the SAME program, with the two loads swapped, must
# give the same answer. Without the fix these differ.
for order in "alpha beta" "beta alpha"; do
    set -- $order
    # Written into tests/ rather than the scratch dir: `load X from "rel/path"`
    # resolves relative to the SOURCE FILE, so a program in /tmp cannot see
    # libscope/.
    cat >"tests/libscope/ord.bas" <<EOF
load $1 from "$1.bas"
load $2 from "$2.bas"
print alpha.outer()
EOF
    got=$( cd tests && GBASIC_PATH=. ../gbasic libscope/ord.bas 2>/dev/null )
    rm -f tests/libscope/ord.bas
    if [ "$got" = "alpha" ]; then
        pass "loaded $1 then $2: alpha.outer is still alpha's"
    else
        fail "loaded $1 then $2: alpha.outer is still alpha's (got '$got')"
    fi
done

printf 'TIER a function value keeps its owner\n'
# A function value names its library; a root program's function has none, and
# was resolved by the rule for an unqualified CALL -- the running library's own
# function first. So a callback passed INTO a library reached the library's
# function of that name: lib.call_it(hello) ran lib's hello (found 2026-12-05,
# when llm.bas gained `answer` and a test's transport of that name ran it).
# Each case beside its control: a library's value passed out keeps its library,
# and a name the library lacks still reaches the root.
mkdir -p "$scratch/fv"
cat >"$scratch/fv/lib.bas" <<'EOF'
library lib
    function hello()
        return "lib's hello"
    end function
    function call_it(f)
        return f()
    end function
    function own()
        return hello
    end function
    function call_own()
        return call_it(hello)
    end function
end library
EOF
cat >"$scratch/fv/main.bas" <<'EOF'
load lib
function hello()
    return "main's hello"
end function
function only_main()
    return "main's only"
end function
print lib.call_it(hello)
f = lib.own()
print f()
print lib.call_own()
print lib.call_it(only_main)
EOF
want="main's hello
lib's hello
lib's hello
main's only"
for lane in interpreted compiled; do
    if [ "$lane" = compiled ]; then
        got=$(GBASIC_COMPILE=all ./gbasic "$scratch/fv/main.bas" 2>&1)
    else
        got=$(./gbasic "$scratch/fv/main.bas" 2>&1)
    fi
    if [ "$got" = "$want" ]; then
        pass "$lane: a root callback in a library is the root's; a library's value is its own"
    else
        fail "$lane: function values by owner (got: $(tr '\n' '|' <<<"$got"))"
    fi
done

printf 'TIER the built-in collision note\n'
# d08409f made a library resolve its OWN functions first. That reached the
# BUILT-IN case too, and the diagnostic did not follow it (reported by the
# gdash session, 2026-09-01). Two separate defects, and the second is the
# worse one.
#
# (1) THE MESSAGE DESCRIBED THE OPPOSITE OF WHAT HAPPENS. It read "unqualified
#     calls use the built-in", which is true OUTSIDE the library and false at
#     the declaration it points at.
#
# (2) THE POSITION WAS THE CALLER'S. Registration-time warnings fire while the
#     `load` statement runs, so the line came from the CALLING file and was
#     printed beside the LIBRARY's path -- a mismatched pair that looks like a
#     real location. And since the position is also the DEDUPLICATION key,
#     every collision in one library shared the one load line: a library
#     shadowing three built-ins warned about ONE and swallowed two.
mkdir -p "$scratch/w"
cat >"$scratch/w/wlib.bas" <<'BAS'
library wlib
    function read_lines(t)
        return split(string(t), chr(10))
    end function

    function char_count(t)
        return t
    end function

    function folders(t)
        return t
    end function

    function count_them(t)
        return count(read_lines(t))
    end function
end library
BAS
cat >"$scratch/w/wuse.bas" <<'BAS'
load wlib from "wlib.bas"
print "inside:  " + string(wlib.count_them("a" + chr(10) + "b"))
on error goto next
r = read_lines("a" + chr(10) + "b")
if error then
  print "outside: builtin"
  error.clear()
else
  print "outside: library"
end if
on error stop
BAS
./gbasic "$scratch/w/wuse.bas" >"$scratch/w/out" 2>"$scratch/w/err"

# ONE WARNING PER COLLISION. This is the tier that catches the dedup
# swallowing: the count, not the content.
n=$(grep -c "same name as a built-in" "$scratch/w/err")
if [ "$n" = 3 ]; then
    pass "all three shadowed built-ins warn (not just the first)"
else
    fail "all three shadowed built-ins warn (got $n of 3)"
fi

# EACH WARNING NAMES ITS OWN DECLARATION. `read_lines` is on line 2, `char_count` on 6,
# `folders` on 10 -- all in wlib.bas, none of them line 1, which is where the
# `load` statement sits in the OTHER file.
for pair in read_lines:2 char_count:6 folders:10; do
    fn=${pair%%:*}; ln=${pair##*:}
    if grep -q "'$fn' from library 'wlib'.*wlib\.bas:$ln:" "$scratch/w/err"; then
        pass "the warning for '$fn' names wlib.bas:$ln, its own declaration"
    else
        got=$(grep -o "wlib\.bas:[0-9]*:[0-9]*" <<<"$(grep "'$fn' from" "$scratch/w/err")")
        fail "the warning for '$fn' names wlib.bas:$ln (got '${got:-none}')"
    fi
done

# THE MESSAGE NAMES BOTH SIDES OF THE BOUNDARY, which is the whole correction:
# a sentence true of one side and false of the other is worse than silence.
if grep -q "inside 'wlib' unqualified calls use this function" "$scratch/w/err" \
   && grep -q "outside it they use the built-in" "$scratch/w/err"; then
    pass "the message says which side of the library boundary it means"
else
    fail "the message says which side of the library boundary it means"
    grep -m1 "same name as a built-in" "$scratch/w/err"
fi

# AND THE MESSAGE MUST MATCH THE BEHAVIOUR, or it is just a different lie.
# This is the control on the tier above: it asserts what actually happens.
if grep -q "^inside:  2$" "$scratch/w/out"; then
    pass "behaviour: inside the library, its own function wins"
else
    fail "behaviour: inside the library, its own function wins ($(head -1 "$scratch/w/out"))"
fi
if grep -q "^outside: builtin$" "$scratch/w/out"; then
    pass "behaviour: outside it, the built-in wins"
else
    fail "behaviour: outside it, the built-in wins ($(sed -n 2p "$scratch/w/out"))"
fi


# IT IS A NOTE, NOT A WARNING (ratified 2026-09-01). It reports a
# DETERMINISTIC documented rule that the author may not have realised was in
# play, not a hazard -- so `on warning stop` must not turn a rule of the
# language into an error. It is still silenced by `on warning ignore`, because
# an author who turned the noise off meant all of it.
if grep -q "^note: function 'read_lines' from library 'wlib'" "$scratch/w/err"; then
    pass "the diagnostic is a note, not a warning"
else
    fail "the diagnostic is a note, not a warning"
    grep -m1 "same name as a built-in" "$scratch/w/err"
fi

printf 'on warning ignore\nload wlib from "wlib.bas"\nprint "ran"\n' >"$scratch/w/wig.bas"
./gbasic "$scratch/w/wig.bas" >/dev/null 2>"$scratch/w/eig"
if [ ! -s "$scratch/w/eig" ]; then
    pass "'on warning ignore' silences the note"
else
    fail "'on warning ignore' silences the note"
    head -1 "$scratch/w/eig"
fi

printf 'on warning stop\nload wlib from "wlib.bas"\nprint "survived"\n' >"$scratch/w/wst.bas"
if ./gbasic "$scratch/w/wst.bas" 2>/dev/null | grep -q "^survived$"; then
    pass "'on warning stop' does NOT escalate a note into an error"
else
    fail "'on warning stop' does NOT escalate a note into an error"
fi

printf 'TIER a statement at a library'"'"'s top level is refused\n'
# DOGFOOD row 7 (2026-11-07; fixed 2026-11-09). A library's body is
# declarations, and anything else there was skipped in silence: a `print`
# printed nothing, `counter = 5` left the function reading it with "undefined
# variable", a `watch` registered nothing. Each is now refused AT ITS LINE in
# the library's file, before the program runs, and the library's functions are
# not registered. Each case is one statement placed after a function, so a
# refusal that fired on the function instead would point at the wrong line.
mkdir -p "$scratch/top"
top_case() {   # name, statement, its line in the library, a hint the message must hold
    printf 'library tl\n    function get()\n        return 1\n    end function\n    %b\nend library\n' "$2" >"$scratch/top/tl.bas"
    printf 'load tl\nprogram main()\n    print "PROGRAM RAN"\n    print tl.get()\nend program\n' >"$scratch/top/m.bas"
    out=$( (cd "$scratch/top" && "$OLDPWD/gbasic" m.bas 2>&1); echo "exit=$?")
    if grep -q "^runtime error at \./tl\.bas:5:5: library tl: this statement is at the top level of the library, where it would never run" <<<"$out" &&
       grep -qF "$4" <<<"$out" &&
       ! grep -q 'PROGRAM RAN\|LIBRARY TOP' <<<"$out" &&
       grep -q 'exit=1$' <<<"$out"; then
        pass "$1 is refused at tl.bas:5:5, and the program does not run"
    else
        fail "$1"; printf '%s\n' "$out" | head -3
    fi
}
top_case "an assignment" 'counter = 5' 5 'and return the value from it'
top_case "a print" 'print "LIBRARY TOP"' 5 'Put it in a function the program calls'
top_case "a watch" 'watch counter\n        print "LIBRARY TOP"\n    end watch' 5 'a watch belongs in the function'
top_case "a dotted function" 'function o.f()\n        return 2\n    end function' 5 'attach it inside a function'
top_case "an if" 'if true then\n        print "LIBRARY TOP"\n    end if' 5 'Put it in a function the program calls'
# A window there passed --check and nothing could reach it (scifi-writer's
# findings, 2026-11-28): refused at load as a server is, and by --check, which
# ran nothing to find it before.
printf 'library tl\n    function get()\n        return 1\n    end function\n    window about( title: "About" )\n        column\n        end column\n    end window\nend library\n' >"$scratch/top/tl.bas"
out=$( (cd "$scratch/top" && "$OLDPWD/gbasic" m.bas 2>&1); echo "exit=$?")
chk=$( (cd "$scratch/top" && "$OLDPWD/gbasic" --check m.bas 2>&1); echo "exit=$?")
if grep -q '^syntax error at \./tl\.bas:5:5: a window cannot be declared inside a library: .*`about`' <<<"$out" &&
   ! grep -q 'PROGRAM RAN' <<<"$out" && grep -q 'exit=1$' <<<"$out" &&
   grep -q '"code":"GB_DIAG_WINDOW_BLOCK".*"path":"\./tl\.bas","start":{"line":5,"column":5}' <<<"$chk" &&
   grep -q 'exit=1$' <<<"$chk"; then
    pass "a window is refused at tl.bas:5:5, by a run and by --check, and the program does not run"
else
    fail "a window in a library"; printf '%s\n%s\n' "$out" "$chk" | head -4
fi
# the neighbour: a library of declarations only loads and answers
printf 'library tl\n    load xml\n    function get()\n        return 1\n    end function\n    export modifier halved for assign\n        return value / 2\n    end modifier\nend library\n' >"$scratch/top/tl.bas"
out=$( (cd "$scratch/top" && "$OLDPWD/gbasic" m.bas 2>&1) )
if [ "$out" = $'PROGRAM RAN\n1' ]; then
    pass "a library of load, function and modifier still loads and answers"
else
    fail "a library of declarations still loads"; printf '%s\n' "$out" | head -3
fi
# and every library in stdlib/ is declarations only, so each still loads
#
# A BUILD REFUSAL IS NOT A SCOPING FAILURE. What this tier is about is that a
# library's top level holds declarations only, so loading it runs nothing that
# can be refused -- but a library whose own `load` names a MODULE this binary
# was built without is refused for that, at its first line, and the tier read
# that as the library being broken: stdlib/retrieval.bas loads pg, and the
# Windows build has no libpq, so one library "was refused" on a build that is
# behaving exactly as designed (win11, 2026-12-14). The same thing happens on
# Linux under `make LIBPQ_AVAILABLE=0`, which is why the fix is not about
# Windows. Counted and named instead, the way run_library_tiers derives which
# libraries the adjacent binary can load at all.
bad=""; absent=""
for f in stdlib/*.bas; do
    n=$(basename "$f" .bas)
    printf 'load %s\nprint "ok"\n' "$n" >"$scratch/top/s.bas"
    out=$(GBASIC_PATH=stdlib timeout 20 ./gbasic "$scratch/top/s.bas" 2>&1 | tail -1)
    case "$out" in
        ok) ;;
        *"is not available in this build"*|*"requires OpenSSL"*|*"not available on Windows"*)
            absent="$absent $n" ;;
        *) bad="$bad $n" ;;
    esac
done
if [ -n "$bad" ]; then
    fail "stdlib libraries refused:$bad"
elif [ -n "$absent" ]; then
    pass "every stdlib library this build can load still loads (left out, each for a module this build lacks:$absent)"
else
    pass "every stdlib library still loads"
fi

printf 'TIER a library'"'"'s own load outside its block is named\n'
# DOGFOOD 2026-10-15 (live-list row 10). A `load dep` at the top of a library's
# FILE, above its `library` block, loads nothing for the library; the call then
# said "'dep' does not define 'answer'", which sent the reader to dep.bas, the
# innocent file. It now names the line in the calling library's file.
mkdir -p "$scratch/own"
printf 'library dep\n    function answer()\n        return 42\n    end function\nend library\n' >"$scratch/own/dep.bas"
printf 'load dep\nlibrary outer\n    function ask()\n        return dep.answer()\n    end function\nend library\n' >"$scratch/own/outer.bas"
printf 'load outer\nprint outer.ask()\n' >"$scratch/own/m.bas"
out=$( (cd "$scratch/own" && "$OLDPWD/gbasic" m.bas 2>&1) )
if grep -qF 'library `outer` cannot see `dep`: its `load dep` (./outer.bas:1) is outside the `library` block' <<<"$out" &&
   ! grep -q "does not define" <<<"$out"; then
    pass "the outside load is named at outer.bas:1, not blamed on dep.bas"
else
    fail "the outside load"; printf '%s\n' "$out" | head -3
fi
# the neighbour: the same load inside the block answers 42
printf 'library outer\n    load dep\n    function ask()\n        return dep.answer()\n    end function\nend library\n' >"$scratch/own/outer.bas"
out=$( (cd "$scratch/own" && "$OLDPWD/gbasic" m.bas 2>&1) )
[ "$out" = "42" ] && pass "the same load inside the block answers 42" || { fail "the load inside the block"; printf '%s\n' "$out" | head -3; }
# and a function that is truly missing keeps the plain sentence
printf 'library outer\n    load dep\n    function ask()\n        return dep.nothere()\n    end function\nend library\n' >"$scratch/own/outer.bas"
out=$( (cd "$scratch/own" && "$OLDPWD/gbasic" m.bas 2>&1) )
grep -qF "'dep' does not define 'nothere'" <<<"$out" && pass "a function dep truly lacks is still 'does not define'" \
    || { fail "a missing function"; printf '%s\n' "$out" | head -3; }

printf 'TIER valgrind\n'
if vg_available; then
    if ( cd tests && GBASIC_PATH=. vg_run ../gbasic library_scope_test.bas ) \
            >/dev/null 2>"$scratch/vg"; then
        pass "no definite leak or invalid access"
    else
        fail "no definite leak or invalid access"
        grep -E "definitely lost|Invalid" "$scratch/vg" | head -3
    fi
else
    pass "valgrind (SKIP: not installed)"
fi

# --- EXPORTED MODIFIERS ARE SCOPED TOO (2026-10-01) -------------------------
#
# Functions have resolved to a library's own first since d08409f. MODIFIERS were
# the half left global: an unqualified use accepted ANY library's modifier and
# took the longest match searching backwards, so last-registered won. Measured,
# two versions of one library exporting the same phrase gave BOTH importers the
# second one's -- a library written against m@1 silently ran m@2's modifier.
#
# It is the one place version coexistence was not real, which
# docs/library_distribution_design.md §5 names as the single language change its
# scheme needs. Ratified 2026-10-01.
mod_dir="$(mktemp -d)"
for v in 1 2; do
    cat >"$mod_dir/m$v.bas" <<EOF
library m
	export modifier shouted for assign
		return upper(value) + "!!$v"
	end modifier
end library
EOF
done
cat >"$mod_dir/a.bas" <<'EOF'
library a
	load m from "m1.bas" as am
	function go(s)
		r {shouted}= s
		return r
	end function
end library
EOF
cat >"$mod_dir/b.bas" <<'EOF'
library b
	load m from "m2.bas" as bm
	function go(s)
		r {shouted}= s
		return r
	end function
end library
EOF
cat >"$mod_dir/main.bas" <<'EOF'
load a from "a.bas"
load b from "b.bas"
print a.go("hi")
print b.go("hi")
EOF
mod_out="$( (cd "$mod_dir" && "$OLDPWD/gbasic" main.bas 2>/dev/null) || true )"
# THE LOAD-BEARING CHECK: each library gets the version IT asked for. Asserted as
# BOTH lines, because "a got HI!!1" alone passes on a build where first-registered
# wins globally -- which is the same defect with the other sign.
if [ "$mod_out" = "HI!!1
HI!!2" ]; then
    pass "each library resolves the modifier version it imported"
else
    fail "modifier scoping: got [$mod_out], want HI!!1 then HI!!2"
fi
rm -rf "$mod_dir"

# CONTROL 1: the root program's own load still resolves.
scope_run() { printf '%s\n' "$1" >"$scratch/ms.bas"; (GBASIC_PATH=stdlib ./gbasic "$scratch/ms.bas" 2>/dev/null) || true; }
got="$(scope_run 'load dates
d {date}= "2026-03-15"
e {end of month}= d
print e')"
[ "$got" = "2026-03-31" ] && pass "a directly loaded library's modifier resolves" \
    || fail "direct load broke: [$got]"

# CONTROL 2: THE LEAK IS CLOSED, AND THE MESSAGE SAYS WHAT TO DO. A modifier does
# NOT reach the program through an intermediate library: `load finance` no longer
# supplies `{end of month}`.
#
# THIS CONTROL WAS STALE FOR ONE COMMIT AND THE GATE CAUGHT IT. It asserted the
# fallback still worked, written when the fallback existed; 194fa27 removed the
# fallback and I did not re-run this suite, so a test was asserting behaviour the
# tree no longer had. That is the whole reason run_all exists, and it is a better
# argument for it than any I could have written.
#
# The replacement is STRONGER than what it replaces: it pins not just the refusal
# but the REMEDY, because closing the leak is what made that message reachable and
# "assign modifier not found" alone names nothing a reader can act on.
got="$(scope_run 'load finance
d {date}= "2026-03-15"
e {end of month}= d
print e')"
[ -z "$got" ] || fail "a modifier still reached through an intermediate library: [$got]"
printf 'load finance\nd {date}= "2026-03-15"\ne {end of month}= d\n' >"$scratch/ms2.bas"
msg="$( { GBASIC_PATH=stdlib ./gbasic "$scratch/ms2.bas" 2>&1 >/dev/null || true; } | grep -v 2103 | tail -1)"
case "$msg" in
    *"assign modifier not found: end of month"*"library 'dates' exports it"*"load dates"*)
        pass 'the leak is closed, and the message names the library and the load to add' ;;
    *)  fail "the refusal did not name the remedy: [$msg]" ;;
esac

# CONTROL 3: the qualified spelling, which is the migration path if the fallback
# is ever closed.
got="$(scope_run 'load dates
d {date}= "2026-03-15"
e {dates.end of month}= d
print e')"
[ "$got" = "2026-03-31" ] && pass "the qualified form {dates.end of month} resolves" \
    || fail "qualified form broke: [$got]"

# CONTROL 4: a LOCAL modifier, which has no library at all, must be unaffected.
got="$(scope_run 'modifier doubled for assign
    return value * 2
end modifier
x {doubled}= 21
print x')"
[ "$got" = "42" ] && pass "a local modifier is unaffected by library scoping" \
    || fail "local modifier broke: [$got]"

printf '\nrun_library_scope: %d checks, %d failed\n' "$checks" "$failures"
[ "$failures" -eq 0 ] || exit 1
