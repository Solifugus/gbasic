#!/usr/bin/env python3
"""`gbasic --kernel` driven as a notebook drives it (tests/run_kernel.sh).

drive.py GBASIC WORKDIR: every check prints `ok` or `MISMATCH`, then
`checks: N` and `mismatches: N`. Each reply line must parse as JSON on its
own -- the protocol's first promise -- so the reader fails on any that does
not, and a chunk's replies are collected up to its `done`.
"""
import atexit
import json
import os
import signal
import socket
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request

GB, WORK = sys.argv[1], sys.argv[2]
KTMP = os.path.join(WORK, "ktmp")
os.makedirs(KTMP, exist_ok=True)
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


def skip(what):
    """A check this machine cannot build the premise for, said out loud. It
    counts as a check so the suite's floor still holds, and it never passes
    silently."""
    global checks
    checks += 1
    print(f"ok   SKIP {what} -- NOT measured")


_kernels = []


@atexit.register
def _no_orphans():
    # a failing check can leave a kernel in a busy chunk; none may outlive us
    for p in _kernels:
        if p.poll() is None:
            p.kill()


class Kernel:
    def __init__(self):
        # a TMPDIR of its own, so the actor file's removal can be seen
        self.p = subprocess.Popen([GB, "--kernel"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, cwd=WORK, env=dict(os.environ, TMPDIR=KTMP))
        _kernels.append(self.p)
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
check("an unknown op", done(k.ask({"op": "nope"})).get("error"), 'unknown op "nope" (the ops are: run, interrupt, vars, shutdown)')
check("run without code", done(k.ask({"op": "run"})).get("error"), "run needs its code, as text")
k.raw("not json\n")
m = k._next(lambda m: m.get("done") and m.get("id") is None)
check("a line that is not a request is answered, id null", (m or {}).get("error"), "a request is one JSON object on one line")
check("an id may be text, sent back as written", done(k.ask({"id": "cell-3", "op": "run", "code": "print 1"}))["id"], "cell-3")

# ---- isolation: the program cannot touch the protocol --------------------
r = k.run('print "{\\"id\\": 999, \\"done\\": true}"\nprint "not json at all"')
check("program text that looks like a reply is framed as output", out(r), '{"id": 999, "done": true}\nnot json at all\n')
# a cell's standard input is /dev/null: input() is at the end of input at
# once, which it answers as `nothing` (docs/compatibility_1_0.md §5.2 q. 30)
r = k.run("line = input()\nprint is_nothing(line)")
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
# WINDOWS HAS NO SIGINT TO SEND. Python's send_signal there accepts only
# SIGTERM (TerminateProcess, which is no interrupt) and the console events --
# CTRL_C_EVENT reaches every process sharing this console, THIS DRIVER
# INCLUDED, and CTRL_BREAK_EVENT arrives as SIGBREAK, which the kernel does not
# listen for. So this one check says what it could not measure, and the
# `interrupt` REQUEST below -- which is how a notebook actually stops a cell,
# and is what Studio uses -- is measured on both.
if os.name == "nt":
    skip("SIGINT stops a busy chunk (no signal to send on Windows; the "
         "interrupt request below covers stopping a chunk)")
    k.ask({"op": "interrupt"})
    while True:
        m = k._next(lambda m: m.get("id") == rid, 30)
        if m is None or m.get("eof") or m.get("done"):
            break
else:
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

# ---- increment 2: the interrupt request ------------------------------------
r = k.ask({"op": "interrupt"})
check("an interrupt with nothing running says so", (done(r)["ok"], done(r).get("interrupted")), (True, False))


def interrupted_run(code, marker):
    """run `code`, send `interrupt` once it prints `marker`; the chunk's replies,
    the interrupt's reply, the order their dones came in, and the seconds the
    interrupt took"""
    k.n += 1
    rid = k.n
    k.send({"id": rid, "op": "run", "code": code})
    said = k._next(lambda m: m.get("id") == rid and m.get("text") == marker, 30)
    k.n += 1
    iid = k.n
    t0 = time.time()
    k.send({"id": iid, "op": "interrupt"})
    order, chunk, intr = [], [{"marker": (said or {}).get("text")}], None
    while len(order) < 2:
        m = k._next(lambda m: m.get("id") in (rid, iid), 30)
        if m is None or m.get("eof"):
            order.append("lost")
            break
        if m.get("id") == rid:
            chunk.append(m)
            if m.get("done"):
                order.append("chunk")
        elif m.get("done"):
            intr = m
            order.append("interrupt")
    return chunk, intr, order, time.time() - t0


k.run("kept2 = 8")
chunk, intr, order, took = interrupted_run('print "busy"\nwhile true\n    n = 1\nend while', "busy\n")
check("the interrupt request stops a busy chunk", done(chunk).get("ok"), False)
check("which says it was interrupted", [d["message"] for d in diags(chunk)], ["interrupted"])
check("its own reply says it stopped that chunk, after the chunk's done",
      ((intr or {}).get("interrupted"), (intr or {}).get("stopped") == k.n - 1, order), (True, True, ["chunk", "interrupt"]))
check("and the scope is kept", out(k.run("print kept2")), "8\n")
chunk, intr, order, took = interrupted_run('print "napping"\nsleep(30)\nprint "never"', "napping\n")
check("an interrupt ends a sleep", ((intr or {}).get("interrupted"), out(chunk), took < 10),
      (True, "", True))
chunk, intr, order, took = interrupted_run(
    'print "waiting"\nr = process.run({ command: "sleep", args: ["4"] })\nprint "back"', "waiting\n")
check("a call that never looks for one is reported, not waited on forever",
      ((intr or {}).get("ok"), (intr or {}).get("interrupted"), "did not stop within" in (intr or {}).get("error", "")),
      (False, False, True))
check("before the chunk's done, which comes when the call returns", order, ["interrupt", "chunk"])
check("and the session goes on", out(k.run("print kept2")), "8\n")
# The race the gate found: an interrupt read just as a chunk ends must not take
# that end for its own. 300 tiny chunks, each followed at once by an interrupt
# and none waited for, so an interrupt may stop an EARLIER chunk still running
# (requests queue): each reply that says it stopped one names it, and the
# names must be exactly the chunks that ended interrupted.
pairs = []
for _ in range(300):
    k.n += 2
    pairs.append((k.n - 1, k.n))
    k.send({"id": k.n - 1, "op": "run", "code": "q = 1"})
    k.send({"id": k.n, "op": "interrupt"})
ended_interrupted, named, lost = set(), set(), 0
for rid, iid in pairs:
    got = {}
    while len(got) < 2:
        m = k._next(lambda m: m.get("done") and m.get("id") in (rid, iid), 30)
        if m is None or m.get("eof"):
            lost += 1
            break
        got[m["id"]] = m
    if got.get(rid, {}).get("ok") is False:
        ended_interrupted.add(rid)
    if got.get(iid, {}).get("interrupted") is True:
        named.add(got[iid].get("stopped"))
check("each interrupt that says it stopped a chunk names one that ended interrupted, and every one that did is "
      "named (300 races)", (lost, sorted(named - ended_interrupted), sorted(ended_interrupted - named)), (0, [], []))

# ---- increment 2: serving between chunks ------------------------------------


def get(port, path="/"):
    try:
        with urllib.request.urlopen(f"http://127.0.0.1:{port}{path}", timeout=10) as resp:
            return resp.read().decode()
    except (OSError, urllib.error.URLError) as e:
        return f"refused: {type(e).__name__}"


k.run('server edge( port: 0 )\n    get "/"( req )\n        print "served one"\n        return { body: "one" }\n'
      '    end get\nend server')
t0 = time.time()
r = k.run("h = web.serve(edge)\nprint h.port")
port = out(r).strip()
check("a chunk that starts a server ends, rather than serving until stopped", (done(r)["ok"], time.time() - t0 < 10),
      (True, True))
check("and the server answers between chunks", get(port), "one")
m = k._next(lambda m: m.get("id") is None and m.get("text") == "served one\n", 10)
check("a handler's output between chunks belongs to no request", (m or {}).get("text"), "served one\n")
check("a chunk runs while it serves", out(k.run("print 6 * 7")), "42\n")
check("and it still answers after", get(port), "one")
r = k.run('server edge( port: 0 )\n    get "/"( req )\n        return { body: "two" }\n    end get\nend server',
          line=20, path="nb.bas")
notes = [(d["subcode"], d["start"]["line"], "same listener" in d["message"]) for d in diags(r)]
check("declared again, the reply says it now serves the new declaration", notes, [(2128, 20, True)])
check("on the same port, with the new routes", get(port), "two")
s = socket.socket()
s.bind(("127.0.0.1", 0))
free = s.getsockname()[1]
s.close()
r = k.run(f'server edge( port: {free} )\n    get "/"( req )\n        return {{ body: "three" }}\n    end get\nend server')
notes = [(d["subcode"], "was closed" in d["message"]) for d in diags(r)]
check("with other options, the reply says the listener was closed and another bound", notes, [(2128, True)])
check("the new port answers", get(free), "three")
check("the old one is gone", get(port).startswith("refused"), True)

k.run('G = { n: 0, t: nothing }\nG.t = timer.every(0.05)\nwatch(timer.ticks)\n'
      '    while count(timer.ticks) > 0\n        ev = take_first(timer.ticks)\n        G.n = G.n + 1\n'
      '        if G.n = 5 then\n            c = timer.stop(G.t)\n            print "five ticks"\n        end if\n'
      '    end while\nend watch')
m = k._next(lambda m: m.get("id") is None and m.get("text") == "five ticks\n", 20)
check("a timer ticks between chunks", (m or {}).get("text"), "five ticks\n")
check("and a later chunk sees what its watch did", out(k.run("print G.n")), "5\n")

# ---- increment 3: spawn from a cell ----------------------------------------
# A library beside the document, and the document on disk holding a STALE
# worker: increment 1 pointed an actor at the chunk's path, so it ran this.
with open(os.path.join(WORK, "helper.bas"), "w", newline="\n") as f:
    f.write("library helper\n    function twice(n)\n        return n * 2\n    end function\nend library\n")
doc = os.path.join(WORK, "notebook.bas")
with open(doc, "w", newline="\n") as f:
    f.write('function worker(parent)\n    send(parent, "STALE: the document as saved")\nend function\n'
            'function stale_only(parent)\n    send(parent, "only on disk")\nend function\n')


def spawned(entry):
    return out(k.run(f"me = self()\na = spawn {entry}(me)\nprint receive()", path=doc))


k.run('load helper\nfunction worker(parent)\n    send(parent, helper.twice(21))\nend function\n'
      'function other()\n    return 1\nend function', path=doc)
check("an actor runs a function an earlier cell declared, not the document on disk", spawned("worker"), "42\n")
k.run('function worker(parent)\n    send(parent, "new " + string(helper.twice(5)))\nend function\n'
      'function other()\n    return 2\nend function', path=doc)
check("a cell of two functions run again: the actor gets the new ones, each once", spawned("worker"), "new 10\n")
r = k.run("me = self()\na = spawn stale_only(me)\nprint receive()", path=doc)
check("a function only the saved document has is not the session's", (done(r)["ok"], out(r)), (False, ""))
k.run('function from_failed(parent)\n    send(parent, "declared")\nend function\nx = no_such_thing', path=doc)
check("a function declared in a cell that then failed can be spawned", spawned("from_failed"), "declared\n")
if done(k.run("load gsql"))["ok"]:
    k.run('function reader(parent)\n    send(parent, names.query()[0].name)\nend function', path=doc)
    check("an actor reaches a database and sql block earlier cells declared", spawned("reader"), "bolt\n")
check("the actor file is the kernel's own, outside the document's directory",
      [os.path.basename(d) for d in os.listdir(KTMP)][:1] and os.listdir(KTMP)[0].startswith("gbasic-kernel-"), True)

# ---- increment 3: vars --------------------------------------------------------
k2 = Kernel()
k2.run('x = 41\ns = "héllo"\nbig = repeat("ab", 500)\nm = {USD}3.50\nr = { a: 1, b: [1, 2] }\n'
       'function f()\n    return 1\nend function\nb = hex_decode("ff00")\nu = unknown')
r = k2.ask({"op": "vars"})
vs = {v["name"]: v for v in done(r).get("vars", [])}
check("vars lists the session's globals, not its functions", sorted(vs), ["b", "big", "m", "r", "s", "u", "x"])
check("each with the text print shows", (vs["x"]["text"], vs["s"]["text"], vs["r"]["text"]),
      ("41", "héllo", '{"a":1,"b":[1,2]}'))
check("each kind what type() answers in the same session",
      [vs[n]["kind"] for n in sorted(vs)], [out(k2.run(f"print type({n})")).strip() for n in sorted(vs)])
check("a long value cut at 200 bytes, saying so and its length",
      (len(vs["big"]["text"]), vs["big"].get("cut"), vs["big"].get("length")), (200, True, 1000))
check("bytes that are not UTF-8 sent as bytes", (vs["b"].get("bytes"), "text" in vs["b"]), ("/wA=", False))
# one ASCII byte first, so 200 bytes ends inside a two-byte character
k2.run('long = "a" + repeat("é", 150)')
v = {v["name"]: v for v in done(k2.ask({"op": "vars"}))["vars"]}["long"]
check("a cut never splits a character", (v["text"] == "a" + "é" * 99, v["length"]), (True, 301))
empty = Kernel()
check("vars of an empty session is an empty list", done(empty.ask({"op": "vars"})).get("vars"), [])
empty.close()
k2.close()

# ---- leaving -------------------------------------------------------------
r = k.run("exit(3)")
check("exit(n) is said in done, as no failure", (done(r)["ok"], done(r)["exit"]), (True, 3))
check("and the kernel leaves with n", k.close(), 3)
check("and the actor file is removed", os.listdir(KTMP), [])
check("no reply line was ever not JSON", k.broken, [])

k = Kernel()
check("shutdown", done(k.ask({"op": "shutdown"}))["ok"], True)
check("leaves with 0", k.close(), 0)
k = Kernel()
k.run("print 1")
check("end of input leaves with 0", k.close(), 0)
k = Kernel()
k.run('server quit( port: 0 )\n    get "/"( req )\n        exit(4)\n    end get\nend server')
port = out(k.run("h = web.serve(quit)\nprint h.port")).strip()
get(port)
m = k._next(lambda m: m.get("done") and m.get("id") is None, 20)
check("exit(n) in a handler between chunks is said with id null", ((m or {}).get("ok"), (m or {}).get("exit")),
      (True, 4))
check("and the kernel leaves with n", k.close(), 4)

print(f"checks: {checks}")
print(f"mismatches: {bad}")
