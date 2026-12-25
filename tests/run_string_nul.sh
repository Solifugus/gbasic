#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -uo pipefail

# PLAT-NUL -- a gBASIC string is a counted sequence of bytes, and NUL is
# content. docs/reference.md has promised exactly that since the string type
# was written:
#
#   "A gBASIC string is a binary-safe sequence of bytes ... any byte --
#    including NUL (chr(0)) -- is valid content; strings are not
#    NUL-terminated from the program's point of view."
#
# It was not true, and WHICH HALF WAS TRUE WAS UNGUESSABLE. `len`, `mid`,
# `contains`, `find`, `byte_at` and `hex_encode` read the string header's
# length; `replace`, `trim`, `join`, `split`, `repeat`, `starts_with` and
# `ends_with` read a C string and stopped at the first NUL. `contains` and
# `ends_with` are in the same family and disagreed about what the string was.
#
# Reported by the gdash session (docs/gdash5_platform_report_string_nul.md)
# from LDAP filter and DN escaping -- RFC 4515 and RFC 4514 both REQUIRE NUL
# to be escaped, so the one byte the code was most obliged to handle was the
# one the platform ate. Their sweep found five; running the whole family
# rather than the reported ones found three more, and one CONTRADICTED the
# report: `starts_with` was marked safe and is not.
#
# THE FAILURE MODE IS WHY THIS IS SELF-CHECKING RATHER THAN GOLDEN. Nothing
# raised. `replace` returned a shorter plausible string and `ends_with`
# returned a wrong boolean, so a golden would have recorded `1` as the length
# of a three-byte string and defended it.
#
# The needle half is the sharper one and it is the half the report missed:
# a needle read as a C string compares only its head, and a needle that BEGINS
# with NUL compares nothing at all and matches everything -- so
# `starts_with(anything, chr(0))` was TRUE. A predicate used to validate input
# answering true for input that does not match is the worst direction
# available.

cd "$(dirname "$0")/.."
. tests/valgrind_tier.sh

checks=0; failures=0
pass() { checks=$((checks+1)); printf '  ok   %s\n' "$1"; }
fail() { checks=$((checks+1)); failures=$((failures+1)); printf '  FAIL %s\n' "$1"; }

make >/dev/null 2>&1 || { echo "FAIL build"; exit 1; }

scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT

# TIMEOUT ON THE FIXTURE, not decoration. Removing the empty-needle refusal
# does not make `replace` answer wrongly -- it makes it search for a
# zero-length needle, find one at every position and never advance, so the
# fixture HANGS. A hang is not a failure: without this bound the suite sits
# there until run_all's 1800s cap, reporting nothing. Found by removing the
# refusal and watching the red-proof produce no output at all. `-k` is there
# because SIGTERM alone is not obviously enough for this interpreter -- it
# installs a handler for pool drain -- and a bound that might not fire is not a
# bound. 60s against a fixture that runs in about one second.
printf 'TIER semantics\n'
if GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic tests/string_nul_test.bas >"$scratch/out" 2>"$scratch/err"; then
    pass "string_nul_test exits 0"
else
    fail "string_nul_test exits 0 ($(head -1 "$scratch/err"); a timeout here means it hung)"
fi
if grep -q '^mismatches: 0$' "$scratch/out"; then
    pass "no mismatches"
else
    fail "no mismatches"
    grep '^MISMATCH' "$scratch/out" | head -10
fi
n=$(sed -n 's/^checks: //p' "$scratch/out")
if [ -n "$n" ] && [ "$n" -ge 66 ]; then
    pass "check count floor ($n checks)"
else
    fail "check count floor (got '${n:-none}', want >= 66)"
fi

# The named tiers must have run. A floor alone is satisfied by forty checks of
# anything, and the two that matter are the ones nobody reported.
printf 'TIER the load-bearing tiers ran\n'
for needle in \
    "starts_with with a NUL needle is not a wildcard" \
    "a needle's bytes past its NUL still count" \
    "an EMPTY needle is still refused" \
    "replace can rewrite a NUL" \
    "  and trim leaves it alone" \
    "trim leaves multibyte content alone" \
    "a VALID needle never matches mid-codepoint" \
    "  and split separates on it"
do
    if grep -qF "ok   $needle" "$scratch/out"; then
        pass "ran: $needle"
    else
        fail "ran: $needle"
    fi
done

# THE CROSS-FAMILY TIER, which is the whole point of the defect rather than of
# any one function. Two builtins in the same family must not disagree about
# what the string is -- that disagreement is what made binary-safety a fact a
# caller discovered one probe at a time.
printf 'TIER the family agrees with itself\n'
cat >"$scratch/family.bas" <<'EOF'
s = "a" + chr(0) + "b"
' Every one of these asks the same question about the same bytes.
print string(contains(s, "b")) + " " + string(ends_with(s, "b")) + " " + string(find(s, "b") = 2)
print string(contains(s, "a")) + " " + string(starts_with(s, "a")) + " " + string(find(s, "a") = 0)
print string(len(s)) + " " + string(byte_count(s)) + " " + string(len(mid(s, 0, 3))) + " " + string(len(trim(s))) + " " + string(len(replace(s, "z", "y")))
EOF
if GBASIC_PATH=stdlib ./gbasic "$scratch/family.bas" 2>/dev/null >"$scratch/fam"; then
    if [ "$(sed -n 1p "$scratch/fam")" = "true true true" ] \
       && [ "$(sed -n 2p "$scratch/fam")" = "true true true" ] \
       && [ "$(sed -n 3p "$scratch/fam")" = "3 3 3 3 3" ]; then
        pass "contains, ends_with, find, starts_with, len, mid, trim and replace all agree"
    else
        fail "contains, ends_with, find, starts_with, len, mid, trim and replace all agree"
        cat "$scratch/fam"
    fi
else
    fail "the family probe runs"
fi

# The empty-needle refusal is load-bearing for TERMINATION, not merely for
# sanity: with it removed, `replace` searches for a zero-length needle, finds
# one at every position and never advances -- it hangs rather than answering
# wrongly. Found by removing it, which is the only way that would have been
# found. The timeout is what turns that into a failing test rather than a
# stuck suite.
printf 'TIER an empty needle terminates\n'
cat >"$scratch/empty.bas" <<'EOF'
on error goto next
x = replace("abc", "", "X")
print error.message
error.clear()
on error stop
EOF
if out=$(GBASIC_PATH=stdlib timeout 10 ./gbasic "$scratch/empty.bas" 2>&1); then
    if grep -q 'cannot be empty' <<<"$out"; then
        pass "an empty needle raises rather than looping forever"
    else
        fail "an empty needle raises rather than looping forever (got: $out)"
    fi
else
    fail "an empty needle raises rather than looping forever (timed out or crashed)"
fi

# The modifier spellings share the same helpers as the calls, so a fix applied
# to one form and not the other would pass everything above.
printf 'TIER the modifier forms share the fix\n'
cat >"$scratch/mods.bas" <<'EOF'
s = " a" + chr(0) + "b "
t{trimmed}= s
p{split ","}= "a" + chr(0) + "b,c"
j{join "-"}= ["a" + chr(0) + "b", "c"]
print string(len(t)) + " " + string(len(first(p))) + " " + string(len(j))
EOF
if GBASIC_PATH=stdlib ./gbasic "$scratch/mods.bas" 2>/dev/null >"$scratch/mod"; then
    if [ "$(cat "$scratch/mod")" = "3 3 5" ]; then
        pass "trim, split and join modifiers are length-aware too"
    else
        fail "trim, split and join modifiers are length-aware too (got $(cat "$scratch/mod"))"
    fi
else
    fail "the modifier probe runs ($(GBASIC_PATH=stdlib ./gbasic "$scratch/mods.bas" 2>&1 >/dev/null | head -1))"
fi

# A RECORD FIELD NAME IS A STRING TOO, and it was the last place in the family
# reading one as a C string. THE DAMAGE WAS NOT TRUNCATION BUT COLLAPSE: two
# keys differing only after a NUL became one field, the second silently
# overwrote the first, and both subscripts read back the survivor -- so a record
# used as a map keyed by anything binary LOST DATA with nothing raised.
#
# This tier lives here rather than in a suite of its own because it is the same
# defect one level along, and the standing lesson this file records is exactly
# that: a NUL-truncation found in one place is evidence about EVERY place that
# reads a string. The sweep that followed the builtins stopped at values and did
# not ask about names.
printf 'TIER a record field NAME is counted bytes too\n'
if GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic tests/record_nul_test.bas \
        >"$scratch/rec" 2>"$scratch/recerr"; then
    if grep -q MISMATCH "$scratch/rec"; then
        grep MISMATCH "$scratch/rec" | head -5
        fail "a field name disagreed with the bytes that went into it"
    elif ! grep -q '^mismatches: 0$' "$scratch/rec"; then
        fail "the record fixture did not finish"
    elif [ -s "$scratch/recerr" ]; then
        cat "$scratch/recerr"; fail "the record fixture wrote to stderr"
    else
        rn=$(sed -n 's/^checks: //p' "$scratch/rec")
        # A coverage floor: a fixture that stops running its checks otherwise
        # passes by asserting nothing.
        if [ -n "$rn" ] && [ "$rn" -ge 20 ]; then
            pass "$rn checks (storage, keys, has, delete, merge, copy, hash index, JSON)"
        else
            fail "only ${rn:-0} record checks ran, wanted at least 20"
        fi
    fi
else
    cat "$scratch/recerr"; fail "the record fixture did not run"
fi

# ACROSS A PROCESS BOUNDARY, which is a different code path and was wrong at
# BOTH ends: the wire format has always carried the name's length, so an actor
# transmitted the right bytes all along -- the sender measured them with strlen
# and the receiver rebuilt them as a C string.
printf 'TIER a field name survives the actor boundary\n'
. tests/build_has.sh
if ! build_has actors; then
    printf '  SKIP actor boundary (actors are not available on this platform)\n'
else
cat >"$scratch/actor.bas" <<'EOF'
function worker(parent)
    m = receive()
    ks = keys(m)
    send(parent, string(count(ks)) + " " + hex_encode(ks[0]) + " " + string(m[ks[0]]))
end function

program main(args)
    me = self()
    r = {}
    r["a" + chr(0) + "b"] = 7
    r["a" + chr(0) + "z"] = 8
    w = spawn worker(me)
    send(w, r)
    print(receive())
end program
EOF
if out=$(GBASIC_PATH=stdlib timeout -k 5 30 ./gbasic "$scratch/actor.bas" 2>&1); then
    if [ "$out" = "2 610062 7" ]; then
        pass "both names arrive whole in another process"
    else
        fail "both names arrive whole in another process (got '$out', want '2 610062 7')"
    fi
else
    fail "the actor fixture did not run"
fi
fi   # build_has actors

printf 'TIER valgrind\n'
if vg_available; then
    cat >"$scratch/vg.bas" <<'EOF'
s = "a" + chr(0) + "b"
for i = 1 to 50
    x = replace(s, "b", "BB")
    y = trim(" " + s + " ")
    z = join([s, x, y], chr(0))
    w = split(z, chr(0))
    v = repeat(s, 3)
    u = starts_with(z, s) and ends_with(z, y)
next
print len(z)
EOF
    if GBASIC_PATH=stdlib vg_run ./gbasic "$scratch/vg.bas" >/dev/null 2>"$scratch/vg" \
       && GBASIC_PATH=stdlib vg_run ./gbasic tests/record_nul_test.bas >/dev/null 2>"$scratch/vg"; then
        pass "no definite leak or invalid access"
    else
        fail "no definite leak or invalid access"
        grep -E "definitely lost|Invalid" "$scratch/vg" | head -3
    fi
else
    pass "valgrind (SKIP: not installed)"
fi

# --- THE DATABASE DOORS -----------------------------------------------------
#
# THE SWEEP'S OWN STANDING LESSON, APPLIED AGAIN: a truncation found in one
# place is evidence about every place a string ENTERS OR LEAVES. This file has
# already had to learn it twice -- the builtins after `read`, and record field
# NAMES after the builtins. The database parameter is the next door along, and
# it was never checked.
#
# MEASURED BY ASKING THE DATABASE, never our own reader: binding
# `"a" + chr(0) + "b"` and then reading `length(cast(v as blob))` back. A
# reader that truncates the same way the writer does agrees with itself
# perfectly, which is exactly how this class of defect survives.
#
# THE THREE MODULES NEEDED THREE DIFFERENT ANSWERS, and the differences are
# facts about the databases rather than about us.
#
# Asked of the BINARY, not pkg-config: an installed sqlite3 is not a gbasic
# built with it (tests/build_has.sh, measured on Windows).
. tests/build_has.sh
if build_has sqlite; then
    db="$scratch/nul.db"; rm -f "$db"
    cat > "$scratch/nul_db.bas" <<BAS
load sqlite
program main()
    s = "a" + chr(0) + "b"
    db = sqlite.connect("$db")
    sqlite.exec(db, "create table t (v text)")
    sqlite.exec(db, "insert into t values (?)", [s])
    stored = sqlite.query(db, "select length(cast(v as blob)) as n from t")
    back = sqlite.query(db, "select v from t")
    print "stored=" + string(stored[0].n) + " back=" + string(len(back[0].v))
end program
BAS
    got="$(GBASIC_PATH=stdlib ./gbasic "$scratch/nul_db.bas" 2>&1)"
    # BOTH HALVES, because they failed independently: the bind threw the length
    # away (`sqlite3_bind_text` with -1 means NUL-terminated) AND the reader
    # threw it away again (`value_string` stops at the first NUL). Fixing one
    # leaves the round trip looking broken in the other direction.
    if [ "$got" = "stored=3 back=3" ]; then
        pass "sqlite carries an interior NUL both ways"
    else
        fail "sqlite loses an interior NUL (got: $got, want: stored=3 back=3)"
    fi
    rm -f "$db"
else
    pass "sqlite doors (SKIP: this gbasic was built without sqlite)"
fi

# --- THE FILE-FORMAT DOORS --------------------------------------------------
#
# PAST THE DATABASES, THE SAME QUESTION ASKED OF EVERY OTHER DOOR. Measured the
# same way -- put the three bytes in, ask what comes back -- across `encode`/
# `decode`, `serialize`/`deserialize`, `json_encode` and the actor wire, every
# one of which carries the NUL already. TWO DID NOT, and both are XML
# underneath:
#
#   xlsx.set -> save -> open -> cell gave back ONE byte of three, in silence.
#   xml.parse refused and BLAMED THE WRONG THING ("Premature end of data in
#   tag r line 1"), which is libxml2 reporting where it stopped rather than
#   what is wrong with the document.
#
# THE ANSWER HERE IS pg's AND NOT sqlite's, and the difference is a fact about
# the format rather than a preference: XML 1.0's `Char` production EXCLUDES
# #x0, so there is nowhere for the byte to go and nothing to repair. A refusal
# is the only honest answer, and it has to arrive BEFORE the file is written
# rather than after a reader notices the value got shorter.
#
# Both modules are detected the way their own suites detect them -- by the
# build's own refusal text -- so a lean build skips rather than fails.
printf 'program main()\n  print xlsx.open("examples/fixtures/xlsx/basic.xlsx")\nend program\n' > "$scratch/xlsx_probe.bas"
xlsx_available=1
if ! ./gbasic "$scratch/xlsx_probe.bas" >/dev/null 2>"$scratch/xlsx_probe.err"; then
    if grep -q 'not available in this build' "$scratch/xlsx_probe.err"; then xlsx_available=0; fi
fi
if [ "$xlsx_available" = 1 ]; then
    cp examples/fixtures/xlsx/basic.xlsx "$scratch/nul.xlsx"
    cat > "$scratch/nul_xlsx.bas" <<BAS
' THE ATTEMPT IS IN A FUNCTION, not in the program body, and that is not a
' style choice: a \`program\` block's body is TOP LEVEL as far as jumps are
' concerned, so \`goto\` there raises "goto is not supported at top level" --
' which \`on error\` then CATCHES, so a fixture written with a goto reports
' "refused" on the path where nothing was refused. Frame-scoped \`on error\`
' returning a fallback is the shape PLAT-ERR exists for anyway.
function attempt(wb)
    on error goto bad
    xlsx.set(wb, "Ledger", "A1", "a" + chr(0) + "b")
    return "SET WITHOUT COMPLAINT"
bad:
    error.clear()
    return "refused"
end function

program main()
    wb = xlsx.open("$scratch/nul.xlsx")
    print attempt(wb)
    ' THE CONTROL, AND IT GOES ALL THE WAY THROUGH THE DOOR: without it "a cell
    ' refuses a NUL" is equally satisfied by an xlsx.set that refuses every
    ' string there is, and a check that only set the value in memory would not
    ' notice a save path broken by the same edit.
    xlsx.set(wb, "Ledger", "A1", "ordinary text")
    xlsx.save(wb, "$scratch/nul_out.xlsx")
    wb2 = xlsx.open("$scratch/nul_out.xlsx")
    print xlsx.cell(wb2, "Ledger", "A1").value
end program
BAS
    got="$(GBASIC_PATH=stdlib ./gbasic "$scratch/nul_xlsx.bas" 2>&1 || true)"
    want="refused
ordinary text"
    if [ "$got" = "$want" ]; then
        pass "an xlsx cell refuses an interior NUL, and an ordinary string still round-trips"
    else
        fail "xlsx NUL door (got: $(printf '%s' "$got" | tr '\n' '|'))"
    fi

    # AND THE MESSAGE MUST NAME THE BYTE, because the whole reason this is a
    # refusal rather than a repair is that the AUTHOR has to choose what to do
    # instead -- encode the value, or strip the byte -- and a sentence about a
    # tag gives them nothing to choose between.
    cat > "$scratch/nul_xlsx_msg.bas" <<BAS
program main()
    wb = xlsx.open("$scratch/nul.xlsx")
    xlsx.set(wb, "Ledger", "A1", "a" + chr(0) + "b")
end program
BAS
    msg="$(GBASIC_PATH=stdlib ./gbasic "$scratch/nul_xlsx_msg.bas" 2>&1 >/dev/null || true)"
    case "$msg" in
        *"interior NUL"*XML*) pass "the xlsx refusal names the byte and the reason" ;;
        *) fail "the xlsx refusal names the byte and the reason (got: $msg)" ;;
    esac
else
    pass "xlsx NUL door (SKIP: built without zlib or libxml2)"
    pass "the xlsx refusal names the byte and the reason (SKIP: built without zlib or libxml2)"
fi

cat > "$scratch/nul_xml.bas" <<'BAS'
load xml

' In a function for the same reason the xlsx fixture is: a program body cannot
' \`goto\`, and the raise for trying is catchable, so a goto-shaped fixture
' reports a refusal that never happened.
function attempt()
    on error goto bad
    d = xml.parse("<r>a" + chr(0) + "b</r>")
    return "PARSED WITHOUT COMPLAINT"
bad:
    m = error.message
    error.clear()
    return "refused: " + m
end function

program main()
    print attempt()
    d2 = xml.parse("<doc><r>ab</r></doc>")
    print "control: " + xml.text(xml.find(d2, "r"))
end program
BAS
got="$(GBASIC_PATH=stdlib ./gbasic "$scratch/nul_xml.bas" 2>&1 || true)"
case "$got" in
    *"not available in this build"*)
        pass "xml NUL door (SKIP: built without libxml2)" ;;
    *)
        # THE MESSAGE IS PART OF THIS ASSERTION rather than a tier of its own,
        # because xml.parse REFUSED BEFORE THIS CHANGE TOO -- libxml2 stops at
        # the byte. What moved is only what it SAYS, so a tier asserting "it
        # refused" would pass on both binaries and measure nothing at all.
        want="refused: xml: the document contains an interior NUL, which XML forbids
control: ab"
        if [ "$got" = "$want" ]; then
            pass "xml.parse blames the NUL rather than the tag it stopped at"
        else
            fail "xml NUL door (got: $(printf '%s' "$got" | tr '\n' '|'))"
        fi ;;
esac

# --- A PATH MAY NOT CONTAIN AN INTERIOR NUL (2026-10-02) ---------------------
#
# The sixth sweep of this family, and the one with a security shape: a path with
# an interior NUL is CHECKED as one path and OPENED as another, so a program that
# validated the string it was handed operated on a different file.
#
# MEASURED before the fix, and the report found one site of four:
#   {file}    "evil.sh\0harmless.txt"  -> a reference to evil.sh, which `write` created
#   {dir}     "etc\0x"                 -> /etc, 119 entries listed
#   make_dir  "d1\0zz"                 -> created d1
#   copy      dest "out\0x"            -> created out
# while `real_path` and `file_type` already refused, with the right message and
# the right reason written beside it. A guard added only where somebody noticed is
# not a guard -- which is this file's own standing lesson, applied rather than
# re-learned for the sixth time.
#
# Reported by the gbasic-books session.
nulpath_dir="$(mktemp -d)"
nulpath() {   # nulpath <label> <source> ; asserts refusal AND that nothing appeared
    checks=$((checks + 1))
    printf '%s\n' "$2" >"$nulpath_dir/p.bas"
    out="$( (cd "$nulpath_dir" && "$OLDPWD/gbasic" p.bas 2>&1) || true )"
    case "$out" in
        *"a path cannot contain an interior NUL byte"*) ;;
        *) printf '  FAIL %s did not refuse: %s\n' "$1" "$out"; failures=$((failures + 1)); return ;;
    esac
    # THE REFUSAL IS NOT THE WHOLE CLAIM. A message proves nothing about the disk,
    # and every one of these defects was a FILE APPEARING, so the tier asserts the
    # absence on the filesystem too.
    stray="$(ls -A "$nulpath_dir" | grep -v '^p\.bas$' || true)"
    if [ -n "$stray" ]; then
        printf '  FAIL %s refused but something was created: %s\n' "$1" "$(printf '%s' "$stray" | tr '\n' ' ')"
        failures=$((failures + 1)); rm -rf "$nulpath_dir"/* 2>/dev/null || true; return
    fi
    printf '  ok   %s refuses, and nothing is created\n' "$1"
}

nulpath '{file} modifier' 'f {file}= "evil.sh" + chr(0) + "harmless.txt"
write(f, "x")'
nulpath '{dir} modifier'  'd {dir}= "sub" + chr(0) + "x"
print count(files(d))'
nulpath 'make_dir'        'print make_dir("d1" + chr(0) + "zz")'
nulpath 'copy destination' 'f {file}= "p.bas"
print copy(f, "out" + chr(0) + "x")'
nulpath 'real_path'       'print real_path("a" + chr(0) + "b")'
nulpath 'file_type'       'print file_type("a" + chr(0) + "b")'

# CONTROLS. Without these, "paths with a NUL are refused" is satisfied by a guard
# that refuses every path -- which would break every file operation in the
# language, silently, in a release.
checks=$((checks + 1))
printf 'f {file}= "ctl.txt"\nwrite(f, "hello")\nprint read(f)\nd {dir}= "."\nprint count(files(d)) > 0\nprint make_dir("sub2")\nprint copy(f, "ctl2.txt")\n' >"$nulpath_dir/p.bas"
ctl="$( (cd "$nulpath_dir" && "$OLDPWD/gbasic" p.bas 2>&1) || true )"
case "$ctl" in
    *hello*true*true*true*) printf '  ok   an ordinary path still works at all four sites\n' ;;
    *) printf '  FAIL the guard refuses ordinary paths too: %s\n' "$(printf '%s' "$ctl" | tr '\n' '|')"; failures=$((failures + 1)) ;;
esac
# ...and a path whose NUL is only at the END is not an interior NUL. gBASIC
# strings are counted, so this is a real distinction rather than a quibble.
checks=$((checks + 1))
printf 'f {file}= "tail.txt" + chr(0)\nprint "built"\n' >"$nulpath_dir/p.bas"
tail_out="$( (cd "$nulpath_dir" && "$OLDPWD/gbasic" p.bas 2>&1) || true )"
case "$tail_out" in
    *"interior NUL"*) printf '  ok   a trailing NUL is refused too (it is still a byte in the path)\n' ;;
    *built*) printf '  ok   a trailing NUL is accepted (documented behaviour either way)\n' ;;
    *) printf '  FAIL trailing NUL did something else: %s\n' "$tail_out"; failures=$((failures + 1)) ;;
esac
rm -rf "$nulpath_dir"

# --- every text-to-value door, asked of a text holding a zero byte -------------
# The mirror of the path guard above, one layer in: a path REFUSES an interior
# NUL, and the conversions PARSED PAST IT. `number("1.25" + chr(0) + "9")`
# answered 1.25 -- four of the six bytes the string holds -- while the same
# field with a space where the NUL is was refused as malformed: one damaged
# field, two answers (RC3 findings 13 and 14, which named `number` and
# `money.of`; the sweep found all nine doors doing it).
#
# Golden rather than self-checking, because WHICH doors refuse is the fact: a
# new conversion that forgets the guard shows up as a line that changed.
checks=$((checks + 1))
if timeout 60 ./gbasic tests/string_nul_convert.bas >"$scratch/conv.out" 2>"$scratch/conv.err" </dev/null; then
    if diff -u tests/string_nul_convert.out "$scratch/conv.out" >"$scratch/conv.diff" 2>&1; then
        printf '  ok   every text-to-value door refuses a zero byte, and the controls still convert\n'
    else
        printf '  FAIL a conversion door changed its answer:\n'
        sed -n '1,20p' "$scratch/conv.diff"
        failures=$((failures + 1))
    fi
else
    printf '  FAIL tests/string_nul_convert.bas did not run: %s\n' "$(cat "$scratch/conv.err")"
    failures=$((failures + 1))
fi

printf '\nrun_string_nul: %d checks, %d failed\n' "$checks" "$failures"
[ "$failures" -eq 0 ] || exit 1
