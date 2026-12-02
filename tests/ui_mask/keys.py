#!/usr/bin/env python3
"""Typing into a masked field in a real pseudo-terminal (tests/run_ui_mask.sh,
tier [T] keys): digits go in the places in turn, past the separators; a
letter is refused and says nothing; Backspace empties the place before the
caret; a paste goes in as if typed, the field complete when every place is
filled; Ctrl-Q still closes. Reuses tests/term/drive.py's Run.

usage: keys.py GBASIC FIXTURE"""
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


r.send(b"\x1b[H", 0.2)
for c in b"1234":
    r.send(bytes([c]), 0.1)
check(said("ssn [123-4-] false"), "four digits went in past the first separator")
before = r.err().count("\n")
r.send(b"x", 0.3)
r.pump(0.3)
check(r.err().count("\n") == before, "a letter was refused and said nothing")
r.send(b"\x7f", 0.3)
check(said("ssn [123--] false"), "Backspace emptied the place before the caret")
r.send(b"\x1b[200~4567890\x1b[201~", 0.5)
check(said("ssn [123-45-6789] true"), "a paste went in as typed, and the field is complete")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
