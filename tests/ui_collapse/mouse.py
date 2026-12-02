#!/usr/bin/env python3
"""Presses on a collapsible group's title in a real pseudo-terminal
(tests/run_ui_collapse.sh, tier [T] mouse): a press on `▾ Extra` (line 2,
its frame's top) shuts it, which brings `▸ Other` up to line 3, and a press
there opens that one; Ctrl-Q still closes. The lines are those the terminal
draws tests/ui_collapse/mouse.bas at 30x10, as the screen tier's dump of the
same layout shows. Reuses tests/term/drive.py's Run.

usage: mouse.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=30, rows=10, env=env)
check(r.wait_err("ready", 10), "the window is up")
r.pump(0.4)


def said(line, seconds=5.0):
    """the LAST line the program said is `line`"""
    end = time.time() + seconds
    while time.time() < end:
        lines = [l for l in r.err().split("\n") if l]
        if lines and lines[-1] == line:
            return True
        r.pump(0.02)
    return False


def press(col, row):
    r.send(b"\x1b[<0;%d;%dM" % (col, row), 0.05)
    r.send(b"\x1b[<0;%d;%dm" % (col, row), 0.2)


press(5, 2)
check(said("extra true"), "a press on Extra's title shut it")
press(3, 3)
check(said("other false"), "a press on Other's title, now on line 3, opened it")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
