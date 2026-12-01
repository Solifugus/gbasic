#!/usr/bin/env bash
# A source's or memo's edits (Studio, 2026-12-01, for Matthew's large files:
# reading the whole text on each `changed` cost 0.14 s a keystroke at 50 MB):
# `edits: true` on the part, and ui.edits(win, part) answering { edits, lost },
# each edit { line, column, line2, column2, removed, inserted } in the text as
# it was just before it. Qt keeps a gap-buffer copy of the document, since
# contentsChange arrives with the removed text gone; the terminal's editor
# logs at its own edit points. THE ORACLE CANNOT READ THE OUTPUT: each log is
# replayed onto the text before it, by the program's own arithmetic, and must
# give the text the editor holds.
#
# Tiers:
#   [C] same      tests/ui_edits/edits.bas against edits.out on every
#                 backend: written, replaced, two ranges at once, an emoji
#                 outside the BMP and an accent, typed, a backspace, undone,
#                 emptied (Qt's implicit last paragraph end once leaked into
#                 these as a line break nobody typed), 10050 edits said lost,
#                 a part without edits refused
#   [C] random    2000 random edits (ranges and keys, text with breaks, an
#                 emoji, accents), the log replayed every 100: 0 wrong, two
#                 seeds
#   [C] refusals  edits: on a field
#   [C] valgrind  edits.bas
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"
set -uo pipefail
cd "$(dirname "$0")/.."
source tests/build_has.sh
source tests/ui_backend.sh
ui_each_backend "$0" "$@"
source tests/valgrind_tier.sh
make >/dev/null

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }
dir=tests/ui_edits
run() { QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 300 ./gbasic "$@"; }

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi

printf 'TIER [C] same: one program, every backend, one answer\n'
run $dir/edits.bas >"$work/e.out" 2>"$work/e.err"
if diff -u $dir/edits.out "$work/e.out" >"$work/e.diff"; then
    pass "edits.out on $(ui_backend_now): every step's log replays to the text held"
else
    fail "edits.out on $(ui_backend_now): $(head -20 "$work/e.diff") $(head -3 "$work/e.err")"
fi

printf 'TIER [C] random: 2000 random edits, the log replayed every 100\n'
for seed in 1 20261201; do
    got=$(run $dir/random.bas $seed 2>/dev/null)
    case "$got" in
        "random $seed: 2000 edits, 20 checks, 0 wrong,"*) pass "$got" ;;
        *) fail "random $seed: $got" ;;
    esac
done

printf 'TIER [C] refusals\n'
run $dir/refuse.bas >/dev/null 2>"$work/r.err"
if grep -qF '`edits:` keeps the edits of a `source` or a `memo`, and `name` is a field' "$work/r.err"; then
    pass "edits: on a field"
else
    fail "edits: on a field: $(cat "$work/r.err")"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/edits.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/edits.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/edits.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
