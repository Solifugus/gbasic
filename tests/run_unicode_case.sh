#!/usr/bin/env bash
# Unicode case (docs/compatibility_1_0.md §5.2 question 36, ruled 2026-12-05):
# `upper` and `lower` use Unicode's full case mappings and `{caseless}` its full
# case folding, from src/unicode_case.h, which tools/make_unicode_case.py makes
# from the UCD it pins. They folded ASCII alone ("Émile" {caseless}= "émile"
# was false). Tiers: tables (the generator run again equals the committed
# header; skips without /usr/share/unicode at the pin), by_hand
# (tests/unicode_case/by_hand.out, worked from the tables: Final_Sigma, one
# codepoint becoming three, bytes that are not UTF-8 and an overlong form kept,
# a NUL), oracle (every codepoint whose case changes plus a sample of the
# rest, and 3000 random strings with sigma, combining marks and ß among
# letters, against Python's str.upper/lower/casefold; the census must find
# cases an ASCII fold gets wrong, or the oracle could not tell the two apart;
# skips without python3), compiled, valgrind. Headless.
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/valgrind_tier.sh"
set -u
cd "$(dirname "$0")/.."
make >/dev/null 2>&1 || { echo "FAIL run_unicode_case: build failed"; exit 1; }
status=0
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

echo "--- TIER tables ---"
if command -v python3 >/dev/null 2>&1 && [ -f /usr/share/unicode/SpecialCasing.txt ]; then
    if python3 -I tools/make_unicode_case.py >"$work/case.h" 2>"$work/gen.err"; then
        if cmp -s "$work/case.h" src/unicode_case.h; then
            echo "ok   src/unicode_case.h is what the generator makes from Unicode $(sed -n 's/^#define UNICODE_CASE_VERSION "\(.*\)"/\1/p' src/unicode_case.h)"
        else
            echo "FAIL src/unicode_case.h differs from the generator's output"; status=1
        fi
    else
        echo "SKIP tables: $(head -1 "$work/gen.err") -- NOT checked"
    fi
else
    echo "SKIP tables: no python3 or no /usr/share/unicode -- NOT checked"
fi

echo "--- TIER by_hand ---"
./gbasic tests/unicode_case/by_hand.bas >"$work/out" 2>&1
if diff -u tests/unicode_case/by_hand.out "$work/out" >"$work/diff"; then
    echo "ok   by_hand.out: names, Final_Sigma, one becoming three, bytes kept, caseless both ways"
else
    echo "FAIL by_hand.out:"; cat "$work/diff"; status=1
fi

echo "--- TIER oracle ---"
if command -v python3 >/dev/null 2>&1; then
    census=$(python3 -I tests/unicode_case/cases.py "$work/c.txt" "$work/e.txt" 2026)
    differs=$(sed -n 's/.*ascii_differs \([0-9]*\).*/\1/p' <<<"$census")
    timeout 120 ./gbasic tests/unicode_case/run.bas "$work/c.txt" >"$work/got.txt" 2>"$work/cerr"
    if cmp -s "$work/got.txt" "$work/e.txt" && [ ! -s "$work/cerr" ] && [ "${differs:-0}" -ge 1000 ]; then
        echo "ok   $census: upper, lower and caseless all as Python's"
    else
        echo "FAIL oracle ($census): $(diff "$work/e.txt" "$work/got.txt" | head -4) $(head -2 "$work/cerr")"; status=1
    fi
else
    echo "SKIP oracle: no python3 -- NOT checked against another implementation"
fi

echo "--- TIER compiled ---"
GBASIC_COMPILE=all ./gbasic tests/unicode_case/by_hand.bas >"$work/cout" 2>&1
if cmp -s tests/unicode_case/by_hand.out "$work/cout"; then
    echo "ok   compiled: the same"
else
    echo "FAIL compiled differs: $(diff tests/unicode_case/by_hand.out "$work/cout" | head -5)"; status=1
fi

echo "--- TIER valgrind ---"
if vg_available; then
    if vg_run ./gbasic tests/unicode_case/by_hand.bas >/dev/null 2>"$work/vg"; then
        echo "ok   valgrind (no definite leak or invalid access)"
    else
        echo "FAIL valgrind: $(grep -m3 'Invalid\|definitely' "$work/vg")"; status=1
    fi
else
    echo "SKIP valgrind: not installed"
fi
[ "$status" = 0 ] && echo "PASS tests/run_unicode_case.sh" || echo "FAIL tests/run_unicode_case.sh"
exit "$status"
