#!/usr/bin/env python3
"""Random documents for run_chunk.sh's generated tier.

Each document is put together from pieces whose lines the generator knows --
ATX and underlined headings, paragraphs (some with two spaces after a full
stop, some holding a `|`), lists with continuation lines, pipe tables with
alignment colons, column-aligned tables, fenced code holding lines that look
like headings, list items and tables, thematic breaks, blank lines, words
outside ASCII -- with a blank line between pieces except where an adjacency
the parser must end a block at is being tested. The units it expects are
worked out HERE from the rule as stdlib/chunk.bas's comments state it, never
from gBASIC: kind, level and title, the first line's number, the byte range
of the exact lines, and the heading trail in force (a heading closes every
heading at its level or deeper).

    generate.py DIR COUNT SEED

writes DIR/NNNN.md, DIR/NNNN.want.json (the units) and DIR/NNNN.opts.json
(option sets for the invariant fixture), and prints a census line. The
census is checked by the suite: a generator that stopped making a kind of
piece would otherwise prove nothing about it.
"""
import json
import random
import sys

out, count, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rnd = random.Random(seed)

WORDS = ["alpha", "beta", "gamma", "delta", "revenue", "costs", "quarter", "été",
         "naïve", "Zürich", "año", "日本", "total", "note", "table", "list", "end",
         "if", "for", "the", "a", "of", "x1", "q4", "v2.0", "e.g.", "Dr."]
# words a line may start with: never a list marker, a digit before a dot or
# bracket, or a `#`
SAFE_FIRST = [w for w in WORDS if not w[0].isdigit()]
census = {}


def tally(k):
    census[k] = census.get(k, 0) + 1


def words(n, first_safe=True):
    ws = [rnd.choice(WORDS) for _ in range(n)]
    if first_safe:
        ws[0] = rnd.choice(SAFE_FIRST)
    return ws


def gaps(line):
    """The parser's own count: runs of two or more spaces, or a tab, between
    the words of the trimmed line."""
    import re
    t = line.strip()
    if not t:
        return 0
    return len(re.findall(r"\t+| {2,}", t))


class Doc:
    def __init__(self):
        self.lines = []
        self.units = []
        self.trail = []     # [(level, title)]

    def blank(self, n=1):
        for _ in range(n):
            self.lines.append("")

    def unit(self, kind, lines, level=0, title=""):
        first = len(self.lines) + 1
        start = sum(len(l.encode()) + 1 for l in self.lines)
        self.lines.extend(lines)
        text = "\n".join(lines).encode()
        if kind == "heading":
            self.trail = [h for h in self.trail if h[0] < level] + [(level, title)]
        self.units.append({"kind": kind, "level": level, "title": title, "line": first,
                           "byte_offset": start, "byte_length": len(text),
                           "headings": [h[1] for h in self.trail]})
        return lines

    # ---------------------------------------------------------------- pieces
    def atx(self):
        lv = rnd.randint(1, 4)
        title = " ".join(words(rnd.randint(1, 3)))
        indent = " " * rnd.choice([0, 0, 0, 1, 3])
        closing = rnd.choice(["", "", " #", " ###"])
        sp = " " * rnd.randint(1, 2)
        line = f"{indent}{'#' * lv}{sp}{title}{closing}"
        if rnd.random() < 0.1:
            # a heading with no title at all
            line = f"{'#' * lv}"
            title = ""
        tally("atx")
        return self.unit("heading", [line], lv, title)

    def setext(self):
        title = " ".join(words(rnd.randint(1, 3)))
        under = rnd.choice(["=", "-"])
        lv = 1 if under == "=" else 2
        tally("setext")
        return self.unit("heading", [title, under * rnd.randint(3, 9) + " " * rnd.randint(0, 2)], lv, title)

    def paragraph(self, allow_pipe=True):
        while True:
            n = rnd.randint(1, 3)
            lines = []
            for _ in range(n):
                ws = words(rnd.randint(2, 8))
                if rnd.random() < 0.3:
                    # two spaces after a full stop, the typewriter habit
                    line = ".  ".join(" ".join(ws[i:i + 2]) for i in range(0, len(ws), 2)) + "."
                else:
                    line = " ".join(ws)
                if allow_pipe and rnd.random() < 0.1:
                    line = line + " | " + rnd.choice(WORDS)
                lines.append(line)
            # not a column table: no two consecutive lines with the same two
            # or more gaps
            ok = all(not (gaps(a) >= 2 and gaps(a) == gaps(b)) for a, b in zip(lines, lines[1:]))
            if ok:
                break
        tally("paragraph")
        return self.unit("paragraph", lines)

    def listing(self):
        marker = rnd.choice(["- ", "* ", "+ ", "1. ", "2) ", "10. "])
        lines = []
        for i in range(rnd.randint(1, 4)):
            m = marker
            if marker[0].isdigit():
                m = f"{i + 1}{marker[-2]} "
            lines.append(" " * rnd.choice([0, 0, 2]) + m + " ".join(words(rnd.randint(1, 5), False)))
            if rnd.random() < 0.3:
                lines.append(" " * rnd.randint(2, 4) + " ".join(words(rnd.randint(1, 4))))
        tally("list")
        return self.unit("list", lines)

    def pipe_table(self):
        cols = rnd.randint(2, 4)
        outer = rnd.random() < 0.7

        def row(cells):
            inner = " | ".join(cells)
            return f"| {inner} |" if outer else inner

        header = row([rnd.choice(WORDS) for _ in range(cols)])
        delim = row([rnd.choice(["---", ":--", "--:", ":-:", "-"]) for _ in range(cols)])
        lines = [header, delim]
        for _ in range(rnd.randint(1, 3)):
            lines.append(row([rnd.choice(WORDS + ["", "12", "3.5"]) for _ in range(cols)]))
        tally("pipe_table")
        return self.unit("table", lines)

    def column_table(self):
        cols = rnd.randint(3, 4)
        lines = []
        for _ in range(rnd.randint(2, 4)):
            cells = words(cols)
            seps = [("\t" if rnd.random() < 0.2 else " " * rnd.randint(2, 6)) for _ in range(cols - 1)]
            line = cells[0]
            for s, c in zip(seps, cells[1:]):
                line += s + c
            lines.append(line)
        tally("column_table")
        return self.unit("table", lines)

    def code(self, unclosed=False):
        ch = rnd.choice(["`", "~"])
        n = rnd.randint(3, 4)
        opener = " " * rnd.choice([0, 0, 2]) + ch * n + rnd.choice(["", "basic", "text"])
        inner = []
        for _ in range(rnd.randint(0, 4)):
            inner.append(rnd.choice(["# not a heading", "- not an item", "| a | b |", "|---|---|",
                                     "", "x = 1", "    indented", "Title", "=====",
                                     "```" if n == 4 and ch == "`" else "~~~" if n == 4 else "plain",
                                     "- - -", "***"]))
        lines = [opener] + inner
        if unclosed:
            # to the end of the text: the last line with text, since a
            # trailing newline is not a line and blank lines after the last
            # text are nobody's
            while lines[-1].strip() == "":
                lines.pop()
        else:
            lines.append(ch * rnd.randint(n, n + 1))
        tally("code_unclosed" if unclosed else "code")
        return self.unit("code", lines)

    def rule(self):
        self.lines.append(rnd.choice(["---", "***", "- - -", "___", " * * *", "-----"]))
        tally("rule")


PIECES = ["atx", "atx", "setext", "paragraph", "paragraph", "paragraph", "list", "list",
          "pipe_table", "column_table", "code", "rule"]
# (first, second): the second begins right after the first with no blank line
ADJACENT = [("paragraph", "atx"), ("paragraph", "list"), ("paragraph", "code"),
            ("paragraph", "pipe_table"), ("atx", "paragraph"), ("list", "atx"),
            ("pipe_table", "paragraph"), ("setext", "paragraph"), ("code", "paragraph")]


def make(d):
    n = rnd.randint(1, 12)
    k = 0
    while k < n:
        if rnd.random() < 0.2:
            a, b = rnd.choice(ADJACENT)
            getattr(d, a if a != "list" else "listing")()
            if b == "paragraph":
                # a `|` in the line after a table's rows would be a row
                d.paragraph(allow_pipe=(a != "pipe_table"))
            else:
                getattr(d, b if b != "list" else "listing")()
            tally(f"adjacent:{a}>{b}")
            k += 2
        else:
            p = rnd.choice(PIECES)
            if p == "paragraph" and len(d.lines) and d.lines[-1] != "":
                d.blank()
            getattr(d, p if p != "list" else "listing")()
            k += 1
        d.blank(rnd.randint(1, 3))
    if rnd.random() < 0.1:
        d.code(unclosed=True)
    text = "\n".join(d.lines)
    if rnd.random() < 0.5:
        text += "\n"
    return text


for i in range(count):
    d = Doc()
    text = make(d)
    with open(f"{out}/{i:04d}.md", "w", encoding="utf-8") as f:
        f.write(text)
    with open(f"{out}/{i:04d}.want.json", "w", encoding="utf-8") as f:
        json.dump({"units": d.units}, f, ensure_ascii=False)
    opts = [{}]
    for _ in range(rnd.randint(1, 3)):
        size = rnd.randint(4, 300)
        opts.append({"size": size, "overlap": rnd.randint(0, size // 2)})
    with open(f"{out}/{i:04d}.opts.json", "w", encoding="utf-8") as f:
        json.dump(opts, f)

print(" ".join(f"{k}={v}" for k, v in sorted(census.items())))
