# `gbasic --kernel`: a live session as a protocol

Status: **increments 1-3 built 2026-11-29** (`src/kernel.c`,
`tests/run_kernel.sh`). Restart needs no request of its own (§4.3). Asked for by gBASIC Studio
(`~/development/gbasic-studio/docs/gbasic_asks_live_session.md`) for its
**live** mode beside replay. Matthew agreed to the design and the order the same
day.

## 1. What it is

The prompt's session (`gb_session_open/run/close`: one scope, declarations
replaced when typed again, Ctrl-C keeping the scope) with a machine at the
other end. It reads newline-delimited JSON requests on stdin and writes
replies on stdout, so a notebook can run one section against the state the
sections above it left, and not replay them.

```
-> {"id": 7, "op": "run", "code": "rows = load_all()\nprint count(rows)", "line": 41, "path": "report.bas"}
<- {"id": 7, "stream": "out", "text": "1200\n"}
<- {"id": 7, "done": true, "ok": true}
```

## 2. Increment 1: the protocol

- **The ready line** comes first: `{"kernel": "gbasic", "version": "0.12.0", "protocol": 1}`.
- **`run`**: `code` (text, required), `line` (the document line the chunk
  starts on, default 1), `path` (the document, default `<kernel>`), `id` (any
  JSON number or string, sent back as written).
  - The replies are the chunk's output, its diagnostics, and one `done`.
  - A chunk that is not a statement but parses as an expression is
    **answered**, as at the prompt (`x * 2` prints its value). A chunk of
    several statements is not answered.
  - `ok` is false when the chunk raised, stopped or failed to parse.
  - `exit(n)` answers `{"done": true, "ok": true, "exit": n}`, and the kernel
    then leaves with `n`.
- **`shutdown`**, or the end of stdin, closes the session and leaves with 0.
- **Output**: `{"id", "stream": "out"|"err", "text"}`, or `"bytes"` (base64)
  for anything that is not UTF-8, never repaired. A character cut by a pipe
  read is held for the next read rather than sent split.
- **Diagnostics**: `{"id", "diagnostic": {...}}`, each in the
  `--json-diagnostics` form. Parse and runtime diagnostics are given at the
  document's line and path.
- **Refusals**: a line that is no request, an unknown op, or `run` without
  code is answered `{"done": true, "ok": false, "error": "..."}` naming what
  is wrong. The id is `null` when none could be read.
- **Order**: requests are answered in the order they arrive, each `run` after
  the one before has finished. The exception is `interrupt` (§3).

### 2.1 What makes it trustworthy

- **The program's own output never touches the protocol.** Before anything
  runs, the kernel keeps copies of fd 0 and fd 1 for itself. fd 1 and fd 2
  become pipes it reads and frames, and fd 0 becomes `/dev/null`. So `print`,
  `print to error`, a child the program starts with inherited output, and
  `input()` can neither corrupt nor consume a protocol line. Every reply line
  is one JSON value.
- **A chunk's output is all sent before its `done`.** Each reader thread reads
  exactly what its pipe holds, and sends it, under one lock. After the chunk,
  the main thread flushes and waits under that lock until both pipes are
  empty.
- **Measured** by `tests/kernel/drive.py`:
  - 20,000 lines, past a pipe's 64 KB, all before `done` and in order;
  - text that looks like a reply framed as output;
  - a child's inherited output framed;
  - `a\377b` sent as the bytes it is;
  - SIGINT stopping a busy chunk and keeping the scope.
- **One limit:** output from a child that outlives its chunk is tagged with
  whichever request is running when it arrives, or `null`.

### 2.2 For now

- **`workers: N`** above 1 is a supervisor that never returns, in a kernel as
  in a script, so a chunk serving one stays busy.
- **Not on Windows yet** (`--kernel` says so).

## 3. Increment 2: interrupt and the event loop

Built 2026-11-29.

- **`{"op": "interrupt"}`** is read by a thread of its own, so it arrives
  while a chunk runs, and is answered by that thread rather than queued.
  - It sets the flag Ctrl-C sets, and wakes the main thread with SIGUSR2,
    whose handler does nothing, so a `sleep` or a poll returns and sees the
    flag. It asks again every 100 ms for up to 2 seconds, so one that lands
    while the chunk is still being parsed is not lost.
  - The flag is set only while the chunk it is for still runs (under the
    lock that marks a chunk ended), and the next chunk clears any left over.
    The first version sent SIGINT, whose handler set the flag, so a SIGINT
    delivered late could have stopped the next chunk. That was suspected,
    not seen. Changing it alone left the failures below (6 in 18).
  - What a reply reports is its chunk's own outcome, kept by the chunk's
    ordinal. Read from the running chunk's flag instead, the next chunk
    could clear it before the reply was made, and a stopped chunk was
    reported as not stopped: six runs at once failed 6 times in 18, and
    none in 18 after.
  - An interrupt is seen at a loop's next pass, at a block's start, and by
    `sleep` (since increment 2: Ctrl-C at the prompt ends a sleep too).
  - When the chunk stops, its own `done` (`ok: false`, diagnostic
    `interrupted`) is sent first, then the interrupt's
    `{"done": true, "ok": true, "interrupted": true, "stopped": <its id>}`.
  - The interrupt stops the chunk running when it is **read**. Requests
    queue, so a notebook that sends `run` and then `interrupt` without
    waiting can stop an earlier chunk that is still running. `stopped` says
    which one.
  - When it does not stop within the grace, it is inside a call that does
    not look for an interrupt: a child waited for, or a read that blocks. The
    reply is `ok: false, "interrupted": false` with an `error` saying so,
    sent before the chunk's `done`, and the kernel does not hang. The
    interrupt stays asked for, so the chunk stops at its next loop pass or
    block once the call returns, or runs to its end if there is none.
  - With nothing running, the reply is `ok: true, "interrupted": false`.
  - SIGINT to the kernel's process still works as before.
- **The event loop runs between chunks.** A chunk that starts a server or a
  timer ends at its end. While the kernel waits for the next request, the
  servers serve, timers tick and watches deliver, with the request channel
  (a wake pipe the request thread writes) as one more descriptor in the
  loop's poll. Requests queue while a chunk runs.
  - Output and diagnostics from a handler or watch between chunks belong to
    no request, so they carry `"id": null`.
  - `exit(n)` in a handler is said as `{"id": null, "done": true, "ok": true,
    "exit": n}`, and the kernel leaves with `n`.
- **A `server` declared again while it serves restarts** (Matthew,
  2026-11-29), and the reply carries note 2128 saying how.
  - With the head's options the same value, the new routes and hooks are put
    in place on the same listener, so the port a browser holds stays good,
    `port: 0` included.
  - With other options, the old listener is closed and the declaration is
    served as `web.serve` serves it, and the note names both ports.
  - This holds at the prompt too, where a server is reached again after a
    Ctrl-C.
- **Measured** by `tests/kernel/drive.py` (65 checks at increment 2):
  - each interrupt case, with the order of the two `done`s;
  - 300 interrupts sent on chunks' heels, none waited for: the chunks each
    reply names as `stopped` must be exactly the chunks that ended
    interrupted. The first routine gate found a reply claiming to have
    stopped a chunk that had ended by itself; the code before that fix gave
    74 to 91 such replies in 300. Later, six runs at once failed it: the
    check assumed an interrupt stops the chunk sent just before it, when it
    can stop an earlier one (`stopped` was added for that), and the outcome
    race above;
  - a server answering between chunks, and while other chunks run;
  - both kinds of re-declaration, the old port refusing afterwards;
  - five timer ticks delivered between chunks;
  - `exit` from a handler.
- **Under valgrind** the suite runs with `--fair-sched=yes`. Valgrind runs
  one thread at a time, and by default a busy chunk kept the request thread
  from ever reading the `interrupt`: 2 runs in 3 lost it before the flag.

## 4. Increment 3: spawn, vars and restart

### 4.1 `spawn` from a cell (built 2026-11-29)

Matthew folded this into increment 3 the same day.

- **What was wrong.** A spawned actor is a fresh interpreter that re-reads
  the program's source file, registers its declarations and calls the
  function. It runs none of the file's statements. Increment 1 left actors
  on the chunk's `path`. When that path was the notebook's real document, an
  actor re-read the document **as last saved**, not what the session ran,
  and nothing said so. The control run of the new checks against that code
  got `STALE: the document as saved`.
- **The kernel keeps the file instead**, and points actors at it from the
  start:
  - The latest text of every top-level declaration (function, shape,
    modifier, window, server, database, sql block, library), by kind and
    name. A cell run again replaces what it declared, so a child never
    meets a function twice. A cell that failed still declared what it
    held, since declarations are registered before its first statement.
  - The libraries the session loaded, from the session's own table
    (`gb_session_loads_source`), each as `load NAME from "PATH"` by its
    resolved path, since the file is not beside the document. The native
    modules a `load` switches on (`gsql`, `pg`, `net`...) are included. A
    `load` that failed is not in the table, so it is not in the file.
  - The file is 0600, in a 0700 directory of its own under `TMPDIR`, written
    after every chunk through a temporary and a rename, and removed when
    the kernel ends. If no directory can be made, actors are pointed at a
    path no child can open, so `spawn` refuses rather than reading the
    document.
- **One limit:** an error inside an actor names the kernel's file and its
  line, not the notebook's.
- **A relative database file** resolves against the working directory, which
  an actor inherits, so it opens the same database.

### 4.2 `vars` (built 2026-11-29)

`{"op": "vars"}` is answered with a `done` carrying `"vars"`: each global as
`{"name", "kind", "text"}`.
- `kind` is what `type()` answers (`number`, `string`, `money`, `record`...).
- `text` is what `print` shows, cut at 200 bytes at a whole character, with
  `"cut": true, "length": N` when cut, so a million-row frame is not a
  megabyte of reply.
- Text that is not UTF-8 is sent as `"bytes"` (base64) instead.
- Functions are not variables and are not listed.

### 4.3 Restart: `shutdown`, then a fresh launch

Restart is a **fresh process**, not an in-place reset. Only a new process
can promise that nothing survives, which is what "back to reproducible"
means. Re-executing in place would keep the pid and the pipes, but it would
also keep the working directory (a program can change it), the children the
session started, and any descriptor opened without close-on-exec. So the
notebook starts the new kernel.

That makes restart `shutdown` (or ending the process) followed by a fresh
launch, with new pipes. Studio launches the kernel itself with
`process.start` and said so (2026-11-29), so it needs no `restart` request.
None was added: a request that only did what `shutdown` does would be one
more thing to remember.

## 5. On Windows (2026-12-11)

`--kernel` printed "not available on Windows yet" and returned 2. Everything
above is portable — JSON lines in and out, the session, the declarations, the
framing, the interrupt's bookkeeping — so what had to be written twice is
four mechanisms, each in a shim at the top of `src/kernel.c` with the POSIX
form beside it.

**Asking a pipe what it holds, and waiting on one.** `ioctl(FIONREAD)` and
`poll` are POSIX's; `PeekNamedPipe` answers the first, and the wait is a peek
and a 1 ms nap — the shape `output_drain` has had since it was written. A
broken pipe is the writer gone, which is that reader's end, and
`PeekNamedPipe` says so.

**The wake channel is a SOCKET PAIR, and that is the one decision that shaped
the port.** Between chunks the kernel serves the event loop and must be woken
when a request arrives, so it hands the loop a descriptor to watch. The loop
waits in `poll`, which on Windows is `WSAPoll` and **takes sockets only** — a
pipe handed to it is simply not polled. `src/modules/net.c` met the same wall
for the resolver's wake and answered it with a connected loopback TCP pair,
the listener alive only for the instant it takes to connect and the accepted
peer checked to BE the socket it connected; the kernel uses the same shape,
and uses it on both platforms so that the thing the loop waits on is one
thing with one behaviour. The stdout/stderr capture pipes stay pipes: only the
reader threads wait on those.

**A stream that collects bytes in memory**, for `gb_diag_write_json`, which
writes to a `FILE *`. `open_memstream` is POSIX's; `tmpfile()` is what the C
standard leaves, and a diagnostic is a few hundred bytes written once.

**A child's inherited output.** `dup2` moves a C-runtime descriptor; a child
inherits the process's STD HANDLES, which is a different thing `dup2` does not
touch. Without `SetStdHandle` after each `dup2`, a program that started a
child would hand it the kernel's own stdout — the protocol's stream — and the
child's first line would corrupt a reply, which is the one thing this file
promises cannot happen.

The actor file now uses `gb_make_temp_dir` and `gb_rename_replace` rather than
`mkdtemp` and `rename`: Windows has no `mkdtemp`, its `rename` refuses a name
that exists, and the directory is private on both platforms (0700, or an
owner-only DACL). It is written with `GB_O_BINARY`, since it is gBASIC source
a child reads and its bytes are its own.

It **names the directory from `TMPDIR` itself** rather than letting the
platform choose, and that is a correction to this very change: the platform's
own choice on Windows is `GetTempPathW`, which reads TMP and TEMP and NOT
TMPDIR, so passing NULL put the actor directory somewhere the caller had not
asked for and run_kernel's check that the file is the kernel's own found an
empty directory (measured on the win11 VM the next day, 2026-12-12). Naming it
keeps the behaviour this function always had on POSIX and gives Windows the
same one, without touching what `temp_dir()` means for a program.

**What is NOT the same, and is the one open question.** On POSIX the interrupt
sets the session's flag and then sends `SIGUSR2`, whose only job is to make a
call that is *sleeping* return early so the flag is seen at once. Windows has
no such signal, and no way to make a blocked C-runtime or Winsock call in
another thread return. The flag is still set, so a chunk that is RUNNING stops
at its next statement exactly as on POSIX, and the `interrupt` reply reports
what actually happened either way because it waits on the chunk's own
bookkeeping rather than on the signal; a chunk sitting in `sleep(10)` stops
when the sleep ends instead of at once.

**Ctrl-Break is the interrupt there** (Matthew's ruling, 2026-12-12: "CTRL-BREAK
on windows sounds fine"). There is no SIGINT to send from outside: the Windows
C runtime raises SIGINT for a console Ctrl-C, so a person pressing it is
served, but `CTRL_C_EVENT` reaches every process sharing a console — a test
driver included — while `CTRL_BREAK_EVENT` can be sent to ONE process group and
arrives as SIGBREAK.

**The kernel claims SIGBREAK as each chunk starts, not once at start-up**, and
that is the whole subtlety of the ruling. SIGBREAK has another owner: a
`server` block installs `webserver_term_handler` on it for the drain,
CTRL_BREAK being `process.stop`'s polite form, and `gb_on_signal` holds ONE
handler per signal. Installed once, a cell that started a server would take the
key away from every later cell, SILENTLY. Claimed per chunk, the running chunk
always owns it; between chunks the last installer does, which is the server's
drain if a cell started one — and between chunks a server is the only thing
running, so that is the right owner. The `interrupt` request is unaffected
either way, and is what a notebook actually uses.

run_kernel's driver sends each platform's own signal — SIGINT on POSIX,
CTRL_BREAK_EVENT on Windows, where it launches the kernel with
`CREATE_NEW_PROCESS_GROUP` so the event reaches the kernel alone — so the same
behaviour is measured on both rather than skipped on one.

`tests/run_platform.sh` syntax-checks `src/kernel.c` against real `windows.h`
with the cross-compiler, as it has long done for `src/platform_win32.c` and
for the same reason: the Windows half is in no build on a Linux machine, so
without that tier it would rot until somebody tried the port.
