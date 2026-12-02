#!/usr/bin/env python3
"""A small red PNG, 8 by 6, written with zlib alone (no PIL), for
tests/run_ui_picture.sh. usage: make_png.py PATH"""
import struct
import sys
import zlib


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)


w, h = 8, 6
raw = b"".join(b"\x00" + b"\xff\x00\x00" * w for _ in range(h))
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + \
    chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
open(sys.argv[1], "wb").write(png)
