#!/usr/bin/env python3
"""Where a switch's knob is (tests/run_ui_switch.sh, tier [Q] picture): the
knob is the lightest disc in the track, so along the track's middle row its
end holding the knob is lighter than the other -- the right end when on,
the left when off. A plain check box draws neither. The track is h - 4
pixels tall from x = 2 (GbQtSwitch's paint), h the capture's height.

usage: knob.py ON.png OFF.png"""
import sys
from PIL import Image


def ends(path):
    im = Image.open(path).convert("L")
    w, h = im.size
    y, th = h // 2, h - 4
    half = th // 2
    left = sum(im.getpixel((x, y)) for x in range(4, 4 + half)) / half
    right = sum(im.getpixel((x, y)) for x in range(2 * th - half, 2 * th)) / half
    return left, right


on, off = ends(sys.argv[1]), ends(sys.argv[2])
ok = on[1] > on[0] + 30 and off[0] > off[1] + 30
print("%s on: left %.0f right %.0f; off: left %.0f right %.0f" % ((("PASS" if ok else "FAIL"),) + on + off))
sys.exit(0 if ok else 1)
