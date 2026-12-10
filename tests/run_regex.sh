#!/usr/bin/env bash
# GATE-LANE: serial -- its shape tier times the interpreter going quadratic (16x at four times the lines alone); under the parallel lane one small run took 951 ms where it takes ~190 and the ratio fell to 7.4 (2026-12-08, as on 12-05), the machine measured and not the regex
# TEXT-0: regex in the core (docs/text_design.md §2-§3, decisions §13.D-G).
#
# The surface is a `regex` VALUE KIND plus overloads of verbs that already
# exist -- contains / replace / split -- rather than a parallel set of re_*
# builtins. Two verbs carry new names (match, match_all) because their return
# shape has no literal counterpart: a literal find yields one index, a regex
# match must yield text/start/length/groups.
#
# Tiers:
#   1. GOLDEN -- tests/regex_test.bas. Every overload is exercised in BOTH
#      modes on input where the literal and pattern answers DIFFER, so an
#      overload that silently swallowed the literal case moves the golden
#      instead of passing quietly. Also pins codepoint offsets composing with
#      mid, unknown-on-miss, the unknown-vs-"" group distinction, zero-width
#      match termination, and binary safety across an interior NUL.
#   2. FLAG MATRIX -- all four combinations of "m" and "s" for `.`, for `[^x]`
#      and for ^/$. Under POSIX it guarded a rewriting table (REG_NEWLINE
#      coupled the two flags); on PCRE2 the flags are one-to-one, and the
#      matrix stays as the proof that they are still independent.
#   3. NEGATIVE -- the error paths, each pinned to its message: an unknown
#      flag, an uncompilable pattern, and the type errors. `[\D]` and a NUL in
#      a PATTERN were refused under POSIX and are answers now (tier 6).
#   4. ACTOR ROUND-TRIP -- a regex value crossing a process boundary. It ships
#      as pattern+flags and the receiver recompiles, because a compiled
#      program holds internal pointers and is meaningless in another address
#      space.
#   5. VALGRIND -- both fixtures under valgrind. A refcounted value kind with
#      a compiled program and match data in its release path is exactly where
#      a leak or double-free would hide.
#   6. PCRE2 -- tests/regex_pcre2_test.bas (docs/regex_pcre2_design.md): what
#      the move added (\b, lazy, lookaround, backreferences, named groups,
#      ${name}/\1 in a replacement), the one silent change (leftmost-first),
#      the phantom group that went with POSIX's rewriting, the controls that
#      must not move (ASCII classes, codepoint positions), bytes, a missing
#      group in a replacement raising, and the backtracking bound.
#   7. SHAPE -- match_all and replace over one block of fixed-width lines
#      (Studio's pattern) grow with the block, not its square: PCRE2's JIT,
#      compiled for every regex since 2026-12-02 (the interpreter's cost per
#      match grew with the whole subject: 1.6 s for 12,000 lines). Its
#      control takes the JIT away (GBASIC_REGEX_JIT=0) and must go quadratic.
#      The JIT is off under valgrind, whose tier is the interpreter's.
#
# Headless, GI-independent, no display, no network. Never skips (bar valgrind).
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -u

cd "$(dirname "$0")/.."
. "$(dirname "$0")/valgrind_tier.sh"

if ! make >/dev/null 2>&1; then
    printf 'FAIL run_regex: build failed\n'
    exit 1
fi

out=$(mktemp)
err=$(mktemp)
tmp=$(mktemp -d)
trap 'rm -rf "$out" "$err" "$tmp"' EXIT

status=0

# --- Tier 1: golden -----------------------------------------------------------
printf -- '-- golden\n'
if timeout 120 ./gbasic tests/regex_test.bas >"$out" 2>"$err" </dev/null; then
    if diff -u tests/regex_test.out "$out"; then
        printf 'PASS tests/regex_test.bas\n'
    else
        printf 'FAIL tests/regex_test.bas (output differs)\n'
        status=1
    fi
else
    printf 'FAIL tests/regex_test.bas (exit)\n'
    cat "$err"
    status=1
fi

# --- Tier 2: the flag matrix --------------------------------------------------
# Each row: flags, then the expected true/false for the three probes.
#
#   dot    a.b      against "a\nb"   -- does `.` match a newline?
#   negbr  a[^x]b   against "a\nb"   -- does a negated bracket match a newline?
#   caret  ^second$ against "first\nsecond" -- are ^/$ line anchors?
#
# Expected values are PCRE semantics, which is what the surface promises:
#   "s" governs `.` alone; "m" governs ^/$ alone; neither touches [^x], which
#   always matches a newline.
printf -- '-- flag matrix (POSIX couples what gBASIC separates)\n'
cat >"$tmp/flags.bas" <<'EOF'
program main(args)
  f = args[0]
  nl = "a" + "\n" + "b"
  two = "first" + "\n" + "second"
  if f = "-" then
    print "dot=" + contains(nl, regex("a.b"))
    print "negbr=" + contains(nl, regex("a[^x]b"))
    print "caret=" + contains(two, regex("^second$"))
  else
    print "dot=" + contains(nl, regex("a.b", f))
    print "negbr=" + contains(nl, regex("a[^x]b", f))
    print "caret=" + contains(two, regex("^second$", f))
  end if
end program
EOF

flag_case() { # flags expect_dot expect_negbr expect_caret
    local f=$1 want="dot=$2
negbr=$3
caret=$4"
    if ! timeout 60 ./gbasic "$tmp/flags.bas" "$f" >"$out" 2>"$err" </dev/null; then
        printf 'FAIL flags "%s" (exit)\n' "$f"
        cat "$err"
        status=1
        return
    fi
    if [ "$(cat "$out")" = "$want" ]; then
        printf 'PASS flags %-4s dot=%-5s negbr=%-5s caret=%s\n' "\"$f\"" "$2" "$3" "$4"
    else
        printf 'FAIL flags "%s"\n  want: %s\n  got:  %s\n' \
               "$f" "$(echo "$want" | tr '\n' ' ')" "$(tr '\n' ' ' <"$out")"
        status=1
    fi
}

#                     .       [^x]    ^/$
flag_case "-"  false   true    false   # default: dot excludes \n, ^/$ anchor string
flag_case "s"  true    true    false   # s: dot admits \n
flag_case "m"  false   true    true    # m: ^/$ per line, dot still excludes \n
flag_case "ms" true    true    true    # both, independently

# --- Tier 3: negative ---------------------------------------------------------
printf -- '-- negative (each error pinned to its message)\n'
negative() { # label source expected-substring
    local label=$1 src=$2 want=$3
    printf '%s\n' "$src" >"$tmp/neg.bas"
    if timeout 60 ./gbasic "$tmp/neg.bas" >"$out" 2>"$err" </dev/null; then
        printf 'FAIL negative %-22s (expected a raise, program succeeded)\n' "$label"
        status=1
        return
    fi
    if grep -qF "$want" "$err"; then
        printf 'PASS negative %-22s %s\n' "$label" "$want"
    else
        printf 'FAIL negative %-22s\n  want substring: %s\n  got: %s\n' \
               "$label" "$want" "$(cat "$err")"
        status=1
    fi
}

negative "unknown flag" \
    'program main(args)
  print regex("a", "q")
end program' \
    "regex: unknown flag 'q'"

negative "uncompilable pattern" \
    'program main(args)
  print regex("a[")
end program' \
    "regex:"

negative "match on non-string" \
    'program main(args)
  print match(42, "a")
end program' \
    "first argument must be a string"

negative "bad pattern type" \
    'program main(args)
  print match("abc", 42)
end program' \
    "must be a string or a regex value"

negative "flags with compiled pattern" \
    'program main(args)
  print match("abc", regex("a"), "i")
end program' \
    "flags belong to regex()"

negative "contains bad needle" \
    'program main(args)
  print contains("abc", 42)
end program' \
    "expects a string or regex needle"

# --- Tier 4: actor round-trip -------------------------------------------------
# A regex crossing a process boundary must arrive matching identically. It
# cannot travel as a compiled program (regex_t holds internal pointers), so this
# proves the pattern+flags representation actually reconstitutes.
printf -- '-- actor round-trip (recompiled on the far side)\n'
. tests/build_has.sh
if ! build_has actors; then
    printf 'SKIP actor round-trip (actors are not available on this platform)\n'
else
cat >"$tmp/actor.bas" <<'EOF'
' Mailbox loopback: the value is serialized, crosses a real socket, and is
' deserialized -- the same path a spawned actor's message takes.
send(self(), regex("hello", "i"))
r = receive()
' It must BEHAVE as a regex on arrival, not merely survive as some value: the
' flags have to have made the trip too, which the case-insensitive hit proves.
print("round-trip=" + type(r) + "," + contains("HELLO", r) + "," + contains("nope", r) + "," + (r = regex("hello", "i")))
EOF
if timeout 60 ./gbasic "$tmp/actor.bas" >"$out" 2>"$err" </dev/null; then
    if [ "$(cat "$out")" = "round-trip=regex,true,false,true" ]; then
        printf 'PASS actor round-trip\n'
    else
        printf 'FAIL actor round-trip: %s\n' "$(cat "$out")"
        status=1
    fi
else
    printf 'FAIL actor round-trip (exit)\n'
    cat "$err"
    status=1
fi
fi   # build_has actors

# --- Tier 5: valgrind ---------------------------------------------------------
if vg_available; then
    if vg_run ./gbasic tests/regex_test.bas >"$out" 2>"$err" </dev/null; then
        if diff -q tests/regex_test.out "$out" >/dev/null; then
            printf 'PASS valgrind tests/regex_test.bas\n'
        else
            printf 'FAIL valgrind tests/regex_test.bas (output differs under valgrind)\n'
            status=1
        fi
    else
        printf 'FAIL valgrind tests/regex_test.bas\n'
        cat "$err"
        status=1
    fi
else
    printf 'SKIP valgrind (not installed)\n'
fi

# --- Tier 6: PCRE2 -----------------------------------------------------------
# The fallback tier that stood here compiled the no-REG_STARTEND path musl took;
# PCRE2 takes a length, so that path is gone and a NUL in the subject is
# asserted directly. The backtracking bound must RAISE QUICKLY: timed from
# outside, since a hang is what it exists to prevent.
start=$SECONDS
if timeout 60 ./gbasic tests/regex_pcre2_test.bas >"$out" 2>"$err" </dev/null; then
    took=$((SECONDS - start))
    if grep -q '^mismatches: 0$' "$out" \
       && [ "$(sed -n 's/^checks: //p' "$out")" -ge 47 ] && [ ! -s "$err" ]; then
        printf 'PASS tests/regex_pcre2_test.bas (%s checks, %ss)\n' "$(sed -n 's/^checks: //p' "$out")" "$took"
    else
        printf 'FAIL tests/regex_pcre2_test.bas\n'
        grep -E '^MISMATCH|^checks|^mismatches' "$out"
        cat "$err"
        status=1
    fi
    if [ "$took" -gt 20 ]; then
        printf 'FAIL the backtracking bound took %ss -- it is meant to stop a hang, not to be one\n' "$took"
        status=1
    fi
else
    printf 'FAIL tests/regex_pcre2_test.bas (exit or timeout)\n'
    tail -3 "$out"; cat "$err"
    status=1
fi
if vg_available; then
    if vg_run ./gbasic tests/regex_pcre2_test.bas >"$out" 2>"$err" </dev/null \
       && grep -q '^mismatches: 0$' "$out"; then
        printf 'PASS valgrind tests/regex_pcre2_test.bas\n'
    else
        printf 'FAIL valgrind tests/regex_pcre2_test.bas\n'
        grep -E '^MISMATCH' "$out"; tail -20 "$err"
        status=1
    fi
fi

# --- Tier 6: shape -------------------------------------------------------------
# match_all over ONE block of fixed-width lines grows with the block, not its
# square (Studio, 2026-12-01: 13 s over 1 MB, 9 ms line by line). PCRE2's
# interpreter spent per match in proportion to the whole subject on this
# pattern -- a C probe of PCRE2 alone showed it -- and its JIT does not. Four
# times the lines must cost under eight times as much; the CONTROL, with the
# JIT taken away (GBASIC_REGEX_JIT=0), must cost more than that, or this
# tier could not tell them apart.
printf -- '-- shape (a block four times the size, under eight times the time)\n'
# WHETHER PCRE2 HAS ITS JIT HERE, asked of the library: Ubuntu's PCRE2 10.42
# for riscv64 is built without it (pcre2test -C jit: 0; the HiFive P550,
# 2026-12-09), and with no JIT every match is the interpreter's, so the shape
# below cannot hold and is not this tree's to fix.
jit_here=1
if command -v cc >/dev/null 2>&1; then
    printf '#define PCRE2_CODE_UNIT_WIDTH 8\n#include <pcre2.h>\n#include <stdio.h>\nint main(void){uint32_t j=0;pcre2_config(PCRE2_CONFIG_JIT,&j);printf("%%u\\n",j);return 0;}\n' \
        > "$tmp/jitq.c"
    if cc -o "$tmp/jitq" "$tmp/jitq.c" -lpcre2-8 2>/dev/null && [ "$("$tmp/jitq")" = 0 ]; then
        jit_here=0
    fi
fi
if [ "$jit_here" = 0 ]; then
    printf 'SKIP shape (this PCRE2 has no JIT, so every match is interpreted: a long subject costs its quadratic time here -- NOT measured)\n'
else
ms() {   # milliseconds for one run of the shape fixture: $1 lines, $2 jit
    local s e
    s=$(date +%s%N)
    GBASIC_REGEX_JIT="$2" ./gbasic tests/regex_shape.bas "$1" >/dev/null 2>&1
    e=$(date +%s%N)
    echo $(( (e - s) / 1000000 ))
}
# THE FASTEST OF THREE: under the gate's parallel load one run of the small
# control took 987 ms where it takes ~190 alone, and the ratio fell to 7 (lane
# 1, 2026-12-05). A load spike only ever adds time, so the minimum is the
# measurement.
best() {   # the fastest of three runs: $1 lines, $2 jit
    local a b c
    a=$(ms "$1" "$2"); b=$(ms "$1" "$2"); c=$(ms "$1" "$2")
    [ "$b" -lt "$a" ] && a=$b
    [ "$c" -lt "$a" ] && a=$c
    echo "$a"
}
small=$(best 8000 1); big=$(best 32000 1)
# THE CONTROL AT 6000 AND 24000 LINES, not 3000 and 12000: a 3000-line run
# is ~180 ms, mostly starting up, and in the gate's serial lane it took 428 ms
# against 12000's 2861 -- 6.7x, under the 8 a quadratic clears by far alone
# (178 -> 2340, 13x; 611 -> 9239 at these sizes, 15x; 2026-12-08)
csmall=$(best 6000 0); cbig=$(best 24000 0)
if [ $(( big )) -lt $(( small * 8 )) ] && [ $(( cbig )) -gt $(( csmall * 8 )) ]; then
    printf 'PASS shape: 8000 lines %s ms, 32000 %s ms; the interpreter (control) 6000 %s ms, 24000 %s ms\n' \
        "$small" "$big" "$csmall" "$cbig"
else
    printf 'FAIL shape: 8000 lines %s ms, 32000 %s ms; the interpreter (control) 6000 %s ms, 24000 %s ms\n' \
        "$small" "$big" "$csmall" "$cbig"
    status=1
fi
fi

exit "$status"
