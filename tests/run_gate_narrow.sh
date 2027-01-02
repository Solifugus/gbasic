#!/usr/bin/env bash
# The NARROW (library) gate's push authorization, which is the one piece of
# gate machinery whose failure mode is AUTHORIZING A PUSH THAT WAS NOT TESTED.
#
# Matthew approved the trade on 2027-01-01: a commit touching only libraries,
# tests, docs and examples may be pushed on `tests/run_all.sh --library`
# (minutes) instead of the full two-lane gate (hours). Three parts carry it:
#
#   tools/library_only.sh   the ONE definition of "library work"
#   tests/run_all.sh        refuses --library for a wider change; stamps
#                           gbasic-gate-narrow-lane{1,2} when it passes
#   tools/push_ready.sh     decides whether a narrow stamp SUFFICES, over
#                           everything since the last FULL gate
#
# THE CASE THIS SUITE EXISTS FOR is the last one: the decision is made over the
# whole history since the full gate, not over the top commit, so a run of
# narrow-gated commits cannot accumulate a src/ change between them that no
# full gate ever saw. That is invisible to any single-commit check and is
# exactly how this would otherwise be wrong.
#
# Everything runs in a THROWAWAY repository, so no stamp this suite writes can
# ever authorize a push of the real tree.
set -u
cd "$(dirname "$0")/.."
root="$PWD"

checks=0; failures=0
pass() { checks=$((checks+1)); printf '  ok   %s\n' "$1"; }
fail() { checks=$((checks+1)); failures=$((failures+1)); printf '  FAIL %s\n' "$1"; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# ---------------------------------------------------------------- the filter
printf 'TIER the one definition of library work\n'
inside="stdlib/chunk.bas tests/run_chunk.sh docs/x.md examples/y.bas README.md CLAUDE.md"
outside="src/eval.c include/ast.h Makefile tools/gate.sh third_party/z.c"
harness="tests/run_all.sh tests/portable.sh tests/premise.sh tests/cookbook_harness.sh tests/valgrind_tier.sh tests/build_has.sh"

bad=0
for p in $inside; do
    [ -z "$(printf '%s\n' "$p" | "$root/tools/library_only.sh")" ] || { printf '       %s was rejected and should not be\n' "$p"; bad=1; }
done
[ "$bad" = 0 ] && pass "library paths are accepted ($(printf '%s' "$inside" | wc -w) of them)" \
               || fail "library paths are accepted"

bad=0
for p in $outside; do
    [ -n "$(printf '%s\n' "$p" | "$root/tools/library_only.sh")" ] || { printf '       %s was accepted and must not be\n' "$p"; bad=1; }
done
[ "$bad" = 0 ] && pass "paths outside the allowlist are rejected ($(printf '%s' "$outside" | wc -w))" \
               || fail "paths outside the allowlist are rejected"

# THE ONE THAT LOOKS LIKE AN EXCEPTION AND IS THE RULE: these live under
# tests/, which is allowed, and are substrate, which is not.
bad=0
for p in $harness; do
    [ -n "$(printf '%s\n' "$p" | "$root/tools/library_only.sh")" ] || { printf '       the shared harness %s was accepted\n' "$p"; bad=1; }
done
[ "$bad" = 0 ] && pass "the shared harnesses under tests/ are rejected ($(printf '%s' "$harness" | wc -w))" \
               || fail "the shared harnesses under tests/ are rejected"

# Both readers must use that one definition, or they can disagree about what a
# narrow gate covers -- the gate would authorize what the push check forbids.
if command grep -q 'tools/library_only\.sh' tests/run_all.sh &&
   command grep -q 'tools/library_only\.sh' tools/push_ready.sh; then
    pass "both readers call the shared definition rather than carrying a copy"
else
    fail "both readers call the shared definition rather than carrying a copy"
fi

# ------------------------------------------------------- push authorization
printf 'TIER what a narrow stamp authorizes\n'
repo="$work/repo"
mkdir -p "$repo/tools" "$repo/src" "$repo/stdlib"
git -C "$repo" init -q
git -C "$repo" config user.email t@t; git -C "$repo" config user.name t
cp tools/push_ready.sh tools/library_only.sh "$repo/tools/"
git -C "$repo" add -A >/dev/null
git -C "$repo" -c commit.gpgsign=false commit -q -m base
base_commit="$(git -C "$repo" rev-parse HEAD)"
gitdir="$repo/.git"

commit_file() {   # $1 = path, $2 = message
    mkdir -p "$repo/$(dirname "$1")"
    printf 'x\n' >> "$repo/$1"
    git -C "$repo" add -A >/dev/null
    git -C "$repo" -c commit.gpgsign=false commit -q -m "$2"
}
stamps() {        # $1.. = "name=commit"
    rm -f "$gitdir"/gbasic-gate-*
    for kv in "$@"; do printf '%s\n' "${kv#*=}" > "$gitdir/gbasic-gate-${kv%%=*}"; done
}
ready() { ( cd "$repo" && ./tools/push_ready.sh 2>&1 ); }

# 1. no stamp at all
stamps
out="$(ready)"; rc=$?
{ [ $rc -ne 0 ] && printf '%s' "$out" | command grep -q 'NOT READY'; } \
    && pass "with no stamp at all, not ready" || { printf '%s\n' "$out" | sed 's/^/       /'; fail "with no stamp, not ready"; }

# 2. the full gate on HEAD
head="$(git -C "$repo" rev-parse HEAD)"
stamps "lane1=$head" "lane2=$head"
out="$(ready)"; rc=$?
{ [ $rc -eq 0 ] && printf '%s' "$out" | command grep -q 'READY: git push'; } \
    && pass "both lanes of the FULL gate on HEAD: ready" || { printf '%s\n' "$out" | sed 's/^/       /'; fail "full gate on HEAD: ready"; }

# 3. a library-only commit, narrow stamps, full gate one commit back
commit_file stdlib/thing.bas "a library change"
head="$(git -C "$repo" rev-parse HEAD)"
stamps "lane1=$base_commit" "lane2=$base_commit" "narrow-lane1=$head" "narrow-lane2=$head"
out="$(ready)"; rc=$?
{ [ $rc -eq 0 ] && printf '%s' "$out" | command grep -q 'NARROW'; } \
    && pass "a library-only commit on the narrow gate: ready, and it says narrow" \
    || { printf '%s\n' "$out" | sed 's/^/       /'; fail "library-only commit on the narrow gate: ready"; }

# 4. THE CASE THIS SUITE EXISTS FOR. A src/ change sits BETWEEN the full gate
#    and HEAD, under a later library-only commit whose own narrow gate passed.
#    Judged on the top commit alone this is library work and would be allowed.
commit_file src/eval.c "a runtime change nobody full-gated"
commit_file stdlib/other.bas "another library change"
head="$(git -C "$repo" rev-parse HEAD)"
stamps "lane1=$base_commit" "lane2=$base_commit" "narrow-lane1=$head" "narrow-lane2=$head"
out="$(ready)"; rc=$?
if [ $rc -ne 0 ] && printf '%s' "$out" | command grep -q 'src/eval.c'; then
    pass "a src/ change BURIED under a later library commit is caught, and named"
else
    printf '%s\n' "$out" | sed 's/^/       /'
    fail "a src/ change buried under a later library commit is caught"
fi
# and the control: the same history, judged only by its top commit, IS library
# work -- so the check above is doing the cumulative thing and not the easy one
if [ -z "$(git -C "$repo" diff --name-only HEAD~1..HEAD | "$root/tools/library_only.sh")" ]; then
    pass "  and the top commit alone reads as library work, which is why the span is what matters"
else
    fail "  the top commit alone should read as library work here"
fi

# 5. narrow stamps with no full gate on record
stamps "narrow-lane1=$head" "narrow-lane2=$head"
out="$(ready)"; rc=$?
{ [ $rc -ne 0 ] && printf '%s' "$out" | command grep -q 'no FULL gate commit is on record'; } \
    && pass "narrow stamps with no full gate on record: refused, and says why" \
    || { printf '%s\n' "$out" | sed 's/^/       /'; fail "narrow stamps with no full gate on record: refused"; }

# 6. one lane only
stamps "lane1=$base_commit" "lane2=$base_commit" "narrow-lane1=$head"
out="$(ready)"; rc=$?
[ $rc -ne 0 ] && pass "one narrow lane is not both: refused" \
              || { printf '%s\n' "$out" | sed 's/^/       /'; fail "one narrow lane is not both"; }

# 7. a dirty tree vetoes a narrow-approved push
git -C "$repo" checkout -q -- . 2>/dev/null || true
commit_file stdlib/third.bas "library"
head="$(git -C "$repo" rev-parse HEAD)"
rm -f "$gitdir"/gbasic-gate-*
printf '%s\n' "$base_commit" > "$gitdir/gbasic-gate-lane1"
printf '%s\n' "$base_commit" > "$gitdir/gbasic-gate-lane2"
git -C "$repo" -c commit.gpgsign=false log -1 --format=%H >/dev/null
# rebuild history without the src/ commit so only dirtiness can refuse
git -C "$repo" checkout -q -B clean "$base_commit"
commit_file stdlib/only.bas "library only"
head="$(git -C "$repo" rev-parse HEAD)"
stamps "lane1=$base_commit" "lane2=$base_commit" "narrow-lane1=$head" "narrow-lane2=$head"
out="$(ready)"; rc=$?
[ $rc -eq 0 ] || { printf '%s\n' "$out" | sed 's/^/       /'; fail "precondition: clean narrow history is ready"; }
printf 'uncommitted\n' >> "$repo/stdlib/only.bas"
out="$(ready)"; rc=$?
{ [ $rc -ne 0 ] && printf '%s' "$out" | command grep -q 'changes the gate did not test'; } \
    && pass "a dirty tree still refuses a narrow-approved push" \
    || { printf '%s\n' "$out" | sed 's/^/       /'; fail "a dirty tree refuses a narrow-approved push"; }

printf '\n'
if [ "$failures" -eq 0 ]; then
    printf 'PASS tests/run_gate_narrow.sh (%d checks)\n' "$checks"
    exit 0
fi
printf 'FAIL tests/run_gate_narrow.sh (%d of %d checks failed)\n' "$failures" "$checks"
exit 1
