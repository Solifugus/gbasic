# `gbasic --kernel`: a live session as a protocol

Status: **increments 1 and 2 built 2026-11-29** (`src/kernel.c`,
`tests/run_kernel.sh`). Increment 3 is planned below. Asked for by gBASIC Studio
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

- **`spawn` is refused** in a chunk, as at a prompt with no session cache: an
  actor re-executes the program's file, and a kernel has none yet.
- **`workers: N`** above 1 is a supervisor that never returns, in a kernel as
  in a script, so a chunk serving one stays busy.
- **Not on Windows yet** (`--kernel` says so).

## 3. Increment 2: interrupt and the event loop

Built 2026-11-29.

- **`{"op": "interrupt"}`** is read by a thread of its own, so it arrives
  while a chunk runs, and is answered by that thread rather than queued.
  - It sends SIGINT to the main thread, as Ctrl-C does, and again every
    100 ms for up to 2 seconds. A signal that lands while the chunk is still
    being parsed is not lost.
  - An interrupt is seen at a loop's next pass, at a block's start, and by
    `sleep` (since increment 2: Ctrl-C at the prompt ends a sleep too).
  - When the chunk stops, its own `done` (`ok: false`, diagnostic
    `interrupted`) is sent first, then the interrupt's
    `{"done": true, "ok": true, "interrupted": true}`.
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
- **Measured** by `tests/kernel/drive.py`, 65 checks:
  - each interrupt case, with the order of the two `done`s;
  - 300 interrupts sent on chunks' heels, each reply held to how its chunk
    really ended. The first routine gate found a reply claiming to have
    stopped a chunk that had ended by itself; the code before the fix gave
    74 to 91 such replies in 300;
  - a server answering between chunks, and while other chunks run;
  - both kinds of re-declaration, the old port refusing afterwards;
  - five timer ticks delivered between chunks;
  - `exit` from a handler.
- **Under valgrind** the suite runs with `--fair-sched=yes`. Valgrind runs
  one thread at a time, and by default a busy chunk kept the request thread
  from ever reading the `interrupt`: 2 runs in 3 lost it before the flag.

## 4. Increment 3 (planned): vars and restart

- `{"op": "vars"}`: the session's globals as JSON.
- Restart is a **fresh process**, not an in-place reset. Only a new process
  can promise that nothing survives, which is what "back to reproducible"
  means.
