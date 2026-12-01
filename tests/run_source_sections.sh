#!/usr/bin/env bash
# source_sections(text): a document's sections, as gBASIC Studio derives them
# (docs/terminal_notebook_design.md §3.2; agreed with Studio 2026-12-01). The
# terminal notebook, Studio and the web console cut one file into the same
# sections because the rule is here once.
#
# Tiers:
#   fixtures  tests/source_sections/NAME.bas against NAME.expected.json, which
#             Studio GENERATED from its own `studio_sections.derive` (copied
#             by hand from gbasic-studio's tests/sections_fixtures/; the
#             README names the commit): every field, the fingerprints too,
#             compared as JSON values by python3
#   corpus    every .bas in the tree: the sections are in order and never
#             overlap; each prose run is `''` lines (one inside a body is
#             prose too, and splits nothing); a
#             step break is a section whose prose run above reads `---`; a
#             text that does not parse has none (held by python3 from the
#             source's bytes, not from gBASIC)
#             (the tree holds almost no `''` prose, so prose is the next
#             tier's)
#   generated 600 documents tests/source_sections/generate.py puts together
#             from pieces whose lines it knows (statements, `if`, functions,
#             shapes, prose, plain and trailing comments, step breaks, blank
#             lines, a trailing `''`, at the top or in one `program`; some with
#             a stray `end while`, so prose is read past the error), the sections it expects
#             worked out by Python from the README's rule, never by gBASIC
#   refuse    a value that is not text
#   valgrind  the fixtures
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }
dir=tests/source_sections

if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP fixtures, corpus (python3 not installed: nothing was compared)\n'
else
    # ------------------------------------------------------------ fixtures
    printf 'TIER fixtures\n'
    n=0
    for f in $dir/*.bas; do
        name="$(basename "$f" .bas)"
        [ "$name" = emit ] && continue
        ./gbasic $dir/emit.bas "$f" >"$scratch/$name.json" 2>"$scratch/$name.err" \
            || fail "fixtures ($name: $(head -3 "$scratch/$name.err"))"
        python3 - "$dir/$name.expected.json" "$scratch/$name.json" <<'EOF' || fail "fixtures ($name differs from Studio's answer)"
import json, sys
want = json.load(open(sys.argv[1]))
got = json.load(open(sys.argv[2]))
if want != got:
    for key in ("ok", "diagnostics", "prose"):
        if want[key] != got[key]:
            print(f"  {key}: want {json.dumps(want[key])}\n  {' ' * len(key)}   got {json.dumps(got[key])}")
    ws, gs = want["sections"], got["sections"]
    if len(ws) != len(gs):
        print(f"  {len(ws)} sections wanted, {len(gs)} given")
    for i, (w, g) in enumerate(zip(ws, gs)):
        for k in w:
            if w.get(k) != g.get(k):
                print(f"  section {i} {k}: want {json.dumps(w.get(k))} got {json.dumps(g.get(k))}")
    sys.exit(1)
EOF
        n=$((n + 1))
    done
    [ "$n" -ge 13 ] || fail "fixtures (only $n fixtures found)"
    printf 'PASS fixtures (%s documents, every field as Studio derives it)\n' "$n"

    # ------------------------------------------------------------ corpus
    printf 'TIER corpus\n'
    git ls-files '*.bas' >"$scratch/files"
    : >"$scratch/answers"
    while IFS= read -r f; do
        printf '%s\t' "$f" >>"$scratch/answers"
        ./gbasic $dir/emit.bas "$f" >>"$scratch/answers" 2>/dev/null || printf 'ERROR\n' >>"$scratch/answers"
    done <"$scratch/files"
    python3 - "$scratch/answers" <<'EOF' >"$scratch/corpus.out" || fail "corpus ($(head -8 "$scratch/corpus.out"))"
import json, sys
files = parsed = sections = prose = breaks = 0
bad = []
for line in open(sys.argv[1], encoding="utf-8", errors="surrogateescape"):
    path, _, answer = line.rstrip("\n").partition("\t")
    files += 1
    if answer == "ERROR":
        bad.append(f"{path}: source_sections raised")
        continue
    a = json.loads(answer)
    src = open(path, "rb").read()
    lines = src.split(b"\n")
    ss = a["sections"]
    if not a["ok"]:
        if ss:
            bad.append(f"{path}: sections for a text that does not parse")
        continue
    parsed += 1
    sections += len(ss)
    prev_end, prev_line = 0, 0
    for s in ss:
        if s["start_offset"] < prev_end or s["end_offset"] < s["start_offset"]:
            bad.append(f"{path}: section at line {s['start_line']} out of order or overlapping")
        if s["end_offset"] > len(src):
            bad.append(f"{path}: section past the end")
        line_start = sum(len(l) + 1 for l in lines[:s["start_line"] - 1])
        if line_start + s["start_column"] - 1 != s["start_offset"] and s["start_column"] >= 1:
            # columns count characters, offsets bytes: check on ASCII lines only
            if lines[s["start_line"] - 1].isascii():
                bad.append(f"{path}: section at line {s['start_line']}: offset and column disagree")
        if s["kind"] != "statements" and s["member_kinds"] != [s["kind"]]:
            bad.append(f"{path}: declaration {s['kind']} with members {s['member_kinds']}")
        prev_end, prev_line = s["end_offset"], s["end_line"]
    for p in a["prose"]:
        prose += 1
        for k in range(p["start_line"], p["end_line"] + 1):
            if not lines[k - 1].strip().startswith(b"''"):
                bad.append(f"{path}: prose line {k} is not a '' line")
    for i, s in enumerate(ss):
        above = [p for p in a["prose"] if p["end_line"] < s["start_line"]
                 and p["start_line"] > (ss[i - 1]["end_line"] if i else 0)]
        want = bool(above) and above[-1]["text"] == "---"
        breaks += want
        if s["step_break"] != want:
            bad.append(f"{path}: section at line {s['start_line']}: step_break {s['step_break']}")
if bad:
    print("\n".join(bad[:8]))
    sys.exit(1)
if parsed < 1500 or sections < 4000:
    print(f"floors: {parsed} parsed files, {sections} sections, {prose} prose runs")
    sys.exit(1)
print(f"{files} files, {parsed} parsed, {sections} sections, {prose} prose runs")
EOF
    printf 'PASS corpus (%s)\n' "$(cat "$scratch/corpus.out")"

    # ------------------------------------------------------------ generated
    printf 'TIER generated\n'
    mkdir "$scratch/gen"
    census="$(python3 $dir/generate.py "$scratch/gen" 600 20261201)"
    for f in "$scratch/gen"/*.bas; do
        ./gbasic $dir/emit.bas "$f" >"${f%.bas}.got.json" 2>/dev/null || printf 'ERROR' >"${f%.bas}.got.json"
    done
    python3 - "$scratch/gen" <<'EOF' >"$scratch/gen.out" || fail "generated ($(head -8 "$scratch/gen.out"))"
import glob, json, sys
keys = ("kind", "name", "ancestry", "start_line", "end_line", "member_kinds", "step_break")
bad = []
for w in sorted(glob.glob(sys.argv[1] + "/*.want.json")):
    base = w[:-len(".want.json")]
    want = json.load(open(w))
    try:
        got = json.load(open(base + ".got.json"))
    except ValueError:
        bad.append(f"{base}.bas: source_sections raised")
        continue
    if got["ok"] != want["ok"]:
        bad.append(f"{base}.bas: ok {got['ok']}, want {want['ok']}: {got['diagnostics'][:1]}")
        continue
    gs = [{k: s[k] for k in keys} for s in got["sections"]]
    if gs != want["sections"]:
        bad.append(f"{base}.bas sections:\n  want {json.dumps(want['sections'])}\n  got  {json.dumps(gs)}")
    if got["prose"] != want["prose"]:
        bad.append(f"{base}.bas prose:\n  want {json.dumps(want['prose'])}\n  got  {json.dumps(got['prose'])}")
if bad:
    print("\n".join(bad[:3]))
    sys.exit(1)
EOF
    printf 'PASS generated (600 documents as the rule says: %s)\n' "$census"
fi

# ---------------------------------------------------------------- refuse
printf 'TIER refuse\n'
printf 'x = source_sections(7)\n' >"$scratch/r.bas"
if ./gbasic "$scratch/r.bas" >/dev/null 2>"$scratch/r.err"; then
    fail "refuse (a number was taken)"
fi
grep -qF 'source_sections expects a string' "$scratch/r.err" || fail "refuse ($(cat "$scratch/r.err"))"
printf 'PASS refuse\n'

# ---------------------------------------------------------------- valgrind
printf 'TIER valgrind\n'
. tests/valgrind_tier.sh
if ! vg_available; then
    printf 'SKIP valgrind (not installed)\n'
else
    for f in $dir/does_not_parse.bas $dir/one_program_unwrapped.bas $dir/step_breaks.bas $dir/unicode_offsets.bas; do
        vg_run ./gbasic $dir/emit.bas "$f" >/dev/null 2>"$scratch/vg.err" \
            || fail "valgrind ($f: $(grep -E 'definitely|Invalid' "$scratch/vg.err" | head -5))"
    done
    printf 'PASS valgrind (four fixtures: no definite leak, no invalid access)\n'
fi

printf 'run_source_sections: all tiers passed\n'
