#!/usr/bin/env python3
"""Typing into ui.ask's box in a real pseudo-terminal
(tests/run_ui_ask_text.sh, tier [T] keys): letters go into its line and
Enter is OK; Backspace takes the last one off a starting text; Escape
cancels, answering unknown. Reuses tests/term/drive.py's Run.

usage: keys.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=50, rows=12, env=env)
check(r.wait_err("ready", 10), "the window is up")
r.pump(0.5)


def said(line, seconds=5.0):
    end = time.time() + seconds
    while time.time() < end:
        lines = [l for l in r.err().split("\n") if l]
        if lines and lines[-1] == line:
            return True
        r.pump(0.02)
    return False


for c in b"Ada L":
    r.send(bytes([c]), 0.05)
r.send(b"\r", 0.3)
check(said("one Ada L"), "typed into the line, Enter answered it")
r.pump(0.3)
r.send(b"\x7f", 0.1)
r.send(b"\r", 0.3)
check(said("two Austi"), "Backspace took the last letter off the starting text")
r.pump(0.3)
r.send(b"\x1b", 0.6)
check(said("three unknown"), "Escape cancelled: unknown")
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
