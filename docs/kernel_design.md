# `gbasic --kernel`: a live session as a protocol

Status: **increment 1 built 2026-11-29** (`src/kernel.c`, `tests/run_kernel.sh`).
Increments 2 and 3 are planned below. Asked for by gBASIC Studio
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

- **Interrupt is SIGINT** to the kernel's process, which ends the running
  chunk and keeps the scope, as Ctrl-C does at the prompt. An `interrupt` op
  is increment 2.
- **`spawn` is refused** in a chunk, as at a prompt with no session cache: an
  actor re-executes the program's file, and a kernel has none yet.
- **A `server` or timer** started by a chunk runs the event loop until it runs
  out of work, so the kernel is busy meanwhile. Increment 2 changes this.
- **Not on Windows yet** (`--kernel` says so).

## 3. Increment 2 (planned): interrupt and the event loop

- `{"op": "interrupt"}`, read by a thread while a chunk runs, sets the flag
  Ctrl-C sets. A chunk blocked inside a C call gets a short grace (as the
  profiler's signals do); if it does not come back, the reply says the session
  may be lost, rather than the kernel hanging.
- The request channel becomes one of the event loop's sources. Between
  chunks, servers serve, timers tick and `watch` delivers while the kernel
  waits; requests queue while a chunk runs.
- Re-declaring a running `server` restarts it with the new routes, and the
  reply says so (Matthew, 2026-11-29).

## 4. Increment 3 (planned): vars and restart

- `{"op": "vars"}`: the session's globals as JSON.
- Restart is a **fresh process**, not an in-place reset. Only a new process
  can promise that nothing survives, which is what "back to reproducible"
  means.
