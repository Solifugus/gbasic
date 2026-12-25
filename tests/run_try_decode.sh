#!/usr/bin/env bash
# PLAT-JSON: try_decode(text) -- decode that reports failure as a value.
#
# `decode` raises on malformed input, and gBASIC cannot catch a raise, so every
# caller that reads a file it did not write has had to pre-validate in gBASIC
# first. Any per-character scan in gBASIC is QUADRATIC (`mid(s,i,1)` is O(i) on
# codepoint-indexed strings), so that pre-validation cost 92 s on a 116 KB store.
# This builtin removes the need for it.
#
# Tiers:
#   1. GOLDEN      -- tests/try_decode_test.bas: every valid shape, every malformed
#                     class, round-trip against json_encode, a large document, and
#                     bounded deep nesting.
#   2. PARITY      -- for each malformed input, the error try_decode REPORTS is the
#                     same text decode RAISES. One parser, two ways of answering.
#   2b. DUPLICATES -- a key written twice is refused (G12), at every width.
#   3. RAISE INTACT-- decode still raises, and still exits nonzero, unchanged.
#   4. VALGRIND    -- including every malformed path.
#
# Headless, GI-independent, no display, no python3. Runs everywhere.
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
. "$(dirname "$0")/premise.sh"    # can this machine lower the stack limit at all?
set -u

cd "$(dirname "$0")/.."
. "$(dirname "$0")/valgrind_tier.sh"

if ! make >/dev/null 2>&1; then
    printf 'FAIL run_try_decode: build failed\n'
    exit 1
fi

stdout_file=$(mktemp)
stderr_file=$(mktemp)
work=$(mktemp -d)
trap 'rm -f "$stdout_file" "$stderr_file"; rm -rf "$work"' EXIT

status=0

# --- Tier 1: golden -----------------------------------------------------------
: >"$stdout_file"
if timeout 300 ./gbasic tests/try_decode_test.bas >"$stdout_file" 2>"$stderr_file" </dev/null; then
    if diff -u tests/try_decode_test.out "$stdout_file"; then
        printf 'PASS tests/try_decode_test.bas\n'
    else
        printf 'FAIL tests/try_decode_test.bas\n'
        status=1
    fi
else
    printf 'FAIL tests/try_decode_test.bas (exit)\n'
    cat "$stderr_file"
    status=1
fi

# --- Tier 2: the reported error equals the raised error ------------------------
# Same parser, same diagnosis. If these ever diverge, one of the two paths has
# grown its own opinion about what is wrong with the input.
parity_ok=1
run_pair() { # json-literal-as-gbasic-string-body
    local body="$1" name="$2"
    printf 'r = try_decode("%s")\nprint r.message\n' "$body" >"$work/t.bas"
    local reported
    reported=$(timeout 60 ./gbasic "$work/t.bas" 2>/dev/null </dev/null)
    printf 'print decode("%s")\n' "$body" >"$work/d.bas"
    local raised
    raised=$(timeout 60 ./gbasic "$work/d.bas" 2>&1 >/dev/null </dev/null | sed 's/.*decode error: //')
    if [ -n "$reported" ] && [ "$reported" = "$raised" ]; then
        printf '  parity %-18s %s\n' "$name" "$reported"
    else
        printf 'FAIL try_decode_parity %s\n  reported=<%s>\n  raised=<%s>\n' "$name" "$reported" "$raised"
        parity_ok=0
    fi
}
run_pair '{\"a\":1'        truncated-object
run_pair '[1,2,'           truncated-array
run_pair '{\"a\":}'        missing-value
run_pair '\"unterminated'  unterminated-string
run_pair '\"a\\qb\"'       bad-escape
run_pair ''                empty-input
run_pair '{\"a\":1}junk'   trailing-text
run_pair '{\"a\" 1}'       missing-colon
run_pair '[,]'             lone-comma
run_pair '{\"a\":1,\"a\":2}'  duplicate-key
[ "$parity_ok" = 1 ] && printf 'PASS try_decode_parity (reported error == raised error, 10 classes)\n' || status=1

# --- Tier 2b: a key written twice is refused (gap G12) --------------------------
# It was KEPT TWICE: keys() listed it twice and `.a` read the first, where most
# JSON readers keep the last. Refused at the second key, in a narrow object (a
# linear scan) and a wide one (hashed past 16 keys, so the table's rebuilds are
# crossed too), nested, and with keys that differ only after a NUL accepted.
cat >"$work/dup.bas" <<'GB'
function wide(n, dup_at)
    parts = []
    for i = 0 to n - 1
        append(parts, "\"k" + string(i) + "\": " + string(i))
    end for
    if not is_nothing(dup_at) then
        append(parts, "\"k" + string(dup_at) + "\": 0")
    end if
    return "{" + join(parts, ",") + "}"
end function
r = try_decode("{\"a\": 1, \"a\": 2}")
print [r.ok, r.offset, r.message]
r = try_decode("{\"x\": [{\"b\": 1, \"c\": 2, \"b\": 3}]}")
print [r.ok, r.offset]
print try_decode("{\"a\\u0000b\": 1, \"a\\u0000c\": 2}").ok
for each n in [16, 17, 64, 65, 1000]
    clean = try_decode(wide(n, nothing))
    first = try_decode(wide(n, 0))
    last = try_decode(wide(n, n - 1))
    print [n, clean.ok, count(keys(clean.value)), first.ok, last.ok]
end for
GB
want='[false,9,"the key \"a\" is written twice in one object at byte 9"]
[false,24]
true
[16,true,16,false,false]
[17,true,17,false,false]
[64,true,64,false,false]
[65,true,65,false,false]
[1000,true,1000,false,false]'
got=$(timeout 60 ./gbasic "$work/dup.bas" 2>&1 </dev/null)
if [ "$got" = "$want" ]; then
    printf 'PASS try_decode_duplicate_key (refused at the second key, narrow, wide and nested; NUL-distinct keys kept)\n'
else
    printf 'FAIL try_decode_duplicate_key\n%s\n' "$got"
    status=1
fi

# --- Tier 3: decode's raising behaviour is untouched ---------------------------
# try_decode is strictly additive. decode must still raise, still exit nonzero,
# and still print nothing on stdout.
: >"$stdout_file"
printf 'print decode("{\\"a\\":1")\n' >"$work/raise.bas"
if timeout 60 ./gbasic "$work/raise.bas" >"$stdout_file" 2>"$stderr_file" </dev/null; then
    printf 'FAIL try_decode_raise_intact (decode did not fail)\n'
    status=1
elif grep -q "decode error: expected ',' or '}' at byte 6" "$stderr_file" && [ ! -s "$stdout_file" ]; then
    printf 'PASS try_decode_raise_intact (decode still raises, nonzero, empty stdout)\n'
else
    printf 'FAIL try_decode_raise_intact\n'
    cat "$stderr_file"
    status=1
fi

# A valid document must decode identically through both paths.
printf 'a = decode("{\\"x\\":[1,2,{\\"y\\":true}]}")\nb = try_decode("{\\"x\\":[1,2,{\\"y\\":true}]}")\nprint "same=" + (json_encode(a) = json_encode(b.value))\n' >"$work/same.bas"
if [ "$(timeout 60 ./gbasic "$work/same.bas" 2>/dev/null </dev/null)" = "same=true" ]; then
    printf 'PASS try_decode_same_result (valid input decodes identically both ways)\n'
else
    printf 'FAIL try_decode_same_result\n'
    status=1
fi

# --- Tier 3b: deep nesting cannot crash the interpreter ------------------------
# Unbounded recursion used to segfault around 45 000 levels. Both entry points
# must now refuse cleanly: try_decode as a value, decode as an ordinary raise.
printf 'r = try_decode(repeat("[", 100000))\nprint "ok=" + r.ok\n' >"$work/deep_try.bas"
out=$(timeout 120 ./gbasic "$work/deep_try.bas" 2>/dev/null </dev/null); rc=$?
if [ "$rc" = 0 ] && [ "$out" = "ok=false" ]; then
    printf 'PASS try_decode_deep_value (100k nesting reported, exit 0)\n'
else
    printf 'FAIL try_decode_deep_value (exit %s, out=<%s>)\n' "$rc" "$out"
    status=1
fi
printf 'print decode(repeat("[", 100000))\n' >"$work/deep_raise.bas"
timeout 120 ./gbasic "$work/deep_raise.bas" >/dev/null 2>"$stderr_file" </dev/null; rc=$?
if [ "$rc" = 1 ] && grep -q 'nesting' "$stderr_file"; then
    printf 'PASS try_decode_deep_raise (decode raises instead of segfaulting)\n'
else
    printf 'FAIL try_decode_deep_raise (exit %s, expected 1 with a nesting message)\n' "$rc"
    cat "$stderr_file"
    status=1
fi

# --- Tier 3b-ii: THE CAP MUST BE REACHABLE BEFORE THE STACK IS --------------
#
# WHY THE TIER ABOVE CANNOT SEE THIS. It feeds 100 000 levels -- ten times the
# cap -- so at this machine's 8 MB default it refuses at the cap and never goes
# near the stack. It can fail only if the cap is REMOVED, never if the cap is TOO
# HIGH FOR THE MACHINE, and the second is the defect that shipped: measured
# 2026-10-14, `DECODE_MAX_DEPTH` was a flat 10 000 while the deepest document a
# 2 MB stack survives is ~8 495, so a 9 999-deep document SEGFAULTED -- and a
# request body is decoded EAGERLY, so a 20 KB POST killed a gBASIC server.
#
# ASSERTED AS A DIFFERENCE BETWEEN TWO STACKS, which is the only shape that
# works: "it refuses at 2 MB" alone passes on a build that refuses everything,
# and "it accepts at 8 MB" alone passes on the broken build. The SAME DOCUMENT
# must be accepted at 8 MB (nothing moved at the default) and REFUSED at 2 MB
# (the bound dropped instead of the process), and neither run may crash.
#
# The stack is changed from OUTSIDE, since a program cannot raise its own -- the
# device run_dir_builtins.sh uses for its unreadable-directory tier -- and the
# tier SKIPS WITH A REASON when the shell cannot set it, because a tier that
# cannot create its own premise must say so rather than pass.
printf 'r = try_decode(repeat("[", 9999) + "1" + repeat("]", 9999))\nprint "ok=" + r.ok\n' \
    >"$work/at_cap.bas"
if ! premise_stack_limit 2048; then
    printf 'SKIP decode_cap_vs_stack (this shell cannot set ulimit -s; NOTHING was\n'
    printf '     checked about the cap being reachable before the stack)\n'
else
    deep_at() {   # $1 = ulimit -s in KB -> the fixture's answer, or CRASH
        local out rc
        out=$( ( ulimit -s "$1"; timeout 120 ./gbasic --line-buffered "$work/at_cap.bas" \
                 2>/dev/null </dev/null ) ); rc=$?
        if [ "$rc" -ne 0 ]; then printf 'CRASH(exit %s)' "$rc"; else printf '%s' "$out"; fi
    }
    big="$(deep_at 8192)"
    small="$(deep_at 2048)"
    if [ "$big" = "ok=true" ] && [ "$small" = "ok=false" ]; then
        printf 'PASS decode_cap_vs_stack (8MB accepts 9999 deep, 2MB refuses it, neither crashes)\n'
    else
        printf 'FAIL decode_cap_vs_stack (8MB=<%s> want ok=true; 2MB=<%s> want ok=false)\n' \
            "$big" "$small"
        status=1
    fi
fi

# --- Tier 3b-iii: THE STACK ALREADY IN USE COUNTS TOO ----------------------------
#
# The cap above is LEVELS, derived from x86's ~247 bytes per level, and it
# failed on s390x, whose frames take 518: at 2 MB the cap (4 096) sat past the
# crash point (~4 044), and a 4 100-deep document segfaulted (2026-11-14). The
# fix measures the stack IN USE (decode_stack_exhausted, src/eval.c). On x86
# the tier above cannot see that fix, because there the cap stops in time.
# This can: the same document decoded 750 gBASIC calls deep, under the cap,
# crashed the old build at 2 MB and is refused by this one, since the stack the
# recursion holds counts against the same limit.
#
# 750, NOT THE 100 IT WAS: a gBASIC call took about 17 KB of C stack when this
# tier was written, so 100 calls held 1.7 MB, and from 2026-11-17 it takes
# about 2 KB (work order item 5), so 100 held 200 KB and the document fitted --
# the tier answered ok=true, with the decoder's check still in force. Measured
# then at 2 MB: 600 calls let the 3500-deep document through, 700 have it
# refused, and 874 is where the recursion guard itself refuses; 750 is between.
#
# ITS PREMISE IS ITS OWN, and checked: 750 calls must survive 2 MB with a
# trivial document, or the crash would be the recursion's, not the decoder's.
# Where it does not (s390x's larger frames), the tier SKIPS, saying why.
cat >"$work/held.bas" <<'GB'
function down(n, doc)
    if n = 0 then
        r = try_decode(doc)
        return "ok=" + r.ok
    end if
    return down(n - 1, doc)
end function
d = number(env("DOC_DEPTH"))
print down(750, repeat("[", d) + "1" + repeat("]", d))
GB
if ! premise_stack_limit 2048; then
    printf 'SKIP decode_held_stack (this shell cannot set ulimit -s)\n'
else
    held_at() {   # $1 = document depth -> the fixture's answer at 2 MB, or CRASH
        local out rc
        out=$( ( ulimit -s 2048; DOC_DEPTH=$1 timeout 120 ./gbasic --line-buffered "$work/held.bas" \
                 2>/dev/null </dev/null ) ); rc=$?
        if [ "$rc" -ne 0 ]; then printf 'CRASH(exit %s)' "$rc"; else printf '%s' "$out"; fi
    }
    premise="$(held_at 1)"
    if [ "$premise" != "ok=true" ]; then
        printf 'SKIP decode_held_stack (750 gBASIC calls alone do not survive a 2 MB stack here:\n'
        printf '     %s -- the recursion, not the decoder; NOTHING was checked)\n' "$premise"
    else
        held="$(held_at 3500)"
        if [ "$held" = "ok=false" ]; then
            printf 'PASS decode_held_stack (3500 deep under 750 calls at 2 MB is refused, not a crash)\n'
        else
            printf 'FAIL decode_held_stack (3500 deep under 750 calls at 2 MB: <%s>, want ok=false)\n' "$held"
            status=1
        fi
    fi
fi

# --- Tier 3c: invalid UTF-8 and NUL bytes are data, not a crash ----------------
# The parser is byte-oriented; malformed UTF-8 inside a string must come back as
# bytes rather than being rejected, re-encoded, or truncated at a NUL.
printf 'raw = from_bytes([123,34,107,34,58,34,255,254,34,125])\nr = try_decode(raw)\nprint "ok=" + r.ok\nif r.ok then\n  print "bytes=" + byte_count(r.value.k)\nend if\n' >"$work/utf.bas"
out=$(timeout 60 ./gbasic "$work/utf.bas" 2>/dev/null </dev/null)
if [ "$out" = "ok=true
bytes=2" ]; then
    printf 'PASS try_decode_invalid_utf8 (bytes preserved, no crash)\n'
else
    printf 'FAIL try_decode_invalid_utf8 (out=<%s>)\n' "$out"
    status=1
fi

# --- Tier 3d: a NUL does not end the document ----------------------------------
# A gBASIC string is COUNTED BYTES and a NUL in it is content (PLAT-NUL), but the
# decoder's end-of-document test was `text[pos] != '\0'`, which reads the buffer
# as a C string: `"0" + chr(0) + "1"` decoded as 0 and try_decode reported
# ok=true, so a document with a SECOND VALUE in it looked well formed (RC3
# finding 07). The same byte written as a space is the control, and it was
# always reported.
printf 'program main()\n  on error goto next\n  s = "0" + chr(%s) + "1"\n  r = try_decode(s)\n  print "ok=" + string(r.ok) + " off=" + string(r.offset)\n  x = decode(s)\n  if error then\n    print "raised"\n    error.clear()\n  else\n    print "answered " + string(x)\n  end if\nend program\n' 0 >"$work/nul_tail.bas"
out=$(timeout 60 ./gbasic "$work/nul_tail.bas" 2>/dev/null </dev/null)
if [ "$out" = "ok=false off=1
raised" ]; then
    printf 'PASS try_decode_nul_trailing (a NUL does not hide a second value)\n'
else
    printf 'FAIL try_decode_nul_trailing (out=<%s>)\n' "$out"
    status=1
fi
# THE CONTROL, both halves: the same shape with a space is reported the same way,
# and a document that really is one value still decodes.
printf 'program main()\n  on error goto next\n  s = "0" + chr(32) + "1"\n  r = try_decode(s)\n  print "ok=" + string(r.ok) + " off=" + string(r.offset)\n  x = decode(s)\n  if error then\n    print "raised"\n    error.clear()\n  else\n    print "answered " + string(x)\n  end if\nend program\n' >"$work/sp_tail.bas"
out=$(timeout 60 ./gbasic "$work/sp_tail.bas" 2>/dev/null </dev/null)
if [ "$out" = "ok=false off=2
raised" ]; then
    printf 'PASS try_decode_space_trailing (the control reports the same way)\n'
else
    printf 'FAIL try_decode_space_trailing (out=<%s>)\n' "$out"
    status=1
fi
printf 'r = try_decode("0")\nprint "ok=" + string(r.ok) + " v=" + string(r.value)\n' >"$work/one.bas"
out=$(timeout 60 ./gbasic "$work/one.bas" 2>/dev/null </dev/null)
if [ "$out" = "ok=true v=0" ]; then
    printf 'PASS try_decode_one_value (the control: one value still decodes)\n'
else
    printf 'FAIL try_decode_one_value (out=<%s>)\n' "$out"
    status=1
fi

# --- Tier 4: memory, including the malformed paths -----------------------------
if vg_available; then
    if vg_run ./gbasic tests/try_decode_test.bas >/dev/null 2>"$stderr_file" </dev/null; then
        printf 'PASS try_decode_memory (valgrind clean over every case)\n'
    else
        printf 'FAIL try_decode_memory\n'
        grep -E 'definitely lost|ERROR SUMMARY|Invalid ' "$stderr_file" || tail -30 "$stderr_file"
        status=1
    fi
else
    printf 'SKIP try_decode_memory (valgrind not installed)\n'
fi

exit "$status"
