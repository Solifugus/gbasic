#!/usr/bin/env python3
"""Random documents for run_source_sections.sh's generated tier.

Each document is put together from pieces whose lines the generator knows --
statements, `if` blocks, functions, shapes, `''` prose, plain comments, step
breaks, blank lines, statements with a trailing comment -- at the top level or
inside one `program` block. The sections it expects are worked out HERE, from
the rule as Studio's README states it (tests/source_sections/README.md), never
from gBASIC: a declaration is a section of its own; every other run of scope
nodes is one statements section, split by a declaration or by a prose run that
starts strictly between two of its nodes; a prose run is consecutive `''`
lines; a step break is a section whose prose run above it (after the section
before) is exactly `---`.

    generate.py DIR COUNT SEED

writes DIR/NNNN.bas and DIR/NNNN.want.json, and prints a census line.
"""
import json
import random
import sys

out, count, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rnd = random.Random(seed)
WORDS = ["totals", "a *note*", "see `rows`", "- item", "  - nested", "@hint try it", "ünïcode"]


def piece(kind, n, ind):
    """(lines, node) for one piece; node is (kind, name) or None."""
    if kind == "stmt":
        return [f"{ind}x{n} = {n}"], ("statement", None)
    if kind == "trail":
        return [f"{ind}y{n} = {n} ' trailing"], ("statement", None)
    if kind == "trail2":
        # a `''` after code is a trailing comment, never prose
        return [f"{ind}w{n} = {n} '' not prose"], ("statement", None)
    if kind == "broken":
        # a stray `end while` does not parse; the statement after it keeps
        # the parser's lookahead off the next comment
        return [f"{ind}end while", f"{ind}v{n} = {n}"], None
    if kind == "if":
        return [f"{ind}if x0 > {n} then", f"{ind}    z = {n}", f"{ind}end if"], ("if", None)
    if kind == "function":
        return [f"{ind}function f{n}()", f"{ind}    return {n}", f"{ind}end function"], ("function", f"f{n}")
    if kind == "shape":
        return [f"shape s{n}", "    a:number", "end shape"], ("shape", f"s{n}")
    if kind == "prose":
        return [f"{ind}'' {rnd.choice(WORDS)}" for _ in range(rnd.randint(1, 3))], None
    if kind == "break":
        return [f"{ind}'' ---"], None
    if kind == "comment":
        return [f"{ind}' plain {n}"], None
    if kind == "blank":
        return [""], None
    raise ValueError(kind)


BODY = ["stmt"] * 5 + ["trail", "trail2", "if", "if", "function", "prose", "prose", "break", "break", "comment", "blank"]
OUTSIDE = ["function", "shape", "stmt", "prose", "break", "blank"]

census = {"broken": 0, "sections": 0, "statements": 0, "decls": 0, "prose": 0, "breaks": 0, "programs": 0}
for doc in range(count):
    lines, nodes = [], []   # nodes: dict(kind, name, start, end, inside)
    n = 0

    def add(kind, ind, inside):
        global n
        ls, node = piece(kind, n, ind)
        n += 1
        start = len(lines) + 1
        lines.extend(ls)
        if node:
            nodes.append({"kind": node[0], "name": node[1], "start": start,
                          "end": len(lines), "inside": inside})

    wrapped = rnd.random() < 0.4
    if wrapped:
        census["programs"] += 1
        for _ in range(rnd.randint(0, 2)):
            add(rnd.choice(OUTSIDE), "", False)
        lines.append("program main( args )")
        for _ in range(rnd.randint(1, 12)):
            add(rnd.choice(BODY), "    ", True)
        lines.append("end program")
        for _ in range(rnd.randint(0, 2)):
            add(rnd.choice(OUTSIDE), "", False)
    else:
        for _ in range(rnd.randint(1, 16)):
            add(rnd.choice(BODY + ["shape"]), "", False)
    broken = rnd.random() < 0.15
    if broken:
        # somewhere after the first line: prose past it is read as text
        at = rnd.randint(1, len(lines))
        lines[at:at] = piece("broken", n, "")[0]
        nodes = []
        census["broken"] += 1
    text = "\n".join(lines) + "\n"

    # prose runs: consecutive `''` lines
    prose, i = [], 0
    while i < len(lines):
        if lines[i].strip().startswith("''"):
            first = i
            texts = []
            while i < len(lines) and lines[i].strip().startswith("''"):
                t = lines[i].strip()[2:]
                texts.append(t[1:] if t.startswith(" ") else t)
                i += 1
            prose.append({"start_line": first + 1, "end_line": i, "text": "\n".join(texts)})
        else:
            i += 1

    sections, run = [], []

    def close():
        if run:
            sections.append({"kind": "statements", "name": None,
                             "ancestry": "program:main" if run[0]["inside"] else "top",
                             "start_line": run[0]["start"], "end_line": run[-1]["end"],
                             "member_kinds": [r["kind"] for r in run]})
            run.clear()

    for node in nodes:
        decl = node["kind"] in ("function", "shape")
        if run and not decl and any(run[-1]["end"] < p["start_line"] < node["start"] for p in prose):
            close()
        if decl:
            close()
            sections.append({"kind": node["kind"], "name": node["name"],
                             "ancestry": "program:main" if node["inside"] else "top",
                             "start_line": node["start"], "end_line": node["end"],
                             "member_kinds": [node["kind"]]})
        else:
            run.append(node)
    close()
    prev = 0
    for s in sections:
        above = [p for p in prose if p["end_line"] < s["start_line"] and p["start_line"] > prev]
        s["step_break"] = bool(above) and above[-1]["text"] == "---"
        prev = s["end_line"]
        census["breaks"] += s["step_break"]
        census["statements" if s["kind"] == "statements" else "decls"] += 1
    census["sections"] += len(sections)
    census["prose"] += len(prose)
    with open(f"{out}/{doc:04d}.bas", "w", newline="\n") as f:
        f.write(text)
    with open(f"{out}/{doc:04d}.want.json", "w", newline="\n") as f:
        json.dump({"ok": not broken, "sections": sections, "prose": prose}, f)
print(" ".join(f"{k} {v}" for k, v in census.items()))
