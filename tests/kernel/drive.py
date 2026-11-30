#!/usr/bin/env python3
"""`gbasic --kernel` driven as a notebook drives it (tests/run_kernel.sh).

drive.py GBASIC WORKDIR: every check prints `ok` or `MISMATCH`, then
`checks: N` and `mismatches: N`. Each reply line must parse as JSON on its
own -- the protocol's first promise -- so the reader fails on any that does
not, and a chunk's replies are collected up to its `done`.
"""
import json
import os
import signal
import subprocess
import sys
import threading
import time

GB, WORK = sys.argv[1], sys.argv[2]
checks = 0
bad = 0


def check(label, got, want):
    global checks, bad
    checks += 1
    if got == want:
        print(f"ok   {label}")
    else:
        bad += 1
        print(f"MISMATCH {label}: got {got!r}, want {want!r}")


class Kernel:
    def __init__(self):
        self.p = subprocess.Popen([GB, "--kernel"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, cwd=WORK)
        self.lines = []
        self.cv = threading.Condition()
        self.broken = []
        threading.Thread(target=self._read, daemon=True).start()
        self.ready = self._next(lambda m: "kernel" in m)
        self.n = 0

    def _read(self):
        for raw in self.p.stdout:
            try:
                msg = json.loads(raw)
            except ValueError:
                self.broken.append(raw)
                continue
            with self.cv:
                self.lines.append(msg)
                self.cv.notify_all()
        with self.cv:
            self.lines.append({"eof": True})
            self.cv.notify_all()

    def _next(self, pred, timeout=30):
        end = time.time() + timeout
        with self.cv:
            while True:
                for i, m in enumerate(self.lines):
                    if pred(m) or m.get("eof"):
                        del self.lines[i]
                        return m
                left = end - time.time()
                if left <= 0:
                    return None
                self.cv.wait(left)

    def send(self, req):
        self.p.stdin.write((json.dumps(req) + "\n").encode())
        self.p.stdin.flush()

    def raw(self, text):
        self.p.stdin.write(text.encode())
        self.p.stdin.flush()

    def ask(self, req, timeout=30):
        """the replies to one request, up to and including its `done`"""
        self.n += 1
        req.setdefault("id", self.n)
        rid = req["id"]
        self.send(req)
        got = []
        while True:
            m = self._next(lambda m: m.get("id") == rid, timeout)
            if m is None or m.get("eof"):
                got.append({"lost": True})
                return got
            got.append(m)
            if m.get("done"):
                return got

    def run(self, code, **kw):
        return self.ask(dict(op="run", code=code, **kw))

    def close(self):
        try:
            self.p.stdin.close()
        except OSError:
            pass
        self.p.wait(timeout=30)
        return self.p.returncode


def out(replies, stream="out"):
    return "".join(m.get("text", "") for m in replies if m.get("stream") == stream)


def done(replies):
    return replies[-1]


def diags(replies):
    return [m["diagnostic"] for m in replies if "diagnostic" in m]


# ---- the protocol --------------------------------------------------------
k = Kernel()
check("a ready line first, naming the kernel and its protocol", (k.ready["kernel"], k.ready["protocol"]), ("gbasic", 1))
r = k.run('x = 41\nprint "hello"')
check("a chunk's output, framed with its id", out(r), "hello\n")
check("and its done, ok", (done(r)["done"], done(r)["ok"]), (True, True))
check("the next chunk sees what the last one left", out(k.run("print x + 1")), "42\n")
check("a bare expression is answered, as at the prompt", out(k.run("x * 2")), "82\n")
k.run('s = "abc"')
check("a question about an earlier chunk's variable", out(k.run("len(s)")), "3\n")
k.run("function quiet()\n    return nothing\nend function")
check("a call answering nothing says nothing", out(k.run("quiet()")), "")
r = k.run('print "to out"\nprint to error "to err"')
check("stderr kept apart from stdout", (out(r), out(r, "err")), ("to out\n", "to err\n"))
k.run("function sq(n)\n    return n * n\nend function")
check("a function one chunk declares, another calls", out(k.run("print sq(7)")), "49\n")
k.run("function sq(n)\n    return n * n * n\nend function")
check("declared again, it is replaced", out(k.run("print sq(2)")), "8\n")
k.run("shape s\n    a:number = 1\nend shape")
k.run("shape s\n    b:number = 2\nend shape")
check("a shape declared again is replaced too", out(k.run("print new s")), '{"b":2}\n')

# ---- the document's lines ------------------------------------------------
r = k.run("y = 1\nz = no_such_name", line=41, path="nb.bas")
d = diags(r)
check("a runtime error at the document's line", (len(d), d[0]["start"]["line"], d[0]["path"]) if d else None,
      (1, 42, "nb.bas"))
check("and the chunk fails", done(r)["ok"], False)
check("the session goes on after it", out(k.run("print y")), "1\n")
r = k.run("print 1\npritn 3", line=100, path="nb.bas")
d = diags(r)
check("a parse error at the document's line", (d[0]["code"], d[0]["start"]["line"]) if d else None,
      ("GB_DIAG_PARSE_ERROR", 101))
check("and nothing of the chunk ran", out(r), "")
r = k.run("1 +", line=7, path="nb.bas")
check("a cell that is neither statement nor question reports its own error", diags(r)[0]["start"]["line"]
      if diags(r) else None, 7)

# ---- a database in one chunk, its query in the next (Studio's first case) --
if done(k.run("load gsql"))["ok"]:
    k.run('database shop( file: "kernel_shop.gsql", create: true )')
    k.run("sql make on shop\n    create table if not exists item (id integer primary key, name text)\nend sql")
    k.run("r = make.exec()")
    k.run("sql add on shop\n    insert into item values (:id, :name)\nend sql")
    k.run('r = add.exec({ id: 1, name: "bolt" })')
    k.run("sql names on shop\n    select name from item\nend sql")
    check("an sql block on an earlier chunk's database", out(k.run("print names.query()[0].name")), "bolt\n")
    check("and the catalog through it", out(k.run('print len(shop.tables())')), "1\n")
else:
    print("ok   SKIP the G-SQL cases (no G-SQL in this build)")

# ---- refusals ------------------------------------------------------------
check("an unknown op", done(k.ask({"op": "nope"})).get("error"), 'unknown op "nope" (the ops are: run, shutdown)')
check("run without code", done(k.ask({"op": "run"})).get("error"), "run needs its code, as text")
k.raw("not json\n")
m = k._next(lambda m: m.get("done") and m.get("id") is None)
check("a line that is not a request is answered, id null", (m or {}).get("error"), "a request is one JSON object on one line")
check("an id may be text, sent back as written", done(k.ask({"id": "cell-3", "op": "run", "code": "print 1"}))["id"], "cell-3")

# ---- isolation: the program cannot touch the protocol --------------------
r = k.run('print "{\\"id\\": 999, \\"done\\": true}"\nprint "not json at all"')
check("program text that looks like a reply is framed as output", out(r), '{"id": 999, "done": true}\nnot json at all\n')
r = k.run("line = input()\nprint is_unknown(line) or line = \"\"")
check("input() reads nothing, never a protocol line", out(r), "true\n")
check("and the next request is still read", out(k.run('print "after input"')), "after input\n")
r = k.run('h = process.start({ command: "sh", args: ["-c", "printf child; printf child-err >&2"], stdout: "inherit", stderr: "inherit" })\ns = h.wait()')
check("a child's inherited output is framed too", (out(r), out(r, "err")), ("child", "child-err"))
r = k.run('h = process.start({ command: "printf", args: ["a\\\\377b"], stdout: "inherit" })\ns = h.wait()')
by = [m for m in r if m.get("stream") == "out"]
check("bytes that are not UTF-8 are sent as bytes, exactly", [m.get("bytes") for m in by], ["Yf9i"])

# ---- output is all sent before done --------------------------------------
r = k.run('for i = 1 to 20000\n    print "line " + string(i)\nnext')
text = out(r)
check("20,000 lines (beyond a pipe's 64 KB) all arrive before done", text.count("\n"), 20000)
check("in order", text.splitlines()[-1], "line 20000")
check("and done comes last", done(r)["done"], True)
r = k.run('print "ünïcödé €" + chr(128512)')
check("multi-byte text intact", out(r), "ünïcödé €\U0001F600\n")

# ---- an interrupt keeps the session ---------------------------------------
k.run("kept = 7")
k.n += 1
rid = k.n
# the signal is sent once the chunk SAYS it is running: one sent before it
# starts is for no chunk, and is rightly ignored
k.send({"id": rid, "op": "run", "code": 'print "started"\nwhile true\n    n = 1\nend while'})
started = k._next(lambda m: m.get("id") == rid and m.get("text") == "started\n", 30)
check("the busy chunk said it started", (started or {}).get("text"), "started\n")
k.p.send_signal(signal.SIGINT)
got = []
while True:
    m = k._next(lambda m: m.get("id") == rid, 30)
    if m is None or m.get("eof"):
        got.append({"lost": True})
        break
    got.append(m)
    if m.get("done"):
        break
check("SIGINT stops a busy chunk", got[-1].get("ok"), False)
check("and keeps the session", out(k.run("print kept")), "7\n")

# ---- leaving -------------------------------------------------------------
r = k.run("exit(3)")
check("exit(n) is said in done, as no failure", (done(r)["ok"], done(r)["exit"]), (True, 3))
check("and the kernel leaves with n", k.close(), 3)
check("no reply line was ever not JSON", k.broken, [])

k = Kernel()
check("shutdown", done(k.ask({"op": "shutdown"}))["ok"], True)
check("leaves with 0", k.close(), 0)
k = Kernel()
k.run("print 1")
check("end of input leaves with 0", k.close(), 0)

print(f"checks: {checks}")
print(f"mismatches: {bad}")
