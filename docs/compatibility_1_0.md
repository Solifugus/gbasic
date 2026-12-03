# What 1.0 promises

Status: **Partial: all six questions ruled 2026-12-02 (§6); what they ask
for is partly built -- warning 2130 is built, unused (tests/run_deprecated.sh);
the sweep's surveys (§5) are not yet.** The third step
of the plan agreed 2026-12-01 (codegen report, the widgets, then this, then
the compiler fixes and ahead-of-time compiling, then 1.0). The two halves
proposed on 2026-11-26 (memory: backward compatibility after 1.0): an
INVENTORY of what a 1.0 program may rely on, and a PRE-FREEZE SWEEP of what
should change before it can no longer change.

## 1. Why now

Matthew, 2026-11-26: *"After 1.0 release -- backward compatibility is
crucial."* A promise has to be one that can be kept, so it must be written
down before it is made: after 1.0 every visible behaviour is depended on,
and a moved golden is either a fix or a break and must say which.

## 2. The rule for anything added after 1.0

New syntax only in forms that are syntax errors in 1.0, so no 1.0 program
changes meaning; new words contextual, never reserved
(tests/run_reserved_forms.sh holds the forms kept free for contracts and
proofs). A removal is a deprecation first: it works, warns with one code
(2130, "deprecated: works in 1.x, gone in 2.0", escalated by
`on warning stop`; built 2026-12-02, nothing yet marked), and goes only in 2.0.

## 3. The inventory: what is promised, and what holds it

| surface | what 1.0 promises | held by |
|---|---|---|
| the language | the grammar (src/parser.y, zero conflicts), the reserved words, the statement and expression forms in docs/reference.md | run_examples, run_negative, run_window, run_reserved_forms, the doc-example gate |
| values | every kind, its operators and comparisons (= and the same-value rule), absence and three-valued logic, exact integers and decimals, money, dates, durations, vectors, columns | run_equality, run_three_valued, run_exact*, run_money, run_same_value, run_vectors, run_columns |
| builtins | the 270 names in src/builtins.c: arguments, answers and refusals as the reference documents them | run_self_doc (every builtin has an entry), the suites per family |
| native modules | each module's verbs (sqlite, pg, odbc, gsql, webclient, http, net, term, timer, webserver, xml, ui, csv, zip, crypto, process, mail/smtp, ldap): names, arguments, answers | run_capabilities (the surface both ways), the module suites |
| the `ui` vocabulary | the window words, property words, events and verbs (src/window_check.c), what each backend must do with them | run_ui_vocabulary, every run_ui_* on every backend |
| diagnostics | the CODES (docs/ai/ERRORS.md: 35 errors and warnings in the 2xxx range), `error.source` values, the `--json-diagnostics` and `--check` formats, `fix` | run_json_diagnostics, run_check, run_error_model, run_warning_model |
| formats on disk | serialize v3, G-SQL format 1 (and its wire protocol between processes of one version), notation text, persist's files | run_serialize, run_gsql_store's format tier, run_notation, run_persist |
| the command line | gbasic's flags as CLAUDE.md lists them | run_check, run_self_doc, run_repl, run_kernel, run_gsql_shell |
| the kernel protocol | `gbasic --kernel`'s requests and replies (Studio's) | run_kernel |

**Not promised** (said in the reference beside each):

- **message wording**: a code is the contract and the sentence may improve
  (the fumbles-are-findings loop rewrites sentences weekly);
- functions and qualifiers beginning `_` (`_frame`, `_web`, `_cli`), and
  `GBASIC_*` variables marked as test hooks (`GBASIC_TUI_SCREEN`,
  `GBASIC_REGEX_JIT`, ...);
- what a backend draws (pixels, a terminal's cells), as distinct from what
  a program reads back;
- timings and memory, beyond the shape claims the suites assert;
- the order of fields in a printed record where the reference does not fix
  it;
- the embedding API (libgbasic.a, include/gbasic.h), experimental until a
  real embedder settles it (question 4).

## 4. The libraries: which are promised

67 libraries in stdlib/. Proposed in three tiers:

1. **Platform, promised as the language is:** web, retrieval, websocket, soap, notation, persist, filetree, intake, frame,
   dbframe, chart, stats, matrix, crypto, otp, mail, dates, schedule,
   rules, fake, gpdf, pdf, ocr, gsql_shell.
2. **Domain, promised per library from its own 1.0:** finance, money's
   cookbook libraries (accounting, acctexport, lending, deposits, credit,
   scoring), the finio family, ari, ari_advisor, ari_discover, grid,
   consolidate, market. Each carries a version line; a library may reach its
   1.0 after the language's. With them the AI libraries `llm`, `agent`,
   `tools` and `mcp` (ruled 2026-12-02), so the AI work of 1.1 may change
   their shape without a break.
3. **Applications and research, not promised:** the EDGAR suite (edgar,
   fundamentals, insiders, mdna, ownership, screener, forensics,
   gpdf_metrics), the reasoning stack (insight, decision, reasoning,
   automation), estate, discovery, nlq. Shipped as examples of the platform
   in use; they may change in any release.

## 5. The pre-freeze sweep

What to change while change is cheap, gathered from:

- **DOGFOOD.md's open entries** (302 entries; the open ones read for any
  that are a design decision rather than a bug);
- **scifi-writer's docs/findings.md** (34 entries, three with a status):
  its checklist and memo-streaming asks are built (2026-12-01); the rest
  read and each answered (built, documented, or kept with a reason);
- **names that disagree**: a verb named two ways in two modules, a field
  `start` here and `begin` there, an option `max_length` beside `max`;
- **"first version" decisions** recorded in design notes as provisional;
- **defaults**: every option's default read once against the robust-by-
  default rule (tolerate incidental mismatch, refuse what was declared).

Each item is fixed, kept with its reason written down, or deprecated. The
sweep's own record is a list in this file, item by item.

### 5.1 From scifi-writer's findings (read 2026-12-02)

**A decision for Matthew (§6 question 6):**

- **(Ruled 2026-12-02: kept in place, documented; §6 question 6.) The array verbs that change their argument.** `sort`, `reverse`,
  `unique` (with `append`, `insert`, `remove`, `take_first`, ...) change a
  variable they are given AND answer the result, by design and documented
  (reference, "Arrays"). But the language's own rule is that a function gets
  a copy, so `for each w in unique(words)` silently empties `words` of its
  repeats -- scifi-writer's "repeated words" measure said "none" on every
  draft until a test caught it (high). Measured: all three change it (the
  finding thought `sort` did not). Options: 
  (a) keep, and warn (2107-like) when the answer is used AND the argument is a variable; 
  (b) make the answering verbs (`sort`, `reverse`, `unique`) pure and leave the
  statement-shaped ones (`append`, `insert`, `remove`, `take_*`) mutating;
  (c) keep as is. Proposed: (b) -- one rule to remember, "a verb you use for
  its answer does not touch its argument".

**Bugs, to fix:**

- ~~`ui.select(win, tree, unknown)` raises "that tree has no such row" where
  the reference says `unknown` chooses nothing.~~ Fixed 2026-12-02
  (eec3f82a).
- ~~A `window` declared inside a `library` passes `--check` and cannot be
  reached at run time.~~ Refused 2026-12-02, at load and by `--check`, as a
  `server` already was (4586d6b5). Refusing keeps the form free: making a
  library's window reachable (`lib.win`) can come later without breaking a
  1.0 program.

**Documentation that is wrong or missing** (all done 2026-12-02):

- ~~docs/ai/COOKBOOK.md's `llm.ask`~~, ~~UNLEARN's "length counts bytes"~~,
  ~~`--doc find`'s `-1`~~ (2c84d9ff).
- ~~The Process section's stale "no per-call environment override"~~: already
  gone from the reference when looked for.
- ~~`--doc` entries for `copy`, `floor`, `zip`, `insert`, and `--doc
  reserved`~~ (72fbea65): every builtin now has an entry (eighteen had none it
  could find; run_self_doc's UNDOCUMENTED list is empty), a reserved word is
  answered as one (`--doc for` had suggested `bor`), and `--doc reserved`
  prints the list. `zip.members` and `insert` already had entries.
- `ui.dialog()` and `ui.capture` already did what two findings asked for.
- ~~`wait until` in a self-test deserves a recipe~~: ui cookbook recipe 27,
  a window that tests itself (f8789b6c). Writing it found a diagnostic
  nineteen lines from its cause (`memo draft` with no parentheses), now named
  at its line with a fix.
- ~~A raise inside a `ui` handler~~: documented (0668aba8) and held by
  run_ui_lifecycle's raise tier. Measured: printed, that handler ended, the
  window still answering, **and the exit status not recording it** (exit 0),
  where a raise in a `watch` body ends the program (exit 1). The exit status
  is now 1 (below).

**Asks to weigh (features):**

- `llm.bas` blocks the window for a model request: export the request
  building and answer parsing apart from the send, so `http` can carry it
  without a second copy (gProperties copied it too). High.
- A table's or tree's subject only as a plain variable (`g.rows` is a parse
  error); and `clear(array)`.
- Unicode case: `upper`/`lower` fold ASCII only; `is_upper`/`is_letter`.
- `--check` resolving call names against builtins and loaded libraries
  (an `int(x)` or `hex(n)` that does not exist is found only at run time).
- ~~A lexer hint for `"\"` (a backslash before the closing quote).~~ Built
  2026-12-02 (226adcba): the error points at the string, kept only where the
  next token touches its last quote, with a control.
- `gpdf` book layout (`gpdf.flow`), hyphenation; YAML frontmatter.
- ~~The `markdown` part: `win.write` refused where `win.set(..., "text")`
  works, and `text` read back is Qt's re-serialisation, not what was
  written.~~ Bugs, fixed 2026-12-02 (f3526188).
- ~~(Found doing the sweep, 2026-12-02.) A program whose `ui` handler
  raised exits 0 when it ends normally.~~ Fixed the same day (Matthew: "it
  needs to be fixed"): the run exits 1 at its end; an explicit `exit(n)` wins.

**Already built from it:** the checklist (2026-12-01, 33ad3de7), the memo
append (703fcb7f), the progress bar (13f5aee6).

## 6. Questions (Matthew's)

1. **The inventory.** Is §3 the right list, and is "codes promised, wording
   not" the right line for diagnostics? (proposed: yes)
   **Ruled 2026-12-02: yes, as written.** Matthew: "I agree. If you can, do
   wording too. it's very helpful" -- message wording goes on being improved
   (it is not promised, so it can be), and programs are pointed at
   `error.code` and `gbasic --explain`.
2. **The libraries.** The three tiers of §4, and which library sits where.
   (proposed: as listed; your call on each)
   **Ruled 2026-12-02: the tiers as listed, with `llm`, `agent`, `tools` and
   `mcp` moved to tier 2** (Matthew: "I agree fully").
3. **Deprecation.** One warning code, 2130, for anything due to go in 2.0.
   (proposed: yes)
   **Ruled 2026-12-02: yes.** All of 1.x stays backward compatible; 2130 warns
   once a site, naming the replacement, silenced by `on warning ignore`,
   escalated by `on warning stop`, reported by `--check` (with a `fix` where
   the replacement is certain); removal only in 2.0, the reference keeping a
   Deprecated list. Matthew hopes never to need it. The mechanism is built
   before 1.0, unused, so it is there on the first day it is wanted.
   **Built 2026-12-02:** src/deprecated.c's list (empty), the warning at the
   call, --check's scan with fixes, `--doc deprecated`, docs/reference.md's
   Deprecated section, tests/run_deprecated.sh.
4. **The embedding API** (libgbasic.a, include/gbasic.h): promised in 1.0,
   or marked experimental until a second embedder exists? (proposed:
   experimental; Studio uses the command line, not the library)
   **Ruled 2026-12-02: experimental** (b): may change in 1.x, promised from
   the release a real embedder settles it in. Said in include/gbasic.h.
5. **The sweep's scope.** Everything in §5 before 1.0, or a list you choose
   from? (proposed: I gather the list, you choose; bugs and wrong
   documentation fixed without asking)
   **Ruled 2026-12-02: as proposed.** Fixed without asking: bugs, wrong
   documentation, diagnostics that point at the wrong place or say too
   little. Gathered for Matthew, each with a suggestion: anything that changes
   what a working program does, renames, or adds. The surveys (names that
   disagree, provisional decisions, defaults, DOGFOOD's open entries) are done
   first and brought as ONE list, with the ones worth a change and a short list
   left alone, each with its reason. Once ruled the list closes: then the
   compiler fixes, then ahead-of-time compiling; anything found after is fixed
   if a bug, deprecated after 1.0 otherwise.
6. **The array verbs** (§5.1): keep `sort`/`reverse`/`unique` changing a
   variable they are given, or make the verbs used for their answer pure?
   (proposed: pure; a break before 1.0, which is when a break is cheap)
   **Ruled 2026-12-02: (c), keep them in place**, no warning. Matthew: a copy
   suits a small value, but lists are big things, and most people expect these
   verbs to operate on the list, not derive from it. (Passing a list copies
   nothing -- arrays are copy-on-write -- so cost was not the deciding point;
   expectation was.) A warning was measured first: the simple rule fired at 92
   places in gBASIC, Studio and scifi-writer, and a sharper one (the list read
   again afterwards) at about 40, three outside tests; NONE was a mistake, the
   one real case (scifi-writer's) already fixed by its author. So the trap is
   taught where writers meet it instead: rules card rule 16, UNLEARN, and the
   first sentence of the verbs' reference entry (`--doc sort`).
