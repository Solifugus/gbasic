#!/usr/bin/env python3
"""Presses and Space in a real pseudo-terminal (tests/run_ui_chosen.sh, tier
[T] mouse): a press toggles a row of a table choosing many, and a press or
Space ticks a check cell where the table takes editing. The places are those
the terminal draws tests/ui_chosen/mouse.bas at 40x12 (the screen tier's
dump of the same layout): `picks`' rows on lines 3-5, the gutter in columns
1-2 and the names from 3; `checks`' heading on line 7, its rows on 8-10, the
check boxes in columns 1-3. Reuses tests/term/drive.py's Run.

usage: mouse.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=40, rows=12, env=env)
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


press(4, 3)
check(said("picks [0]", 5), "a press on Ada (line 3) chose her")
press(4, 5)
check(said("picks [0,2]", 5), "a press on Cleo (line 5) chose her too")
press(4, 3)
check(said("picks [2]", 5), "a second press on Ada let her go")
r.send(b"\x1b[B", 0.2)
r.send(b" ", 0.2)
check(said("picks [1,2]", 5), "Down then Space marked Brian")
press(2, 9)
check(said("checks [false,true,false]", 5), "a press on draft's box (line 9) ticked it")
r.send(b" ", 0.2)
check(said("checks [false,false,false]", 5), "Space on that box took the tick off")
r.send(b"\x1b[A", 0.2)
r.send(b" ", 0.2)
check(said("checks [true,false,false]", 5), "Up then Space ticked outline's box")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
