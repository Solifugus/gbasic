#!/usr/bin/env bash
# Radio buttons (docs/ui_widgets_1_0.md §3 #1, Studio's Find window,
# 2026-12-01): `choice name( options: [...], radios: true )` is a choice drawn
# as one radio per item -- the same text, index, list (a declared `options:`
# or ui.options), `changed` event and form binding -- across by default,
# `radios: "down"` to stack them. Qt: a QComboBox subclass laying out
# QRadioButtons, so every choice path is the combo box's own; the terminal:
# `(•) item`, the arrows along them moving the pick, a press on one picking it.
#
# Tiers:
#   [C] same      tests/ui_radios/radios.bas against radios.out on every
#                 backend: bound, filled, written, stepped by keys past the
#                 end, refused, the subject read back; `checked` (which radio
#                 is checked, a line each: one, or none) and `direction`
#   [C] refusals  radios: on a part that is not a choice, and a value it
#                 cannot take
#   [T] screen    the terminal's drawing against screen.txt
#   [Q] picture   Qt's capture: a radio's ring drawn for every item, and the
#                 checked one filled (PIL; skips without it); a real press
#                 (ui.click at the part's centre) picking the middle radio
#   [Q] themed    under a theme record (Studio's ask, 2026-12-07): each radio's
#                 ring in the theme's `faint`, its disc in `base`, the checked
#                 one's centre filled in `fg` -- left to Qt's palette there was
#                 no ring against a dark base. Colours picked apart from each
#                 other and from the labels', so PIL can count each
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
dir=tests/ui_radios
run() { QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic "$@"; }

printf 'TIER [C] same: one program, every backend, one answer\n'
if [ -z "$(ui_backends)" ]; then
    printf '  SKIP (this build has no GUI backend -- NOT measured)\n'
else
    run $dir/radios.bas >"$work/r.out" 2>"$work/r.err"
    if diff -u $dir/radios.out "$work/r.out" >"$work/r.diff"; then
        pass "radios.out on $(ui_backend_now): $(grep -c 'changed:' $dir/radios.out) changes, bound, filled, written, stepped, refused"
    else
        fail "radios.out on $(ui_backend_now): $(head -20 "$work/r.diff") $(head -3 "$work/r.err")"
    fi

    printf 'TIER [C] refusals\n'
    run $dir/refuse.bas >/dev/null 2>"$work/f.err"
    grep -qF '`radios:` draws a choice as radio buttons, and `name` is a field' "$work/f.err" \
        && pass "radios: on a field" || fail "radios: on a field ($(cat "$work/f.err"))"
    run $dir/refuse_value.bas >/dev/null 2>"$work/v.err"
    grep -qF 'choice `mode`: radios is true, "across" or "down"' "$work/v.err" \
        && pass "radios: \"sideways\"" || fail "radios: sideways ($(cat "$work/v.err"))"
fi

printf 'TIER [T] screen: the terminal draws them\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    GBASIC_UI=tui GBASIC_TUI_SCREEN=70x12 GBASIC_TUI_DUMP="$work/screen.txt" GBASIC_PATH=stdlib \
        timeout -k 5 60 ./gbasic $dir/radios.bas >/dev/null 2>&1
    if cmp -s "$work/screen.txt" $dir/screen.txt; then
        pass "screen.txt: across, stacked, and a plain choice beside them"
    else
        fail "screen.txt: $(diff $dir/screen.txt "$work/screen.txt" | head -12)"
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [Q] picture: Qt draws a ring for each, the checked one filled\n'
if ui_tier_qt && ui_tier_needs figures; then
    if ! python3 -c 'import PIL' 2>/dev/null; then
        printf '  SKIP (python3 PIL not installed -- NOT measured)\n'
    else
        cat >"$work/pic.bas" <<'GB'
window w( title: "W" )
    column
        choice mode( options: ["Aaa", "Bbb", "Ccc"], radios: true )
    end column
end window

program main( args )
    ui.open(w)
    ui.write(w, "mode", "Bbb")
    z = ui.capture(w, args[0])
    print ui.read(w, "mode", "checked")
    ' a press at the part's centre, on the middle of three equal radios
    ui.write(w, "mode", "Aaa")
    z = ui.click(w, "mode")
    print ui.read(w, "mode", "text") + " " + ui.read(w, "mode", "checked")
end program
GB
        run "$work/pic.bas" "$work/pic.png" >"$work/pic.out" 2>/dev/null
        python3 - "$work/pic.png" <<'PY' >"$work/pic.verdict"
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("L")
w, h = im.size
# the darkest pixel in each third, and how many dark pixels each third holds
dark = []
for t in range(3):
    xs = range(t * w // 3, (t + 1) * w // 3)
    n = sum(1 for x in xs for y in range(h) if im.getpixel((x, y)) < 90)
    dark.append(n)
print(dark)
# a filled ring holds many more dark pixels than an empty one
mid = dark[1]
print("ok" if mid > dark[0] * 1.2 and mid > dark[2] * 1.2 and min(dark) > 0 else "bad")
PY
        if [ "$(tail -1 "$work/pic.verdict")" = ok ] && [ "$(head -1 "$work/pic.out")" = Bbb ] \
           && [ "$(sed -n 2p "$work/pic.out")" = "Bbb Bbb" ]; then
            pass "three rings, the middle one filled ($(head -1 "$work/pic.verdict") dark pixels a third); a press on the middle one picks it"
        else
            fail "the picture: $(cat "$work/pic.verdict") $(cat "$work/pic.out")"
        fi
    fi
fi

printf 'TIER [Q] themed: a theme record draws each ring, the checked one filled\n'
if ui_tier_qt && ui_tier_needs figures; then
    if ! python3 -c 'import PIL' 2>/dev/null; then
        printf '  SKIP (python3 PIL not installed -- NOT measured)\n'
    else
        cat >"$work/themed.bas" <<'GB'
window w( title: "W" )
    column
        choice mode( options: ["Aaa", "Bbb", "Ccc"], radios: true )
    end column
end window

program main( args )
    ui.theme({ bg: "#202020", base: "#0000c0", ctl: "#303030", hi: "#404040", fg: "#e0e000",
               faint: "#c000c0", line: "#505050", sel: "#606060", on_sel: "#ffffff" })
    ui.open(w)
    ui.write(w, "mode", "Bbb")
    z = ui.capture(w, args[0])
    print ui.read(w, "mode", "checked")
end program
GB
        run "$work/themed.bas" "$work/themed.png" >"$work/themed.out" 2>/dev/null
        python3 - "$work/themed.png" <<'PY' >"$work/themed.verdict"
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
w, h = im.size
ring, disc = [], []
for t in range(3):
    px = [im.getpixel((x, y)) for x in range(t * w // 3, (t + 1) * w // 3) for y in range(h)]
    ring.append(sum(1 for r, g, b in px if r > 150 and g < 80 and b > 150))   # faint, #c000c0
    disc.append(sum(1 for r, g, b in px if r < 40 and g < 40 and b > 150))    # base, #0000c0
print(ring, disc)
# a ring round every radio; the checked one's disc has its centre filled
ok = min(ring) >= 10 and min(disc) >= 30 and disc[1] < disc[0] * 0.8 and disc[1] < disc[2] * 0.8
print("ok" if ok else "bad")
PY
        if [ "$(tail -1 "$work/themed.verdict")" = ok ] && [ "$(cat "$work/themed.out")" = Bbb ]; then
            pass "three rings in the theme's colours, the middle one's centre filled ($(head -1 "$work/themed.verdict"): faint ring, base disc a third)"
        else
            fail "themed: $(cat "$work/themed.verdict") $(cat "$work/themed.out")"
        fi
    fi
fi

printf 'TIER [C] valgrind\n'
if [ -n "$(ui_backends)" ] && ui_tier_once && vg_available; then
    # on Qt as the other Qt suites do: its regex JIT off, and memory access
    # alone, since Qt's own allocations at exit are not this program's
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/radios.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/radios.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/radios.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (no backend, valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
