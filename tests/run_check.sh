#!/usr/bin/env bash
# `gbasic --check FILE` (2026-11-26, the third AI aid): parse FILE and every
# library it loads, make every check that comes before a statement runs, and
# RUN NOTHING. Each diagnostic is a --json-diagnostics line on stdout; none
# means clean; an error exits 1. The agent's write, check, fix loop.
#
# Tiers:
#   nothing   a program that prints, writes a file, starts a process and
#             exits 3 leaves no trace under --check: no output, no file, exit
#             0. With a program block and without one.
#   reports   by hand: a parse error; a library that does not parse (its own
#             path); a load that resolves nowhere, at the top and inside the
#             block; a function defined twice; warning 2106 and note 2102,
#             each exiting 0; the usage refusing a program argument.
#   agree     for each error a run reports before its first statement, the
#             lines --check prints are the lines --json-diagnostics prints.
#   stdlib    every library in stdlib/ checks clean.
#   planted   the fix field's oracle: a mistake planted in real files from
#             the tree (tests/check/plant.py: <>, elseif, endif, wend, endwhile, let, a mod
#             b) must be the first diagnostic, carry a fix, and the fix,
#             applied from its printed numbers alone, must give back the
#             original file byte for byte. Skips without python3.
# Headless, no network.
. "$(dirname "$0")/portable.sh"
set -u
cd "$(dirname "$0")/.."
make >/dev/null 2>&1 || { echo "FAIL run_check: build failed"; exit 1; }

status=0
pass() { printf 'ok   %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; status=1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
G="$(pwd)/gbasic"

echo "--- TIER nothing ---"
cat >"$work/acts.bas" <<'EOF'
print "ran"
write("made.txt", "x")
p = process.run({ command: "touch", args: ["touched.txt"] })
exit(3)
EOF
cat >"$work/acts_block.bas" <<'EOF'
function helper()
    return 1
end function
program main(args)
    print "ran"
    write("made.txt", "x")
    p = process.run({ command: "touch", args: ["touched.txt"] })
    exit(3)
end program
EOF
for f in acts acts_block; do
    # the control: run, it acts
    (cd "$work" && rm -f made.txt touched.txt && "$G" $f.bas >/dev/null 2>&1; echo $? >rc)
    if [ "$(cat "$work/rc")" = 3 ] && [ -f "$work/made.txt" ] && [ -f "$work/touched.txt" ]; then
        :
    else
        fail "$f: the control did not act when run (exit $(cat "$work/rc"))"
        continue
    fi
    out=$(cd "$work" && rm -f made.txt touched.txt && "$G" --check $f.bas 2>&1; echo "exit $?")
    if [ "$out" = "exit 0" ] && [ ! -e "$work/made.txt" ] && [ ! -e "$work/touched.txt" ]; then
        pass "$f: run, it prints, writes, starts a process and exits 3; checked, nothing"
    else
        fail "$f under --check: $out; made.txt $( [ -e "$work/made.txt" ] && echo exists || echo absent)"
    fi
done

echo "--- TIER reports ---"
expect() {   # expect <label> <file> <exit> <substring>...
    local label=$1 f=$2 want=$3 out rc
    shift 3
    out=$(cd "$work" && "$G" --check "$f" 2>"$work/stderr")
    rc=$?
    if [ "$rc" != "$want" ]; then fail "$label: exit $rc, wanted $want: $out"; return; fi
    if [ -s "$work/stderr" ]; then fail "$label: wrote to stderr: $(cat "$work/stderr")"; return; fi
    for s in "$@"; do
        case "$out" in *"$s"*) ;; *) fail "$label: lacks $s: $out"; return ;; esac
    done
    pass "$label"
}
w() { printf '%b' "$2" >"$work/$1"; }
w parse.bas 'x = 1\nif x = 1 then\n    print "a"\n'
expect "a parse error" parse.bas 1 '"severity":"error"' '"code":"GB_DIAG_PARSE_ERROR"' '"path":"parse.bas"'
w bad.bas 'library bad\n    function g(\nend library\n'
w badlib.bas 'load bad from "bad.bas"\nprint "ran"\n'
expect "a library that does not parse, at its own path" badlib.bas 1 '"path":"./bad.bas","start":{"line":3' 'could not parse library file'
w nolib.bas 'load nosuchlib\nprint "ran"\n'
expect "a load that resolves nowhere" nolib.bas 1 '"subcode":1003' 'library not found: nosuchlib'
w nolib_block.bas 'program main(args)\n    load nosuchlib\n    print "ran"\nend program\n'
expect "and inside the program block, at its line" nolib_block.bas 1 '"start":{"line":2,"column":5}' 'library not found: nosuchlib'
w twice.bas 'function f()\n    return 1\nend function\nfunction f()\n    return 2\nend function\nprint f()\n'
expect "a function defined twice" twice.bas 1 '"start":{"line":4' 'defined twice'
w dead.bas 'x = 1\nprogram main(args)\n    print x\nend program\n'
expect "warning 2106, exiting 0" dead.bas 0 '"severity":"warning"' '"subcode":2106'
w shadow.bas 'function len(x)\n    return 1\nend function\nprint len("ab")\n'
expect "note 2102 through the sink, exiting 0" shadow.bas 0 '"severity":"note"' '"subcode":2102'
w stdlib_use.bas 'load dates\nload net\nprint dates.days_between({date}"2026-01-01", {date}"2026-01-03")\n'
expect "a stdlib load and a module load check clean" stdlib_use.bas 0
if "$G" --check "$work/parse.bas" extra >/dev/null 2>&1; then
    fail "--check took a program argument it cannot use"
else
    pass "--check refuses a program argument (it runs nothing)"
fi

echo "--- TIER agree ---"
agreed=0
for f in parse badlib nolib nolib_block twice; do
    a=$(cd "$work" && "$G" --check $f.bas 2>/dev/null)
    b=$(cd "$work" && "$G" --json-diagnostics $f.bas 2>&1 >/dev/null)
    if [ "$a" = "$b" ]; then agreed=$((agreed + 1)); else fail "agree $f:\n  --check:            $a\n  --json-diagnostics: $b"; fi
done
[ "$agreed" = 5 ] && pass "5 programs: --check prints what --json-diagnostics reports"

echo "--- TIER stdlib ---"
bad=""
n=0
for f in stdlib/*.bas; do
    n=$((n + 1))
    out=$(GBASIC_PATH=stdlib "$G" --check "$f" 2>&1) || bad="$bad $f"
    [ -z "$out" ] || bad="$bad $f"
done
if [ -z "$bad" ] && [ "$n" -ge 50 ]; then pass "$n libraries in stdlib/ check clean"; else fail "stdlib not clean:$bad"; fi

echo "--- TIER planted ---"
if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP planted (no python3)\n'
else
    # a fix's numbers applied to a file, as an agent would
    apply='
import json, sys
src = open(sys.argv[1], "rb").read()
d = json.loads(open(sys.argv[2]).readline())
f = d["fix"]
lines = src.split(b"\n")
off = lambda p: sum(len(l) + 1 for l in lines[:p["line"] - 1]) + p["column"] - 1
sys.stdout.buffer.write(src[:off(f["start"])] + f["text"].encode() + src[off(f["end"]):])
'
    ls stdlib/*.bas tests/*.bas examples/*.bas | sort >"$work/corpus"
    for kind in ne elseif endif wend endwhile let mod; do
        planted=0; restored=0; wrong=""
        while read -r f; do
            [ -f "${f%.bas}.err" ] && continue
            line=$(python3 tests/check/plant.py "$kind" "$f" "$work/p.bas") || continue
            planted=$((planted + 1))
            "$G" --check "$work/p.bas" >"$work/p.json" 2>/dev/null
            first=$(head -1 "$work/p.json")
            case "$first" in
                *"\"start\":{\"line\":$line,"*'"fix":'*) ;;
                *) wrong="$wrong $f:$line"; continue ;;
            esac
            python3 -c "$apply" "$work/p.bas" "$work/p.json" >"$work/fixed.bas"
            if cmp -s "$work/fixed.bas" "$f"; then restored=$((restored + 1)); else wrong="$wrong $f:$line(apply)"; fi
            [ "$planted" -ge 40 ] && break
        done <"$work/corpus"
        if [ -z "$wrong" ] && [ "$restored" -ge 5 ]; then
            pass "$kind: planted in $planted files of the tree; each the first diagnostic, its fix giving back the file byte for byte"
        else
            fail "$kind: $restored of $planted restored; wrong:$wrong"
        fi
    done
fi

echo "--- TIER calls ---"
# Every call resolved by the run's rules (docs/compatibility_1_0.md §5.2
# question 37): tests/check/calls.bas marks each line that must be reported,
# beside every form --check must leave alone (a variable holding a function,
# a record's method, a native module's verb, a window's part, a type lock, a
# modifier's declaration, a function declared below). The list is read by
# hand in tests/check/calls.expect.
GBASIC_PATH=stdlib "$G" --check tests/check/calls.bas >"$work/calls.json"
python3 -c '
import json,sys
for l in open(sys.argv[1]):
    # the file name, under EITHER separator: a path can be spelled with
    # backslashes on Windows, and then the whole path became the "name" and
    # every line of this tier and the one below it stopped matching
    d=json.loads(l); print(d["path"].replace("\\", "/").split("/")[-1], d["start"]["line"], d["start"]["column"], d["message"])' \
    "$work/calls.json" | tr -d '\r' >"$work/calls.got"
# `tr -d '\r'` BECAUSE PYTHON WRITES CRLF ON WINDOWS. Every one of the thirteen
# lines then differed from the golden by a trailing CR, `diff` reported one
# hunk of 13 against 13, and `head -8` showed the `---`, the `+++`, the `@@` and
# the first FIVE removed lines -- so the failure read as five diagnostics
# MISSING from --check, which is a serious-looking product defect that was not
# there (win11, 2026-12-14). The excerpt is wide enough to show both sides now:
# a diagnosis that shows one side of a diff is worse than none.
if diff -u tests/check/calls.expect "$work/calls.got" >"$work/calls.diff"; then
    pass "the twelve mistakes in calls.bas (six names renamed before 1.0: a builtin, native verbs, library stubs) and one in its library, and nothing else"
else
    sed 's/^/  /' "$work/calls.diff" | head -40
    fail "calls"
fi

echo "--- TIER agree ---"
# Each call --check reports, run, raises the same "undefined function: X".
agreed=0; disagreed=""
while read -r file line col rest; do
    [ "$file" = calls.bas ] || continue
    src=$(sed -n "${line}p" tests/check/calls.bas | sed "s/ *' REPORT.*//")
    printf 'load stats\nload callslib\nload mcp\nload mail as ml\n%s\n' "$src" >tests/check/agree_one.bas
    got=$(GBASIC_PATH=stdlib "$G" tests/check/agree_one.bas 2>&1 | sed -n 's/^runtime error at [^ ]*: //p' | sed 's/ -- .*//')
    want=$(sed 's/ -- .*//' <<<"$rest")
    if [ "$got" = "$want" ]; then agreed=$((agreed + 1)); else disagreed="$disagreed $line($got)"; fi
done <tests/check/calls.expect
rm -f tests/check/agree_one.bas
if [ -z "$disagreed" ] && [ "$agreed" -ge 12 ]; then
    pass "$agreed reported calls each raise the same when run"
else
    fail "agree:$disagreed"
fi

echo "--- TIER corpus ---"
# THE FALSE-ALARM BOUND: every .bas in the tree but the negative tests and
# calls.bas (whose mistakes are on purpose), and
# every stdlib library they load. The one report allowed is
# examples/add_uses_test.bas's `add`, which has no `load` on purpose (it is
# --add-loads' fixture).
n=0; reported=""
while read -r f; do
    n=$((n + 1))
    if GBASIC_PATH=stdlib timeout 20 "$G" --check "$f" 2>/dev/null |
       grep -q '"message":"undefined function\|"message":"invalid function call'; then
        reported="$reported $f"
    fi
done < <(find examples tests stdlib -name '*.bas' -not -name 'negative_*' -not -path 'tests/check/calls*' | sort)
if [ "$reported" = " examples/add_uses_test.bas" ] && [ "$n" -ge 1000 ]; then
    pass "$n files: no call reported but add_uses_test's add, which has no load on purpose"
else
    fail "corpus ($n files) reported:$reported"
fi

[ "$status" = 0 ] && echo "PASS tests/run_check.sh" || echo "FAIL tests/run_check.sh"
exit $status
