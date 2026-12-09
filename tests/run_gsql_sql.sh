#!/bin/bash
# G-SQL's SQL LAYER (include/gsql_sql.h; src/gsql/sql_parse.c, sql_plan.c,
# sql_exec.c; src/modules/gsql.c; docs/gsql_sql_design.md), PHASE 1's THIRD
# INCREMENT: parser, planner, executor and EXPLAIN, run as the owner's service,
# and the increment that links G-SQL into ./gbasic (`gbasic --gsql-owner`).
#
# EVERY OPERATOR IS gBASIC'S: the host evaluates `=`, `<`, `+`, `and` as
# two-operand gBASIC templates parsed by gBASIC's parser, so the semantics
# tier links libgbasic.a and runs against the interpreter itself. What is
# SQL's own (IS NULL, ||, IN, BETWEEN, LIKE, CASE, COALESCE, NULLIF, WHERE
# keeping only true, no implicit casts) is the SQL layer's, in C.
#
# TIERS:
#   parse        a corpus printed back in canonical form, and refusals each with
#                its position; no store, no interpreter
#   semantics    statements in process against the interpreter's host, every
#                answer written by hand (tests/gsql/gen_sql_cases.py), each
#                refusal pinned to a phrase of its cause
#   valgrind     the semantics tier again, no invalid access, no definite leak
#   spilled      the semantics tier with every ORDER BY on disk, with floors on
#                the sorts spilled and the runs written
#   differential random rows and predicates, each query run with access paths
#                and forced to a scan: identical answers, with a census floor
#                so a planner that never seeks cannot pass by agreeing; a
#                forced scan also keeps FROM's order, so a join whose order row
#                counts chose is compared with the order written, and a floor
#                requires that some were (docs/gsql_rowcount_design.md)
#   window differential  random rows and windows, every answer computed by
#                SQLite (tests/gsql/gen_window_diff.py), with a census floor
#   recursive differential  random graphs, cycles included, and WITH
#                RECURSIVE queries, every answer computed by SQLite
#                (tests/gsql/gen_recursive_diff.py)
#   grouping sets differential  ROLLUP, CUBE and GROUPING SETS against the
#                UNION ALL of one GROUP BY per set, run by SQLite
#                (tests/gsql/gen_rollup_diff.py)
#   set operations differential  DISTINCT and the set operations against
#                SQLite and the multiset definition, in memory and spilled, and
#                in the same order spilled (tests/gsql/gen_setop_diff.py)
#   cascade and upsert differential  ON DELETE CASCADE chains, a table
#                referencing itself, and INSERT ... ON CONFLICT, each statement
#                run by SQLite first and every table read back after it
#                (tests/gsql/gen_dml_diff.py)
#   order cost   a join written large-first, chosen order against FROM's, as a
#                ratio, the answers equal and the plan really reordered
#   order        which table a join reads first, asked of EXPLAIN: smallest
#                first with an index, the smaller hashed without one, a LEFT
#                join and a derived table in FROM's order, a well-written join
#                left alone, and the estimates against the true counts
#   owner        `gbasic --gsql-owner` started by the client, end to end
#   leftovers    no owner outlives the suite, read-only
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"    # premise_leak_scan
. "$(dirname "$0")/valgrind_tier.sh"
set -uo pipefail
cd "$(dirname "$0")/.."

work="$(mktemp -d)"
rt="$(mktemp -d /tmp/gsql-rt.XXXXXX)"
chmod 700 "$rt"
cleanup() {
    rm -rf "$work" "$rt"
}
trap cleanup EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

CC=${CC:-cc}
if ! command -v "$CC" >/dev/null 2>&1; then
    printf 'SKIP run_gsql_sql (no C compiler -- the SQL layer was NOT measured)\n'
    exit 0
fi
FLAGS="-std=c11 -Wall -Wextra -Wpedantic -Werror -Iinclude -Isrc/gsql"
ENGINE="src/gsql/lsm.c src/gsql/lease.c src/gsql/store_common.c src/gsql/store_util.c src/gsql/io.c"
LAYER="src/gsql/v3.c src/gsql/table.c src/gsql/hnsw.c src/gsql/xsort.c src/gsql/key.c src/gsql/wire.c"
SAN=""
printf 'int main(void){return 0;}\n' > "$work/probe.c"
# A SANITIZER MUST RUN, NOT ONLY BUILD: on riscv64 GCC 13's AddressSanitizer
# builds and then cannot start any program on a kernel using sv48 (its shadow
# assumes sv39), and every tier died in the sanitizer's own start-up as
# "the sanitizers objected" (2026-11-10). So the probe is run, and without a
# working ASan this says so and keeps UBSan.
if "$CC" -fsanitize=address,undefined -o "$work/probe" "$work/probe.c" 2>/dev/null &&
   "$work/probe" >/dev/null 2>&1; then
    SAN="-fsanitize=address,undefined -fno-omit-frame-pointer"
elif "$CC" -fsanitize=undefined -o "$work/probe" "$work/probe.c" 2>/dev/null &&
     "$work/probe" >/dev/null 2>&1; then
    SAN="-fsanitize=undefined -fno-omit-frame-pointer"
    printf 'NOTE AddressSanitizer cannot run a program here, so memory errors are not measured (UBSan only)\n'
fi
premise_leak_scan
bounded() { timeout -k 5 "$1" "${@:2}"; }

# WINDOWS (MSYS2): the owner harnesses link platform_win32.c and Windows'
# libraries, and an owner is a native process MSYS's pgrep cannot see (it is
# not even installed), so the leftovers tier asks Windows, as run_gsql_module
# does. The harnesses themselves say what differs (tests/gsql/test_proc.h).
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) native_win=1 ;; *) native_win=0 ;; esac
if [ "$native_win" = 1 ]; then
    PLATFORM_SRC=src/platform_win32.c
else
    PLATFORM_SRC=src/platform_posix.c
fi
find_owners() {   # an ERE over owners' command lines -> their pids, one a line
    if [ "$native_win" = 1 ]; then
        powershell.exe -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='gbasic.exe'\" | ForEach-Object { [string]\$_.ProcessId + ' ' + (\$_.CommandLine -replace '\"','') }" \
            2>/dev/null | tr -d '\r' | grep -E -- "$1" | cut -d' ' -f1
    else
        pgrep -f -- "$1"
    fi
}

# one test program's verdict line: the last line, "ok N checks, 0 mismatches"
verdict() {
    local name=$1 file=$2 rc=$3
    local last
    last=$(tail -1 "$file")
    grep MISMATCH "$file" | head -12
    if [ "$rc" = 124 ] || [ "$rc" = 137 ]; then
        fail "$name: did not finish -- a hang, reported as one"
        return
    fi
    if grep -q 'runtime error\|ERROR: AddressSanitizer\|ERROR: LeakSanitizer' "$file"; then
        grep -m3 'runtime error\|ERROR: AddressSanitizer\|ERROR: LeakSanitizer' "$file"
        fail "$name: the sanitizers objected"
        return
    fi
    case "$last" in
        "ok "*" 0 mismatches") pass "$name: $last" ;;
        *) fail "$name: ${last:-no verdict (exit $rc)}" ;;
    esac
}

printf 'TIER build: ./gbasic with G-SQL linked, and the test programs, -Wpedantic -Werror\n'
if ! make -s gbasic libgbasic.a >"$work/make.out" 2>&1; then
    tail -20 "$work/make.out"
    fail "./gbasic did not build"
    printf 'run_gsql_sql: FAILED (nothing below was run)\n'
    exit 1
fi
LIBS=$(make -s print-ldlibs)
# shellcheck disable=SC2086
# -lm: sql_parse.c calls floor(), which x86-64's GCC inlines and riscv64's
# does not, so without it the link failed there alone (2026-11-10)
if "$CC" $FLAGS -g -O1 $SAN -o "$work/parse_test" tests/gsql/sql_parse_test.c src/gsql/sql_parse.c $LAYER $ENGINE -lm \
        2>"$work/build.err" &&
   "$CC" $FLAGS -g -o "$work/sql_test" tests/gsql/sql_test.c libgbasic.a $LIBS 2>>"$work/build.err" &&
   "$CC" $FLAGS -g -O1 $SAN -D_POSIX_C_SOURCE=200809L -o "$work/owner_test" tests/gsql/sql_owner_test.c \
        src/gsql/client.c src/gsql/owner.c $PLATFORM_SRC $LAYER $ENGINE -lm \
        $([ "$native_win" = 1 ] && printf '%s' "$LIBS") 2>>"$work/build.err" &&
   "$CC" $FLAGS -g -O2 -D_POSIX_C_SOURCE=200809L -o "$work/stall_test" tests/gsql/sql_stall_test.c \
        libgbasic.a $LIBS 2>>"$work/build.err"; then
    pass "parse_test${SAN:+ (under ASan and UBSan)}, sql_test (linked to libgbasic.a) and owner_test"
else
    head -12 "$work/build.err"
    fail "the test programs did not compile cleanly"
    printf 'run_gsql_sql: FAILED (nothing below was run)\n'
    exit 1
fi
gbasic_bin=./gbasic
[ -e ./gbasic.exe ] && gbasic_bin=./gbasic.exe
if ! grep -q 'gb_gsql_owner_main' <(nm -C "$gbasic_bin" 2>/dev/null); then
    fail "./gbasic has no gb_gsql_owner_main: G-SQL is not linked into the binary"
fi

printf 'TIER reserved: the reserved words are in strcmp order, which is_reserved'"'"'s binary search needs\n'
# A word out of order would be reported as not reserved, silently, by some
# searches and not others, so this reads the list from the source.
reserved_list=$(awk '/^static const char \*const reserved\[\] = \{/{on=1; next} on && /NULL/{on=0} on' src/gsql/sql_parse.c |
                grep -o '"[a-z_]*"' | tr -d '"')
if [ "$(printf '%s\n' "$reserved_list" | wc -l)" -lt 50 ]; then
    fail "reserved: the list was not found in src/gsql/sql_parse.c ($(printf '%s\n' "$reserved_list" | wc -l) words)"
elif ! printf '%s\n' "$reserved_list" | LC_ALL=C sort -c 2>"$work/reserved.err"; then
    fail "reserved: out of order: $(cat "$work/reserved.err")"
else
    pass "reserved: $(printf '%s\n' "$reserved_list" | wc -l) words, in order"
fi

printf 'TIER parse: the corpus prints back canonically; refusals name their position\n'
bounded 60 "$work/parse_test" tests/gsql/sql_parse_cases.txt >"$work/parse.out" 2>&1
verdict parse "$work/parse.out" $?

printf 'TIER semantics: every answer written by hand, every operator gBASIC'"'"'s\n'
# the committed corpus must be what its generator writes, or the answers in it
# are no one's
if command -v python3 >/dev/null 2>&1; then
    python3 tests/gsql/gen_sql_cases.py "$work/regen.txt"
    if cmp -s "$work/regen.txt" tests/gsql/sql_cases.txt; then
        pass "tests/gsql/sql_cases.txt is what tests/gsql/gen_sql_cases.py writes"
    else
        fail "tests/gsql/sql_cases.txt differs from what tests/gsql/gen_sql_cases.py writes: regenerate it"
    fi
fi
mkdir -p "$work/sem"
bounded 120 "$work/sql_test" script tests/gsql/sql_cases.txt "$work/sem/db" >"$work/sem.out" 2>"$work/sem.err"
verdict semantics "$work/sem.out" $?
# a warning from inside SQL names the SQL, never the host's template
if grep -q '^warning: .*, in a G-SQL expression \[2112\]$' "$work/sem.err" && ! grep -q '?:1:' "$work/sem.err"; then
    pass "an overflow warning says it came from a G-SQL expression, and names no template position"
else
    sed 's/^/       /' "$work/sem.err" | head -5
    fail "the overflow warning is missing, or names a position in the host's template"
fi

# a change under a view is reported, naming the view, once per view it broke
# or reshaped, and never for a view it mended (docs/gsql_view_design.md §3)
for want in 'warning: view `spend` cannot run: there is no table `vo` [2118]' \
            'warning: view `big` cannot run: view `spend` cannot run: there is no table `vo` [2118]' \
            "warning: view \`allv\`'s columns are now (id, cust, total, note), where they were (id, cust, total) [2118]" \
            'warning: view `src_notes` cannot run: there is no table `src` [2118]'; do
    if grep -qxF "$want" "$work/sem.err"; then
        pass "the change warns: ${want#warning: }"
    else
        fail "missing the warning: $want"
    fi
done
nview=$(grep -c '\[2118\]$' "$work/sem.err" || true)
if [ "$nview" = 4 ]; then
    pass "exactly those four view warnings, and none for the views a rebuild mended"
else
    grep '\[2118\]$' "$work/sem.err" | sed 's/^/       /'
    fail "$nview view warnings where 4 were expected"
fi

# a parent dropped and rebuilt under its foreign key: one warning when it
# stops being checked, one when it is checked again and finds a row with no
# parent, none for the key that is NOT ENFORCED (docs/gsql_fkey_design.md §3)
for want in 'warning: foreign key `tx_orig_fkey` on `tx` is not checked from here on: there is no table `mem`; it is checked again when `mem` has that primary key [2119]' \
            'warning: foreign key `tx_orig_fkey` on `tx` is checked again, and 1 row of `tx` references no row of `mem` [2119]' \
            'warning: foreign key `fkd_s_fkey` on `fkd` is not checked from here on: there is no table `src`; it is checked again when `src` has that primary key [2119]'; do
    if grep -qxF "$want" "$work/sem.err"; then
        pass "the change warns: ${want#warning: }"
    else
        fail "missing the warning: $want"
    fi
done
nfk=$(grep -c '\[2119\]$' "$work/sem.err" || true)
if [ "$nfk" = 3 ]; then
    pass "exactly those three foreign-key warnings, and none for the rebuild that found no orphans"
else
    grep '\[2119\]$' "$work/sem.err" | sed 's/^/       /'
    fail "$nfk foreign-key warnings where 3 were expected"
fi

printf 'TIER sliced: the same corpus, every statement resumed one row at a time\n'
# docs/gsql_slicing_design.md §4: a read the owner advances in slices must
# answer exactly what it answers whole, and with a budget of one row every
# fold, collection and sort stops and resumes at every row, where 1 024
# would cross a boundary only in the larger cases
mkdir -p "$work/slice"
GSQL_TEST_SLICE=1 bounded 300 "$work/sql_test" script tests/gsql/sql_cases.txt "$work/slice/db" >"$work/slice.out" 2>"$work/slice.err"
verdict sliced "$work/slice.out" $?
resumes=$(sed -n 's/^sliced: \([0-9]*\) resumes$/\1/p' "$work/slice.out")
if [ "${resumes:-0}" -ge 200 ]; then   # measured 356 at a one-row slice
    pass "the sliced run resumed $resumes times"
else
    fail "the sliced run resumed ${resumes:-0} times: slicing was not exercised"
fi

printf 'TIER valgrind: the semantics corpus, no invalid access, no definite leak\n'
if vg_available; then
    mkdir -p "$work/vg"
    vg_run "$work/sql_test" script tests/gsql/sql_cases.txt "$work/vg/db" >"$work/vg.out" 2>"$work/vg.err"
    vgst=$?
    # compared against $VG_EXIT rather than "nonzero": the program failing and
    # valgrind objecting are different findings (run_repl.sh's lesson)
    if [ "$vgst" = 0 ] && tail -1 "$work/vg.out" | grep -q ' 0 mismatches$'; then
        pass "valgrind: clean over $(tail -1 "$work/vg.out" | sed 's/^ok //')"
    elif [ "$vgst" = "$VG_EXIT" ]; then
        grep -m8 'Invalid\|definitely lost\|uninitialised' "$work/vg.err"
        fail "valgrind objected"
    else
        tail -3 "$work/vg.out"
        fail "valgrind: the program itself failed under valgrind (exit $vgst)"
    fi
else
    printf '  SKIP valgrind (unavailable)\n'
fi

printf 'TIER spilled: the semantics corpus with every ORDER BY through the external sorter\n'
# a budget of one byte spills every sort, to runs of 64 bytes, and spools
# every derived table, WITH query, hash join inner side and INSERT ... SELECT,
# so reading back from disk answers every case; the floors keep a budget that quietly never
# spilled from passing (docs/gsql_operator_spill_design.md)
mkdir -p "$work/spill"
GSQL_TEST_SORT_BUDGET=1 GSQL_TEST_SORT_RUN=64 bounded 300 "$work/sql_test" script tests/gsql/sql_cases.txt \
    "$work/spill/db" >"$work/spill.out" 2>"$work/spill.err"
src=$?
verdict "spilled semantics" "$work/spill.out" $src
spilled=$(sed -n 's/^spilled: \([0-9]*\) sorts, \([0-9]*\) runs, \([0-9]*\) spools$/\1 \2 \3/p' "$work/spill.out")
read -r ssorts sruns sspools <<<"${spilled:-0 0 0}"
if [ "$ssorts" -ge 50 ] && [ "$sruns" -ge 100 ] && [ "$sspools" -ge 50 ]; then
    pass "spilled: $ssorts sorts went to disk, writing $sruns runs, and $sspools row stores were spooled (floors 50, 100, 50)"
else
    fail "spilled: the sorts did not reach disk as the floors require (got '${spilled:-nothing}')"
fi
# and one seed of the grouping sets differential spilled, whose GROUP BYs
# against SQLite reach every GROUP BY's spilled path, grouping sets included
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    rm -rf "$work/gspill"
    mkdir -p "$work/gspill"
    python3 tests/gsql/gen_rollup_diff.py 2 200 "$work/gspill.txt" >/dev/null 2>&1
    GSQL_TEST_SORT_BUDGET=1 GSQL_TEST_SORT_RUN=64 bounded 300 "$work/sql_test" script "$work/gspill.txt" \
        "$work/gspill/db" >"$work/gspill.out" 2>&1
    verdict "spilled grouping sets differential (seed 2)" "$work/gspill.out" $?
    # and windows, spilled, every answer against SQLite (§11)
    rm -rf "$work/wspill"
    mkdir -p "$work/wspill"
    python3 tests/gsql/gen_window_diff.py 3 300 "$work/wspill.txt" >/dev/null 2>&1
    GSQL_TEST_SORT_BUDGET=1 GSQL_TEST_SORT_RUN=64 bounded 300 "$work/sql_test" script "$work/wspill.txt" \
        "$work/wspill/db" >"$work/wspill.out" 2>&1
    verdict "spilled window differential (seed 3)" "$work/wspill.out" $?
fi

printf 'TIER differential: access paths against a forced scan, five seeds\n'
for seed in 1 2 3 4 5; do
    rm -rf "$work/diff"
    mkdir -p "$work/diff"
    bounded 300 "$work/sql_test" diff "$work/diff/db" "$seed" 600 >"$work/diff$seed.out" 2>&1
    rc=$?
    grep '^census' "$work/diff$seed.out" | sed 's/^/       seed '"$seed"' /'
    verdict "differential seed $seed" "$work/diff$seed.out" $rc
done

printf 'TIER window differential: random windows, every answer computed by SQLite\n'
# SQLite is an implementation of window functions that is not G-SQL's; the
# generator pins where SQL leaves the answer open (NULL order, ties), and
# fails when a function, frame kind or partitioning was too rarely drawn
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    for seed in 1 2 3 4 5; do
        rm -rf "$work/wdiff"
        mkdir -p "$work/wdiff"
        python3 tests/gsql/gen_window_diff.py "$seed" 300 "$work/wdiff$seed.txt" >"$work/wgen$seed.out" 2>&1
        grc=$?
        if [ "$grc" = 3 ]; then
            printf '  SKIP window differential (%s): window functions were NOT checked against SQLite\n' \
                "$(cat "$work/wgen$seed.out")"
            break
        fi
        if [ "$grc" != 0 ]; then
            sed 's/^/       /' "$work/wgen$seed.out"
            fail "window differential seed $seed: the generator failed"
            continue
        fi
        bounded 120 "$work/sql_test" script "$work/wdiff$seed.txt" "$work/wdiff/db" >"$work/wdiff$seed.out" 2>&1
        verdict "window differential seed $seed (300 queries)" "$work/wdiff$seed.out" $?
    done
else
    printf '  SKIP window differential (no python3 with sqlite3): window functions were NOT checked against SQLite\n'
fi

printf 'TIER recursive differential: random graphs and WITH RECURSIVE, every answer computed by SQLite\n'
# cycles in every graph; CYCLE checked against the rule written out for SQLite
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    for seed in 1 2 3 4 5; do
        rm -rf "$work/rdiff"
        mkdir -p "$work/rdiff"
        if ! python3 tests/gsql/gen_recursive_diff.py "$seed" 200 "$work/rdiff$seed.txt" >"$work/rgen$seed.out" 2>&1; then
            sed 's/^/       /' "$work/rgen$seed.out"
            fail "recursive differential seed $seed: the generator failed"
            continue
        fi
        bounded 120 "$work/sql_test" script "$work/rdiff$seed.txt" "$work/rdiff/db" >"$work/rdiff$seed.out" 2>&1
        verdict "recursive differential seed $seed (200 queries)" "$work/rdiff$seed.out" $?
    done
else
    printf '  SKIP recursive differential (no python3 with sqlite3): WITH RECURSIVE was NOT checked against SQLite\n'
fi

printf 'TIER grouping sets differential: ROLLUP, CUBE and GROUPING SETS against their definition, run by SQLite\n'
# SQLite has no ROLLUP: it runs the UNION ALL of one plain GROUP BY per set
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    for seed in 1 2 3 4 5; do
        rm -rf "$work/gdiff"
        mkdir -p "$work/gdiff"
        if ! python3 tests/gsql/gen_rollup_diff.py "$seed" 200 "$work/gdiff$seed.txt" >"$work/ggen$seed.out" 2>&1; then
            sed 's/^/       /' "$work/ggen$seed.out"
            fail "grouping sets differential seed $seed: the generator failed"
            continue
        fi
        bounded 120 "$work/sql_test" script "$work/gdiff$seed.txt" "$work/gdiff/db" >"$work/gdiff$seed.out" 2>&1
        verdict "grouping sets differential seed $seed (200 queries)" "$work/gdiff$seed.out" $?
    done
else
    printf '  SKIP grouping sets differential (no python3 with sqlite3): ROLLUP was NOT checked against SQLite\n'
fi

printf 'TIER set operations differential: DISTINCT and UNION/INTERSECT/EXCEPT [ALL], in memory and spilled\n'
# answers from SQLite and the multiset definition; and the same queries
# unordered, which must come back in the same order spilled as in memory
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    for seed in 1 2 3; do
        rm -rf "$work/sdiff"
        mkdir -p "$work/sdiff"
        if ! python3 tests/gsql/gen_setop_diff.py "$seed" 300 "$work/so$seed.txt" "$work/su$seed.txt" \
                >"$work/sgen$seed.out" 2>&1; then
            sed 's/^/       /' "$work/sgen$seed.out"
            fail "set operations differential seed $seed: the generator failed"
            continue
        fi
        bounded 120 "$work/sql_test" script "$work/so$seed.txt" "$work/sdiff/db" >"$work/so$seed.out" 2>&1
        verdict "set operations seed $seed in memory" "$work/so$seed.out" $?
        rm -rf "$work/sdiff" && mkdir -p "$work/sdiff"
        GSQL_TEST_SORT_BUDGET=1 GSQL_TEST_SORT_RUN=64 bounded 120 "$work/sql_test" script "$work/so$seed.txt" \
            "$work/sdiff/db" >"$work/sos$seed.out" 2>&1
        verdict "set operations seed $seed spilled" "$work/sos$seed.out" $?
        rm -rf "$work/sdiff" && mkdir -p "$work/sdiff"
        bounded 120 "$work/sql_test" script "$work/su$seed.txt" "$work/sdiff/db" 2>/dev/null | grep '^  got:' \
            >"$work/su$seed.mem"
        rm -rf "$work/sdiff" && mkdir -p "$work/sdiff"
        GSQL_TEST_SORT_BUDGET=1 GSQL_TEST_SORT_RUN=64 bounded 120 "$work/sql_test" script "$work/su$seed.txt" \
            "$work/sdiff/db" 2>/dev/null | grep '^  got:' >"$work/su$seed.spill"
        n=$(wc -l <"$work/su$seed.mem")
        if [ "$n" -ge 100 ] && cmp -s "$work/su$seed.mem" "$work/su$seed.spill"; then
            pass "set operations seed $seed: $n unordered answers in the same order spilled as in memory"
        else
            fail "set operations seed $seed: unordered answers differ spilled ($n answers in memory)"
        fi
    done
else
    printf '  SKIP set operations differential (no python3 with sqlite3): NOT checked\n'
fi

printf 'TIER cascade and upsert differential: ON DELETE CASCADE and ON CONFLICT, every after-state read from SQLite\n'
# every table read back whole after each statement, so a cascade that went
# too far or not far enough is a difference in rows, not only in a count
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    for seed in 1 2 3 4 5; do
        rm -rf "$work/ddiff"
        mkdir -p "$work/ddiff"
        if ! python3 tests/gsql/gen_dml_diff.py "$seed" 200 "$work/dd$seed.txt" >"$work/dgen$seed.out" 2>&1; then
            sed 's/^/       /' "$work/dgen$seed.out"
            fail "cascade and upsert differential seed $seed: the generator failed"
            continue
        fi
        grep '^census' "$work/dgen$seed.out" | sed 's/^/       seed '"$seed"' /'
        bounded 120 "$work/sql_test" script "$work/dd$seed.txt" "$work/ddiff/db" >"$work/dd$seed.out" 2>&1
        verdict "cascade and upsert differential seed $seed (200 statements)" "$work/dd$seed.out" $?
    done
else
    printf '  SKIP cascade and upsert differential (no python3 with sqlite3): CASCADE and ON CONFLICT were NOT checked against SQLite\n'
fi

printf 'TIER hash cost: an unindexed join hashed against its nested loop, as a ratio\n'
rm -rf "$work/hc"
mkdir -p "$work/hc"
bounded 300 "$work/sql_test" hashcost "$work/hc/db" 1000 >"$work/hc.out" 2>&1
rc=$?
grep '^hash ' "$work/hc.out" | sed 's/^/       /'
verdict "hash cost" "$work/hc.out" $rc

printf 'TIER order cost: a join read in the order row counts choose, against FROM order, as a ratio\n'
rm -rf "$work/oc"
mkdir -p "$work/oc"
bounded 300 "$work/sql_test" ordercost "$work/oc/db" 10000 >"$work/oc.out" 2>&1
rc=$?
grep '^chosen ' "$work/oc.out" | sed 's/^/       /'
verdict "order cost" "$work/oc.out" $rc

printf 'TIER order: which table a join reads first, asked of EXPLAIN\n'
rm -rf "$work/ord"
bounded 120 ./gbasic tests/gsql/order_test.bas "$work/ord.gsql" >"$work/ord.out" 2>&1
verdict "order" "$work/ord.out" $?

printf 'TIER owner: gbasic --gsql-owner, started by a client, end to end\n'
mkdir -p "$work/own"
XDG_RUNTIME_DIR="$rt" bounded 120 "$work/owner_test" ./gbasic "$work/own" >"$work/own.out" 2>&1
verdict owner "$work/own.out" $?

printf 'TIER stall: a long read does not stall a point read, as a ratio, and CANCEL of a working read\n'
# docs/gsql_slicing_design.md §4. Through the real owner, 200 000 rows: B's
# worst point read during A's GROUP BY and A's sort must be under a quarter of
# that query's own time -- measured 0.02 and 0.01, where an unsliced owner
# makes B wait the whole blocking step, a ratio near 1. A ratio is unchanged
# by a uniformly slower machine; B must also have read during each query.
mkdir -p "$work/stall"
XDG_RUNTIME_DIR="$rt" bounded 240 "$work/stall_test" ./gbasic "$work/stall" 200000 >"$work/stall.out" 2>&1
verdict stall "$work/stall.out" $?
grep -E '^(GROUP BY|sort):' "$work/stall.out" | sed 's/^/       /'

printf 'TIER leftovers: no owner outlives the suite\n'
# An owner told to stop, or past its linger, takes a moment to go: 0.3 s was
# enough on x86 and not on riscv64 under QEMU. Wait up to 5 s (scaled) for it;
# find_owners asks Windows there, whose owners MSYS's pgrep cannot see.
for _ in $(seq 1 $(awk -v s="$(gb_time_scale)" 'BEGIN { printf "%d", 50 * s }')); do
    left=$(find_owners "--gsql-owner $work/" | tr '\n' ' ')
    [ -z "$left" ] && break
    sleep 0.1
done
if [ -z "$left" ]; then
    pass "no owner process is left"
else
    fail "owner processes outlived their clients: $left"
fi

if [ "$status" = 0 ]; then
    printf 'run_gsql_sql: all checks passed\n'
else
    printf 'run_gsql_sql: FAILED\n'
fi
exit "$status"
