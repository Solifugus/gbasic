#!/usr/bin/env bash
# GATE-SCOPE: whole-tree -- runs every ```basic block on five pages, so a language change anywhere can break one
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -euo pipefail

# The documentation's gBASIC code is checked by RUNNING it.
#
# WHY THIS EXISTS. Three documentation sweeps in one day each missed the same
# defect class, because each was READING: 163 lines across the docs used `#` as
# a comment, which gBASIC does not have -- every one of those samples dies on
# the first character of the comment if a reader copies it. Beside them sat
# `r = try charge(card)`, teaching a `try` keyword the language has never had,
# and a file example still using the modifier spelling PLAT-BRACE retired in
# rc6. None of it was catchable by eye; all of it falls out of `./gbasic`.
#
# WHY NOT THE COOKBOOK HARNESS. The cookbooks INVERT ownership: the `.bas` file
# owns the code, `tools/sync_*_cookbook.sh` copies it into the page, and the
# suite fails while they disagree. That is right for a page of self-contained
# recipes and wrong here. A tutorial's code is interleaved teaching -- 71 blocks,
# most of them three lines illustrating one form -- and inverting it would turn
# every edit into a sync round trip and every fragment into a file of
# boilerplate. So the page stays the source of truth for its own code, and this
# suite verifies it in place.
#
# THE TIERS
#
#   PARSE   Every block must lex and parse. This is the tier that catches
#           everything listed above, and it needs no output to compare against.
#   RUN     Every block that can stand alone must also RUN to exit 0, which
#           catches what parsing cannot: a builtin that changed signature, a
#           library call that went away.
#   MARKERS Exemptions are declared IN the page, immediately above the fence,
#           and every one must be EARNED -- a block marked `needs-context` that
#           in fact runs clean fails this tier. Without that, the exemption
#           list becomes the place broken samples go to be forgotten.
#
#   <!--fragment: why-->    excused from PARSE and RUN. For deliberate
#                           non-programs: grammar sketches with `statement`
#                           placeholders, lists of syntax that is INVALID on
#                           purpose. The reason is required, not decorative.
#   <!--needs-context-->    must PARSE; excused from RUN. For a snippet that
#                           names something defined in the prose around it, or
#                           wants a file, a database or stdin.
#   <!--needs-network-->    must PARSE; excused from RUN. For a block that
#                           reaches the PUBLIC INTERNET.
#
# THE NETWORK MARKER EARNS ITSELF DIFFERENTLY, and the asymmetry is the whole
# reason it is a separate marker rather than a reuse of needs-context. Every
# other exemption must be earned BY FAILING -- a needs-context block that runs
# clean is a stale marker, which is what stops the list becoming where broken
# samples go to be forgotten. A network block CANNOT be held to that: it
# succeeds when the internet is there and fails when it is not.
#
# MEASURED 2026-10-10: the tutorial's `webclient.get("https://example.com")`
# failed TWO RUNS IN THREE with "Recv failure: Connection reset by peer", so
# this suite -- whose own header read "no network" -- was red about two thirds
# of the time for a reason that has nothing to do with gBASIC. A gate that goes
# red because a stranger's web server rate-limited you is a gate people learn
# to turn off, which is the failure this tree keeps writing down.
#
# So the earning test is STRUCTURAL instead: the block must actually contain a
# call that goes out (`webclient.`, `http.`, `smtp.` or `ldap.`). That cannot be
# satisfied by a block that merely broke, so the marker still cannot become a
# dumping ground.
#
# A ```text FENCE DIRECTLY BELOW an unmarked block is that block's printed
# output (tier `printed output`, 2027-01-01), compared byte for byte. The
# cookbooks have always held a recipe's output to a committed golden; the
# teaching pages showed outputs that nothing compared, so a library change
# could leave a page running clean and printing something else. It is opt-in
# by writing the fence, which is why it needed no migration: the tree had six
# such blocks the day it arrived, all in the tutorial's AI chapter.
#
# Headless, never skips, and makes no network request of its own. GBASIC_PATH
# points at the source stdlib so `load`-bearing examples resolve.

cd "$(dirname "$0")/.."
root="$PWD"

make >/dev/null

# Absolute, because each block runs with its CWD in a scratch directory (see
# below) and a relative stdlib path would not resolve from there.
export GBASIC_PATH="$root/stdlib"

# Every page whose ```basic blocks claim to be gBASIC, and how hard to press.
#
#   :run    PARSE + RUN. For pages that TEACH -- their examples are meant to be
#           copied and to work, so a block that cannot run is a defect unless it
#           says why.
#   :parse  PARSE only, for design pages whose blocks sketch proposals.
#           The reference was parse-only until 2026-11-29, on the reasoning
#           that running it needed ~60 markers "to say nothing useful". Run,
#           it said something: its XML section's own first example raised
#           (node.find, documented and missing), the server block's example
#           called `serve` unqualified, and a library loaded nowhere was
#           reported as lacking the function. Now 109 blocks run and 117 carry
#           needs-context, each earned by failing.
#   docs/ai/UNLEARN.md runs (2026-11-29): its header says every item is
#           checked against the binary, and nothing checked it.
#   The two statistics pages parse (2027-01-01): nothing read them at all, and
#           19 of their 33 blocks did NOT parse -- every one a listing of the
#           fields a result carries (`cp.beta   cp.alpha`, `mean(x)
#           median(x)`), which is reference material wearing a `basic` fence,
#           not broken code. The listings are tables and sentences now and the
#           recipes are held here. They stay :parse because a recipe names a
#           series the section above declared; running them would need a marker
#           on nearly every block, which says nothing.
DOCS="docs/tutorial.md:run README.md:run docs/ai/UNLEARN.md:run docs/reference.md:run docs/cookbook_econometrics_finance.md:parse docs/cookbook_social_behavioral.md:parse docs/webclient_design.md:parse docs/intake_design.md:parse"

failures=0
checks=0
pass() { checks=$((checks + 1)); printf '  ok   %s\n' "$1"; }
fail() { checks=$((checks + 1)); failures=$((failures + 1)); printf '  FAIL %s\n' "$1"; }

# A FRESH DIRECTORY PER PAGE, not one deleted and remade. On Windows a
# directory that is any live process's cwd CANNOT be deleted, and a doc example
# that leaves a child behind made the `rm -rf` between pages fail, printing
# "Device or resource busy" twice (win11, 2026-12-11). A new name per page
# cannot collide with a process still holding the last one, and the whole tree
# goes at EXIT, where one stubborn directory is in nobody's way -- best effort
# there, since the suite's verdict is not about the housekeeping.
all_work="$(mktemp -d)"
trap 'rm -rf "$all_work" 2>/dev/null || true' EXIT
page=0

grand_total=0

for entry in $DOCS; do
DOC="${entry%%:*}"; MODE="${entry##*:}"
printf '\n== %s (%s) ==\n' "$DOC" "$MODE"
page=$((page + 1))
work="$all_work/page$page"
mkdir -p "$work"

# Split the page into one file per fenced gbasic block, plus a manifest naming
# each block's line number and whichever marker precedes it. Done in python
# because the alternative is a markdown parser in awk.
python3 - "$DOC" "$work" <<'PY'
import re, sys, os
doc, work = sys.argv[1], sys.argv[2]
# UTF-8 and no newline translation, both ways: on Windows python reads the
# locale's code page and writes \r\n, so the manifest's marker column arrived
# as "fragment\r", matched nothing, and every exemption on the page vanished.
src = open(doc, encoding="utf-8", newline="").read()
lines = src.splitlines()
manifest = []
for i, m in enumerate(re.finditer(r'```basic\n(.*?)```', src, re.S)):
    line = src[:m.start()].count('\n') + 1          # 1-based line of the fence
    # the marker, if any, is the nearest non-blank line above the fence
    marker = ""
    j = line - 2
    while j >= 0 and lines[j].strip() == "":
        j -= 1
    if j >= 0:
        t = lines[j].strip()
        if t.startswith("<!--fragment:") and t.endswith("-->"):
            marker = "fragment"
        elif t == "<!--needs-context-->":
            marker = "needs-context"
        elif t == "<!--needs-network-->":
            marker = "needs-network"
    path = os.path.join(work, f"block_{i:03d}.bas")
    open(path, "w", encoding="utf-8", newline="").write(m.group(1))
    # A ```text fence DIRECTLY BELOW an unmarked block is that block's printed
    # output, and is then held to it byte for byte -- the cookbooks' discipline
    # (a recipe's output is a committed golden) reaching the teaching pages,
    # which until now showed outputs nothing compared. Opt-in by writing one:
    # a block with no ```text under it is unaffected, which is why this cost
    # no migration when it arrived (2027-01-01: 6 such blocks in the tree,
    # all in the tutorial's AI chapter).
    if not marker:
        mt = re.match(r'\n+```text\n(.*?)```', src[m.end():], re.S)
        if mt:
            open(path[:-4] + ".expected", "w", encoding="utf-8",
                 newline="").write(mt.group(1))
    manifest.append(f"{i:03d}\t{line}\t{marker}")
open(os.path.join(work, "manifest"), "w", newline="").write("\n".join(manifest) + "\n")
PY

total=0; parsed=0; ran=0; fragments=0; contextual=0; networked=0; printed=0
parse_bad=(); run_bad=(); unearned=(); unbuilt=(); out_bad=()

while IFS=$'\t' read -r idx line marker; do
    total=$((total + 1))
    src="$work/block_$idx.bas"

    if [[ "$marker" == "fragment" ]]; then
        fragments=$((fragments + 1))
        continue
    fi

    # --- PARSE: --ast reaches the parser and stops, so it separates a parse
    # failure from a runtime one without executing anything.
    if ! "$root/gbasic" --ast "$src" >/dev/null 2>"$work/err"; then
        if command grep -qE "^syntax error at" "$work/err"; then
            parse_bad+=("$DOC:$line  $(sed 's/^[a-z ]*error at [^ ]*: //' "$work/err" | head -1)")
            continue
        fi
    fi
    parsed=$((parsed + 1))

    if [[ "$MODE" == "parse" ]]; then
        continue
    fi

    # --- RUN. A marked block only has to be shown NOT to run clean, so it gets
    # a short leash: several are servers, which stay alive on purpose and would
    # otherwise burn the full budget each. An unmarked block gets longer,
    # because a doc example that needs more than that is its own problem.
    set +e
    # RUN IN A SCRATCH DIRECTORY, not the repo. Doc examples write files --
    # the README and tutorial both open a SQLite database called `app.db` --
    # and with the repo as CWD those land in the working tree. That is how
    # `app.db` came to be committed by accident in 05c54aa: a test artifact
    # swept up by `git add -A`. A suite must not modify the tree it is testing.
    mkdir -p "$work/cwd"
    # THE SAME DISPLAY EVERYWHERE: Qt's offscreen platform. A block that opens
    # a window behind `if not ui.can_display() then return` ran clean on a
    # headless machine and not on this one, so whether its needs-context
    # marker was earned depended on the machine (riscv64 VM, 2026-11-11).
    export QT_QPA_PLATFORM=offscreen
    if [[ "$marker" == "needs-context" ]]; then
        ( cd "$work/cwd" && timeout 2 "$root/gbasic" "$src" ) >"$work/out" 2>"$work/rerr" </dev/null
    else
        ( cd "$work/cwd" && timeout 10 "$root/gbasic" "$src" ) >"$work/out" 2>"$work/rerr" </dev/null
    fi
    rc=$?
    set -e

    if [[ "$marker" == "needs-context" ]]; then
        contextual=$((contextual + 1))
        # The exemption must be EARNED: if it runs clean, the marker is stale.
        if [[ $rc -eq 0 ]]; then
            unearned+=("$DOC:$line  marked needs-context but runs clean")
        fi
        continue
    fi
    if [[ "$marker" == "needs-network" ]]; then
        networked=$((networked + 1))
        # EARNED STRUCTURALLY, not by failing -- see the header. A block that
        # reaches nothing out of the process has no business carrying this.
        if ! command grep -qE '(webclient|http|smtp|ldap)\.' "$src"; then
            unearned+=("$DOC:$line  marked needs-network but makes no outgoing call")
        fi
        continue
    fi

    if [[ $rc -ne 0 ]]; then
        reason="$(head -1 "$work/rerr" | sed 's/^[a-z ]*error at [^ ]*: //')"
        # A BUILD that lacks what the block uses is not a defect in the PAGE:
        # the block may be perfectly right and this binary unable to show it
        # (a lean build, or Windows before a module's milestone). Counted and
        # NAMED rather than passed -- it is not in `ran` -- and only a refusal
        # in the binary's own words qualifies, so a full build, where nothing
        # refuses, still holds every block to running clean.
        if command grep -qE 'not available in this build|requires OpenSSL|not available on Windows' "$work/rerr"; then
            unbuilt+=("$DOC:$line  $reason")
        else
            run_bad+=("$DOC:$line  $reason")
        fi
        continue
    fi
    ran=$((ran + 1))

    # The page PRINTS this block's output; hold it to what the block printed.
    exp="$work/block_$idx.expected"
    if [[ -f "$exp" ]]; then
        printed=$((printed + 1))
        if ! command diff -u "$exp" "$work/out" > "$work/odiff" 2>&1; then
            out_bad+=("$DOC:$line  the page's output block is not what the block printed")
            while IFS= read -r dl; do out_bad+=("    $dl"); done < <(head -12 "$work/odiff")
        fi
    fi
done < "$work/manifest"

printf 'TIER parse\n'
if [[ ${#parse_bad[@]} -eq 0 ]]; then
    pass "every block lexes and parses ($parsed of $total; $fragments declared fragments)"
else
    fail "every block lexes and parses (${#parse_bad[@]} failed)"
    printf '    %s\n' "${parse_bad[@]}"
fi

if [[ "$MODE" == "parse" ]]; then
    printf '  -- %d blocks parsed; %d declared fragments (parse-only page)\n' "$parsed" "$fragments"
    grand_total=$((grand_total + total))
    continue
fi

printf 'TIER run\n'
if [[ ${#run_bad[@]} -eq 0 ]]; then
    pass "every self-contained block runs to exit 0 ($ran of $total)"
else
    fail "every self-contained block runs to exit 0 (${#run_bad[@]} failed)"
    printf '    %s\n' "${run_bad[@]}"
    printf '    (if the block genuinely needs surrounding context, mark it\n'
    printf '     <!--needs-context--> on the line above its fence, or\n'
    printf '     <!--needs-network--> if it reaches the public internet)\n'
fi
if [[ ${#unbuilt[@]} -gt 0 ]]; then
    printf '  SKIP %d block(s) not runnable in THIS build (not counted as run):\n' "${#unbuilt[@]}"
    printf '    %s\n' "${unbuilt[@]}"
fi

if [[ $printed -gt 0 || ${#out_bad[@]} -gt 0 ]]; then
    printf 'TIER printed output\n'
    if [[ ${#out_bad[@]} -eq 0 ]]; then
        pass "every block with a \`\`\`text block under it printed exactly that ($printed)"
    else
        fail "every block with a \`\`\`text block under it printed exactly that"
        printf '    %s\n' "${out_bad[@]}"
    fi
fi

printf 'TIER markers\n'
if [[ ${#unearned[@]} -eq 0 ]]; then
    pass "every exemption is earned ($contextual contextual, $fragments fragments)"
else
    fail "every exemption is earned (${#unearned[@]} stale)"
    printf '    %s\n' "${unearned[@]}"
    printf '    (remove the marker: the block runs on its own now)\n'
fi

printf '  -- %d blocks: %d run, %d contextual, %d fragments\n' \
    "$total" "$ran" "$contextual" "$fragments"
grand_total=$((grand_total + total))
done

# A page that stopped containing code would otherwise pass by checking nothing.
if [[ $grand_total -lt 200 ]]; then
    printf 'FAIL coverage floor: only %d gbasic blocks found across the pages\n' "$grand_total"
    exit 1
fi

if [[ $failures -gt 0 ]]; then
    printf '\nFAIL tests/run_doc_examples.sh (%d of %d checks failed)\n' "$failures" "$checks"
    exit 1
fi

printf '\nPASS tests/run_doc_examples.sh (%d gbasic blocks across %d pages)\n' \
    "$grand_total" "$(echo $DOCS | wc -w)"
