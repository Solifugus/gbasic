#!/usr/bin/env bash
# The compiler measured against the interpreter (docs/codegen_report.md): each
# program in bench/codegen run interpreted (GBASIC_COMPILE=0), compiled by the
# JIT (GBASIC_COMPILE=all) and built ahead of time (`gbasic --build`, run
# with GBASIC_AOT_STRICT=1 so a body it interpreted would end it), best of
# REPS (default 3) by wall time, with peak memory, and the three outputs held
# equal. Prints a table; run on a quiet machine (never beside a gate).
set -u
cd "$(dirname "$0")/.."
make >/dev/null || exit 1
REPS="${REPS:-3}"
export GBASIC_PATH=stdlib
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
printf '%-14s %9s %9s %7s %9s %7s %10s %10s %10s\n' program interp_s jit_s jit_x built_s built_x \
    interp_MB jit_MB built_MB
for f in bench/codegen/*.bas; do
    name=$(basename "$f" .bas)
    ./gbasic --build "$f" -o "$work/$name" >/dev/null 2>"$work/build.err" ||
        { printf '%-14s not built: %s\n' "$name" "$(tail -1 "$work/build.err")"; continue; }
    for mode in 0 all built; do
        best=""
        for _ in $(seq 1 "$REPS"); do
            if [ "$mode" = built ]; then
                /usr/bin/time -o "$work/t" -f '%e %M' env GBASIC_AOT_STRICT=1 timeout 600 "$work/$name" \
                    >"$work/out.$mode" 2>/dev/null
            else
                /usr/bin/time -o "$work/t" -f '%e %M' env GBASIC_COMPILE=$mode timeout 600 ./gbasic "$f" \
                    >"$work/out.$mode" 2>/dev/null
            fi
            read -r t m <"$work/t"
            if [ -z "$best" ] || awk "BEGIN{exit !($t < $best)}"; then best=$t; mem=$m; fi
        done
        eval "t_$mode=\$best m_$mode=\$mem"
    done
    same=same
    cmp -s "$work/out.0" "$work/out.all" && cmp -s "$work/out.0" "$work/out.built" || same=DIFFERENT
    printf '%-14s %9s %9s %6.2fx %9s %6.2fx %10d %10d %10d %s\n' "$name" "$t_0" "$t_all" \
        "$(awk "BEGIN{print ($t_all > 0) ? $t_0 / $t_all : 0}")" "$t_built" \
        "$(awk "BEGIN{print ($t_built > 0) ? $t_0 / $t_built : 0}")" \
        $((m_0 / 1024)) $((m_all / 1024)) $((m_built / 1024)) \
        "$([ $same = same ] || echo "OUTPUTS DIFFER")"
done
