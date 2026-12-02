#!/usr/bin/env python3
"""A press on a clearable field's × in a real pseudo-terminal
(tests/run_ui_search.sh, tier [T] mouse): the × is the field's last cell,
column 30 of a 30-column screen on line 2 (the screen tier's dump of the same
layout); a press there empties the field, a press on its text does not;
Ctrl-Q still closes. Reuses tests/term/drive.py's Run.

usage: mouse.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=30, rows=4, env=env)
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


press(9, 2)
r.pump(0.3)
check("q []" not in r.err(), "a press on the text left it")
press(30, 2)
check(said("q []"), "a press on × emptied it")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
