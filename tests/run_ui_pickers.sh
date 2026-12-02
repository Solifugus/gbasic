#!/usr/bin/env bash
# The pickers (docs/ui_widgets_1_0.md §3 #15, #16, 2026-12-02; the `pickers`
# capability group): `ui.choose_color(win[, start])` answers a colour as
# "#rrggbb" and `ui.choose_font(win[, start])` a font as { family, size,
# bold, italic }, or `unknown` when cancelled; `ui.answer` answers either
# with a colour's text or a font record (exactly the font given: Qt's dialog
# reads a font back through its style list by name, and a bold italic
# DejaVu Sans came back plain), `true` to take what it shows, `false` to
# cancel. Qt's own QColorDialog and QFontDialog (not the platform's) on the
# dialog stack. A terminal has one font and its own colours, so it is
# without the group: each answers unknown and the program goes on, said once
# a site (2129), as Matthew ruled for whatever a backend cannot have.
#
# Tiers:
#   [C] same      tests/ui_pickers/pickers.bas against pickers.out where the
#                 backend has `pickers`
#   [T] terminal  tests/ui_pickers/terminal.bas: unknown, went on, 2129 said
#                 once at each of the two sites
#   [C] valgrind  the fixture, where the backend has `pickers`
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
dir=tests/ui_pickers

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend with pickers, one answer\n'
if ui_tier_needs pickers; then
    QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/pickers.bas >"$work/p.out" 2>"$work/p.err"
    if diff -u $dir/pickers.out "$work/p.out" >"$work/p.diff"; then
        pass "pickers.out on $(ui_backend_now): as started, answered, cancelled, refused answers, ui.dialog kinds, refusals"
    else
        fail "pickers.out on $(ui_backend_now): $(head -16 "$work/p.diff") $(head -3 "$work/p.err")"
    fi
fi

printf 'TIER [T] terminal: unknown, the program goes on, said once a site\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    GBASIC_UI=tui GBASIC_TUI_SCREEN=60x20 GBASIC_PATH=stdlib timeout -k 5 60 \
        ./gbasic $dir/terminal.bas >"$work/t.out" 2>"$work/t.err"
    said=$(grep -c '\[2129\]' "$work/t.err")
    if diff -q $dir/terminal.out "$work/t.out" >/dev/null && [ "$said" = 2 ] &&
        grep -q 'ui.choose_color needs `pickers`' "$work/t.err" &&
        grep -q 'ui.choose_font needs `pickers`' "$work/t.err"; then
        pass "terminal: unknown four times, went on, 2129 once at each of 2 sites"
    else
        fail "terminal: $(diff $dir/terminal.out "$work/t.out" | head -6) warnings $said: $(head -3 "$work/t.err")"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available && ui_tier_needs pickers; then
    QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
        vg_run_access_only ./gbasic $dir/pickers.bas >"$work/vg.out" 2>"$work/vg.err"
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/pickers.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, measured in the backend'"'"'s own pass, or no pickers here)\n'
fi

exit $status
