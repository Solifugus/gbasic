#!/usr/bin/env bash
# A picture (docs/ui_widgets_1_0.md §3 #9, 2026-12-02): a new window word,
# `picture logo( file: "logo.png" )` or SVG text (`svg:`, a chart's), set at
# run time too: `file` and `svg` read back as given (the other emptied),
# `ui.read` answers the file and `ui.write` sets it, "" empties it, and a file
# that is not there is refused. Qt's label holding the image (anything QImage
# reads, or SVG by QtSvg; a file that is not an image refused); it is the
# `figures` group's, so a terminal draws a placeholder saying what it would
# show and the window's walk says so once (2129), the program going on.
#
# Tiers:
#   [C] same      tests/ui_picture/picture.bas against picture.out on every
#                 backend (red.png made by tests/ui_picture/make_png.py)
#   [Q] drawn     Qt's capture: the file's red and the SVG's blue at each
#                 part's centre (tests/ui_picture/drawn.py, PIL), and a text
#                 file refused as no picture
#   [T] screen    the terminal's placeholders, against screen.txt, and the
#                 2129 said once for them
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
dir=tests/ui_picture

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
if ! command -v python3 >/dev/null; then
    printf 'SKIP (no python3 to make the fixture'"'"'s PNG -- NOT measured)\n'
    exit 0
fi
python3 -B $dir/make_png.py "$work/red.png"
printf 'hello\n' >"$work/not_image.txt"

printf 'TIER [C] same: one program, every backend, one answer\n'
QT_QPA_PLATFORM=offscreen GBASIC_TUI_SCREEN=60x20 GBASIC_PATH=stdlib timeout -k 5 60 \
    ./gbasic $dir/picture.bas "$work" >"$work/p.out" 2>"$work/p.err"
if diff -u $dir/picture.out "$work/p.out" >"$work/p.diff"; then
    pass "picture.out on $(ui_backend_now): file and svg set and read, written, emptied, a missing file refused"
else
    fail "picture.out on $(ui_backend_now): $(head -16 "$work/p.diff") $(head -3 "$work/p.err")"
fi

printf 'TIER [Q] drawn: Qt draws the file and the SVG\n'
if ui_tier_qt && ui_tier_needs figures; then
    if ! python3 -c 'import PIL' 2>/dev/null; then
        printf '  SKIP (python3 PIL not installed -- NOT measured)\n'
    else
        said=$(QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/drawn.bas "$work" 2>/dev/null)
        if out=$(python3 -B $dir/drawn.py "$work/logo.png" "$work/chart.png" 2>&1) &&
            [ "$said" = 'ui.set: `DIR/not_image.txt` is not a picture this build can read' ]; then
            pass "drawn: ${out#PASS }; a text file refused"
        else
            fail "drawn: $out; said [$said]"
        fi
    fi
fi

printf 'TIER [T] screen: the terminal says what it would show\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    GBASIC_UI=tui GBASIC_TUI_SCREEN=50x4 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/screen.bas "$work/red.png" >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: [picture red.png: ...] and [picture (SVG): ...]"
    else
        fail "screen.txt: $(diff $dir/screen.txt "$work/screen.txt" | head -12)"
    fi
    # and said once, the program going on (2129), by the same-tier run's stderr
    if [ "$(grep -c 'a `picture` (`figures`)' "$work/p.err")" = 1 ]; then
        pass "said once: the window uses a \`picture\`, which the terminal has not (2129)"
    else
        fail "the 2129 for a picture: $(head -3 "$work/p.err")"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/picture.bas "$work" >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_TUI_SCREEN=60x20 GBASIC_PATH=stdlib vg_run ./gbasic $dir/picture.bas "$work" >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/picture.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
