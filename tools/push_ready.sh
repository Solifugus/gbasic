#!/usr/bin/env bash
# May this commit be pushed? (Matthew, 2026-11-28: push at most once a day,
# after a FULL gate.) Yes only when both lanes of the full gate passed on HEAD
# with a clean tree -- tests/run_all.sh writes the stamps, a routine or narrowed
# run never does -- and the tree is still clean. It pushes nothing: the push is
# its own command, never chained to a gate.
set -u
cd "$(dirname "$0")/.."
dir="$(git rev-parse --git-common-dir)" || exit 2   # shared: a worktree gate stamps there
head="$(git rev-parse HEAD)"
ok=1
for lane in lane1 lane2; do
    got="$(cat "$dir/gbasic-gate-$lane" 2>/dev/null || true)"
    if [ "$got" = "$head" ]; then
        printf 'ok   %s of the full gate passed on %s\n' "$lane" "$(printf '%s' "$head" | cut -c1-10)"
    else
        printf 'NO   %s of the full gate has not passed on HEAD (last: %s)%s\n' "$lane" \
            "$(printf '%s' "${got:-never}" | cut -c1-10)" \
            "$([ "$lane" = lane2 ] && printf ' -- GBASIC_COMPILE=all tests/run_all.sh')"
        ok=0
    fi
done
# THE NARROW GATE, accepted only for a history that is entirely library work.
# tests/run_all.sh --library stamps separately and claims nothing about
# sufficiency; the decision is here, and it is made over EVERYTHING SINCE THE
# LAST FULL GATE, not over the top commit. Three narrow-gated commits cannot
# accumulate a src/ change between them that no full gate ever saw.
if [ "$ok" = 0 ]; then
    n1="$(cat "$dir/gbasic-gate-narrow-lane1" 2>/dev/null || true)"
    n2="$(cat "$dir/gbasic-gate-narrow-lane2" 2>/dev/null || true)"
    full="$(cat "$dir/gbasic-gate-lane1" 2>/dev/null || true)"
    full2="$(cat "$dir/gbasic-gate-lane2" 2>/dev/null || true)"
    if [ "$n1" = "$head" ] && [ "$n2" = "$head" ]; then
        if [ -z "$full" ] || [ "$full" != "$full2" ] || ! git cat-file -e "$full^{commit}" 2>/dev/null; then
            printf 'NO   the narrow gate passed, but no FULL gate commit is on record to measure it against\n'
        else
            wider="$(git diff --name-only "$full..$head" 2>/dev/null | tools/library_only.sh)"
            if [ -z "$wider" ]; then
                printf 'ok   both lanes of the NARROW (library) gate passed on %s\n' "$(printf '%s' "$head" | cut -c1-10)"
                printf 'ok   and every change since the last full gate (%s) is library work\n' \
                    "$(printf '%s' "$full" | cut -c1-10)"
                ok=1
            else
                printf 'NO   the narrow gate is not enough: these changed since the full gate on %s\n' \
                    "$(printf '%s' "$full" | cut -c1-10)"
                printf '%s\n' "$wider" | head -10 | sed 's/^/       /'
            fi
        fi
    fi
fi

dirty="$(git status --porcelain 2>/dev/null | grep -v '__pycache__/decode_v3\.cpython' || true)"
if [ -n "$dirty" ]; then
    printf 'NO   the tree has changes the gate did not test:\n%s\n' "$(printf '%s\n' "$dirty" | head -10 | sed 's/^/       /')"
    ok=0
fi
up="$(git rev-parse --verify --quiet '@{upstream}' 2>/dev/null || true)"
if [ -n "$up" ] && [ "$up" = "$head" ]; then
    printf 'note nothing to push: HEAD is already upstream\n'
fi
if [ "$ok" = 1 ]; then
    printf 'READY: git push\n'
    exit 0
fi
printf 'NOT READY\n'
exit 1
