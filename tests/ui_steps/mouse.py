#!/usr/bin/env python3
"""Presses on a stepped field in a real pseudo-terminal (tests/run_ui_steps.sh,
tier [T] mouse): ▲ and ▼ step a spin box, a press on a slider's track puts
the knob at that place. The places are worked out here from the layout
(40 columns: `Vol ├` then 30 track cells, 0 to 100 by 10), not read from it.
Reuses tests/term/drive.py's Run.

usage: mouse.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=40, rows=6, env=env)
check(r.wait_err("ready", 10), "the window is up")
r.pump(0.4)


def said(line, seconds=5.0):
    """the LAST line the program said is `line` (each change is one line, so
    "vol 10" is not taken from "vol 100")"""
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


press(39, 2)
check(said("qty 6", 5), "▲ (column 39) stepped the spin box from 4 by 2")
press(40, 2)
press(40, 2)
check(said("qty 2", 5), "▼ twice (column 40) stepped it to 2")
press(6, 3)
check(said("vol 0", 5), "the track's first cell (column 6) is place 0")
press(35, 3)
check(said("vol 100", 5), "its last cell (column 35) is place 10, 100")
press(9, 3)
check(said("vol 10", 5), "column 9 is cell 3 of 30, 3 * 10 / 29 rounded: place 1, 10")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
