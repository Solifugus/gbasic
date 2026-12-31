#!/usr/bin/env bash
# `chunk` -- a document cut into pieces for retrieval, each carrying where it
# came from (stdlib/chunk.bas; docs/ai_engineering_gaps.md §2.7).
#
# THE LOAD-BEARING PROPERTY IS THE SLICE: byte_slice(source, byte_offset,
# byte_length) IS the chunk's text, for every chunk, so a citation can be
# checked against the file it names. The golden tiers hold the cut itself to
# answers worked by hand before they were run (tests/chunk/*.out); the
# invariant fixture (tests/chunk/invariant.bas) holds nine properties over
# any text -- the slice, trimmed, the line, order, the overlap bound, the
# size bound, tables and code whole, nothing dropped between chunks, the
# shape -- reading only the source bytes and the chunks; the generated tier
# puts random documents together from pieces whose units Python knows and
# compares every field, then runs the invariant over each with random sizes.
#
# THE CONTROLS ARE THE POINT: six defects planted one at a time in a copy of
# the library (a trailing space kept, a table cut, lists dropped, the heading
# trail never closed, lines off by one, bytes counted as codepoints), each of
# which the tier that names it must catch, or the green above it measures
# less than it claims. A planted defect whose pattern no longer matches the
# source FAILS, so a control cannot rot into a pass.
#
# Tiers: golden, invariant, generated (python3), controls, pdf (a PDF made
# by gpdf, its pages through pdf.text into chunk.pages; skips without
# poppler), shape (4x the text under 8x the time; skips under
# GATE_TIME_SCALE), valgrind. Headless, no network.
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
dir=tests/chunk
T="timeout -k 5 120"

# ------------------------------------------------------------------ golden
printf 'TIER golden (worked by hand before they were run)\n'
golden() {   # golden NAME -- CMD...
    local name="$1"; shift
    if ! $T "$@" >"$work/$name.got" 2>"$work/$name.err"; then
        cat "$work/$name.err"; fail "$name did not run"
    elif [ -s "$work/$name.err" ]; then
        cat "$work/$name.err"; fail "$name wrote to stderr"
    elif ! diff "$dir/$name.out" "$work/$name.got" >"$work/$name.diff"; then
        head -12 "$work/$name.diff"; fail "$name differs from its golden"
    else
        pass "$name"
    fi
}
golden units    ./gbasic $dir/emit.bas units $dir/sample.md
golden chunks   ./gbasic $dir/emit.bas text $dir/sample.md
golden chunks60 ./gbasic $dir/emit.bas text $dir/sample.md '{"size":60,"file":"guide.md"}'
golden by_size  ./gbasic $dir/by_size.bas
golden pages    ./gbasic $dir/pages.bas
golden misc     ./gbasic $dir/misc.bas
golden refusals ./gbasic $dir/refusals.bas

# --------------------------------------------------------------- invariant
printf 'TIER invariant (nine properties, from the source bytes and the chunks alone)\n'
SETS='[{}, {"size": 40}, {"size": 60, "overlap": 10}, {"size": 200, "overlap": 50, "file": "s.md", "page": 3}, {"size": 12, "overlap": 4}, {"size": 5, "overlap": 2}, {"size": 3, "overlap": 1}, {"size": 1}, {"size": 2, "overlap": 1}]'
invariant() {   # invariant LABEL FILE SETS MIN_CHECKS [LIBDIR]
    local label="$1" file="$2" sets="$3" min="$4" lib="${5:-stdlib}"
    if ! GBASIC_PATH="$lib" $T ./gbasic $dir/invariant.bas "$file" "$sets" >"$work/inv.out" 2>"$work/inv.err"; then
        cat "$work/inv.err" | head -5; fail "$label: the invariant fixture did not run"; return 1
    fi
    local n bad
    n=$(sed -n 's/^checks: //p' "$work/inv.out"); bad=$(sed -n 's/^mismatches: //p' "$work/inv.out")
    if [ -z "$n" ] || [ -z "$bad" ]; then fail "$label: the fixture did not finish"; return 1; fi
    if [ "$bad" != 0 ]; then grep MISMATCH "$work/inv.out" | head -6; fail "$label: $bad mismatches"; return 1; fi
    if [ "$n" -lt "$min" ]; then fail "$label: only $n checks ran, wanted $min"; return 1; fi
    pass "$label ($n checks)"
}
invariant "sample.md, nine option sets" $dir/sample.md "$SETS" 5000
invariant "edges.md" $dir/edges.md '[{}, {"size": 20, "overlap": 5}, {"size": 40}, {"size": 7, "overlap": 3}]' 500

# --------------------------------------------------------------- generated
printf 'TIER generated (random documents, the units Python expects, then the invariant)\n'
if ! command -v python3 >/dev/null 2>&1; then
    printf '  SKIP generated (python3 not installed: no document was generated)\n'
else
    mkdir "$work/gen"
    census="$(python3 -I $dir/generate.py "$work/gen" 300 20261230)" || { fail "the generator did not run"; census=""; }
    # a kind the generator stopped making proves nothing about that kind
    for k in atx setext paragraph list pipe_table column_table code code_unclosed rule \
             'adjacent:paragraph>atx' 'adjacent:paragraph>list' 'adjacent:paragraph>code' \
             'adjacent:paragraph>pipe_table' 'adjacent:atx>paragraph' 'adjacent:list>atx' \
             'adjacent:pipe_table>paragraph' 'adjacent:setext>paragraph' 'adjacent:code>paragraph'; do
        n=$(printf '%s\n' "$census" | tr ' ' '\n' | sed -n "s/^$k=//p")
        if [ -z "$n" ] || [ "$n" -lt 5 ]; then fail "the census has ${n:-0} of $k, wanted at least 5"; fi
    done
    # ONE PROCESS FOR EVERY DOCUMENT: compiled, a launch pays LLVM's start
    # (~0.5 s), and 600 launches made this tier 6 minutes in the gate's second
    # lane against 40 s in the first.
    if ! timeout -k 5 600 ./gbasic $dir/invariant.bas batch "$work/gen" >"$work/gen.out" 2>"$work/gen.err"; then
        head -5 "$work/gen.err"; fail "generated: the batch run did not finish"
    elif python3 -I - "$work/gen.out" <<'PY' >"$work/gen.report"; then
import json, sys
docs = 0; units_bad = 0; inv_bad = 0; checks = 0; bad = []
doc = None; got = None; mism = None
def finish():
    global docs, units_bad, inv_bad, checks
    if doc is None:
        return
    docs += 1
    want = json.load(open(doc[:-3] + ".want.json", encoding="utf-8"))["units"]
    src = open(doc, "rb").read()
    problems = []
    if got is None:
        problems.append("no UNITS line")
    else:
        if len(want) != len(got):
            problems.append(f"{len(want)} units wanted, {len(got)} given: wanted {[(u['kind'], u['line']) for u in want]} got {[(u['kind'], u['line']) for u in got]}")
        for i, (w, g) in enumerate(zip(want, got)):
            for k in ("kind", "level", "title", "line", "byte_offset", "byte_length", "headings"):
                if w[k] != g.get(k):
                    problems.append(f"unit {i} {k}: want {json.dumps(w[k], ensure_ascii=False)} got {json.dumps(g.get(k), ensure_ascii=False)}")
            sl = src[g["byte_offset"]:g["byte_offset"] + g["byte_length"]]
            if sl != g["text"].encode("utf-8", "surrogateescape"):
                problems.append(f"unit {i}: text is not its slice")
    if problems:
        units_bad += 1; bad.append(doc.rsplit("/", 1)[-1] + ": " + "; ".join(problems[:3]))
    if mism["count"] is None or mism["count"] != 0 or mism["checks"] is None:
        inv_bad += 1; bad.append(doc.rsplit("/", 1)[-1] + ": invariant " + "; ".join(mism["lines"][:2] or ["no verdict"]))
    checks += mism["checks"] or 0
for line in open(sys.argv[1], encoding="utf-8", errors="surrogateescape"):
    line = line.rstrip("\n")
    if line.startswith("DOC "):
        finish(); doc = line[4:]; got = None; mism = {"count": None, "checks": None, "lines": []}
    elif line.startswith("UNITS "):
        got = json.loads(line[6:])
    elif line.startswith("MISMATCH "):
        mism["lines"].append(line)
    elif line.startswith("CHECKS "):
        mism["checks"] = int(line[7:])
    elif line.startswith("MISMATCHES "):
        mism["count"] = int(line[11:])
finish()
if bad:
    print("\n".join(bad[:8])); sys.exit(1)
if docs < 300 or checks < 50000:
    print(f"floors: {docs} documents, {checks} checks (wanted 300 and 50000)"); sys.exit(1)
print(f"{docs} documents, {checks} invariant checks")
PY
        pass "units of every generated document, every field, then the invariant with random sizes ($(cat "$work/gen.report")); census $census"
    else
        sed 's/^/  /' "$work/gen.report" | head -10; fail "generated: a document's units or invariant differ (above)"
    fi
fi

# ---------------------------------------------------------------- controls
printf 'TIER controls (a planted defect each tier must catch)\n'
plant() {   # plant NAME 'SED-EXPR' 'GREP-PATTERN' -> $work/NAME/chunk.bas
    local name="$1" expr="$2" pat="$3"
    mkdir -p "$work/$name"
    if [ "$(grep -c -- "$pat" stdlib/chunk.bas)" != 1 ]; then
        fail "control $name: its pattern matches $(grep -c -- "$pat" stdlib/chunk.bas) lines of stdlib/chunk.bas, not 1 -- the control has rotted"; return 1
    fi
    sed -e "$expr" stdlib/chunk.bas >"$work/$name/chunk.bas"
    if cmp -s stdlib/chunk.bas "$work/$name/chunk.bas"; then fail "control $name: the edit changed nothing"; return 1; fi
}
must_fail_invariant() {   # must_fail_invariant NAME WORD FILE SETS
    local name="$1" word="$2" file="$3" sets="$4"
    GBASIC_PATH="$work/$name" $T ./gbasic $dir/invariant.bas "$file" "$sets" >"$work/$name.out" 2>&1
    if grep -q "^MISMATCH.*$word" "$work/$name.out"; then
        pass "control $name: caught ($(grep -c '^MISMATCH' "$work/$name.out") mismatches, the first naming '$word')"
    else
        tail -3 "$work/$name.out"; fail "control $name: the invariant did not report '$word'"
    fi
}
E='[{}, {"size": 20, "overlap": 5}, {"size": 40}]'
plant untrimmed 's/^\( *\)piece = mid(piece, 0, tail.start)$/\1piece = piece/' 'piece = mid(piece, 0, tail.start)' \
    && must_fail_invariant untrimmed "not trimmed" $dir/edges.md "$E"
plant tablecut 's/ or kind = "table" or kind = "code" then/ or kind = "code" then/' 'or kind = "table" or kind = "code" then' \
    && must_fail_invariant tablecut "is split" $dir/edges.md "$E"
# A list CHUNK thrown away: what lies between the chunks around it is text,
# which the invariant's covered check must see.
plant dropped 's/^\( *\)if is_nothing(c) then$/\1if is_nothing(c) or kind = "list" then/' '^ *if is_nothing(c) then$' \
    && must_fail_invariant dropped "dropped" $dir/edges.md "$E"
# A list UNIT never made is NOT a drop the invariant can see -- the list's
# bytes are inside the neighbouring chunk, whose span is contiguous -- which
# is why the units golden and the generated tier exist. Measured: with this
# defect the invariant passed 826 checks clean (2026-12-30).
if plant nolists 's/^\( *\)append(out, _unit(lines, i, j, "list", trail))$/\1j = j/' 'append(out, _unit(lines, i, j, "list", trail))'; then
    if GBASIC_PATH="$work/nolists" $T ./gbasic $dir/emit.bas units $dir/sample.md >"$work/nolists.got" 2>&1 && diff -q $dir/units.out "$work/nolists.got" >/dev/null; then
        fail "control nolists: the units golden did not see a list unit never made"
    else
        pass "control nolists: the units golden caught a list unit never made (the invariant cannot: its bytes sit inside the neighbouring chunk)"
    fi
fi
plant lines 's/append(out, { text: l, cp: cp, bo: bo, n: i + 1,/append(out, { text: l, cp: cp, bo: bo, n: i,/' 'n: i + 1, blank:' \
    && must_fail_invariant lines "line" $dir/edges.md "$E"
plant bytes 's/cp = cp + len(byte_slice(source, bo, u.byte_offset - bo))/cp = cp + (u.byte_offset - bo)/' 'cp = cp + len(byte_slice(source, bo, u.byte_offset - bo))' \
    && must_fail_invariant bytes "slice is not the text" $dir/edges.md "$E"
if plant trail 's/if h.level < lv then/if h.level < 0 then/' 'if h.level < lv then'; then
    if GBASIC_PATH="$work/trail" $T ./gbasic $dir/emit.bas units $dir/sample.md >"$work/trail.got" 2>&1 && diff -q $dir/units.out "$work/trail.got" >/dev/null; then
        fail "control trail: the units golden did not see a heading trail that never closes"
    else
        pass "control trail: the units golden caught a heading trail that never closes"
    fi
fi

# --------------------------------------------------------------------- pdf
printf 'TIER pdf (a PDF made by gpdf, pages through pdf.text into chunk.pages)\n'
if ! command -v pdftotext >/dev/null 2>&1 || ! command -v pdfinfo >/dev/null 2>&1; then
    printf '  SKIP pdf (poppler-utils not installed: no PDF was read)\n'
else
    mkdir "$work/pdf"
    if ! $T ./gbasic $dir/pdf_pages.bas "$work/pdf" >"$work/pdf.out" 2>"$work/pdf.err"; then
        head -5 "$work/pdf.err"; fail "pdf: the fixture did not run"
    elif ! grep -q '^mismatches: 0$' "$work/pdf.out"; then
        grep MISMATCH "$work/pdf.out" | head -5; fail "pdf: mismatches"
    else
        pass "pdf: $(sed -n 's/^checks: //p' "$work/pdf.out") checks, every chunk a slice of a fresh read of its page"
    fi
fi

# ------------------------------------------------------------------- shape
printf 'TIER shape (4x the text under 8x the time: the cut is linear)\n'
if ! premise_time_claims; then
    printf '  SKIP shape (GATE_TIME_SCALE=%s: a time ratio is not asserted on a scaled machine)\n' "${GATE_TIME_SCALE:-}"
elif ! command -v python3 >/dev/null 2>&1; then
    printf '  SKIP shape (python3 not installed: no large document was made)\n'
else
    python3 -I - "$work/small.md" 3000 <<'PY'
import sys, random
p, n = sys.argv[1], int(sys.argv[2])
r = random.Random(7)
W = ["alpha", "beta", "gamma", "delta", "été", "revenue", "costs.", "quarter,", "Zürich", "end."]
out = []
for i in range(n):
    if i % 10 == 0: out.append(f"## Section {i}\n")
    if i % 7 == 0:
        out.append("| a | b |\n|---|---|\n" + "\n".join("| %d | %s |" % (j, r.choice(W)) for j in range(4)) + "\n")
    else:
        out.append(" ".join(r.choice(W) for _ in range(r.randint(20, 80))) + "\n")
open(p, "w", encoding="utf-8").write("\n".join(out))
PY
    cat "$work/small.md" "$work/small.md" "$work/small.md" "$work/small.md" >"$work/big.md"
    t0=$(date +%s.%N); $T ./gbasic $dir/emit.bas text "$work/small.md" '{"size":400,"overlap":50}' >"$work/small.chunks"; t1=$(date +%s.%N)
    $T ./gbasic $dir/emit.bas text "$work/big.md" '{"size":400,"overlap":50}' >"$work/big.chunks"; t2=$(date +%s.%N)
    small=$(awk -v a="$t0" -v b="$t1" 'BEGIN { print b - a }'); big=$(awk -v a="$t1" -v b="$t2" 'BEGIN { print b - a }')
    ratio=$(awk -v s="$small" -v b="$big" 'BEGIN { if (s <= 0) print 999; else printf "%.2f", b / s }')
    ns=$(wc -l <"$work/small.chunks"); nb=$(wc -l <"$work/big.chunks")
    if awk -v r="$ratio" 'BEGIN { exit !(r <= 8) }' && [ "$nb" -ge $((ns * 3)) ]; then
        pass "shape: $(wc -c <"$work/small.md") bytes in ${small}s ($ns chunks), 4x in ${big}s ($nb chunks), ratio $ratio"
    else
        fail "shape: ratio $ratio for 4x the text (${small}s -> ${big}s; $ns -> $nb chunks)"
    fi
fi

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
if ! vg_available; then
    printf '  SKIP valgrind (not installed)\n'
else
    vg_ok=1
    for args in "$dir/emit.bas text $dir/sample.md {\"size\":60,\"overlap\":10}" "$dir/by_size.bas" "$dir/misc.bas"; do
        # shellcheck disable=SC2086
        if ! vg_run ./gbasic $args >/dev/null 2>"$work/vg.err"; then
            grep -E 'definitely lost|Invalid|ERROR SUMMARY' "$work/vg.err" | head -4; vg_ok=0
        fi
    done
    if [ "$vg_ok" = 1 ]; then pass "valgrind: no definite leak or invalid access over the cut"; else fail "valgrind"; fi
fi

exit $status
