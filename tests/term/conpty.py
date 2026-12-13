#!/usr/bin/env python3
"""A Windows pseudoconsole for tests/term/drive.py: what `pty` is on POSIX.
ctypes only, so nothing is installed.

A pseudoconsole has no settings to read from outside, so a second process of
this file, the HOLDER, runs inside it, as a shell would: it starts the
program, outlives it, and reads the console's modes when the driver asks over
a loopback socket. It shares no code with src/term_win.c, whose restoring it
is the oracle for.

usage: conpty.py --probe       exit 0 when a pseudoconsole can be driven here
       conpty.py --hold PORT   the holder (the driver starts it)"""
import ctypes as C
import ctypes.wintypes as W
import json
import msvcrt
import os
import secrets
import socket
import subprocess
import sys
import threading
import time

k = C.WinDLL("kernel32", use_last_error=True)
k.GetCurrentProcess.restype = W.HANDLE
for fn in ("CreateFileW", "CreateToolhelp32Snapshot", "OpenProcess"):
    getattr(k, fn).restype = W.HANDLE

ENABLE_PROCESSED_INPUT, ENABLE_LINE_INPUT, ENABLE_ECHO_INPUT = 1, 2, 4
CTRL_BREAK_EVENT = 1
EXIT_CONTROL_C = 0xC000013A      # what Windows gives a program a control event ended
# not COMSPEC alone: an MSYS2 login shell does not pass it on
CMD = (os.environ.get("COMSPEC") or os.environ.get("SystemRoot", r"C:\Windows") + r"\System32\cmd.exe").replace("/", "\\")


def fail(what):
    raise OSError("%s: %s" % (what, C.WinError(C.get_last_error())))


# ---------------------------------------------------------------- the holder

def hold(port):
    s = socket.create_connection(("127.0.0.1", port))
    f = s.makefile("rw", encoding="utf-8", newline="\n")
    f.write(os.environ["CONPTY_TOKEN"] + "\n")
    f.flush()
    spec = json.loads(f.readline())

    def console(name):
        h = k.CreateFileW(name, 0xC0000000, 3, None, 3, 0, None)
        return W.HANDLE(h)
    con_in, con_out = console("CONIN$"), console("CONOUT$")

    def modes():
        a, b = W.DWORD(), W.DWORD()
        if not k.GetConsoleMode(con_in, C.byref(a)) or not k.GetConsoleMode(con_out, C.byref(b)):
            fail("GetConsoleMode")
        return [a.value, b.value, k.GetConsoleCP(), k.GetConsoleOutputCP()]

    # Ctrl-C reaches every program in the console. This one outlives it, as a
    # shell does, by a HANDLER: "ignore Ctrl-C" is inherited, and the suite's
    # own parent may have set it, which made the program deaf to it.
    handler = C.WINFUNCTYPE(W.BOOL, W.DWORD)(lambda e: e in (0, 1))
    k.SetConsoleCtrlHandler(None, False)
    k.SetConsoleCtrlHandler(handler, True)

    child = None
    for line in f:
        ask = json.loads(line)
        if ask == "modes":
            answer = modes()
        elif ask == "start":
            fds = [msvcrt.open_osfhandle(console(n).value, os.O_RDWR | os.O_BINARY) for n in ("CONIN$", "CONOUT$")]
            err = open(spec["err"], "wb") if spec["err"] else fds[1]
            child = subprocess.Popen(spec["argv"], env=spec["env"], stdin=fds[0], stdout=fds[1], stderr=err)
            for fd in fds:
                os.close(fd)
            answer = child.pid
        elif ask == "poll":
            answer = child.poll()
        elif ask == "break":
            answer = k.GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, 0)
        else:
            break
        f.write(json.dumps(answer) + "\n")
        f.flush()
    if child and child.poll() is None:
        child.kill()


# ---------------------------------------------------------------- the driver's side

class StartupInfo(C.Structure):
    _fields_ = [("cb", W.DWORD), ("r1", W.LPWSTR), ("desktop", W.LPWSTR), ("title", W.LPWSTR),
                ("x", W.DWORD), ("y", W.DWORD), ("cx", W.DWORD), ("cy", W.DWORD),
                ("ccx", W.DWORD), ("ccy", W.DWORD), ("fill", W.DWORD), ("flags", W.DWORD),
                ("show", W.WORD), ("cb2", W.WORD), ("r2", C.c_void_p),
                ("stdin", W.HANDLE), ("stdout", W.HANDLE), ("stderr", W.HANDLE),
                ("attributes", C.c_void_p)]


class ProcessInfo(C.Structure):
    _fields_ = [("process", W.HANDLE), ("thread", W.HANDLE), ("pid", W.DWORD), ("tid", W.DWORD)]


def coord(cols, rows):
    return W.DWORD((rows << 16) | cols)      # a COORD, passed by value


class Console:
    """One program in a pseudoconsole. `feed(bytes)` is given what it writes,
    on a thread."""

    def __init__(self, argv, env, cols, rows, err, feed):
        self.hpc = None
        in_r, self.in_w, self.out_r, out_w = W.HANDLE(), W.HANDLE(), W.HANDLE(), W.HANDLE()
        if not k.CreatePipe(C.byref(in_r), C.byref(self.in_w), None, 0) or \
           not k.CreatePipe(C.byref(self.out_r), C.byref(out_w), None, 0):
            fail("CreatePipe")
        hpc = C.c_void_p()
        hr = k.CreatePseudoConsole(coord(cols, rows), in_r, out_w, 0, C.byref(hpc))
        if hr != 0:
            raise OSError("CreatePseudoConsole: 0x%08x" % (hr & 0xFFFFFFFF))
        k.CloseHandle(in_r)
        k.CloseHandle(out_w)
        self.hpc = hpc
        self.feed = feed
        self.seen = b""
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

        server = socket.create_server(("127.0.0.1", 0))
        server.settimeout(60)
        token = secrets.token_hex(16)
        self._start([sys.executable, "-X", "utf8", os.path.abspath(__file__), "--hold",
                     str(server.getsockname()[1])], token)
        self.sock, _ = server.accept()
        server.close()
        self.f = self.sock.makefile("rw", encoding="utf-8", newline="\n")
        if self.f.readline().strip() != token:
            raise OSError("the holder did not answer")
        self.f.write(json.dumps({"argv": argv, "env": env, "err": err}) + "\n")
        self.before = self.ask("modes")
        self.pid = self.ask("start")

    def _start(self, argv, token):
        size = C.c_size_t()
        k.InitializeProcThreadAttributeList(None, 1, 0, C.byref(size))
        self.attributes = C.create_string_buffer(size.value)
        if not k.InitializeProcThreadAttributeList(self.attributes, 1, 0, C.byref(size)) or \
           not k.UpdateProcThreadAttribute(self.attributes, 0, C.c_size_t(0x20016), self.hpc,
                                           C.c_size_t(C.sizeof(C.c_void_p)), None, None):
            fail("the pseudoconsole attribute")
        si, pi = StartupInfo(), ProcessInfo()
        si.cb = C.sizeof(si)
        si.flags = 0x100        # standard handles given, as none: or this process's own are used
        si.attributes = C.cast(self.attributes, C.c_void_p)
        e = dict(os.environ, CONPTY_TOKEN=token)
        block = C.create_unicode_buffer("".join("%s=%s\0" % kv for kv in sorted(e.items())) + "\0")
        if not k.CreateProcessW(None, C.create_unicode_buffer(subprocess.list2cmdline(argv)), None, None,
                                False, 0x80000 | 0x400, block, None, C.byref(si), C.byref(pi)):
            fail("CreateProcess")
        k.CloseHandle(pi.thread)
        self.holder = W.HANDLE(pi.process)

    def _read(self):
        buf = C.create_string_buffer(65536)
        n = W.DWORD()
        answered = False
        while k.ReadFile(self.out_r, buf, 65536, C.byref(n), None) and n.value:
            data = buf.raw[:n.value]
            if not answered:
                # the pseudoconsole asks its terminal what it is, and holds
                # everything up until it is told or gives up
                self.seen += data
                if b"\x1b[c" in self.seen:
                    answered = True
                    self.write(b"\x1b[?61;4;6;7;14;21;22;23;24;28;32;42c")
            self.feed(data)

    def ask(self, what):
        self.f.write(json.dumps(what) + "\n")
        self.f.flush()
        return json.loads(self.f.readline())

    def write(self, data):
        n = W.DWORD()
        if not k.WriteFile(self.in_w, data, len(data), C.byref(n), None):
            fail("WriteFile")

    def resize(self, cols, rows):
        hr = k.ResizePseudoConsole(self.hpc, coord(cols, rows))
        if hr != 0:
            raise OSError("ResizePseudoConsole: 0x%08x" % (hr & 0xFFFFFFFF))

    def hang_up(self):
        """The window closed: every program in it is told, then ended."""
        if self.hpc:
            k.ClosePseudoConsole(self.hpc)
            self.hpc = None

    def close(self):
        try:
            self.f.write('"quit"\n')
            self.f.flush()
        except (OSError, ValueError):
            pass
        k.WaitForSingleObject(self.holder, 5000)
        self.hang_up()
        self.reader.join(5)
        for h in (self.in_w, self.out_r, self.holder):
            k.CloseHandle(h)
        self.sock.close()


class ProcessEntry(C.Structure):
    _fields_ = [("size", W.DWORD), ("usage", W.DWORD), ("pid", W.DWORD), ("heap", C.c_void_p),
                ("module", W.DWORD), ("threads", W.DWORD), ("parent", W.DWORD), ("pri", W.LONG),
                ("flags", W.DWORD), ("exe", W.WCHAR * 260)]


def children(pid):
    """The processes `pid` started that are still there."""
    snap = W.HANDLE(k.CreateToolhelp32Snapshot(2, 0))
    e = ProcessEntry()
    e.size = C.sizeof(e)
    out = []
    more = k.Process32FirstW(snap, C.byref(e))
    while more:
        if e.parent == pid:
            out.append(e.pid)
        more = k.Process32NextW(snap, C.byref(e))
    k.CloseHandle(snap)
    return out


def open_process(pid):
    """Held, so that the pid cannot be given to another process meanwhile."""
    return W.HANDLE(k.OpenProcess(0x00100000 | 0x1000, False, pid))


def ended_within(process, seconds):
    return k.WaitForSingleObject(process, int(seconds * 1000)) == 0


def probe():
    out = []
    c = Console([CMD, "/c", "echo driven"], dict(os.environ), 80, 24, None, out.append)
    end = time.time() + 20
    while time.time() < end and b"driven" not in b"".join(out):
        time.sleep(0.02)
    c.close()
    return 0 if b"driven" in b"".join(out) else 1


if __name__ == "__main__":
    if sys.argv[1] == "--hold":
        hold(int(sys.argv[2]))
    else:
        sys.exit(probe())
