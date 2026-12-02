#!/usr/bin/env python3
"""A press on a date field's ▾ in a real pseudo-terminal
(tests/run_ui_dates.sh, tier [T] press): the ▾ is the field's last cell,
column 40 of a 40-column screen on line 2; a press there opens the month on
the field's date, Right moves a day and Enter picks it; Ctrl-Q still
closes. Reuses tests/term/drive.py's Run.

usage: press.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=40, rows=14, env=env)
check(r.wait_err("ready", 10), "the window is up")
r.pump(0.4)


def said(line, seconds=5.0):
    end = time.time() + seconds
    while time.time() < end:
        lines = [l for l in r.err().split("\n") if l]
        if lines and lines[-1] == line:
            return True
        r.pump(0.02)
    return False


r.send(b"\x1b[<0;40;2M", 0.05)
r.send(b"\x1b[<0;40;2m", 0.3)
r.send(b"\x1b[C", 0.2)
r.send(b"\r", 0.3)
check(said("due 2026-12-02"), "a press on ▾ opened the month; Right and Enter picked the next day")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
