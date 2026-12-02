#!/usr/bin/env python3
"""Whether Qt drew a clear button (tests/run_ui_search.sh, tier [Q] picture):
two fields of one width holding the same text, the first clearable. Their
left halves (the text) must be alike and their right ends must differ, where
the button is; a field with no button drawn has nothing there.

usage: button.py WITH.png WITHOUT.png"""
import sys
from PIL import Image, ImageChops

a = Image.open(sys.argv[1]).convert("RGB")
b = Image.open(sys.argv[2]).convert("RGB")
if a.size != b.size:
    print("FAIL the two fields are %r and %r" % (a.size, b.size))
    sys.exit(1)
w, h = a.size
left = ImageChops.difference(a.crop((0, 0, w // 2, h)), b.crop((0, 0, w // 2, h))).getbbox()
right = ImageChops.difference(a.crop((w - h, 0, w, h)), b.crop((w - h, 0, w, h))).getbbox()
ok = left is None and right is not None
print("%s the text alike (%s), the right end %s" % ("PASS" if ok else "FAIL", "yes" if left is None else "no",
                                                   "differs" if right else "the same"))
sys.exit(0 if ok else 1)
