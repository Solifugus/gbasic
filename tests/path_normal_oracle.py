# Judges normal_path, is_absolute_path and same_path from Python's posixpath
# over generated paths. Usage: path_normal_oracle.py gen N SEED > paths.txt
#                             path_normal_oracle.py judge paths.txt answers.txt
import os, posixpath, random, sys

def gen(n, seed):
    # UTF-8 AND LF, SAID OUT LOUD, because `judge` opens this file as UTF-8 and
    # Python's own default is neither on every machine. On Windows `print`
    # encodes stdout in the ANSI code page, so the `é` below went out as the
    # single byte 0xE9 and judge died reading it -- "'utf-8' codec can't decode
    # byte 0xe9 in position 61" -- which the gate reported as a normal_path
    # failure (win11, 2026-12-15). It is the same boundary as the CRLF class in
    # docs/windows_port_status.md §49.1: python3's TEXT I/O differs there in
    # both its encoding and its line endings, so a file one side writes and the
    # other reads must name both.
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    r = random.Random(seed)
    parts = ["a", "b", "c.d", "..", ".", "", "x y", "é"]
    for _ in range(n):
        lead = r.choice(["", "", "/", "//", "./", "../"])
        names = [r.choice(parts) for _ in range(r.randint(0, 6))]
        seps = [r.choice(["/", "/", "//"]) for _ in names]
        p = lead + "".join(nm + sp for nm, sp in zip(names, seps))
        if r.random() < 0.5:
            p = p.rstrip("/") or p
        print(p)

def expect(p):
    q = posixpath.normpath(p) if p else "."
    # POSIX lets exactly two leading slashes mean something else, and Python
    # keeps them; gBASIC writes one. The one place the two are told to differ.
    if q.startswith("//") and not q.startswith("///"):
        q = q[1:]
    return q

def judge(paths_file, answers_file):
    paths = open(paths_file, encoding="utf-8").read().split("\n")[:-1]
    answers = open(answers_file, encoding="utf-8").read().split("\n")[:-1]
    if len(answers) != 3 * len(paths):
        print("WRONG COUNT", len(answers), "for", len(paths)); return 1
    cwd = os.getcwd()
    bad = 0
    for i, p in enumerate(paths):
        normal, absolute, same = answers[3 * i: 3 * i + 3]
        want = expect(p)
        want_abs = "true" if posixpath.isabs(p) else "false"
        # same_path(p, normal_path(p) made absolute by the shell's cwd) is
        # always true; the oracle builds the absolute spelling itself
        if normal != want or absolute != want_abs or same != "true":
            bad += 1
            if bad <= 5:
                print("DIFF", repr(p), "normal", repr(normal), "want", repr(want),
                      "abs", absolute, want_abs, "same", same)
    print("paths %d, differences %d" % (len(paths), bad))
    return 1 if bad else 0

if sys.argv[1] == "gen":
    gen(int(sys.argv[2]), int(sys.argv[3]))
else:
    sys.exit(judge(sys.argv[2], sys.argv[3]))
