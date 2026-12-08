#!/usr/bin/env bash
# Text added to the end of a memo or source, the view kept (scifi-writer's
# findings, 2026-12-01: a draft streamed in by writing the whole text again,
# and every write put the view back at the top). `win.append(part, text)`
# (`ui.append`): a view showing the end follows it, one a person scrolled away
# stays where it was; one `changed` and one edit (ui.edits) each; one undo
# step. Qt inserts through a QTextCursor of its own and sets the scrollbar
# after; the terminal splices at the end and moves its first row.
#
# Tiers:
#   [C] same      tests/ui_append/append.bas against append.out on every
#                 backend: following and staying, measured against where the
#                 end is (a position past it is held at it), the text, undo,
#                 refusals
#   [C] markdown  tests/ui_append/markdown.bas against markdown.out on every
#                 backend (gBASIC Studio, 2026-12-07): a `markdown` part's
#                 append and whole write, the end read at once held to the
#                 end five ticks on in the running loop (Qt set the range
#                 from an estimate and put it right a tick later: 40890 then
#                 34012); the text as written and added. Needs the notebook
#                 group (a markdown part's question)
#   [C] follow    tests/ui_append/follow.bas against follow.out on every
#                 backend (gBASIC Studio, 2026-12-08): a markdown part and a
#                 memo appended to on a tab not showing, the tab then shown:
#                 still at the end (Qt's QTextEdit had put the view back near
#                 its cursor, at 4 of 9444; the terminal had no height to
#                 follow with); moved up, more appended and the tab hidden and
#                 shown, still where moved; a whole write, the top
#   [C] valgrind  the fixture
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
dir=tests/ui_append

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_TUI_SCREEN=80x30 GBASIC_PATH=stdlib timeout -k 5 60 \
    ./gbasic $dir/append.bas >"$work/a.out" 2>"$work/a.err"
if diff -u $dir/append.out "$work/a.out" >"$work/a.diff"; then
    pass "append.out on $(ui_backend_now): followed, stayed, the text, one changed and one edit, undone, refused"
else
    fail "append.out on $(ui_backend_now): $(head -16 "$work/a.diff") $(head -3 "$work/a.err")"
fi

printf 'TIER [C] markdown: a markdown part appended to, the view kept past the next ticks\n'
# A markdown part's, so it needs the notebook group: without it the part is a
# memo stand-in, and a memo's wrapped lines have a range of their own that
# moves over the next ticks (DOGFOOD 2026-12-08, not this tier's question)
if ui_tier_needs notebook; then
    QT_QPA_PLATFORM=offscreen GBASIC_TUI_SCREEN=80x30 GBASIC_PATH=stdlib timeout -k 5 60 \
        ./gbasic $dir/markdown.bas >"$work/m.out" 2>"$work/m.err"
    if diff -u $dir/markdown.out "$work/m.out" >"$work/m.diff"; then
        pass "markdown.out on $(ui_backend_now): followed, the end read at once the end five ticks on (append and write), stayed, the text as written and added"
    else
        fail "markdown.out on $(ui_backend_now): $(head -16 "$work/m.diff") $(head -3 "$work/m.err")"
    fi
fi

printf 'TIER [C] follow: a view at the end stays there through later changes of range\n'
QT_QPA_PLATFORM=offscreen GBASIC_TUI_SCREEN=80x30 GBASIC_PATH=stdlib timeout -k 5 60 \
    ./gbasic $dir/follow.bas >"$work/f.out" 2>"$work/f.err"
if diff -u $dir/follow.out "$work/f.out" >"$work/f.diff"; then
    pass "follow.out on $(ui_backend_now): appended on a hidden tab and at the end once shown, moved up and left there, a write the top"
else
    fail "follow.out on $(ui_backend_now): $(head -16 "$work/f.diff") $(head -3 "$work/f.err")"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/append.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_TUI_SCREEN=80x30 GBASIC_PATH=stdlib vg_run ./gbasic $dir/append.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/append.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
