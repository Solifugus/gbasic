#!/usr/bin/env python3
"""What Qt drew (tests/run_ui_picture.sh, tier [Q] drawn): the picture of the
red file is red at its centre, the SVG's blue; the image is centred in its
part, so the centre pixel is the image's whatever room the layout gave it.

usage: drawn.py LOGO.png CHART.png"""
import sys
from PIL import Image


def centre(path):
    im = Image.open(path).convert("RGB")
    return im.getpixel((im.size[0] // 2, im.size[1] // 2))


red, blue = centre(sys.argv[1]), centre(sys.argv[2])
ok = red == (255, 0, 0) and blue == (0, 0, 255)
print("%s logo's centre %r, chart's %r" % ("PASS" if ok else "FAIL", red, blue))
sys.exit(0 if ok else 1)
