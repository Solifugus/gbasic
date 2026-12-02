#!/usr/bin/env bash
# Asking for a text (docs/ui_widgets_1_0.md §3 #14, 2026-12-02):
# `ui.ask(win, prompt[, start])` puts up a box with the prompt and a line,
# OK and Cancel, and answers the text, or `unknown` when it is cancelled.
# `ui.answer` answers it from the program -- a text puts that in and accepts,
# `true` accepts what is in the line, `false` cancels -- and `ui.dialog()`
# says `ask` is open. Qt's QInputDialog on the one dialog stack; the
# terminal's message box with a line. (run_ui_ask is the asking TABLE.)
#
# Tiers:
#   [C] same      tests/ui_ask_text/ask.bas against ask.out on every backend
#   [T] keys      tests/ui_ask_text/keys.py in a real pty: typing and Enter,
#                 Backspace on a starting text, Escape; skips without python3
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
dir=tests/ui_ask_text

if [ -z "$(ui_backends)" ]; then
    printf 'SKIP (this build has no GUI backend -- NOT measured)\n'
    exit 0
fi
printf 'TIER [C] same: one program, every backend, one answer\n'
# the fixture reads ui.dialog(), which is the file_dialogs group's
if ui_tier_needs file_dialogs; then
    QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib timeout -k 5 60 ./gbasic $dir/ask.bas >"$work/s.out" 2>"$work/s.err"
    if diff -u $dir/ask.out "$work/s.out" >"$work/s.diff"; then
        pass "ask.out on $(ui_backend_now): a text answered, accepted as it started, cancelled, empty, refused"
    else
        fail "ask.out on $(ui_backend_now): $(head -16 "$work/s.diff") $(head -3 "$work/s.err")"
    fi
fi

printf 'TIER [T] keys: typing into the box in a real terminal\n'
if ui_tier_tui && [ "$(ui_backend_now)" = tui ]; then
    if ! command -v python3 >/dev/null; then
        printf '  SKIP (no python3 -- NOT measured)\n'
    else
        out=$(timeout 60 python3 -B $dir/keys.py "$PWD/gbasic" "$PWD/$dir/keys.bas" 2>&1)
        if grep -q FAIL <<<"$out" || ! grep -q "PASS exit 0" <<<"$out"; then
            fail "keys: $(printf '%s\n' "$out" | grep -v '^PASS' | head -6)"
        else
            pass "keys: $(printf '%s\n' "$out" | grep -c '^PASS') checks: typed and Enter, Backspace, Escape cancelled"
        fi
    fi
elif [ "$(ui_backend_now)" != tui ]; then
    printf '  SKIP (the terminal'"'"'s own tier, and the backend is %s -- NOT measured)\n' "$(ui_backend_now)"
fi

printf 'TIER [C] valgrind\n'
if ui_tier_once && vg_available; then
    if [ "$(ui_backend_now)" = qt ]; then
        QT_ENABLE_REGEXP_JIT=0 QT_QPA_PLATFORM=offscreen GBASIC_PATH=stdlib \
            vg_run_access_only ./gbasic $dir/ask.bas >"$work/vg.out" 2>"$work/vg.err"
    else
        GBASIC_PATH=stdlib vg_run ./gbasic $dir/ask.bas >"$work/vg.out" 2>"$work/vg.err"
    fi
    rc=$?
    if [ "$rc" = "$VG_EXIT" ]; then
        fail "valgrind: $(grep -E 'definitely|Invalid' "$work/vg.err" | head -5)"
    elif diff -q $dir/ask.out "$work/vg.out" >/dev/null; then
        pass "valgrind: no definite leak, no invalid access, the same answers"
    else
        fail "valgrind: the answers differ under valgrind"
    fi
else
    printf '  SKIP (valgrind absent, or measured in the backend'"'"'s own pass)\n'
fi

exit $status
