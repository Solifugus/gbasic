#!/usr/bin/env bash
# The compiler measured against the interpreter (docs/codegen_report.md): each
# program in bench/codegen run interpreted (GBASIC_COMPILE=0) and compiled
# (GBASIC_COMPILE=all), best of REPS (default 3) by wall time, with its user
# CPU and peak memory, and the two outputs held equal. Prints a table; run on
# a quiet machine (never beside a gate).
set -u
cd "$(dirname "$0")/.."
make >/dev/null || exit 1
REPS="${REPS:-3}"
export GBASIC_PATH=stdlib
printf '%-14s %9s %9s %7s %10s %10s\n' program interp_s compiled_s speedup interp_MB compiled_MB
for f in bench/codegen/*.bas; do
    name=$(basename "$f" .bas)
    for mode in 0 all; do
        best=""
        for _ in $(seq 1 "$REPS"); do
            /usr/bin/time -o "/tmp/bench_$$.t" -f '%e %M' env GBASIC_COMPILE=$mode timeout 600 ./gbasic "$f" \
                >"/tmp/bench_$$.$mode" 2>/dev/null
            read -r t m <"/tmp/bench_$$.t"
            if [ -z "$best" ] || awk "BEGIN{exit !($t < $best)}"; then best=$t; mem=$m; fi
        done
        eval "t_$mode=\$best m_$mode=\$mem"
    done
    same=same
    cmp -s "/tmp/bench_$$.0" "/tmp/bench_$$.all" || same=DIFFERENT
    printf '%-14s %9s %9s %6.2fx %10d %10d %s\n' "$name" "$t_0" "$t_all" \
        "$(awk "BEGIN{print ($t_all > 0) ? $t_0 / $t_all : 0}")" $((m_0 / 1024)) $((m_all / 1024)) \
        "$([ $same = same ] || echo "OUTPUTS DIFFER")"
done
rm -f "/tmp/bench_$$.0" "/tmp/bench_$$.all" "/tmp/bench_$$.t"
