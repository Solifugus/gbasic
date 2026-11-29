#!/usr/bin/env bash
# WHAT A QBasic PROGRAMMER TYPES FIRST, and what gBASIC says back.
#
# `dim` has had a good answer since the beginning -- "`dim` is not a gBASIC
# statement; assign to create a variable (x = 0)" -- and the lexer comment beside
# it says why it is lexed as a keyword at all: "to be refused with advice where
# someone arriving from QBasic would type it." Every OTHER construct in that
# reader's first ten lines got `unexpected token`, or worse, advice about
# something else. That neighbouring inconsistency is what makes this a bug rather
# than a policy, the same argument run_silent_traps.sh made when `USD` raised
# four lines from the typed modifiers that printed.
#
# Measured 2026-09-30 against 0.3.0, before any of this:
#
#   7 mod 3    unknown duration unit 'mod' -- the units are year, month, week...
#   7 \ 2      unexpected token
#   2 ^ 3      unexpected token
#   7 % 3      unexpected token
#   a$ = "x"   '$' is not a money literal; write p = {USD}19.99
#   a% = 5     unexpected token
#   "a" & "b"  unexpected token
#
# `7 mod 3` is the sharpest: MOD is an INFIX OPERATOR in QBasic, so it is what a
# reader of the Core Language book types first, and being answered with seven
# duration units names nothing they wrote. The reference already knew -- "`7 mod
# 2` is duration syntax, not modulo -- `mod` is a call" -- so the page was right
# and only the binary was unhelpful.
#
# The `$` one is subtler and is the reason POSITION is a tier of its own: one
# character, two different mistakes. `$19.99` is a money guess; `a$` is a string
# sigil. Answering the second with `p {USD}= 19.99` names a remedy for a mistake
# the reader did not make.
#
# SELF-CHECKING, not golden: every one of these is a MESSAGE, and a golden
# records whatever the binary says as expected -- including advice that points at
# a function which does not exist. Which is exactly what the REMEDY tier is for.
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null

status=0
checks=0
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# Run a snippet, return the diagnostic with the file:line:col prefix stripped.
# EVERY snippet here is SUPPOSED to fail, so the run's nonzero status must not
# reach `set -e`. Under `pipefail` an unguarded `got=$(...)` on a failing pipeline
# ends the suite SILENTLY, with a green-looking scrollback and no FAIL line --
# which is exactly what the first version of this file did, and the trap
# run_http.sh records from the other direction.
say() {
    printf '%s\n' "$1" >"$tmp/p.bas"
    { ./gbasic "$tmp/p.bas" 2>&1 || true; } | head -1 | sed 's/^[^:]*:[0-9]*:[0-9]*: //'
}

want() {   # want <label> <source> <substring>
    checks=$((checks + 1))
    local got; got="$(say "$2")"
    case "$got" in
        *"$3"*) printf 'ok   %s\n' "$1" ;;
        *) printf 'MISMATCH %s\n  want substring: %s\n  got:            %s\n' "$1" "$3" "$got"; status=1 ;;
    esac
}

lacks() {  # lacks <label> <source> <substring-that-must-be-absent>
    checks=$((checks + 1))
    local got; got="$(say "$2")"
    case "$got" in
        *"$3"*) printf 'MISMATCH %s\n  must NOT contain: %s\n  got:              %s\n' "$1" "$3" "$got"; status=1 ;;
        *) printf 'ok   %s\n' "$1" ;;
    esac
}

echo "--- TIER 1: the operators name a call ---"
want 'mod word'      'print 7 mod 3'      'the remainder is mod(a, b)'
want 'MOD spelling'  'print 7 MOD 3'      "'MOD' is not an operator"
want 'xor word'      'print 7 xor 3'      'bxor(a, b)'
want 'div word'      'print 7 div 3'      'floor(a / b)'
# QBasic's print separators (2026-11-26): both said only "unexpected"
want 'print ;'        'print "a"; "b"'     "print takes one expression"
want 'print ,'        'print "a", "b"'     "print\` takes one expression; join the parts with +"
want 'print(a, b)'    'print("a", "b")'    "print\` takes one expression"
want 'backslash'     'print 7 \ 2'        'integer division is floor(a / b)'
want 'caret'         'print 2 ^ 3'        'exponentiation is pow(a, b)'
want 'percent op'    'print 7 % 3'        'the remainder is mod(a, b)'
want 'ampersand'     'print "a" & "b"'    'does not join text; use +'

# AFTER A NAME, NOT A NUMBER (2026-11-25). `7 mod 3` is read as a duration,
# which is how its hint is found; `i mod 7` is a name then a name, and said only
# `unexpected name, expecting `)`` -- the form an author actually writes, met
# writing the compiler's report. The controls: `mod` is still a usable name, and
# a stray name that is no operator keeps bison's sentence.
want 'mod after name'     'x = 5
print string(x mod 7)'                    "'mod' is not an operator in gBASIC; the remainder is mod(a, b)"
want 'MOD after name'     'x = 5
y = x MOD 2'                              "'MOD' is not an operator"
want 'xor after index'    'xs = [1]
print xs[0] xor 3'                        'bitwise XOR is bxor(a, b)'
want 'div after call'     'print len("ab") div 2'   'floor(a / b)'
lacks 'mod is still a name' 'mod = 3
print mod'                                'not an operator'
want 'other name unchanged' 'x = 1
y = x z'                                  'unexpected name, expecting end of line'

echo "--- TIER 1b: the three the first sweep missed (2026-10-04) ---"
# REPORTED BY THE BOOK, AS AN ASIDE. The Core Language session was revising the
# chapter that had complained the `^`/`%` refusals "name neither the character
# you typed nor the thing to type instead" -- 0.5.0 names both, so the complaint
# was deleted, and in writing the replacement they noticed `<>` had no sentence.
# Sweeping the rest of what a QBasic reader types found two more, so the aside
# was worth more than the chapter edit.
#
# `<>` IS NOT A TYPO, IT IS WHAT THE READER LEARNED: it is not-equal in QBasic
# and VB, so it is the likeliest of all of these to be typed, and it lexed as
# `<` then `>` and reported `unexpected OP_GT` -- naming the SECOND HALF of the
# operator and never mentioning `!=`.
#
# AND `let`/`rem` WERE WORSE THAN TERSE, THEY MISDIRECTED: both parse as the
# start of a CALL, so bison said `expecting LPAREN`, telling a beginner to add a
# parenthesis -- the one change that cannot help. `dim` has had a sentence since
# the beginning and these did not, which is what makes it an inconsistency
# rather than a policy.
want 'angle not-equal'  'print 1 <> 2'    "'<>' is not an operator; not-equal is !="
want 'let statement'    'let x = 1'       '`let` is not a gBASIC statement'
want 'rem comment'      'rem a comment'   '`rem` is not a gBASIC comment'
# Case-insensitive, because the reader's own book prints them in capitals.
want 'LET capitals'     'LET x = 1'       '`let` is not a gBASIC statement'
want 'REM capitals'     'REM a comment'   '`rem` is not a gBASIC comment'
# And the misdirection is GONE, not merely accompanied -- asserted, because
# appending a sentence while leaving `expecting LPAREN` in place would read as
# two conflicting instructions.
lacks 'let drops the paren advice'  'let x = 1'     'LPAREN'
lacks 'rem drops the paren advice'  'rem a comment' 'LPAREN'
lacks 'angle not-equal drops OP_GT' 'print 1 <> 2'  'OP_GT'

echo "--- TIER 1c: the same three AT THE PROMPT ---"
# THE PROMPT IS WHERE A BEGINNER TYPES `let`, and it is a DIFFERENT PATH: a
# chunk that does not parse is retried wrapped in `print (\n...\n)`, which makes
# the first word on the line `print` and would defeat the line-first-word scan
# these messages rest on. Measured: all three are correct, because the prompt
# reports THE ORIGINAL diagnostic when the wrapped retry also fails -- so the
# scan sees the line the author actually typed. That is the repl's documented
# rule rather than luck, and it is asserted here because nothing else would
# notice the wrapper path changing.
# THE `|| true` IS NOT DECORATION, and this file already says so twice about
# `say` above: the run is MEANT to fail, and under `pipefail` an unguarded
# pipeline ends the suite SILENTLY via `set -e` -- green-looking scrollback, no
# FAIL line. Written without it, this tier printed its own header and nothing
# else, and the suite exited 0 having skipped every tier after it. Third time in
# one file, now by me.
prompt_say() {
    { printf '%s\nquit\n' "$1" | ./gbasic --repl 2>&1 || true; } | head -1
}
pwant() {  # pwant <label> <source> <substring>
    checks=$((checks + 1))
    local got; got="$(prompt_say "$2")"
    case "$got" in
        *"$3"*) printf 'ok   %s\n' "$1" ;;
        *) printf 'MISMATCH %s\n  want substring: %s\n  got:            %s\n' "$1" "$3" "$got"; status=1 ;;
    esac
}
pwant 'prompt let'   'let x = 1'    '`let` is not a gBASIC statement'
pwant 'prompt rem'   'rem a note'   '`rem` is not a gBASIC comment'
pwant 'prompt <>'    'print 1 <> 2' "not-equal is !="
# And the position is the LINE THE AUTHOR TYPED, not the wrapper's extra line --
# the discriminator run_repl.sh records for the wrapped-retry path, where the
# original and the wrapper both say "unexpected" and only the position differs.
pwant 'prompt position' 'let x = 1'  '<prompt>:1:'

echo "--- TIER 1d: other languages' statements (the 2026-11-20 sweep) ---"
# Each was bison's own sentence naming the token after the mistake: `?` was a
# bare "unexpected token", `exit for` "unexpected FOR", `sleep 0.1`
# "unexpected NUMBER". Each beside a control that must keep working.
want 'a conditional expression' 'y = 1 > 0 ? "a" : "b"' 'gBASIC has no `c ? a : b`'
want 'exit for'      $'for each i in [1]\n    exit for\nnext' '`exit for` is not gBASIC; leave a loop with `break`'
want 'exit while'    $'while true\n    exit while\nend while' '`exit while` is not gBASIC'
want 'exit function' $'function f()\n    exit function\nend function' 'leave a function with `return`'
want 'a builtin called bare' 'sleep 0.1' '`sleep` is a function, so its arguments go in parentheses'
want 'and another'   $'x = 5\nlen x' '`len` is a function'
lacks 'another error on a print line is not called a function' $'x = 1\nprint x y' 'is a function'
want 'control: sleep(...) still runs' $'sleep(0.01)\nprint "slept"' 'slept'
want 'control: a builtin name assigned is a variable' $'max = 3\nprint max' '3'
want 'control: exit(code) is still the call' $'print "before"\nexit(0)' 'before'
# VB's trailing `_` (DOGFOOD 2026-10-15, live-list row 7): named at the line it
# broke, in brackets and out; `_` and `my_` stay names
want 'a trailing _ in brackets' $'a = [ "x", _\n  "y" ]' 'a `_` ending the line before is VB'"'"'s line continuation'
want 'a trailing _ outside them' $'x = 1 + _\n2' 'put the expression in parentheses'
want 'control: _ is a name' $'_ = 5\nprint _' '5'
lacks 'control: a name ending in _ is not a continuation' $'my_ = 3\nprint x y' 'continuation'

echo "--- TIER 2: the five type sigils ---"
for pair in 'a$ = "x":$' 'a% = 5:%' 'a! = 5:!' 'a# = 5:#' 'a& = 5:&'; do
    src="${pair%:*}"; ch="${pair##*:}"
    want "sigil $ch" "$src" "'$ch' is a type sigil; gBASIC has none"
done

echo "--- TIER 3: POSITION, asserted as a difference ---"
# One character, two mistakes. Either assertion ALONE passes on a build that
# always gives the same answer, so both are required and they must DIFFER.
want  'dollar after name' 'a$ = "x"'   'type sigil'
lacks 'dollar after name is not money advice' 'a$ = "x"' '{USD}'
want  'dollar before digits' 'p = $19.99' 'is not a money literal'
lacks 'dollar before digits is not sigil advice' 'p = $19.99' 'type sigil'
want  'percent after name' 'a% = 5'     'type sigil'
lacks 'percent after name is not operator advice' 'a% = 5' 'the remainder'
want  'percent alone'      'print 7 % 3' 'the remainder'
lacks 'percent alone is not sigil advice' 'print 7 % 3' 'type sigil'

echo "--- TIER 4: EVERY REMEDY A MESSAGE NAMES MUST RUN ---"
# A STATEMENT-SHAPED REMEDY TOO, which the function scrape below cannot see:
# the money advice named `p(USD)= 19.99`, a spelling refused since PLAT-BRACE,
# for two months with every tier green (found 2026-11-20). The statement after
# "write " is cut out of what the binary said and run.
money_fix="$(say 'p = $19.99' | sed -n 's/.*write \(.*\) -- .*/\1/p')"
printf '%s\nprint p\n' "$money_fix" >"$tmp/money_fix.bas"
if [ -n "$money_fix" ] && [ "$(./gbasic "$tmp/money_fix.bas" 2>&1)" = "19.99" ]; then
    printf 'ok  the money advice runs as written: %s\n' "$money_fix"
else
    printf 'MISMATCH the money advice does not run as written: [%s] -> %s\n' "$money_fix" "$(./gbasic "$tmp/money_fix.bas" 2>&1 | head -1)"
    status=1
fi
# THE LOAD-BEARING TIER. web.configure shipped a refusal naming a remedy that
# did not exist, and a message is the one kind of code nothing executes -- so a
# hint can rot into a lie with every other tier green.
#
# DERIVED FROM THE MESSAGES, never a hand-written list: the names are scraped out
# of what the binary just said, so renaming a remedy to something that does not
# exist fails HERE rather than being quietly re-pinned in a golden.
remedies="$(for src in 'print 7 mod 3' 'print 7 xor 3' 'print 7 div 3' \
                       'print 7 \ 2' 'print 2 ^ 3' 'print 7 % 3'; do
    say "$src"
done | grep -o '[a-z_][a-z_0-9]*(a[^)]*)' | sed 's/(.*//' | sort -u)"
remedy_count="$(printf '%s\n' "$remedies" | grep -c . || true)"
if [ "${remedy_count:-0}" -lt 4 ]; then
    # A scraper that matches nothing reports a clean run.
    printf 'MISMATCH remedy scrape found only %s names -- it stopped matching, it did not pass\n' "$remedy_count"
    status=1
else
    # The loop body runs in a SUBSHELL (it is fed by a pipe), so a failure inside
    # it cannot set `status` -- the first version printed its summary `ok` line
    # underneath a MISMATCH it had just reported. The verdict goes through a file.
    : >"$tmp/remedy_fail"
    printf '%s\n' "$remedies" | while IFS= read -r fn; do
        [ -n "$fn" ] || continue
        case "$fn" in
            floor) call="$fn(7 / 2)" ;;
            *)     call="$fn(7, 3)" ;;
        esac
        printf 'program main(args)\n  print(string(%s))\nend program\n' "$call" >"$tmp/r.bas"
        if out="$({ ./gbasic "$tmp/r.bas" 2>&1 || true; })" && [ -n "$out" ] \
           && ! printf '%s' "$out" | grep -q 'error'; then
            printf 'ok   remedy %s runs -> %s\n' "$fn" "$out"
        else
            printf 'MISMATCH remedy %s is NAMED BY A DIAGNOSTIC AND DOES NOT RUN: %s\n' "$fn" "$out"
            echo "$fn" >>"$tmp/remedy_fail"
        fi
        # ...and has_builtin must agree, since the reference tells programs to
        # probe before calling. `mod` answered FALSE here until 2026-09-30, which
        # would have made this whole file's advice unprobeable.
        printf 'program main(args)\n  if not has_builtin("%s") then print("no")\nend program\n' "$fn" >"$tmp/h.bas"
        if [ -n "$({ ./gbasic "$tmp/h.bas" 2>&1 || true; })" ]; then
            printf 'MISMATCH remedy %s is named by a diagnostic but has_builtin says false\n' "$fn"
            echo "$fn" >>"$tmp/remedy_fail"
        fi
    done
    checks=$((checks + remedy_count * 2))
    if [ -s "$tmp/remedy_fail" ]; then
        status=1
    else
        printf 'ok   all %s scraped remedies run and answer has_builtin\n' "$remedy_count"
    fi
fi

echo "--- TIER 5: CONTROLS -- what must NOT have changed ---"
# Without these, every tier above is satisfied by a build that refuses more.
want 'duration 3 days'     'print 3 days'        '3 days'
want 'duration 1 hour'     'print 1 hour'        '1 hour'
want 'duration 90 minutes' 'print 90 minutes'    '90 minutes'
want 'date + duration'     'd {date}= "2026-03-15"
print d + 5 days'                                '2026-03-20'
# A genuinely unknown unit keeps the unit message -- the operator table must not
# become "any word after a number gets advice".
want 'unknown unit kept'   'print 7 fortnights'  'unknown duration unit'
want 'unknown unit ms'     'print 7 ms'          'unknown duration unit'
# shl/shr are deliberately NOT in the table: gBASIC has no shift builtin, so
# there is nothing to name. This pins that as a decision, not an oversight.
want 'shl has no remedy'   'print 7 shl 1'       'unknown duration unit'
# THE COMPARISON OPERATORS THAT DO EXIST must be untouched: `<>` is recognised
# by ADJACENCY, so a build that caught `<` or `>` generally would pass the tier
# above while breaking every comparison in the language.
want 'less than kept'        'print 1 < 2'    'true'
want 'greater than kept'     'print 2 > 1'    'true'
want 'less or equal kept'    'print 1 <= 1'   'true'
want 'greater or equal kept' 'print 2 >= 1'   'true'
# `let` and `rem` ARE NOT RESERVED and must not become so -- the rule `sub`
# already set. A name that merely STARTS with one is an ordinary name, which is
# what the length check in syntax_error_basic_word buys.
want 'letter is a name'    'letter = 5
print letter'                                    '5'
want 'remainder is a name' 'remainder = 5
print remainder'                                 '5'
want 'let as a function'   'function let(a)
    return a + 1
end function
print let(2)'                                    '3'
# THE TWO CONTROLS BELOW REPLACE TWO THAT WERE VACUOUS, and only perturbation
# showed it -- both perturbations came back GREEN against checks written for
# them. Worth the comment because the reason is the same reason twice: THE
# HELPER ONLY RUNS ON A SYNTAX ERROR, and both originals were valid or
# error-free at the point that matters.
#
#   `letter = 5`      is VALID, so nothing ever reaches the helper -- it proves
#                     only that correct code still runs, which no perturbation
#                     here can break. The real risk of widening the length test
#                     is a SYNTAX ERROR on a line whose first word merely BEGINS
#                     with `let`, so that is what is asserted.
#   `print let(2 +)`  starts with `print`, so the line-first-word scan never
#                     sees `let` at all and the `(` discriminator is not what
#                     protects it. Only a line that BEGINS `let(` can reach it.
lacks 'letter x = 1 is not let advice' 'letter x = 1' 'not a gBASIC statement'
# `elseif`, `elsif`, `elif` and `endif` (DOGFOOD 2026-11-02): found writing a
# cookbook recipe, where `elseif r.level = 1` said `unexpected DOT, expecting
# LPAREN`; the same scan, the same `(` discriminator
want 'elseif named'  'if 1 = 2 then
    print 1
elseif 1 = 1 then
    print 2
end if'                                          'write `else if`, two words'
want 'ELSEIF capitals' 'if 1 = 2 then
    print 1
ELSEIF 1 = 1 then
    print 2
end if'                                          '`elseif` is not gBASIC'
want 'elsif named'   'if 1 = 2 then
    print 1
elsif 1 = 1 then
    print 2
end if'                                          '`elsif` is not gBASIC'
want 'elif named'    'if 1 = 2 then
    print 1
elif 1 = 1 then
    print 2
end if'                                          '`elif` is not gBASIC'
want 'endif named'   'if 1 = 1 then
    print 1
endif'                                           'an if ends with `end if`'
lacks 'elseif drops the paren advice' 'if 1 = 2 then
    print 1
elseif 1 = 1 then
    print 2
end if'                                          'LPAREN'
want 'elseif as a function' 'function elseif(a)
    return a + 1
end function
print elseif(2)'                                 '3'
lacks 'elseifs x = 1 is not elseif advice' 'elseifs x = 1' 'not gBASIC'
lacks 'let( as a statement is not let advice' 'let(2 +)' 'not a gBASIC statement'
# The operators that DO exist, and the money modifier the $ message points at.
want 'not-equal operator'  'a = 1
b = 2
print a != b'                                    'true'
want 'USD modifier works'  'p {USD}= 19.99
print p'                                         '19.99'
want 'exponent literal'    'print 1e20'          '1e+20'
want 'dim still advises'   'DIM a(5)'            'assign to create a variable'

echo "--- TIER 6: located, nonzero, nothing ran, and it reaches the sink ---"
for src in 'print 7 mod 3' 'print 7 \ 2' 'print 2 ^ 3' 'a$ = "x"' 'a% = 5' 'print "a" & "b"' \
           'print 1 <> 2' 'let x = 1' 'rem a comment'; do
    checks=$((checks + 1))
    printf 'print "RAN"\n%s\n' "$src" >"$tmp/p.bas"
    out="$(./gbasic "$tmp/p.bas" 2>&1)" && rc=0 || rc=$?
    problems=""
    [ "$rc" -ne 0 ] || problems="$problems exit=0"
    printf '%s' "$out" | grep -qE 'p\.bas:[0-9]+:[0-9]+:' || problems="$problems unlocated"
    # `grep -qx && assign` returns grep's status, and grep NOT matching is the
    # PASSING case here -- so written that way it ends the suite under set -e.
    if printf '%s\n' "$out" | grep -qx 'RAN'; then problems="$problems something-ran"; fi
    # Same trap a third time: this run is MEANT to fail, so under pipefail the
    # assignment inherits the failure and set -e ends the suite before Tier 6
    # prints anything at all.
    js="$({ ./gbasic --json-diagnostics "$tmp/p.bas" 2>&1 >/dev/null || true; } | head -1)"
    printf '%s' "$js" | python3 -c 'import sys,json; json.loads(sys.stdin.read())' 2>/dev/null \
        || problems="$problems not-json-on-sink"
    if [ -n "$problems" ]; then
        printf 'MISMATCH properties for `%s`:%s\n' "$src" "$problems"; status=1
    else
        printf 'ok   properties `%s` (located, exit %d, nothing ran, sink is JSON)\n' "$src" "$rc"
    fi
done

echo "--- TIER 7: spelled -- no bison token name reaches a reader (2026-11-20) ---"
# Every %token in src/parser.y is a keyword (the lexer's own list) or has a
# spelling in parser.y's bison_spelled table. A token with neither would print
# as `unexpected FOO_BAR`, which is the grammar's vocabulary, not the reader's.
keywords="$(sed -n 's/.*keyword_equals(start, length, "\([a-z_]*\)").*/\1/p' src/lexer.c | sort -u)"
table="$(sed -n '/bison_spelled\[\] = {/,/^};/p' src/parser.y | grep -o '{ "[A-Z_]*"' | tr -d '{" ')"
unspelled=""
for t in $(sed -n 's/^%token\( <[a-z]*>\)\? //p' src/parser.y); do
    lower="$(printf '%s' "$t" | tr 'A-Z' 'a-z')"
    if printf '%s\n' "$table" | grep -qx "$t"; then continue; fi
    if printf '%s\n' "$keywords" | grep -qx "$lower"; then continue; fi
    unspelled="$unspelled $t"
done
checks=$((checks + 1))
if [ -n "$unspelled" ]; then
    printf 'MISMATCH tokens with no spelling:%s\n' "$unspelled"; status=1
else
    printf 'ok   every token is a keyword or spelled in bison_spelled\n'
fi
# and as printed: the classic shapes, each held to what the author typed
spelled() {
    checks=$((checks + 1))
    printf '%s\n' "$2" >"$tmp/s.bas"
    # MEANT to fail: under pipefail the failure would end the suite here
    out="$({ ./gbasic "$tmp/s.bas" 2>&1 || true; } | head -1 | sed 's/^[^:]*:[0-9]*:[0-9]*: //')"
    if [ "$out" = "$3" ]; then
        printf 'ok   spelled: %s\n' "$1"
    else
        printf 'MISMATCH spelled %s: got [%s], want [%s]\n' "$1" "$out" "$3"; status=1
    fi
}
spelled 'a stray )'         ')'                        'unexpected `)`, expecting end of file'
spelled 'a keyword'         'print 1 until'            'unexpected `until`, expecting end of line'
spelled "VB's loop until"    'do'$'\n''loop until x'    '`loop` is not gBASIC; a do ends with `until <condition>` alone: drop `loop`'
spelled 'an assignment to a call' 'len(s) = 3'         'unexpected `=`, expecting end of line'
spelled 'a name where error goes' 'print to stdout, 1' 'unexpected name, expecting `error`'

printf '\nchecks: %d\n' "$checks"
if [ "$status" = 0 ]; then printf 'mismatches: 0\n'; else printf 'FAILED\n'; fi
exit "$status"
