#!/usr/bin/env python3
"""Typing into a held `to edit` table's cells in a real pseudo-terminal
(tests/run_ui_chosen.sh, tier [T] cells): a key that types starts the cell
over with it and Enter puts it in, said as `changed`; F2 starts with what is
there; a number column folds back as a number; Escape leaves the cell as it
was and says nothing; Ctrl-Q still closes. The table is drawn at 40x8 with
its rows on lines 3-4, `What` from column 1. Reuses tests/term/drive.py's
Run.

usage: cells.py GBASIC FIXTURE"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "term"))
from drive import Run, check  # noqa: E402

gbasic, prog = sys.argv[1], sys.argv[2]
env = {"DISPLAY": "", "WAYLAND_DISPLAY": "", "QT_QPA_PLATFORM": "", "GBASIC_UI": "tui", "GBASIC_TUI_SCREEN": ""}
r = Run(gbasic, [prog], cols=40, rows=8, env=env)
check(r.wait_err("ready", 10), "the window is up")
r.pump(0.4)


def said(line, seconds=5.0):
    end = time.time() + seconds
    while time.time() < end:
        lines = [l.rstrip() for l in r.err().split("\n") if l]
        if lines and lines[-1] == line:
            return True
        r.pump(0.02)
    return False


r.send(b"\x1b[<0;2;3M", 0.05)
r.send(b"\x1b[<0;2;3m", 0.2)
for c in b"xyz":
    r.send(bytes([c]), 0.05)
r.send(b"\r", 0.3)
check(said("items xyz=1 draft=2"), "typed over `outline` and put in by Enter")
r.send(b"\x1bOQ", 0.2)
r.send(b"\x7f", 0.1)
r.send(b"\r", 0.3)
check(said("items xy=1 draft=2"), "F2 started with `xyz`, Backspace took one off")
r.send(b"\x1b[C", 0.2)
r.send(b"7", 0.1)
r.send(b"\r", 0.3)
check(said("items xy=7 draft=2"), "Right into the number column, 7 folded back as a number")
before = r.err().count("\n")
r.send(b"q", 0.1)
r.send(b"\x1b", 0.6)
r.pump(0.3)
check(r.err().count("\n") == before, "Escape left the cell as it was and said nothing")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
