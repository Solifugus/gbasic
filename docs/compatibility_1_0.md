# What 1.0 promises

Status: **Proposal, 2026-12-02; for Matthew's rulings in §6.** The third step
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
(proposed: 2130, "deprecated: works in 1.x, gone in 2.0", escalated by
`on warning stop`), and goes only in 2.0.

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
  it.

## 4. The libraries: which are promised

67 libraries in stdlib/. Proposed in three tiers:

1. **Platform, promised as the language is:** web, mcp, tools, agent, llm,
   retrieval, websocket, soap, notation, persist, filetree, intake, frame,
   dbframe, chart, stats, matrix, crypto, otp, mail, dates, schedule,
   rules, fake, gpdf, pdf, ocr, gsql_shell.
2. **Domain, promised per library from its own 1.0:** finance, money's
   cookbook libraries (accounting, acctexport, lending, deposits, credit,
   scoring), the finio family, ari, ari_advisor, ari_discover, grid,
   consolidate, market. Each carries a version line; a library may reach its
   1.0 after the language's.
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

- **The array verbs that change their argument.** `sort`, `reverse`,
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

- `ui.select(win, tree, unknown)` raises "that tree has no such row" where
  the reference says `unknown` chooses nothing (measured).
- A `window` declared inside a `library` passes `--check` and cannot be
  reached at run time; either refuse it at check time or make it reachable
  as `lib.win`.

**Documentation that is wrong or missing:**

- docs/ai/COOKBOOK.md: `llm.ask(m, prompt)` returning `{ok, text,
  message}` is wrong; it is `llm.ask(m, system, prompt)` answering text.
- docs/ai/UNLEARN.md: "length counts bytes" is wrong (codepoints).
- `gbasic --doc find`: "`-1` / `nothing`" contradicts RULES.md #12.
- The Process section's stale "no per-call environment override".
- `--doc` has no entries for `copy`, `floor`, `zip`, `sha256`'s raw bytes,
  `insert`'s answer, and no `--doc reserved`.
- `ui.dialog()` already says whether a dialog is open (the finding asked
  for it); `ui.capture` already saves a window's image (another asked for
  `win.grab`); `wait until` in a self-test deserves a cookbook recipe.
- A raise inside a `ui` handler is reported and the program goes on, where
  a raise in a `watch` body stops it: say so in the reference.

**Asks to weigh (features):**

- `llm.bas` blocks the window for a model request: export the request
  building and answer parsing apart from the send, so `http` can carry it
  without a second copy (gProperties copied it too). High.
- A table's or tree's subject only as a plain variable (`g.rows` is a parse
  error); and `clear(array)`.
- Unicode case: `upper`/`lower` fold ASCII only; `is_upper`/`is_letter`.
- `--check` resolving call names against builtins and loaded libraries
  (an `int(x)` or `hex(n)` that does not exist is found only at run time).
- A lexer hint for `"\"` (a backslash before the closing quote).
- `gpdf` book layout (`gpdf.flow`), hyphenation; YAML frontmatter.
- The `markdown` part: `win.write` refused where `win.set(..., "text")`
  works, and `text` read back is Qt's re-serialisation, not what was written.

**Already built from it:** the checklist (2026-12-01, 33ad3de7), the memo
append (703fcb7f), the progress bar (13f5aee6).

## 6. Questions (Matthew's)

1. **The inventory.** Is §3 the right list, and is "codes promised, wording
   not" the right line for diagnostics? (proposed: yes)
2. **The libraries.** The three tiers of §4, and which library sits where.
   (proposed: as listed; your call on each)
3. **Deprecation.** One warning code, 2130, for anything due to go in 2.0.
   (proposed: yes)
4. **The embedding API** (libgbasic.a, include/gbasic.h): promised in 1.0,
   or marked experimental until a second embedder exists? (proposed:
   experimental; Studio uses the command line, not the library)
5. **The sweep's scope.** Everything in §5 before 1.0, or a list you choose
   from? (proposed: I gather the list, you choose; bugs and wrong
   documentation fixed without asking)
6. **The array verbs** (§5.1): keep `sort`/`reverse`/`unique` changing a
   variable they are given, or make the verbs used for their answer pure?
   (proposed: pure; a break before 1.0, which is when a break is cheap)
