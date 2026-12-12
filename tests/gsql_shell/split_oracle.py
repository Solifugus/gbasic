#!/usr/bin/env python3
"""The splitter's oracle: SQLite's own sqlite3_complete (Python's
sqlite3.complete_statement), which decides whether text ends a complete
statement by the same rules -- a ';' outside '...', "...", -- comments and
/* */ comments. Random texts are made from those pieces (never [], `` or the
word TRIGGER, which SQLite treats specially and G-SQL does not), gbasic answers
each, and every answer must be SQLite's. A control: a splitter that ignores
comments must disagree somewhere, or the cases never tested them.
usage: split_oracle.py GBASIC CASES_BAS SEED COUNT WORKDIR"""
import json, random, sqlite3, subprocess, sys, os

PIECES = ["select 1", " ", "\n", ";", "'", "''", "'a;b'", '"', '"c;d"', "-- x;\n", "--", "\n",
          "/*", "*/", "/* ; */", "x", "insert into t values (2)", "'it''s'", "-", "/", "*"]

def naive(text):
    """THE CONTROL: quotes but not comments"""
    q = ""
    done = False
    for c in text:
        if q:
            if c == q:
                q = ""
        elif c in "'\"":
            q = c
        elif c == ";":
            done = True
        elif not c.isspace():
            done = False
    return done and not q

def main():
    gb, cases_bas, seed, n, work = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
    rnd = random.Random(seed)
    texts = []
    for _ in range(n):
        t = "".join(rnd.choice(PIECES) for _ in range(rnd.randint(1, 12)))
        # half end in a `;` and perhaps a comment, so ended texts are common
        if rnd.random() < 0.5:
            t += ";" + rnd.choice(["", " ", "\n", " -- after", " /* after */", "/* open", "'"])
        texts.append(t)
    path = os.path.join(work, "split_cases.json")
    with open(path, "w", newline="\n") as f:
        json.dump(texts, f)
    out = subprocess.run([gb, cases_bas, path], capture_output=True, text=True, env=dict(os.environ, GBASIC_PATH="stdlib"))
    got = out.stdout.split()
    if out.returncode != 0 or len(got) != n:
        print("gbasic failed:", out.returncode, out.stderr[-500:])
        return 1
    bad = 0
    census = {"complete": 0, "incomplete": 0, "control_differs": 0}
    for t, g in zip(texts, got):
        want = sqlite3.complete_statement(t)
        census["complete" if want else "incomplete"] += 1
        if naive(t) != want:
            census["control_differs"] += 1
        if (g == "1") != want:
            bad += 1
            if bad <= 8:
                print("DIFF", repr(t), "gbasic", g, "sqlite", want)
    print("census", census)
    print(f"{n} texts, {bad} differences")
    if census["complete"] < n // 10 or census["incomplete"] < n // 10 or census["control_differs"] < n // 50:
        print("under the floor")
        return 1
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
