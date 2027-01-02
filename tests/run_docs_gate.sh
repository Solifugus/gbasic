#!/usr/bin/env bash
# GATE-SCOPE: whole-tree -- sweeps docs/ against the tree in both directions, so any change can falsify a page
# Executable-docs gate (PLAN.md Phase D3, deliverable 4).
#
# The AI cookbook (docs/ai/COOKBOOK.md) promises that every idiom points at a
# real, suite-verified file. This gate enforces that promise: every file the
# cookbook references must (a) exist and (b) be wired into some test runner —
# either named in a tests/*.sh case list, or covered by a directory glob a runner
# uses (e.g. run_gui_parse.sh globs examples/gi/*.bas). It does not re-run the
# programs; the suites already do that.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -u

cd "$(dirname "$0")/.."

COOK=docs/ai/COOKBOOK.md
if [ ! -f "$COOK" ]; then
    echo "FAIL run_docs_gate: $COOK not found"
    exit 1
fi

# Runners to search, excluding this gate itself.
runners=$(ls tests/*.sh tests/lsp/*.sh 2>/dev/null | grep -v 'run_docs_gate.sh')

# `packaging/` joined this list when the shipping guide landed: COOKBOOK
# referenced packaging/example-app/app/notesd.bas and the gate could not see
# it, so a cookbook entry pointed at a file nothing checked -- the exact hole
# this gate exists to close.
refs=$(grep -oE '(examples|tests|packaging)/[A-Za-z0-9_./-]+\.(bas|gb)' "$COOK" | sort -u)
if [ -z "$refs" ]; then
    echo "FAIL run_docs_gate: no file references found in $COOK"
    exit 1
fi

status=0
for f in $refs; do
    if [ ! -f "$f" ]; then
        echo "FAIL missing        $f"
        status=1
        continue
    fi
    base=$(basename "$f")
    stem="${base%.*}"
    ext="${f##*.}"
    glob="$(dirname "$f")/*.$ext"
    if grep -qF "$stem" $runners 2>/dev/null || grep -qF "$glob" $runners 2>/dev/null; then
        echo "PASS wired          $f"
    else
        echo "FAIL not wired      $f"
        status=1
    fi
done

if [ "$status" -ne 0 ]; then
    echo "run_docs_gate: some cookbook references are missing or unwired"
fi

# --- Performance claims must be able to expire ---------------------------------
#
# UNLEARN.md told readers that `arr[i]` and `append` were O(n^2) for six weeks
# after a copy-on-write package made them linear. Nothing failed. The claim was
# then repeated into a phase report without measurement and scoped a whole phase
# against a problem that no longer existed.
#
# The rule that prevents a repeat: every performance claim must cite a RUNNER,
# and that runner must assert the claim in its own direction. A runner is
# required rather than a `.bas` golden because a golden asserts VALUES, and no
# arrangement of values can tell you what something costs — only a runner times
# anything. So:
#
#   * a claim that something IS slow is carried by a negative control, which
#     fails when the thing gets fixed (run_arridx.sh requires repeated string
#     concatenation to exceed the quadratic gate);
#   * a claim that something is NOT slow is carried by a shape tier, which fails
#     when it regresses (run_arridx.sh, run_stridx.sh).
#
# Either way the claim has an expiry: change the behaviour and a test goes red,
# so the doc cannot quietly become a lie.
#
# TWO LIMITS, STATED SO NOBODY MISTAKES THIS FOR MORE THAN IT IS:
#
#   1. It checks the CITATION, not the semantics. It cannot read a runner and
#      decide whether its assertions really match the prose. What it guarantees
#      is that every claim points at a live runner, so there is always something
#      that can go red and somewhere to look when it does.
#   2. In COOKBOOK.md it finds claims by KEYWORD, and prose can always make a
#      cost claim without using one. That is not hypothetical: the bullet
#      "remember `append` copies" was stale for months, sat two lines from a
#      cited one, and tripped no trigger until it was found by reading. The word
#      list below was widened to catch that shape; it will not catch every shape.
#
# The UNLEARN.md half has neither weakness, because it checks every bullet in the
# section regardless of wording. Prefer putting a performance claim there.
perf_status=0

# Emit one line per markdown bullet (continuation lines folded in).
fold_bullets() {
    awk '/^- /{if(b!="")print b; b=$0; next}
         {if(b!="")b=b" "$0}
         END{if(b!="")print b}'
}

check_citation() { # label bullet-text
    local label=$1 bullet=$2 runner
    runner=$(printf '%s\n' "$bullet" | grep -oE 'tests/run_[A-Za-z0-9_]+\.sh' | head -1)
    if [ -z "$runner" ]; then
        printf 'FAIL uncited perf   %s\n' "$label"
        printf '     a performance claim must cite a tests/run_*.sh that asserts it,\n'
        printf '     so that changing the behaviour makes a test fail rather than the\n'
        printf '     documentation quietly become wrong.\n'
        perf_status=1
        return
    fi
    if [ ! -f "$runner" ]; then
        printf 'FAIL missing runner %s -> %s\n' "$label" "$runner"
        perf_status=1
        return
    fi
    printf 'PASS perf cited     %-58s -> %s\n' "$label" "$runner"
}

# UNLEARN.md: every bullet in the performance-traps section.
UNLEARN=docs/ai/UNLEARN.md
if [ ! -f "$UNLEARN" ]; then
    echo "FAIL run_docs_gate: $UNLEARN not found"
    exit 1
fi
perf_section=$(awk '/^## Performance traps/{f=1;next} f && (/^---/ || /^## /){exit} f' "$UNLEARN")
if [ -z "$(printf '%s' "$perf_section" | tr -d '[:space:]')" ]; then
    echo "FAIL run_docs_gate: no '## Performance traps' section in $UNLEARN"
    echo "     If the section was renamed, update this gate with it -- silently"
    echo "     checking nothing is exactly the failure this gate exists to stop."
    exit 1
fi
while IFS= read -r bullet; do
    [ -n "$bullet" ] || continue
    label="UNLEARN: $(printf '%s' "$bullet" | sed -e 's/^- //' -e 's/\*\*//g' | cut -c1-52)"
    check_citation "$label" "$bullet"
done <<EOF
$(printf '%s\n' "$perf_section" | fold_bullets)
EOF

# reference.md: EVERY PARAGRAPH THAT MAKES A COMPLEXITY CLAIM MUST CITE A SUITE.
#
# Added 2026-10-02, and the reason is a page that was true when written and
# falsified by a shipped phase. `docs/reference.md` told readers that
# `mid(s, i, 1)` is O(i) and a per-character scan therefore O(n^2). PLAT-STRIDX
# removed both costs and nobody updated the page, so for a full release the
# reference told readers to avoid the thing that had become fast -- and a reader
# who believes `mid` is O(i) rewrites a linear loop into something WORSE. Found
# by the gbasic-books session, which had a drafted chapter carrying a "the
# reference is wrong here" callout.
#
# THE CHECKLIST WAS ALREADY NOTIONALLY IN PLACE AND FAILED ANYWAY, three times
# against design documents and once here, so this is a gate rather than a line in
# a procedure. The REFERENCE is the one document a reader is entitled to trust
# without checking, and it was the last one with no gate on its cost claims --
# UNLEARN's performance section and COOKBOOK's cost bullets have had one since
# PLAT-DEBT 1.
#
# PARAGRAPHS WITH A LOOKAHEAD, not lines: a claim, its elaboration and its
# citation are normally three paragraphs of one discussion, so a claim paragraph
# is satisfied by a citation in itself or the next three. A line window either
# misses the citation or reaches into the next subject -- and a whole-document
# search would be satisfied by one citation anywhere on a 7,000-line page.
# MEASURED on today's page: at a lookahead of 0 FOUR of the nine claims go red,
# which is what says the window is load-bearing rather than decoration -- the
# `mid` discussion is three claim paragraphs followed by its citation. The upper
# bound is a JUDGEMENT and not a measurement, and the file says so rather than
# implying otherwise: 12 also passes here, because nothing on the page currently
# has an uncited claim within twelve paragraphs of an unrelated citation.
#
# AND THE TRIGGER WORDS ARE NARROWER THAN THE OBVIOUS SET, because the first run
# of this tier produced a false positive that taught the lesson: `amortized` is a
# LENDING ACCRUAL BASIS in this document (`basis` is `"amortized"`), not a
# complexity claim. The tier's own rule is reword-rather-than-exempt, and that
# would have been the wrong remedy here -- the prose was right and the TRIGGER was
# wrong. `amortized O(1)` still trips on `O(1`, so narrowing costs no coverage.
#
# What it checks is the CITATION, not the semantics -- same limit the tiers above
# state. A paragraph that trips the trigger and is not really a cost claim should
# be REWORDED rather than exempted, because an exemption list is the thing that
# rots; `mail.is_ascii`'s stray "O(1)" was reworded for exactly that reason, and
# its real content (it compares byte_count with len rather than scanning) survived.
ref_uncited=0
ref_report="$(awk '
BEGIN { RS = ""; n = 0; LOOKAHEAD = 3 }
{ para[n] = $0; n++ }
END {
    claims = 0
    for (i = 0; i < n; i++) {
        if (para[i] !~ /O\(n|O\(i|O\(1|quadratic/) continue
        claims++
        ok = 0
        for (j = i; j <= i + LOOKAHEAD && j < n; j++)
            if (para[j] ~ /run_[a-z0-9_]+\.sh/) { ok = 1; break }
        if (!ok) {
            one = para[i]; gsub(/\n/, " ", one)
            printf "UNCITED\t%s\n", substr(one, 1, 96)
        }
    }
    printf "COUNT\t%d\n", claims
}' docs/reference.md)"
ref_checked="$(printf '%s\n' "$ref_report" | awk -F'\t' '$1 == "COUNT" { print $2 }')"
while IFS= read -r line; do
    case "$line" in
        UNCITED*)
            echo "FAIL ref perf      a complexity claim with no suite cited: $(printf '%s' "$line" | cut -f2-)..."
            echo "                   cite the tests/run_*.sh that asserts it, or reword to drop the claim"
            ref_uncited=1; status=1 ;;
    esac
done <<EOF
$ref_report
EOF
if [ "${ref_checked:-0}" -lt 3 ]; then
    # A scanner that matches nothing reports a clean run, which is how a gate goes
    # quiet without going red. The reference has carried stale cost claims for as
    # long as it has existed, so a zero here is a broken scanner and not a clean page.
    echo "FAIL ref perf      only ${ref_checked:-0} complexity paragraphs found in docs/reference.md -- the scanner stopped matching, it did not pass"
    status=1
elif [ "$ref_uncited" = "0" ]; then
    echo "PASS ref perf       all $ref_checked complexity claims in reference.md cite a suite"
fi

# COOKBOOK.md: any bullet that makes a claim about cost. The trigger words are
# deliberately few and blunt; a bullet that trips one and is not really a
# performance claim should be reworded rather than exempted, because an
# exemption list is the thing that rots.
while IFS= read -r bullet; do
    [ -n "$bullet" ] || continue
    grep -qE 'O\(n²\)|O\(n\^2\)|O\(1\)|quadratic|superlinear|linear|amortized|copies' <<<"$bullet" || continue
    label="COOKBOOK: $(printf '%s' "$bullet" | sed -e 's/^- //' -e 's/\*\*//g' | cut -c1-51)"
    check_citation "$label" "$bullet"
done <<EOF
$(fold_bullets <"$COOK")
EOF

if [ "$perf_status" -ne 0 ]; then
    echo "run_docs_gate: a performance claim has no test that can prove it stale"
    status=1
fi

# --- (3) The documentation index must be complete, in both directions ---------
#
# docs/README.md is the only place that lists every document AND says whether it
# describes shipped behaviour or proposes unbuilt work. That distinction is the
# one this project keeps getting hurt by -- a design proposal read as a
# description, and stale status lines claiming unbuilt what shipped months ago
# (four corrected on 2026-08-15, one of which turned a working module into a
# release blocker). An index nobody maintains would reproduce the same failure
# one level up, so it is checked rather than trusted: every doc must appear, and
# every link must resolve.
INDEX=docs/README.md
if [ ! -f "$INDEX" ]; then
    echo "FAIL missing        $INDEX (the documentation index)"
    status=1
else
    for f in docs/*.md docs/ai/*.md; do
        rel="${f#docs/}"
        [ "$rel" = "README.md" ] && continue
        if ! grep -qF "($rel)" "$INDEX"; then
            echo "FAIL not indexed    $f -- add it to $INDEX with a status"
            status=1
        fi
    done
    # Every relative link in the index must point at a real file.
    for link in $(grep -oE '\]\([A-Za-z0-9_./-]+\.md\)' "$INDEX" | sed 's/^](//; s/)$//'); do
        case "$link" in
            ../*) target="${link#../}" ;;
            *)    target="docs/$link" ;;
        esac
        if [ ! -f "$target" ]; then
            echo "FAIL index dangling $link -- $INDEX links to a file that does not exist"
            status=1
        fi
    done
    if [ "$status" -eq 0 ]; then
        echo "PASS index          every doc listed in $INDEX, every link resolves"
    fi
fi

# --- (4) The licence must stay unambiguous -------------------------------------
#
# gBASIC is Apache-2.0, all of it. A file whose licence is unclear is worse than
# either choice -- a user cannot tell what they may do. So: every stdlib library
# declares an SPDX identifier, LICENSING.md lists every one of them, and the two
# agree. Adding a library without a licence header fails here.
#
# THE SECOND HALF IS THE ONE THAT MATTERS NOW, and it replaces the old check
# that the AGPL list really declared AGPL. Until 2026-09-27 ten libraries were
# AGPL-3.0-or-later; the split is retired, and what must not happen is that a
# copyleft library arrives back in the tree unannounced -- through a paste, a
# vendored file or a contribution carrying its own header. A single-licence
# tree is a claim that has to be CHECKED, or it is just a sentence on a page.
# So anything that is not Apache-2.0 is named and fails.
LICMAP=LICENSING.md
if [ ! -f "$LICMAP" ]; then
    echo "FAIL missing        $LICMAP (the licence map)"
    status=1
else
    lic_ok=1
    for f in stdlib/*.bas; do
        base=$(basename "$f" .bas)
        spdx=$(grep -m1 -oE 'SPDX-License-Identifier: [A-Za-z0-9.+-]+' "$f" | sed 's/.*: //')
        if [ -z "$spdx" ]; then
            echo "FAIL no SPDX        $f -- add a licence header and list it in $LICMAP"
            lic_ok=0; status=1; continue
        fi
        # The map lists names as `word` inside the section for their licence.
        if ! grep -qF "\`$base\`" "$LICMAP"; then
            echo "FAIL unmapped       $f declares $spdx but is not listed in $LICMAP"
            lic_ok=0; status=1
        fi
        # And the half that keeps this a single-licence tree: nothing else.
        if [ "$spdx" != "Apache-2.0" ]; then
            echo "FAIL licence alien  $f declares $spdx -- gBASIC is Apache-2.0 only; see $LICMAP"
            lic_ok=0; status=1
        fi
    done
    [ "$lic_ok" = "1" ] && echo "PASS licensing      every stdlib library declares Apache-2.0 and matches $LICMAP"
fi

# --- PLAT-DEBT 2: claims about the STATE of the product ---------------------
#
# Two tripwires, both added after a documentation sweep found the same rot in
# three places at once, none of which reading had caught across several
# previous sweeps:
#
#   * README.md said the WebServer had "no TLS, routing, middleware, static
#     files, streaming" -- while run_web_tls.sh, run_web_routes.sh and
#     run_web_stream.sh were green in the same tree;
#   * docs/webclient_design.md, marked Shipped in the index, opened with "No
#     webclient runtime implementation exists yet";
#   * docs/project_state.md named two stdlib libraries that do not exist
#     (`sourceview`, `text`) and omitted four that do.
#
# A prose sweep cannot see any of these, because each reads perfectly well on
# its own page. Only comparing the page against the tree can.

# 1. The stdlib roster. Both directions: a library that exists must be named,
#    and a name must exist. The second half is what catches `sourceview`.
STATE=docs/project_state.md
if [ -f "$STATE" ]; then
    roster_ok=1
    # Only the bullet list is the roster. A following prose paragraph may
    # legitimately name a library that does not exist (this file's own note
    # about `sourceview` did), so bullets and their indented continuations are
    # the roster and nothing else is.
    section=$(awk '/^## Standard-Library Toolkits/{f=1} f&&/^## /&&!/Standard-Library/{exit} f' "$STATE" \
              | awk '/^- /{b=1} /^[^ -]/{b=0} b')
    for f in stdlib/*.bas; do
        [ -e "$f" ] || continue
        base=$(basename "$f" .bas)
        if ! grep -qF "\`$base\`" <<<"$section"; then
            echo "FAIL roster missing $STATE does not name stdlib/$base.bas -- add it to the toolkit list"
            roster_ok=0; status=1
        fi
    done
    for n in $(printf '%s' "$section" | grep -oE '`[a-z_]+`' | tr -d '`' | sort -u); do
        # Prose words inside the section that are not library names would trip
        # this, so only names that LOOK like a library are checked: a name is
        # exempt if it is a documented module rather than a stdlib file.
        case "$n" in
            xlsx|sqlite|pg|odbc|ldap|webclient|webserver|xml|gi|gui|process|reflect) continue ;;
        esac
        if [ ! -f "stdlib/$n.bas" ]; then
            echo "FAIL roster ghost   $STATE names \`$n\` but stdlib/$n.bas does not exist"
            roster_ok=0; status=1
        fi
    done
    [ "$roster_ok" = "1" ] && echo "PASS roster         $STATE names every stdlib library, and no library it does not have"
fi

# 1b. THE SAME CHECK ON THE README, which is the page a stranger actually
#     reads, and which rotted for exactly the reason project_state did: it said
#     "Twenty-eight pure-gBASIC libraries" while the tree held forty. Twelve had
#     been added -- the whole finance and accounting family, and the whole
#     business-automation-reasoning family -- without the list moving, and no
#     check could see it because this tier only ever looked at project_state.
#
#     The stated COUNT is checked too. A list can be complete and still open
#     with a stale number, and the number is the part a reader believes without
#     counting.
if [ -f README.md ]; then
    readme_ok=1
    rsection=$(awk '/^### The standard library/{f=1} f&&/^Two larger example/{exit} f' README.md)
    for f in stdlib/*.bas; do
        [ -e "$f" ] || continue
        base=$(basename "$f" .bas)
        if ! grep -qF "\`$base\`" <<<"$rsection"; then
            echo "FAIL roster missing README.md does not name stdlib/$base.bas in its standard-library section"
            readme_ok=0; status=1
        fi
    done
    for n in $(printf '%s' "$rsection" | grep -oE '`[a-z_]+`' | tr -d '`' | sort -u); do
        case "$n" in
            xlsx|sqlite|pg|odbc|ldap|webclient|webserver|xml|gi|process|reflect) continue ;;
        esac
        if [ ! -f "stdlib/$n.bas" ]; then
            echo "FAIL roster ghost   README.md names \`$n\` but stdlib/$n.bas does not exist"
            readme_ok=0; status=1
        fi
    done
    want=$(ls stdlib/*.bas 2>/dev/null | wc -l)
    # The count may be a numeral or a word, including a compound like
    # "Twenty-eight" -- which the first version of this parser read as 20. It
    # still failed (20 != 40) and it failed for the wrong reason, and would
    # have PASSED a stale "Twenty-eight" on a tree of twenty.
    said=$(printf '%s' "$rsection" | grep -m1 'pure-gBASIC libraries')
    n=$(printf '%s' "$said" | awk '
        BEGIN{
            split("one two three four five six seven eight nine", u, " ")
            for (i in u) v[u[i]] = i
            v["ten"]=10; v["eleven"]=11; v["twelve"]=12; v["thirteen"]=13
            v["fourteen"]=14; v["fifteen"]=15; v["sixteen"]=16
            v["seventeen"]=17; v["eighteen"]=18; v["nineteen"]=19
            v["twenty"]=20; v["thirty"]=30; v["forty"]=40; v["fifty"]=50
            v["sixty"]=60; v["seventy"]=70; v["eighty"]=80; v["ninety"]=90
        }
        {
            if (match($0, /^[0-9]+/)) { print substr($0, 1, RLENGTH); exit }
            head = tolower($1)
            gsub(/[^a-z-]/, "", head)
            total = 0; got = 0
            k = split(head, parts, "-")
            for (i = 1; i <= k; i++) if (parts[i] in v) { total += v[parts[i]]; got = 1 }
            if (got) print total
        }')
    if [ -z "$n" ]; then
        echo "FAIL roster count   README.md standard-library section states no library count"
        readme_ok=0; status=1
    elif [ "$n" != "$want" ]; then
        echo "FAIL roster count   README.md says $n libraries (\"$(printf '%s' "$said" | cut -d' ' -f1)\"); the tree has $want"
        readme_ok=0; status=1
    fi
    [ "$readme_ok" = "1" ] && echo "PASS roster README  README.md names every stdlib library and states the right count ($want)"
fi

# 1c. THE PLATFORM CLAIM, against the CI configuration that is its only
#     evidence. A README that names the platforms it is tested on is a claim
#     like any other, and this one has two ways to go stale: CI moves to a
#     newer Ubuntu and the README goes on naming the old one, or CI gains a
#     macOS or Windows runner and the README goes on saying neither is tested.
#     Both directions are checked.
CI=.github/workflows/ci.yml
if [ -f "$CI" ] && [ -f README.md ]; then
    plat_ok=1
    # Collapsed to ONE LINE: the claim spans a line break ("macOS and Windows"
    # ends one line and "are **not** tested" begins the next), and grep is
    # line-oriented, so the macOS/Windows half silently matched nothing until
    # this was red-proofed.
    plat=$(grep -m1 -A3 '^\*\*Platform' README.md | tr '\n' ' ')
    for v in $(grep -oE 'ubuntu-[0-9]+\.[0-9]+' "$CI" | sed 's/ubuntu-//' | sort -u); do
        if ! grep -qF "$v" <<<"$plat"; then
            echo "FAIL platform       $CI builds on Ubuntu $v and README.md's platform note does not say so"
            plat_ok=0; status=1
        fi
    done
    # A runner in a job marked `continue-on-error` is an EXPLORATION and makes
    # no claim: it cannot fail the build, so "CI builds on it" is exactly what
    # it does not say. Counting one would force the README to announce a
    # platform on the strength of a job whose whole purpose is to find out --
    # and the only way to satisfy it would be to overstate what is known.
    # Checked PER JOB, so a real gating macOS job still trips this.
    for other in macos windows; do
        gating=$(awk -v want="$other" '
            /^  [a-zA-Z0-9_-]+:[ \t]*$/ { job=$0; has=0; soft=0 }
            $0 ~ ("runs-on:.*" want) || $0 ~ (want "-[0-9a-z]+") { has=1 }
            /continue-on-error:[ \t]*true/ { soft=1 }
            /^  [a-zA-Z0-9_-]+:[ \t]*$/ && prev_has && !prev_soft { print "gating" }
            { if (job != "") { prev_has=has; prev_soft=soft } }
            END { if (has && !soft) print "gating" }
        ' "$CI" | head -1)
        if [ -n "$gating" ] \
           && grep -qiE "$other.*not|not.*$other" <<<"$plat"; then
            echo "FAIL platform       $CI has a gating $other runner but README.md says $other is not tested"
            plat_ok=0; status=1
        fi
    done
    [ "$plat_ok" = "1" ] && echo "PASS platform       README.md names the platforms CI actually builds on"
fi

# 1c-2. THE SUITE COUNT AND THE COOKBOOK COUNT, both of which the README states
#     as a number a reader believes without counting -- and both of which are
#     exactly the shape that rots. MEASURED when this check was written: the
#     README said "all 75 suites" against a tree holding 107, so it was
#     understating the gate by a third, and the roster tripwire beside it could
#     not see it because that one only reads the standard-library section.
#
#     Counted from the tree, never from a list, for the same reason run_all.sh
#     discovers by glob: a number maintained by hand is a number that drifts.
num_word() {
    awk '
        BEGIN{
            split("one two three four five six seven eight nine", u, " ")
            for (i in u) v[u[i]] = i
            v["ten"]=10; v["eleven"]=11; v["twelve"]=12; v["thirteen"]=13
            v["fourteen"]=14; v["fifteen"]=15; v["sixteen"]=16
            v["seventeen"]=17; v["eighteen"]=18; v["nineteen"]=19
            v["twenty"]=20; v["thirty"]=30; v["forty"]=40; v["fifty"]=50
            v["sixty"]=60; v["seventy"]=70; v["eighty"]=80; v["ninety"]=90
        }
        {
            w = tolower($1); gsub(/[^a-z0-9-]/, "", w)
            if (w ~ /^[0-9]+$/) { print w; exit }
            total = 0; got = 0
            k = split(w, parts, "-")
            for (i = 1; i <= k; i++) if (parts[i] in v) { total += v[parts[i]]; got = 1 }
            if (got) print total
        }'
}

if [ -f README.md ]; then
    count_ok=1
    libcount_tmp=$(mktemp)

    #     EVERY numeric suite claim, not just the one in the Tests section: the
    #     README states the count twice (the opening and `run_all.sh`), and a
    #     check that reads one of them leaves the other free to drift, which is
    #     the same shape as the rot it exists to catch.
    want_suites=$(ls tests/run_*.sh 2>/dev/null | grep -vc 'run_all\.sh$')
    said_suites=$(grep -oE '[0-9]+ (test )?suites' README.md | grep -oE '^[0-9]+')
    if [ -z "$said_suites" ]; then
        echo "FAIL suite count    README.md never states how many test suites there are"
        count_ok=0; status=1
    else
        for n in $said_suites; do
            if [ "$n" != "$want_suites" ]; then
                echo "FAIL suite count    README.md says $n suites; tests/ holds $want_suites"
                count_ok=0; status=1
            fi
        done
    fi

    #     THE WEBSITE'S OWN VERSION AND SUITE COUNT, which had rotted exactly
    #     the way the README's numbers do and with nothing watching: the site
    #     served `version: "0.1.0", suites: "127"` while the tree was at 0.2.1
    #     with 145 suites -- two releases and eighteen suites behind, on the page
    #     a visitor reads FIRST. The README is guarded above; the site was not,
    #     so the same claim was checked in one place and free in another.
    #
    #     Both apps are read. site.bas is the prototype and site_postgres.bas is
    #     what the deployment actually runs, so checking only one leaves the
    #     LIVE page free to drift -- which is the half that matters.
    site_version_ok=1
    want_version=$(sed -n 's/.*printf("gBASIC (Good BASIC) \([0-9][^%\\]*\).*/\1/p' src/main.c | head -1)
    for f in examples/gbasic_site/site.bas examples/gbasic_site/site_postgres.bas; do
        said=$(grep -oE 'version: "[0-9]+\.[0-9]+\.[0-9]+[^"]*"' "$f" | grep -oE '[0-9]+\.[0-9]+\.[0-9]+[^"]*')
        if [ -z "$said" ]; then
            echo "FAIL site version  $f states no version; the download page names one"
            site_version_ok=0; status=1
        elif [ "$said" != "$want_version" ]; then
            echo "FAIL site version  $f says $said; the interpreter is $want_version"
            site_version_ok=0; status=1
        fi
    done
    said_site_suites=$(grep -oE 'suites: "[0-9]+"' examples/gbasic_site/site.bas | grep -oE '[0-9]+')
    if [ -n "$said_site_suites" ] && [ "$said_site_suites" != "$want_suites" ]; then
        echo "FAIL site suites   site.bas says $said_site_suites suites; tests/ holds $want_suites"
        site_version_ok=0; status=1
    fi
    [ "$site_version_ok" = "1" ] && echo "PASS site claims    the site's version ($want_version) and suite count match the tree"

    #     BOTH spellings of the library count, for the same reason. The roster
    #     tier above reads only the standard-library section; the opening
    #     paragraph states the number again, where nothing was looking. Scoped
    #     to the two phrasings that mean THIS count, so "48 shared libraries"
    #     (a packaging measurement) and "4 libraries" (a different claim
    #     entirely) are not swept in -- nor is "Ten standard libraries are AGPL",
    #     which is a true statement about a SUBSET and is why the phrase checked
    #     is `pure-gBASIC libraries`, which has exactly one meaning here.
    want_libs=$(ls stdlib/*.bas 2>/dev/null | wc -l)
    grep -oiE '[a-z0-9-]+ pure-gBASIC libraries' README.md | while read -r said _; do
        n=$(printf '%s' "$said" | num_word)
        if [ -z "$n" ]; then
            echo "FAIL library count  README.md says \"$said ... libraries\" and the number cannot be read"
        elif [ "$n" != "$want_libs" ]; then
            echo "FAIL library count  README.md says $n libraries (\"$said\"); stdlib/ holds $want_libs"
        fi
    done > "$libcount_tmp" 2>/dev/null || true
    if [ -s "$libcount_tmp" ]; then
        cat "$libcount_tmp"
        count_ok=0; status=1
    fi
    rm -f "$libcount_tmp"

    # The cookbook list is the README's answer to "where do I actually learn
    # this", so a page missing from it is a page nobody finds.
    want_books=$(ls docs/*cookbook*.md 2>/dev/null | wc -l)
    bsection=$(awk '/^\*\*Cookbooks\*\*/{f=1} f&&/^\*\*Ship it\*\*/{exit} f' README.md)
    said_books=$(printf '%s' "$bsection" | grep -oiE '[a-z0-9-]+ of them' | num_word)
    if [ -z "$said_books" ]; then
        echo "FAIL cookbook count README.md cookbook section states no count"
        count_ok=0; status=1
    elif [ "$said_books" != "$want_books" ]; then
        echo "FAIL cookbook count README.md says $said_books cookbooks; docs/ holds $want_books"
        count_ok=0; status=1
    fi
    for f in docs/*cookbook*.md; do
        [ -e "$f" ] || continue
        if ! grep -qF "$(basename "$f")" <<<"$bsection"; then
            echo "FAIL cookbook list  README.md cookbook section does not link $f"
            count_ok=0; status=1
        fi
    done

    [ "$count_ok" = "1" ] && echo "PASS README counts  suite count ($want_suites) and cookbook list ($want_books) match the tree"
fi

# 1c-3. THE OPTIONAL-DEPENDENCY TABLE, against the Makefile that is its only
#     evidence. Every `HAVE_*` the build probes is a dependency a reader has to
#     be told about, and the README's table is where they are told. MEASURED
#     when this was written: the `ldap` module had shipped and appeared in
#     NEITHER the platform table nor the dependency table -- so the one page a
#     stranger reads did not know a module existed. Nothing could see it,
#     because the roster tiers read the standard-library section and `ldap` is
#     a native module rather than a stdlib file.
#
#     Names, not macros: the table says "libcurl", the Makefile says
#     HAVE_LIBCURL, so the macro tail is mapped to the spelling a reader would
#     recognise. GIO rides with GIR and is not separately installable.
if [ -f Makefile ] && [ -f README.md ]; then
    dep_ok=1
    deptable=$(awk '/^\| Dependency \| Enables \|/{f=1} f&&/^```/{exit} f' README.md)
    for m in $(grep -oE 'HAVE_[A-Z0-9_]+' Makefile | sort -u); do
        case "$m" in
            # Vendored source, nothing to install; it stands in for libxcrypt,
            # and the libxcrypt row says so.
            HAVE_YESCRYPT) want='third_party/yescrypt' ;;
            HAVE_SQLITE3)  want='sqlite3' ;;
            HAVE_LIBPQ)    want='libpq' ;;
            HAVE_ODBC)     want='ODBC' ;;
            HAVE_LDAP)     want='libldap' ;;
            HAVE_LIBCURL)  want='libcurl' ;;
            HAVE_LIBXCRYPT) want='libxcrypt' ;;
            HAVE_LIBCRYPTO) want='libcrypto' ;;
            HAVE_LIBSSL)   want='libssl' ;;
            HAVE_LIBXML2)  want='libxml2' ;;
            HAVE_ZLIB)     want='zlib' ;;
            # Qt is the one row that names a TOOL as well as a library,
            # because `moc` is required and is separately packaged --
            # run_ksyntax.sh learned the direct way that Qt6 can be
            # installed without its tools. 'Qt 6' is the spelling a
            # reader would recognise; the row says the rest.
            HAVE_QT)       want='Qt 6' ;;
            # NOT pkg-config-detected, unlike every other row: KDE
            # Frameworks ship CMake config and no .pc, so the Makefile
            # looks for the header directory. The README says so,
            # because a reader who tries pkg-config concludes it is
            # absent on a machine where it works.
            HAVE_KSYNTAX)  want='KSyntaxHighlighting' ;;
            HAVE_QT_SVG)   want='QtSvg' ;;
            # found by llvm-config, not pkg-config, as the row says
            HAVE_LLVM)     want='LLVM 18' ;;
            *) echo "FAIL dependency     Makefile probes $m and this check has no README spelling for it"
               dep_ok=0; status=1; continue ;;
        esac
        if ! grep -qiF "$want" <<<"$deptable"; then
            echo "FAIL dependency     Makefile probes $m and README.md's dependency table does not name $want"
            dep_ok=0; status=1
        fi
    done
    [ "$dep_ok" = "1" ] && echo "PASS dependency     README.md names every optional dependency the build probes"
fi

# 1d. THE STATS COOKBOOKS, against the rule that a function from another library
#     must be qualified. Both pages taught `ols(...)` after `load stats` -- 78
#     calls between them -- and nothing could see it: they are not in
#     run_doc_examples, and a parse-only check would not help if they were,
#     because an unqualified call PARSES perfectly well. It is only wrong at
#     run time, and only since the cross-library scan was removed.
#
#     Checked by comparing the fenced code against stats' own exports, which is
#     the only way to tell `stats.ols(...)` from a local helper named `ols`.
for page in docs/cookbook_social_behavioral.md docs/cookbook_econometrics_finance.md; do
    [ -f "$page" ] || continue
    # A call NOT preceded by a dot. Identifiers may contain digits --
    # `t_test_2sample` is one, and an earlier pattern that stripped them turned
    # it into `t_test_sample`, matched nothing, and passed while the page was
    # wrong. Found by red-proofing this tier, not by reading it.
    # THREE THINGS THIS GOT WRONG, all found by red-proofing and none by
    # reading it: identifiers may contain digits (`t_test_2sample` became
    # `t_test_sample` and matched nothing), the EXPORTS side needed the same
    # fix, and `comm` wants byte order where `sort` gives locale order -- it
    # said "input is not in sorted order" on stderr and returned nothing, so
    # the tier passed on a page that was wrong.
    bare=$(awk '/^```basic/{f=1;next} f&&/^```/{f=0;next} f' "$page" \
           | grep -oE "(^|[^[:alnum:]_.])[a-z_][a-z0-9_]*[[:space:]]*\(" \
           | sed -E 's/^[^a-z_]//; s/[[:space:]]*\($//' | LC_ALL=C sort -u)
    exports=$(grep -oE '^    function [a-z_][a-z0-9_]*' stdlib/stats.bas \
              | awk '{print $2}' | grep -v '^_' | LC_ALL=C sort -u)
    hits=$(LC_ALL=C comm -12 <(printf '%s\n' "$bare") <(printf '%s\n' "$exports") | tr '\n' ' ')
    if [ -n "$(printf '%s' "$hits" | tr -d ' ')" ]; then
        echo "FAIL cookbook qual  $page calls stats functions unqualified: $hits"
        status=1
    else
        echo "PASS cookbook qual  $page qualifies every stats call"
    fi
done

# 2. Negative capability claims contradicted by a test suite.
#
#    The vocabulary is derived FROM THE SUITE NAMES, not hand-listed, so a new
#    capability with a suite is covered the day it lands -- a hand-maintained
#    list of things-not-to-claim would rot exactly like the claims it guards.
#    A doc saying "no tls" or "does not support streaming" while
#    run_web_tls.sh / run_web_stream.sh exist and pass is the shape of every
#    instance found so far.
claims_ok=1
CAPS="tls routing streaming static pool"
for doc in README.md docs/reference.md docs/project_state.md; do
    [ -f "$doc" ] || continue
    for cap in $CAPS; do
        # Only suites that actually exist define a capability worth guarding.
        case "$cap" in
            tls)       suite=tests/run_web_tls.sh ;;
            routing)   suite=tests/run_web_routes.sh ;;
            streaming) suite=tests/run_web_stream.sh ;;
            static)    suite=tests/run_web_routes.sh ;;
            pool)      suite=tests/run_web_pool.sh ;;
        esac
        [ -f "$suite" ] || continue
        hit=$(grep -inE "(no|without|not support|does not do|lacks) [a-z, ]{0,40}$cap" "$doc" \
              | grep -iE "server|http|web" \
              | grep -viE "no longer|not support (websockets|chunked|multipart)" | head -1)
        if [ -n "$hit" ]; then
            echo "FAIL stale claim    $doc denies '$cap' but $suite exists:"
            echo "                    $(printf '%s' "$hit" | cut -c1-100)"
            claims_ok=0; status=1
        fi
    done
done
[ "$claims_ok" = "1" ] && echo "PASS state claims   no doc denies a capability that has a passing suite"

# 4. LICENSING.md AGAINST THE SPDX HEADERS. Which licence a file is under is
#    declared IN THE FILE, so the page is a summary of something authoritative
#    and can be checked against it rather than remembered.
#
#    It had rotted in exactly the way this gate exists to catch: "16 of the 26
#    standard libraries" while the tree held 65, measured 2026-09-23. The LISTS
#    were right -- somebody had kept them -- and only the sentence was wrong,
#    which is the half a reader is most likely to quote and least likely to
#    check. A licence count is not a detail: it is the sentence a company's
#    lawyer reads.
#
#    BOTH DIRECTIONS AND THE COUNT, because the three ways this page can lie are
#    a library missing from the list, a name on the list that no file declares,
#    and a number that no longer matches the list beside it. The licence split
#    was retired on 2026-09-27, so there is one list now instead of two -- and
#    the count is asserted against the FILES rather than against the list, or it
#    would only be the list agreeing with itself.
LIC=LICENSING.md
if [ -f "$LIC" ]; then
    lic_ok=1
    lic_apache=$(for f in stdlib/*.bas; do grep -q 'SPDX-License-Identifier:.*Apache' "$f" && basename "$f" .bas; done | sort -u)
    n_apache=$(printf '%s\n' "$lic_apache" | grep -c .)
    # A library with no SPDX header at all would be invisible to the list.
    n_files=$(ls stdlib/*.bas 2>/dev/null | wc -l)
    if [ "$n_apache" != "$n_files" ]; then
        echo "FAIL licence spdx   $((n_files - n_apache)) of $n_files stdlib files do not declare Apache-2.0"
        lic_ok=0; status=1
    fi
    lic_listed=$(awk '/^- All [0-9]+ standard libraries/{f=1;next} f&&/^## /{exit} f' "$LIC" \
                 | grep -o '`[a-z_0-9]*`' | tr -d '`' | sort -u)
    for n in $lic_apache; do
        grep -qx "$n" <<<"$lic_listed" \
            || { echo "FAIL licence list   $LIC does not list \`$n\`, but stdlib/$n.bas declares Apache-2.0"; lic_ok=0; status=1; }
    done
    for n in $lic_listed; do
        grep -qx "$n" <<<"$lic_apache" \
            || { echo "FAIL licence ghost  $LIC lists \`$n\`, but there is no stdlib/$n.bas declaring Apache-2.0"; lic_ok=0; status=1; }
    done
    grep -qF "all $n_files standard libraries" "$LIC" \
        || { echo "FAIL licence count  $LIC does not say \"all $n_files standard libraries\" (measured from the SPDX headers)"; lic_ok=0; status=1; }
    # EVERY mention has to agree, not just the lower-case one. The line above
    # matches `all N standard libraries`; the page also opens the LIST with
    # `- All N standard libraries in stdlib/:`, which is this check's own awk
    # ANCHOR -- so its number was never read and sat at 66 while the list beside
    # it was right, found 2026-10-14 by adding a library. A count in an anchor is
    # still a count a reader believes.
    for stale in $(grep -oE '[0-9]+ standard libraries' "$LIC" | grep -oE '^[0-9]+' | sort -u); do
        [ "$stale" = "$n_files" ] \
            || { echo "FAIL licence count  $LIC says \"$stale standard libraries\" somewhere; the tree has $n_files"; lic_ok=0; status=1; }
    done
    # The page must still SAY it is single-licence, or a reader is left guessing.
    grep -qF "under **one** license" "$LIC" \
        || { echo "FAIL licence claim  $LIC no longer states that gBASIC is under one licence"; lic_ok=0; status=1; }
    [ "$lic_ok" = "1" ] \
        && echo "PASS licensing      $LIC matches the SPDX headers (all $n_apache Apache-2.0) both ways, count included"
fi

# 5. docs/README.md's STATUS WORDS against its own legend. The page opens with
#    a four-row table saying what each status means, and then used three words
#    that table does not define -- `Design`, `Done` and `Draft` -- so a reader
#    who did the right thing and looked them up found nothing.
DREADME=docs/README.md
if [ -f "$DREADME" ]; then
    legend=$(awk '/^\| Status \| Means \|/{f=1;next} f&&!/^\|/{exit} f' "$DREADME" \
             | grep -oE '\*\*[A-Za-z]+\*\*' | tr -d '*' | sort -u)
    used=$(awk -F'|' 'NF>3 {gsub(/^ +| +$|\*/,"",$3); print $3}' "$DREADME" \
           | grep -E '^[A-Z][a-z]+$' | sort -u)
    status_ok=1
    for w in $used; do
        case "$w" in Status|Means) continue ;; esac
        grep -qx "$w" <<<"$legend" \
            || { echo "FAIL doc status     $DREADME uses status '$w', which its own legend does not define"; status_ok=0; status=1; }
    done
    [ "$status_ok" = "1" ] \
        && echo "PASS doc status     every status word in $DREADME is defined by its own legend"
fi

# 6. THE WARNING-CODE TABLE against the codes the source emits. It stopped at
#    2104 while 2105-2108 shipped, so a reader who did the right thing and
#    looked one up found nothing -- the same rot as the roster, in the file
#    whose entire job is to be looked things up in.
ERRDOC=docs/ai/ERRORS.md
if [ -f "$ERRDOC" ] && [ -f src/eval.c ]; then
    warn_table="$(mktemp)"
    awk '/^### Warning codes/{f=1} f&&/^## /{exit} f' "$ERRDOC" > "$warn_table"
    codes_ok=1
    # EVERY SHAPE THAT RAISES ONE, measured rather than assumed: the first
    # version of this check looked only for `warn_fmt(` and reported 2101 as a
    # ghost, because `unused-result` goes through `runtime_warn` directly.
    # EVERY FILE THE RUNTIME IS MADE OF, which is NOT just src/eval.c: the
    # optional modules are `#include`d into it, so a warning raised from one is
    # emitted by the same translation unit while living in another file.
    # MEASURED when warning 2115 arrived in src/modules/ui.c as the first of
    # its kind: the check read src/eval.c literally and reported a live warning
    # as a GHOST -- a derived check blind to where the code actually is, which
    # is the rot this whole section exists to prevent. The list is DERIVED from
    # eval.c's own include lines rather than written out, because a second list
    # of modules is a list a new module silently stays off.
    runtime_src="src/eval.c $(sed -n 's|^#include "\(modules/[A-Za-z0-9_]*\.c\)"|src/\1|p' src/eval.c | tr '\n' ' ')"
    emitted=$(grep -hoE '(warn_fmt|warn_fmt_at|note_fmt_at|runtime_warn|runtime_warn_at|runtime_warn_distinct)\([^,]*, *2[0-9]{3},|(warn_fmt|warn_fmt_at|note_fmt_at)\(2[0-9]{3},' $runtime_src \
              | grep -oE '2[0-9]{3}' | sort -u)
    for c in $emitted; do
        grep -qE "^\| $c \|" "$warn_table" \
            || { echo "FAIL warning codes  $ERRDOC has no row for warning $c, which the runtime emits"; codes_ok=0; status=1; }
    done
    # THE TABLE ONLY, not the whole file -- the first version scanned every
    # `| NNNN |` row and reported the ERROR-code table's 2001/2002/2003 as
    # ghost warnings, which is a check reporting a defect in itself.
    for c in $(grep -oE '^\| 2[0-9]{3} \|' "$warn_table" | grep -oE '2[0-9]{3}'); do
        [ "$c" = "2100" ] && continue   # explicit warning(...), raised from gBASIC
        grep -qx "$c" <<<"$emitted" \
            || { echo "FAIL warning ghost  $ERRDOC lists warning $c, which the runtime does not emit"; codes_ok=0; status=1; }
    done
    [ "$codes_ok" = "1" ] \
        && echo "PASS warning codes  $ERRDOC covers every warning the runtime emits, and none it does not"
    rm -f "$warn_table"
fi

# 7. NO DOCUMENT MAY BUILD AN HTTP BODY WITH `encode` (DOGFOOD 39).
#    `reference.md` states the rule in bold -- "Use `json_encode`, NOT `encode`,
#    for anything leaving gBASIC", because `encode` emits a gBASIC dialect
#    (`nothing`/`unknown` instead of `null`) that other parsers reject -- and
#    then used `encode` in its own `webclient.request` example fifteen lines
#    later, and again in the WebServer section under an explicit JSON content
#    type. Two more copies sat in webserver_design.md and one in the lowering
#    study; the reported two were not the whole family.
#
#    A rule a page states and then breaks is worse than one it never stated,
#    because the example is what gets copied.
body_ok=1
while IFS= read -r hit; do
    [ -n "$hit" ] || continue
    echo "FAIL json body      ${hit%%:*} builds a response body with \`encode\` -- use json_encode (encode emits a gBASIC dialect other parsers reject)"
    body_ok=0; status=1
done <<EOF
$(grep -rn 'body: *encode(' docs/*.md 2>/dev/null || true)
EOF
[ "$body_ok" = "1" ] && echo "PASS json body      no document builds an HTTP body with \`encode\`"

# 8. EVERY CORE BUILTIN THE REFERENCE DOCUMENTS MUST ANSWER `has_builtin`.
#
#    `has_builtin` exists for ONE purpose and the reference states it: "so a
#    program can degrade gracefully on an older release instead of crashing".
#    A name it answers FALSE for, which in fact works, INVERTS the feature --
#    the documented idiom
#
#        if has_builtin("mod") then r = mod(a, b) else r = a - b * floor(a / b)
#
#    takes the FALLBACK on a release that has `mod`, and nothing errors. A
#    program written to the documented advice is silently worse off on a NEWER
#    interpreter, which is the reverse of what the probe is for.
#
#    `mod`, `concat` and `merge` were all dispatched inside eval_call and never
#    registered, so all three answered false while working -- reported by the
#    gbasic-books session, which found them by asking the interpreter to confirm
#    every name its Appendix A prints. Derived independently here: 117 documented
#    names, exactly those three missing.
#
#    WHY DERIVE RATHER THAN LIST: src/builtins.c already carries a MAINTENANCE
#    RULE telling the next person to add the name by hand, and it was still
#    forgotten three times. tests/has_builtin.bas pins the two LISTS against each
#    other, which cannot see a name absent from both. Only the reference knows the
#    intended surface, so the reference is the oracle.
hb_extract() {
    awk '/^## Core Builtin Functions/{f=1;next} f&&/^## /{exit} f' docs/reference.md \
        | grep -o '^\(- \|\*\*\)`[a-z_][a-z_0-9]*(' \
        | sed 's/^- //; s/^\*\*//; s/^`//; s/(//' | sort -u
}
hb_names="$(hb_extract)"
hb_count="$(printf '%s\n' "$hb_names" | grep -c . || true)"
hb_ok=1

# TWO CANARIES, ONE PER BULLET SHAPE, and they are not decoration -- they are
# here because a perturbation found the count floor alone was not enough. The
# section writes entries BOTH ways: `- `mod(a, b)`` and `**`merge(a, b, ...)`**.
# Dropping the second shape silently takes the list from 117 to 85 and still
# passes any floor low enough to be safe -- and `merge`, one of the three names
# this tier was built for, is in the 32 that vanish. So each shape is asserted
# by a name known to be written that way.
grep -qx mod <<<"$hb_names" \
    || { echo "FAIL has_builtin    \`mod\` is not in the derived list -- the \`- \\\`name(\` bullet shape stopped matching"; hb_ok=0; status=1; }
grep -qx merge <<<"$hb_names" \
    || { echo "FAIL has_builtin    \`merge\` is not in the derived list -- the \`**\\\`name(\` bullet shape stopped matching"; hb_ok=0; status=1; }
if [ "${hb_count:-0}" -lt 100 ]; then
    echo "FAIL has_builtin    only $hb_count core builtins found in docs/reference.md (117 at 0.3.0) -- the scanner stopped matching, it did not pass"
    hb_ok=0; status=1
fi

if [ "$hb_ok" = "1" ]; then
    hb_prog="$(mktemp)"
    {
        echo 'program main(args)'
        printf '%s\n' "$hb_names" | while IFS= read -r n; do
            [ -n "$n" ] || continue
            printf '  if not has_builtin("%s") then print("%s")\n' "$n" "$n"
        done
        echo 'end program'
    } >"$hb_prog"
    hb_missing="$(./gbasic "$hb_prog" 2>&1 || true)"
    rm -f "$hb_prog"
    if [ -n "$hb_missing" ]; then
        printf '%s\n' "$hb_missing" | while IFS= read -r n; do
            [ -n "$n" ] || continue
            echo "FAIL has_builtin    reference documents \`$n\` but has_builtin says false -- register it in src/builtins.c dispatch_only[]"
        done
        status=1
    else
        echo "PASS has_builtin    all $hb_count core builtins the reference documents answer has_builtin (both bullet shapes checked)"
    fi
fi

# 9. EVERY ANSWER `type` CAN GIVE MUST BE DOCUMENTED, AND NOTHING ELSE.
#
#    Added 2026-10-02, on a report from the gbasic-books session that `type`
#    "answers for twelve kinds and seven have a predicate". MEASURED, it answers
#    for TWENTY-SEVEN -- their count came from this page, which listed seven
#    examples and then stopped, so the filing undercounted the gap it was
#    reporting by twenty. That is the shape this gate exists for: a page can be
#    wrong by OMISSION and read as complete, and a reader cannot tell a short
#    list from an exhaustive one.
#
#    BOTH DIRECTIONS, like the roster and licensing tiers. A new value kind that
#    nobody documents fails, and a kind REMOVED from the interpreter cannot keep
#    a row on this page either -- which is the half a "did we document
#    everything" check misses, and the half that caught `sourceview` and `text`
#    in docs/project_state.md.
#
#    DERIVED FROM `builtin_type_name`, never hand-listed, because a hand-listed
#    expectation is a third copy that rots alongside the two it is comparing.
#    The fallback `"value"` is excluded: the switch is exhaustive over ValueKind,
#    so it is unreachable, and documenting an answer no value can produce would
#    be worse than omitting it.
tk_src="$(awk '/^static const char \*builtin_type_name/,/^}/' src/eval.c \
    | grep -o 'return "[a-z_]*"' | sed 's/return "//;s/"//' | grep -v '^value$' | sort -u)"
tk_doc="$(awk '/<!--TYPEKINDS-->/,/<!--\/TYPEKINDS-->/' docs/reference.md \
    | grep -o '`[a-z_]*`' | tr -d '`' | grep -v '^type$' | sort -u)"
tk_src_n="$(printf '%s\n' "$tk_src" | grep -c .)"
if [ "$tk_src_n" -lt 20 ]; then
    # A scanner that matches nothing reports a clean run.
    echo "FAIL type kinds    only $tk_src_n answers found in builtin_type_name -- the scanner stopped matching, it did not pass"
    status=1
elif [ "$(printf '%s\n' "$tk_doc" | grep -c .)" = "0" ]; then
    echo "FAIL type kinds    the TYPEKINDS block in docs/reference.md is empty or its markers are gone"
    status=1
else
    tk_ok=1
    for k in $tk_src; do
        grep -qx "$k" <<<"$tk_doc" \
            || { echo "FAIL type kinds    \`type\` can answer \`$k\` and docs/reference.md's TYPEKINDS table does not list it"; tk_ok=0; status=1; }
    done
    for k in $tk_doc; do
        grep -qx "$k" <<<"$tk_src" \
            || { echo "FAIL type kinds    docs/reference.md lists \`$k\` as a \`type\` answer and builtin_type_name never returns it"; tk_ok=0; status=1; }
    done
    if [ "$tk_ok" = "1" ]; then
        echo "PASS type kinds     docs/reference.md lists all $tk_src_n answers \`type\` can give, and none it cannot"
    fi
fi

# --- THE RESERVED-WORD LIST, PLUS ITS EXCEPTIONS, MUST BE THE LEXER'S --------
#
# docs/reference.md prints the words that CANNOT be names as a fenced block,
# names the two that can underneath it, and states a total. `src/lexer.c`
# matches the real set one `keyword_equals` at a time. Four statements of one
# fact, kept in step by hand -- and two of them had drifted apart by 0.6.0.
#
# WHAT HAPPENED, because it decides what this tier checks. The list held the
# words that cannot be names from the day it was written (44 at 0.5.1, with
# `end` and `next` correctly absent). 0.6.0 added two operators and the edit put
# FOUR words in, so the page listed 48 under a sentence about 46 and
# simultaneously said two of them may be names. Reported by the session
# re-pinning Volume 2, whose appendix generator compares the STATED count with
# the LISTED words and refused to run. Not found by reading: the sentence and
# the list are each plausible on their own, and only counting them disagrees.
#
# SO THE PROPERTY IS THE UNION, not the list. list + exceptions == the lexer's
# keywords catches a keyword missing from both, a keyword in the wrong one, and
# an exception that stops being one. Checking the list alone against the lexer
# would FAIL CORRECT DOCUMENTATION, since the list is deliberately 46 of 48 --
# measured, that is exactly the mistake my first version of this tier made.
#
# The stated TOTAL is checked too, which is the books session's own check and
# the one that found this.
kw_cannot="$(awk '/^Keywords are matched/{f=1} f&&/^```text$/{g=1;next} g&&/^```$/{exit} g{print}' docs/reference.md \
             | tr -s ' ' '\n' | grep . | LC_ALL=C sort -u)"
kw_except="$(sed -n 's/.*\*\*`\(end\)` and `\(next\)`\*\*.*/\1\n\2/p' docs/reference.md | head -2)"
kw_src="$(grep -oE 'keyword_equals\(start, length, "[a-z_]+"' src/lexer.c \
          | grep -oE '"[a-z_]+"' | tr -d '"' | LC_ALL=C sort -u)"
kw_union="$(printf '%s\n%s\n' "$kw_cannot" "$kw_except" | grep . | LC_ALL=C sort -u)"
kw_cn="$(printf '%s\n' "$kw_cannot" | grep -c . || true)"
kw_en="$(printf '%s\n' "$kw_except" | grep -c . || true)"
kw_sn="$(printf '%s\n' "$kw_src" | grep -c . || true)"
# The page's own arithmetic: "There are N, and these M cannot be used".
kw_said_total="$(sed -n 's/.*There are \([0-9]*\), and these [0-9]* cannot.*/\1/p' docs/reference.md | head -1)"
kw_said_cannot="$(sed -n 's/.*There are [0-9]*, and these \([0-9]*\) cannot.*/\1/p' docs/reference.md | head -1)"
if [ "${kw_cn:-0}" -lt 40 ] || [ "${kw_sn:-0}" -lt 40 ] || [ "${kw_en:-0}" -ne 2 ]; then
    echo "FAIL keywords      read ${kw_cn:-0} listed, ${kw_en:-0} exceptions and ${kw_sn:-0} from the lexer; a pattern stopped matching and this check is measuring nothing"
    status=1
elif [ -z "$kw_said_total" ] || [ "$kw_said_total" != "$kw_sn" ] || [ "$kw_said_cannot" != "$kw_cn" ]; then
    echo "FAIL keywords      the page says $kw_said_total keywords of which $kw_said_cannot cannot be names; it lists $kw_cn and the lexer matches $kw_sn"
    status=1
elif [ "$kw_union" = "$kw_src" ]; then
    echo "PASS keywords       the page's $kw_cn reserved names plus its $kw_en exceptions are exactly the $kw_sn keywords src/lexer.c matches"
else
    echo "FAIL keywords      docs/reference.md and src/lexer.c disagree about the keyword set:"
    diff <(printf '%s\n' "$kw_src") <(printf '%s\n' "$kw_union") \
        | sed -e 's/^< /      only in the lexer: /' -e 's/^> /      only on the page:  /' | grep 'only in' || true
    status=1
fi

# --- THE INDEX MUST AGREE WITH THE DOCUMENT IT INDEXES ----------------------
#
# docs/README.md gives every page a STATUS, and so does the page itself. They
# are two statements of one fact, which is the shape this gate catches
# everywhere else -- and nothing was checking these two against each other.
#
# MEASURED 2026-10-10, when Matthew asked whether the documentation was up to
# date: the index called `bulk_data_design.md` a **Proposal** whose summary read
# "None of it exists", TWO RELEASES AFTER 0.6.0 SHIPPED IT, and the page's own
# header said SHIPPED. `exact_number_design.md` was the same. A reader deciding
# what gBASIC can do reads the INDEX, so the stale half is the one that is read.
#
# ONE DIRECTION ONLY, deliberately. "The index says Proposal, the page says
# shipped" is unambiguously wrong. The reverse is not: a page may legitimately
# ship one section and remain a proposal overall -- which is exactly what
# bulk_data_design's own header now says -- so a symmetric rule would fire on
# correct documents and get itself turned off.
#
# THE FIRST VERSION OF THIS CHECK WAS VACUOUS and passed against a planted
# disagreement: it split the row with awk and read the status from field 5,
# where the row's shape puts it in field 6, so the comparison was always made
# against an empty string. Found by perturbing the index rather than by reading
# the script. It matches the row's shape explicitly now, and the ROW COUNT is
# asserted, so a pattern that stops matching fails loudly instead of checking
# nothing.
idx_rows="$(sed -n 's/^| \[\([^]]*\)\]([^)]*)[[:space:]]*|[[:space:]]*\([^|]*\)|.*/\1\t\2/p' docs/README.md)"
idx_n="$(printf '%s\n' "$idx_rows" | grep -c . || true)"
if [ "${idx_n:-0}" -lt 100 ]; then
    echo "FAIL doc status    only ${idx_n:-0} index rows parsed; the table's shape moved and this check is measuring nothing"
    status=1
else
    idx_ok=1
    while IFS="$(printf '\t')" read -r dpath dsaid; do
        [ -z "$dpath" ] && continue
        [ -f "docs/$dpath" ] || continue
        case "$(printf '%s' "$dsaid" | tr -d '* ' | tr '[:upper:]' '[:lower:]')" in
            proposal) ;;
            *) continue ;;
        esac
        downn="$(head -20 "docs/$dpath" | sed -n 's/.*\*\*Status:[[:space:]]*\([^*]*\)\*\*.*/\1/p' | head -1)"
        case "$(printf '%s' "$downn" | tr '[:upper:]' '[:lower:]')" in
            *shipped*|*implemented*)
                echo "FAIL doc status    docs/README.md calls $dpath a proposal; the page says: $downn"
                idx_ok=0; status=1 ;;
        esac
    done <<EOF
$idx_rows
EOF
    if [ "$idx_ok" = "1" ]; then
        echo "PASS doc status     no index row calls a page a proposal that the page itself calls shipped ($idx_n rows)"
    fi
fi

# 11. THE Qt SURFACE against the reference, in BOTH directions. A `window`
#     vocabulary word and a `ui.` verb are both PROMISES, and the reference is
#     where somebody looks one up -- so a verb that ships undocumented is the
#     roster rot in a surface that grew by ten verbs and one word in a single
#     day (§0.20-§0.23). DERIVED from the source rather than listed, because a
#     second list of verbs is a list a new verb silently stays off, which is
#     this whole section's argument.
QTREF=docs/reference.md
if [ -f "$QTREF" ] && [ -f src/modules/ui.c ] && [ -f src/window_check.c ]; then
    qt_ok=1
    # a verb is tested as `CALL_IS(expr, verb)` since names are resolved once
    # (docs/llvm_backend_design.md increment 1), and was `strcmp(verb, "verb")`
    verbs=$( { grep -oE 'strcmp\(verb, "[a-z_]+"\)' src/modules/ui.c | grep -oE '"[a-z_]+"' | tr -d '"'
               grep -oE 'CALL_IS\(expr, [a-z_]+\)' src/modules/ui.c | sed 's/CALL_IS(expr, \(.*\))/\1/'
             } | sort -u)
    nverbs=0
    for v in $verbs; do
        nverbs=$((nverbs + 1))
        grep -q "ui\.$v" "$QTREF" \
            || { echo "FAIL qt surface    $QTREF has no mention of \`ui.$v\`, which src/modules/ui.c dispatches"; qt_ok=0; status=1; }
    done
    words=$(sed -n '/^static const char \*win_container_words/,/NULL};/p;/^static const char \*win_leaf_words/,/NULL};/p' src/window_check.c \
            | grep -oE '"[a-z]+"' | tr -d '"' | sort -u)
    nwords=0
    for w in $words; do
        nwords=$((nwords + 1))
        grep -qF "\`$w\`" "$QTREF" \
            || { echo "FAIL qt surface    $QTREF never mentions the window word \`$w\`"; qt_ok=0; status=1; }
    done
    # THE VACUITY GUARD, because both loops are satisfied by extracting
    # NOTHING -- and a regex that stopped matching would do exactly that
    # silently, which is the shape this file's own warning-code check was
    # caught in when it read src/eval.c literally.
    if [ "$nverbs" -lt 25 ] || [ "$nwords" -lt 12 ]; then
        echo "FAIL qt surface    extracted only $nverbs verbs and $nwords words -- the derivation is broken, not the docs"
        qt_ok=0; status=1
    fi
    [ "$qt_ok" = "1" ] \
        && echo "PASS qt surface     all $nverbs qt verbs and $nwords window words appear in $QTREF"
fi

# --- EVERY stats.X A PARSE-ONLY PAGE NAMES IS A FUNCTION THAT EXISTS.
#
# The two statistics cookbooks are the only :parse pages in run_doc_examples
# that teach a library, and parsing cannot see a name: `stats.sharpe_ratio(r)`
# parses whether or not stats.bas defines it. Everywhere else a cookbook's code
# RUNS, which catches a rename on its own; here nothing would, so a renamed or
# dropped function would leave pages of confident prose naming something that
# is gone. Derived from stdlib/stats.bas, with the vacuity guard this file's
# other checks carry: extracting nothing satisfies the loop.
if [ -f stdlib/stats.bas ] && command -v python3 >/dev/null 2>&1; then
    if o=$(python3 -I tests/docs_stats_names.py 2>&1); then
        echo "PASS stats names    every stats.* the two statistics pages name is defined ($(printf '%s\n' "$o" | tail -1))"
    else
        printf '%s\n' "$o" | head -10 | sed 's/^/FAIL stats names    /'
        status=1
    fi
fi

# --- EVERY SUITE IS ON CLAUDE.md's ROSTER.
#
# 39 of 301 were missing when this check was written (2027-01-01), among them
# run_causal, run_event_study and run_survival -- which the two statistics
# cookbooks CITE as the thing that holds their figures. A session reading
# CLAUDE.md to find out what is tested here would not have learned they exist,
# and the roster is the only such index: there is no other place that says
# what each suite measures and why it is shaped the way it is.
#
# This is the same argument the gate's own lane and scope MARKERS make, applied
# one level up. A list nobody derives is a list the next suite silently stays
# off, so the membership is derived from the glob and only the NOTE is written
# by hand.
if [ -f CLAUDE.md ] && command -v python3 >/dev/null 2>&1; then
    if o=$(python3 -I tests/docs_suite_roster.py 2>&1); then
        echo "PASS suite roster   $(printf '%s\n' "$o" | tail -1)"
    else
        printf '%s\n' "$o" | head -12 | sed 's/^/FAIL suite roster   /'
        status=1
    fi
fi

exit "$status"
