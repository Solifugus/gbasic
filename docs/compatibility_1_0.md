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
| native modules | each module's verbs (sqlite, pg, odbc, gsql, webclient, http, net, term, timer, webserver, xml, ui, csv, zip, crypto, process, reflect, mail/smtp, ldap): names, arguments, answers | run_capabilities (the surface both ways), the module suites |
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
   fake, gpdf, pdf, ocr, gsql_shell.
2. **Domain, promised per library from its own 1.0:** finance, money's
   cookbook libraries (accounting, acctexport, lending, deposits, credit,
   scoring), the finio family, ari, ari_advisor, ari_discover, grid,
   consolidate, market, and `rules` (ruled 2026-12-05, §5.2 question 28:
   its operator table and explanation templates are still open). Each
   carries a version line; a library may reach its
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

### 5.2 The surveys (2026-12-02): the one list

Four surveys read the tree for names that disagree, decisions recorded as
provisional, defaults against robust-by-default, and DOGFOOD.md's open
entries. Each claim below that a question rests on was measured or read in
the source before it was written here.

**Fixed without asking (question 5's rule):**

- ~~Warning 2102 for a local function shadowing a library's pointed at the
  library's definition~~: at the local now, the library's place in the text.
- ~~Warning 2101 said a function "cannot change its caller"~~ (a `link`
  field or a global record does): reworded to what is true of an update.
- ~~Warning 2125 said a write to a `link` field was lost~~ while the caller
  printed it: not said of a record holding a `link`.
- ~~The reference did not say a `link` cell crosses an argument copy, and said
  `key`'s absences group as SQL's one NULL~~ (two groups: nothing, unknown).
- ~~webclient and http sent `User-Agent: gBASIC/0.1`~~: the binary's version.
- ~~Undocumented defaults~~: webclient's 30 s (10 to connect) and 32 MiB
  cap, the webserver's 8 MiB body and 64 KiB header limits, websocket
  `receive`'s 30 s a read.

**For Matthew, a question at a time, each with a suggestion** (ranked by what
a working program would meet; S = suggested):

*Values and defaults that change what a program gets*

1. `pg` answers a `timestamptz` (and `interval`) column as TEXT in the
   server session's zone (`"2026-11-10 03:00:00-05"`), though every instant
   is UTC since 0.11.0; postgres_design.md kept it text only "until timezone
   semantics are defined". S: a UTC datetime (an interval a duration), the
   fraction warned 2123 as `timestamp`'s is; `bigint`/`numeric` stay text.
   **Ruled 2026-12-02: as suggested** (Matthew: "go with your suggestion").
   Built the same day: tests/postgres_instants.bas in run_postgres (six
   session zones, a pre-1883 offset with seconds, a round trip, arrays, both
   IntervalStyles the server reads back; the ISO one signs each part, which
   {duration}'s strict reader refuses, so pg reads it itself).
2. `pg.connect` has no connect timeout (a dropped packet hangs ~2 min) and
   libpq's `sslmode=prefer` (no certificate check, falls back to plain text),
   where `net` and `smtp` verify. S: `connect_timeout` 30 by default; warn at
   connect when a non-local host is reached without verification.
   **Ruled 2026-12-02: (b)** (Matthew: "sure... (b)") -- the timeout, a
   warning (2131) rather than a refusal, and `ca:` beside `sslmode`. Built
   the same day; run_postgres measures a dropped-packet connect (134 s
   before, 30 after) and the warning with its three silent controls.
3. A UTF-8 byte-order mark is refused by `json_decode`/`decode`/webclient's
   `json` ("not JSON at byte 0") and kept on line 0 by `read_lines`/`for each
   line`; only csv skips it. S: skip it everywhere text is read, said once.
   **Ruled 2026-12-02: as suggested** (Matthew: "ok.. (a)"), `read(f)`
   keeping the bytes. Built the same day: warning 2132, tests/run_bom.sh,
   and webclient's json in run_webclient.
4. csv: a file ending each row with a delimiter (`a,b,c,`, Excel's) fails at
   open on its unnamed column; a header `Price ` is kept untrimmed without a
   shape; `frame.conform` matches names exactly where `csv.records(f, shape)`
   ignores case, spaces and `_`; `csv.write` refuses a later row lacking a
   field. S: an unnamed column empty in every row dropped (2126), headers
   trimmed, one matcher for both, a missing field written empty (2127).
   **Ruled 2026-12-02: all four** (Matthew: "agreed"). Built the same day,
   with one narrowing: the unnamed columns dropped are those AFTER the last
   name (the trailing delimiter, the case that occurs); an unnamed column
   before a name is still refused. Warning 2133 for the header (2126 was
   proposed, but it means a shape's extra field); tests/csv/tolerance.bas.
5. `websocket.receive` gives up after 30 s by default, where `net`'s waits;
   a timeout part way through a frame leaves the stream out of step. S: wait
   by default; a timeout mid-frame fails the connection.
   **Ruled 2026-12-02: as suggested** (Matthew: "yes. (a)"). Built the same
   night; run_websocket's stall tier (a raw peer: a message 31 s late, a
   frame cut off part way).
6. `sqlite.connect` sets no busy timeout ("database is locked" at once with
   two writers; G-SQL waits 10 s). S: 5 s.
   **Ruled 2026-12-03: as suggested** (Matthew: "yes"). Built as
   `sqlite.connect(path, { wait: seconds })`, G-SQL's word, a number or a
   duration from 0 to 3600, 5 by default; `wait: 0` is the old behaviour.
   Measured before: a write under another process's BEGIN IMMEDIATE failed in
   22 ms. run_sqlite's wait tier.
7. webclient follows an `https` to `http` redirect, sending on in clear text.
   S: refuse the downgrade, naming `follow: false`.
   **Ruled 2026-12-03: as suggested** (Matthew: "yes, go with your suggestion
   on 7"). Measured before: an https POST redirected to http was followed and
   the plain server received the request. Built for webclient and http.start
   (a request begun over https redirects only to https; one begun over http
   to either); run_webclient's downgrade tier, against a plain server that
   logs what reaches it.
8. A server block's request body is refused for a field its schema does not
   have (400 UNKNOWN_FIELD), by the ruling that the document cannot lie, so a
   newer client breaks every older server. S: publish request bodies with
   `additionalProperties: true` and drop the extra field, logged on the
   server -- the document still tells the truth.
   **Ruled 2026-12-03: as suggested** (Matthew: "yes"). Measured before:
   billing.out pinned `400 ... UNKNOWN_FIELD` for `body.extra`, and the
   document published `additionalProperties: false` on all five schemas.
   Built: dropped in web_native.c (nested shapes too, and a shaped query
   parameter), 2126 once a field at the handler's line naming the route; a
   shape a request carries published open, one only answered closed, one both
   open. run_web_openapi's typed tier (/lines: the handler sees only the
   shape's fields) and oracle (2000 bodies judged by the open schema, half
   near misses, each answered as it says).
9. Timeouts take a number in some places (`sleep`, `timer.every`, webclient,
   `process.run`, `webserver.listen`) and a number or a duration in others
   (`net`, `gsql`, `process.wait`); `receive` takes a duration only. S: a
   number or a duration everywhere a time is given (an addition).
   **Ruled 2026-12-03: as suggested** (Matthew: "yes"). Measured before:
   number only at sleep, timer.after/every, webclient's and http.start's
   timeout, process.run, http.wait, webserver.listen, smtp.send; both at
   process.wait, wait until, gsql, net; `receive(tag, t)` a duration only and
   `receive(x)` alone reads a number as a TAG (so the line above was wrong
   about a number). receive and process.wait read a month as 30 days. Built:
   one helper, time_given (src/eval.c), at every site, a month and text
   refused in one wording; duration_to_ms (the 30-day month) removed.
   tests/run_time_given.sh (every site four ways, each honoured from outside).

*Names that disagree (each: rename now, old name deprecated by 2130, or keep)*

10. `bytes(f)`, `lines(f)`, `chars(f)` answer COUNTS (`bytes(f)` is
    `file_size(f)`), beside `read_lines(f)` and `to_bytes(s)` answering
    content. S: `file_size(f)` for the first, `line_count(f)` and
    `char_count(f)` added, the three old names deprecated (2130).
    **Ruled 2026-12-03: renamed, not deprecated** (Matthew: "yes" to the
    revised suggestion). Measured first: outside their own tests the three
    were called once in this tree (an example) and never by Studio or
    scifi-writer, which use `file_size`; and `lines("a\nb")` read its text as
    a path. So, before 1.0 and with nothing to keep working, renamed with no
    deprecation, the 2130 list staying empty: `line_count(f)` and
    `char_count(f)` added, `bytes(f)` is `file_size(f)`, and the three old
    names, when a program has no function of its own by that name, are
    refused naming the new one (negative_renamed_count); a program may now
    define its own `lines` without a note (examples/renamed_own_lines_test).
11. Folders are `dir` (`make_dir`, `remove_dir`, `temp_dir`, `{dir}`),
    `directory` (`directory_name`, `type()` answers `"directory"`) and
    `folder` (`folders()`, `file_type` answers `"folder"`, `choose_folder`).
    **Ruled 2026-12-03: as suggested** (Matthew: "yes"). Measured first:
    scifi-writer calls make_dir 13 times and directory_name 15, Studio and
    scifi-writer use temp_dir, remove_tree and choose_folder, and Studio
    tests `entry.type = "folder"` five times; `"directory"` from type() was
    used 5 times in this tree and never outside it (notation.bas translated
    it back to its tag "dir"). So the verbs keep their names, "folder" stays
    what a path is, and `type()` of a `{dir}` value answers `"dir"`, the word
    its lock and modifier use, as every other kind's does. The reference has
    the table of which word goes where.
12. `delete(f)` for a file, `remove_dir`/`remove_tree` for folders,
    `remove(array, i)` for arrays.
    **Ruled 2026-12-03: one rule, `delete` the disk verb and `remove` the
    collection verb** (Matthew: "keeping the vocabulary slim has value", then
    "yes, build it that way"). Measured first: Studio calls delete 12 times,
    scifi-writer remove_tree 10 and remove 9; every wrong verb was refused, but
    only remove_tree's refusal named the right one. Built: `delete(p)` takes a
    file or an EMPTY folder (one that holds anything is refused naming
    delete_tree), remove_dir is gone into it, remove_tree is `delete_tree`,
    and remove_dir, remove_tree, remove_file, remove_folder, delete_dir and
    delete_folder are refused naming the verb; remove(x) with one argument
    names delete. The apps adjust (Studio 2 remove_tree, 1 remove_dir;
    scifi-writer 10 remove_tree).
13. `list_files(path)` and `files(d)` both list files, in different shapes.
    **Ruled 2026-12-03: `list_files` goes** (Matthew: "yes"). Measured first:
    called 6 times in this tree and never by Studio or scifi-writer; files(d)
    lists the same entries, hidden files and links included, in the same
    order, as records whose `.path` every file verb takes. So `list_files` is
    refused naming `files(d)` and `.path` (negative_renamed_list_files), its
    callers (screener, finio, two tests, an example) use files(d), and the
    listing verbs are list, files and folders.
14. `process.run` answers `success` where every other result says `ok`; the
    reason beside it is `why`, `message`, `problem` or `reason`.
    **Ruled 2026-12-03: `ok`, `message` and `code`, the shape an error
    record has** (Matthew: "yes"). Measured first: `ok` in ~140 stdlib
    results and 7 native ones, `success` only in process (Studio reads it 15
    times); the reason `message` in 59+ results, `why` in pdf, ocr,
    finio_nacha's sequence check, finio_watch's observed record, ari_discover's
    infer and variants, web's worker pool, mcp and finio_rates, `problem` in
    csv's location record, `reason` in discovery (a sentence) and otp (a
    code). Built: process.run/poll `ok` and `message`; every one of those
    `why`s, csv's `problem` and discovery's `reason` is `message`; otp's
    `reason` is `code`. Left as they are: records that are not results
    (finio values' `why`, finio_watch findings and queue entries, ari's
    field explanations, discovery's gap entries, mail's internal parts).
15. gsql's `wait:` is what every other module calls `timeout:`.
    **Ruled 2026-12-04: both kept, the difference written down** (Matthew:
    "as you suggest"). Measured first: every `timeout:` (webclient, http,
    process.run, webserver.listen, smtp, net) bounds the operation itself,
    and every `wait:` (gsql.connect, gsql.close, lock, sqlite.connect since
    question 6) bounds waiting for something else to let go. The reference's
    Timing section says so. Nothing changed in the language.
16. `file_mtime`/`set_mtime` beside the `modified` field everywhere else.
    **Ruled 2026-12-04: renamed `file_modified` and `set_modified`**
    (Matthew: "yes.. and especially because it's more intuitively named").
    Measured first: file_mtime 13 calls here and 2 in Studio, set_mtime 9
    here; every listing record and zip member says `modified`. The rule now:
    `file_X(p)` answers what a listing entry calls `.X`. The old names are
    refused naming the new (negative_renamed_mtime).
17. `epoch(dt)` beside `from_epoch(n)` (other pairs are `to_`/`from_`).
    **Ruled 2026-12-04, widened by Matthew** ("What I would really like to
    see is that working with time (and dates) is more natural and intuitive.
    Having to know how many seconds are in a day or even knowing what the
    epoch means are more than is ideal"; then "yes"). Measured first: adding,
    comparing, subtracting, calendar months, weekday and dayname, layouts and
    `dates.between` already needed no seconds; the one gap was "how many
    days is this", which a duration could not answer, so the datetime
    cookbook taught `gap.total_seconds / 86400`. Built: (1) a duration divided
    by a duration is a number (`gap / 1 days`, both plain time or both whole
    months, a month against days refused naming dates.between); (2) the epoch
    is for the edges, `to_epoch(dt)` the pair of `from_epoch(n)`, and `epoch`
    refused naming now(), monotonic() and to_epoch (epoch() is gone: the time
    is now()); (3) the natural forms taught first: the cookbook recipe, the
    reference, docs/ai/COOKBOOK.md and rules-card rule 17. Left for its own
    question: `today{day}= now()` answers the UTC date, the next day for an
    American evening.
18. Smaller: `bytes_equal`/`bytes_xor` beside `byte_*`; `vector_bytes`
    beside `vector_from_bytes`; `rsa_generate` beside `*_keypair`;
    `mcp.disconnect` beside every `close`; `timer.cancel` beside `stop`;
    pg `user` beside smtp `username`, net `ca` beside ldap `ca_file`;
    `mail.headers_named` beside the `_all` pattern; `ui.render_svg` writes a
    PNG; the ui getter/setter shapes (`caret`/`caret_to`,
    `selection`/`select_text`) and event getters (`ui.gutter_click()`,
    `ui.block_event()`, `ui.link()`).
    **Ruled 2026-12-04 (all but the ui shapes, which are their own
    question):** Matthew agreed to a-h, asking of `ca_file` whether it took a
    file reference (it is a path as text in all three modules, so `ca`).
    Built: byte_equal, byte_xor, vector_to_bytes, rsa_keypair, mcp.close,
    timer.stop, pg `username`, ldap `ca`, mail.header_all; each old name is
    refused naming the new (ldap's ca_file by name, since ldap.connect took
    unknown fields in silence). ui.render_svg kept. **The ui half, ruled
    2026-12-04** (Matthew: "I agree with you"), built 2026-12-05: one
    `ui.event()`, the event being handled as a record with its `kind`
    ("wheel", "gutter", "block", "link", "tab"; "none" outside a handler),
    every field present and `unknown` where another kind carries it, so a
    field read never raises, replacing ui.wheel, ui.which_tab,
    ui.gutter_click, ui.block_event and ui.link; and caret and selection read
    and set as properties, `win.read(part, "caret")`, `win.set(part, "caret",
    { line, column })`, the same for "selection" with { line, column, line2,
    column2 }, replacing caret, caret_to, selection and select_text. Each old
    verb is refused naming its replacement. Studio changes 18 event calls and
    59 caret/selection calls, scifi-writer 4. The apps, from the rest: Studio 1
    mcp.disconnect, 4 timer.cancel, and its pg records' "user" key
    (lib/studio_sql.bas); scifi-writer 5 timer.cancel.
19. 0-based and 1-based through one word: `ui.current` answers `{row,
    column}` from 0, `ui.caret` `{line, column}` from 1, `term.put` from 1.
    S: write the rule (positions into data from 0, a line and a column a
    person reads from 1) and hold `ui.current` to it.
    **Ruled 2026-12-05: the rule written, nothing changed** (Matthew: "yes").
    Measured first: every place already follows it -- arrays, the for-each
    index, find/mid/byte_at, table rows and cells (ui.current, ui.select) and
    tabs from 0; diagnostics, source_outline, the caret and selection, csv's
    line and record, and term's cells from 1. ui.current is a row index into
    the table's data, as ui.select takes, so it was never an exception. The
    reference's Types section and UNLEARN.md state the rule.

*Decisions recorded as provisional*

20. `print x` "still parses for now" beside `print(x)`; every program and
    most pages use it. S: both forms for good; strike "for now".
    **Ruled 2026-12-05: both forms for good** (Matthew: "yes"). Measured
    first: `print x` 7,829 times in this tree, 2,507 in Studio and 504 in
    scifi-writer; `print(x)` 2,362 here and none in either app. The
    reference says both are gBASIC for good.
21. The bitwise builtins are 32-bit on a reason exact integers removed
    (`bnot(0)` is 4294967295). S: 32-bit kept and said so for 1.x (64-bit
    later as new names), or widen now -- it cannot widen later.
    **Ruled 2026-12-05: 32-bit for all of 1.x, said so** (Matthew: "yes.
    And, honestly, gBASIC is primarily an application language. That kind
    of detail is generally more important in a systems language"). Measured
    first: no use in Studio or scifi-writer; in stdlib, xorshift32 hashes
    (insight, automation) that depend on the wrap at 32 bits, otp's RFC 4226
    code, small hashes (llm, nlq, finio_watch) and gpdf's font flags.
    Widening would have changed every such hash's numbers. The reference
    states the range, the refusals and the wrap; a wider width, if ever,
    comes as new names.
22. `type:`, `show:` and `edit:` on a ui part are carried and not acted on, so
    building them later changes what a program that wrote them does. S:
    refuse them until built.
    **Ruled 2026-12-05: `show:` and `edit:` refused until built** (Matthew:
    "yes"). Measured first: `type:` IS acted on now (a field's or column's
    value folds back as its kind, `{date}` builds a date entry, `step:` reads
    it), so only the reference and ui.c's header were stale, fixed as a doc
    bug. `show:`/`edit:` as a part's options did nothing -- `field a( show:
    acct.balance )` opened empty without a word -- and appear in no program
    here, in Studio or in scifi-writer, only in qt_gui_design.md's sketches.
    The window checker (one for the declaration, ui.check and --check) now
    refuses them, naming the form's and table's `to edit` / `to show`.
23. Webserver duplicate query parameters and headers: last wins, "arrays
    later". S: last wins for good; an array form would be a new field.
    **Ruled 2026-12-05: last wins for good, every value by a call, built
    now** (Matthew: "yes"). Measured first: `req.form` shares the query
    parser and dropped repeats too, and the raw query string was kept
    nowhere, so a checkbox group or multi-select lost all but its last value
    with no way back. `req.query`, `req.form` and `req.headers` keep one text
    a field; `web.query_all(req, name)` and `web.form_all(req, name)` (the
    mail.header_all pattern) answer every value in order through the same C
    walk (`webserver_query_walk`, so the two cannot decode apart), the
    request carrying `query_text`, the query as received.
24. `reflect.variables()` sees the current frame only ("v1"). S: confirm;
    a wider view is a new verb. (`reflect` added to §3's module list.)
    **Ruled 2026-12-05: the current frame only, for good** (Matthew: "yes").
    Measured first: Studio's two calls (lib/studio_session.bas) list a
    session's variables, which is this behaviour; widening would change what
    they show. The reference drops "v1" and "deferred" and says a call-stack
    view would be a new verb; its stale "GType name" (GTK, removed
    2026-10-23) is gone.
25. Actor names (`spawn`, `send`, `receive`, `self`, `monitor`,
    `demonitor`) are still marked "placeholders. Confirm". S: confirm.
    **Ruled 2026-12-05: confirmed for good** (Matthew: "yes"). Measured
    first: in this tree receive 129, send 107, spawn 66, self 60, monitor 9,
    demonitor 1; neither app uses actors (Studio's own `send` in its
    studio_kernel library is its own function, qualified by callers). The
    design doc's open question is marked resolved.
26. `frame.join` is an inner join with a `_right` suffix on a clash, its
    kinds "an open question". S: confirm; other kinds as an option later.
    **Ruled 2026-12-05: the inner join and `_right` for good** (Matthew:
    "yes"). Measured first: 9 calls in this tree, none in either app; a
    fourth argument (`{ keep: "left" }`, several keys) can come later without
    changing the three-argument call. The frame library had no section in
    the reference (only sort_by in passing): it has one now, every verb, the
    join's rules stated.
27. xml drops white space between elements by default, and its attribute
    order on encode is unwritten. S: confirm both, document insertion order.
    **Ruled 2026-12-05: insertion order, and white space dropped only where
    it is indentation** (Matthew: "yes ... In the context here, however, I
    think business data doesn't care"; he noted that parsers he has used
    kept neither attribute order nor the text between, which is why he wrote
    his own). Measured first: attribute order was already the document's,
    new ones last, on read and encode; it is now written down. The default
    drop also ran words together in mixed content (`<p>a <b>b</b> <i>c</i>
    d</p>` encoded `<b>b</b><i>c</i>`); a white-space run is now dropped only
    in an element holding no other text. Data XML parses as before (every
    suite unchanged); examples/xml_parse_test pins both cases.
28. `rules` is in tier 1 with open decisions (its operator matrix, unused
    `template`); `intake`'s name was "noted rather than closed". S: `rules`
    to tier 2; `intake` confirmed.
    **Ruled 2026-12-05: `rules` to tier 2, `intake` confirmed** (Matthew:
    "yes"). Measured first: rules is loaded by two tests and neither app; its
    own proposal still lists the operator table as partly settled and the
    registry's `template` field as unused. intake is loaded by three files
    here and neither app; archive and purge are the afterwards of an intake,
    so the name stands. §4 moved; intake_design.md §13 marked settled.
29. pg after an absorbed error inside a transaction, and `pg.close` rolling
    back a live one: open in postgres_design.md. S: measure, then confirm
    what it does, with a warning on a silent rollback.
    **Ruled 2026-12-05: a commit that saved nothing raises, a statement
    refused in a failed transaction says to roll back, and a close with one
    open warns** (Matthew: "yes"). Measured first, against the local
    server: after an absorbed error every later statement was refused with
    25P02 (Postgres's rule), and then `pg.commit` ANSWERED TRUE having saved
    nothing -- Postgres turns a COMMIT of a failed transaction into ROLLBACK
    and says so only in the command tag. `pg.close`, and a connection let go
    at the end, rolled back silently. Now: pg.commit raises "nothing was
    committed"; 25P02's message adds "pg.rollback(db) to go on"; 2134 at a
    close or let-go with a transaction open (at the program's end a warning
    names no place, where it printed `?:0:0`). run_postgres tiers
    transaction and let_go.

*DOGFOOD's open design entries*

30. `input()` cannot tell a blank line from the end of input. S: keep it;
    bless `for each line in stdin`, and add `input_ended()` if wanted.
    **Ruled 2026-12-05: `input()` answers `nothing` at the end of input**
    (Matthew: "yes"; my suggestion changed on measuring). Measured first:
    `printf 'x\n\n'` read as `[x] [] []`; the reference's own `do line =
    input() until line != ""` never ended at the end of input; `for each line
    in stdin` was "undefined variable: stdin"; only stdlib/mcp.bas read to
    the end, ending its session on any blank line. Now a blank line is "",
    the end nothing, a last unended line that line, and an interior NUL kept
    (it cut the line). No `input_ended()` and no `for each line in stdin`:
    `while line != nothing` reads to the end, `watch(stdin.lines)` serves the
    event loop. mcp's stdio skips a blank line and ends at the end of input.
    The tutorial's two stale lines (modifiers "use parentheses", the engine
    "POSIX ERE") fixed on the way.
31. A watcher's `principal()` is whatever scope is open when the loop
    drains, so bob's write can be audited as alice. S: a deferred body runs
    under the principal of the write that queued it.
    **Found already built, 2026-12-05**: measured, DOGFOOD 41's own example
    logs `{"user":"bob"}` -- 073edcba (2026-10-07) carries the principal per
    queue entry, held by run_principal's queued tier. The survey read the
    DOGFOOD entry, which had never been marked; it is now, and the reference
    says it. Nothing to rule.
32. sqlite has no BLOB either way. S: a 1.x limitation, added later without
    a break.
    **Ruled 2026-12-05: a 1.x limitation, stated exactly** (Matthew: "yes").
    Measured first: binary content written as a parameter round-trips (a
    string is counted bytes) but is stored as TEXT, even in a BLOB column; a
    BLOB another tool wrote was refused without naming its column. Neither
    app uses BLOB. The refusal now names the column and the way round it
    (hex(col) or a CAST); the reference says what is stored and what is
    refused. Reading BLOBs can come in 1.x (a refusal becomes a value); how a
    string is written will not change.
33. The absence-coercion warning, "pending a ruling", was withdrawn
    2026-10-03 (bulk_data_design.md) and the ledger never struck it. S:
    decline it formally; 2111 covers the aggregates.
    **Ruled 2026-12-05: declined** (Matthew: "yes"). It fired on correct
    code at 8 sites of 10 (bulk_data_design.md); 2111 covers the aggregates.
    DOGFOOD's ledger line struck.

*scifi-writer's asks (§5.1), still to weigh:* 34. `llm`'s request building
and answer parsing apart from the send, so `http` can carry it (high);
35. a table's subject as a field (`g.rows`) and `clear(array)`; 36. Unicode
`upper`/`lower` and `is_upper`/`is_letter`; 37. `--check` resolving call
names against builtins and loaded libraries; 38. gpdf book layout and YAML
frontmatter (after 1.0, S).

34. **Ruled 2026-12-05: `llm.request` and `llm.answer`, `chat` built on
    them** (Matthew: "yes"). Measured first: gProperties (src/llmwire.bas)
    and scifi-writer (src/model.bas) had each copied llm.bas's request
    building to send over `http`. `llm.request(m, system, messages)` is the
    request record http.start and webclient take; `llm.answer(m, response)`
    is what chat answers, a status other than 200 refused naming it; retries
    and replay stay chat's. Held by run_llm_transcript's split tier, each
    against chat itself. BUILDING IT FOUND A DEFECT: a root program's
    function value called inside a library ran the library's function of
    that name (a test's transport called `answer` ran llm.answer), since a
    value with no library was resolved by the unqualified-call rule. Fixed
    (function_value_resolve: a value with no library is the root's), held
    by run_library_scope's owner tier in both lanes; DOGFOOD entry.

35. **Ruled 2026-12-05: a subject may be a field, and no `clear(array)`**
    (Matthew: "yes"). Measured first: `tree parts to show g.rows` was "unexpected
    `.`", so scifi-writer's handlers emptied and refilled a list in place
    (its replace_rows); `xs = []` already says "empty" wherever the variable
    can be reached, so reach was the problem, not a verb. The grammar's
    subject is a dotted path (window_subject, still zero conflicts); ui.c's
    one lookup walks it field by field; a missing step is refused naming the
    path. run_ui_children tier path, on every backend and the withheld pass:
    a handler and main each replace g.rows, a form folds into g.story.

36. **Ruled 2026-12-05: Unicode case, no is_upper/is_letter** (Matthew:
    "yes"). Measured first: upper("straße émile ΑΒΓ αβγ") was "STRAßE éMILE
    ΑΒΓ αβγ", "Émile" {caseless}= "émile" false, and the reference's own
    example claimed upper("café") was "CAFÉ" (it was "CAFé"). upper/lower
    now use the full case mappings and {caseless} the full folding, from
    src/unicode_case.h (tools/make_unicode_case.py, UCD 16.0.0 pinned),
    Final_Sigma the one context rule, malformed bytes kept. New suite
    run_unicode_case: the tables regenerated, by hand, an oracle of 9981
    cases against Python (5904 of them ones an ASCII fold gets wrong),
    compiled, valgrind. examples/unicode_case_test, which pinned the ASCII
    rule, rewritten. `c != lower(c)` answers "a capital"; is_* can come in
    1.x without a break.

37. **Ruled 2026-12-05: --check resolves every call** (Matthew: "yes").
    Measured first: `int(3.7)`, `hex(255)` and `stats.meen(xs)` passed
    --check, exit 0, and the run failed at the first. After every library is
    registered, check_calls reads each file's tokens: `name(` must be a
    builtin of this build, the file's own function (declared anywhere in it),
    the root's (from a library), or a name the file uses as a value; `lib.x(`
    must be a function of a loaded gBASIC library. Native verbs, methods,
    window parts, locks, modifier and policy declarations, `library` blocks
    in a root file and `use` are left alone. The first draft reported 5,526
    calls across the tree, nearly all false (a script's functions below the
    line, a library's private ones: taken from tokens now, not the
    registry); the corpus is now 1,410 files with one report,
    examples/add_uses_test.bas's `add`, which has no `load` on purpose.
    run_check tiers calls, agree (each report raises the same when run) and
    corpus.

38. **Ruled 2026-12-05: after 1.0** (Matthew: "yes"). gpdf book layout
    (`gpdf.flow`, running heads, hyphenation) and a YAML reader for
    frontmatter are new library functions, additive at any time; neither
    touches the language or a name 1.0 promises. scifi-writer keeps its own
    page loop and `key: value` reader meanwhile. **The §5.2 list is closed.**

**Looked at and left alone, with the reason:** names mirroring an outside
standard (`exec`/`query`, HTTP's `reason`, Python's `stdev`, BASIC's
`left`/`mid`); `len` and `count` (both too widely used; documented as the
same); `max_rows` and ldap's `limit` (one raises past the cap, one cuts);
`has`/`contains`/`exists` (three questions); the four serializers (their
jobs differ); `quantile` 0-1 beside `percentile` 0-100 (deliberate); safety
defaults (loopback binds, smtp and net verifying, duplicate JSON keys
refused, unknown options refused, `zip.extract` not overwriting).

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

## 7. The source file extension: `.gbas` (ruled 2026-12-12)

Matthew: "The `.bas` extension has been a concern for me and I wonder if we
should adopt a new extension. I mean, read `.bas` still but start defaulting to
something new, perhaps." **Ruled: `.gbas` is the default; `.bas` and `.gb` are
read for good.**

**What the measurement said before the choice.** `.gb` already existed and was
already half-adopted: both extensions ran, the VS Code extension claimed `.gb`
alone and documented `.bas` as the one you opt into per workspace, and Kate took
both. But a LIBRARY could only ever be a `.bas` file -- `library_filename` built
exactly `NAME + ".bas"` and the directory search skipped everything else -- so a
new default extension was never a cosmetic change: it is a change to how `load`
resolves. The tree held 1,915 `.bas` files to 20 `.gb`, and README, the tutorial
and the reference said `.bas` 99 times between them and `.gb` not once. The MSIX
declares no file-type association at all, so the Windows cost of the change was
zero on the day it was made, and would stop being zero the moment a listing went
live -- which is why this was a question to settle before 1.0 rather than after.

`.gbas` over `.gb` because `.gb` is the Game Boy ROM extension (and `.gbs`,
`.gbc` are Game Boy Sound and Color); over `.bas` because that one belongs to
VB/VBA, QB64 and FreeBASIC at once -- run_ksyntax measures the consequence
every run: **`*.bas` is claimed by two definitions on this machine and a lookup
by extension picks FreeBASIC.**

**What it means.** A gBASIC source file is `.gbas`. `load util` reads
`util.gbas` and then `util.bas`; where both sit in one directory the `.gbas` one
is used and warning 2103 names the other, which is the rule a local library
shadowing the standard one already follows. `.gb` still runs as a program and is
still highlighted, but it was never a library spelling and still is not.
The list lives in **include/source_ext.h**, in one place, because five files
asked the question with a hand-written `strcmp(path + len - 4, ".bas")`.

**What deliberately did NOT move.** The standard library is still
`stdlib/*.bas`, and so are the examples (bar one, kept as a demonstration), the
tests and the books: `.bas` is read for good, so renaming 1,915 files buys
nothing a reader can see and would move every `.err` golden that pins a
`stdlib/<lib>.bas` line, the install glob, the tarball's sweep, the roster check
and the books' text. Whether gBASIC's own libraries should be renamed is a
separate decision, with that cost attached.


## 8. Platform behaviour promised at 1.0 (ruled 2026-12-15)

Matthew's seven platform rulings are recorded with their rationale in
docs/windows_port_status.md §50. Four of them settle PERMANENT semantics rather
than implementation, so they belong in the inventory of §3: these are the lines
a 1.0 program may depend on, and §2's rule governs any later change to them.

**The governing principle:** a gBASIC business application behaves identically
across supported platforms wherever the LANGUAGE has control over that
behaviour. A genuine operating-system limitation is an acceptable platform
difference provided it is documented. Where programmer intent is unambiguous,
gBASIC is forgiving rather than strict.

| Promised | What it means | Held by |
| --- | --- | --- |
| A glob pattern's separator | `/` everywhere, and `\` ALSO on Windows, normalised before matching. `/` is the canonical portable spelling. | tests/run_glob.sh (both separators and mixed) |
| A glob pattern's escape | **The bracket class, and only it**: `[*]`, `[?]`, `[[]` match those characters literally, identically on every platform. `\` is NEVER an escape in a glob pattern. | tests/run_glob.sh |
| The zone precedence | explicit zone given to the operation, then (reserved: an application override), then `TZ`, then the operating system's zone -- the same order on every platform, resolved through ICU. | tests/run_utc_clock.sh, tests/run_dates.sh |
| An invalid zone | always detected and refused, never a valid-looking wrong time -- including ICU's unknown-zone fallback, and including a `TZ` that names no zone. | tests/run_utc_clock.sh |
| `process.exec` | process REPLACEMENT: the pid does not change. Unavailable on Windows, refused by name, because CreateProcess-plus-wait would change the pid and so change what a supervisor sees. | tests/run_process_exec.sh |
| `process.info(pid).command` | guaranteed for the CURRENT process on every supported platform; for another process, the command where the platform says and `unknown` where it does not. | tests/run_book_gaps.sh (G64) |
| An orderly shutdown | exit status 0 means a shutdown completed in order. A failed or incomplete one stays distinguishable from it. | tests/run_web_pool.sh |

**WHY THE GLOB ESCAPE IS WRITTEN DOWN HERE AND NOT LEFT IMPLICIT.** Accepting
`\` as a Windows separator and later adopting `\` as an escape would collide
permanently: `\*` would mean "separator, then anything" on Windows and "a
literal asterisk" on POSIX, for good, and §2 would forbid fixing it. The
collision is avoidable at zero cost because the escape already exists and is
the bracket class -- measured 2026-12-15 against files named `star*file`,
`qm?file` and `[brack`, where `*[*]*`, `*[?]*` and `*[[]*` each match exactly
their own file. Recording the mechanism now is what makes the separator ruling
safe forever, which is the whole purpose of this document.

**The one reserved slot.** The zone precedence names an application-level
override as level 2. There is none today (measured: no `set_zone`, no
application default, no `GBASIC_TZ`), and none is added for 1.0, because adding
a verb to fill a slot is exactly the kind of public API this document exists to
slow down. The slot is reserved so a later release may fill it under §2's rule
without the precedence itself changing.
