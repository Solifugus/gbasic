# ERRORS — gBASIC diagnostic & runtime-error catalog

gBASIC has **two** code systems. Do not confuse them:

1. **Diagnostic kind** (`gb_diag_code`, `include/diagnostics.h`) — the *frozen*,
   machine-readable classification of a diagnostic (lexer / parse / runtime). This
   is what `--json-diagnostics` and the `gbasic-lsp` language server emit as
   `"code"`. Values are append-only, never renumbered.
2. **Runtime `error.code` / `error.source`** — what a running gBASIC program reads
   from the `error` object after a raise. `error.code` is coarse (most runtime
   errors share `1003`); **`error.source` is the real discriminator.**

The two are linked: a runtime error is reported as diagnostic kind
`GB_DIAG_RUNTIME_ERROR` with the language-level `error.code` carried in the
diagnostic's `subcode` field.

## 1. Diagnostic kind (`gb_diag_code`)

Emitted as the `"code"` string by `--json-diagnostics` and the LSP
(`gb_diag_code_str`). Frozen numeric identities:

| Numeric | Mnemonic | CLI "kind" printed |
|---|---|---|
| 1000 | `GB_DIAG_LEX_ERROR` | `syntax error` (a character that starts nothing, message-less) |
| 1001 | `GB_DIAG_LEX_DETAIL` | `syntax error` (unterminated string, `?`, `$19.99`, …) |
| 2000 | `GB_DIAG_PARSE_ERROR` | `syntax error` |
| 2001 | `GB_DIAG_STRING_LITERAL` | `syntax error` (string-literal / `\u{}` decode) |
| 2002-2004 | `GB_DIAG_SERVER_BLOCK`, `_WINDOW_BLOCK`, `_GSQL_BLOCK` | `syntax error` (a block's load-time check) |
| 3000 | `GB_DIAG_RUNTIME_ERROR` | `runtime error` (evaluator) |

Every code below 3000 prints `syntax error`: the file is written wrong and
nothing ran. Until 2026-11-20 they printed `lexer error`, `parse error`, or
(for a lexer error with a message) `runtime error`. The printed line drops the
parser's own leading `syntax error, ` from the message; the JSON `message`
keeps it.

### JSON / LSP diagnostic shape

`gbasic --json-diagnostics FILE` writes one JSON object per diagnostic to stderr
(`gb_diag_write_json`):

```json
{"severity":"error","code":"GB_DIAG_RUNTIME_ERROR","subcode":1003,
 "path":"prog.bas","start":{"line":1,"column":1},"end":{"line":1,"column":1},
 "message":"..."}
```

Positions are **1-based byte** offsets, inclusive-start / exclusive-end (see
`include/diagnostics.h` and the reference's Errors section). `subcode` is the
runtime `error.code` below (0 for non-runtime diagnostics).

**A `fix`, where the rewrite is certain** (2026-11-26). A diagnostic may end
with one more field:

```json
{"severity":"error","code":"GB_DIAG_PARSE_ERROR","subcode":0,"path":"prog.bas",
 "start":{"line":2,"column":14},"end":{"line":2,"column":17},
 "message":"'mod' is not an operator in gBASIC; the remainder is mod(a, b)",
 "fix":{"start":{"line":2,"column":14},"end":{"line":2,"column":21},"text":"mod(i, 7)"}}
```

Replace the bytes from `fix.start` to `fix.end` (the same units as the
diagnostic's own span) with `fix.text`, and that diagnostic's cause is gone.
It is offered only where the rewrite cannot change what the author meant, so a
tool may apply it unread; the field is absent everywhere else, and a message
may say more than its fix does. Offered today for `<>` (`!=`), `elseif`,
`elsif` and `elif` (`else if`), `endif` (`end if`), a leading `let` (removed),
`rem` (`'`), a lock naming another language's type (`x:int` -> `x:number`),
a builtin written as a statement (`sleep 1` -> `sleep(1)`), an alias written
before the path (`load x as y from "f"` -> `load x from "f" as y`), and
`a mod b` -> `mod(a, b)` when both operands are a name or a number and what
stands either side binds looser than QBasic's MOD (not `a * b mod 7`, which
QBasic reads as `(a*b) MOD 7`; not `-a mod 7`; not `a mod f(x)`).
`tests/run_json_diagnostics.sh` applies each fix from the printed numbers
alone and runs the result.

Two invariants a tool can rely on, both true only since 0.1.0-rc7:

- **Every diagnostic goes through the sink.** Under `--json-diagnostics` the
  stream is JSON objects and nothing else. Until rc7 an unmappable token —
  `dim x`, or a byte the lexer could not read — printed a bare line straight to
  stderr, in the middle of that stream.
- **A reported diagnostic means a nonzero exit.** A parse whose lexer reported an
  error fails even where the grammar would have accepted the truncated prefix.
  Until rc7 a top-level file could report an error, run the statements before it,
  drop everything after it, and exit 0.

## 2. Runtime `error.code` / `error.source`

After a raise, a program reads `error` (truthy), `error.message`, `error.line`,
`error.column`, `error.code`, and `error.source`. The codes:

| `error.code` | Meaning | Typical `error.source` values |
|---|---|---|
| 1001 | Undefined variable | `undefined variable` |
| 1002 | Division by zero | `division` |
| 1003 | **Generic invalid operation / bad argument** (the catch-all) | see the domain list below |
| 1004 | I/O-style operation failure | `file operation`, `path operation`, `actor`, `net` (with `error.details.code`: `refused`, `timeout`, `reset`, `closed`, ...) |
| 1005 | Watcher cascade cap exceeded | `watcher` |
| 1006 | `reflect` module error (a bad argument to a `reflect.` verb) | `reflect` |
| 1007 | Regex error: a pattern that does not compile (named at its character), an unknown flag, a pattern or flags that are not text, a match that ran past PCRE2's limit | `regex` |
| 2000 | Explicit `error "…"` statement | `explicit error` |
| 2001 | PostgreSQL module error | `postgres` |
| 2002 | SQLite module error | `sqlite` |
| 2003 | ODBC module error | `odbc` |
| 5001 | XML module not loaded / XML error | `xml` |
| 5301 | `term` module error: no terminal (`term.open` names why), not open, a control character in `term.put`, a bad style | `term` |
| 6001 | GObject-Introspection (`gi`) error | `gi` |

Because `1003` covers most runtime errors, **branch on `error.source`, not
`error.code`.** The `error.source` domains seen with `1003` today:

`invalid function call`, `invalid argument type`, `invalid argument`,
`invalid conversion`, `assignment`, `comparison`, `arithmetic`, `indexing`,
`field access`, `invalid control flow`, `invalid operation`, `modifier`,
`serialization`, `source generation`, `datetime`, `clock`, `money`, `random`,
`password_hash`, `system error`, `use`, `program`, `this`, `unknown`, `gui`,
`lock`, `shape` (a shape's field written that it does not declare, a field
written with a value its kind refuses, a shape declared twice or inside a
function or a library; docs/shapes_design.md).

## 3. `on error` is frame-scoped (PLAT-ERR, 2026-08-23)

Full design and rationale: `docs/error_model_design.md`. Proven by
`tests/run_error_model.sh` (17 cases) and `examples/on_error_goto_next_test.bas`.

`on error` governs **the frame that executed it** — one function invocation, or
the top level — and nothing else. A function starts in the default state
whatever its caller set, and the setting dies with the frame.

- `on error stop` (default) — propagate. The raise unwinds to the nearest
  ancestor frame with a handler; reaching the top unhandled is fatal, nonzero
  exit, one line on stderr.
- `on error goto next` — absorb: abandon the statement, mark the error
  **pending**, continue at the next statement of the same list.
- `on error goto <label>` — absorb: **disarm** the frame and jump. The jump is
  the acknowledgment, so bare `error` is false inside the handler (while
  `error.message` still reads), and rules 1–2 below do not apply.

### The consequence that matters

**A function can now catch a raise and return a clean fallback.** This is the
exact case the old process-global `resume next` could not do — the caller's
statement was abandoned by a generation check no matter what the callee
returned, and `error.clear()` did not rescue it. Absorption now restores the
generation to the absorbing frame's entry value, which is what makes the raise
invisible to outer frames.

So the old **pre-validate doctrine is retired**: stdlib functions may raise
freely, because callers can afford it. `try_decode` remains as a convenience
(and because a scanner reports *where* the JSON is malformed), not as the only
way to survive bad input.

### Two anti-silence rules

1. **One pending error at a time.** A raise while an unacknowledged error is
   pending is not absorbed — it escapes the frame as if unhandled.
2. **Pending errors do not survive the frame.** Returning, or ending the
   program, with an unacknowledged error re-raises at the call site.

Together: no raise can vanish. Forgetting a check produces noise, never
silence — the inversion of the VB6 failure mode.

### Reading and raising

Bare `error` **acknowledges** and yields the error object (truthy) once per
raise, `false` after; `error.field` reads without acknowledging, which is why
`error.message` works inside the block. Only bare `error` clears the flag —
reading `error.source` alone leaves it pending, and the next raise then escapes
under rule 1.

`error <record>` raises structurally (`message` required; extra fields become
`error.details`), and since a snapshot carries `message`, `error e` re-raises
one — preserving the original `trace` and location. `error.trace` is an array of
`{name, path, line, column}`, innermost first.

## 3b. The warning channel (PLAT-WARN, 2026-08-23)

Design: `docs/warning_model_design.md`; proof: `tests/run_warning_model.sh`.

A second, independent channel for advice. Same shape as errors —
`on warning print|ignore|goto next|stop`, read with bare `warning` (claims) and
`warning.field` (does not) — with two deliberate differences:

- **Rules 1 and 2 do not apply.** An unacknowledged warning dies with its
  frame. Warnings are advisory; advice that must be acknowledged is not advice.
  The pending flag is SEPARATE from the error's for exactly this reason.
- **Mode lookup is dynamic**, outward to the nearest explicit setting, unlike
  frame-local error mode. A failure is the callee's business; the noise budget
  is the caller's.

`on warning stop` escalates at the warning's own site; from then on it is an
error, and `error.severity` reads `"warning"`.

`warning` is a **soft name** — resolved only when no variable of that name is in
scope — so it is not a reserved word and `r.warning` still parses.

### Warning codes

| code | meaning | `source` |
|---|---|---|
| 2100 | explicit `warning(...)` from a program or library | `explicit warning` |
| 2101 | a discarded return value | `unused-result` |
| 2102 | a function or modifier shadows another, or a built-in | `override` |
| 2103 | more than one library matched a name; the extra was ignored | `library-match` |
| 2104 | an assignment created a local shadowing an outer name that was read | `shadow` |
| 2105 | `http.wait` or `receive()` blocks the event loop | `http` |
| 2106 | a top-level statement beside a `program` block never runs | `dead code` |
| 2107 | a write to a `for each` element that nothing reads afterwards | `discarded write` |
| 2108 | a timer is live and nothing watches `timer.ticks` | `timer` |
| 2109 | an unknown escape in a MODIFIER string literal was kept as its two characters | `escape` |
| 2110 | an indefinite `receive()` in a watcher body that fired at REGISTRATION, with nothing left to send | `actor` |
| 2111 | an aggregate SKIPPED one or more absent values, or found every value absent | `absence` |
| 2112 | a sum, difference or product of two EXACT integers left the range the runtime holds exactly, so the answer degraded to an approximation | `exactness` |
| 2114 | `chmod` could not express every bit of the mode on this platform; the owner write bit was applied and the rest was not (Windows has one of the twelve) | `file operation` |
| 2115 | a `source` widget asked for a syntax definition that is not installed, or this build has no KSyntaxHighlighting, so the editor works as a PLAIN one -- a warning rather than a raise because an absent definition still formats every line with the theme's normal text, so there is nothing on screen to notice | `highlighting` |
| 2116 | an `icon:` named something this machine's icon theme does not have, so the part carries no picture -- a warning rather than a raise because it is a fact about the MACHINE: measured, a headless machine has no icon theme at all, so refusing would break `icon: "document-save"` on exactly the machines the release targets. A path that is not there and a misspelled `SP_` name are REFUSED instead, both being facts we can check. Ask `ui.has_icon(win, part)` whether one arrived | `icon` |
| 2117 | a window handler has RE-ENTERED ITSELF 16 deep and was not called again, which breaks a loop rather than reporting one: a handler that changes what it is watching calls itself, and a selection handler that calls `ui.refresh` is the usual way in -- every round genuinely alters the selection, so it is a feedback loop in the PROGRAM and not a Qt fault. MEASURED: across every Qt fixture, example and recipe in the tree the deepest legitimate nesting is TWO, so 16 is eight times the real maximum. A warning rather than a raise because it runs inside a Qt call with Qt's own frames in between and there is nothing to unwind into -- the position §0.25 takes for a cell callback | `handler recursion` |
| 2118 | a schema change left a G-SQL VIEW unable to run, or changed its columns. Reported at the statement that made the change and never blocking it, so a table can be dropped and rebuilt under its views (docs/gsql_view_design.md §3). Under `on warning stop` inside `gsql.begin` it is an error before the commit, so the program can roll the change back. A view that was already broken is not reported again, and one the change mended is silent | `view` |
| 2119 | a schema change stopped a G-SQL FOREIGN KEY being checked, because its referenced table, or that table's primary key, is gone; or one checked again found rows referencing nothing. Never blocking the change, so a table can be dropped and rebuilt under its foreign keys (docs/gsql_fkey_design.md §3). Under `on warning stop` inside `gsql.begin` it is an error before the commit | `foreign key` |
| 2121 | an `sql` block is declared and its name is never used, so it can never run: a block runs only when `name.exec()`, `name.query()` (or `gsql.exec`/`gsql.query`) or `for each row in` reaches it; a method on the block counts as a use. Found from a program that declared a block, ran nothing and exited 0 in silence. Said once per block, at its declaration, before anything runs; a field or parameter of the same name counts as a use, so it errs towards silence | `unused block` |
| 2122 | `=` or `!=` compares a number with text that READS as a number (`1 = "1"`, `id = form.id`): the answer is false, since text is never a number, and this says so because it is how a form value silently fails to match a stored id. Named remedy: `number(text)` or `{number}`. Text that is no number (`x = ""`, `answer = 0` after `input()`) is silent, and so are `contains`, `find`, `unique` and `consider`, which ask a membership question. Built after `1 = "1"` reading the text was shipped and reverted (docs/number_text_equality_design.md) | `number and text` |
| 2123 | a fraction of a second was dropped, from a `pg` or `odbc` timestamp (or `pg` time), or since 2026-12-01 from text read by `{datetime}`, `{time}` or a lock of those (and `{duration}`'s ISO `PT1.5S`): a timestamp arrived with a nonzero fraction of a second, which a gBASIC datetime does not hold, so it was cut to the whole second: `10:00:00.75` became `10:00:00`, and two rows a quarter-second apart compare equal. Named, per Matthew's ruling (book gap G47), rather than refused, so existing pulls keep working. Remedy: cast the column to text in the query (`to_char(..., 'YYYY-MM-DD HH24:MI:SS.US')`, `convert(varchar(23), ..., 121)`) and keep the exact text beside the datetime. Said once per site | `fractional seconds` |
| 2124 | `ui.check` found a part with an `icon:` and neither a label nor a text: where icons are not drawn (the terminal backend, docs/tui_design.md §8.1) it shows only its name. The window still opens; give the part a label | `icon` |
| 2125 | a function changed a field (or element) of a record or array PARAMETER and never hands the parameter back afterwards -- no `return p`, not passed on, not assigned, not a method's receiver: the parameter is a COPY of what the caller passed, so the change is lost when the function returns. Reading the field back (`return p.n`) does not hand it back (widened 2026-11-29, DOGFOOD 13). Remedy: `return p`, and `x = f(x)` at the call. Said once per write, only when the argument really is a record or array (a handle, such as a G-SQL connection, is changed for the caller and stays silent), not judged for a parameter rebound in the body; a write in a loop is judged only if the parameter is never used as a whole. Decided as the call begins, so a deliberate write is silenced in the CALLING function (`on warning ignore`) | `discarded write` |
| 2126 | a record converted into a shape (a shaped field given a plain record; docs/shapes_design.md §5) had a field the shape does not declare, so it was DROPPED. The conversion went on. Remedy: declare the field in the shape, or remove it from the record; `on warning stop` makes the drop a refusal. A server block's handler says the same of a request body's field its shape does not name (`POST /path: body.x is not a field of ...`, at the handler's line, source `web`; docs/compatibility_1_0.md §5.2 question 8): the body is answered, the field dropped | `shape`, `web` |
| 2127 | a record converted into a shape lacked a field the shape declares WITHOUT a default, so that field is `nothing`; or (*since 2026-12-02*) `csv.write`/`csv.line` were given a record lacking a field the header names, and wrote that cell empty. A field WITH a default takes it silently (declaring one says absence was expected). Remedy: give the field a default, or supply it; `on warning stop` makes it a refusal | `shape` |
| 2129 | a `ui` feature this backend does not have (a capability group it lacks: docs/reference.md's table) was used, and the program WENT ON without it (Matthew, 2026-12-01: "we don't want to stop the application ... just let the user know the feature is unavailable"). A verb of the group answered `unknown` and did nothing; a window was shown without what it cannot have, all of it in one notice when it opened (markdown as its text, docks as boxes, a highlighter or an icon by name left off); a second window at once was not opened and `ui.open` answered `false`. Remedy: ask `ui.can("<group>")` and choose; a window's `needs:` refuses instead, where that is wanted | `unavailable` |
| 2128 | a note, not a warning: in a session (the prompt, `gbasic --kernel`) a `server` was declared again while it served, so it now serves the new declaration. With the head's options the same value, the new routes and hooks are put in place on the SAME listener and port (`port: 0` included, so a browser's address stays good); with other options the old listener is closed and the declaration served anew, and the note names both ports (Matthew, 2026-11-29: re-declaring a running server restarts it, and says so) | `server` |
| 2130 | a call of a DEPRECATED name: it works in every 1.x release and goes in 2.0 (docs/compatibility_1_0.md §6 question 3, ruled 2026-12-02). Said once a site, at the call, naming what to write instead; `gbasic --check` reports each such call with a `fix` where the replacement is a plain rename. Nothing is deprecated in 1.0 (docs/reference.md: Deprecated; `gbasic --doc deprecated`). Remedy: write the replacement | `deprecated` |
| 2131 | `pg.connect` reached a server on ANOTHER MACHINE without checking its certificate, and nothing chose that: no `sslmode` in the record or `PGSSLMODE`, so libpq's `prefer` applied (encrypted if offered, never verified, clear text if not; the message says which). Said once at the connect (docs/compatibility_1_0.md §5.2 question 2, ruled 2026-12-02: warn, not refuse). Remedy: `sslmode: "verify-full"` with `ca:` the authority's file, or name the `sslmode` that is meant | `unverified` |
| 2132 | text read as text began with a UTF-8 BYTE-ORDER MARK (EF BB BF, written by Windows tools before the first character), and it was skipped: by `json_decode`, `decode`, `try_decode`, webclient's `json`, `read_lines` or `for each line` (the csv reader skips it silently, as it always has). Said once a site (docs/compatibility_1_0.md §5.2 question 3, ruled 2026-12-02: tolerate and say). `read(f)` keeps the bytes. Remedy: none needed; save the file as UTF-8 without a BOM to quiet it | `byte-order mark` |
| 2133 | a csv header's accident was read past (docs/compatibility_1_0.md §5.2 question 4, ruled 2026-12-02): spaces around a name trimmed, or unnamed columns after the last name -- a delimiter ending each line, as Excel writes -- dropped (a record with something in one is refused). Said once a site, both in one message. Remedy: none needed; fix the file's header to quiet it | `csv header` |
| 2134 | a pg connection was closed, or let go (the program's end), with a transaction OPEN: `pg.begin` with no `pg.commit` or `pg.rollback` after it. Postgres rolled it back, so nothing written in it was saved; it used to be silent (docs/compatibility_1_0.md §5.2 question 29, ruled 2026-12-05). At the program's end no place is named. Remedy: `pg.commit(db)` or `pg.rollback(db)` before `pg.close` | `open transaction` |
| 2113 | a SUBDIRECTORY reached by a recursive `list`/`files`/`folders` pattern could not be read, and the walk continued without it (the directory you NAMED still raises) | `directory` |

**This table stops where the source does**, checked by `tests/run_docs_gate.sh`
against the codes `src/eval.c` actually emits — it had stopped at 2104 while
four more shipped, and a reader who did the right thing and looked one up found
nothing.

**A printed warning carries its code**, in brackets at the end, after the
location:

```text
warning: this writes to `r`, which is a COPY of the element … at prog.bas:4:5 [2107]
```

(It did not until 2026-09-24, so the only route from a message to this table
was its wording; `warning.code` reaches it from inside a handler, which is not
where a reader meets one. The code goes at the *end* so that `warning: ` and
the message text remain the prefix — that is what made the change free.)

The 2102–2104 diagnostics predate the channel and printed straight to stderr
until 2026-08-23. Routing them through it means they can now be suppressed
(`on warning ignore`) and made fatal (`on warning stop`) like any other.

## 4. How this file was derived / regenerating it

- Diagnostic kinds: the `gb_diag_code` enum and `gb_diag_code_str` in
  `include/diagnostics.h` / `src/diagnostics.c`.
- Runtime codes and domains, from source:

  ```sh
  # distinct error.code values
  grep -oE ', [0-9]{4}, "[^"]*"' src/eval.c | sed -E 's/, ([0-9]+), .*/\1/' | sort -u
  # code -> source-domain pairs
  grep -oE ', [0-9]{4}, "[^"]*"' src/eval.c | sort -u
  ```

- Frame semantics: `ErrorFrame` / `error_frame_absorb` / `raise_report_fatal`
  in `src/eval.c`, and confirmed by running `tests/run_error_model.sh` and
  `examples/on_error_goto_next_test.bas`.

Numeric `error.code` values are stable in practice but, unlike `gb_diag_code`,
are not annotated as frozen in a header; re-run the greps after evaluator changes.
