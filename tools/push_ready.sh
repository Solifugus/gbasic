#!/usr/bin/env bash
# May this commit be pushed? (Matthew, 2026-11-28: push at most once a day,
# after a FULL gate.) Yes only when both lanes of the full gate passed on HEAD
# with a clean tree -- tests/run_all.sh writes the stamps, a routine or narrowed
# run never does -- and the tree is still clean. It pushes nothing: the push is
# its own command, never chained to a gate.
set -u
cd "$(dirname "$0")/.."
dir="$(git rev-parse --git-dir)" || exit 2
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
