#!/usr/bin/env python3
"""Typing and the list of an editable choice in a real pseudo-terminal
(tests/run_ui_combo.sh, tier [T] keys): letters type into it, F4 opens its
list on its first entry and Enter picks the entry under the cursor, Down moves to the next
item, and a letter after a pick types onto the picked text; Ctrl-Q still
closes. Reuses tests/term/drive.py's Run.

usage: keys.py GBASIC FIXTURE"""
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
    """the LAST line the program said is `line`"""
    end = time.time() + seconds
    while time.time() < end:
        lines = [l for l in r.err().split("\n") if l]
        if lines and lines[-1] == line:
            return True
        r.pump(0.02)
    return False


r.send(b"r", 0.1)
r.send(b"e", 0.2)
check(said("city re"), "two letters typed into it")
r.send(b"\x1bOS", 0.3)
r.send(b"\r", 0.3)
check(said("city Austin"), "F4 opened the list on its first item, and Enter picked it")
r.send(b"\x1b[B", 0.3)
check(said("city Boston"), "Down moved to the next item")
r.send(b"!", 0.3)
check(said("city Boston!"), "a letter typed onto the picked text")
r.send(b"\x11", 0.3)
st = r.finish(10)
check(st is not None and os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0, "Ctrl-Q: exit 0 (%r, %r)" % (st, r.err()[-300:]))
r.close()
