#!/usr/bin/env bash
# Studio's notebook asks (docs/qt_gui_design.md §0.38): a .bas file that reads
# like a notebook, with run results under each section and marked comments
# shown as prose. This suite holds the Qt half; source_comments (B1) has
# tests/run_source_comments.sh.
#
# Tiers:
#   FIGURES (C, D1) -- tests/qt_notebook/figures_test.bas: ui.render_svg's
#     sizes read from each PNG's own header, scale, aspect, the same bytes
#     twice, every refusal and that none wrote a file; and `theme:` naming a
#     KSyntaxHighlighting theme, one shipped (Printing) and one the runner puts
#     on the syntax path (GBASIC_SYNTAX_PATH/themes/gray.theme), read back from
#     the highlighter Qt holds, an unknown name refused with its near miss or
#     the list. Floor 25 checks.
#   PIXELS -- PIL decodes the pictures: the SVG's box is its colour where the
#     SVG put it (at scale 1 and 2), the background white and the PNG without
#     alpha, and its text antialiased in gray (no colour fringes); the
#     gray-themed editors are the theme's background. ui.capture's own text
#     has subpixel colour fringes, which is printed, not asserted: a known
#     limit for print figures, reported to Studio.
#   HOVER (Studio, 2026-12-06) -- tests/qt_notebook/hover_test.bas: `on
#     <part>.hover` on a source and a memo, ui.event() kind hover with line,
#     column (codepoints, past an emoji) and word, ui.tip shown and answered by
#     ui.hover ("" when the handler shows none), refusals.
#   BLOCKS (A, B2, B3) -- tests/qt_notebook/blocks_test.bas: every kind, read
#     back from Qt (line, height, visible, collapsed, covers); anchoring through
#     edits (typed above, below, a line joined, deleted, emptied, the text
#     replaced whole); replace-all; folds, their anchoring and the caret; the
#     block event by real presses (click, collapse, link); refusals by name.
#     Floor 55 checks. Pixels: the SVG image block drawn, a dark editor's
#     block not a white box.
#   PROBE -- tests/qt/blocks_probe.cpp links the real backend for the hard
#     requirement gBASIC cannot see: undo stack, modified flag, revision, caret
#     and line count unchanged by blocks and folds; copying across a block; a
#     click below a gap and the Down key; the scrollbar's end; an unchanged
#     block keeping its widget. Floor 20 checks.
#   TONES (2026-11-30, Studio's ask) -- tests/qt_notebook/tone_test.bas: a
#     block's `tone` (plain, output, error, note) read back from Qt, none given
#     reading as plain, a tone changed on a kept id, refusals by name (a tone,
#     a theme's `error`); a table block's columns `{ name, align }`, read back
#     as Qt draws them, and their refusals; the title bar's `title` event
#     apart from the collapse control and the body; `resizable` (a real drag
#     of the grip: max_height and the drawn height move by the pixels
#     dragged, clamped at 20, `resize` on release); a table block that asks
#     for its cells (a million rows, under 500 asked, counted by the asking
#     function; a resend re-asks at the new count; a library's function, seen
#     answering on stdout by the runner; refusals); the row header (rows
#     numbered from 1, `row_names`, an asking table's `ask_row_name` asked
#     only for the names shown, read back as Qt draws them) and the corner's
#     `corner` event, a real press on Qt's corner button that selects nothing
#     (pictures before and after are the same bytes); asked columns
#     (`column_count`, `ask_column_name`: a million by a million, its asks
#     counted, kept until sent again) and rows aligned (`row_align`,
#     `ask_row_align`) for Studio's tall view, and their refusals; one ask
#     function serving two blocks, told which by a parameter more (Studio,
#     2026-12-08); buttons on a block's header (`actions`, the `act`
#     event, refusals). Floor 94 checks.
#     Pixels, on pictures with no theme
#     and in a dark and a light theme record: a bar down each toned block's
#     edge as tall as Qt says, none on the plain block, the output bar the
#     theme's accent and the error bar its `error` (else #c94f4f), each body
#     tinted at most an eighth of the way toward its bar; blocks sent again
#     after a theme changes are painted in it.
#   VALGRIND, over the figures, blocks and tone fixtures.
#
# Skips without Qt in the build; the pixel tier without python3's PIL.
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"    # premise_highlighter_built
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
fail() { printf 'FAIL %s\n' "$1"; status=1; }

if ! build_has qt; then
    printf 'SKIP run_ui_notebook (no Qt in this build: nothing was measured)\n'
    exit 0
fi
# STUDIO'S NOTEBOOK FROM END TO END: blocks and folds, figures and themes.
if ! ui_tier_needs notebook figures highlighting; then
    exit 0
fi

# a syntax path with the repository's gBASIC definition and a gray theme
mkdir -p "$work/kate/themes" "$work/figs"
ln -s "$PWD/editors/kate/syntax" "$work/kate/syntax"
cat > "$work/kate/themes/gray.theme" <<'EOF'
{
    "metadata": { "name": "Gray Print", "revision": 1, "license": "MIT" },
    "text-styles": {
        "Normal": { "text-color": "#202020" },
        "Keyword": { "text-color": "#000000", "bold": true },
        "Comment": { "text-color": "#707070", "italic": true },
        "DecVal": { "text-color": "#404040" },
        "String": { "text-color": "#505050" },
        "Operator": { "text-color": "#303030" },
        "Others": { "text-color": "#303030" },
        "Function": { "text-color": "#202020" },
        "Variable": { "text-color": "#202020" }
    },
    "editor-colors": { "BackgroundColor": "#f2f2f2", "CurrentLine": "#f2f2f2", "LineNumbers": "#909090" }
}
EOF

run_fixture() {   # name floor args...
    local name=$1 floor=$2
    shift 2
    QT_QPA_PLATFORM=offscreen GBASIC_SYNTAX_PATH="$work/kate" timeout -k 5 120 \
        ./gbasic "tests/qt_notebook/$name.bas" "$@" >"$work/$name.out" 2>"$work/$name.err"
    local rc=$?
    local n
    n=$(sed -n 's/^checks: \([0-9]*\)$/\1/p' "$work/$name.out")
    # WARNING 2115 HAS TWO WORDINGS and this filter had one. A build WITHOUT
    # KSyntaxHighlighting says "built without KSyntaxHighlighting, so it will work
    # as a plain editor"; a build WITH it on a machine where the definition is not
    # installed says "asked for the `X` syntax definition and none is installed, so
    # it will work as a plain editor" (src/modules/qt_backend.cpp, ui_tui_editor.c).
    # Both say the same thing to this tier -- the editor is plain text, which is a
    # fact about the machine and not about what is being measured here -- and the
    # second went through, so the terminal pass failed for writing it to stderr
    # (win11, 2026-12-14; four sibling suites carried the same narrow filter).
    # Matched on the tail the two share.
    grep -v 'This plugin does not support\|^QThreadStorage\|it will work as a plain editor' "$work/$name.err" >"$work/$name.err2"
    if [ "$rc" = 0 ] && [ "$(tail -1 "$work/$name.out")" = "mismatches: 0" ] && [ "${n:-0}" -ge "$floor" ] && [ ! -s "$work/$name.err2" ]; then
        printf 'PASS %s (%s checks)\n' "$name" "$n"
        return 0
    fi
    grep -v '^ok ' "$work/$name.out" | head -20
    head -5 "$work/$name.err2"
    # WHICH CONDITION FAILED, not the list of conditions. The old message read
    # "(exit 0, floor 23 checks, stderr empty)" -- every condition this tier
    # checks, none of them the one that went wrong -- for a run whose real
    # trouble was `mismatches: 1` with `checks: 23` MEETING the floor. It cost
    # two probes to find that out, and the number was in the fixture's own
    # output the whole time.
    why=""
    [ "$rc" = 0 ] || why="$why exit=$rc(want 0)"
    [ "$(tail -1 "$work/$name.out")" = "mismatches: 0" ] || \
        why="$why $(tail -1 "$work/$name.out" | tr -d '\n')(want mismatches: 0)"
    [ "${n:-0}" -ge "$floor" ] || why="$why checks=${n:-0}(want >= $floor)"
    [ ! -s "$work/$name.err2" ] && : || why="$why stderr=$(wc -c < "$work/$name.err2")bytes(want 0)"
    fail "$name --$why"
    return 1
}

printf 'TIER [C] figures and themes\n'
figs_ran=0
if premise_highlighter_built; then
    run_fixture figures_test 25 "$work/figs" && figs_ran=1
else
    printf 'NOTE this build has no KSyntaxHighlighting: named themes were NOT measured\n'
    run_fixture figures_test 18 "$work/figs" plain && figs_ran=1
fi

printf 'TIER [C] blocks, folds and the block event\n'
mkdir -p "$work/blocks"
blocks_ran=0
run_fixture blocks_test 63 "$work/blocks" && blocks_ran=1

# THE HARD REQUIREMENT, which gBASIC cannot see: the undo stack, the modified
# flag, the revision, the caret, copying across a block, a click below a gap,
# the Down key, the scrollbar's end, and an unchanged block keeping its widget.
printf 'TIER [C] hover: the pointer resting over an editor, and a tip there\n'
run_fixture hover_test 23

printf 'TIER [Q] probe: blocks are not text (C++, the real backend)\n'
if ! ui_tier_qt; then
    :
elif ! command -v g++ >/dev/null 2>&1; then
    printf 'SKIP probe (no C++ compiler: the hard requirement was not measured)\n'
elif ! g++ -std=c++17 -fPIC -Iinclude -Isrc/modules -o "$work/bprobe" \
        tests/qt/blocks_probe.cpp src/modules/qt_backend.o \
        $(pkg-config --cflags --libs Qt6Widgets) \
        $(make -s print-ldlibs) 2>"$work/cxx.err"; then
    head -8 "$work/cxx.err"
    fail "the blocks probe did not build"
elif QT_QPA_PLATFORM=offscreen timeout -k 5 60 "$work/bprobe" >"$work/bprobe.out" 2>/dev/null &&
     grep -q '^checks [0-9]* bad 0$' "$work/bprobe.out" &&
     [ "$(sed -n 's/^checks \([0-9]*\) bad 0$/\1/p' "$work/bprobe.out")" -ge 20 ]; then
    printf 'PASS probe (%s)\n' "$(tail -1 "$work/bprobe.out")"
else
    grep -v '^ok' "$work/bprobe.out" | head -10
    fail "probe (floor 20 checks, none bad)"
fi

printf 'TIER [Q] pixels\n'
if ! ui_tier_qt; then
    :
elif [ "$figs_ran" != 1 ]; then
    printf 'SKIP pixels (the fixture did not finish, so there are no pictures)\n'
elif ! python3 -c 'import PIL' 2>/dev/null; then
    printf 'SKIP pixels (no python3 PIL: the pixels were not measured)\n'
elif o=$(NOTHEMES=$(premise_highlighter_built && echo 0 || echo 1) python3 -I - "$work/figs" $([ "$blocks_ran" = 1 ] && echo "$work/blocks") 2>&1 <<'EOF'
import sys
from PIL import Image
d = sys.argv[1]
bad = 0
checks = 0
def check(label, ok, detail=""):
    global bad, checks
    checks += 1
    if not ok:
        bad += 1
        print("MISMATCH", label, detail)
blue = (0x33, 0x66, 0xcc)
# get_flattened_data is Pillow 12's name for what 10 called getdata (riscv64's
# Ubuntu 24.04 has 10.2; 2026-11-11), and 12 warns about getdata
def pixels(im):
    return im.get_flattened_data() if hasattr(im, "get_flattened_data") else im.getdata()
own = Image.open(d + "/own.png")
check("own.png has no alpha", own.mode == "RGB", own.mode)
check("the box is blue where the SVG put it", own.getpixel((50, 40))[:3] == blue, own.getpixel((50, 40)))
check("outside it, white", own.getpixel((5, 5))[:3] == (255, 255, 255), own.getpixel((5, 5)))
check("and past its right edge", own.getpixel((95, 40))[:3] == (255, 255, 255), own.getpixel((95, 40)))
x2 = Image.open(d + "/x2.png")
check("at scale 2 the box is twice as far in", x2.getpixel((100, 80))[:3] == blue and x2.getpixel((185, 80))[:3] == (255, 255, 255),
      (x2.getpixel((100, 80)), x2.getpixel((185, 80))))
check("drawn at 2, not stretched: the line is smooth at its own resolution", len(set(pixels(x2))) > len(set(pixels(own))),
      (len(set(pixels(x2))), len(set(pixels(own)))))
for name in ("own", "x2"):
    im = Image.open(d + "/%s.png" % name).convert("RGB")
    fringes = sum(1 for p in pixels(im) if max(p) - min(p) > 3 and p != blue)
    check(name + ": text drawn in gray, no colour fringes (grayscale antialiasing)", fringes == 0, "%d" % fringes)
# the themed captures exist only where the build has a highlighter, which the
# runner read from the build and says in NOTHEMES
import os
if os.environ.get("NOTHEMES") != "1":
    for name in ("themes", "plain"):
        im = Image.open(d + "/%s.png" % name).convert("RGB")
        w, h = im.size
        check(name + ": the theme's background", im.getpixel((w - 30, h - 30)) == (0xf2, 0xf2, 0xf2), im.getpixel((w - 30, h - 30)))
    # NOT ASSERTED, MEASURED: ui.capture draws widget text with subpixel
    # antialiasing (colour fringes on glyphs), which drawing into an image with
    # alpha does not change for QWidget::render. A known limit for print figures.
    im = Image.open(d + "/themes.png").convert("RGB")
    print("note: ui.capture's subpixel fringes in the gray editor: %d pixels" % sum(1 for p in pixels(im) if max(p) - min(p) > 3))
    th = Image.open(d + "/themes.png").convert("RGB")
    dark = sum(1 for p in pixels(th) if p[0] < 0x90)
    check("themes: text was drawn (dark pixels exist)", dark > 20, dark)
if len(sys.argv) > 2:
    b = sys.argv[2]
    k = Image.open(b + "/kinds.png").convert("RGB")
    nblue = sum(1 for p in pixels(k) if p == blue)
    check("blocks: the SVG image block is drawn, its blue in the capture", nblue > 200, nblue)
    if os.environ.get("NOTHEMES") != "1":   # a dark editor needs a theme
        dk = Image.open(b + "/dark.png").convert("RGB")
        whites = sum(1 for p in pixels(dk) if min(p) > 225)
        check("blocks: a dark editor's block is not a white box", whites < 40, whites)
print("checks: %d" % checks)
sys.exit(1 if bad else 0)
EOF
); then
    printf 'PASS pixels (%s)\n' "$(printf '%s\n' "$o" | tail -1)"
else
    printf '%s\n' "$o" | head -12
    fail "pixels"
fi

printf 'TIER [C] tones\n'
mkdir -p "$work/tone"
tone_ran=0
run_fixture tone_test 94 "$work/tone" && tone_ran=1
# an asking block's `ask` from a library is found by its library: its own
# function says so on stdout, since an unfound one only draws empty cells
if [ "$tone_ran" = 1 ]; then
    if grep -q '^library asked 1,0$' "$work/tone_test.out"; then
        printf 'PASS a library function asked for a block'"'"'s cells (row 1 among them)\n'
    else
        fail "an asking block's library function was never asked"
    fi
fi

# How a tone is drawn is Qt's (a bar down the block's left edge in the tone's
# colour, the body tinted toward it), measured on the three pictures the
# fixture wrote: no theme, then a dark and a light theme record naming their
# accent and error colours.
printf 'TIER [Q] tone pixels\n'
if ! ui_tier_qt; then
    :
elif [ "$tone_ran" != 1 ]; then
    printf 'SKIP tone pixels (the fixture did not finish, so there are no pictures)\n'
elif ! python3 -c 'import PIL' 2>/dev/null; then
    printf 'SKIP tone pixels (no python3 PIL: the pixels were not measured)\n'
elif o=$(python3 -I - "$work/tone" "$work/tone_test.out" 2>&1 <<'EOF'
import sys
from PIL import Image
d = sys.argv[1]
# "heights PICTURE plain out err note", as Qt reported them for each picture
heights = {}
for line in open(sys.argv[2]):
    if line.startswith("heights "):
        f = line.split()
        heights[f[1]] = [int(x) for x in f[2:]]
bad = 0
checks = 0
def check(label, ok, detail=""):
    global bad, checks
    checks += 1
    if not ok:
        bad += 1
        print("MISMATCH", label, detail)
def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5))
def column_of(im, colour):
    # the leftmost column holding `colour` for 20 rows running
    w, h = im.size
    for x in range(min(w, 12)):
        n = 0
        for y in range(h):
            n = n + 1 if im.getpixel((x, y)) == colour else 0
            if n >= 20:
                return x
    return None
def runs(im, x, base):
    # every run of one colour, not the base, 20 rows or more, down column x
    w, h = im.size
    out, y = [], 0
    while y < h:
        c = im.getpixel((x, y))
        n = 1
        while y + n < h and im.getpixel((x, y + n)) == c:
            n += 1
        if c != base and n >= 20:
            out.append((c, y, n))
        y += n
    return out
# picture: (base, output's colour, error's colour); None where the platform decides
pictures = {"dark": ("#3b4252", "#88c0d0", "#bf616a"), "light": ("#ffffff", "#5e81ac", "#b03a2e"),
            "none": (None, None, "#c94f4f")}
for name, (base, accent, error) in pictures.items():
    im = Image.open("%s/%s.png" % (d, name)).convert("RGB")
    w, h = im.size
    plain_h, out_h, err_h, note_h = heights[name]
    assert plain_h >= 20   # so the plain block, had it a bar, would be a run
    x = column_of(im, rgb(error))
    check("%s: the error block's bar was found" % name, x is not None)
    if x is None:
        continue
    base = rgb(base) if base else im.getpixel((x, h - 10))
    rs = runs(im, x, base)
    # a bar down each toned block's edge, as tall as the block; the plain block
    # (line 2, first) has none, its edge the editor's base
    check("%s: a bar on each toned block, as tall as Qt says, and none on the plain one" % name,
          [n for c, y, n in rs] == [out_h, err_h, note_h], (rs, heights[name]))
    if len(rs) != 3:
        continue
    for (c, y0, n), tone in zip(rs, ("output", "error", "note")):
        header = im.getpixel((w - 30, y0 + 4))
        check("%s: the %s block's bar is unlike its header" % (name, tone), c != header, (c, header))
        # inside the body, past its text: near the right edge, near its bottom
        tint = im.getpixel((w - 30, y0 + n - 6))
        diff = max(abs(a - b) for a, b in zip(tint, base))
        toward = sum((a - k) ** 2 for a, k in zip(tint, c)) < sum((b - k) ** 2 for b, k in zip(base, c))
        check("%s: the %s block's body is tinted, quietly, toward its bar" % (name, tone),
              0 < diff <= 32 and toward, (tint, base, diff, toward))
    check("%s: the error bar is the error colour" % name, rs[1][0] == rgb(error), rs[1][0])
    if accent:
        check("%s: the output bar is the theme's accent" % name, rs[0][0] == rgb(accent), rs[0][0])
print("checks: %d" % checks)
sys.exit(1 if bad else 0)
EOF
); then
    printf 'PASS tone pixels (%s)\n' "$(printf '%s\n' "$o" | tail -1)"
else
    printf '%s\n' "$o" | head -12
    fail "tone pixels"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once; then   # nothing new without its groups
# Access errors only, as the other Qt suites run it: Qt's own allocations at
# exit are not this code's leaks. Compared with $VG_EXIT, never with zero.
if vg_available; then
    mkdir -p "$work/vgfigs"
    QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_SYNTAX_PATH="$work/kate" \
        vg_run_access_only ./gbasic tests/qt_notebook/figures_test.bas "$work/vgfigs" >/dev/null 2>"$work/vg"
    if [ "$?" = "$VG_EXIT" ]; then
        grep -E "Invalid|uninitialised" "$work/vg" | head -5
        fail "valgrind objected"
    else
        printf 'PASS valgrind tests/qt_notebook/figures_test.bas (access)\n'
    fi
    mkdir -p "$work/vgblocks"
    QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_SYNTAX_PATH="$work/kate" \
        vg_run_access_only ./gbasic tests/qt_notebook/blocks_test.bas "$work/vgblocks" >/dev/null 2>"$work/vgb"
    if [ "$?" = "$VG_EXIT" ]; then
        grep -E "Invalid|uninitialised" "$work/vgb" | head -5
        fail "valgrind objected to the blocks fixture"
    else
        printf 'PASS valgrind tests/qt_notebook/blocks_test.bas (access)\n'
    fi
    mkdir -p "$work/vgtone"
    QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_SYNTAX_PATH="$work/kate" \
        vg_run_access_only ./gbasic tests/qt_notebook/tone_test.bas "$work/vgtone" >/dev/null 2>"$work/vgt"
    if [ "$?" = "$VG_EXIT" ]; then
        grep -E "Invalid|uninitialised" "$work/vgt" | head -5
        fail "valgrind objected to the tone fixture"
    else
        printf 'PASS valgrind tests/qt_notebook/tone_test.bas (access)\n'
    fi
else
    printf 'SKIP valgrind (not installed)\n'
fi
fi   # tier [C] valgrind

exit $status
