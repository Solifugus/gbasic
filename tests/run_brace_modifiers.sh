#!/usr/bin/env bash
# PLAT-BRACE — modifier clauses in braces (docs/brace_modifier_design.md).
#
# The paren spelling made `name(caseless) = "joe"` and `kind(x) = "record"` the
# same tokens in the same order, so the parser had to GUESS which was a clause
# and which was a call. `modifier_lparen_ahead` was ninety lines of lookahead
# doing that guessing, and its own comment admitted the identifier-argument
# case could not be closed at token delivery.
#
# A brace cannot open a call, so there is nothing to guess. This suite is
# therefore two claims:
#
#   forms     every modifier position works in the new spelling
#   residual  the case that could not be fixed now parses as an ordinary call
#
# The second is the point of the whole change: it was pinned as a permanent
# defect in tests/negative_clause_residual.bas, and it is now a passing case.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null

scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }

for name in forms residual stages; do
    GBASIC_PATH=stdlib ./gbasic "tests/brace_modifiers/$name.bas" \
        >"$scratch/got" 2>"$scratch/err" \
        || fail "$name (exited nonzero: $(cat "$scratch/err"))"
    diff -u "tests/brace_modifiers/$name.out" "$scratch/got" \
        || fail "$name (output diverged)"
    # A COVERAGE FLOOR for the self-checking fixture, because a golden that
    # matches proves only that the output did not change -- a fixture whose
    # checks stopped running would match a golden regenerated from it.
    if [ "$name" = stages ]; then
        n_ok="$(grep -c '^ok' "$scratch/got" || true)"
        [ "$n_ok" -ge 34 ] \
            || fail "stages ran only $n_ok checks, wanted at least 34"
        grep -q MISMATCH "$scratch/got" \
            && fail "stages disagreed with itself"
    fi
    printf 'PASS %s\n' "$name"
done

# --- the retired spelling is refused, and says what replaced it -------------
printf 'program main( args )\n    p(USD) = 19.95\nend program\n' >"$scratch/old.bas"
if ./gbasic "$scratch/old.bas" >/dev/null 2>"$scratch/err"; then
    fail "paren form (must be refused)"
fi
grep -qiE "syntax error|parse error|modifier" "$scratch/err" \
    || fail "paren form (unhelpful refusal: $(cat "$scratch/err"))"
printf 'PASS paren_form_refused\n'

# --- and the guesser is gone from the source, not merely unused ------------
grep -q "modifier_lparen_ahead" src/parser.y \
    && fail "modifier_lparen_ahead still present: the guess is what this change removes"
printf 'PASS guesser_removed\n'

# --- so is the machinery it drove -----------------------------------------
# The design doc's cost argument was that a clause passed through three separate
# string scanners. Deleting the caller left two of them compiling but
# unreachable: the lexer's raw `(...)` span mode (TOKEN_MOD_CONTENT) and the
# parser's source-wide `function NAME` pre-scan. Dead code that still parses is
# how a retired construct comes back.
for symbol in TOKEN_MOD_CONTENT modifier_content_mode lexer_begin_modifier_content; do
    grep -rq "$symbol" src/lexer.c include/lexer.h \
        && fail "$symbol survives: the paren clause's lexer mode is unreachable, and must be gone"
done
grep -q "source_declares_function" src/parser.y \
    && fail "source_declares_function survives: nothing calls it since the guesser went"
printf 'PASS machinery_removed\n'

# --- valgrind, because a clause is now a HEAP CHAIN ------------------------
#
# A modifier use went from two strings to a chain malloc'd per stage, and the
# free path is where that goes wrong silently: a leaked stage changes no answer.
# It DID go wrong -- 8 blocks, 320 direct bytes, caught the moment stages
# shipped -- because three places store a modifier use and only ONE of them
# called `ast_free_modifier_use`; the binary (comparison lens) and assign
# (clause) sites open-coded `free(library); free(name);`, so the shape change
# was applied once and missed twice. PLAT-OPTPARAM's lesson, where an unfreed
# parser field turned 22 suites red on their own valgrind tiers.
#
# Both open-coded sites go through the helper now, and this tier is here so the
# next shape change cannot repeat it.
printf 'TIER valgrind\n'
if command -v valgrind >/dev/null 2>&1; then
    vg_fail=0
    for name in stages forms residual; do
        if ! GBASIC_PATH=stdlib valgrind --error-exitcode=9 \
                --errors-for-leak-kinds=definite --leak-check=full -q \
                ./gbasic "tests/brace_modifiers/$name.bas" \
                >/dev/null 2>"$scratch/vg"; then
            printf 'FAIL valgrind %s\n' "$name"
            head -12 "$scratch/vg"
            vg_fail=1
        fi
    done
    [ "$vg_fail" = 0 ] || exit 1
    printf 'PASS valgrind (no definite leak or invalid access over 3 fixtures)\n'
else
    printf 'PASS SKIP (valgrind unavailable)\n'
fi

printf 'run_brace_modifiers: 7 cases passed\n'
