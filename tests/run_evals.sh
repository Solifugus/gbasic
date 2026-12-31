#!/usr/bin/env bash
# `evals` -- an evaluation harness: a dataset of cases, a run of each through
# a pipeline, scores by exact match, by a function or by a model as judge,
# the judge checked against people by kappa, and two versions compared
# paired (stdlib/evals.bas; docs/ai_engineering_gaps.md §2.8).
#
# NO MODEL IS CALLED. The judge's answers are llm.replay fixtures under
# tests/evals/replay, recorded by tests/evals/make_fixtures.bas from the
# prompts the scorer itself sends (evals.judge_prompt), and the `recorded`
# tier re-records them into a scratch directory and holds the committed set
# to it byte for byte, so a change to the judge's prompt is a deliberate
# rebaseline and not a silent miss. The fixture's own proof that no request
# leaves the machine is replay's refusal: a judge pointed at a directory with
# no fixtures is refused at its first request, and a case whose pipeline
# raised has NO fixture, so the only way the judge tier passes is that such a
# case is never put to the judge.
#
# EVERY FIGURE IS WORKED BY HAND in tests/evals/evals_test.bas before it was
# run: kappa 8/13 from the two label vectors, a sign test of 2 against 1 as
# p = 1 and of 4 against 0 as p = 1/8, means as fractions. The second run is
# over the cases in REVERSE order, so a comparison that paired by position
# would pair add with boom; and the controls plant exactly the defects a
# green run would hide: a comparison paired by position, a raised case
# scored unknown instead of 0, a judge's off-scale score accepted, a
# disagreement list never filled -- each must turn a named check red.
#
# No timing tier: nothing here waits, so nothing here can pass for the
# wrong reason under load. Skips when the build has no webclient, which llm
# loads. Tiers: fixture, recorded, controls, check, valgrind.
. "$(dirname "$0")/portable.sh"
set -uo pipefail
cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
. tests/build_has.sh
if ! build_has webclient; then
    printf 'SKIP tests/run_evals.sh (this build has no webclient, which llm loads and evals loads llm)\n'
    exit 0
fi
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
T="timeout -k 5 120"

# ----------------------------------------------------------------- fixture
printf 'TIER fixture (every figure by hand; the judge from recorded replies)\n'
fixture() {   # fixture LABEL MIN_CHECKS [LIBDIR] -> 0 if clean
    local label="$1" min="$2" lib="${3:-stdlib}"
    if ! GBASIC_PATH="$lib" $T ./gbasic tests/evals/evals_test.bas >"$work/fx.out" 2>"$work/fx.err"; then
        head -5 "$work/fx.err"; fail "$label: the fixture did not run"; return 1
    fi
    if [ -s "$work/fx.err" ]; then head -3 "$work/fx.err"; fail "$label: the fixture wrote to stderr"; return 1; fi
    local n bad
    n=$(sed -n 's/^checks: //p' "$work/fx.out"); bad=$(sed -n 's/^mismatches: //p' "$work/fx.out")
    if [ -z "$n" ] || [ -z "$bad" ]; then fail "$label: the fixture did not finish"; return 1; fi
    if [ "$bad" != 0 ]; then grep '^MISMATCH' "$work/fx.out" | head -6; fail "$label: $bad mismatches"; return 1; fi
    if [ "$n" -lt "$min" ]; then fail "$label: only $n checks ran, wanted $min"; return 1; fi
    pass "$label ($n checks)"
}
fixture "evals_test.bas" 80

# ---------------------------------------------------------------- recorded
printf 'TIER recorded (the committed judge fixtures are what the recorder writes today)\n'
mkdir "$work/replay"
if ! $T ./gbasic tests/evals/make_fixtures.bas "$work/replay" >"$work/rec.out" 2>"$work/rec.err"; then
    head -5 "$work/rec.err"; fail "the recorder did not run"
elif ! diff -r tests/evals/replay "$work/replay" >"$work/rec.diff"; then
    head -8 "$work/rec.diff"; fail "the committed fixtures differ from what the recorder writes (a prompt change is a rebaseline: rerun make_fixtures.bas into tests/evals/replay on purpose)"
else
    n=$(ls "$work/replay" | wc -l | tr -d ' ')
    [ "$n" -ge 9 ] && pass "$(cat "$work/rec.out"), identical to the committed $n" || fail "only $n fixtures recorded"
fi
# a committed fixture nothing records would be a reply the judge could give
# that no test ever decided
for f in tests/evals/replay/*.json; do
    [ -f "$work/replay/$(basename "$f")" ] || fail "committed fixture $(basename "$f") is not one the recorder writes"
done

# ---------------------------------------------------------------- controls
printf 'TIER controls (a planted defect each must turn a named check red)\n'
plant() {   # plant NAME 'SED-EXPR' 'GREP-PATTERN' -> $work/NAME/evals.bas (+ llm, stats beside it)
    local name="$1" expr="$2" pat="$3"
    mkdir -p "$work/$name"
    if [ "$(grep -c -- "$pat" stdlib/evals.bas)" != 1 ]; then
        fail "control $name: its pattern matches $(grep -c -- "$pat" stdlib/evals.bas) lines of stdlib/evals.bas, not 1 -- the control has rotted"; return 1
    fi
    sed -e "$expr" stdlib/evals.bas >"$work/$name/evals.bas"
    if cmp -s stdlib/evals.bas "$work/$name/evals.bas"; then fail "control $name: the edit changed nothing"; return 1; fi
    cp stdlib/llm.bas stdlib/stats.bas stdlib/matrix.bas "$work/$name/"
}
must_fail() {   # must_fail NAME WORDS -- the fixture under the planted library must report a MISMATCH naming WORDS
    local name="$1" words="$2"
    GBASIC_PATH="$work/$name" $T ./gbasic tests/evals/evals_test.bas >"$work/$name.out" 2>&1
    if grep -q "^MISMATCH.*$words" "$work/$name.out"; then
        pass "control $name: caught ($(grep -c '^MISMATCH' "$work/$name.out") mismatches, one naming '$words')"
    else
        grep '^MISMATCH' "$work/$name.out" | head -3; fail "control $name: no mismatch named '$words'"
    fi
}
# a comparison paired by POSITION: the second run's score for a case is read
# at the first run's index
# (the first draft of this control re-paired only the t-test's vector and
# left the by-id maps alone, so `changed` and the means were right by another
# route and the fixture stayed green: the plant has to go where the pairing
# IS, the map every comparison reads)
plant position 's/^\( *\)out\[string(c.id)\] = c.score$/\1out[string(count(keys(out)))] = c.score/' 'out\[string(c.id)\] = c.score' \
    && must_fail position "paired by id"
# a raised case scored unknown, as if the judge had failed, not the pipeline
plant raised 's/^\( *\)s.reason = "the pipeline raised: " + c.error$/\1s.reason = "the pipeline raised: " + c.error\n\1s.score = unknown/' 's.reason = "the pipeline raised: " + c.error' \
    && must_fail raised "v1 summary"
# the scale not checked: a judge's 2 taken as a score
plant offscale 's/if type(s) != "number" or not contains(j.scale, s) then/if type(s) != "number" then/' 'if type(s) != "number" or not contains(j.scale, s) then' \
    && must_fail offscale "off the scale"
# the disagreements never listed
plant silent 's/^\( *\)append(dis, { id: c.id, judge: scores\[k\], human: human\[k\] })$/\1dis = dis/' 'append(dis, { id: c.id, judge: scores\[k\], human: human\[k\] })' \
    && must_fail silent "disagreement named"
# the sign test's tail not doubled
plant onesided 's/p = 2 \* stats.binom_cdf(k, n, 0.5)/p = stats.binom_cdf(k, n, 0.5)/' 'p = 2 \* stats.binom_cdf(k, n, 0.5)' \
    && must_fail onesided "2/16"

# ------------------------------------------------------------------- check
printf 'TIER check (the library and its fixtures resolve every call before running)\n'
cok=1
for f in stdlib/evals.bas tests/evals/evals_test.bas tests/evals/make_fixtures.bas; do
    if ! ./gbasic --check "$f" >"$work/check.out" 2>&1; then head -3 "$work/check.out"; cok=0; fi
done
[ "$cok" = 1 ] && pass "gbasic --check is clean on the library, the fixture and the recorder" || fail "--check"

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
if ! vg_available; then
    printf '  SKIP valgrind (not installed)\n'
else
    if vg_run ./gbasic tests/evals/evals_test.bas >/dev/null 2>"$work/vg.err"; then
        pass "valgrind: no definite leak or invalid access over the fixture"
    else
        grep -E 'definitely lost|Invalid|ERROR SUMMARY' "$work/vg.err" | head -4; fail "valgrind"
    fi
fi

exit $status
