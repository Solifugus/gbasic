#!/usr/bin/env bash
# `trace` -- spans as values (stdlib/trace.bas; the contract is
# docs/ai/FINDINGS-trace.md, agreed 2026-12-31; docs/ai_engineering_gaps.md
# §2.9 is the first consumer).
#
# THERE IS NO TRACE OBJECT BECAUSE ONE WAS MEASURED: a trace record threaded
# through open and close with its spans in an array is quadratic under value
# semantics (10,000 spans 1.2 s, 30,000 15 s), and "the caller owns an array
# the verbs mutate" is impossible, a passed array being a copy. So a span is a
# value carrying its trace id, the parent is the span the caller holds, and
# the caller keeps the list or writes each span to a sink. The shape tier
# holds that to 100,000 spans, and `trace.report` and `trace.tree` linear
# over them.
#
# EVERY FIGURE IN THE FIXTURE IS BY HAND, with time given as `at:` so the
# arithmetic is the contract's and not the clock's: a root over [0,10] with
# children [1,4], [3,6], [8,12] and one left open from 9 has self 3 (the
# clipped union is 7), two seconds of children outside, one open child; a
# sum of child durations would say 1, and so would an unclipped union.
#
# THE CONTROLS PERTURB WHAT THE CHECKS READ, each planted in a copy of the
# library where the arithmetic or the refusal lives, and each must turn a
# named check red: self by SUM instead of union; the clip dropped; an
# all-zero traceparent accepted; tracestate dropped; the attribute allowlist
# removed so a prompt gets in; an open span reported with duration 0; the
# truncation of status.message removed so a prompt planted IN A RAISE gets
# in; and the rollup summing attributes as well as metrics. A plant whose pattern no
# longer matches the source FAILS rather than passing.
#
# No module, no network (monotonic, random_bytes and hex_encode are
# unconditional builtins: checked on a make LIBCRYPTO_AVAILABLE=0 build by
# gbasic-21), no timing assertion except the shape RATIO. Tiers: fixture,
# controls, shape, check, valgrind.
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"
set -uo pipefail
cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
T="timeout -k 5 120"

# ----------------------------------------------------------------- fixture
printf 'TIER fixture (every figure by hand, time given as at:)\n'
if ! $T ./gbasic tests/trace/trace_test.bas >"$work/fx.out" 2>"$work/fx.err"; then
    head -5 "$work/fx.err"; fail "the fixture did not run"
elif [ -s "$work/fx.err" ]; then
    head -3 "$work/fx.err"; fail "the fixture wrote to stderr"
else
    n=$(sed -n 's/^checks: //p' "$work/fx.out"); bad=$(sed -n 's/^mismatches: //p' "$work/fx.out")
    if [ -z "$n" ] || [ -z "$bad" ]; then fail "the fixture did not finish"
    elif [ "$bad" != 0 ]; then grep '^MISMATCH' "$work/fx.out" | head -6; fail "$bad mismatches"
    elif [ "$n" -lt 70 ]; then fail "only $n checks ran, wanted 70"
    else pass "trace_test.bas ($n checks)"; fi
fi

# ---------------------------------------------------------------- controls
printf 'TIER controls (a planted defect each must turn a named check red)\n'
plant() {   # plant NAME 'SED-EXPR' 'GREP-PATTERN' -> $work/NAME/trace.bas
    local name="$1" expr="$2" pat="$3"
    mkdir -p "$work/$name"
    if [ "$(grep -c -- "$pat" stdlib/trace.bas)" != 1 ]; then
        fail "control $name: its pattern matches $(grep -c -- "$pat" stdlib/trace.bas) lines of stdlib/trace.bas, not 1 -- the control has rotted"; return 1
    fi
    sed -e "$expr" stdlib/trace.bas >"$work/$name/trace.bas"
    if cmp -s stdlib/trace.bas "$work/$name/trace.bas"; then fail "control $name: the edit changed nothing"; return 1; fi
}
must_fail() {   # must_fail NAME WORDS
    local name="$1" words="$2"
    GBASIC_PATH="$work/$name" $T ./gbasic tests/trace/trace_test.bas >"$work/$name.out" 2>&1
    if grep -q "^MISMATCH.*$words" "$work/$name.out"; then
        pass "control $name: caught ($(grep -c '^MISMATCH' "$work/$name.out") mismatches, one naming '$words')"
    else
        grep '^MISMATCH' "$work/$name.out" | head -3; fail "control $name: no mismatch named '$words'"
    fi
}
# self by summing the children's (clipped) intervals instead of their union
plant sum 's/^\( *\)p.self = s.duration - _union(ivs)$/\1p.self = s.duration - _sum(ivs)/; s/^    function _union(ivs)$/    function _sum(ivs)\n        t = 0\n        for each iv in ivs\n            t = t + (iv.b - iv.a)\n        end for\n        return t\n    end function\n    function _union(ivs)/' 'p.self = s.duration - _union(ivs)' \
    && must_fail sum "clipped union"
# the clip dropped: a child's interval taken as it is
plant noclip 's/^\( *\)if b > pe then$/\1if false then/' '^ *if b > pe then$' \
    && must_fail noclip "clipped union"
# an all-zero trace id accepted
plant zero 's/^\( *\)if is_unknown(match(tid, "\[1-9a-f\]")) then$/\1if false then/' 'if is_unknown(match(tid, "\[1-9a-f\]")) then' \
    && must_fail zero "all-zero trace id"
# tracestate dropped on adoption
plant nostate 's/^\( *\)ts = string(tracestate)$/\1ts = ""/' 'ts = string(tracestate)' \
    && must_fail nostate "tracestate carried"
# the allowlist removed: any key admitted, so a prompt gets in
plant allowlist 's/^\( *\)if not contains(ok, k) then$/\1if false then/' 'if not contains(ok, k) then' \
    && must_fail allowlist "unadmitted key"
# an open span reported with duration 0 instead of unknown
plant zerodur 's/^\( *\)p = _plain(s)$/\1p = _plain(s)\n\1if not s.ended then\n\1    p.duration = 0\n\1end if/' '^ *p = _plain(s)$' \
    && must_fail zerodur "self and duration unknown"
# the truncation of status.message removed: a prompt planted in a raise gets in
plant notrunc 's/^\( *\)if len(msg) > message_limit() then$/\1if false then/' 'if len(msg) > message_limit() then' \
    && must_fail notrunc "planted in a raise"
# the rollup summing attributes too
plant attrsum 's/^\( *\)p.metrics_total = _plain_metrics(_total(s.span_id, byid, kids))$/\1p.metrics_total = _plain_metrics(_total(s.span_id, byid, kids))\n\1for each cid in kids[s.span_id]\n\1    for each ak in keys(byid[cid].attributes)\n\1        p.attributes[ak] = byid[cid].attributes[ak]\n\1    end for\n\1end for/' 'p.metrics_total = _plain_metrics(_total(s.span_id, byid, kids))' \
    && must_fail attrsum "attributes do not roll up"

# ------------------------------------------------------------------- shape
printf 'TIER shape (spans flat to 100,000; report and tree linear over them)\n'
if ! premise_time_claims; then
    printf '  SKIP shape (GATE_TIME_SCALE=%s: a time ratio is not asserted on a scaled machine)\n' "${GATE_TIME_SCALE:-}"
else
    shape_ok=1
    for n in 25000 100000; do
        if ! timeout -k 5 300 ./gbasic tests/trace/shape.bas $n >"$work/shape.$n" 2>"$work/shape.err"; then
            head -3 "$work/shape.err"; fail "shape: $n spans did not run"; shape_ok=0
        fi
    done
    if [ "$shape_ok" = 1 ]; then
        read -r c25 tok25 ch25 <"$work/shape.25000"; read -r c100 tok100 ch100 <"$work/shape.100000"
        read -r b25 r25 tr25 < <(sed -n 2p "$work/shape.25000"); read -r b100 r100 tr100 < <(sed -n 2p "$work/shape.100000")
        if [ "$c100" != 100001 ] || [ "$tok100" != 100000 ] || [ "$ch100" != 100000 ]; then
            fail "shape: 100,000 spans reported as $c100 spans, $tok100 tokens, $ch100 children"
        fi
        ratio() { awk -v a="$1" -v b="$2" 'BEGIN { if (a <= 0) print 999; else printf "%.2f", b / a }'; }
        rb=$(ratio "$b25" "$b100"); rr=$(ratio "$r25" "$r100"); rt=$(ratio "$tr25" "$tr100")
        if awk -v x="$rb" -v y="$rr" -v z="$rt" 'BEGIN { exit !(x <= 8 && y <= 8 && z <= 8) }'; then
            pass "shape: 4x the spans: build ${rb}x (${b100}s), report ${rr}x (${r100}s), tree ${rt}x (${tr100}s) at 100,000"
        else
            fail "shape: 4x the spans cost build ${rb}x, report ${rr}x, tree ${rt}x (${b25}/${r25}/${tr25} -> ${b100}/${r100}/${tr100} s)"
        fi
    fi
fi

# ------------------------------------------------------------------- check
printf 'TIER check\n'
cok=1
for f in stdlib/trace.bas tests/trace/trace_test.bas tests/trace/shape.bas; do
    ./gbasic --check "$f" >"$work/check.out" 2>&1 || { head -3 "$work/check.out"; cok=0; }
done
[ "$cok" = 1 ] && pass "gbasic --check is clean on the library and the fixture" || fail "--check"

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
if ! vg_available; then
    printf '  SKIP valgrind (not installed)\n'
else
    if vg_run ./gbasic tests/trace/trace_test.bas >/dev/null 2>"$work/vg.err"; then
        pass "valgrind: no definite leak or invalid access over the fixture"
    else
        grep -E 'definitely lost|Invalid|ERROR SUMMARY' "$work/vg.err" | head -4; fail "valgrind"
    fi
fi

exit $status
