# DOGFOOD.md — gBASIC friction log

Append-only. When writing gBASIC (a human, Claude Code, or Codex) hits a surprise,
a limitation, a bug, or a missing feature and has to work around it, add an entry
here **before continuing**. Newest at the bottom. Do not edit or delete past
entries; when something is later fixed, add a *new* entry (or a `Status:` update
line) rather than rewriting history.

This is a chronological **log**, not the reference. The systematic "gBASIC is not
QBasic/VB" catalog lives in `docs/ai/UNLEARN.md`; the error catalog in
`docs/ai/ERRORS.md`; the blessed idioms in `docs/ai/COOKBOOK.md`. Log entries may
name a quirk, but the durable explanation belongs in those files.

## Entry template

```
## <YYYY-MM-DD> — [human|CC|Codex] — while: <what you were doing>
- **Type:** language-surprise | bug | missing-feature | perf | doc-gap
- **Severity:** low | medium | high
- **What:** <what actually happened, with a minimal snippet if useful>
- **Workaround:** <what you did instead — or "resolved in <commit>">
```

---

## The open ledger

The log below is APPEND-ONLY and long on purpose — it is the record of what
building on gBASIC actually cost, and the resolved entries are where the
lessons live. This section is the part you act on: every currently-open item,
one line each. Maintenance rule: filing a new OPEN entry adds a line here;
resolving one strikes it and adds a RESOLVED note at the entry. Entries not
listed here are resolved or absorbed into doctrine (UNLEARN/ERRORS/reference),
and the stale-looking ones carry a Status line saying what overtook them.

### OPEN NOW — the whole of it, 2026-10-13

Audited by MEASURING every live claim rather than reading it. The ranked list
below holds 52 items of which **50 are struck**, so "the part you act on" had
become 800 lines of archive with the live items buried in it — and one of the two
that still read as open had in fact been fixed.

**Items 2, 3 and 4 were closed on 2026-10-13/14**, and **assessing item 1 turned
up a fifth that is sharper than any of them** — `DECODE_MAX_DEPTH` is above the
stack's real limit below ~2.5 MB, which is a REMOTE crash, demonstrated. So the
live list is:

| | what | where |
|---|---|---|
| — | ~~**A field written to a record PARAMETER and read back in the same function draws no warning**, though the caller never sees the write (a parameter is a copy). Warning 2125 covers only a write nothing reads afterwards. Rule 14 on the card says "change a field of a shared record", which reads as "a record you were passed". Workaround: return the changed record and assign it.~~ **FIXED 2026-11-29** (Matthew): 2125 is "never handed back" now, so a field or element read back no longer keeps it silent; only a use of the parameter as a whole (returned, passed on, assigned, a method's receiver) does, and writes inside a loop are judged. A routine gate found it in no library or example. Rule 14 names both cases, with a tested pair for the parameter. Held by `tests/run_warning_model.sh` (warn_param_copy) and `tests/run_rules_card.sh`. | 2026-11-28 entry (column) |
| — | ~~**`gbasic --doc` has no entry for `csv.records`, and `--doc sort` lacks `by:`/`descending:`**: both live in reference.md under `####` headings, which src/docindex_gen.c does not index, so the binary an agent is told to ask first cannot answer. Workaround: read reference.md.~~ **FIXED 2026-11-28**: a heading whose code spans name a call is that call's entry too (src/docindex_gen.c), its section to the next heading, so `--doc csv.records` and `--doc csv.columns` answer and `--doc sort` shows `by:`. Held by `tests/run_self_doc.sh`. | 2026-11-28 entry (benchmark) |
| — | ~~**docs/statistics_design.md §4 shows frame calls that do not parse**: `frame.filter(df, function(row) ... end function)` and `frame.join(left, right, on: "id")`; gBASIC has no inline function or named argument. Workaround: pass a named function; `frame.join(left, right, "id")`.~~ **FIXED 2026-11-28**: the three examples pass a named function and `frame.join(left, right, "id")`. | 2026-11-28 entry (benchmark) |
| — | ~~**A parameter holding a function value loses a call of its name to a user function of that name**: `function call_it(f)` / `return f()` runs the program's own `f`, not the one passed. The precedence is documented and the builtin form warns (2026-08-28); this form is silent.~~ **FIXED 2026-11-27** (Matthew: "let the variable win"): a variable holding a function value is what a call of its name reaches, ahead of a builtin or a function, so warning 2102's builtin form is gone; a variable holding anything else changes nothing. Held by `tests/warning_model/builtin_shadow_value.bas` and `tests/jit/{calls,values}.bas` (compiled). | 2026-11-27 entry (db["name"]) |
| — | ~~**`xml.find_all(node, "a/b")` collects only under the first `a`**: two `<s><n/></s>` answer one for `"s/n"`, where the reference says "all matches". A path through repeated elements misses all but the first. Workaround: walk the path a step at a time, taking every match at each.~~ **FIXED 2026-11-09**: each step is taken from every element the step before reached, so `find_all` answers every element the path reaches in document order, and `find` the first of them (it too had missed an `n` only a later `s` held). A path over 1023 bytes or 64 steps, which was cut short in silence, is refused. Held by `examples/xml_find_paths_test.bas` in `tests/run_examples.sh`. | 2026-11-08 entry |
| — | ~~**`load xlsx` says "library not found: xlsx"** where `xlsx` needs no load at all (`xlsx.new()` just works), and `load sqlite` is required beside it: the refusal reads as "this build has no xlsx", which is false, and nothing says which modules need `load`. Workaround: drop the line. The message could say xlsx is built in and needs no `load`.~~ **FIXED 2026-11-18**: a `load` naming a module that needs none (`xlsx`, `money`, `ui`, ...) says "xlsx needs no `load`: it is part of gbasic, not a library file. Remove this line"; a name that is neither still says "library not found". Held by `tests/negative_load_native` in `tests/run_negative.sh`. | 2026-11-16 entry |
| — | ~~**A `gosub` inside an `if`, `while` or `for` returns past the whole statement**: `if c then` / `gosub s` / `print "a"` / `end if` / `print "b"` prints only `b` after `s` returns, and a `gosub` in a `while` body ends the loop. The return point is kept by the function body's loop, which sees the compound statement as one statement, so `return` resumes after it. Classic BASIC resumes at the line after the `gosub`. No error, no warning.~~ **FIXED 2026-11-23** (Matthew: a `gosub` comes back to the next statement, wherever it is): the gosub statement runs its subroutine over the body's own loop calls and is done at its bare `return`, so a goto, an absorbed raise, `return value`, a nested gosub and running off the body's end behave as before, and a `break` in the subroutine is still refused rather than breaking the loop around the gosub. Held by `examples/gosub_and_for_counter_test.bas` in `tests/run_examples.sh`, and compiled by `tests/jit/flow.bas`. | 2026-11-22 entry |
| — | ~~**`print f()` where `f` calls `exit(n)` prints `nothing`** before the program ends with status n: the call's value, once the program has stopped, is the `nothing` a stopped call answers, and the `print` that called it printed it. G48 had stopped the statements after an exit, not the one that called it.~~ **FIXED 2026-11-23**: a `print` whose value was evaluated as the program stopped prints nothing. Held by `tests/exit_shapes/printcall.bas` in `tests/run_core.sh`. | 2026-11-23 entry (print) |
| — | ~~**Assigning a `for` counter inside the body does not change the next pass**: `for i = 1 to 10` / `i = i + 3` / `print i` prints 4 to 13 (ten passes), where classic BASIC prints 4, 8, 12. The count is kept apart from the variable and written to it at each test. Nothing says so either way in the reference; the interpreter's own comment claimed the BASIC behaviour.~~ **FIXED 2026-11-23** (Matthew: moving the counter ahead or back is a feature): each step starts from the variable, so `i = i + 3` prints 4, 8, 12; an exact counter stays exact (a finer decimal widens its scale), and a counter the body made text is refused at the step, naming it. Held by `examples/gosub_and_for_counter_test.bas` in `tests/run_examples.sh`. | 2026-11-22 entry (for) |
| 10 | **A program cannot read a file's access-control list**, so a library whose protection IS the ACL cannot verify it. `permissions` answers a POSIX mode — and on Windows synthesises that mode from the read-only attribute alone (`0666`, or `0444` when set), while `chmod` there can express only the owner write bit and warns (2114) saying so. The runtime DOES apply a protected owner-only DACL at creation (`src/platform_win32.c`, `owner_only_attributes`, behind `temp_file`/`temp_dir`), so a key file written through `temp_file` + `atomic_replace` is owner-only on Windows; what is missing is the question, not the mechanism. The consequence for `identity_keys_local`: on POSIX it re-checks the mode on every read and refuses an exposed key file, and on Windows it cannot, so **a key file whose permissions changed after it was written goes unnoticed there**. Wanted as a 1.1 filesystem/runtime enhancement: native ACL inspection — enough to answer "is this file's ACL protected, and does it grant anyone but me" — and with it the re-verification of an existing key file, which is the half the creation-time DACL does not cover. | 2026-12-29 entry |
| 9 | **Two exact decimals that differ only past a double's 17 digits share an index key**: G-SQL keys a decimal by its nearest double, so a UNIQUE index refuses `0.100000000000000001` beside `0.100000000000000002`, and `ORDER BY` through that index ties them. Answers through an index are still right (the condition is checked on every row). By design, since gBASIC compares a decimal and a double as doubles, which no byte order can follow exactly (`docs/exact_decimal_design.md` §6). **Kept for 1.0 (Matthew, 2026-12-08)**, after the alternative was costed: a tie-break suffix on a decimal's key would make every number seek a scan of the keys sharing its double, UNIQUE a comparison by gBASIC's `=` within that group, a rebuild of every number index at open, and GROUP BY, DISTINCT, joins and partitions (about 20 sites that use key bytes as a value's identity) group by exact value, separating a decimal from its nearest double; two to three days, a format change. Only reached past 17 significant digits. | 2026-11-08 entry |
| — | ~~**`gpdf.save(d, path)` as a statement draws warning 2101**, "the result of 'save' is discarded; a gBASIC function cannot change its caller, so an update returns the new value...": `save` returns the bytes it wrote, so the warning fires on the ordinary call and explains a mistake that was not made. Any library function returning something informational does the same.~~ **FIXED 2026-11-09** (Matthew): `gpdf.save` returns `nothing`; the size is `file_size(path)`, exactly, and a failed write raises. The warning stays as it was, right for a dropped update. Held by `tests/run_gpdf.sh`, whose demos now save as a statement and print `file_size`. | 2026-11-09 entry |
| — | ~~**`xml.parse` drops an entity reference in silence**: `<!DOCTYPE a [<!ENTITY y 'Y'>]><a>&y;</a>` parses as an empty `<a>`, no error. Safe against XXE, but silent data loss; an error naming the DTD, or a `refuse_dtd` option, was asked for (Transward M31).~~ **FIXED 2026-11-09** (Matthew: give proper errors): a DTD entity in text is still never expanded, and the parse now raises naming it and its line ("xml: line 1 uses the entity &y; in text, which the document's DTD declares, ..."), as do `parse_file`, `xml.read` and `xml.subtree`. In an attribute libxml2 expands it, so nothing was lost there. Held by `examples/xml_refusals_test.bas` in `tests/run_examples.sh`. | 2026-11-08 entry |
| — | ~~**`rsa_from_pem` given a CERTIFICATE says** "no RSA key could be read (an encrypted key needs its passphrase)", which points at a passphrase rather than at the certificate; `x509_parse` is requested (Transward M31 §10).~~ **FIXED 2026-11-08**: `x509_parse` shipped, and `rsa_from_pem` given a certificate now says "that text is an X.509 certificate, not a key; x509_parse(text).public_key is the key it holds". Held by `tests/run_xml_sign.sh` (tier x509, text that is neither keeping the passphrase message as the control). | 2026-11-08 entry |
| — | ~~**`xml.text` of `unknown` answers `""`**: `xml.find(t, "c")` misses when `c` is not a direct child (a path is a chain of CHILD names), answers `unknown`, and `xml.text` of that is the empty text with no error, so a lookup that missed reads as an element with nothing in it. Met as a digest comparing `false` (2026-11-08 entry).~~ **FIXED 2026-11-09** (Matthew: give proper errors): `xml.text` of `unknown` raises, saying a find that matched nothing answers unknown, and of any other kind but an element or text raises naming the kind. `stdlib/insiders.bas` and `ownership.bas` decided a miss through it, and now check `is_unknown` first. Held by `examples/xml_refusals_test.bas`. | 2026-11-08 entry |
| — | ~~**`-(2 hours)` is refused** ("arithmetic operator '-' expected number but got duration") where `0 seconds - 2 hours` answers `-2 hours`: subtraction takes a duration and negation does not. Workaround: `0 seconds - d`.~~ **FIXED 2026-11-09**: `-d` negates each field, so `-(90 minutes)` is `-90 minutes`, and equals `0 seconds - d`. Held by `examples/duration_sign_scale_test.bas` in `tests/run_examples.sh`. | 2026-11-08 entry |
| — | ~~**`(1 second) * 2.5` is `3 seconds`, with no warning**: a duration scaled to a fraction of a second is rounded, half away from zero, in silence (`(1 hour) * 0.5` is exactly 30 minutes). Seconds are the resolution by design; changing the value without a word is the surprise.~~ **FIXED 2026-11-09**: a scaled duration that is not a whole number of seconds is refused ("that duration would be 2.5 seconds, and a duration holds whole seconds; round the seconds first, such as (1 second) * round(n)"), as a month scaled to a fraction was. `(1 hour) / 3` is still 20 minutes. Held by `examples/duration_sign_scale_test.bas`. | 2026-11-08 entry |
| — | ~~**`qt.run()` from inside a function silently starves every loop-delivered source.**~~ **FIXED 2026-11-08** by `wait until`'s delivery rule (`docs/watch_scope_design.md` §4): a delivery by the event loop fires every live frame's watches, so it no longer depends on the global frame being current. Held by `tests/run_watch_scope.sh` (tier qtrun, the top-level form as the control). | 2026-10-19 entry |
| — | ~~**A deeply nested value segfaults at teardown**~~ **DOCUMENTED AS AN ACCEPTED LIMITATION 2026-10-14**, with the numbers re-measured at a PINNED stack: ~43,000 levels at 8 MB, records and arrays alike, and 60,000 releases cleanly at 64 MB — so it is a fact about `ulimit -s`. It has a probe in `run_limitations.sh` now, with the 64 MB run as the control, so it goes red if anybody fixes it. | accepted limitations |
| — | ~~**`watch` inside a function registers nothing, and says so only with an unlocated line on stderr**~~ **FIXED 2026-11-07** (Matthew's model): a watch belongs to the frame that declares it, sees its locals, and ends when it returns; a watch in a function on anything but its own variables is refused, located (`1003`). `docs/watch_scope_design.md` §3, held by `tests/run_watch_scope.sh`. Event sources in a function wait for increment 2 (`wait until`). | 2026-11-07 entry |
| — | ~~**A library's top-level statements are silently not run.** A `print` or `counter = 5` at the top of a `library` block does nothing, and a function there reading `counter` raises `undefined variable`. No warning, unlike `2106` for statements beside a `program` block. So a library cannot hold initialised state or a top-level `watch`. Workaround: a function that returns the state, called by the program.~~ **FIXED 2026-11-09**: a statement that is not a declaration (`load`, `function`, `modifier`, `database`, `sql`) at a library's top level is refused when the library is loaded, at its own line in the library's file, before the program runs, with advice by kind (a `watch` goes in the function that wants the deliveries, an assignment becomes a function returning the value). Every stdlib library still loads. Held by `tests/run_library_scope.sh` (tier "a statement at a library's top level is refused"). | 2026-11-07 entry |
| 5 | ~~**`DECODE_MAX_DEPTH` is unsafe below a ~2.5 MB stack**~~ **CLOSED 2026-10-14** — the bound is DERIVED from `getrlimit(RLIMIT_STACK)` now, `min(10000, stack_KB * 2)`, so it is unchanged at the 8 MB default and drops instead of the process below ~2.5 MB. The remote demonstration re-run against the fix: HTTP 200 and the listener alive at `ulimit -s 2048`. | 2026-10-14 entry |

The two were one disease seen from both ends — recursion depth bounded by
constants chosen against one machine's `ulimit -s`. Item 5 is fixed at the root
by asking the machine instead of guessing, and item 1 is **documented rather than
fixed**: nothing a program READS can reach it, so it takes a construction loop of
the program's own, and making the release iterative is surgery on the runtime's
most ownership-sensitive function. **So this index was EMPTY from 2026-10-14**,
for the first time since it was written, until the Qt event-loop item above was
found on 2026-10-19 while building §0.25. The accepted-limitations section below
is where the teardown item lives, and it is machine-checked there. Its "where"
column pointed at a *2026-10-12 entry* in this file that **did not exist** — that
measurement was recorded in `docs/exact_number_design.md` and never logged here,
so the index built to stop live items going stale shipped with a dangling
pointer of its own. A pointer in a table is only as good as the thing it names.

**AND THAT IS WHY THIS TABLE IS MACHINE-CHECKED NOW TOO**, as of 2026-10-19.
`run_limitations.sh`'s COVER tier read only the accepted-limitations bullets, so
the one region this file calls "the part you act on" was the region nothing
checked — and this very audit found that one of the two rows which still read as
open had in fact been fixed, which is exactly the rot a probe prevents. Every
LIVE row here must now be claimed by a probe that asserts the defect STILL HOLDS,
so a row goes red when somebody fixes it rather than sitting here claiming to be
open.

| | what | where |
|---|---|---|
| 1 | **A deeply nested value segfaults at teardown** — ~50 000 for a record, ~100 000 for an array, *at an 8 MB stack*; it exits 0 at 64 MB, so the depth is a property of the stack and not of the language. The one depth a program cannot defend against, because the crash is in letting the value go. | ranked item 0 |
| 2 | ~~**Exactness stops at the operators.**~~ **CLOSED 2026-10-13** — increment 5 shipped: `pow mod sum min max median percentile quantile abs floor ceil round sign` and the counting builtins, plus `sort`, which turned out not to ORDER two exact integers at all. The rule in this line is the one that was implemented, and it found nine sites the increment's own list had missed. | 2026-10-13 entry |
| 3 | ~~**`has_builtin("warning")` is false**~~ **CLOSED 2026-10-14** — answered from `dispatch_only[]`, which only `gbasic_has_builtin` reads, so the name is answered for WITHOUT the parser learning it. That is why this one could not follow the other three into the registry: registering it would cost `warning` its soft name, and the soft name is what bought the whole warning channel zero reserved words. | 2026-10-11 entry |
| 4 | ~~**`notation` loses datetime precision**~~ **CLOSED 2026-10-14** — re-measured first, as this line said to, and the defect reproduced exactly on 0.8.0: 3 of 6, the year raising and hour/minute silent. The report's two-line fix is what shipped. **My first re-measurement said all six were fine** — it built its probes with `{datetime}`, which forces second precision at construction, so the input had already lost the thing the probe was looking for. | 2026-10-11 entry |

One item was filed on **2026-10-15** while building the recursive glob and is
live:

| | what | where |
|---|---|---|
| 6 | ~~**A directory entry has no path relative to the directory listed.**~~ **FIXED 2026-11-20**: every entry carries `relative`, the path under the directory listed, joined with `/`, the same with a trailing `/` on the root; `tests/run_glob.sh`'s oracle tier reads it against bash's globstar over twelve patterns. The rest is the history: With `files(d, "**/*.xlsx")` the record carries `name` (the basename, which collides across subdirectories) and `path` (the whole path), and the thing an archive step needs — the path *under* `d`, to mirror a source tree — has to be recovered by string surgery against `d`, which breaks on a trailing slash. | 2026-10-15 entry |

A second was filed the same day while writing the `stem` fixture:

| | what | where |
|---|---|---|
| 7 | ~~**A VB/QBasic trailing-underscore continuation is diagnosed by naming the next line's token.**~~ **FIXED 2026-11-20**: a parse error on the line after a `_` standing alone at a line's end now says it is VB's continuation and what to do in brackets and out; `_` and `my_` stay names. Held by `tests/run_qbasic_diagnostics.sh` (tier 1d). The rest is the history: `a = [ "x", _` / `"y" ]` reports *unexpected STRING*, which is about the one token that is not the problem; neither message mentions `_`, and inside brackets the remedy is to delete it because the newline already continues. Needs its controls measured, since `_` is a legal identifier. | 2026-10-15 entry |

A third was filed the same day while settling §7's partial-upload question:

| | what | where |
|---|---|---|
| 8 | ~~**`lock(f)` has no non-blocking form**~~ **FIXED by 0.11.0, struck 2026-11-20**: `lock(f, { wait: false })` answers `false` at once when another process holds it (`docs/reference.md`, measured 2026-11-20; held by `tests/run_book_gaps.sh`, a try-lock against a second process). The rest of this row is the history: a program cannot ask *"is another process writing this?"* without committing to wait — measured, a reader blocked **2.91 s** against a holder that held for three. That is the only sound readiness check for a file still arriving (a stability window is a race, measured losing three times in one 2.8 s upload), and as a probe it is unusable: a scan of a thousand dropped files stalls on the first one. The reference also did not say `lock` waits at all, which made a hang the undocumented outcome; that sentence is added. | 2026-10-15 entry |

Two were filed on **2026-10-15** while building `intake` and are live:

| | what | where |
|---|---|---|
| 9 | ~~**`lock(f)` has no non-blocking form**~~ **FIXED, struck 2026-11-20**, as item 8; `intake` is one run at a time because of it, and a queue of workers over one ledger is not expressible. | 2026-10-15 entry |
| 10 | ~~**A qualified call into a library that is not in scope says the library "does not define" the function.**~~ **FIXED 2026-11-20**: when the calling library's own file loads that name above its `library` block, the call names that line ("library `outer` cannot see `dep`: its `load dep` (./outer.bas:1) is outside the `library` block ... move it inside the block"); a function the library truly lacks keeps "does not define". Held by `tests/run_library_scope.sh` (tier "a library's own load outside its block is named"). The rest is the history: It does; it is not visible from there. The message sends the reader to the innocent file, and the shape that produces it — a library whose own `load` sits at the top level instead of inside its block — WORKS for any caller that happens to load the same dependency. | 2026-10-15 entry |

One was filed on **2026-10-16** while building `intake` increment 2:

| | what | where |
|---|---|---|
| 11 | ~~**No way into a `duration` from a computed number of seconds.**~~ **FIXED 2026-11-20**: `{duration}` takes a number of whole seconds (as `(1 second) * n` makes it) or a duration's text as gBASIC prints it; held by `examples/duration_modifier_test.bas` in `tests/run_examples.sh`. The rest is the history: `n seconds` with a variable is a parse error and there is no `{duration}` modifier, though `{date}`, `{datetime}`, `{time}`, `{file}`, `{dir}` and `{USD}` all exist — a hole in the typed-modifier family exactly where a value arrives as a number out of storage. `(1 second) * n` works and nobody would guess it. | 2026-10-16 entry |

Two more were decisions rather than work: ~~the **absence-coercion warning** is
measured and deliberately unshipped pending a ruling~~ **DECLINED 2026-12-05**
(docs/compatibility_1_0.md §5.2 question 33, Matthew: "yes"): it fired on
correct code at 8 sites of 10, since showing that something is absent is an
idiom, and the case that matters -- an aggregate skipping absent values -- is
warning 2111's (docs/bulk_data_design.md); and **`{trimmed,upper}=`**
is answered — a clause chains with `;` and has since 2026-10-03.

Everything else in this file is history, and deliberately so. The eight bullets
under *accepted limitations* are machine-checked by `tests/run_limitations.sh`,
which goes RED when one gets fixed, so they cannot go stale unnoticed — and
since 2026-10-19 so is the **live list** above. The live rows of the ranked
table in this section are **not** probed, which that suite says in as many
words rather than leaving it to be noticed.

### Open — worth fixing (ranked)

-4.5. ~~**xlsx and xml are in NEITHER published download.**~~ **CLOSED
   2026-10-11** by linking libxml2 and zlib STATICALLY into both release tiers,
   which is what the Windows build has done since M3. `windows_port_plan.md` §4
   called that "the strongest single argument for a Windows build existing" on
   the grounds that the Linux tarballs cannot — and nothing about static linking
   is Windows-specific; the Linux exclusion was reasoned from DYNAMIC linking
   and never re-asked. Measured: lean goes 820K -> 2.2M binary and ~800K -> 1.5M
   tarball, `DT_NEEDED` STAYS `libc`/`libm` (libz.so.1 *left* it), glibc floor
   stays 2.34, and the unloadable set goes **21 -> 16 on lean and 13 -> 6 on
   full**. Verified by extracting the real artifacts on bare ubuntu:22.04,
   debian:12 and fedora:41 and parsing XML, opening a workbook and
   round-tripping compression with no packages installed. All four copies of the
   §4 claim are struck. See `docs/dependency_linking_design.md`.

-4. ~~**13 of 65 libraries cannot be loaded on the published `-full` archive.**~~
   **CLOSED 2026-10-11.** Confirmed exactly (21 on lean), the per-library
   dependency is now derived from the libraries' own `load` lines, declared in
   `docs/reference.md`, gated both directions by
   `tests/run_library_tiers.sh`, and MEASURED by the release build, which
   refuses to publish an archive whose unloadable set is not what the
   derivation predicts. Rebuilding the release with those libraries on was
   refused with a measurement: libpq, unixODBC, OpenLDAP and GTK are absent
   from an ordinary machine, and a `DT_NEEDED` on an absent library means the
   binary does not start at all.

-3.5. ~~**`has_builtin` is tier-blind.**~~ **CLOSED 2026-10-11.** The registry
   is compiled conditionally, so it answers for THIS build; three
   key-derivation builtins it had never held were added (DOGFOOD 46's
   direction); and `compress`/`uncompress` now refuse cleanly instead of
   vanishing, zlib having been the one optional family whose name test sat
   inside its own `#if`.

0. **A deeply nested VALUE segfaults the interpreter at teardown** — the one
   item in this list still open. First measured 2026-10-11: a record nested
   22 000 deep (40 000 for arrays) builds fine, the program prints its answer and
   succeeds, and then exit 139 on the way out.

   **RE-MEASURED 2026-10-13, and the NUMBERS were stale while the defect was
   not.** On this machine 22 000 (record) and 40 000 (array) now exit 0; a record
   needs ~50 000 and an array ~100 000 to crash. The signature is unchanged — the
   answer is printed, then 139 on the way out. **And the threshold is a fact
   about the STACK, not about gBASIC**: the identical 50 000-deep record exits
   139 at the default 8 MB `ulimit -s` and **0 at 64 MB**. So no depth in this
   entry is a property of the language, and a figure quoted without its stack
   limit says nothing — which is why the original numbers drifted without
   anything changing in the interpreter.
   Recursive `value_free` over the structure, almost certainly. The reason it is
   ranked rather than filed under "measured, no action": it is the one depth
   limit a program **cannot** defend against, because every refusal a library
   can issue happens after the value exists and the crash is in letting it go.
   Any reader building a value from untrusted input must bound depth *while
   parsing*. See the 2026-10-11 entry.

-3. ~~**`xml.parse` gives a node no POSITION.**~~ **CLOSED 2026-09-20.** A node
   now carries an exact `line` and a `byte_start`/`byte_end` range under
   `xml.parse(text, { positions: true })`, and the streaming reader's `line` --
   which was **wrong**, not missing, reporting the parser's input cursor rather
   than the node -- reports the node's own line.
   **Three measurements decided the design, none of them guessable by reading.**
   libxml2 clamps a node's line at 65535 without `XML_PARSE_BIG_LINES`, failing
   by returning a plausible number. The reader's shipped `line` gave the same
   value for every event of a small document. And the DOM has no byte offset at
   all, so ranges come from a SAX pass running beside the tree walk rather than
   replacing it -- the walk's text handling (merged runs, conditionally dropped
   whitespace, skipped comments) is the subtle part, and every way of getting it
   wrong yields a plausible document.
   Ranges are **bytes** and named so: `mid` is codepoint-indexed and silently
   wrong on the first non-ASCII character, which is the defect this tree already
   records `finio` Phase 0 shipping.
   **`finio_camt` is migrated** and its locations now carry a line and a byte
   range beside the path and occurrence. The path did not become redundant: a
   byte range does not survive the document being reformatted and an XML
   document is reformatted by everything that touches it, so the two answer
   different questions and the location carries both.
   **AND THIS ENTRY WAS WRONG ABOUT `finio_ofx`.** It listed that adapter's
   private tag scanner as a cost of the missing position; reading its rationale,
   the scanner exists because OFX 1.x omits closing tags, so handing it to
   `xml.parse` would mean INVENTING TEXT and *"a byte offset into a document
   this library invented is not provenance"*. That argument is untouched by any
   of this. The scanner stays, and it walks the original bytes already, so
   offsets there are its own work rather than something it was blocked on.

-2. ~~**No sub-second clock a program can read.**~~ **NOT A GAP — RULED
   2026-09-12, the same day it was filed.** Second resolution is DELIBERATE:
   in business data processing it is all that is relevant, and gBASIC's
   programmer experience is meant to be business-oriented rather than
   technically distracted (Matthew). The case for changing it is weak on the
   filer's own evidence — the workaround (timing from OUTSIDE, against the
   wall clock) is the STRONGER oracle, not a concession, and the question a
   timer handler actually asks, "am I keeping up", is answered by the tick's
   `skipped` field with no clock at all. The asymmetry that prompted it — a
   program may ASK for a 0.5s interval and may not TIMESTAMP one — is now a
   stated principle in docs/timer_design.md §4 rather than an inconsistency:
   sub-second is about responsiveness, which is the machine's business, and a
   timestamp is about data, which is the enterprise's.

-1. ~~**`0 = "stop"` is TRUE, `1 = "1"` is FALSE, and `1 > "stop"` answers.**~~
   **RESOLVED 2026-09-05, same day.** It was a MISSING CASE in a uniform
   chain, not a design choice: `eval_comparison` gives every rich kind a
   `both` branch and a `mixed` branch — array, record, function, watcher,
   regex, gobject, gboxed, money, datetime, duration, nothing/unknown, eleven
   pairs — and STRING had only the `both` one, so a string met a number at the
   numeric fallthrough. The twelfth branch, written in the shape of the other
   eleven, is the whole fix. INSTRUMENTED FIRST, whole gate: 1,500 mixed-kind
   comparisons, 1,472 number-versus-boolean (a real coercion, kept and
   asserted as the control), 28 number-versus-string at two sites — and one of
   those was ALREADY WRONG, a corruption counter in run_xlsx.sh that would
   have counted a cell holding 0 as corrupt. Three perturbations red,
   including over-correction. Gate unchanged.
0. ~~**`pg` can neither return nor accept a native array, and said so
   nowhere.**~~ **RESOLVED 2026-09-05, same day.** Twenty-two array types read
   as gBASIC arrays (elements by their own type, so `int8[]` is strings for
   exactness; nested parsed, not flattened). An array PARAMETER is the
   ambiguity: JSON for `$1::jsonb`, a literal for `acl && $1`, different wire
   text -- so a statement carrying one is prepared and DESCRIBED, and each
   array is rendered by the type Postgres inferred for its position. Every
   jsonb call that worked before still gets JSON. 1.3x the cost of a bare
   query, only when an array is passed. The suite uses Postgres as the ORACLE
   (array_length/unnest read back what the server parsed); proven red on the
   backslash escape, where `back\slash` becomes `backslash` -- plausible,
   and invisible to anything but the oracle.
0a. ~~**A spawned actor cannot see a library loaded inside `program`, and the
   warning for the shape that works says the opposite.**~~ **RESOLVED
   2026-09-05.** `load` is a declaration now, hoisted from either position by
   ONE pass the parent and the actor child share — they used to run separate
   loops over different sets, with exactly complementary blind spots, which is
   why whichever position an author picked one process was missing the import.
   The warning is retired rather than reworded: it was true about the parent
   and blind to the child. `tests/run_pre_registration.sh` pins that the two
   share a pass and exercises both positions with libraries nothing else
   reaches.
1. ~~**No modulo**~~ **RESOLVED 2026-08-24.** `mod(a, b)`, FLOORED — which is
   what the hand workaround `a - floor(a/b)*b` computed, so the four libraries
   written against that advice keep their meaning. Diverges from QBasic's
   truncating `MOD` deliberately and loudly (UNLEARN, reference). `%` remains
   a separate decision.
2. ~~**`encode` emits bare `nan`/`inf` that its own `decode` rejects**~~
   **RESOLVED 2026-08-24.** `decode` accepts the four spellings `encode` emits
   (`inf`, `-inf`, `nan`, `-nan`), gated on the DIALECT parser — the wire
   parser stays RFC 8259 and refuses them, proved end to end by posting each to
   a running server. Taking the "accept" branch over the "refuse" branch
   because the dialect exists to round-trip and `serialize` already round-trips
   these; the strict encoder is the one that must refuse. Also: `-inf` decoded
   correctly the whole time by accident (strtod parses it), which is what makes
   this a bug and not a policy. `examples/encode_roundtrip_test.bas`.
3. ~~**No array concat**~~ **RESOLVED 2026-08-24.** `concat(a, b, …)`,
   variadic. Array `+` remains a separate decision.
4. ~~**`process.start` children outlive a SIGKILLed parent**~~ **RESOLVED
   2026-08-24.** The decision this was waiting on had already been made and
   written down: `docs/reference.md` says in bold that nothing the interpreter
   starts outlives it. So there is no deliberately-detached child to protect —
   an opt-in would have been a documented way to break a documented promise —
   and the only question was that the promise was enforced in a userspace
   teardown pass a SIGKILL skips. All three fork sites now arm PDEATHSIG between
   fork and exec. `tests/run_process_lifetime.sh`.
5. ~~**`xlsx.open` raises; batch tools cannot survive one bad workbook**~~
   **RESOLVED 2026-08-25.** `xlsx.try_open(path)` → `{ok, workbook, message}`,
   sharing ONE code path with `open` so the two cannot disagree about what is
   readable. The `list_files` half was a DOC gap, not a missing feature: the
   walk was always writable, just not on `list_files` — that one reports files
   only and cannot see a subdirectory at all, while `list(d)` on a `{dir}`
   reference answers `{name, type}` for every entry. Neither was documented in
   reference.md; both are now. `examples/xlsx_try_open_test.bas`.
6. ~~**Parse errors of the `dim x` class print to stderr and exit 0**~~
   **RESOLVED 2026-08-24.** Larger than filed: `yylex` hands bison a synthetic
   end-of-file for a token it cannot map, and wherever the grammar allows a
   program to end, bison ACCEPTS — so a top-level file was silently truncated
   at the bad token, the statements before it RAN, and the exit was 0. Not
   `dim`-specific (any unlexable byte did it) and not merely cosmetic (under
   `--json-diagnostics` the bare line was non-JSON in a JSON stream).
   `tests/run_parse_exit.sh`.
7. ~~**Doc-gaps, each cheap:**~~ **RESOLVED 2026-08-25.** All three written
   into `docs/reference.md`. The first turned out to be the smallest part of a
   bigger problem: the Modifiers section was stale from rc6 in three separate
   ways — it still described the paren spelling as merely deprecated, claimed
   parenthesized ASSIGNMENT modifiers were not deprecated (they were removed),
   and said modifiers do not apply to call results (they do). Every claim there
   is now checked against a running program.
8. ~~**No PBKDF2/scrypt in `crypto`**~~ **RESOLVED 2026-08-25.**
   `pbkdf2_sha256` / `pbkdf2_sha512` (RFC 8018) and `scrypt` (RFC 7914),
   returning raw key bytes. Verified against INDEPENDENT implementations
   (python3 `hashlib`, RFC 7914 §12), never against gBASIC — a KDF that agrees
   only with itself proves nothing, since a shared bug still round-trips and the
   key is simply weak. An empty salt is REFUSED; the cost parameters are not
   floored, because the published test vectors use deliberately tiny ones and a
   floor would make the implementation untestable against the vectors that prove
   it correct.
9. ~~**`crypto.json_encode` remains a separate flat encoder**~~ **RESOLVED
    2026-08-25.** Removed. Once `json_encode` became a builtin the library's copy
    was unreachable by the natural call — `json_encode(x)` resolved to the
    builtin, and the runtime warned on every `load crypto` that it was doing so.
    The DECODER stays and the reason is not symmetry: it reads attacker-supplied
    token payloads and accepts RFC 8259 only, where `try_decode` speaks the
    permissive dialect. Found while folding: that decoder **raised** on malformed
    input instead of refusing it — a denial of service on hostile input, not a
    rejection. `examples/crypto_json_hostile_test.bas`.
10. ~~**No record merge**~~ **RESOLVED 2026-08-24.** `merge(a, b, …)`,
    variadic, later-wins, shallow. Decided together with item 3 as the ledger
    asked: both are BUILTINS, and `+` on a container stays unanswered.
11. ~~**A discarded return value is silent**~~ **RESOLVED 2026-08-23** by
    PLAT-WARN: `unused-result` warns when a bare call discards a non-`nothing`
    return from a gBASIC function. Shipped as a runtime diagnostic rather than
    the parse-time one proposed here, because the runtime knows the actual
    returned VALUE — which is what lets `return nothing` (the void convention)
    be exempt by value and keeps `append`'s 1101 bare calls quiet.

13. ~~**`read` truncates binary at the first NUL**~~ **RESOLVED 2026-08-29.**
    `write` was always binary-safe, so anything holding binary could be
    written and silently read back short. One word: `value_string` ->
    `value_string_n` with the length already in hand.

12. ~~**`money` is exact in storage and lossy at every boundary**~~
    **RESOLVED 2026-08-29** across five phases (PLAT-MONEY 0-4): exact
    construction, integer-preserving arithmetic with checked overflow, currency
    identity with guard digits, dated FX, and allocation plus a `finance`
    library. Four defects were reported and nine were fixed — each phase made
    the next one reachable, which is the pattern worth remembering.

14. ~~**`if unknown then` raises, then runs the `else` anyway, exits 1, and
    cannot be caught.**~~ **RESOLVED, confirmed on 0.2.2 while drafting
    Chapter 7 of the beginner book.** It now raises `unknown cannot be used
    as a condition` and STOPS -- the `else` does not run -- and
    `on error goto next` catches it, with that sentence as
    `error.message`, resuming after the whole `if`. The silent step-over is
    gone. Struck here rather than left to look open, because a stale open
    line is what this ledger exists to prevent.

15. ~~**`not` binds tighter than `=`.** `not a = b` evaluates `(not a) = b`
    and prints `false` with no complaint. `reference.md` has no precedence
    table for anyone to check against.~~ **RESOLVED in 0.2.2** — `not` now
    binds looser than the comparisons, and `reference.md` publishes a
    precedence table that a tripwire reads back. Re-measured in the
    2026-09-22 Chapter 3 entry.

16. ~~**Two smaller surprises:** `round(x)` with one argument raises, and
    `--add-loads` did not add `load sqlite`.~~ **BOTH RESOLVED, CLOSED BY
    MEASUREMENT 2026-09-24.** `round(2.5)` answers 3 (noted in the 2026-09-22
    Chapter 2 entry) and `--add-loads` emits `load sqlite` for a program
    calling `sqlite.connect`/`sqlite.query` with no `load` at all. Neither
    needed a change today; the bullet had simply outlived the fixes.

17. ~~**A doc-gap cluster found by reading the documentation as a reader
    would.**~~ **RESOLVED 2026-09-19**, all nine, and re-verified 2026-09-24:
    the raise-cannot-be-caught passage is gone, both `file_type` passages say
    `unknown` and the binary agrees, the datetime row states the three §9
    deferrals as shipped, `COOKBOOK.md` has its `llm` entry, and `llm.local`'s
    base URL is an origin in all three places. TWO OF THE NINE WERE NOT WHAT
    THE REPORT SAID and are recorded as such in the detailed entry. The bullet
    here outlived its own resolution by five days, which is the rot this
    ledger exists to catch, one level up.

18. ~~**Three in the new prompt, found by replanning Chapter 1 against it.**~~
    **ALL THREE RESOLVED, THE LAST TWO CLOSED BY MEASUREMENT 2026-09-24.**
    `? x = 5` answers (already noted); `recover` restores a program as the
    NUMBERED ENTRIES it was typed as, so `delete 1` removes one line and not
    the program (measured: a three-line session recovers as 1/2/3 and
    `delete 1` leaves 2); and a typo at the prompt reports `<prompt>:1:1`,
    matching what the same typo reports in a file.

19. ~~**`gi` cannot call a class's static methods**, only namespace-level
    functions.~~ **RESOLVED 2026-09-23** (struck). A three-part name is a
    static: `gi.invoke("Gdk.Display.get_default")`,
    `gi.invoke("Gtk.StyleContext.add_provider_for_display", d, p, 800)`. The
    type may be an object, interface, struct, union or enum. Ancestors are
    deliberately NOT searched — a static belongs to the class that declares it.
    A method is refused with a pointer to `gi.call` and a constructor with a
    pointer to `gi.new`, the second because a constructor's returned reference
    (a `GtkWidget`'s is floating) is an ownership question this path has never
    had to answer and guessing is a leak or a double free rather than a wrong
    value. Studio can install one display-wide `GtkCssProvider` now instead of
    one per widget. See the 2026-09-20 and 2026-09-23 entries.

20. ~~**A gBASIC program that has ever taken a `lock` can no longer be seen
    to die by signal.**~~ **RESOLVED 2026-09-23** (struck). The handler
    restores the default disposition and re-raises, so the process really dies
    by the signal: measured, a locked child and an unlocked one both report
    `WIFSIGNALED=true, signal=15`, and a program that genuinely exits 143 still
    reports an exit. **The obvious version of the fix silently does nothing** —
    a signal is BLOCKED while its own handler runs, so `SIG_DFL` plus `raise`
    only marks it pending and the following `_exit` still wins; it must be
    UNBLOCKED first, proven by perturbation. Why it survived: bash reports
    `143` in `$?` for both cases, so nothing at shell level could see it.
    `tests/run_lock_signal.sh` uses `waitpid` directly.
    **AND THE CLEANUP TURNS OUT TO BE REDUNDANT** — see the entry below.
21. ~~**A multi-line string literal is legal in a file and unreachable at the
    prompt.**~~ **RESOLVED 2026-09-23** (struck). A quote is the third
    unfinished shape and the prompt waits for it, so the bench and the file now
    agree — asserted as that DIFFERENCE, the same two lines through both
    routes giving the same string. The reason it was missing is the reason the
    two bracket tiers could never have found it: the refusal comes from the
    LEXER, one stage before the parser would have asked for more input, and
    `diagnostics_say_incomplete` had only the parser's two messages in it. It
    is sound to read `unterminated string` as "give me the rest" because the
    lexer emits it at exactly one place, having run off the end of its buffer
    with a string still open. THE COST IS STATED RATHER THAN HIDDEN: the
    blank-line escape that gets a forgotten quote out is the one blocks and
    brackets already have, so a blank line INSIDE a multi-line string submits
    the chunk instead of becoming a paragraph break. The control that keeps the
    whole thing from being "the lexer stopped refusing" is a dangling
    backslash, which is not running out of input — the input continues, the
    escape is simply not one gBASIC has — and is still an error.
    **This also makes the book's Chapter 1 callout true**: `...` really does
    mean an opening quote or an opening bracket with no partner now, where it
    had been written against the parser's behaviour rather than the lexer's.

22. ~~**A mutating builtin that returns a value is a QUESTION at the prompt,
    so the mutation happens and the line is not kept.**~~ **RESOLVED
    2026-09-23** (struck). **MERELY** was the load-bearing word in the
    documented rule and the implementation never asked it: the discriminator
    was "did this line produce a value", which reads the answer half alone.
    The runtime raises the other half now (`gb_session_acted`), so a chunk that
    acted is kept whether or not it also answered.
    **THE DECISION THAT MATTERED WAS WHERE TO PUT THE QUESTION, not what to
    add.** A name table would have worked and would have rotted invisibly;
    following the EVALUATION costs nothing to maintain and buys the two cases a
    syntactic rule gets wrong in opposite directions — a function of yours that
    writes a file is kept even though it answers, and one that builds its
    answer in a local `out = []`, which is most of this stdlib, is NOT kept
    even though it called `append` to do it. The discriminator there is not
    call depth but WHOSE FRAME THE NAME LIVES IN, because gBASIC has no
    closures yet `append(g, x)` still resolves `g` through the parent chain and
    mutates the global in place (measured) — and that one is an act.
    **TWO PLACES TAKE A COARSER ANSWER AND EACH DEFAULTS THE VISIBLE WAY.** In
    the FILE family an unnamed verb is taken to ACT (the exceptions are `read`,
    `exists`, `file_size` and their neighbours), and a call into a BUILT-IN
    MODULE is an act whether it read or wrote, because nothing at the call site
    tells `sqlite.exec` from `sqlite.query` and a per-verb table of every
    module would rot in exactly the way that produced this bug. A question kept
    is a line the author can see in `list` and `delete`; an act dropped is work
    that vanishes with nothing said. `?` is the spelling for the other answer.
    **THE REFERENCE WAS WRONG TWICE OVER** and both are corrected: its worked
    example of a KEPT call was `write(f, "hello")`, the exact case that
    vanished, and it also used that call to illustrate a call answering
    `nothing` — `write` has always answered `true`.

23. ~~**`UNLEARN.md` still says a record literal accepts only identifier
    keys.**~~ **RESOLVED 2026-09-23** (struck). The entry says the opposite
    now and shows `{ "Retry-After": 5, a: 1 }`, measured. It also records how
    it survived: the 2026-09-19 sweep closed the report as NOT PRESENT by
    grepping `docs/ai/` for the word *quoted*, which the passage never used --
    a sweep that searches for the word it expects rather than the claim it is
    checking will keep finding nothing.

24. ~~**A comparison lens on a variable, alone on a line, is silently an
    assignment.**~~ **RESOLVED 2026-09-24** (struck). The MESSAGE is fixed,
    not the grammar: the runtime can see that the name is in the other
    namespace, so it says which one and where it works --- `caseless is a
    comparison lens, not an assignment modifier; it works where a value is
    read, as in "if x{caseless}= y then"`. The parse is deliberately
    unchanged: `x{lens}= v` as a statement has no useful meaning, and
    deciding otherwise at a statement start needs the lookahead PLAT-BRACE
    spent its conflicts removing. FOUND BY RUNNING IT: the first version
    asked `modifier_resolve` alone and did NOT fire on `caseless`, because
    `caseless` and the datetime precisions are BUILT IN --- recognised by name
    in the comparison path, never registered in the modifier table --- so it
    missed exactly the names a reader is most likely to have written. The
    control is a name that is in neither namespace, which still gets the
    plain message.

25. ~~**The prompt echoes type-ahead and then throws it away.**~~ **RESOLVED
    2026-09-23** (struck). `TCSADRAIN` rather than `TCSAFLUSH` in `raw_on`, so
    the queued bytes survive and the editor reads them as the next line, which
    is what a shell and every other prompt do. `raw_off` keeps `TCSAFLUSH`
    deliberately: bytes typed at the EDITOR reaching a program about to read in
    cooked mode is a different question, and it loses nothing the user watched
    being accepted. Tested through a pty with the driver's wait-for-the-prompt
    discipline turned OFF — that wait exists to keep every other tier out of
    this window, and this is the one tier whose subject is the window. The
    check that keeps it from being vacuous is a COUNT: the line appears twice
    on a working prompt (the cooked-mode echo while the command runs, then the
    editor's own redraw) and once on a broken one, so a driver that quietly
    waited would report 1 and fail.

26. ~~**`reference.md`'s "Interrupting" says the SESSION survives Ctrl-C and
    never says the interrupted LOOP's variables survive with it.**~~
    **RESOLVED 2026-09-24** (struck). MEASURED BEFORE BEING WRITTEN, which
    matters because the claim is about two different things: a variable set
    BEFORE the loop survives, and so does one the loop was CHANGING --- a
    `while true` incrementing `n`, interrupted, leaves `n` at the value it had
    reached (343027 on this machine). The section says both, so a reader can
    look at where the work got to rather than starting again.

27. ~~**A runtime error's column points at an enclosing expression, and WHICH
    one varies.**~~ **RESOLVED 2026-09-23** (struck). The index and field
    raises carry their own node's position now, so `x = a[5]`, `print(a[5])`,
    `print("x " + string(a[5]))` and `a[5]` at the prompt all point at the
    `[` --- four spellings, one column. THE POSITION WAS IN HAND ALL ALONG:
    `parser.y` puts both nodes at `@2`, the `[` and the `.`, which is why the
    PROMPT was the one place that got it right (there the subexpression
    happens to be the whole statement). What was missing was `..._raise_at`
    instead of `..._raise` at two sites. Operators were already correct and
    are now a CONTROL rather than an accident --- `1 / 0` points at the `/`,
    a different character, so the tier cannot pass by hunting for brackets ---
    beside a second control that a fault which really is about the whole
    statement still reports column 1. The expected column is COMPUTED FROM THE
    SOURCE rather than written down, since a list of four numbers is a
    transcript of whatever the binary said. Five goldens rebaselined.

28. ~~**`ERRORS.md`'s warning table stops at 2104, and a printed warning
    carries no code.**~~ **FULLY RESOLVED 2026-09-24.** The second half is
    done: a printed warning ends with its code in brackets, after the
    location, `... at prog.bas:4:5 [2107]` -- gcc's placement, and for gcc's
    reason, since the code is the part you look up rather than the part you
    read. THE PLACEMENT WAS CHOSEN BY MEASUREMENT, not taste: 0 goldens
    contain a printed warning and exactly 2 shell checks match on one, both
    grepping `warning: <message>`, so putting the code at the END costs
    nothing while `warning[2107]: ...` would have broken both -- proven by
    perturbation, which reddens `run_warning_model` and `run_inbox`. Notes
    carry theirs the same way. First half, from 2026-09-23: ~~The table stops at 2104~~ — it covers
    2100–2108 now, and `run_docs_gate` compares it against the codes
    `src/eval.c` actually emits, in both directions, so it cannot stop short
    again. **THE OTHER HALF IS A DECISION, NOT A DEFECT, AND IS LEFT OPEN**:
    a printed warning still carries no code, so the only way from a message to
    the table is its wording or its `source` tag. Adding the code changes the
    diagnostic FORMAT, which is Matthew's call rather than mine, and the cost
    is measured so the call is cheap: **0 goldens** contain a printed warning,
    and exactly **2 shell greps** match on the current text
    (`run_inbox.sh` on `warning: receive() blocks the event loop`,
    `run_http.sh` on `warning: http.wait blocks the event loop`), so any format
    that keeps `warning: ` as the prefix costs nothing at all.
    Originally: `ERRORS.md`'s warning table stops at 2104, and warning 2107 prints no
    code at all.

29. ~~**`reference.md` says declarations inside a `program` block hoist.**~~
    **RESOLVED 2026-09-23** (struck). The paragraph now says what is true --
    what hoists is the file's TOP LEVEL, and a `program` block's body runs in
    order like any other -- and shows the working shape rather than asserting
    it. Measured both ways first. Originally: they
    do not.

30. ~~**An array reached BY NAME from an enclosing scope is mutated by
    `append`.**~~ **RESOLVED 2026-09-24** (struck). Documented beside the
    record version it mirrors, and the boundary is stated as what it really is:
    **mutation versus assignment, not arrays versus records.** MEASURED all
    four ways --- `append(g, 3)` by name reaches the enclosing array (2 -> 3),
    `append(xs, 99)` on an argument does not (the caller stays at 3), `g = [9]`
    inside the same function creates a local and leaves the outer array alone,
    and records behave identically.

31. ~~**`sub` at the prompt swallows the next line.**~~ **RESOLVED
    2026-09-24** (struck), **and it was never about `sub`.** `sub` is not a
    keyword; the SERVER BLOCK is parsed by a generic `IDENT IDENT ( ... )`
    production with zero reserved words --- rightly, since
    `server = webserver.listen(...)` appears in stdlib/web.bas and thirty-odd
    fixtures --- so ANY two identifiers followed by `()` open one. Measured:
    `sub greet()`, `def greet()`, `procedure greet()` and `foo bar()` behave
    identically. The parser then demanded a body and an `end`, swallowing
    lines while it looked, and reported wherever that search failed.
    **THE CHECK ALREADY EXISTED** --- `unknown declarative block '%s' (only
    'server' exists)` in `src/frontend.c` --- and only ever ran on blocks that
    PARSED, which is why nobody had seen it for this case. So the fix is not a
    second check but the same one, one stage earlier: the parser NOTES a bad
    head and carries on, and reports it only if the body then fails. A block
    whose body parses is still left to the load-time pass, which reports
    better, being a checker that can name several problems in one file.
    One wording, shared through `gb_format_unknown_block`, so the two moments
    cannot drift. `sub` is NOT reserved and must not be --- it is a variable in
    `forensics`, `ari` and `mdna` --- so the remedy (`a subroutine is a
    function`) is attached to the WORD, with `foo bar()` as the control that
    it is attached to the word and not to the rule. Zero new grammar
    conflicts, measured before and after.

32. ~~**`nothing` and `unknown` used as an index both report `indexing expects
    array[number] or record[string]`**, naming neither the value nor the
    absence.~~ **RESOLVED 2026-09-23** (struck). The message names what it
    GOT, in the ARITHMETIC family's own words, and the two absences are told
    apart: `indexing an array expected number but got nothing` against
    `...but got unknown`. Which absence you hold is the clue, because the fix
    for each is a different guard --- `find_by` misses with `nothing` and a
    missing record key reads back as `unknown`, and `is_unknown` answers for
    only one of them. WHICH FORM APPLIES IS DECIDED BY THE SUBJECT rather than
    restated as a menu, so `nothing[0]` and `a[nothing]` no longer share a
    sentence, and a reader who wrote `room["north"]` against something that
    turned out to be an array is told it is an array. One remedy is attached,
    for the one subject that always has the same answer: a string is not
    indexable, and the message says to use `mid`. Two negatives pin the
    absence pair, so collapsing them back into one sentence moves both.

33. ~~**`reference.md` calls top-level `on warning stop` "`-Werror`"**~~
    **RESOLVED 2026-09-24** (struck). The comparison is withdrawn and the
    reason given: a compiler flag cannot be overridden from inside the program,
    while this is a DYNAMIC lookup, so any frame between `main` and the warning
    that sets a mode of its own wins. MEASURED --- a library setting
    `on warning print` un-escalates everything it raises and the program ends
    0, with `on warning stop` in `main`. That is the channel working as
    designed, since the noise budget belongs to the caller closest to the
    noise; it means a top-level `on warning stop` is a DEFAULT, not a
    guarantee, and the page now says so.

34. ~~**A raise from a builtin inside another builtin's argument is discarded
    and replaced.**~~ **RESOLVED 2026-09-23** (struck). THE FIRST RAISE WINS
    while one is unwinding --- PLAT-ERR's third anti-silence rule, beside rule
    1 (a second raise may not SHADOW a pending one) and rule 2 (a pending one
    may not vanish with the frame). Fixed in ONE place, `runtime_error_raise`,
    rather than by adding the missing `error_action_pending` check to each
    builtin: a rule re-established at two hundred call sites is one a new
    builtin silently leaves out, which is exactly how these three came to
    differ from the two beside them. Measured across the five positions the
    report named, all five now report the missing file, and it survives two
    enclosing calls. THE LOAD-BEARING CONTROL is that a builtin with nothing
    in flight still complains in its own words --- without it the rule is
    satisfied by a build that stopped reporting type errors at all --- and the
    OVER-CORRECTION (never replacing a raise, even after absorption) is caught
    by PLAT-ERR's own pre-existing `rule1_escape` fixture. Nothing acts on the
    bad argument either: asserted on a FILE'S CONTENTS, since `write` truncates
    before it has anything to put in it and a return value proves nothing
    about the disk.

35. ~~**`could not write file:` never says which of its three causes applied.**~~
    **RESOLVED 2026-09-24** (struck). The reason is appended from `errno`, so
    a missing parent, a parent that is an ordinary file and a directory the
    process may not write to now read `(No such file or directory)`,
    `(Not a directory)` and `(Permission denied)`. DONE FOR THE FAMILY, not
    just `write` -- read, delete, list_files and overwrite too -- since a fix
    applied to the one verb that was reported is the shape this tree keeps
    finding; `make_dir` and `atomic_replace` already reported theirs, so this
    was the rest catching up. BOTH FILE READERS now carry `errno` across the
    `fclose` on their failure paths, which is what makes the caller's reason
    true rather than whatever `fclose` last set. THE TIER ASSERTS THAT THE
    THREE CAUSES DIFFER rather than pinning three sentences, because a golden
    records whichever sentence came out and would defend one sentence for all
    three just as happily; it SKIPS WITH A REASON under root, where the
    permission case cannot be created. Three sites are deliberately left
    alone -- they are reached after frees that may clobber `errno`, so a
    reason there would be a guess.

36. ~~**`rows_affected` is not about the statement that returned it.**~~
    **RESOLVED 2026-09-24** (struck). Not a message that reads badly: a NUMBER
    that was wrong, stale from a statement two lines up, so a program logging
    it recorded three rows created by a `create table`. It answers `nothing`
    now where a count means nothing -- **and that is not a preference:
    `pg` has always answered `nothing` here and was the module that was
    right**, while `odbc` reported a plausible 0. Three modules had three
    answers for one field. THE SWEEP FOUND A SECOND COPY OF THE CAUSE:
    `sqlite` and `odbc` each carried a byte-identical command-name extractor,
    so there is one now. `odbc` needed the verb as well as its driver's `-1`,
    measured -- the SQLite3 ODBC driver answers 0 for a `create table` rather
    than -1, and ODBC leaves that value driver-defined for anything but a
    DML statement, so there is nothing to trust there. The load-bearing check
    is a CREATE *after* an UPDATE, since the first CREATE in a session answers
    0 on the broken build too; its control is a DELETE matching no rows, which
    is a genuine zero and must stay one.

37. ~~**`sqlite.exec` refuses a multi-statement string in `sqlite.query`'s
    name.**~~ **RESOLVED 2026-09-24** (struck). One prepare serves both, and
    its messages named `query` for both -- so a program that called `exec` was
    refused in the name of a function it had not called, which sends the author
    to the wrong line. It names the function that was called now, asserted
    BOTH WAYS or "it says exec" is satisfied by a build naming the wrong one in
    the other direction. The refusal also names the remedy (`run them one at a
    time`), because one that only says no leaves the author guessing whether
    the module can be talked into it.

38. ~~**`webclient_design.md` specifies three Phase 1 behaviours 0.2.2 does
    not have.**~~ **RESOLVED 2026-09-24** (struck). Measured: `webclient.get`
    takes ONE argument, `webclient.post` takes TWO, and a record body is
    refused with `webclient.post body must be a string`. The page now says so
    at the top of the section, points at `webclient.request` --- which is what
    shipped for headers --- and marks the two- and three-argument forms below
    as a proposal that was not taken up rather than an API.

39. ~~**The WebClient reference says use `json_encode`, not `encode`**, and
    then uses `encode` in its own example fifteen lines later.~~ **RESOLVED
    2026-09-24** (struck). AND THE REPORTED TWO WERE NOT THE FAMILY: two more
    sat in `webserver_design.md` and one in `plat-web-lowering-study.md`, all
    building a response body with `encode`. A rule a page states in bold and
    then breaks is worse than one it never stated, because the example is what
    gets copied --- so `run_docs_gate` now refuses any document that builds a
    body with `encode`, and the rule is enforced rather than asserted.

40. ~~**`llm.chat` hashes the whole request in gBASIC on every call.**~~
    **RESOLVED 2026-09-24** (struck). `bxor` IS A BUILTIN and the library was
    doing it by hand: `_xor32` is a 32-iteration interpreted loop per
    character. Replacing it with the builtin is **25.7x** on the hash alone
    (0.751s -> 0.029s for 20 hashes of a 360-character string) and **22x**
    end to end on the ledger's own benchmark, measured A/B on this machine:
    0.085s a call -> 0.0039s, 20 `ask_json` calls through a `with_transport`
    stub with a 364-character system prompt. (The ledger's 0.74s/call was
    measured at load 45; this box was idle, which is why my "before" is
    lower.) THE HASH IS UNCHANGED, which is load-bearing because the committed
    replay fixtures are NAMED by it: `bxor` was proven bit-identical to the
    hand-rolled version over 6,048 pairs including every edge, and the
    published FNV-1a vectors already pinned in `llm_transcript_test` did not
    move. THREE LIBRARIES CARRIED THE SAME COPY -- `llm`, `finio_watch` and
    `nlq` -- which is how it spread, so `run_namespace` now refuses a stdlib
    file that defines `_xor32` and friends and names the builtin instead.
    The lazy-hash option was not needed: the cost was never the design, it was
    the primitive.
    Originally: to build a
    replay key, whether or not anything replays. `_fnv1a` runs `_xor32` per
    character and that is a 32-iteration interpreted loop, so the cost is
    roughly 2ms per character of the canonical request. Measured on 0.2.2 with
    an injected transport and no network: 0.12s for an empty request, 0.74s for
    a 350-character system prompt. `llm.with_volatile(m, ["system",
    "messages"])` cuts a 20-call run from 15.0s to 1.3s, which localizes it.

41. ~~**A SQLite error never names the statement that failed.**~~ **RESOLVED
    2026-09-23** (struck). The failing statement is appended, whitespace-
    collapsed and truncated: `SQLite prepare failed: no such column: player --
    in "select count(distinct player) as total from games"`.
    **DONE FOR ALL THREE MODULES IN ONE SWEEP**, since `pg` and `odbc` have
    the identical shape and three copies of a format are three things that
    drift -- one formatter, with a tripwire asserting it is built in exactly
    one place. COLLAPSED TO ONE LINE because SQL is written across several and
    a diagnostic is one line by construction. A failure that is not ABOUT a
    statement -- connecting, a catalog call -- adds nothing, which is the
    control. **`pg` GOT MORE THAN IT ASKED FOR**: Postgres carries its own
    `LINE n:` context and a caret on separate lines, and only the TRAILING
    newlines were being trimmed, so one runtime error arrived as FOUR lines of
    stderr -- `odbc` already flattened its driver's text and `pg` was the
    module that had not. The note is added there only when libpq reports NO
    statement position, asked of libpq rather than guessed from the text:
    with a position Postgres has already echoed the line, and repeating it is
    noise. **A BUG IN MY OWN HELPER, FOUND BY RUNNING IT**: written as "emit
    the pending space only if it fits", the space was dropped at the
    truncation edge while the character after it still fitted, so `... from
    games where` came out as `from gamesw...` -- two words glued into one that
    looks like a real identifier.

42. ~~**`load NAME` scans the working directory and blames an unrelated
    unparsable file** instead of saying the library was not found.~~
    **RESOLVED 2026-09-23** (struck). A file that does not parse does not
    define the library being looked for, which is all a NAME SEARCH needs to
    know: it is skipped and the walk goes on, with its parse diagnostics
    discarded into a sink of their own so the unrelated file is not named on
    stderr either. Two controls, because "skip what does not parse" must not
    become either of its neighbours: a real library beside the broken file is
    still found (the walk continues rather than giving up at the first
    failure), and a file the caller NAMED -- `load x from "broken.bas"` --
    still fails loudly, because there the author said which file they meant.

43. ~~**A reserved word used as a name does not say which word it was**
    (`on = 0`), and `invalid money operation` says no more than that.~~
    **RESOLVED 2026-09-23** (struck). A syntax error names the word now, in
    the spelling the AUTHOR typed rather than the one the grammar uses --
    nobody should have to know that `EACH` is their own word. THREE SHAPES,
    each needing its own rule and each measured: the reserved word IS the
    unexpected token and an identifier was wanted (`function f(a, each)`);
    the unexpected token is the `=` and the word before it is reserved
    (`on = 0`); and the word is STATEMENT-INITIAL, where bison offers no
    expected list at all (`each = 5`, `to = 1`, `step = 3`) -- that last one
    asks the SOURCE whether an `=` follows, read-only and one character, since
    the `=` has not been lexed yet. **THE CONTROLS OUTNUMBER THE POSITIVES ON
    PURPOSE**: a note that fired on every syntax error near a keyword would be
    wrong more often than right, and a diagnostic that is sometimes a lie is
    worse than a terse one. `for i = 1 to` and `then x = 1` each catch a
    DIFFERENT over-correction, which was measured rather than assumed -- my
    first draft credited the wrong one. ONE GOLDEN MOVED and it is the best
    possible endorsement: `negative_until_as_name`, whose entire subject is
    that `until` cannot be a variable name, now says so.
    AND `invalid money operation` names its operands and the remedy --
    `cannot use '+' between money and a plain number; money needs a currency
    -- write {EUR}"0.00" rather than 0` -- naming the author's OWN currency,
    the way its sibling messages already name both currencies in a mismatch.

44. ~~**The published download is a MINIMAL build, so a reader who installs
    gBASIC the documented way cannot use SQLite, HTTP, PostgreSQL, ODBC or
    LDAP.**~~ **RESOLVED 2026-09-23** (struck). `tools/build-release-tarball.sh`
    now builds two tiers. `TIER=lean` is unchanged — libc and libm, extract and
    run, no dependency a reader has to satisfy — and `TIER=full` publishes
    `…-linux-x86_64-full.tar.gz` beside it with `sqlite`, `webclient`, `http`,
    `smtp` and the libcrypto builtins working, which is the database, internet
    and AI chapters. 824 KB against lean's 796 KB.
    **The library set is narrow because it was MEASURED, not chosen:** of the
    nine a full build wants, seven have the same soname on every distribution
    in the supported range and two do not — `libxcrypt` (`.so.1` Debian family,
    `.so.2` RHEL family) and `libxml2` (`.so.2`, but `.so.16` from 2.14, already
    on Ubuntu 26.04) — and a wrong soname means the binary does not start at
    all. Both are disabled explicitly, so `xml`, `xlsx` and `password_hash`
    still need a source build. The link set is now ASSERTED BY NAME in the
    build script; the count that was there passed a binary carrying an
    unrequested `libcrypt`. See the two 2026-09-23 entries, including the first
    measurement, which was taken over the older half of the range and was
    wrong.

45. ~~**`LICENSING.md` counts 26 standard libraries; there are 65.**~~
    **RESOLVED 2026-09-23** (struck). MEASURED FROM THE SPDX HEADERS, which is
    where the answer actually lives: 55 Apache, 10 AGPL, 65 total. THE LISTS
    WERE ALREADY RIGHT -- somebody had kept them -- and only the SENTENCE had
    rotted, which is the half a reader quotes and the half least likely to be
    checked. So the fix is a TRIPWIRE rather than a number: run_docs_gate now
    compares both lists against the headers in BOTH directions and requires
    the prose count to match, because a licence count is not a detail, it is
    the sentence a company's lawyer reads. Originally: the
    ten-AGPL list is exact; only the total is stale.

46. ~~**`docs/README.md` uses two status words (`Design`, `Done`) that its own
    legend does not define.**~~ **RESOLVED 2026-09-23** (struck), and it was
    THREE, not two -- `Draft` as well -- which is what measuring rather than
    reading found. TWO OF THE THREE WERE WORSE THAN AN UNDEFINED WORD: the row
    for `plat-web-design-draft.md` said `Draft` while the document's own first
    line says "BUILT -- every phase in §14 shipped", so the index told a reader
    the declarative `server` block does not exist while run_web_server_block
    was green; and `discovery_design.md` said `Design` while its own status
    line said "first increment not yet built", a fortnight after
    `stdlib/discovery.bas` shipped with a suite against four databases. Both
    documents and the index are corrected, and a tripwire now requires every
    status word to be one the legend defines. Originally: the
    four-value legend does not define** --- in the page whose whole purpose
    is that the status column can be trusted.

47. ~~**The lock signal handler's cleanup is redundant, and was pure cost.**~~
    **RESOLVED 2026-09-24** (struck), and **removing it fixed a live defect
    rather than simplifying anything.** Both its signals already had an owner
    elsewhere in the interpreter -- the prompt's Ctrl-C (`sigaction(SIGINT)`
    in `src/repl.c`) and the worker pool's drain (`sigaction(SIGTERM)`) -- and
    `signal()` REPLACES what is installed, so whichever ran last won.
    MEASURED AT THE PROMPT: with a `lock` taken, Ctrl-C **killed the session**
    (status 130) and took the unsaved resident program with it, where the same
    keys without a lock report `interrupted` and leave everything intact. That
    is precisely the property `run_repl`'s INTERRUPT tier exists to protect,
    and one `lock` anywhere in the session silently defeated it. The handler
    was never needed -- `flock` is released by the KERNEL on death and nothing
    unlinks a file -- and `run_lock_signal.sh` is green without it, which is
    what says so. `atexit` stays, for the ordinary exit where releasing and
    freeing is real work.
    Originally: found while fixing item 20, by perturbation rather than by
    reading.
    Found while fixing item 20, by perturbation rather than by reading:
    deleting the three `signal()` installs outright leaves
    `tests/run_lock_signal.sh` **green**, because `flock` is released by the
    KERNEL when the process dies and nothing in `lock_clear` unlinks a file.
    So the handler does nothing the kernel does not already do, and its only
    observable effect — until it was repaired — was to corrupt the wait status
    so a supervisor could not tell a killed child from one that exited 143.
    The repaired handler is harmless, so this is a simplification rather than a
    defect: ~25 lines, one `volatile sig_atomic_t`, and one hazard class that
    can only ever come back. Not acted on, because removing a signal handler is
    a bigger claim than repairing one and nothing forced the choice today.

48. ~~**gBASIC did not compile against the libcurl of the platform its own
    download is built for.**~~ **RESOLVED 2026-09-23** (struck). Three call
    sites used `CURLOPT_PROTOCOLS_STR` / `CURLOPT_REDIR_PROTOCOLS_STR`, which
    arrived in libcurl **7.85.0**; `ubuntu:22.04` ships **7.81.0**, and that
    image is not an arbitrary old distribution — it is the base
    `tools/build-release-tarball.sh` builds in, chosen for its glibc floor. So
    `make` failed with five errors on the one platform the release targets.
    **The shape is worse than the instance:** an optional dependency that is
    MISSING degrades to a clean runtime error, which is the whole `HAVE_*`
    convention — one that is PRESENT BUT OLDER took the entire binary down,
    every unrelated feature with it. It survived because the tarball ships
    LEAN and never links libcurl, so the only configuration nobody could build
    was also the one nobody was building. Found by measuring for item 44, not
    by reading. Fixed with a version shim whose fallback keeps the restriction
    rather than dropping it; guarded by `tests/run_libcurl_floor.sh`.

49. ~~**`mode()` answers the FIRST ELEMENT when there is no mode.**~~ **RESOLVED,
   and this line was stale — measured 2026-10-13, all three asks are done:
   `mode([1,2,3])` answers `unknown`, `mode([1,2,2,3])` answers `[2]` (every tied
   value, as an array, rather than one chosen by source order) and
   `mode(["a","b","b"])` answers `["b"]`, so text is accepted. Found by auditing
   this section rather than by anything failing, which is the point of auditing
   it.** ~~`mode([1,2,3])`
    is `1`, `mode([9,8,7])` is `9`, and `mode([19.95, 32.50, 7.00])` is `19.95`
    — so **on continuous data, where every value is unique, `mode` always
    returns the first element and always looks like an answer**, with the result
    depending on how the data happened to be sorted. A tie is resolved the same
    way: `mode([1,1,2,2])` is `1` and `mode([2,2,1,1])` is `2`, i.e. source
    order rather than a reported tie. Silent-wrong-answer class — a plausible
    number, no diagnostic, exit 0 — and it matches a known wart in SQL:2003,
    whose `MODE()` is *implementation-defined* on ties, where this project
    refuses rather than guesses everywhere else. **Not fixed deliberately**:
    `mode` is used nowhere in `stdlib/`, `examples/` or `tests/` and is
    documented in one line, so nothing is burning, and a behaviour change to a
    documented builtin belongs in the next release rather than in a tag already
    measured. The fix has to decide three things (report every tied value rather
    than picking one; `unknown` when nothing repeats; and accept TEXT, which is
    the one aggregate where text is the *common* case). One proposal was measured
    and **refused** — resolving a tie to the value between the modes, which on
    `[10,10,10,100,100,100]` names 55, a value occurring **zero** times. Full
    argument in `docs/bulk_data_design.md` §2b.
    **RULED 2026-10-03, and the ruling is the part a later session needs:**
    asked whether to fix this inside 0.5.0 because *gBASIC: The Core Language*
    pins that release and a book documenting the builtins would make this
    defect documented-and-wrong on paper, Matthew's answer was to **leave the
    builtin alone and have the book OMIT `mode` entirely** — no mention, no
    caveat. So **do not document `mode` in a book until this item is struck** --
    that is a deliberate silence and not an oversight: a
    caveat in print dates the book to a release we intend to supersede, and a
    page that teaches a known wrong answer is worse than a page that is one
    builtin short. `median` is unaffected and safe to teach as it stands.
    **NOT RULED, and left open rather than decided quietly:** `docs/reference.md`
    ALREADY carries a one-line mention of `mode`, and the ruling above was about
    the book. Whether that line should gain a warning, or go, is a separate
    question nobody has been asked -- so it stands unchanged, and this note
    exists so the next person knows the silence in the book was chosen and the
    reference line simply was not considered.

50. ~~**A date that does not exist is refused, and told it is not a date.**~~
    **RESOLVED 2026-10-03, before the tag was pushed** (struck). Every calendar
    rule has its own sentence now — `February 2026 has 28 days`, `1900 was not a
    leap year, so February 1900 has 28 days`, `a month is 1 to 12, not 13`, `an
    hour is 0 to 23, not 25` — and the layout paths are included, so
    `Sunday, 7 March 2026` reports `7 March 2026 was a Saturday, not a Sunday`
    rather than blaming a layout it fits exactly. `valid_date_parts` was kept as
    a thin wrapper over the new `date_parts_fault`, so its ten callers are
    untouched and there is still exactly one implementation of what a real date
    is. **The control is the load-bearing half**: a string that is genuinely not
    a date still gets the generic message, and the perturbation that blames the
    calendar for everything is caught by that check ALONE. `notation` inherited
    the whole improvement with no change of its own. Five perturbations proven
    red, each by the check written for it. **And the fixture's own assertions
    had been pinning the false sentence** — six checks in
    `datetime_read_layout_test` asserted `ISO-like` or `does not fit` for input
    that is ISO-like and does fit, which is how a wrong message survives a
    suite written in the same hour as the code. The original text follows.

    **Originally filed as:**
    `{date}"2026-02-30"`, `{date}"2026-13-01"` and `{date}"1900-02-29"` all
    answer `date modifier expects an ISO-like date string` — **the same sentence
    a string that genuinely is not a date gets** — and all three *are* ISO-like,
    which is the one thing about them that is not wrong. So the author is sent to
    check the shape of their string, finds nothing wrong with it, and cannot
    reach the real answer. The layout path reads worse: `2026-02-30` fits
    `YYYY-MM-DD` character for character, and `does not fit any of the layouts
    given` points at the one part of that call that is right. **The behaviour is
    correct** — refusing the impossible date is 0.5.0's headline entry — so this
    is a diagnostic defect, the reports-the-wrong-cause class, and it arose the
    usual way: a guard was added in the right place and the message beside it was
    the one already there (`valid_date_parts` returns a bare `0`/`1`, leaving the
    caller nothing to report with). Fix: the predicate reports WHICH rule failed
    and the two modifier sites name the cause and the limit — with the CONTROL
    that a genuinely malformed string still gets the generic message, or the fix
    is satisfied by blaming the calendar for every unparseable string. Found
    verifying the 0.5.0 artifact by running it, after the tag was cut.

51. ~~**A `load` written AFTER a `return` runs BEFORE it.**~~ **BY DESIGN
    2026-10-03** (struck; Matthew: `load` hoists like a declaration, not a
    statement). The consequence below stays as the record of why the
    workbench suite skips on a build without GI. A `load` that is a
    direct child of the `program` block is pre-registered (run_pre_registration's
    shared pass), so examples/native_workbench's `load gi`, placed after its
    headless modes have returned, runs before `main` executes a line -- and
    `inspect`/`process`, which need no GI, cannot start in ANY mode on a build
    without it (Windows, or a lean Linux build). MEASURED, the way out exists: a
    `load` nested in an `if`, or in a function, is NOT hoisted. Not applied to
    the example, because the GI tiers it could change (async, smoke, the actor
    worker) cannot run on either machine here; the suite skips by name instead.
    Entry 2026-10-03 below.

### Open — accepted as documented limitations (no action planned)

**Every live bullet below is EXECUTABLE.** `tests/run_limitations.sh` runs one
probe per bullet and fails when a limitation stops being true, naming the entry
to strike — a negative control, in the shape `run_docs_gate.sh` uses for
performance claims. It exists because on 2026-09-01 **five of the fourteen
bullets here were false**, each fixed by a shipped phase with a passing suite in
the same tree, and no amount of reading had caught it. The struck entries are
that suite's positive control: they must be provably resolved, which is also
what proves the live probes are running anything at all.


- **`\u{0}` is refused in a string literal**, so a program can *hold* an
  interior NUL but cannot *spell* one: `"a" + chr(0) + "b"` works and
  `"a\u{0}b"` is a parse error naming `chr(0)` as the remedy. Found while
  designing the textual serializer (2026-09-10), and **the refusal is
  load-bearing rather than vestigial** — measured, not assumed. `ast.h` stores
  a string literal as a plain `char *` (`ast_string(char *value)`, read back
  with `value_string(expr->as.string)`), so a literal NUL would be **silently
  truncated at evaluation**. PLAT-NUL made string *values* counted and never
  touched how a *literal* reaches them. Lifting it means giving AST string
  literals a length: the bytes are touched in only **five places** (construction
  and free in `ast.c`, the `--ast` dump, the one `value_string` at
  `eval.c`, and a server-block head option in `frontend.c`), and `ast.h` has
  exactly one `char *string`, so there is no sprawl — but `string_new` /
  `string_length` / `string_free` are `static` in `eval.c` while `ast.c` is a
  separate object, so they would have to be shared. Not urgent: the payoff is
  spelling, not capability, and the record-name work is the standing warning
  that every `free()` on a buffer which has quietly become header-prefixed is a
  heap corruption rather than a wrong answer.

- **A value nested past about 43,000 levels segfaults when it is RELEASED**, not
  when it is built: `v = { inner: v }` 60,000 times prints its own success and
  then dies at `exit 139` on the line that lets the value go. The recursion is
  `value_free` -> `array_storage_release`/`cell_release` -> `value_free`, roughly
  three C frames per level, so **the depth is a property of `ulimit -s` and not
  of the language** — measured 2026-10-14 at a PINNED 8 MB stack, records and
  arrays behave identically (survive ~42,500, crash ~43,750), and at 64 MB a
  60,000-deep value releases cleanly. That pinning is the whole point of
  re-measuring: the ledger previously carried "~50,000 for a record, ~100,000 for
  an array", and the array figure was out by more than 2x because the stack had
  not been held still. **The build moves it too (2026-11-17):** from 0.12.0
  gBASIC is built `-O2`, whose frames are smaller, and 80,000 releases cleanly
  at 8 MB while 120,000 still crashes (64 MB releases 180,000) -- the
  recursion is unchanged, only its cost per level. The probe now uses 140,000,
  which crashes under either build.

  **WHY IT IS ACCEPTED RATHER THAN FIXED.** Nothing a program *reads* can reach
  it: `decode`/`try_decode` are bounded by the stack itself since 0.8.1
  (`min(10000, ulimit -s × 2)`), `serialize`/`deserialize` cap at 256, and
  `rules` at 100. So the only way in is a construction loop of the program's own
  — `v = [v]` tens of thousands of times — which no business program writes by
  accident. Against that, making the release iterative means an explicit worklist
  inside the runtime's most ownership-sensitive function, where a `Value` is both
  owner and borrow with nothing in the type to say which; this tree already
  records a double-free from detaching one level too early (`record_find`, which
  killed the webserver on its third request). The trade is a crash nobody has hit
  in real code against a refactor whose failure mode is heap corruption.

  **THE REMEDY, for an author who really needs the depth**, is `ulimit -s`: the
  limit is the stack's, so raising it raises the depth proportionally. A
  parse-time or construction-time cap is NOT available, because computing a
  value's depth on every `append` would be O(depth) per call and quadratic
  overall.

- `spawn` resolves a bare function **name**, not an expression, so it takes
  neither a qualified name nor a function value: `spawn lib.worker(x)` is a
  parse error and `f = worker` then `spawn f(x)` raises "no function named f".
  A library that owns a worker protocol therefore cannot own the spawning —
  the caller writes the entry function and hands the handles over
  (`docs/tools_design.md` §4). A function value crosses `spawn` fine as an
  ARGUMENT and is callable in the child, which is what makes the workaround
  work at all. **And a library's OWN function, named bare from inside that
  library** (`spawn worker(self())` in `lib1.bas`, beside `function worker`),
  raises `spawn: no function named worker`, though an ordinary call there
  resolves to it (Transward, 2026-11-07): the message says the function does
  not exist when it does.

- ~~A raise cannot be caught; `on error resume next` abandons the whole
  failing statement. Doctrine: pre-validate, and grow `try_*`/probe builtins
  where a failure must be a value.~~ **RESOLVED by PLAT-ERR** (struck
  2026-09-01). `on error` is FRAME-scoped now: a function can catch a raise
  and return a fallback, which is exactly the case the old model could not
  pass (`tests/run_error_model.sh`, tier `catch_return`). The PRE-VALIDATE
  DOCTRINE THIS BULLET CARRIED IS RETIRED WITH IT -- it was TOCTOU-broken for
  anything external, and it is what drove four independent inventions of a
  catchable-error convention the language would not bless. The `try_*` and
  probe builtins keep their place on their own merits (`try_decode` reports
  WHERE the JSON is malformed, not merely that it is), not as a workaround.
  WHAT CHANGED IS A NARROWING, NOT A REVERSAL: failure-as-a-value is still a
  legitimate route and those builtins still take it -- what ended is its being
  the ONLY one. A raise can now be caught with `on error goto ...` and
  `if error then`, so the two coexist and the choice is the author's. ERRORS.md
  puts it exactly: try_decode "remains as a convenience ... not as the only way
  to survive bad input".
- ~~`call(args) = value` misparses as a modifier clause — bind the result
  first.~~ **RESOLVED by PLAT-BRACE** (struck 2026-09-01). This WAS the
  residual case, pinned for two phases as a permanent defect in
  `negative_clause_residual.bas`; moving modifier clauses into braces removed
  the ambiguity at its source, since a brace cannot open a call. It now parses
  as the ordinary call it always was (`tests/run_brace_modifiers.sh`, tier
  RESIDUAL).
- ~~Keywords work as record-literal keys but not after a dot (`r.end`) —
  lexer boundary, bracket access reaches them (2026-08-15).~~ **RESOLVED**
  (struck 2026-09-01). Fixed in the LEXER, which is why it works at all: after
  a `.` a word can only be a field, so the keyword is emitted as TOKEN_IDENT
  and the parser copies the original span verbatim
  (`tests/run_keyword_fields.sh`). Measured on 2026-09-01: all 16 keywords
  tried resolve after a dot. NOTE this also half-obsoletes the `kind`-not-`as`
  justification recorded for `stdlib/consolidate.bas`; `kind` stays because it
  says more, not because `as` cannot be written.
- ~~`.file`/`.date` modifiers do not work postfix in expression position — use
  the assignment form.~~ **RESOLVED 2026-09-22 by the inline type modifier**
  (struck). Not in the postfix spelling, which was never gBASIC's syntax, but
  as a PREFIX: `read({file}path)`, `bytes({file}p)`, `{USD}19.99`,
  `{date}row.opened` — the same `AstModifierUse` the assignment clause carries,
  applied by the same function, so the two cannot disagree about what a
  modifier means. Decided in the LEXER, which is the whole reason it is
  affordable: `{a}` and `{a: 1}` differ at their THIRD token and LALR(1) cannot
  see that far from the brace, so the grammar route costs a shift/reduce
  conflict against a standard of zero. `tests/run_inline_modifier.sh`.
- ~~A modifier taking ARGUMENTS or having a MULTI-WORD name has no inline form —
  `{split ","}s` and `{end of month}d` in expression position are parse errors.~~
  **RESOLVED 2026-10-03** (struck). The 19-conflict measurement was right and was
  about the wrong route: it priced putting the lens production into
  `unary_expression`, and the fix is in the **lexer**, which may look as far
  ahead as it likes and costs **zero** — the same place and the same argument as
  the one-word form. What it needed was a discriminator, and **the decision is
  ONE TOKEN past the leading identifier**: a record literal always has `:`, `=`
  or `(` there and a modifier never does. That follow-set is DERIVED from
  `record_field_list` in `src/parser.y` rather than surveyed, because the first
  design was a scan to the closing brace for a top-level separator — a survey of
  the record forms, where the one-word rule's safety argument is a *proof*
  (`{IDENT}` was previously a parse error, so no program could contain it).
  Matthew asked whether looking inside the braces was problematic and that is
  what shrank it. Measured before relying on it: `{ a = 1 }` is a legal record
  with no colon at all, and `{wrap("[")}` is NOT a modifier, so `(` is
  record-only. A newline bails out, since a clause already could not span one
  while a record literal spans lines routinely.
  `tests/run_limitations.sh` carries the control both ways.
- ~~No exponent literal — `1e20` lexes as a duration with a misleading message;
  `number("1e20")` is the idiom.~~ **RESOLVED 2026-09-23** (struck). `1e20`,
  `6.02e23`, `1.5e-3` and `2E10` are number literals. At least one digit must
  follow the `e` and its optional sign, so `1e` is still the number 1 beside an
  identifier and nothing that parsed before stops parsing.
  **THE BULLET UNDERSTATED IT, AND THE UNDERSTATEMENT WAS THE INTERESTING
  PART.** "A misleading message" was measured and is wrong twice over: the
  message was UNLOCATED and went straight to stderr, bypassing the diagnostics
  sink — so `--json-diagnostics` emitted a non-JSON line into a JSON stream —
  and the program then **answered `0 seconds` and exited 0**. `1 fortnight` was
  a duration of zero that nothing downstream could detect. That is the
  bare-line/plausible-value/exit-0 signature `tests/run_silent_traps.sh` was
  built for, in a third place it had not reached. An unknown unit is a LOCATED
  parse error now, so nothing runs, and the message names the seven units that
  exist. `tests/run_exponent_literal.sh`.
- ~~`find` misses with `nothing`, `match` with `unknown` — changing `find` is
  breaking; helpers check both.~~ **RESOLVED by PLAT-EQ** (struck 2026-09-01).
  `find`/`contains` route through `values_equal`, which PLAT-EQ repaired for
  compound and sentinel values; measured 2026-09-01, both hit on both
  `nothing` and `unknown`. The hand-written helpers that check both are now
  redundant rather than required.
- ~~`exists` rejects a dir reference; `make_dir` is not idempotent — the
  `ensure_dir` ceremony stands.~~ **RESOLVED 2026-09-22** (struck). `exists`
  takes a directory reference now, because it is the one verb in its group
  asking about a PATH rather than about a file's contents — reading or locking
  a folder stays refused. It also answers by `stat` rather than by `fopen`,
  which was answering a different question and agreeing with the right one only
  by accident of glibc: a file that exists and is not readable was reported
  ABSENT.
  **`make_dir` was deliberately NOT made idempotent.** A bare `mkdir` is
  ATOMIC, so "did I create it" is how a program takes a lock across processes
  without one, and an existing directory has to stay an error for that to keep
  working — the argument `accounting` already made for refusing a second close.
  What was missing is the OTHER question, and it has its own spelling:
  `make_dir(path, { parents: true })` creates missing parents, treats an
  existing directory as success, and refuses a component taken by a
  non-directory BY NAME rather than reporting a success whose next write fails
  somewhere else. `stdlib/persist.bas`'s `ensure_dir` — a 24-line segment walk
  that guarded each level through a FILE reference to a path that is not a file
  — is one call now, and its `_last` helper went with it.
- `atomic_replace` gives dest the temp's inode (perms reset, symlinks
  replaced); ~~no `chmod`/`lstat` to compose the safe form~~ — Studio writes
  source files in place because of this. **THE SECOND HALF IS RESOLVED
  2026-10-16**: `chmod(f, "0640")` sets a mode, `permissions(f)` reads one, and
  `is_symlink(p)` is the `lstat` question (`file_type` follows a link, which is
  why it could not answer it). So the safe form is composable now —
  read the destination's mode and link-ness, write the temp, replace, restore —
  and `run_limitations.sh` went red naming this bullet, which is what that
  suite is for. **The first half stands and is still probed**: `atomic_replace`
  itself does not preserve them, deliberately, since it is one `rename(2)` and
  anything else would stop being atomic.
- ~~No line continuation; multi-line array literals and `join` are the
  idioms.~~ **RESOLVED by PLAT-CONT** (struck 2026-09-01). A newline inside an
  unclosed `(`, `[` or `{` continues the statement — no new syntax and no
  trailing marker to forget, because the brackets the author already wrote say
  where the statement ends (`tests/run_continuation.sh`). The limit worth
  knowing, and the reason this bullet read as true for so long: a continuation
  OUTSIDE brackets is still a parse error, so a long `print a + b` has to be
  wrapped in parens to span lines.
- A method call on a call-result receiver as a bare statement does not parse
  (expression position works).
- Library diagnostics print the load path unnormalized (`tests/../stdlib/...`)
  — cosmetic.
- valgrind does not exist for riscv64; ASan runs there with degraded
  diagnostics. A platform fact, stated in release notes rather than fixed.

## Seed entries — D0 audit surprise harvest

The first entries below come from the Phase D0 audit (2026-07-17/18). For
CURRENT truth, the open ledger above supersedes any status line below; several
of these were resolved long after their text was written.

## 2026-07-18 — CC — while: D0 audit (S2)
- **Type:** missing-feature
- **Severity:** medium
- **What:** `program main(args)` declared a parameter but never bound it —
  referencing `args` raised `undefined variable: args`, and the CLI rejected any
  trailing arguments (`rc=2`).
- **Workaround:** RESOLVED in `06eca7b` (D0.6 B4). A `program NAME(param)` block's
  first parameter now binds to the command-line args after the script path as a
  0-based string array (empty when none). `gbasic FILE [args...]` is accepted.

## 2026-07-18 — CC — while: D0 audit (S3)
- **Type:** language-surprise
- **Severity:** medium
- **What:** `goto`/`gosub` at the top level silently printed
  "…only supported inside functions for now" to stderr and *continued* — a no-op
  that looked like it ran.
- **Workaround:** RESOLVED in `fbe62b5` (D0.6 B5). Top-level `goto`/`gosub` now
  raise a structured runtime error (code 1003). They remain supported **inside
  functions** — that limitation is intentional and now fails loudly.

## 2026-07-18 — CC — while: D0 audit (S6)
- **Type:** missing-feature
- **Severity:** medium
- **What:** No modulo. `%` and `\` are lexer errors; there is no `mod()` /
  `remainder()` builtin; `7 mod 2` collides with duration syntax
  (`unknown duration unit: mod`).
- **Workaround:** ~~OPEN. Compute `a - floor(a / b) * b` by hand.~~
  **FALSE SINCE (at latest) 0.3.0 — struck 2026-09-30 by the platform session.**
  `mod(a, b)` exists, works, and is documented in `docs/reference.md` under Core
  Builtin Functions with **floored** semantics: the result takes the sign of the
  DIVISOR, so `mod(-7, 3)` is `2` and `mod(7, -3)` is `-2`. That differs from
  QBasic's `MOD`, which truncates toward zero, and the divergence is deliberate —
  the libraries written against this entry's own `a - floor(a/b)*b` advice depend
  on floored behaviour (`stdlib/forensics.bas`'s civil-date algorithm is correct
  for negative years only under it).

  **This entry was cited as design justification elsewhere and was wrong**, which
  is the cost of a stale ledger rather than a stale comment. Still true: there is
  no infix `%` and no `\` — but both now REFUSE with the call named, rather than
  `unexpected token` (`tests/run_qbasic_diagnostics.sh`, 2026-09-30), and
  `7 mod 3` no longer answers with a list of duration units.

  **Why it survived:** `run_limitations.sh` mechanises the *accepted-limitations
  bullet list* at the top of this file; dated journal entries like this one are
  outside it, so nothing could go red. Two of the two remaining `OPEN` journal
  entries turned out to be false when finally run.

## 2026-07-18 — CC — while: D0 audit (S13)
- **Status 2026-09-01:** RESOLVED by PLAT-ERR (2026-08-23). `on error` is
  frame-scoped, a function CAN catch a raise and return a clean fallback, and
  `on error resume next` was deleted outright — the spelling below no longer
  parses (`resume` is an ordinary identifier again). The **Workaround: OPEN**
  line beneath is historical: pre-validation is no longer required, and the
  doctrine it names is retired in `docs/ai/ERRORS.md`. `stdlib/llm.bas` still
  runs `_json_valid` before `decode`, but for reasons of its own that it states
  in place — the scanner reports WHERE the payload is malformed — not as a
  workaround for this.
- **Type:** language-surprise
- **Severity:** high
- **What:** `on error resume next` cannot be used inside a library function to
  catch a raise (e.g. from `decode`) and still return a clean fallback — the whole
  failing caller statement is abandoned and the assigned variable is left unbound.
  Black-box tests also showed inconsistent resume points (local-resume in one
  case, whole-statement abandonment in another), so the exact semantics are not
  yet pinned.
- **Workaround:** ~~OPEN. PRE-VALIDATE with a non-raising checker and only call
  the raising builtin when it will succeed.~~
  **FALSE — struck 2026-09-30 by the platform session, retired by PLAT-ERR
  (2026-08-23).** `on error` is FRAME-SCOPED, so a library function catches a
  raise and returns a clean fallback. Measured, not reasoned:

  ```basic
  library safe
      function parse_or(text, fallback)
          on error goto next
          r = number(text)
          if error then
              error.clear()
              return fallback
          end if
          return r
      end function
  end library
  ```

  `safe.parse_or("42", -1)` gives 42, `safe.parse_or("not a number", -1)` gives
  -1, and the program carries on.

  **This one mattered more than the modulo entry**, because it carried the whole
  PRE-VALIDATE DOCTRINE — which is TOCTOU-broken for anything external and drove
  four independent inventions of a catchable-error convention the language now
  has. `run_limitations.sh` exists *because* five of fourteen bullets were false
  in exactly this way; it does not reach the dated journal, which is where this
  sat. (The original workaround text, kept for the record:)
  true resume model must be read from the `eval.c` error path — tracked as the
  Phase D3 `ERRORS.md` task.

## 2026-07-18 — CC — while: D0 audit (BASIC-intuition cluster)
- **Type:** language-surprise
- **Severity:** low
- **What:** Several behaviors contradict QBasic/VB intuition (all **by design**,
  verified against the current binary): no numeric `for i = 1 to n` (only
  `for each x in coll … end for`); `<>` is a parse error (use `!=`); `mid` is
  **0-based** and strings are not indexable (`s[0]` raises — use `mid(s,i,1)`);
  comments are `'` only (`rem`/`//` error) and string concat is `+` only
  (`&` errors); `print` takes a single expression; keywords are case-insensitive
  but identifiers are case-sensitive; record-literal keys must be identifiers
  (`{ "a": 1 }` is a parse error — use `{ a: 1 }` or bracket-assign); no
  `dim`/`redim` (variables spring into being on assignment); `0` and `""` are
  falsy.
- **Workaround:** By design — use the gBASIC idiom in each case. The full,
  blunt treatment with snippets goes in `docs/ai/UNLEARN.md` (Phase D3); this
  entry just records that the audit surfaced them.

## 2026-07-18 — CC — while: D0 audit (perf traps)
- **Type:** perf
- **Severity:** high
- **What:** `arr[i]` inside a `while i < count(arr)` loop **deep-copies the whole
  array every iteration** → O(n²) (a 12k-item loop took 13s). `append(arr, x)`
  also returns a full copy each call, so accumulating a large list via `append` is
  O(n²) too.
- **Workaround:** Iterate large arrays with `for each x in arr` (0.15s for the
  same 12k loop); stream/count in place instead of accumulating with `append`
  when you don't need to keep the list.

## 2026-07-18 — CC — while: D3 UNLEARN verification
- **Status 2026-08-24:** RESOLVED, and the severity here was too low because the
  filed symptom was the small end of it. The cause is that `yylex` signals an
  unmappable token by returning 0 — end of file — which bison cannot tell from a
  real one. Inside a block that is a syntax error, which is why the entry only
  ever saw the exit code; at TOP LEVEL the grammar accepts, so the file was
  truncated at the bad token, everything before it ran, everything after it
  disappeared and the exit was 0. Fixed on both halves: the token map reports
  through the diagnostics sink (located, and `dim` now says to assign instead),
  and `parse_source_reentrant` fails the parse when a diagnostic was reported
  even if bison accepted. `tests/run_parse_exit.sh`. **Lesson:** a bug filed
  from its exit code is filed from its least interesting symptom — the exit code
  was inconsistent, but what it was inconsistent ABOUT was a silently truncated
  program.
- **Type:** bug
- **Severity:** low
- **What:** `dim x` (dim is unsupported) prints `unexpected token DIM at 1:1` to
  **stderr**, produces empty stdout, and **exits 0** — an error message with a
  success exit code. Most parse errors exit nonzero; this path is inconsistent.
- **Workaround:** Don't use `dim` (there is no such statement — assign to create
  variables; see `docs/ai/UNLEARN.md`). Non-blocker for gbasic-studio, but the
  exit-code inconsistency is worth fixing; noted in PLAN.md deferred.

## 2026-07-18 — CC — while: D3 ERRORS.md (S13 follow-up)
- **Status 2026-09-01:** RESOLVED by PLAT-ERR (2026-08-23), with the entry
  above. The generation-counter model pinned below is an accurate description
  of a mechanism that NO LONGER EXISTS: absorption now restores the generation
  to the absorbing frame's entry value, which is precisely what makes a raise
  invisible to outer frames and catch-and-return possible. The
  **Workaround: Unchanged — PRE-VALIDATE** line is historical. NOTE the fixture
  it cites, `examples/on_error_resume_next_test.bas`, was deleted with the
  construct; the current one is `examples/on_error_goto_next_test.bas` and the
  suite is `tests/run_error_model.sh`.
- **Type:** language-surprise
- **Severity:** high
- **What:** Status update to the S13 entry above. The `on error resume next`
  semantics are now **pinned from source** (`error_generation` counter in
  `src/eval.c`) and proven by fixture. Precise model: a raise resumes at the next
  statement in the *same* statement list at every frame, but the raising
  statement's value is abandoned and that abandonment propagates through call
  boundaries — so a callee cannot catch-and-return a fallback, and `error.clear()`
  does not rescue the caller (it clears state, not the generation counter).
- **Workaround:** Unchanged — PRE-VALIDATE. Full model + proof in
  `docs/ai/ERRORS.md` and `examples/on_error_resume_next_test.bas`.

## 2026-07-19 — CC — while: NAP-2 (GI out/inout args) struct-out test design
- **Status 2026-08-22:** RESOLVED by later work — bracket/string-key access (`r["end"]`) landed and reaches any reserved-word field; verified against rc3.
- **Type:** language-surprise
- **Severity:** low
- **What:** GI out-parameters get packaged into a return record keyed by each
  out-param's *introspected name*. When a name collides with a gBASIC reserved word
  the key becomes unreachable: `Gtk.TextBuffer.get_bounds` has out args literally
  named `start` and `end`, and `end` is a keyword, so `r.end` fails to parse
  (`unexpected ... near END`). More generally any C API with a param named `end`,
  `to`, `step`, etc. produces a record field you cannot dot-access.
- **Workaround:** Used the single-out `get_start_iter`/`get_end_iter` methods instead
  (each returns its one out value directly, no record), sidestepping the reserved key.
  Durable fix would be bracket/string-key record access (e.g. `r["end"]`) or key
  sanitization; noted in the NAP-2 plan deviations. Not blocking NAP-2.

## 2026-07-20 — CC — while: NAP-3 (WI-4 event loop) writing actor+mainloop tests
- **Type:** language-surprise
- **Severity:** medium
- **What:** Carrying counter state across event-loop handler calls hit several scope
  rules at once: (1) a function cannot rebind a top-level scalar (`ticks = ticks + 1`
  inside a function creates a local; the global stays unchanged), though it CAN mutate
  a shared reference type — `rec.field = ...` on a top-level record persists. (2) When
  a `program main` block is present, top-level statements do NOT run at all (only the
  program block executes), so `s = {}` at file scope is dead code and handlers see
  `undefined variable`. (3) Assignments INSIDE `program main` do land in the global
  scope, so top-level handler functions can see them. (4) `load gi` must be inside
  `program main` too — a top-level `load` doesn't carry into the program block.
- **Workaround:** For actor tests (which need `program main`), initialise the shared
  handler-state record and `load gi`/`gi.require` INSIDE `program main`; mutate record
  fields (not scalars) from handlers. Also `sleep` is a function call `sleep(0.1)`, not
  a statement `sleep 0.1`. All by-design given shared-nothing scoping; noted so the next
  person writing loop/actor code doesn't rediscover it.

## 2026-07-20 — CC — while: NAP-5 (LE-1 .property/.method sugar) writing a record-method regression test
- **Status 2026-08-22:** the arity half is RESOLVED — a wrong-arity call is now a located, fatal runtime error (see the 2026-08-22 arity entry). The implicit-`this` half is doctrine (UNLEARN).
- **Type:** language-surprise
- **Severity:** low
- **What:** Declaring the receiver explicitly in a method — `function greet(this)` —
  is wrong: gBASIC binds `this` IMPLICITLY at the call site, so `this` must NOT be a
  declared parameter (`function greet()` + `this.name`, per `examples/constructor_test.bas`).
  Writing `greet(this)` makes the function arity 1, and `person.hello()` then fails the
  arity check. Worse, the arity failure ("hello expects 1 arguments") printed to STDOUT
  and execution CONTINUED (exit 0) rather than raising — an invalid method call is
  silently non-fatal at top level.
- **Workaround:** Never declare `this`; use it implicitly. (Coming from Python/JS `self`/
  explicit-receiver habits, this is an easy trap.) The non-fatal-arity-error-to-stdout
  behavior is pre-existing and unrelated to NAP-5; left as-is, noted here.

## 2026-07-21 — CC — while: pre-NAP-10 standalone fix — chained method receivers
- **Type:** language-surprise
- **Severity:** medium
- **What:** A method call whose receiver was itself a field/index/call expression did
  not parse: `a.b.method()`, `s.field.method()`, `a[0].widget.present()`,
  `make().method()`. Only a single-identifier (or `this`) receiver dispatched, so real
  UI/data code had to bind the receiver to a local first (`w = s.button; w.set_label(...)`).
  Hit repeatedly in NAP-7, NAP-8, and NAP-9.
- **Workaround:** RESOLVED (pre-NAP-10). Generalized the grammar: a new `AST_EXPR_CALL`
  `receiver` field + `ast_method_call`; postfix / ident_suffix / call_statement productions
  for `receiver DOT (IDENT|QUALIFIED_IDENT) LPAREN args RPAREN` (the lexer folds a trailing
  `field.method(` into one QUALIFIED_IDENT, so both token shapes are handled). Eval evaluates
  the receiver ONCE (an lvalue receiver as a live cell so record `this` mutation persists; a
  call-result as a temporary) and routes through the SAME dispatch (eval_user_function_with_receiver
  / gi_invoke_method_on). `a.b().c = x` stays invalid (never an lvalue). One narrow remaining
  limitation: a method call on a call-result receiver as a BARE statement (`make().show()` with
  the result discarded) doesn't parse — works in expression position; documented in reference.md.

## 2026-07-21 — CC — while: NAP-10 (filesystem builtins) — writing the atomicity stress test
- **Type:** language-surprise
- **Severity:** low
- **What:** The `file` modifier does not work as an inline postfix in expression/argument
  position. `atomic_replace("/tmp/x".file, dst)` and `write("/tmp/x".file, "data")` raise
  `field access expects a record` — `"literal".file` is parsed as a field access on the
  string, not as the file-value modifier. In a concurrent test this was silent-until-run:
  the writer errored on its first line, never created its `done.flag` sentinel, and the
  reader loop hung until killed.
- **Workaround:** Use the modifier-ASSIGNMENT form to make a file value, then pass the
  variable: `sa(file)= "/tmp/x"` then `write(sa, ...)` / `atomic_replace(sa, dst)`. (This
  is the same form every existing file example uses — e.g. `source(file)= path`.) The `.file`
  postfix-in-expression case is left OPEN as a separate ergonomics gap, out of scope for
  NAP-10. Note the NAP-10 builtins themselves accept both a file reference and a plain path
  string for their arguments, so string paths also sidestep this.

## 2026-07-22 — CC — while: NAP-11 (gtkui reconciler) — signal bookkeeping lost across updates
- **Type:** language-surprise
- **Severity:** medium
- **What:** A helper that mutated a nested record field of its argument (`rnode.sigs[s] = id`)
  had no effect on the caller's record: records are copy-on-write value types, so the helper
  mutated its own copy. The reconciler's per-widget signal-id map was therefore never recorded
  in the persisted tree, so later `update`s disconnected stale/empty ids and signal connections
  accumulated — a button fired its handler 3× after two reconciles instead of once.
- **Workaround:** RESOLVED in the library design (not a runtime change). Helpers that update
  rnode state must RETURN the new value and let the owner assign it into a field of a record it
  itself returns up the call chain (`old.sigs = gtkui._reconcile_signals(old.widget, old.sigs, v)`),
  never mutate a parameter's nested field in place. General rule: with COW records, "mutate through
  a helper" silently no-ops; thread state via return values.

## 2026-07-22 — CC — while: NAP-11 (gtkui reconciler) — scalar global writes in a handler don't persist
- **Type:** language-surprise
- **Severity:** medium
- **What:** Inside a `gi.connect`ed handler, `counter = counter + 1` on a global scalar does not
  update the global — the assignment binds a new function-local `counter`, so every invocation
  reads the original value and the global never changes. A `record.field = ...` write on a global
  record, by contrast, DOES persist (the existing global record is resolved and its field mutated).
- **Workaround:** Keep all mutable application state in a single global RECORD and mutate its
  fields (`state.count = state.count + 1`, `state.items = append(...)`, `state.handle = update(...)`),
  as `examples/native_ui/dynamic_list.bas` does. Bare scalar globals are effectively read-only from
  inside a handler. (gBASIC has no closures, so a record is also how a handler shares state anyway.)

## 2026-07-23 — CC — while: NAP-12 DataGrid perf profiling — array reads/appends were O(n)/O(n²) (FIXED)
- **Type:** perf
- **Severity:** high
- **What:** Arrays stored elements in a bare `{items,count}` with no sharing, so
  `value_copy` deep-copied the whole array. Every rvalue read went through
  `env_get -> value_copy`, making `b = a`, `a[i]`, and passing an array to a
  function all O(n); a `while` loop indexing an array was O(n²). Separately,
  `append` mutated in place but returned a full deep copy, so `a = append(a, x)`
  in a loop was O(n²) — and the far more common bare `append(a, x)` statement
  (669 of ~690 call sites) paid that copy for a discarded value. Measured: 200
  reads of a 128k array ≈ 1.1s; building a 25k record array ≈ 88s. This surfaced
  while profiling an array-backed DataGrid but is a language-wide issue
  (analytics/ETL/finance/function calls/Studio), not DataGrid-specific.
- **Workaround:** RESOLVED at the runtime level, not worked around. Arrays now use
  a reference-counted copy-on-write backing store (`docs/array_cow_design.md`):
  copy/assign/arg-pass/read are O(1), append is amortized O(1), a build loop is
  O(n), and mutation of a shared array detaches once (O(n)). Observable value
  semantics are unchanged and byte-exact (the full golden suite, including
  `watcher_mutator_notification_test`, passes unmodified). Until this fix the
  documented workaround for hot loops was `for each` (evaluates the container
  once) rather than indexed `while`; that workaround is no longer necessary.

## 2026-07-23 — CC — while: NAP-12 DataGrid — factory bind won't start without a program-scope grid reference
- **Type:** bug
- **Severity:** medium
- **What:** Building a GtkColumnView datagrid entirely through stdlib/datagrid.bas
  (which stores each column's GtkSignalListItemFactory in the program-global
  `_DATAGRID` registry), then presenting the window and pumping the loop, realizes
  rows (the native model's `get_item` fires, ~207 for a 1e6-row grid) but the factory
  "bind" signal NEVER fires, so cells stay blank. The `setup` signal on the same
  factory DOES fire. It is not retention (the factory gobject survives COW churn) and
  not the handler being a library function (setup proves that works). The fix that
  reliably makes bind fire is a **program-scope** read of the registry factory path
  (`keep = _DATAGRID.grids[0].columns[0].factory`, even discarded) — the SAME read
  performed *inside* a library function does not help. So it is scope-specific and
  smells like a gi/COW object-lifetime-or-timing interaction, not yet isolated.
- **Workaround:** Hold the grid/its widgets from program scope before showing (real
  apps do this; `examples/native_ui/datagrid_demo.bas` and the display smoke reference
  the factories). Data access (`datagrid.cell`), the native model, and all non-display
  behavior are unaffected — the deterministic tests do not depend on rendering. Should
  be root-caused before Studio (which renders grids). Logged as a NAP-12 finding.
- **RESOLVED 2026-07-23 — this entry was a MISDIAGNOSIS; there is no such bug.** The
  program-scope reference never mattered. `GtkColumnView` realizes and binds its
  visible rows when the view is first given a size — i.e. when it is added to a
  window (`win.set_child`) — **not** on `present()` and not when the main loop runs.
  The original measurement reset the bind counter *after* `present()`, which zeroed
  binding that had already completed, and then read zero. `get_item` looked like it
  "still fired" only because `item_requests` accumulates earlier still, at
  `view.set_model()` — so the two counters were simply being read on opposite sides
  of the work. Adding/removing the `keep = ...factory` line changes nothing:
  instrumented A/B runs give identical setup/bind counts with and without it, and a
  grid built inside a helper that returns (no factory, column, view or model held
  anywhere outside the registry) binds normally under record/array churn, repeated
  refresh, multiple grids, and create/destroy cycles. Covered by
  `tests/datagrid/lifetime.bas`, which fails (setup true, bind false — the exact
  symptom reported here) when the bind connection is removed. The workaround lines
  have been deleted from the demo and the display smoke, and
  `tests/datagrid/display_smoke.bas` now asserts `req > 0` and `accesses() > 0`
  instead of a bound that passed trivially at zero. **Lesson: when instrumenting a
  toolkit, establish *when* the work happens before choosing where to reset the
  counters — a counter reset past the work reads as "never happened".**

## 2026-07-23 — CC — while: NAP-12 tests — `call(args) = value` misparses as a modifier clause
- **Type:** language-surprise
- **Severity:** low
- **What:** An equality comparison whose left side is a function/method call with
  parentheses, e.g. `string(datagrid.row_count(g) = 100)` or `if reflect.kind(x) =
  "record"`, is a parse error ("unexpected MOD_LPAREN, expecting LPAREN"): the lexer's
  context-sensitive `(...)=` modifier tokenization fires on the `) = ` and treats it as
  a modifier definition. A bare-variable left side (`n = 100`) is fine.
- **Workaround:** Bind the call result to a variable first, then compare the variable:
  `n = datagrid.row_count(g)` then `string(n = 100)`. Applies anywhere `call(...) =`
  appears in an expression, not just inside `string(...)`.

## 2026-07-24 — CC — while: NAP-13 llm tools — `error` is reserved, so `{ error: ... }` will not parse
- **Status 2026-08-22:** RESOLVED for record LITERALS by the 2026-08-12 `field_name` grammar change — `{ error: 1 }` parses; dot access still needs brackets (2026-08-15 entry). Verified against rc3.
- **Type:** language-surprise
- **Severity:** low
- **What:** `error` is a statement keyword (token ERROR_VALUE), so it cannot be used as
  a record-literal key or a dotted field: `return { error: "no such customer" }` is a
  parse error ("unexpected ERROR_VALUE, expecting IDENT or RBRACE or NEWLINE"), and so
  is reading `c.error`. This bites hardest when designing an API, because `error` is
  the single most natural name for a failure field — the obvious shape for "a tool
  reports failure by returning a record" is exactly the shape the parser rejects.
- **Workaround:** Set and read the key dynamically — `r = {}` then `r["error"] = msg`,
  and `c["error"]` to read. Because that is ugly at every call site, `llm.bas` ships a
  constructor, `llm.tool_error(message)`, so users never write the literal. The same
  applies to any other reserved word used as a field name.

## 2026-07-24 — CC — while: NAP-13 llm tools — `encode` emits a gBASIC JSON dialect, not standard JSON
- **Type:** limitation
- **Severity:** medium
- **What:** `encode` writes gBASIC's own spellings for the two empty values — `nothing`
  and `unknown` — rather than `null`. `encode({a: nothing})` yields `{"a":nothing}`,
  and `decode("{\"x\":null}")` then `encode` round-trips to `{"x":nothing}`. It is
  self-consistent inside gBASIC (`decode` accepts the dialect tokens, and
  `examples/serialization_test.bas` pins the behavior deliberately), but it is NOT
  standard JSON, so any HTTP body built with `encode` can be rejected by an external
  API. NAP-13 hit this for real: the openai assistant tool-call turn carries
  `"content": null`, which replayed verbatim became `"content":nothing` and would have
  made every tool continuation a malformed request.
- **Workaround:** `llm.bas` defends its own wire path — `_json_safe` recursively drops
  empty-valued fields from replayed provider messages (omitting `content` is valid for
  an assistant message carrying tool_calls), and an empty tool result is emitted as
  `null`. Verified by parsing every emitted payload with a real JSON parser, not
  gBASIC's own `decode` (which would accept the dialect and prove nothing).
  A general fix — a strict-JSON mode for `encode` — was prototyped and then REVERTED:
  it is a language-level behavior change that moves a golden which documents the
  current semantics on purpose, so it needs its own decision rather than riding along
  in a library phase. Flagged SHOULD FIX BEFORE STUDIO: any gBASIC program that
  POSTs `encode` output to a third-party API is exposed to this, not just `llm.bas`.

## 2026-07-24 — CC — while: strict-JSON investigation (follow-up to the NAP-13 finding)
- **Type:** bug
- **Severity:** medium
- **What:** RESOLUTION of the "encode emits a gBASIC JSON dialect" entry above, and the
  architectural lesson behind it. **Internal round-trip serialization and standards-
  compliant interchange serialization are different concerns and must not share one
  ambiguous contract.** gBASIC had three serializers with overlapping jobs and no
  stated boundary: `serialize`/`deserialize` (exact binary round-trip),
  `encode`/`decode` (documented as "JSON serialization" but actually a JSON-*like*
  dialect), and — because `encode` could not be trusted on the wire — two independent
  ad-hoc sanitizers grown in libraries: `crypto.json_encode` (a flat, one-level
  standard-JSON encoder) and `llm._json_safe`. Whenever a library has to write its own
  JSON encoder to talk to the outside world, the core contract is the thing that is
  wrong. The investigation also found `encode` prints non-finite numbers as bare
  `nan`/`inf` — output gBASIC's OWN `decode` rejects, so for those values it is not a
  self-consistent dialect at all but a plain round-trip bug.
- **Workaround:** RESOLVED by adding a separate strict path rather than redefining the
  existing one: `json_encode(value)` (RFC 8259) and `json_encodable(value)` (a
  side-effect-free preflight, needed because a raising serializer cannot be caught
  from a library frame). `nothing` → `null`; `unknown`, NaN/infinity, and all typed and
  live values are REFUSED rather than coerced into an invented token. `encode`/`decode`
  and `string` are byte-for-byte unchanged — the dialect is long-standing, pinned by
  `examples/serialization_test.bas`, and useful for gBASIC-to-gBASIC round-trips.
  `llm.bas` now builds every request body with `json_encode`, so `_json_safe` is gone
  (replaced by the much narrower `_drop_unknown`). Standards compliance is proved by an
  INDEPENDENT parser in `tests/run_json_strict.sh`, never by gBASIC's own permissive
  `decode`. **Clears the SHOULD FIX BEFORE STUDIO flag from the NAP-13 entry.**
  Still open (DEFERRED, documented in docs/reference.md): `encode`'s bare `nan`/`inf`,
  and `crypto.json_encode` remaining a separate flat encoder.
- **Status 2026-08-24:** the `nan`/`inf` half is RESOLVED, and this entry's own
  framing is what decided which way. Once "round-trip serialization" and
  "interchange serialization" are stated as different concerns, the fix follows:
  the DIALECT exists to round-trip, so `decode` learns the spellings `encode`
  already writes; the STRICT path exists to be standard, so it keeps refusing
  them. The wire parser (`json_only` — webclient and webserver bodies) is on the
  strict side of that line and is untouched, which
  `tests/webserver_client.py` now proves by posting `{"a":inf}` and friends to a
  live server. `crypto.json_encode` remains open (ledger item 9).

## 2026-07-25 — CC — while: STU-0 (Studio persistence backbone, pure gBASIC)
- **Type:** language-surprise
- **Severity:** medium
- **What:** A `load` statement placed at the top level (before `program main`) is
  silently inert when a `program` block is present — top-level statements don't run
  in that case. The failure surfaces far from the cause: calling a function from the
  un-loaded library raises `invalid function call: lib.func` (or `undefined variable`
  for a bare-name library export), which reads like the library or function doesn't
  exist. Cost real debugging time before the pattern was recognized.
- **Workaround:** Put every `load` INSIDE the `program` block (as the workbench/
  crypto examples do). All studio_* loads live at the top of `program main`. Already
  noted in prior memory as "load/state must be inside program main," but the
  misleading error message is what makes it a repeat trap. Would help: either run
  top-level `load` declarations even with a program block, or make the call-site
  error say "library 'lib' is not loaded".

## 2026-07-25 — CC — while: STU-0 (filesystem persistence)
- **Type:** language-surprise
- **Severity:** low
- **What:** Two filesystem sharp edges hit while writing the store: (1) `exists(f)`
  rejects a **directory** reference — `d(dir)= path; exists(d)` raises "exists expects
  a file reference"; you must probe a directory's existence via a `(file)` reference
  to the same path. (2) `make_dir` raises on an already-existing directory (EEXIST)
  rather than being idempotent, so every create must be guarded by an existence check.
- **Workaround:** `ensure_dir` in `stdlib/studio_store.bas` splits the path, and for
  each segment probes existence with a `(file)` reference and only calls `make_dir`
  when absent. Works, but an idempotent `make_dir` (or `make_dir` accepting an
  existing dir as a no-op) and an `exists` that accepts either reference kind would
  remove the ceremony. DEFERRED (not a blocker).

## 2026-07-25 — CC — while: STU-0 (corrupt-file recovery)
- **Status 2026-08-22:** RESOLVED — `try_decode` is a core builtin; `studio_json.bas` and `llm`'s private validator were both retired by it.
- **Type:** missing-feature
- **Severity:** medium
- **What:** Graceful recovery from a corrupt/truncated JSON store needs to detect
  invalid JSON WITHOUT raising, because `decode` raises on malformed input and gBASIC
  cannot catch a raise and continue (the standing `on error resume next` limitation).
  There is no non-raising decode/validity builtin (`json_encodable` is encode-side
  only).
- **Workaround:** Wrote a recursive-descent JSON validator `stdlib/studio_json.bas`
  (`valid(text)` → bool, `parse_or(text, fallback)`), mirroring the private validator
  `stdlib/llm.bas` already had to grow for the same reason. Two libraries now hand-roll
  a JSON validator to work around the same gap — a core `json_valid(text)` (or a
  non-raising `try_decode`) would retire both. SHOULD FIX.

## 2026-07-26 — CC — while: STU-2 (document manager, filesystem)
- **Status 2026-08-22:** RESOLVED — `file_type(path)` exists (PLAT-WEB-1 Gap B) and answers file/folder/other without raising; `studio_docs._is_dir`'s parent scan is retired.
- **Type:** missing-feature
- **Severity:** medium
- **What:** No way to test whether a path is a directory without risking an
  uncatchable raise. `read(f)` and `file_size(f)` both RAISE on a directory, and
  gBASIC can't catch a raise, so a "user selected a directory instead of a file"
  path would crash Studio if probed directly. `list(dir)` returns empty for BOTH a
  file and an empty directory, so it can't distinguish them either.
- **Workaround:** `studio_docs._is_dir` asks the PARENT directory for the entry and
  reads its `type` ("file"/"folder") — reliable even for empty dirs, but O(parent
  size) per check. A core `is_dir(path)` / `file_type(path)` (non-raising) would
  remove the parent scan. SHOULD FIX (companion to the earlier non-raising-JSON gap).

## 2026-07-26 — CC — while: STU-2 (record field names)
- **Status 2026-08-22:** the key half is RESOLVED — `{ next: 1 }` parses since the 2026-08-12 grammar change; verified against rc3. `new` as a function name still refused.
- **Type:** language-surprise
- **Severity:** low
- **What:** `next` is a reserved word (`resume next`), so `{ next: 1 }` is a parse
  error ("unexpected NEXT") — another reserved word that cannot be a record field
  key, joining `error` and `end`. Also re-confirmed: `new` cannot name a function
  (`function new()` fails; use `create()`), and a library function whose name shadows
  a builtin (`find`) prints a load-time warning on stderr.
- **Workaround:** Renamed the field to `next_doc`, the constructor to `create()`, and
  the lookup to `find_open`. No fix requested — the durable list of reserved words
  belongs in docs/ai/UNLEARN.md; logging the specific ones that bit here.

## 2026-07-26 — CC — while: STU-2 (saving source files)
- **Type:** language-surprise
- **Severity:** low
- **What:** `atomic_replace(temp, dest)` is rename(2), so the saved file takes the
  TEMP file's inode: permissions reset to the umask default (verified 600 -> 664) and
  a symlink `dest` is REPLACED by a regular file rather than written through. For a
  user's source tree that silently changes file semantics. There is no `chmod`/`lstat`
  builtin to write-temp-then-fix-perms-then-rename, so a semantics-preserving atomic
  save isn't expressible.
- **Workaround:** Studio saves SOURCE files with in-place `write` (preserves perms and
  symlink target), and keeps `atomic_replace` only for its own metadata stores (where
  perms don't matter). Documented in docs/gbasic_studio_stu2.md. DEFERRED — a
  perms/symlink-preserving atomic write (or chmod/lstat) is a general platform nicety,
  not a blocker.

## 2026-07-26 — CC — while: PLAT-OUTLINE (source_outline byte-slice test driver)
- **Type:** language-surprise
- **Severity:** low
- **What:** Two surprises writing a driver that slices source by the byte offsets
  `source_outline` returns. (1) `mid(s, start, len)` is **0-based** — `mid("abcdef",
  0, 3)` = `"abc"`, `mid(..., 1, 3)` = `"bcd"` — not 1-based as VB/QBasic intuition
  expects. (2) `mid` counts **codepoints**, not bytes, so it disagrees with byte
  offsets on any multi-byte UTF-8 text. Also: `"\r"` is not a valid string escape
  (only `\n`, `\t`, `\\`, `\"`, `\u{}`), so escaping a CR needs `from_bytes([13])`.
- **Workaround:** For byte-exact slicing use `byte_at` + `from_bytes` (build the byte
  array over `[start, start+len)` and `from_bytes` it) rather than `mid`; this matches
  `source_outline`'s byte-offset convention exactly. Dropped `\r` escaping (fixtures
  use `\n` only). Documented the byte convention in `docs/source_outline_design.md`
  §16.2. Not a bug — just a convention gap worth stating for any offset consumer.

## 2026-07-27 — CC — while: PLAT-PROC (writing the live-child-control test fixtures)
- **Status 2026-08-22:** RESOLVED by later work — `contains("hello world", "lo w")` now works on strings; verified against rc3. The `find`-miss-is-`nothing` half still stands (see the accepted list).
- **Type:** language-surprise
- **Severity:** low
- **What:** `contains(haystack, needle)` looks like the natural "does this string
  contain that substring" test, but it is **array-only**: `contains("hello world",
  "lo w")` raises `contains expects an array`. The sibling `find` *does* accept
  strings (`find(value, target)` — "index of a substring in a string, or of an
  element in an array"), so the pair is asymmetric: `find` is polymorphic over
  strings and arrays, `contains` is not.
- **Workaround:** Test substring presence with `find(s, sub) != nothing` — note the
  absent case is `nothing` for strings, so comparing against `-1` silently never
  matches. Used throughout the PLAT-PROC fixtures to poll a child's accumulated
  output for a marker. Not a bug (documented behavior), but the asymmetry is easy to
  trip over when reaching for the more obviously-named builtin first.

## 2026-07-28 — CC — while: PLAT-STREAM (splitting captured child output into lines)
- **Type:** language-surprise
- **Severity:** medium
- **What:** String escapes are **not** processed inside a modifier clause. `p(split
  "\n") = s` splits on the two-character sequence backslash-n, not on a newline, so
  a multi-line string comes back as a single element with no error and no warning:
  ```
  s = "a" + "\n" + "b" + "\n"    ' 4 bytes -- "\n" IS a newline here
  p(split "\n") = s              ' count(p) = 1   <-- silently wrong
  nl = "\n"
  r(split nl) = s                ' count(r) = 3   <-- correct
  ```
  The same literal means different things depending on whether it sits in an
  ordinary expression or in a `(...)=` modifier clause, because the modifier body is
  lexed in a separate content mode (`modifier_content_mode`, `src/lexer.c`) that
  hands the text through raw.
- **Workaround:** Bind the separator to a variable first (`nl = "\n"`) and pass the
  variable into the clause. Used in the PLAT-STREAM volume/diagnostic fixtures, which
  split captured child output on newlines. The failure is silent — a line count of 1
  where thousands were expected — so it is worth knowing before it is debugged.

## 2026-07-28 — CC — while: PLAT-STDERR (writing to standard error before the statement existed)
- **Type:** missing-feature
- **Severity:** high
- **What:** A gBASIC program had no route to standard error. The runtime wrote there
  (runtime errors, `--json-diagnostics`) but the language exposed nothing: no
  `print` redirect form, no file-handle mechanism, no builtin under any name — 157
  builtins, checked one by one. So a command-line tool written in gBASIC had to fold
  its progress and error messages into stdout, and a caller piping it anywhere got
  data and chatter mixed together with no way to separate them.
  The only reachable workaround was a Linux path trick, and it is a trap:
  ```
  f(file)= "/dev/stderr"
  ok = write(f, "message\n")     ' appears on fd 2 -- but see below
  ```
  `write` opens with mode `"wb"`, so when the caller has redirected stderr to a
  file, this **truncates that file**, destroying diagnostics already written to it.
  Measured: a log holding `PRE-EXISTING-DIAGNOSTIC` contained only `SECOND`
  afterwards. It also opens a second, independently-buffered file description via
  `/proc`, so ordering against the runtime's own writes is not guaranteed; it is
  Linux-specific; and it takes a string rather than rendering a value.
- **Workaround:** Resolved — `print to error <expression>` (PLAT-STDERR). It shares
  `print`'s rendering path, so every value shape prints identically, and stderr is
  unbuffered so it needs no flushing. Reference: `docs/reference.md` (Statements →
  "Print to standard error"); tests: `tests/run_stderr.sh`.

## 2026-07-28 — CC — while: PLAT-STDERR (running a fixture twice under --json-diagnostics)
- **Type:** language-surprise
- **Severity:** low
- **What:** `--json-diagnostics` takes a FILE and nothing after it. Passing program
  arguments the way the plain run mode accepts them fails with the usage text and
  exit 2, even though that usage line itself reads `FILE [args...]`:
  ```
  ./gbasic prog.bas one two                       ' args=2
  ./gbasic --json-diagnostics prog.bas one two    ' usage: ...  (exit 2)
  ```
  The dispatch for that mode matches `argc == 3` exactly (`src/main.c`), and
  `--help` documents it as `--json-diagnostics FILE`, so this is a documented
  limitation rather than a bug — but the shared usage line implies otherwise, which
  is what made it surprising. Same for `--ast`, `--tokens` and `--add-loads`.
- **Workaround:** Pass the parameter through the environment instead and read it
  with `env(name)`, launching via `/bin/sh -c "VAR=value ./gbasic --json-diagnostics
  FILE"`. Used in `tests/native_platform/plat_stderr_json.bas`, which needs one
  fixture to run in two modes from an identical path, line and column so the
  runtime's diagnostic is byte-comparable between the runs.

## 2026-07-29 — CC — while: PLAT-STRIDX/PLAT-ARRIDX (measuring cost curves)
- **Status 2026-08-22:** RESOLVED — `monotonic()` exists and resolves sub-second; verified against rc3. The shell-side timing in run_stridx/arridx predates it and still works, so it was left alone.
- **Type:** missing-feature
- **Severity:** medium
- **What:** gBASIC cannot time anything shorter than a second. `epoch()` returns
  whole seconds, so every duration a program can measure itself is an integer:
  ```
  t0 = epoch()
  ... work ...
  print "secs=" + (epoch() - t0)      ' prints 0, or 1, and nothing between
  ```
  Two phases of performance work needed sub-second numbers, and none of them
  could be produced from inside the language. It also means a gBASIC program
  cannot measure its own hot spots, cannot report a rate, and cannot implement a
  timeout finer than a second — and STU-5A's stored run durations are whole
  seconds for this reason, not by choice.
- **Workaround:** Time the whole process from outside, with
  `/usr/bin/time -f "%e" ./gbasic prog.bas` or `date +%s.%N` either side, and
  subtract a do-nothing run to remove startup. Used throughout
  `tests/run_stridx.sh` and `tests/run_arridx.sh`, which is also why their
  performance tiers live in the shell runner rather than in a `.bas` fixture.
  The fixture prints a checksum so the runner can tell a fast run from one that
  silently did nothing. A monotonic sub-second clock is already on the platform
  list; this is the concrete cost of not having one.

## 2026-07-29 — CC — while: cleaning up after STU-4/STU-4B test runs
- **Status 2026-08-24:** RESOLVED. The decision this entry deferred ("arming it
  changes the semantics of any deliberately detached child, so it wants its own
  decision") turned out to be already made, in `docs/reference.md`: *"at program
  exit any still running are killed and reaped, so nothing this interpreter
  started outlives it"* — in bold, written before this entry. There is no
  detached-child use case to weigh, because the language documents that it does
  not have one; an opt-out would be a documented way to break a documented
  promise. What remained was that the promise rested on a userspace teardown pass
  that SIGKILL skips, and a guarantee about surviving a kill can only be made by
  the kernel. All three fork sites now arm PDEATHSIG between fork and exec
  (`proc_arm_parent_death`), which also closes the fork→exec→arm race exactly —
  against a recorded pid rather than the actor path's `getppid() == 1`, which was
  additionally wrong when gbasic is pid 1 in a container. **Lesson:** before
  deferring a decision, check whether the docs already made it.
- **Type:** bug
- **Severity:** medium
- **What:** A child started with `process.start` outlives its parent
  indefinitely if the parent is killed rather than exiting cleanly. Found four
  `./gbasic --json-diagnostics …/run-doc-1-1.bas` processes still sleeping two
  days after the runs that created them (started Jul 27 16:18 and Jul 28 03:07,
  reparented to init, three of them with their working directory already
  deleted). Only the ACTOR path arms a death signal — `eval_run_actor` calls
  `prctl(PR_SET_PDEATHSIG, SIGTERM)` and additionally re-checks `getppid() == 1`
  to close the fork/arm window (`src/eval.c:9141`). The two `process.*` fork
  sites, `process_launch` and `process_do_run`, fork and `execvp` with neither.
  STU-4's session engine does sweep orphans *during* a run — the STU-4B scratch
  file left on disk recorded `orphans_before_sweep=2 swept=2` — so the gap is
  specifically the case where the sweeping parent never gets to run: an
  interrupted or killed test runner, or any gBASIC program that is SIGKILLed
  while holding live child handles.
- **Workaround:** None applied; killed the strays by hand (all four went down on
  SIGTERM). NOT fixed here — arming PDEATHSIG on `process.start` would change
  the semantics of any deliberately detached child, so it wants its own decision
  rather than a drive-by. Recorded so the next process-lifetime phase starts from
  evidence. Until then, a runner that launches gBASIC children should kill its
  own process group on exit rather than trusting the child to notice.

## 2026-07-29 — CC — while: PLAT-DEBT 2
- **Type:** bug
- **Severity:** medium
- **Status update to the 2026-07-28 `--json-diagnostics` entry above:** RESOLVED
  for `--json-diagnostics`, which now accepts and binds `FILE [args...]` exactly
  as run mode does. It was the mode in the wrong: it RUNS the program (it reaches
  `eval_program`, and already called `eval_set_program_args` with an empty list),
  so arguments were always meaningful there — the dispatch just matched
  `argc == 3`.
  The other three named in that entry — `--ast`, `--tokens`, `--add-loads`
  (and `--add-uses`) — were the *documentation* in the wrong, and are unchanged:
  they only inspect the source and never run it, so a program argument there
  could only be accepted and ignored. They keep rejecting it, and the usage line
  now shows two shapes instead of implying one. The env-var workaround recorded
  in the earlier entry is no longer needed for `--json-diagnostics`.

## 2026-07-29 — CC — while: PLAT-DEBT 4
- **Type:** bug
- **Severity:** medium
- **Status update to the 2026-07-28 modifier-clause escape entry above:** RESOLVED.
  A string literal now means the same thing inside a `(...)=` modifier clause as
  it does anywhere else. `p(split "\n") = s` splits on a newline; `\t`, `\"`,
  `\\` and `\u{...}` all behave as they do in an ordinary expression, and an
  invalid escape raises instead of passing through as literal text.
- **What it actually was:** not one bug but THREE string scanners that had to
  agree and did not, none of which is the ordinary string lexer — a modifier
  clause is deliberately captured as raw text so a multi-word phrase like
  `split ","` can be separated into name and argument only once the registered
  modifiers are known.
  1. `modifier_lparen_ahead` (`src/parser.y`) decides whether `(` opens a clause
     at all. Its string skip had no escape handling, so `"\""` read as two
     strings, the second unterminated — it gave up and the clause silently
     degraded to an ordinary parenthesised expression.
  2. `modifier_content_token` (`src/lexer.c`) finds the `)` that closes the
     clause. It tested `current[-1] != '\\'`, the usual broken approximation,
     which cannot tell `\"` from `\\"`. Its direct sibling `lens_content_token`,
     thirty lines below, already tracked escapes properly — which is what makes
     this an oversight rather than a decision.
  3. `eval_modifier_arg_text` (`src/eval.c`) turns the argument into a value. It
     stripped the quotes and took the bytes verbatim. THIS is the one that
     produced the silent wrong answer in the original report; the other two
     produced loud parse failures.
- **Workaround:** none needed now. The variable-binding workaround still works
  and the fixtures that use it were left alone. Held in step by
  `examples/modifier_escape_test.bas`, which emits every escape through both the
  clause path and the ordinary literal path and requires the two to be
  byte-identical, so fixing one scanner and not the others fails a test.

## 2026-07-31 — CC — while: Studio STU-2B (wiring the shell's first input handlers)
- **Type:** missing-feature
- **Severity:** medium
- **What:** the `gi` bridge has **no way to emit a signal**. The dispatch table
  (`gi_eval_call`, `src/eval.c:15560`) is `require/new/new_struct/get/set/
  struct_get/struct_set/call/invoke/connect/disconnect/enum/is_a/type_name/main/
  quit/timeout/idle/source_remove/watch_fd/watch_mailbox/variant_*` — there is no
  `emit`, no `signal_emit`, and `g_signal_emit_by_name` is not introspectable, so
  `gi.invoke` cannot reach it either. A GTK program written in gBASIC therefore
  has no direct way to test its own handlers: you can `gi.connect` a callback but
  you cannot make it fire.
- **Workaround:** synthesise the signal through an introspected method that emits
  it as a documented side effect. Verified against GTK 4.22:
  - `gi.call(row, "activate")` → `row-activated` on the parent GtkListBox — sync
  - `gi.call(listbox, "select_row", row)` → `row-selected` — sync
  - `gi.call(notebook, "set_current_page", n)` → `switch-page` — sync
  - `buffer.text = s` (GtkTextBuffer) → `changed` — sync, and fires **twice**
    (delete then insert); the first fire sees an EMPTY buffer, so a handler that
    mirrors buffer text into a model must tolerate a transient "".
  - `gi.call(button, "activate")` → `clicked` **asynchronously**, ~250 ms later
    via GtkButton's own activate timeout. It does *not* fire inline, so a test
    that clicks a button has to give the main loop back (`gi.timeout`) rather
    than asserting on the next line.
  Also verified: rebuilding a GtkListBox (remove every row, re-append) from
  inside that same listbox's `row-activated` handler is safe under
  `G_DEBUG=fatal-criticals` — no criticals, and the box stays usable.
  This is enough to test input end-to-end and no language change was needed, but
  a first-class `gi.emit(obj, signal, args...)` would make it direct rather than
  a per-widget scavenger hunt, and would cover signals no method happens to emit.
  Used by gbasic-studio `tests/run_studio.sh` (`ui_gui`, `ui_gui_cold`).

## 2026-08-01 — CC — while: Studio STU-2D (building a list of strings)
- **Type:** language-surprise
- **Severity:** low
- **What:** `+` concatenates strings and adds numbers, but on two arrays it raises
  `arithmetic operator '+' expected number but got array`. Splitting a long list
  across statements the obvious way (`a = ["x"]` then `a = a + ["y"]`) therefore
  fails at run time, not at parse time. There is no `concat`/`extend` builtin
  either — `append(arr, value)` adds ONE element, so joining two arrays means a
  loop.
- **Workaround:** a single array literal spanning several physical lines, which
  *does* parse (`a = ["x",\n "y",\n "z"]` works). Good outcome for this case, but
  a list assembled conditionally still needs a `for each ... append` loop. An
  array `+` (or a `concat(a, b)`) would remove it; UNLEARN.md's operator section
  says `+` concatenates "when either operand is a string" and is silent on
  arrays, so the failure is only discoverable by hitting it.

## 2026-08-01 — CC — while: Studio STU-2D (two windows at once)
- **Type:** doc-gap
- **Severity:** medium
- **What:** `gtk.application(app_id)` builds a `Gtk.Application` with default flags,
  which is SINGLE-INSTANCE. A second process running the same program therefore
  does not open a second window: it registers as a remote, forwards "activate" to
  the first process and exits, having printed nothing. Worse for the first
  process — it receives an extra "activate", so an app that builds its window in
  that handler builds a SECOND one over the same globals and ends up with two of
  every signal handler. In Studio this surfaced as a display test that
  occasionally saw one synthesised click land twice, which took a while to trace
  back to a stdlib default. `gtk.bas` documents no flags parameter and says
  nothing about instance semantics.
- **Workaround:** build the application by hand, which `gtk.bas`'s header already
  sanctions ("callers drop straight down to the raw gi bridge for anything not
  wrapped here"):
  `solo = gi.enum("Gio.ApplicationFlags.NON_UNIQUE")` then
  `gi.new("Gtk.Application", "application-id", id, "flags", solo)`
  (with `gi.require("Gio", "2.0")` first). Either a `flags` parameter on
  `gtk.application` or one sentence in its comment naming the default would have
  saved the hunt — the failure mode is silent and acts at a distance.

## 2026-08-01 — CC — while: ARI Phase 2 (locating a literal anchor in a report line)

- **Type:** language-surprise
- **Severity:** medium
- **What:** `find` and `match` are the literal and regex halves of the same
  operation, and they report a miss **differently**:

  ```basic
  print type(find("abc", "z"))     ' nothing
  print type(match("abc", "z"))    ' unknown
  ```

  `match` returning `unknown` is deliberate — it is the NA policy, and
  `is_unknown` is the documented miss test (docs/text_design.md §3). But `find`
  predates that policy and returns `nothing`, so the obvious guard silently does
  not fire:

  ```basic
  idx = find(hay, needle)
  if is_unknown(idx) then return unknown end if   ' never true on a miss
  r = idx + 1                                     ' arithmetic operator '+' expected number but got nothing
  ```

  The failure surfaces a few frames away from its cause, in whatever arithmetic
  first touches the null. Adding regex to the core made this worse, not better:
  there are now two closely-related builtins with two miss conventions, and
  nothing warns you which one you are holding.
- **Workaround:** check both in any helper that can take either path
  (`is_nothing(idx)` then `is_unknown(idx)`), so callers see one miss value.
  See `stdlib/ari.bas` `_find_token`. A real fix would be to decide one
  convention for miss across the string builtins; changing `find` is a breaking
  change and would need its own phase.

## 2026-08-01 — CC — while: ARI Phase 2 (printing parsed money amounts)
- **Status 2026-08-22:** RESOLVED by PLAT-NUMFMT (2026-08-14) — numbers print shortest-round-trip, so cents survive; money values were always exact. The integer-cents test device is gone.

- **Type:** bug
- **Severity:** high
- **What:** `print` and `string()` render numbers with about **6 significant
  digits**, so any amount from $10,000.00 up silently loses its cents:

  ```basic
  v = 13586.25
  print v            ' 13586.2    <- a cent has vanished
  print string(v)    ' 13586.2
  print v * 100      ' 1358625    <- the VALUE is fine
  print v = 13586.25 ' true
  ```

  The stored value is exact; only the rendering is lossy. That distinction is
  cold comfort in a reporting library, where the rendering *is* the product — a
  teller totals report printed through gBASIC would be wrong on every line over
  $9,999.99, and wrong quietly. It also makes golden tests misleading: a golden
  captured from `print` cannot distinguish 13586.25 from 13586.20.
- **Workaround:** in `examples/ari_teller_test.bas`, money is displayed as
  integer cents (`v * 100`) so the golden proves what was parsed. That is a test
  device, not a fix. Previously noted as a "%g number-display precision" gap
  during the bitwise work; recording it again with a concrete cost, because it
  is materially worse for money than for the bit patterns that first surfaced it.

## 2026-08-01 — CC — while: ARI Phase 2 (converting a parsed date to a value)

- **Type:** missing-feature
- **Severity:** medium
- **What:** gBASIC has a `datetime` value kind, but no way to **construct one
  from year/month/day at run time**. There is no `date(y, m, d)` builtin, and no
  date literal I could find — `d = 2024-03-15` parses as arithmetic and yields
  the number 2006. The only constructors are `now()` and `from_epoch(secs)`, and
  `from_epoch` applies a timezone shift:

  ```basic
  print from_epoch(1710460800)    ' 2024-03-14 20:00:00  (asked for the 15th UTC)
  ```

  So a library that parses `27/12/2021` out of a report cannot turn it into a
  native date without either computing an epoch and then fighting the timezone
  back off it, or inventing a timezone the source document never specified.
- **Workaround:** `ari`'s `as date` yields a **normalized ISO string**
  (`"2021-12-27"`) rather than a `datetime`. That is deterministic, timezone-
  free, lexically sortable and comparable, and it round-trips — but it is not
  what docs/text_design.md §4 promised ("type keywords map to native gBASIC
  values"), so the design is now ahead of the language on this point. A
  timezone-free `date(y, m, d)` constructor would close it.

## 2026-08-01 — CC — while: scoping ARI Phase 3 (native value conversion)

- **Type:** doc-gap
- **Severity:** low
- **Status update / CORRECTION** to the entry above, "*while: ARI Phase 2
  (converting a parsed date to a value)*", which claimed gBASIC has **no way to
  construct a date at run time**. **That was wrong.** Dates and money are built
  with **assign modifiers**, not functions or literals:

  ```basic
  m(USD) = 12.34            ' money
  d(date) = "2021-12-27"    ' datetime
  s = "2019-03-04"
  e(date) = s               ' works from a runtime string too
  ```

  Both verified. The `date` modifier takes an ISO-like string and is
  timezone-free, so it is exactly the constructor the earlier entry said did not
  exist. `from_epoch` and its timezone shift were never the only route.
- **What actually went wrong:** I searched for a `date(...)` builtin and a date
  *literal*, found neither, and concluded there was no constructor — without
  checking the modifier surface, which is where gBASIC puts typed construction.
  The real gap is a **documentation** one: `docs/reference.md` describes money
  and datetime values but does not show how to make one, and nothing in
  `docs/ai/COOKBOOK.md` covers it either. That is why a fairly careful search
  missed it, and it will keep costing whoever looks next.
- **Workaround:** none needed. ARI Phase 3 can convert to native values. The
  ISO-string intermediate `as date` already produces turns out to be precisely
  the input the `date` modifier wants, so the two compose.

## 2026-08-01 — CC — while: ARI Phase 3 (native money conversion)

- **Type:** doc-gap
- **Severity:** low
- **Status note** on the entry above, "*while: ARI Phase 2 (printing parsed
  money amounts)*", which recorded that `print` loses cents above $9,999.99.
  That entry stands for plain NUMBERS — but a **native money value prints
  correctly**:

  ```basic
  v = 13586.25       : print v      ' 13586.2    <- number, cent lost
  m(USD) = 13586.25  : print m      ' 13586.25   <- money, exact
  ```

  So the mitigation for anything monetary is to hold it as money rather than as
  a number, which is what `ari`'s `as money` now does. Both ARI goldens dropped
  their integer-cents workaround as a result and show amounts as a reader would.
  The underlying `%g` behaviour for plain numbers is unchanged and still wrong
  for financial work that has not converted.

## 2026-08-03 — CC — while: scanning the 15,871-workbook Enron corpus for xlsx function usage

- **Type:** missing-feature
- **Severity:** medium
- **What:** `tools/xlsx_function_scan.bas` walks a directory in-process, and
  that shape cannot survive a real corpus. Two independent reasons, both found
  by reading the runtime rather than by the scan blowing up:
  1. `list_files` does not recurse (`src/eval.c`, a plain `opendir`), so a
     nested corpus is silently under-scanned rather than refused.
  2. **`xlsx.open` raises, and gBASIC cannot catch a raise.** One malformed
     workbook in thousands aborts the entire scan and yields no data at all.
     The scanner's own comment claimed a "pre-validation" guard, but no such
     guard was ever in the code — the comment described an intent.

  This is the same shape that produced `try_decode` (PLAT-JSON): an operation
  that must report failure as a *value* because there is no way to recover from
  a raise. A batch tool over untrusted inputs needs that, and `xlsx.open` is
  exactly such an operation.
- **Workaround:** drove the scan from a shell loop, **one `gbasic` process per
  workbook**, so a raise costs exactly that file and the exit status identifies
  it. This turned out to be a benefit as well as a workaround — the failure list
  *is* the robustness data, and it is what located the partless-sheet bug (400
  files, 2.5%, all 400 failures the same cause). 14-way parallel, ~4 minutes for
  15,871 files. Not a substitute for a fix: the natural in-process idiom is
  still unavailable, and the eventual answer is probably an `xlsx.try_open`
  returning `{ok, workbook, message}` alongside the raising form, mirroring
  `try_decode`/`decode`.
- **Related, and genuinely fixed here:** the corpus also showed
  `xlsx.sheets`/`xlsx.cells` contradicting each other on macro sheets. That one
  was a real defect and is fixed, with the measurement recorded in
  `docs/xlsx_design.md` §13.I.

## 2026-08-09 — CC — while: pinning NOW()/TODAY() in a golden test
- **Status 2026-08-22:** the underlying limitation is RESOLVED by PLAT-NUMFMT — a serial now prints in full. The split-assertion technique in the fixture remains good practice and was left in place.

- **Type:** language-surprise
- **Severity:** low
- **What:** an Excel date serial cannot be golden-tested through `print`.
  `print` renders numbers with roughly six significant digits, so the serial
  46237.5674884 (2026-08-03 13:37:11) comes out as `46237.6`. A golden over the
  raw value therefore pins the DAY and almost nothing else — the time of day,
  which is the half most likely to be wrong, is rounded away before it can be
  compared.

  Not the same entry as the money/`%g` one already logged: that was about cents
  being lost from a value someone would read. This is about a test being unable
  to observe a difference the code genuinely computes.
- **Workaround:** assert the two halves separately, each in a range `print` can
  represent exactly — `floor(n)` for the day and
  `floor((n - floor(n)) * 86400 + 0.5)` for the seconds of day. Both are small
  integers, so the golden pins every digit. `tests/xlsx_volatile_test.bas`
  documents the reasoning inline so the next person does not "simplify" it back
  into printing the serial.
- **Also worth knowing:** the underlying computation was verified correct to
  full precision by cross-checking against LibreOffice, which is where the real
  confidence comes from; the split assertion is what makes it *repeatable in
  CI*.

## 2026-08-11 — CC — while: building stdlib/grid.bas (L2, ARI-for-grids)

- **Type:** doc-gap
- **Severity:** medium
- **What:** a library's dependency on another library must be declared INSIDE
  the `library` block, and a top-level `load` silently does not work:

  ```basic
  load frame            ' file top level -- does NOT put frame in scope for
  library grid          ' this library's own functions
      function f()
          return frame.from_rows([])   ' invalid function call: frame.from_rows
      end function
  end library
  ```

  The correct form, as `stats.bas` does over `matrix.bas`:

  ```basic
  library grid
      load frame from "frame.bas"
      ...
  ```

  What made this cost real time is that the broken form **works whenever the
  CALLER also loads the dependency**. My first tests did `load grid` and
  `load frame` in the program, so everything passed; the failure only appeared
  once a test loaded `grid` alone — which is how every real user would call it.
  A library shipped that way would look fine in its own test suite and break in
  the first program that used it.
- **Workaround:** none needed — the in-block form is correct and documented by
  example in `stats.bas`, `forensics.bas` and `screener.bas`. But nothing in
  `docs/reference.md` or `docs/ai/COOKBOOK.md` states the rule, and the failure
  mode (works until the caller stops loading your dependency for you) is not
  one a reader would guess.
- **Also:** `has_key` does not exist; the record key-presence builtin is
  `has(record, key)`. Found by writing the former and reading `builtins.c`.

## 2026-08-12 — CC — while: xlsx L2/L3/L4 and the corpus scans (a batch)

Logged late, in one batch, which is itself the first entry: the house rule says
*append before continuing* and I did not, so several of these were carried in
working memory across days instead of written down. That is exactly how a
finding gets lost.

### (a) Records are a linear-scan association list, and there is no map type
- **Type:** perf
- **Severity:** high
- **What:** indexing data by string key is O(n^2) to build, and nothing says
  so. Measured on this machine:

  | fields | build time |
  |---|---|
  | 2,000 | 28 ms |
  | 4,000 | 91 ms |
  | 8,000 | 333 ms |
  | 16,000 | 744 ms |

  `src/eval.c` looks a field up with `for (size_t i = 0; i < record.count; i++)`.
  I wrote the natural implementation of a sheet index — cells keyed `"r,c"` —
  and it could not run on a real workbook at all: a 182,000-cell sheet is about
  1.6e10 comparisons and the first corpus file tried timed out at 120 s.
- **Workaround:** sparse parallel per-row arrays with a binary search for the
  row (`stdlib/grid.bas`), and ultimately a new C verb `xlsx.grid` returning
  column-oriented arrays so the index is never built in gBASIC at all.
- **Why this is core work, not a library concern:** it caps what anyone can
  build in the language, silently, at a size small enough to miss in testing
  and large enough to matter in use. There is a proven template in this
  codebase: strings (PLAT-STRIDX) and arrays (PLAT-ARRIDX) were both rescued
  from quadratic behaviour by adding an index behind an unchanged API. Records
  are the third member of that family and the only one still unfixed.

### (b) `print` renders about six significant digits
- **Type:** bug
- **Severity:** high (for the domain this is aimed at)
- **What:** every test written this session had to route around it.
  `265550.75` prints as `265551`; `23750.25` as `23750.2`; the Excel date
  serial `46237.5674884` as `46237.6`. A money VALUE prints exactly, but data
  read from a spreadsheet arrives as plain numbers, so the money path does not
  save you.
- **Workaround:** assert by COMPARISON rather than by printed text
  (`print sum(...) = 265550.75`), and for date serials split the value into
  day and seconds-of-day, each small enough to survive. Both are documented
  inline in the tests so nobody "simplifies" them back.
- **Note:** this is separate from the earlier money/`%g` entries. Those were
  about a value a person reads; this is about a test being unable to observe a
  difference the code genuinely computes.

### (c) Reserved words cannot be record keys, and literal keys must be identifiers
- **Type:** language-surprise
- **Severity:** medium
- **What:** the natural vocabulary for a mapping spec collides with the
  keyword namespace. `{ from: [...], as: "money" }` is a parse error, so the
  spec ships as `names:`/`kind:` — worse names, chosen by the grammar rather
  than by meaning. Previously the same thing forced `next_at`, `halt`,
  `message`. Separately, a record LITERAL accepts only identifier keys, so
  `{ "Rate (%)": 1 }` will not parse and the record must be built by
  assignment.
- **Workaround:** rename the fields; build by assignment when a key is not an
  identifier.
- **Analysis, because this one looks cheaper to fix than it seems:** both
  places are CLOSED CONTEXTS in the grammar. `record_field_list`
  (`src/parser.y:1304`) requires `IDENT` immediately before `COLON`/`OP_EQ`,
  and field access is `DOT IDENT`. In both positions nothing but a field name
  is legal, so a `field_name` nonterminal — `IDENT` plus the keyword tokens,
  each yielding its own spelling — would admit `from:` and `rec.from` with no
  quoting on either side.

  What is NOT known, and must be measured rather than assumed: whether that
  introduces LALR conflicts. `DOT IDENT` appears in seven rules including
  method calls, lvalues and watch paths, and the record rule also carries the
  PBI `IDENT (policy):` form. The experiment is cheap — add the nonterminal,
  run bison, count new conflicts — and it should be run before anyone promises
  this.

  Quoted keys would still be wanted for names that are not identifiers at all
  (`"Rate (%)"`), which is what bracket access already handles.

### (d) Small gaps that each cost real time
- **Type:** missing-feature
- **Severity:** low
- **What:** no modulo operator (`i % 6` is a lexer error; written as
  `i - floor(i / 6) * 6`); the record key-presence builtin is `has`, not
  `has_key`, and is discoverable only by reading `src/builtins.c`; still no
  line continuation, which shapes how every multi-line expression is written.

## 2026-08-12 — CC — while: testing whether entry (c) above is cheap to fix

- **Type:** language-surprise
- **Severity:** medium
- **Status update on (c).** The grammar experiment was run rather than argued,
  and it split the problem in two:

  * **Record KEYS: done.** A `field_name` nonterminal (`IDENT` plus the keyword
    tokens, each supplying its own spelling) admits `{ from: 1, next: 2,
    error: 3 }` with **zero new LALR conflicts** and every suite green,
    including the 283 negative tests — which mattered, since turning keywords
    into field names could have swallowed parse errors those tests expect.
  * **DOT access: not the same problem.** `rec.next` still fails. The reason is
    that `a.b` is assembled in the LEXER, which can emit a single
    `QUALIFIED_IDENT`, so admitting keywords after a dot is a lexer change, not
    a grammar one. My earlier analysis said both sides were closed contexts in
    the grammar; that was right about record keys and wrong about dot access,
    and the parse error names `QUALIFIED_IDENT` explicitly.

  Also learned: `as` and `from` are not declared parser tokens at all. The
  lexer emits `TOKEN_AS`, the grammar has no rule for it, and the result is an
  undeclared-token syntax error rather than a keyword clash. So `as:` needs the
  token declaring before it can join the field-name list; `from:` already works
  because `from` lexes as an ordinary identifier.
- **Workaround:** none needed for keys. For a keyword field in dot position,
  bracket access reaches it today.

- **Follow-up, same day:** `as` now works as a field name too. It needed the
  TOKEN DECLARING as well as the grammar rule — the lexer emits it for ARI's
  `as money` conversions, but the parser had no rule for it at all, so it hit
  the token mapper's default arm and was reported as an unexpected token. Zero
  new conflicts; the ARI suite (10 cases, where `as` is load-bearing in the
  modifier syntax) is green, as are the 283 negative tests. `stdlib/consolidate.bas`
  can now be renamed from `names:`/`kind:` to the natural `from:`/`as:`, which
  is left as a separate change rather than mixed into a parser commit.

## 2026-08-13 — CC — while: fixing entry (a) above (records as a map)

### Status update on 2026-08-12 (a): fixed, and it was TWO costs not one
- **Type:** perf
- **Severity:** was high
- **Resolved.** Records now carry a lazily-built hash index from field name to
  slot, and the field array is shared with copy-on-write instead of being
  duplicated on every read. `tests/run_recidx.sh`.
- **The finding worth recording is that the index alone fixed nothing.** With
  the index in and sharing not yet done, building a record by string key went
  from 3.42 s to 0.04 s at 32 000 fields — which looked like the fix, and was
  the only thing my first benchmark measured. But `env_get` calls `value_copy`
  on every read of a variable, and `value_copy` on a record duplicated the whole
  field array, so every READ still cost O(fields) *and threw the freshly built
  index away*. Measured: 300 000 lookups of ONE key against a 1 000-field
  record 0.65 s, against 8 000 fields 8.41 s — a fixed amount of work growing
  with the size of the record. A loop reading n keys stayed quadratic.

  This is written down two hundred lines above the code I was editing, in the
  PLAT-STRIDX comment: *"Sharing and caching are one mechanism, not two: fixing
  either alone leaves a per-character loop quadratic."* Strings needed both.
  Arrays needed both. Records needed both. I measured the write path, saw a
  85x improvement, and nearly stopped.
- **What caught it:** not a test. A mutation test — deliberately breaking the
  index to check the new fixture could go red — did NOT go red, which made no
  sense until a trace showed the record being copied (and its index rebuilt)
  between the write and the read. The test I had written was passing for the
  wrong reason.
- **Lesson for the next one of these:** a per-element cost has a *build* side
  and a *read* side and they are separately quadratic. Benchmark both before
  claiming the class changed. The `tests/run_recidx.sh` shape tiers are split
  along exactly that line — ops that touch every field are gated as linear, ops
  doing FIXED work against a GROWING record are gated as flat — because the flat
  tier is the one that was failing and a suite of linear-only gates would have
  reported the half-fix as done.

### `=` on two records is always true
- **Type:** bug
- **Severity:** medium
- **What:** `{ x: 1 } = { y: 2 }` evaluates to `true`, as does every other pair
  of records. Confirmed against an untouched binary, so it is pre-existing and
  not something the work above introduced. `value_storage_equal` implements
  record comparison correctly (count, then each field by name); the `=`
  operator does not reach it for records.
- **Why it cost me time:** I wrote a test asserting that two records built with
  DIFFERENT keys are unequal. It passed. It would have passed against any
  implementation, including one where the index resolved every name to slot 0.
  A test that cannot fail is worse than no test, and this one looked like the
  strongest check in the file.
- **Workaround:** compare `encode(a) = encode(b)`, which walks the fields in
  slot order and so sees content and order both. Used in
  `tests/recidx_test.bas`, with the reason written inline so nobody
  "simplifies" it back to `=`.
- **Not fixed here:** it is a separate defect in the comparison operator, and
  fixing it will move goldens wherever a program is currently relying on two
  records comparing equal.

### A refcounted value needs to know which pointers are owners
- **Type:** language-surprise
- **Severity:** medium (for anyone editing the runtime)
- **What:** making the record field array refcounted was straightforward except
  for one thing: `Value` is passed around as both an owner and a borrow with
  nothing in the type to say which. My first version detached inside
  `record_find`, on the reasoning that a caller taking a writable pointer must
  own the record. Called on a borrow, that decrements a refcount the caller
  never held, and the real owner plus any legitimate copy are then both holding
  an array whose count is one too low — a double free, which surfaced as the
  webserver dying on its third request.
- **Workaround / resolution:** detach only where ownership is structural —
  `resolve_lvalue_ref`, which by construction walks owned storage, and
  `record_set`, which is handed a record to mutate. That is the same rule
  `array_ensure_unique` already follows, which I should have read first: the
  answer for the third member of the family was written down for the second.
- **Also:** the two real defects here (this one, and an uninitialised `refs` on
  the path that grows an empty record) were both found by valgrind and neither
  produced a wrong VALUE — the suites were green when the first one was live.
  For a refcounting change, a valgrind tier is not an extra; it is the tier.

## 2026-08-14 — CC — while: PLAT-NUMFMT, fixing the six-digit `print`

### Status update on 2026-08-12 (b): fixed
- **Resolved.** `format_number` in `src/eval.c` emitted `%g`, six significant
  digits. It now emits the **shortest decimal that reads back as the same
  double**, so `265550.75` prints as `265550.75`, `23750.25` as `23750.25`, and
  the serial `46237.5674884` in full. The integer branch is untouched: an
  integer-valued double below 2^53 still prints plainly, so ids, epoch seconds
  and bitwise results are unaffected.
- **Why shortest rather than `%.17g`:** both round-trip, but `%.17g` renders
  `0.1` as `0.10000000000000001`. Shortest-round-trip is the only rule that is
  simultaneously lossless and not noisy, and it makes `number(string(x)) = x` a
  property the language can assert about itself — which is the load-bearing
  tier in `tests/run_numfmt.sh`, because unlike a list of expected digit
  strings it cannot rot.
- **Cost, stated plainly:** floating-point error is now VISIBLE.
  `print(0.1 + 0.2)` shows `0.30000000000000004` where it used to show `0.3`.
  That is the honest rendering of a value binary floating point cannot hold, and
  the old format was concealing the difference rather than removing it — but it
  is a real change in what a program's output looks like, and any program
  printing derived floats will look noisier. `round(x, 2)` for display, or a
  money value, both still print tidily.
- **Rebaseline:** 17 goldens moved, all in the same direction (digits that were
  being truncated): 13 stats examples, plus `xlsx_compile`, `xlsx_consolidate`,
  `xlsx_modern` and `insiders_cluster`. Listed here because a golden that moves
  is supposed to be a deliberate, enumerated act.
- **What did NOT change:** the tests that assert by COMPARISON rather than by
  printed text stay that way. The formatter gap was the original reason for the
  idiom, but it is the better assertion regardless — it tests that the pipeline
  preserved a value rather than that the interpreter can display one. The stale
  *justifications* in `CLAUDE.md` and `docs/xlsx_design.md` were updated rather
  than left to become the next six-week-old lie (cf. the PLAT-DEBT 1 rule).

### The oracle tier was vacuous on the first attempt
- **Type:** doc-gap (test-design, really)
- **Severity:** medium
- **What:** the suite's independent tier dumped every rendered number and had
  awk recompute the shortest form of each, requiring agreement. It passed
  against the **unfixed** binary. The reason is circular and worth remembering:
  awk parsed *our own printed text*, and the shortest representation of the
  double that `0.333333` denotes is `0.333333`, so a truncated rendering agrees
  with itself. The tier could detect spurious digits and was structurally
  incapable of detecting the actual defect.
- **Workaround:** the dump now emits a **recipe** (`div 1 3<TAB>0.3333333333333333`)
  and the checker recomputes the value from the recipe in its own arithmetic,
  never reading our number; the two meet only at the comparison. Every recipe is
  one correctly-rounded IEEE primitive, so both languages land on the identical
  double. Proven red at 2590 of 4070 disagreements against the pre-change binary.
- **The general lesson:** an oracle fed the output it is checking is not an
  oracle. It has to reach the expected answer by a path that does not pass
  through the thing under test — the same reason `xlsx.check` uses Excel's
  cached values rather than our own evaluator's.

### `1e20` is not a number — it lexes as a duration
- **Type:** language-surprise
- **Severity:** low
- **What:** gBASIC has no exponent literal. `print(1e20)` fails with
  `unknown duration unit: e20`, and `-1.2345678901234567e-308` fails with
  `unknown duration unit: e` followed by a type error, because the duration
  syntax claims the trailing identifier. Nothing about the message points at
  scientific notation, so it reads as a lexer bug until you know.
- **Workaround:** build the value from text — `number("1e20")`. Used throughout
  the width tier of `tests/numfmt_test.bas`, which needs the extreme doubles and
  cannot write any of them as literals. Documented in `docs/ai/UNLEARN.md`.
- **Note:** low severity because the workaround is one call and extreme
  magnitudes are rare in BASIC-shaped programs. It is logged because the
  diagnostic actively misleads, which is the expensive part, not the gap.

### Found while here, NOT fixed: `encode` and `print` now disagree
- **Type:** language-surprise
- **Severity:** low
- **What:** JSON `encode` renders numbers with `%.17g`, which this change did
  not touch, so the two surfaces now say different things about the same value:
  `print(0.1)` shows `0.1` while `encode({a: 0.1})` shows
  `{"a":0.10000000000000001}`. Both are lossless and both read back correctly —
  this is verbosity, not a wrong answer — but the inconsistency is new, and it
  is visible in anything that persists JSON, `stdlib/persist.bas` included.
- **Workaround:** none needed; the values are correct.
- **Deliberately out of scope:** PLAT-NUMFMT was about a program being unable to
  DISPLAY a value it computed. `encode` never had that problem. Fixing it means
  pointing `format_number` at the JSON writer and rebaselining every JSON
  golden, which is a separate, enumerable act rather than a rider on this one.
  Worth doing — every mainstream JSON emitter uses shortest-round-trip, and it
  would shrink persisted files — but as its own change.
- **Note:** `pg_parameter_text` also uses `%.17g` and should STAY that way. It
  is a wire format where maximum precision is the point and nobody reads it.

## 2026-08-14 — CC — while: scoping the next core-language item

### `=` on two compound values is unconditionally true — and it is not just records
- **Type:** bug
- **Severity:** high
- **What:** the 2026-08-13 note recorded this as "records compare equal". The
  real rule is broader and the cause is one line. `eval_comparison`'s final
  `else` (src/eval.c:22495) coerces BOTH sides with `value_number_or_zero` and
  compares as numbers. A record coerces to 0, an array coerces to 0, and a
  non-numeric string coerces to 0, so:

      {x:1} = {y:2}       -> true
      [1,2] = [3,4,5]     -> true
      []    = [1,2,3]     -> true
      [1,2] = "hi"        -> true      (array 0, string 0)
      {x:1} = 5           -> false     (accidentally right: 0 != 5)
      {x:1} = unknown     -> false     (caught by the earlier NULL/UNKNOWN arm)

  Ordering operators are the same coercion, so `{a:1} > {a:2}` is a silent
  false rather than a refusal.
- **The damaging consequence is not the operator, it is the search builtins.**
  `contains` and `find` route through `values_equal` -> `eval_comparison`, so a
  search through an array of records matches the FIRST element and reports
  success:

      people = [{name:"ann"}, {name:"bob"}]
      contains(people, {name:"bob"})   -> true    (right answer, wrong reason)
      contains(people, {name:"zed"})   -> true    (absent value "found")
      find(people, {name:"bob"})       -> 0       (index of ann)

  An array of records is exactly how every frame in the xlsx pipeline is
  represented, so this is live in the code we have been building on. `unique` is
  the honourable exception — it RAISES "unique supports only scalar array
  values" rather than guessing, which is what the others should have done.
- **Workaround:** none in use, because nothing in the suites depended on it —
  which is precisely why it survived. Compare records field by field yourself,
  or search with an explicit loop on a key (`p.name = "bob"`).
- **The fix is not far away:** `value_storage_equal` (src/eval.c:3382) ALREADY
  implements correct deep comparison for arrays and records, recursing properly,
  and is what watchers use to decide whether a value changed. `=`/`!=` need to
  reach it for compound kinds; the ordering operators should raise on compound
  operands rather than coerce, the way `unique` already does.
- **Note on evidence:** no golden can catch this class, because a golden records
  whatever answer the binary gives as the expected one. It is the third defect
  in a row of that shape (PLAT-RECIDX's cost, PLAT-NUMFMT's truncation, this),
  and all three were found by asking a question no test was asking rather than
  by a test going red.

## 2026-08-14 — CC — while: PLAT-EQ, fixing compound comparison

### Status update on the entry above: fixed
- **Resolved.** `eval_comparison` now has branches for arrays and records. `=`
  and `!=` delegate to `value_storage_equal`, which already implemented correct
  deep comparison and is what watchers use — so the operator and "did this
  change?" can no longer disagree. Ordering operators refuse compound operands
  (`arrays support only = and !=`), following the idiom the same function
  already used for functions, regexes, gobjects and boxed values. Record
  comparison is order-insensitive, since a record is a mapping and field order
  is how it was written rather than what it means.
- **What this fixed beyond the operator:** `contains`, `find` and `remove_value`
  became correct because they route through `values_equal`, and `consider` can
  now dispatch on a record's shape — which is a capability, not just a repair.
  It previously took its first branch whatever the subject was.
- **Zero regressions, zero golden movement** across every suite. Worth stating
  plainly rather than as reassurance: nothing in 215 examples, 287 negative
  tests or any module suite depended on the broken answer. That is precisely why
  it survived this long, and it is the argument for why a change this deep in a
  core value type was nonetheless safe to make.

### The tier that could not go red is the interesting one
- **Type:** doc-gap (test-design)
- **Severity:** medium
- **What:** every tier of `tests/run_equality.sh` was proven red against the
  pre-change binary except valgrind, which passed. That is not a weakness in the
  valgrind tier — it is the defining property of this defect class. The old code
  was memory-correct, crash-free, and produced a wrong answer. No sanitiser, no
  fuzzer over memory safety, and above all **no golden** could have caught it,
  because a golden records whatever the binary answers as the expected output.
  A golden written a month ago would have pinned `{x:1} = {y:2}` → `true` and
  actively defended it.
- **Workaround:** the fixture is self-checking — every line states its own
  expected answer and prints `ok` or a MISMATCH naming both sides — and every
  pair is additionally checked against a deep equality written in gBASIC, so the
  C comparison has an independent second opinion that shares no code with it.
- **The pattern across three fixes now:** PLAT-RECIDX (cost), PLAT-NUMFMT
  (truncation) and PLAT-EQ (wrong answer) were all found by asking a question no
  test was asking, never by a test going red. The suites are good at defending
  what they already assert and blind to what nobody thought to assert. Worth a
  deliberate sweep at some point for other "what does nothing ask?" questions,
  rather than waiting to trip over the next one.

### Found while here, NOT fixed: `print` renders strings inside an array as `?`
- **Type:** bug
- **Severity:** medium
- **What:** `print(["a", "b"])` outputs `[?, ?]`, and `print([1, "two", true,
  unknown])` outputs `[1, ?, ?, ?]` — only numbers survive. `string()` on the
  same array is correct (`["a"]`), so `print` and `string` disagree about how an
  array renders, which also means the obvious workaround
  (`print(string(arr))`) works.
- **Workaround:** `print(string(arr))`, or `join(arr, ", ")` for a flat list of
  strings.
- **Note:** pre-existing and unrelated to PLAT-EQ — found while checking what
  `keys()` returns, since `print(keys(rec))` shows `[?, ?]` and looks at first
  like `keys` is broken when it is fine. That misdirection is the expensive
  part. Not fixed here because it is a separate surface (the array-element
  formatter, not the comparison) and deserves its own change and golden pass.

## 2026-08-14 — CC — while: PLAT-RENDER, unifying print with string()

### Status update on the `[?, ?]` entry above: fixed, and it was bigger than reported
- **Resolved.** `print` had its own renderer. It understood numbers inside an
  array and nothing else, so beyond `["a","b"]` → `[?, ?]` the real headline was
  that **a record could not be displayed at all** — `print({a:1})` emitted the
  literal word `{record}`. `print` now delegates to `builtin_string_value`, and
  `tests/run_render.sh` requires `print v` and `print string(v)` to stay
  byte-identical across 58 value shapes.
- **The file already knew the argument.** The comment above `value_print_to`
  explains that `print` and `print to error` share one renderer precisely so
  they cannot drift apart on some value shape. That reasoning is right, and it
  had simply not been applied one level out. Worth remembering as a review
  question: when a comment justifies deduplicating two things, check whether a
  third belongs in the set.
- **Two goldens were defending the bug.** `examples/record_helpers_test.out` and
  `examples/conversion_builtin_test.out` contained `[?, ?]` and `{record}` as
  expected output, and `tests/native_platform/plat_stderr_parity_child.bas` had
  a comment reading "non-numeric (renders as ?)" — the defect documented as a
  feature. This is the golden failure mode from the PLAT-EQ entry, caught in the
  wild twice in one day.

### Delegating naively would have made `print` able to kill the program
- **Type:** bug (avoided)
- **Severity:** high, had it shipped
- **What:** `string()` renders compound values through the JSON encoder, which
  legitimately refuses anything with no JSON form. So `string([aDate])`,
  `string([aFunction])` and `string({when: aDate})` all **raised**. Pointing
  `print` at that would have converted a display operation into a
  program-ending error for values that display perfectly well.
- **Workaround:** the walker gained a third mode. `RENDER_JSON` (json_encode,
  strict), `RENDER_ENCODE` (encode — lenient about `unknown`, which `decode`
  reads back, but still refusing typed values), and `RENDER_DISPLAY`, which is
  **total**: for a typed or live kind it recurses into the single-value
  renderer, which has a text form for every one. No cycle, because that renderer
  only re-enters the walker for arrays and records.
- **The principle worth keeping:** displaying a value must never be able to fail.
  Encoding one may — `encode` refusing a date is correct, because a lossy token
  would produce text `decode` cannot read back. Those are different jobs and it
  was the shared implementation, not the shared intent, that conflated them.

### Durations had no text form at all
- **Type:** missing-feature
- **Severity:** medium
- **What:** `print(2 days 3 hours)` and `string(2 days 3 hours)` both produced
  the literal `{duration}`. Coherent between the two renderers, and useless in
  both — after the unification it was the only value kind a program could hold
  and not display.
- **Workaround:** resolved. Renders in the words the literal syntax uses, so
  what you read back is what you would write: `2 days 3 hours`, `1 day`
  (singular at 1), `0 seconds` for an empty duration rather than an empty line,
  which would be indistinguishable from a failure to print.

### A PLAT-NUMFMT golden was missed because its suite is display-gated
- **Type:** doc-gap (process)
- **Severity:** medium
- **What:** `tests/native_platform/boxed_struct.out` should have been
  rebaselined by PLAT-NUMFMT and was not. `run_native_platform.sh` is gated on
  GTK4 typelibs plus a display, so it was not in that day's sweep, and the
  failure only surfaced today. The value is honest — a `GdkRGBA` component is a
  C `float`, so 0.9 stored at single precision and widened back reads
  `0.8999999761581421`, which `%g` had been rounding away — but the point is
  that a whole suite silently sat outside the verification.
- **Workaround:** rebaselined, with the float32 explanation recorded in the
  fixture so the next reader does not file it as a bug.
- **Note:** the display-gated suites (`run_native_platform`, `run_native_editor`,
  `run_gtkui`, `run_datagrid`, `run_gi`) are the blind spot for any change to a
  shared renderer. This machine HAS a display, so there is no excuse for
  skipping them; they just are not in the reflexive list.

## 2026-08-14 — CC — while: the nested-number inconsistency PLAT-RENDER shipped

### I shipped a defect and the parity tier could not see it
- **Type:** bug
- **Severity:** medium
- **What:** an hour after PLAT-RENDER went out, `print(0.1)` gave `0.1` and
  `print([0.1])` gave `[0.10000000000000001]`. One value, two renderings,
  decided by whether it sat inside a container. Numbers nested in an array or
  record go through the shared encode/display walker, which had its own
  `snprintf(..., "%.17g", ...)` that PLAT-NUMFMT never touched — the unification
  made that second formatter reachable from `print` for the first time, so a
  pre-existing inconsistency became a visible one.
- **Workaround:** resolved. The walker now calls `format_number`, the same
  function `print` and `string()` use on a bare number.
- **THE TEST-DESIGN LESSON, which is the reason this entry exists.** PLAT-RENDER's
  headline tier asserts that `print v` and `print string(v)` are byte-identical
  across every value shape. It passed. It *had* to pass: both paths reach the
  same walker, so both were wrong in exactly the same way. **A parity tier proves
  agreement, not correctness** — the two things it compares can be two faces of
  one mistake. It is the same failure as PLAT-NUMFMT's first oracle, which fed
  awk our own printed text, and I wrote that lesson down the same day and then
  walked into the neighbouring version of it.
- **The other half was fixture coverage.** `render_parity_test.bas` had nested
  INTEGERS (`[1,2,3]`) and a top-level fraction, but no nested fraction — and
  integers render identically under any formatter, so the one shape that would
  have exposed it was the one missing. Nothing in 215 examples or 288 negative
  tests had a nested fraction either: the fix moved ZERO goldens, which is not
  reassurance but a measure of the hole.
- **Now asserted as an invariant, not as digits:** `string([v])` must equal
  `"[" + string(v) + "]"` over a generated battery, so it holds for values
  nobody listed. Proven red against the binary I had pushed an hour earlier.

### `encode` and `json_encode` now use shortest-round-trip too
- **Resolved** (this was the standing item from the PLAT-NUMFMT entry).
  `encode({a: 0.1})` was `{"a":0.10000000000000001}` and is now `{"a":0.1}`.
  Both forms round-trip exactly — shortest-round-trip IS the guarantee `%.17g`
  was there to provide — so nothing is lost, stored JSON gets smaller and
  readable, and it matches what every mainstream JSON emitter produces. A
  360-value `decode(encode(v)) = v` battery asserts the losslessness directly
  rather than trusting the argument.
- **Deliberately NOT changed:** `pg_parameter_text` and the PostgreSQL JSON
  parameter builder keep `%.17g`. Those are wire formats nobody reads, where
  maximum precision is the safe default and there is no consistency argument to
  serve. Noted at both sites so the next person does not "finish the job".

## 2026-08-15 — CC — while: returning to the xlsx track

### A keyword can be a record LITERAL key but still not follow a dot
- **Type:** language-surprise
- **Severity:** low
- **What:** the 2026-08-13 parser change made reserved words legal as record
  field names, and it half-landed in a way worth knowing. `{ as: 1 }` parses;
  `r.as` does not — `syntax error, unexpected AS, expecting IDENT or
  QUALIFIED_IDENT`. Measured across a sample: `from`, `kind`, `names`, `of` and
  `by` work in BOTH positions, while `as`, `to`, `in` and `end` work only as
  literal keys. So a field can be created and never read with dot notation.
- **Workaround:** `r["as"]`, which always works. Or pick a name in the
  both-positions set.
- **Why the split:** the two positions are handled in different places. A record
  literal key is a grammar production that now admits keyword tokens, but
  `r.as` is resolved in the LEXER, which emits `QUALIFIED_IDENT` for `ident.ident`
  and does not do so when the tail is a keyword token. This is exactly the
  distinction noted when the change was made — dot access is lexer-level, not
  grammar-level — so this is a known boundary rather than a regression. Logged
  because the asymmetry is invisible until you hit it, and the error names the
  keyword rather than explaining that the literal form would have worked.
- **Consequence today:** `stdlib/consolidate.bas` was renamed from `names:` to
  the natural `from:`, which now works in both positions. The type field stays
  `kind:` rather than becoming `as:` for exactly this reason — `rule.as` would
  not compile, forcing `rule["as"]` throughout the library — and `kind` says
  more than `as` anyway. `names:` is still accepted, with one call site in
  examples/xlsx_consolidate_test.bas deliberately left on it so the
  compatibility path stays exercised rather than merely claimed.

### The oracle could count what it refused but not say what it was
- **Type:** missing-feature (tooling)
- **Severity:** medium
- **What:** `xlsx.check` reports an `unsupported` count — 3.44M cells across the
  corpus, four times the 872K disagreements — but its per-cell notes carried
  `ref`, `verdict`, `formula`, `computed` and `cached` and *not the name of the
  function it refused*. The evaluator knew: it fills a buffer with exactly that
  name. It simply was not surfaced. So the only way to rank 3.44M cells was to
  count `NAME(` tokens in the formula text, which is the method §13.J already
  showed to be structurally blind — a formula usually holds several functions
  and only one of them is the blocker, and following that ranking misdirected
  the roadmap twice.
- **Workaround:** resolved. Notes now carry `blocked_by`, the name actually
  refused, empty for other verdicts. `tools/xlsx_corpus_blockers.{bas,sh}` rank
  it across a corpus, so the oracle now ranks its own roadmap instead of a proxy
  for it.
- **Note:** the fix is six lines. It sat unnoticed because the count alone
  *looked* like enough information — a number with no breakdown reads as a
  measurement, and it took wanting to act on it to notice it could not be acted
  on.

## 2026-08-15 — CC — while: implementing the TEXT and MATH families

### The roadmap was ranked by a proxy for two months, and the proxy was wrong
- **Type:** doc-gap (methodology)
- **Severity:** high (in wasted direction, not in broken code)
- **What:** the next task was going to be compiler phase 2 — `VLOOKUP`→join and
  `SUMIF`→filtered aggregate — because that is what §14's roadmap says comes
  next. Ranking the corpus by the function the evaluator ACTUALLY refused put
  those at roughly 14,000 cells, and put **FIND at 240,587 and LEFT at 207,757**,
  with LN (48,767), EXP (38,315), SQRT (29,312), HOUR (27,518) and MID (26,896)
  behind them. Ordinary text and math functions, never written, blocking more
  than an order of magnitude more cells than the planned work.
- **Why it stayed hidden:** §13.J had already established that counting `NAME(`
  tokens in formula text is structurally blind, and then that remained the only
  available method, because `xlsx.check` reported an `unsupported` COUNT without
  the name attached. The lesson was learned and the instrument was not fixed, so
  the same blindness kept operating for months under a documented warning.
- **Workaround:** notes now carry `blocked_by`; the corpus ranks itself.
- **The general shape:** a known-flawed measurement will keep steering as long
  as it is the only one available. Recording that a method is unreliable does
  not stop it being used — replacing it does.

### `_xlfn.CEILING.MATH` is not an alias for `CEILING`
- **Type:** language-surprise (Excel's, not gBASIC's)
- **Severity:** medium
- **What:** LibreOffice rewrites a plain `CEILING(2.1,0.5)` into
  `_xlfn.CEILING.MATH(2.1,0.5)` on export, so a reader that implements only the
  legacy names refuses a formula the user typed as `CEILING`. They are not the
  same function: `.MATH` makes significance OPTIONAL and adds a third `mode`
  argument that decides how negatives round — `CEILING.MATH(-2.1)` is `-2`
  (toward zero) by default and `-3` with a non-zero mode. Aliasing them would be
  right on every positive input and wrong on negatives.
- **Workaround:** implemented separately, with the mirror relationship written
  as one condition so the two cannot drift.
- **AND THE ORACLE FAILED HERE:** LibreOffice emits `_xlfn.CEILING.MATH` and
  then **cannot evaluate its own output** — it caches `#VALUE!`. So for exactly
  the cases where the two functions differ, the independent implementation has
  no answer. Those cases are excluded from the fixture rather than pinned to an
  artifact, and the negative-mode behaviour is implemented from Microsoft's
  documentation with **no second opinion behind it**. Stated plainly because it
  is the one part of this work that is not independently validated.

### A concurrent `make clean` made the corpus report 7,797 read failures
- **Type:** doc-gap (methodology)
- **Severity:** medium
- **What:** the post-change corpus run reported 7,797 read errors out of 15,871
  against zero before — which reads as a catastrophic regression in the reader.
  It was not. `tests/run_examples.sh` begins with `make clean && make`, and it
  was running in the same tree while 20 scan processes were exec'ing `./gbasic`.
  The scan was recording ENOENT and partial-image failures, indistinguishable in
  its output from a reader that had started crashing on real workbooks.
- **Workaround:** the scanner copies the binary and runs the frozen copy, so
  nothing happening in the tree during a tens-of-minutes scan can affect it.
- **Note:** worth recording because the false signal was far more alarming than
  any true one so far, and the first instinct — that the new functions had
  broken the reader — was wrong. Re-running a single "failing" file passed
  immediately, which is what identified it. A measurement harness that shares
  mutable state with a build is not measuring the thing it names.

### `IF` propagated an error from the branch it did NOT take
- **Type:** bug
- **Severity:** high
- **What:** Excel evaluates only the chosen branch of an `IF`. This evaluator
  evaluates all arguments first and then dispatches, and `IF` was not in the
  error-catching list — so an error produced by the branch it did not take
  propagated and failed the cell. `IFS` and `SWITCH` had the same shape.
- **Why it stayed invisible, and this is the interesting part:** the archetypal
  formula is `IF(ISNUMBER(FIND("Pow",F11)), <arithmetic using FIND("-",R11)>,
  Q11-P11+1)` — a guard whose entire purpose is to protect a branch that would
  otherwise error. While `FIND` was unimplemented the whole cell was skipped as
  `unsupported`, so the bug could not be observed. Implementing `FIND` made the
  guard work, made the unused branch legitimately produce `#VALUE!`, and only
  then did `IF` propagate it. **A latent bug that a missing feature had been
  hiding, revealed by adding the feature.**
- **Measured:** it is the dominant cause of the 115,396 new disagreements the
  TEXT family introduced — 43,309 of 43,900 sampled disagreements were formulas
  containing `FIND`, essentially all of this shape. On one corpus workbook
  (`andy_zipper__115__DYNEGY-ICE VOL Jun1.xlsx`) disagreements fell from 1,462
  to 503 with the fix alone.
- **Workaround:** `IF`/`IFS`/`SWITCH` join the error-catching set, with each site
  still propagating an error in its own CONDITION or SUBJECT — only an unused
  RESULT is excused. `IF(#VALUE!, a, b)` must stay `#VALUE!`, and without that
  guard it would quietly take the else branch and return a plausible number.
- **The lesson about the corpus, again:** the fixture tier passed 65/65 against
  LibreOffice and every suite was green. Nothing but 15,870 real workbooks was
  going to surface this, because the shape that triggers it — a guard around a
  deliberately-failing branch — is exactly what a fixture author does not think
  to write, having just written the functions that make the guard unnecessary.

## 2026-08-15 — CC — while: ranking the remaining disagreements

### A third of all "wrong answers" were not answers at all
- **Type:** bug
- **Severity:** high
- **What:** with refusals no longer dominant, the 784,787 remaining
  disagreements needed ranking. Bucketed by the SHAPE of the mismatch rather
  than by function name, 61% were "we produced an error where Excel produced a
  number" — and the single largest cause, **272,134 cells or 35% of every
  disagreement in the corpus**, was `#REF!` against a cached number. Sampling
  found 295 of 295 were external workbook references.
- **The cause is one missed spelling.** External references are detected in the
  lexer by a leading `[` — the unquoted `[4]CurveFetch!$D$8` form. But an
  external reference can be QUOTED, and then the bracket is INSIDE the quotes:
  `'[1]FINANCIAL PIVOT'!B12`. Those went down the quoted-sheet path, which read
  the whole thing as an ordinary sheet named `[1]FINANCIAL PIVOT`, failed to
  resolve it, and returned `#REF!` **without setting `unsupported`** — so
  `xlsx.check` scored an unavailable input as a wrong ANSWER.
- **Workaround:** the quoted path marks `external` when the name begins with
  `[`. One workbook went from 288 disagreements to 0, with all 288 correctly
  reclassified as unsupported.
- **Why it hid, and it is the same shape as §13.L:** quoting is forced by a
  space in the sheet name, so the two spellings are not variants of taste — they
  are determined by the data, and any corpus is full of both. §13.L already
  recorded that the quoted form is 42% of the cross-sheet population. The
  unquoted case was implemented, tested, and correct, and its correctness said
  nothing about the other 42%.
- **The measurement lesson:** this was invisible for as long as it was, partly
  because it inflated the *disagreement* pool rather than the unsupported one.
  A cell counted as a wrong answer looks like a formula defect, so every
  ranking by function name scattered these 272,134 cells across `EXPR`, `IF`,
  `VLOOKUP` and the rest instead of naming the one cause. Bucketing by mismatch
  SHAPE found it immediately — the instrument decided what was findable.

### Refusing an ambiguous date range cost more than answering it
- **Type:** bug
- **Severity:** high
- **What:** `xlsx_civil_from_serial` refused every serial below 1900-03-01, on
  the reasoning that the 1900 leap-year bug makes that range ambiguous and
  answering one day out is worse than not answering. That was right about the
  risk and wrong about the cost. An EMPTY cell coerces to serial **0**, so
  `YEAR`/`MONTH`/`DAY` of any blank date cell returned `#VALUE!` — and the shape
  `(YEAR(Q)-YEAR(P))*12+MONTH(Q)-MONTH(P)+1` over blank rows is everywhere in
  real workbooks. Excel answers 1; we answered `#VALUE!`.
- **And the range is not actually ambiguous.** Excel's serial→date mapping there
  is well defined — it is wrong about *history*, not undetermined: 0 is
  1900-01-00 (`DAY(0)` really is 0), 1..59 are 1900-01-01..1900-02-28, and 60 is
  the phantom 1900-02-29 that Lotus invented and Excel kept. Since this module
  implements Excel, reproducing that mapping is the correct answer, not a
  concession to a bug.
- **Workaround:** resolved — the range is mapped explicitly, negatives still
  refused. One corpus workbook went from 503 disagreements to 8.
- **The pattern, for the third time today:** a defensive refusal written to
  avoid a *plausible wrong answer* turned out to be the wrong trade, because the
  input that reaches it in practice was not the ambiguous case anyone imagined —
  it was a blank cell. `IF` propagating an unused branch's error was the same
  shape: correct-looking strictness whose real-world traffic is dominated by
  inputs the strictness was never meant for.

### Ranking by workbooks, not cells, reordered the list immediately
- **Type:** doc-gap (methodology)
- **Severity:** medium
- **What:** the disagreement ranker now reports DISTINCT WORKBOOKS beside cells,
  applying §13.X's lesson to the instrument that produced it. It reordered the
  top on the first run: `#NUM!`→err is 64,534 cells but only **9 workbooks**, and
  `bool`→num is 20,680 cells in **12** — concentrated artifacts that a cell-only
  ranking placed near the top. Meanwhile `num`→`num` is 66,353 cells across
  **779 workbooks**, the widest of anything, and would have looked like a
  third-tier concern.
- **Workaround:** built in, so the skew is legible in the output rather than
  something to remember to correct for. I did not remember it an hour earlier,
  which is the argument for putting it in the tool.

### `SUMIF`'s sum_range is reshaped, not walked flat
- **Type:** bug
- **Severity:** high
- **What:** `SUMIF($D2:$D95,"Quantity",N2:AQ95)` returned 608,160 where Excel
  cached 1,004. Excel anchors sum_range at its TOP-LEFT and reshapes it to the
  criteria range's shape, so that call sums `N2:N95` and never touches columns
  O..AQ. Indexing both ranges by a flat row-major offset instead walks the first
  94 cells of a 30-column rectangle — the first three ROWS, spread sideways.
- **Workaround:** resolved; the offset is mapped by (row, column) using the
  per-argument column counts the collector already records.
- **Why it matters more than a typo:** a mismatched sum_range is not a mistake
  users make and correct. It is what Excel *produces* when a range is dragged or
  a column inserted, so real files are full of them — and the wrong answer is a
  plausible large number, not an error.

### A relative-only tolerance cannot compare anything to zero
- **Type:** bug (in the measurement)
- **Severity:** medium
- **What:** `xlsx.check` compared numbers with `|a-b| <= max(|a|,|b|) * 1e-9`.
  Against a cached `0` that collapses: our `-1.16e-10` gives a tolerance of
  `1.16e-19`, which nothing can meet, so every near-zero floating-point residue
  was counted as a disagreement however close it was in absolute terms.
  `W38-X38` on two equal-looking values is the archetype — Excel stores 0, IEEE
  subtraction leaves dust, and the two are not in disagreement about anything a
  spreadsheet means.
- **Workaround:** relative OR an absolute 1e-9 floor.
- **Note:** this one inflated the *measurement*, not the product — the third
  such today, after quoted external refs and the `blocked_by` gap. A meaningful
  share of this project's "defects" have been in the instruments, and they are
  harder to notice because a number with no breakdown still reads as a fact.

## 2026-08-15 — CC — while: re-validating the riscv64 port

### The xlsx module grew several thousand lines past its own `#if` guard
- **Type:** bug
- **Severity:** high (build-breaking, on any machine without libxml2 headers)
- **What:** `src/modules/xlsx.c` opens `#if HAVE_ZLIB && HAVE_LIBXML2` before the
  reader and used to close it at line 860. The module then grew to ~4,700 lines
  — the formula evaluator, recalc engine and SQL compiler all reach libxml2 and
  zlib types through the reader's structures — and all of that sat OUTSIDE the
  guard. On a machine without `libxml2-dev` the build did not degrade; it FAILED
  at the first `xmlNodePtr`, which is the exact opposite of what this project's
  optional-dependency rule promises.
- **Workaround:** resolved — the guard now closes immediately before
  `xlsx_workbook_retain`/`release` and `xlsx_eval_call`, which must exist in both
  configurations because the last of them is what returns the clean "install
  zlib and libxml2 and rebuild" error.
- **Nothing local could have caught it.** Every x86 dev box here has
  libxml2-dev, so `HAVE_LIBXML2` was 1 in every build anyone ran. It took an
  architecture where the package happened to be absent. `make LIBXML2_AVAILABLE=0
  ZLIB_AVAILABLE=0` reproduces it on any machine and is now the cheap check —
  worth running before a release, since the same drift can recur the next time
  the module grows.
- **The general shape:** a conditional-compilation guard is invisible to the
  compiler you build with. It is only ever tested by a configuration somebody
  actually builds, and "optional dependency" means precisely the configuration
  nobody on the team has.

### valgrind does not exist for riscv64
- **Type:** doc-gap (platform)
- **Severity:** medium
- **What:** `apt-cache policy valgrind` on Ubuntu 24.04 riscv64 reports no
  candidate — upstream's RISC-V port is too recent. So the valgrind tiers in
  run_recidx/stridx/arridx/equality/render/numfmt can only ever SKIP there, and
  the refcounting work those tiers exist to guard is unverifiable on that
  platform by that means.
- **Workaround:** gcc's AddressSanitizer and UBSan do work on riscv64 and cover
  the use-after-free / double-free class. Honest limit measured on the box: ASan
  caught a deliberate use-after-free but reported it as `SEGV on unknown
  address` rather than `heap-use-after-free`, so its diagnostics there are
  degraded rather than absent.
- **Note for release:** this is a permanent platform gap, not a to-do. It should
  be stated in whatever ships, not quietly left as an untested tier.

## 2026-08-15 — CC — while: release-prep doc sweep (xml "release blocker")
- **Type:** doc-gap
- **Severity:** high (it manufactured a false release blocker)
- **Status: NO LONGER TRUE as of 2026-09-05** — `load` is a declaration and both
  positions work. Kept unedited as the record of what it cost while it was true.
- **What:** `load` is an EXECUTABLE statement, so when a `program` block exists a
  top-level `load` never runs — the same rule that makes declaration hoisting
  safe (`tests/run_pre_registration.sh` asserts `top-level-ran=false`). The
  symptom is a runtime error naming the library, not the `load`:

  ```basic
  load xml                    ' never runs
  program main()
      doc = xml.parse("<a/>") ' runtime error: library not loaded: xml
  end program
  ```

  A previous session hit exactly this, and — because `docs/xml_design.md` still
  said "design proposal; nothing built" — concluded the xml module had never
  been wired, and filed it as a release blocker. The module is fully built:
  every entry point in `docs/reference.md` (parse/parse_file/parse_html,
  find/find_all/attr/text/encode, reader/read/skip_to/subtree/close) runs, and
  six `examples/xml_*_test.bas` goldens have been in `tests/run_examples.sh` the
  whole time.
- **Workaround:** none needed — put `load` inside the block, which every shipped
  example already does. Documented in `docs/reference.md` §Libraries with the
  wrong/right pair and the hoisted-declaration set; the four stale status lines
  (xml, pbi, ari, statistics) corrected.
- **The general shape:** TWO stale artifacts pointed the same way and became
  evidence for each other — a status line that said "nothing built" and an error
  message that said "not loaded". Neither was about the other, and the module
  was fine. A status line is a claim with no test behind it; the goldens that
  contradicted it were passing in the same suite the whole time. Worth trusting
  the suite over the prose: `grep -l` for the feature's tests before believing a
  doc that says it does not exist.

## 2026-08-15 — CC — while: release prep (clean-container builds)
- **Type:** bug
- **Severity:** high (gBASIC did not build on the current Ubuntu LTS)
- **What:** three independent portability defects, none visible on this dev box,
  all found by building in a clean `ubuntu:24.04` / `ubuntu:25.04` container:
  1. **`gi_repository_dup_default` does not exist before ~2.88.** The Makefile
     sets `HAVE_GIR=1` on `pkg-config --exists girepository-2.0` with **no
     version floor**. Measured: symbol absent in 2.80.0 (24.04 LTS) and 2.84.1
     (25.04), present in 2.88.0 (here). So on the LTS the build got `HAVE_GIR=1`
     and then **failed to LINK — killing the whole `gbasic` binary**, not just
     the gi module. Fixed by using `gi_repository_new()`, present in all three.
  2. **The libxml2 structured-error handler gained a `const` in 2.12.0.** Our
     handler used the new form; against 2.9.14 (what BOTH containers ship) that
     is `-Wincompatible-pointer-types` — a *warning* under GCC 13 (24.04) and an
     **ERROR** under GCC 14 (25.04), so 25.04 could not compile at all. Fixed by
     selecting the signature on `LIBXML_VERSION`.
  3. **The GTK 3 `gui` module had not compiled since 2026-07-23.** It still read
     `value->as.array.count` / `.items`, the layout PLAT-ARRIDX replaced with a
     refcounted `as.array.store->`. `gtk+-3.0` is absent on this box, so
     `HAVE_GTK=0` and nobody had compiled that code in three weeks.
- **Workaround:** all three fixed. `ubuntu:24.04` now builds `gbasic` +
  `gbasic-lsp` with every optional module enabled.
- **Also found, same sweep:** `tools/check-deps.sh` named two packages that do
  not exist on Debian/Ubuntu — `libxcrypt-dev` (it is `libcrypt-dev`) and
  `libgirepository1.0-dev` for a `girepository-2.0` module (it is
  `libgirepository-2.0-dev`). Because `--install` runs ONE
  `apt-get install -y $missing`, a single bad name aborts the whole command, so
  following our own instructions installed **nothing**.
- **The general shape, and it is the one already written in the entry above:**
  "optional dependency" means the configuration nobody on the team builds — and
  the same is true of the LIBRARY VERSION nobody on the team has. Every one of
  these was invisible to `make` here and to every test, because a `#if` guard
  and a `pkg-config --exists` check are both blind to what they did not select.
  A version floor is part of a dependency declaration; `--exists` is not enough.

## 2026-08-15 — CC — while: release prep (suite on a minimal build)
- **Type:** bug
- **Severity:** medium
- **What:** `tests/run_examples.sh` and `tests/run_negative.sh` list every case
  unconditionally, so on a build without the optional libraries they FAILED for
  cases doing exactly what the contract promises — raising "X support is not
  available in this build". Measured on a no-optional-deps build: **34 of 182
  examples failed**, i.e. the minimal configuration could not pass its own test
  suite, while the module-specific runners (`run_sqlite.sh` etc.) skip cleanly.
- **Workaround:** both runners now SKIP a case whose stderr carries the runtime's
  own "not available in this build" / "is unavailable" message. Matched on that
  message rather than a name→capability table, because a table is a second list
  to keep in step with the first and rots silently when an example picks up a new
  module. `run_negative.sh` additionally requires that the EXPECTED text is not
  itself that message, so `negative_xml_not_loaded` and friends — which assert an
  unavailable module on purpose — are still compared, not skipped past.
  Behaviour-neutral with deps present: 216 PASS / 0 SKIP before and after.
  Without deps: examples 180 PASS / 36 SKIP / 0 FAIL, negative 240/48/0.

## 2026-08-15 — CC — while: release prep (riscv64 sweep, second pass)
- **Type:** doc-gap (testing)
- **Severity:** medium
- **What:** two negative goldens pinned a message **libxml2 wrote**, not one we
  wrote, and libxml2 rewords its diagnostics between releases. Neither was a
  riscv defect — both fail identically on any x86 box with the older library:
  - `negative_xml_malformed`: our input made libxml2 record TWO errors and we
    report the LAST, so 2.9.14 said "Premature end of data" where 2.15.2 said
    "Opening and ending tag mismatch". Fixed properly, by choosing an input that
    produces ONE error and therefore the same message on both.
  - `negative_xml_reader_depth`: 2.15.2 writes "…: 256, use XML_PARSE_HUGE…
    column 774", 2.9.14 drops the comma and says column 777. **No input makes
    this stable** — the column differs too — so the case now declares the
    libxml2 it was captured against in a sidecar `tests/NAME.libxml2min` and is
    skipped on anything older. A sidecar rather than a name hardcoded in the
    runner, so the constraint lives next to the golden it constrains.
- **Workaround:** resolved. riscv64 is now examples 215 PASS/1 SKIP/0 FAIL and
  negative 276 PASS/12 SKIP/0 FAIL, every skip explained (11 pg = module
  compiled out, 1 = the libxml2 wording).
- **Two general shapes worth keeping.**
  (a) *A golden that quotes a third-party library is a golden about that
  library's version.* It will fail on someone else's machine and the failure
  will look like a defect in your code. Prefer an input whose message is stable;
  where none exists, declare the dependency instead of hiding it.
  (b) **`run_negative.sh` exits on the FIRST failure**, so it reports exactly one
  no matter how many exist. Fixing that one revealed the next, which had been
  invisible the whole time. A sweep that reports "1 failure" from this runner
  means "at least 1" — to get the true list, loop the cases without the early
  exit, as was done here.

## 2026-08-15 — CC — while: release prep (packaging)
- **Type:** bug
- **Severity:** high (silently installed a broken binary)
- **What:** the stdlib search path is COMPILED IN (`GBASIC_DEFAULT_STDLIB`,
  derived from `PREFIX`), but `make` cannot see a changed `-D`. So the sequence
  the Makefile's own comment recommends was broken:

      make                              # bakes /usr/local/share/gbasic/stdlib
      make install PREFIX=$HOME/.local  # installs there; binary still says /usr/local

  `gbasic` was already built and up to date, so make installed the OLD binary
  under the new prefix. Nothing errors. Either `load frame` fails later for no
  visible reason, or — worse — it silently resolves against a DIFFERENT gBASIC's
  stdlib in `/usr/local`, which is the failure that does not look like one.
  This also made my first attempt to verify a prefixed install meaningless: it
  "worked", because it was reading /usr/local, not the tree I had just installed.
- **Workaround:** resolved. A `.stdlibdir-stamp` records the STDLIBDIR each
  object was built with; only `main.o` and `eval.o` read the macro, so only they
  rebuild when it changes. Verified four ways: changing PREFIX rebuilds, changing
  back rebuilds, a no-op `make` stays a no-op (0 compile commands), and `clean`
  removes the stamp. Note the rule had to be defined BELOW `all` — a target
  above it becomes the default goal, and a bare `make` then builds only the
  stamp, which is how I first broke the build entirely.
- **The general shape:** a value injected through `CFLAGS` is invisible to
  make's dependency graph. Any `-D` that changes program BEHAVIOUR (not just
  optimisation) needs something in the graph to represent it, or the build
  silently keeps the old answer. `HAVE_*` flags have the same exposure — they
  change with the environment rather than the command line, which is why the
  DOGFOOD entries above about conditional compilation keep recurring.
- **Also found here:** `make install` did not install `LICENSE`/`NOTICE` (an
  Apache-2.0 distribution must carry them), `uninstall` did not remove the doc
  directory, and `gbasic-lsp` had no install target at all — `make dev` built a
  language server with no supported route onto a PATH.

## 2026-08-16 — CC — while: release prep (dual-licensing the stdlib)
- **Type:** bug
- **Severity:** medium (wrong diagnostics, not wrong execution)
- **What:** an error raised inside a `load`ed library reports the LIBRARY'S LINE
  NUMBER against the ROOT FILE'S PATH. `tests/negative_edgar_unset_identify.bas`
  is 12 lines long and the diagnostic reads:

      runtime error at tests/negative_edgar_unset_identify.bas:170:13: edgar: ...

  Line 170 does not exist in that file. 170 is the line in `stdlib/edgar.bas`
  where the `error` statement actually is. So every diagnostic from a stdlib
  library names a file/line pair that cannot be looked up — and gBASIC's entire
  standard library is `.bas`, so this is the common case, not an edge one.
- **Why it surfaced now:** adding a 23-line licence header to `stdlib/edgar.bas`
  moved the number from 147 to 170 and the golden went red. **The golden had
  been recording a wrong answer since it was written** — the path was always
  wrong, only the number was stable. A golden pins whatever the binary says,
  which is the same lesson as PLAT-EQ: no golden can catch a defect whose output
  is stable.
- **Diagnosis:** `current_import_path` is set only while a library is being
  IMPORTED and restored immediately after, so by the time one of its functions
  is CALLED it is NULL and `runtime_error_path()` falls back to
  `root_source_path`. Meanwhile `current_line` comes from the library's own AST
  node. Line and path come from different places and nothing reconciles them.
- **Workaround:** none needed by users; the message is still readable, just
  unlookupable. Golden rebaselined deliberately (listed in the commit).
- **Two candidate fixes, neither done:**
  1. *Correct but invasive* — give every AST node a source-file identity, set at
     parse time. `include/ast.h` nodes carry `line`/`column` and no file, so this
     touches the parser, ast.c and eval.c.
  2. *Cheaper seam* — `function_register_def(stmt, imported, library)` already
     knows a function came from a library. Store the resolved path on the
     function record and set `current_import_path` for the duration of the call.
     Smaller, but needs care around recursion, nested library calls and actors.
- **Deliberately NOT fixed during release prep.** It is pre-existing, affects
  diagnostics rather than results, and both fixes touch error plumbing — which
  is not something to rush the same day a tag is cut. Recorded here so it is a
  known defect with a diagnosis rather than a surprise.

### RESOLVED 2026-08-16 — library diagnostics name the library
The entry above (an error inside a `load`ed library reporting the library's line
number against the ROOT file's path) is fixed. The cheaper of the two candidate
fixes was taken: the file a function was PARSED from is stamped onto its AST node
at registration -- the one moment both the node and `current_import_path` are in
hand -- and `invoke_function` swaps `current_import_path` for the duration of the
call, saved and restored exactly like `current_env` and `current_this` beside it.

Two things worth keeping:

- **The swap is UNCONDITIONAL**, including when the stamped path is NULL. The
  first version only assigned when a path existed, which left a LIBRARY's path in
  place while a root-program function it called was executing -- the same defect
  one level further in. Proven with a fixture where a library calls back into a
  root function that raises; it now correctly names the root file.
- **The test had to be built so the answer could not be a coincidence.** The
  first draft put the library's `error` on line 6 and the caller was 6 lines
  long, so a wrong answer and a right one looked identical. The fixture now pads
  the library so the raise sits at line 17 while the caller is 6 lines, making
  the old behaviour impossible to read as correct.

Nine goldens moved, all in the same direction: from naming the calling test file
to naming `stdlib/edgar.bas`, `stdlib/ownership.bas` or `stdlib/llm.bas`. Those
same nine had been rebaselined the day before for the line NUMBERS shifting, and
were re-recording a wrong path both times -- which is the standing lesson about
goldens, twice over on the same nine files.

**Known cosmetic follow-up:** the reported path is the resolved one as given, so
a library loaded as `"../stdlib/edgar.bas"` from `tests/` prints as
`tests/../stdlib/edgar.bas`. It resolves and editors open it, but it is not
normalised. Left alone deliberately rather than adding path canonicalisation to
a diagnostics fix.

## 2026-08-22 — CC — while: gBASIC Studio STU-8 (rich viewers) — a wrong-arity call does not stop the program
- **Type:** bug
- **Severity:** high
- **What:** calling a function with the wrong number of arguments prints a bare
  message to stderr, **keeps running**, and yields `nothing`. There is no file or
  line on the message, and the poisoned value flows on until it happens to be
  used arithmetically — so the eventual error points somewhere else entirely.

  ```basic
  function two(a, b)
    return a + b
  end function

  program main(args)
    x = two(1, 2, 3)          ' <-- the actual mistake, line 6
    print "still running, x = " + string(x)
    y = x + 1
  end program
  ```
  ```
  two expects 2 arguments
  runtime error at arity.bas:8:9: arithmetic operator '+' expected number but got nothing
  still running, x = nothing
  ```

  Note the ordering, too: the arity message and the runtime error land on stderr
  while `print` output is still buffered, so the transcript reads as though the
  program failed before it printed.

  This cost real time in Studio. I called `action_notice(app, action, detail)` on
  a two-parameter function; `app` became `nothing`, and the failure surfaced
  three frames away as `for in expects an array` inside `studio_docs`, plus
  `field access expects a record` in a third file. Three cascading errors, none
  of them at the mistake.
- **Why it matters:** arity is known statically for a named function. This is the
  one class of error a BASIC can catch before running a line, and instead it is
  reported at run time, non-fatally, without a location.
- **Workaround:** none. Read the FIRST stderr line and ignore the located errors
  after it — the located ones are downstream damage. A wrong-arity call should
  raise like any other runtime error (with file:line), and ideally be rejected at
  parse time for a call to a function whose definition is in scope.

## 2026-08-22 — CC — while: gBASIC Studio STU-8 — `string(number)` precision differs between releases
- **Type:** language-surprise
- **Severity:** medium
- **What:** the installed 2026 build renders a number through `string()` at **6
  significant digits**, trailing zeros stripped; the current development build
  renders the full value. Same source, same input, different text:

  ```
                    installed          dev
  1.2031044      -> 1.2031             1.2031044
  0.1140233      -> 0.114023           0.1140233
  10.55142       -> 10.5514            10.55142
  round(v, 6)    -> already truncated  full 6 places
  ```

  `round(v, 4)` agrees on both, because four decimals of a small number is
  inside six significant digits either way.
- **Why it matters:** any golden holding a computed float silently encodes which
  interpreter recorded it. Studio's release check (`GBASIC=/usr/local/bin/gbasic
  tests/run_studio.sh`) is what caught this — a viewer golden passed on the dev
  build and failed on the installed one, and the diff looked like a rounding bug
  in my own code rather than a platform difference.
- **Workaround:** keep displayed precision inside six significant digits. Studio's
  bundled `stats.viewers` declares `places: 4` for coefficient columns and says
  why in `studio_viewers._cell`. If the dev build's behaviour is the intended
  one, this is worth a release note: it changes the text of every program that
  prints a computed float.

### RESOLVED 2026-08-22 — the `string(number)` precision skew, by decision

The entry above asked for a decision before either build changed, and the
decision is made: **full expansion stands** — precisely, the shortest decimal
that reads back as the same double, which is what PLAT-NUMFMT implemented on
2026-08-14 and what rc3 ships. The six-significant-digit rendering was the
OLD release's `%g`; it is history, not an alternative. With rc3 now installed,
the development and installed interpreters agree byte-for-byte, and Studio's
five viewer goldens were already verified identical on both.

What remains true and is worth keeping from the entry: any golden holding a
computed float encodes the interpreter that recorded it, and the release check
is what catches that class. Studio's bundled `stats.viewers` keeps `places: 4`
on coefficient columns — that was always the better display, independent of
the skew that prompted it.

### RESOLVED 2026-08-22 — the read-then-shadow warning exists

The entry above asked for "even a warning", and the warning is in — with a
sharper trigger than the entry proposed. Warning on EVERY same-name shadow
would be noise (a plain local counter named like a global is idiomatic), so it
fires only when the frame READ the name from an enclosing scope and then
assigned it: the read-compute-store-back shape, which is what the G_app bug
was. Once per name per process; behavior unchanged; file:line:col named.

The noise question was measured, not argued: zero warnings across gBASIC's 232
examples and 333 negative cases (the latter compare stderr byte-exact), a
direct stderr sweep of all 212 example files, and Studio's 163+29 — the
largest gBASIC codebase there is, whose display drivers capture stderr into
goldens and moved not one of them. Five run_core.sh checks pin the contract:
warns once, names the site, exits 0, stdout unchanged, and an unread same-name
local stays silent.

## 2026-08-22 — CC — while: gBASIC Studio STU-10 (agent act tools) — a global rebind inside a function silently becomes a local, and the code still "works"
- **Type:** language-surprise
- **Severity:** high
- **What:** UNLEARN documents that a function cannot rebind a top-level scalar —
  the assignment creates a local. What is worth adding is how that FAILS: not
  with an error, and not obviously.

  ```basic
  function call_gated(name, a)
    r = studio_tools.invoke(G_app, G_log, G_pol, name, a, "")
    G_app = r.app          ' <-- silently a local
    G_log = r.log          ' <-- so is this
    return encode(r.value)
  end function
  ```

  The tool reported success. The return value was correct. The test printed
  `edit_document -> true`. And the edit had not happened: the buffer still held
  its old text, `dirty` was false, and the audit log was empty — three symptoms,
  one line, none of them pointing at it.

  What made it hard was that the function's OWN result was right. Everything the
  caller could see about the call succeeded; only the world had not changed. A
  raise would have been far cheaper.
- **Why it matters:** this is the shape of every callback in a GUI or agent
  program — a function the framework calls, whose whole purpose is to update
  state the caller holds. gBASIC's answer is to mutate FIELDS of a global record
  (`G.app = ...`), which works; the trap is that the scalar form is not rejected.
- **Workaround:** keep callback state in one global RECORD and write fields.
  Studio does this everywhere (`G.redrawing`, `_DATAGRID`, `_STUDIO_TABLE`) —
  this driver was the one place that used bare globals, and it took three
  contradictory symptoms to find out.

  A diagnostic would pay for itself: assigning a bare identifier inside a
  function when a top-level variable of that name exists is, in practice, always
  a mistake. Even a warning would have turned twenty minutes into ten seconds.

## 2026-08-22 — CC — while: gBASIC Studio STU-10 (teaching, secrets) — three smaller platform edges
- **Type:** missing-feature
- **Severity:** low
- **What:** three things Studio wanted and worked around, recorded together
  because none is worth its own entry:
  1. **No static-class calls through `gi`.** `gi.invoke("Gtk.StyleContext.add_provider_for_display", ...)`
     and `gi.invoke("Gdk.Display.get_default")` both fail with "unknown
     function". Instance methods resolve fine. Studio installs its CSS provider
     per widget via `w.get_style_context().add_provider(...)` instead — which is
     better scoping, but was not a choice.
  2. **No `chmod`.** ~~A credential store cannot be created 0600 from gBASIC.~~
     This shaped Studio's design away from a key file entirely (the key now comes
     from the environment and is never written), so the outcome is better — but a
     program that must write a private file has no way to say so.
     **RESOLVED 2026-10-16, in two steps the same day.** First `temp_file`
     created its file at mode **0600** (POSIX `mkstemp` guarantees it) and
     `atomic_replace` hands the destination the temp file's inode, so a private
     file at a chosen path became writable without any `chmod` at all —
     measured at `600` on the result. Then `chmod(f, "0640")` and
     `permissions(f)` shipped, so **changing** an existing file's mode works
     too. THE MODE IS TEXT and that is forced rather than chosen: this language
     has no octal literal, measured — `0o600` is a parse error and `0600` is
     the number six hundred, which is a perfectly good `mode_t` and would have
     set bits nobody asked for AND SUCCEEDED, so a number is refused by name
     with the arithmetic in the message. The Windows half is honest about what
     it cannot do: one bit of the twelve (read-only, from the owner write bit)
     and a warning naming the rest.
  3. **No password-based key derivation.** `crypto` has sha256/hmac/aes-gcm but
     no PBKDF2/scrypt/argon2, so there is no safe way to turn a passphrase into a
     key. Studio declines to offer passphrases rather than ship a single-round
     hash that looks like one.
- **Workaround:** as above, all three. (1) is the only one where a platform fix
  would clearly help; (3) would be a good addition to `crypto` if secrets become
  common in gBASIC applications.

## 2026-08-22 — CC — while: gBASIC Studio STU-11 (optional git) — `process.run` raises on a missing executable, so "is it installed?" cannot be asked by asking
- **Type:** language-surprise
- **Severity:** medium
- **What:** `process.run` raises when the executable is missing (documented, and
  correct as a default), and gBASIC cannot catch a raise. Together those mean a
  program cannot discover whether an optional tool is present by trying to run
  it — the attempt is fatal for exactly the users who do not have it.

  ```basic
  ' What you want to write, and cannot:
  r = process.run({ command: "git", args: ["--version"] })   ' raises if absent
  ```

  Studio's git integration is OPTIONAL by design, so this shaped the whole
  module: it finds git by walking `PATH` and asking `file_type` on each
  candidate, because `file_type` answers `unknown` instead of raising.

  ```basic
  for each dir in split(env("PATH"), ":")
      if file_type(dir + "/git") = "file" then ...
  ```
- **Why it matters:** every optional external tool has this shape — a formatter,
  a linter, a language server, a version-control binary. The workaround is
  correct but each program reinvents it, and one that forgets gets a crash rather
  than a degraded feature.
- **Workaround:** the PATH walk above. What would remove the need: either a
  `process.which(name)` returning the resolved path or `unknown`, or an option on
  `process.run` making a launch failure a RESULT (`success: false`, a distinct
  `why`) rather than a raise. The second fits the existing result record, which
  already distinguishes a child that exited 127 from one that never started.

## 2026-08-22 — CC — while: gBASIC Studio STU-11 — `file_type` is newer than the released interpreter, and only the release check said so
- **Type:** doc-gap
- **Severity:** medium
- **What:** `file_type(path)` exists in the development build and not in the
  installed 2026 release. Studio's git support used it (it is the only way to ask
  "is this a file" without raising) and worked perfectly against `../gbasic/gbasic`.
  The same source, on `/usr/local/bin/gbasic`:

  ```
  runtime error at tests/drivers/git.bas:64:36: undefined variable: file_type
  ```

  Nothing in the reference marks which builtins are newer than the last release.
  A program written against the development interpreter can therefore be
  correct, fully tested, and broken for every user — with no signal until
  somebody runs it on a released build.
- **Why it matters:** this is the second version-skew defect this project hit in
  one session. The other was `string(number)` rendering at 6 significant digits
  on the release and in full on the development build, which silently made a
  golden a golden about which interpreter recorded it. That one was cosmetic;
  this one is a crash.
- **Workaround:** Studio uses `exists` instead, which is in both, accepting a
  narrower guarantee (it cannot tell a program from a directory) and saying so in
  the source. The general workaround is the release check itself:

  ```sh
  GBASIC=/usr/local/bin/gbasic GBASIC_STDLIB=/usr/local/share/gbasic/stdlib tests/run_studio.sh
  ```

  What would help more than a workaround: a "since" note on builtins in
  `docs/reference.md`, or a `--since` / feature-probe the way a program can ask
  whether a capability is present. Right now the only way to find out is to run
  on an old build and read the crash.

### RESOLVED 2026-08-22 — three of the entries above, in one pass

**Wrong-arity call keeps running** (STU-8 entry): a wrong-arity call to a user
function is now a LOCATED runtime error that halts (or follows `on error`, like
anything else raised):

    runtime error at prog.bas:6:3: two expects 2 arguments, got 3

The spawn path had raised for this all along; plain calls were the outlier and
now match. Negative test: `tests/negative_user_function_arity`. No positive
golden moved, which answers the question the fix raised — nothing in the suites
relied on the old keep-running behaviour.

**`process.run` raises on a missing executable** (STU-11 entry): both proposed
solutions are in.

  * `process.which(name)` — the path execvp would run, or `unknown`. Mirrors
    exec's own rules (literal path when the name has a `/`, `$PATH` walk
    otherwise, empty component = current directory), and requires a REGULAR
    file with execute permission — a directory named like the tool is not a
    hit, which is the mistake the hand-rolled `exists`-based walks make.
    Studio's git module can drop its PATH walk for this.
  * `process.run({..., launch_failure: "result"})` — a failed launch comes back
    as a record (`launch_failed: true, why: "..."`) instead of a raise, closing
    the check-then-run race for callers who want to just run it. The default
    still raises, and the default record shape is unchanged — nobody who did
    not opt in sees a new field, so no existing golden moves. A child that ran
    and exited 127 stays distinguishable.

    Tests: `nap6_which`, `nap6_launch_result`, `negative_nap6_launch_bad`.

**No way to know which builtins postdate the release** (second STU-11 entry):

  * `has_builtin(name)` — answers from the parser registry PLUS the
    dispatch-only names (`exists`, `read`, `list`, ... — the file/dir call
    families eval.c dispatches without registering; the first draft consulted
    the registry alone and answered FALSE for `exists`, a builtin that has
    worked forever, which is exactly the wrong-answer failure the entry warned
    about). Dotted module names are REFUSED rather than answered: there is no
    unified table of module functions and a probe that can be wrong is worse
    than one that says it cannot answer.
  * `docs/reference.md` now carries "*since 0.1.0-rc3*" notes on everything
    added after the rc2 tag — the convention the entry asked for. The release
    check itself (run the suite against the installed interpreter) remains the
    standing advice and is now written into the process.run docs' neighborhood.

Suites after the change: examples 232 PASS, negative 333 PASS (both grew by the
new cases), process suite green, pre-registration tripwire green.

Still open from the 2026-08-22 entries: the `string(number)` precision skew
(needs a decision about which rendering is intended before either build
changes), the global-rebind-becomes-local silence (a parse-time warning is the
right shape; not attempted in this pass), the `gi` static-class-call gap, ~~no
`chmod`~~ (shipped 2026-10-16), and ~~no PBKDF2~~ (`pbkdf2_sha256`,
`pbkdf2_sha512` and `scrypt` exist; the 2026-10-11 capabilities work found them
missing from the registry rather than missing from the build).

## 2026-08-22 — CC — while: PLAT-WEB-4, composing a `web.static` response with a request id
- **Type:** language-surprise
- **Severity:** low
- **What:** `web.static(rel, base) + { id: req.id }` — the natural spelling for
  "this record, plus one more field" — raises `arithmetic operator '+' expected
  number but got record`. There is no record merge: not via `+`, and no
  `merge(a, b)` builtin either (checked the eval dispatch). The same shape as
  the no-array-concat item, one type over.
- **Workaround:** bind and assign: `r = web.static(rel, base)` then
  `r.id = req.id`. Three lines for one, fine in a fixture; a route handler
  composing headers onto a library response will hit this constantly.

## 2026-08-22 — CC — while: PLAT-WEB-5, giving web.serve a dispatch loop
- **Type:** language-surprise
- **Severity:** medium
- **What:** `watch` may only be registered at top level ("for now", says the
  runtime's own message), so a LIBRARY FUNCTION cannot install a serving
  loop: web.serve had no way to arrange "when a request arrives, dispatch
  it" and return. Combined with the two known constraints — functions
  cannot mutate caller state, and record copies do not alias — every
  callback-flavored design inside the library was structurally impossible.
- **Workaround:** a designed native capability rather than a dodge:
  `webserver.on_request(server, fn, context)` registers a function VALUE
  the event loop calls per finished request as fn(context, request), return
  value delivered as the response. It also decoupled serving from the
  global-binding convention (`serve(edge)` unassigned works), which the
  watcher path never could. If `watch` in function scope ever ships, this
  entry is the record of what grew around its absence.

## 2026-08-23 — CC — while: auditing the `server` block's error surface — a dropped return value silently disables a supervisor
- **Type:** language-surprise
- **Severity:** high
- **What:** functions cannot mutate caller state, so every gBASIC API that
  "updates" a record RETURNS the new one. `web.pool_start(p)` and
  `web.pool_tick(p)` both do. `web._serve_pool` called them for effect and
  dropped both returns:

  ```
  r = pool_start(p)          ' r.pool has the worker handles; p does not
  while not webserver.stopping()
      pool_tick(p)           ' iterates p.workers -- still []
      sleep(0.5)
  end while
  ```

  `p.workers` stayed empty forever, so the supervisor polled nothing,
  reported nothing and respawned nothing. `workers: N` started N workers and
  then supervised none of them — and because the pool exists to make
  let-it-crash survivable, a handler raise took a worker out permanently.
  Every worker died in turn and the service went dark with the supervisor
  still running and its stderr blank.

  What makes this one worth logging is that it is **invisible at the call
  site and silent at run time**. There is no unused-result diagnostic, and
  the code reads exactly like the mutating version it resembles in every
  other language. All four other callers in the tree
  (`tests/web_pool/*.bas`, `tests/web_tls/tls_pool.bas`) bind the result
  correctly, so the idiom was known — it was one function that forgot, and
  no test noticed because none of them killed a worker.
- **Workaround:** assign the returns (`p = r.pool`, `t = pool_tick(p)` then
  `p = t.pool`). Resolved in this pass, with
  `tests/run_web_handler_errors.sh` crashing more workers than the pool holds
  so an unsupervised pool runs out and fails the tier.
- **Shape of a real fix:** a warning for a discarded non-`nothing` return
  from a user/library function would have caught this at parse time. It is
  the same family as the read-then-shadow warning that already exists, and
  the same family as the `r + {...}` and no-array-concat items: gBASIC's
  value semantics are right, and the tooling around forgetting them is thin.

### RESOLVED 2026-08-23 — the error model, root and branch (PLAT-ERR)

The single largest item in this log's history is closed, and it is worth
recording what it actually cost before it was.

**What was wrong.** `on error` was a PROCESS-GLOBAL mode. Everything broken
followed from that one property: because any frame could be subject to a mode
any other code had set, `resume next` needed generation-counter abandonment to
stop a half-finished callee corrupting its caller — and that is exactly what
made it useless. A function could not catch a raise and return a clean
fallback; the caller's statement was abandoned regardless of what the callee
returned, and `error.clear()` did not rescue it (proven in
`examples/on_error_resume_next_test.bas`, now rewritten as the new model's
proof).

**What it cost.** The resulting doctrine — pre-validate, never rely on
`on error` — is TOCTOU-broken for anything external: `exists(f)` then `read(f)`
has a hole in the middle, and when the file loses the race the process dies.
And it made the platform grow the same missing feature four times, each as a
local emergency:

- `try_decode` (2026-08-14) — because a hand-written JSON validator in gBASIC
  is quadratic: 256 KB took 291 s.
- `process.which` (STU-11) — because `process.run` raises on a missing binary
  and "is git installed?" could not be asked by asking.
- `web.pool`'s `{ok, pool, why}` records — a result convention, unblessed.
- the webserver's `err_out` plumbing (2026-08-23, one day before this) —
  because a handler's malformed response raised and killed the listener.

Four independent inventions of a catchable-error convention the language never
had. That is the shape of a missing feature: it does not announce itself, it
shows up as unrelated workarounds that turn out to rhyme.

**The fix.** `on error` is FRAME-scoped (`docs/error_model_design.md`). It
governs the function that executed it and nothing else; a callee starts in the
default state whatever its caller set. Absorption restores the generation to
the absorbing frame's entry value, which is the single move that turns "poison
the caller" into "catch". Two rules keep deferral honest — one pending error at
a time, and pending errors do not survive the frame — so no raise can vanish:
forgetting a check makes noise, never silence. `on error resume next` is
deleted and `resume` is an identifier again (net keyword count: −1).

**Evidence.** `tests/run_error_model.sh`, 17 cases, written from the design
BEFORE the implementation. All 333 negative cases passed unchanged — the fatal
stderr line stayed byte-identical, which was the compatibility hinge, since
reporting moved from raise time to whichever frame declines. 232 examples pass.
The migration touched 16 files and was mostly one substitution; the interesting
part was the three doctrine comments in `stdlib/llm.bas` that had to stop
asserting a limitation that no longer exists.

**What is NOT resolved:** the workarounds above stay as they are. Each has a
reason of its own now (a scanner reports WHERE the JSON is malformed; `which`
answers a real question; a tool result is data the model reads). What changed
is that they are choices rather than the only option. `stdlib/llm.bas`'s
preflight architecture could now be simplified and deliberately was not — a
separate decision, not fallout from this one.


### RESOLVED 2026-08-23 — the silent-trap class gets a channel (PLAT-WARN)

Ledger item 11 is closed, and the way it closed is the point.

**The blocker was never the warning; it was the absence of an opt-out.** Every
warning gBASIC shipped had to be near-zero-false-positive, because a program had
no way to say "I meant that here". That constraint is why the worst traps stayed
silent: `contains(s, "b*")` searching for a literal asterisk could not warn
without nagging anyone genuinely searching for `b*`, and a discarded-return
warning firing at 173 sites would have been deleted within a day.

Measured before building, across both repos: 2,215 bare call statements; 173
discarding a non-`nothing` return from a gBASIC function; roughly 68 of those
deliberate. At runtime — reachable code only — 54 fire.

So the feature built was the CHANNEL: `on warning print | ignore | goto next |
stop`, frame-scoped, read exactly like errors. `stop` is `-Werror` for a
language with no build step; `ignore` is what makes an aggressive diagnostic
survivable.

**Two things worth recording for whoever extends this.**

The warning pending flag is SEPARATE from the error's, not a severity tag on it.
Sharing it would put warnings under PLAT-ERR rule 2 and re-raise every
unacknowledged one at frame exit — turning all advice into failure. The test
tier `no_rule2` exists to keep that from being "simplified" later.

`warning` is a SOFT name — resolved after the environment walk, so a variable
shadows it. That single placement is why the channel added ZERO reserved words
and why `board.warning` in `examples/edgar/monitor_harness_test.bas` never
noticed. The statement form `warning <expr>` was measured at 4 shift/reduce
conflicts and rejected in favour of the `warning(...)` builtin; `error` gets a
statement form only because it is a hard token, which is exactly the
noun-squatting this project has been trying to stop doing.

**What it found on day one:** three standard-library sites. `web._refuse_ties`
and `llm._check_tool` were writing `return true` where the void convention
(`return nothing`) was meant, and `web._serve_pool` was dropping `pool_stop`'s
returned pool — the same shape, in the same function, as the bug that started
this whole line of work.


### RESOLVED 2026-08-24 — mod, concat and merge

Three of the oldest ledger items, closed together because the ledger itself
said items 3 and 10 had to be decided together, and item 1 shared their
question: builtin or operator?

**Builtin, all three.** `%`, array `+` and record `+` stay unanswered. `%` is
lexer work; `+` on a container is a real semantics question (concatenate, or
add element-wise?) and settling it as a side effect of adding a convenience is
how languages acquire regrets. The convenience was the urgent part.

**The one decision with a wrong answer available: `mod`'s sign.** Truncated
(QBasic, C, JavaScript) and floored (Python, Ruby) are both defensible, and
BASIC tradition says truncated. Floored won on evidence rather than taste:
`docs/ai/UNLEARN.md` has been telling people to write `a - floor(a/b)*b` for
months, which IS floored, and `stdlib/forensics.bas`'s civil-date algorithm
computes `yoe = y - floor(y/400)*400` and is correct for negative years only
under floored semantics. Shipping truncated would have silently disagreed with
every workaround written against the advice the builtin replaces. The
divergence from QBasic is documented in UNLEARN and the reference rather than
left to be discovered.

## 2026-08-25 — `round` was the one numeric builtin that coerced instead of refusing

**What I was doing.** Building `stdlib/market.bas` and checking that its price
frame feeds the existing stats stack, with
`round(stats.max_drawdown(prices), 6)`.

**What was surprising.** It printed `0`. On a monotonically falling series that
reads as "this never dropped", which is a plausible answer and a false one. The
real cause was mine — `max_drawdown` returns a RECORD
(`{max_drawdown, peak, trough}`), not a scalar — but the language turned my
mistake into a wrong number instead of an error.

**The actual defect.** `round` ran its arguments through
`value_number_or_zero`, so a record, an array or a numeric string all became
`0`. Every other numeric builtin refuses: sqrt, abs, floor, ceil, exp, log,
log10, erf, erfc, lgamma, sign and pow all raise `<fn> expects a number`, and
they refuse numeric strings and booleans too. Measured across all twelve —
`round` was the sole outlier. Nothing chose that; it is the neighbouring
inconsistency that makes it a bug rather than a policy, the same signature
`tests/run_silent_traps.sh` was built around.

**Fixed the same day** rather than worked around: `round` now raises
`round expects a number` and `round places must be a number`, matching its
neighbours exactly. Pinned as four negatives. Zero test movement across the
examples and negative suites, which is the evidence that nothing in the tree
depended on the coercion.

**Worth generalising.** The bug class is "a builtin that coerces where its
siblings refuse", and it is invisible until a caller believes the answer. A
sweep of the remaining builtin families for the same shape would be cheap and
is not done.

**SWEEP DONE 2026-08-27, and it found something else.** All 176 builtins were
probed with wrong-typed arguments — a record, a numeric string, a boolean and a
plain number in the first position, then the same four in the second — and the
result was classified by whether the call RETURNED or raised. On the coercion
question the surface is **clean**: every builtin that accepted a wrong-looking
type legitimately takes it (`len("5")`, `number("5")`, `type(x)`, the `is_*`
family), and no numeric builtin accepts a string or a boolean. `round` really
was the sole outlier.

But the probe was written to detect *any* call that succeeded when it should
not have, and that caught a different defect the reading-based search would not
have looked for: `list`, `files` and `folders` each had TWO bare
`fprintf(stderr, ...)` refusals — wrong arity, and a non-directory argument —
followed by `return value_null()`. Unlocated line, result `nothing`, **exit
code 0**, not catchable. That is the silent-trap signature of
docs/warning_model_design.md §7, which the 2026-08-23 sweep promoted for
`goto`/`gosub` and out-of-range reads and which this family was missed by.
Promoted to raises; `tests/run_silent_traps.sh` covers them.

**The lesson is about the search, not the bug.** The follow-up was written as
"sweep the builtin FAMILIES for the same shape", which is a reading task and
would have found nothing, because the coercion class was already clean. Probing
every builtin for *any* wrong success found a defect in a different class in
the same afternoon. Ask the binary what it does; do not ask the source what it
looks like.

## 2026-08-26 — CC — while: a documentation sweep — `dim` is the one keyword a record cannot use as a field, and there was no list of reserved words anywhere

**What I was doing.** Sweeping the docs after the statistics field expansion,
and writing a `market.daily` recipe into the econometrics cookbook with a date
range spelled `from` / `to`.

**What was surprising, twice.**

*First:* `to{date} = "2024-12-31"` is a parse error — `to` is reserved. That is
entirely reasonable, but there was **no list of reserved words in any document**.
The docs named them one at a time and scattered: `end` in a match-record note,
`unwatch` in a 2026-08-20 bullet, `on` in a webserver aside, `stop` nowhere. The
only stated rule was `reference.md`'s "Keywords include:" — an explicitly
partial list of 36 that omitted `do`, `each`, `loop`, `new`, `next`, `nothing`,
`spawn`, `true`, `false`, `unknown` and `until` — followed by "Some keyword
tokens may be accepted as identifiers in specific grammar positions, such as
`end` and `next`", which is true but leaves a reader unable to tell which.

Measured rather than read: there are **47** keywords, and exactly **four** —
`end`, `loop`, `next`, `until` — can be ordinary names. `server`, `warning`,
`default`, `resume` and `from` are NOT reserved, which is worth stating too,
since `CLAUDE.md` describes the `server` block as adding "exactly ONE reserved
word, `server`" while `reference.md` says "Zero new reserved words" — the
second is the one that matches the binary.

*Second, and the actual defect:* every keyword is legal as a record field, in a
literal and after a dot — that is documented (UNLEARN, 0.1.0-rc6) and it holds
for 46 of them. **`dim` is the exception.** `r = { dim: 7 }` fails at
**1:7** — the position of `dim` inside the literal — with

```
`dim` is not a gBASIC statement; assign to create a variable (x = 0)
```

so does `r.dim`. That message exists to help someone arriving from QBasic, and
it is a good message; it simply fires in a position where no statement is
possible and the word is an ordinary field name. `r["dim"]` works, which is what
makes this a leak rather than a policy: the field is perfectly constructible,
just not by the two spellings every other keyword accepts.

**RESOLVED 2026-08-27.** `dim` is delivered as a token now and the grammar
decides: a statement-position `DIM` reports the same byte-identical message,
and `dim` joins the other 46 keywords in `dot_field_name`, so `{ dim: 7 }` and
`r.dim` work. Zero new grammar conflicts, measured. Covered by
`tests/parse_exit/dim_as_field.bas` (the positive half) and `dim_consider.bas`
(the refusal in the second statement position, which the lexer-side check used
to get for free).

**Worked around at the time** by documenting it (reference.md "Reserved words",
UNLEARN) rather than fixing it, because that was a documentation pass and the
fix is a parser change that deserves its own tested commit. The shape is the same
one `round` had on 2026-08-25: a neighbouring inconsistency across a family
where nothing chose the odd one out.

**Worth generalising.** A helpful diagnostic keyed on a bare word is a lexical
decision wearing a syntactic message. The check should ask where the word
appeared, not only what it was — and the same question is worth asking of any
other "did you mean" diagnostics that match on a token rather than a position.

## 2026-08-27 — CC — while: starting Transward (secure file transfer manager) M0
- **Type:** missing-feature
- **Severity:** high
- **What:** There is no way for a gBASIC program to set its own process exit
  status. No `exit(code)`/`quit(code)` builtin exists (`exit(3)` →
  `invalid function call: exit`), and nothing in the reference offers another
  route. A program ends 0 on normal completion or 1 on an unhandled raise, so
  those are the only two statuses it can produce — and raising to get a nonzero
  status also prints a runtime error to stderr, which is not what a CLI wants.

  This matters beyond convenience for anything meant to be *called by other
  software*. Transward's CLI contract is a stable exit-code family (0 success,
  20 auth failure, 21 host-key failure, 41 verification failure, 51 policy
  violation, …) that enterprise schedulers such as OpCon branch on; that is the
  integration surface of the product. `process.run` already models a child's
  status richly (`exit_code`, `signal`, `success`), so gBASIC can *read* an exit
  status it cannot *write* — a program cannot be the child in a pipeline it can
  itself orchestrate.
- **Workaround:** a shell wrapper (`bin/transward`) runs the interpreter,
  reads a machine-readable final line (`TRANSWARD_EXIT=<n>`) from the program's
  output, and exits with that code. Tolerable because a launcher script is a
  packaging artifact anyway, but it puts the product's most externally-visible
  contract in shell rather than in the language, and any gBASIC program invoked
  by a scheduler, a Makefile, CI, or `set -e` has the same problem.
- **Would have been better:** `exit(n)` (0–255), flushing and running normal
  cleanup — or, if the objection is an abrupt jump out of the middle of a
  program, allowing `program main(args)` to `return` a number that becomes the
  status.

## 2026-08-27 — CC — while: designing the Transward SQLite schema (M0)
- **Type:** missing-feature
- **Severity:** medium
- **What:** The SQLite module does not support BLOB in either direction —
  binding a blob parameter is unsupported and reading a BLOB column is a
  runtime error (reference, SQLite type mapping). But gBASIC strings are
  explicitly binary-safe, and the crypto builtins *return raw binary strings*
  (`aes_gcm_encrypt`, `random_bytes`, `sha256`). So the natural pipeline —
  encrypt a credential, store the ciphertext — has no direct storage form,
  even though both halves of it are first-class.
- **Workaround:** every binary column is stored as text: ciphertext, nonce and
  salt `base64_encode`d, digests `hex_encode`d. Correct and readable in
  `sqlite3`, at ~33% size overhead plus an encode/decode on every access, and
  it puts an encoding convention between the crypto layer and the database that
  a blob column would not need.

## 2026-08-27 — CC — while: choosing Transward's timestamp storage (M0)
- **Type:** bug + missing-feature
- **Severity:** high
- **What:** A program cannot obtain a UTC civil timestamp, and the function
  that looks like it does gives a wrong answer silently. Measured on a machine
  in `America/New_York` (EDT, UTC-4) at instant `1787885025`
  (`2026-08-27 22:43:45` local, `2026-08-28 02:43:45` UTC):

  ```
  now()                              -> 2026-08-27 22:43:45   epoch 1787885025
  to_zone(now(), "UTC")              -> 2026-08-27 22:43:45   epoch 1787885025   ' WRONG
  to_zone(now(), "America/Chicago")  -> 2026-08-27 17:43:45                      ' WRONG (true CDT is 21:43:45)
  from_zone(now(), "America/New_York")-> 2026-08-28 02:43:45  epoch 1787899425   ' right wall clock, wrong instant
  ```

  The two halves of the datetime API disagree about what a value *is*.
  `epoch()`/`number(dt)` treat it as an **absolute instant** (they match
  `date +%s` exactly), while `to_zone` treats the same value's rendered wall
  clock as **naive civil time already in UTC** — so it shifts a value that was
  never in UTC, and `to_zone(x, "UTC")` on a local value is a no-op that looks
  like a conversion. `from_zone(now(), <local zone>)` is the only route to the
  right UTC wall clock, and it returns it attached to the wrong instant.

  There is also no way to learn the local zone from within gBASIC (no
  `local_zone()`; `env("TZ")` is routinely empty, as here), and
  `zone_offset` requires the zone name you are trying to discover — so even the
  working route is unreachable without reading `/etc/timezone` through
  `process.run`. Separately, `d{datetime} = "2026-08-27 22:43:45"` parses naive
  text as **local**, so text round-trips are local-flavored too.

  This is load-bearing for anything auditable. Transward records evidence a
  bank's examiner may read years later; "22:43:45" with no zone and no offset,
  written by a service whose host may since have moved zones, is not evidence.
- **Workaround:** store **epoch seconds** (INTEGER) as the canonical value for
  every timestamp column — absolute, unambiguous, correctly sortable, and immune
  to the above. Civil-time rendering is confined to display edges, where a
  display zone is applied deliberately. Costs human readability in `sqlite3`
  (`1787885025` rather than a date), which for an audit database is a real loss.
- **Doc gap found alongside:** the reference documents **`epoch(datetime)`** as
  a conversion taking an argument, but the binary implements `epoch()` with
  **no arguments** (`epoch expects no arguments`); `number(dt)` is the actual
  datetime→epoch conversion. `from_epoch(n)` exists as documented.
- **Would have been better:** a `utc_now()` (or `now("UTC")`), a
  `local_zone()`, and `to_zone`/`from_zone` defined against the instant the
  value already carries — so that `to_zone(x, "UTC")` converts rather than
  reinterprets.

## 2026-08-27 — CC — while: writing Transward's SQL schema in gBASIC (M0)
- **Type:** missing-feature
- **Severity:** medium
- **What:** gBASIC has **no line continuation in any form**. An expression must
  fit on one physical line. All four candidate spellings fail:

  ```basic
  s = "hello " +          ' parse error: unexpected NEWLINE
      "world"
  s = "a" + \             ' lexer error: unexpected token
      "b"
  s = "a" + _             ' parse error: unexpected STRING
      "b"
  a = [ "x" +             ' parse error: unexpected NEWLINE
          "y" ]           '   -- brackets do not suspend it either
  ```

  Most languages that end statements at a newline suspend that rule inside
  brackets (Python), or offer a marker (VB's `_`, C's `\`). gBASIC does
  neither, so the newline is absolute. It bites hardest exactly where gBASIC is
  strongest on paper: a schema migration, an HTML template, a long
  `webserver` response — anything built from text that a human must also read.
  A `create table` with fifteen columns is one 900-character line.
- **Workaround:** build long text as an array of lines and `join` it, which a
  multi-line array literal makes tolerable (those DO span lines, and accept
  `'` comments between elements):

  ```basic
  ddl = join([
      "create table vendors (",
      "  id integer primary key,",
      "  name text not null unique)"
  ], " ")
  ```

  It reads well enough for SQL and is what Transward's migrations use, but it
  is a workaround: every long string pays an array literal, a `join` call, and
  the reader's awareness that the quotes are not the string's real shape. It
  also cannot help a long *condition* or a long call argument list, where
  there is nothing to join.
- **Would have been better:** suspend the newline inside unclosed `(`/`[`/`{`,
  the rule that needs no new syntax and no marker to forget.

## 2026-08-28 — CC — while: the Secure File Transfer Manager (another session) — no way to set an exit status, and no way to get UTC

Two gaps reported from the SFTM build, both reproduced here before being
fixed, and both now closed.

### 1. A program could not set its own exit status

**What was surprising.** There was no `exit` at all. A gBASIC program could
report 0, or 1 by failing, and nothing else. SFTM's design §15 defines an
exit-code family precisely because that is how OpCon branches on a transfer's
result, so this hit the product's main integration surface. The workaround was
to print a final `TRANSWARD_EXIT=<n>` line and have a wrapper script exit with
it — which works, and which puts the most externally-visible contract of the
program in the shell rather than in the language.

**RESOLVED.** `exit(code)` unwinds through `runtime_stopped`, the same path the
`stop` statement already uses, so every frame, watcher and lock tears down
exactly as it did — `exit` is `stop` that also names a status. 0..255, and a
wider value is REFUSED rather than truncated, because the kernel keeps only the
low byte and `exit(256)` would report success from a program that meant to fail.

**The first version was wrong in a way worth recording.** Setting the flag gave
the right status but did not stop execution: the statement after `exit` still
ran. `runtime_stopped` was only ever consulted on paths that already produced a
stop result, and a bare call — which is how `exit` is spelled — is not one. The
check now sits once in `eval_stmt_list`, so it holds for every statement kind
rather than per kind. Right code, wrong work done, is worse than no `exit` at
all.

### 2. `to_zone(now(), "UTC")` is a no-op that reads like a conversion

**What was surprising.** `now()` renders local. `to_zone(dt, "UTC")` reads its
input as ALREADY UTC and renders it in the target — so on a local value it
returns that value unchanged. Measured here at 06:56 EDT while UTC was 10:56: a
four-hour error, labelled UTC, with nothing to see. For an audit product that
was disqualifying, and SFTM switched to storing epoch seconds.

**And it is sharper than reported.** The two halves of the datetime API get
their zone from different places: `number(dt)`/`epoch(dt)` read a datetime as
LOCAL, while `to_zone` reads it as UTC. So the DOCUMENTED route to UTC —
`from_zone(now(), <your zone>)` — produces a value whose `number()` is wrong by
the offset, because UTC civil text is being read as local. Verified: 14400
seconds out. An audit trail built that way stores timestamps hours in the
future.

**RESOLVED by addition, not by changing either contract.** Both functions are
self-consistent; what was missing was any way to say which zone a value is in.

  * `now(zone)` — the current civil time in a named zone. `now("UTC")` is the
    primitive both broken idioms were standing in for.
  * `epoch(dt, zone)` — a datetime placed on the timeline as civil-in-that-zone.
    `epoch(dt)` keeps the local reading, so nothing existing moves.

`epoch()`, `epoch(now())` and `epoch(now("UTC"), "UTC")` now agree to the
second and match `date +%s`. `tests/run_core.sh` asserts all of it against the
SYSTEM clock rather than against a string gBASIC printed, because that is the
only oracle that can tell a real conversion from a no-op; `Asia/Tokyo` is used
as the non-local zone because it has no DST, so the check cannot pass by
accident half the year.

**Not changed: `to_zone` and `number` still read their input the way they
always did.** Changing either would silently move every existing program's
answers. The trap is now documented at each site instead — reference.md under
`now`, and UNLEARN, which is where an agent meets it.

**Worth generalising.** A value that carries no zone but is routinely converted
needs the zone stated at every boundary, or two boundaries will each pick a
different default and the disagreement will be invisible. gBASIC datetimes are
zoneless by design (docs/datetime_design.md §9 argues that well); the defect
was not the design, it was that one of the boundaries did not let you say.

## 2026-08-28 — CC — while: giving a Transward runner a liveness callback (M4)
- **Type:** missing-feature
- **Severity:** medium
- **What:** A **qualified** function cannot be used as a value. `lib.fn(x)`
  calls fine, but `f = lib.fn` raises `undefined variable: lib` — the
  qualified name is recognised only in call position, so a library's functions
  are not first-class outside their own module. Bare top-level function names
  *are* values, as documented, and so are functions in a record field, which is
  what makes the gap visible: everything about first-class functions works
  except reaching one through the module qualifier that the reference otherwise
  requires you to use.

  Hit while passing a heartbeat callback down two layers (supervisor → runner →
  process supervision loop) so a long transfer can prove it is still alive.
  Since gBASIC function values are references rather than closures, a callback
  cannot capture the database handle it needs either, so the natural spelling —
  hand the callee `runs.heartbeat` and let it call it — fails twice over.
- **Workaround:** pass a record carrying both the state and the function, and
  have the callee invoke it as a **method** so `this` supplies the captured
  values:

  ```basic
  ' in the program (a bare name IS a value)
  function beat()
      runs.heartbeat(this.db, this.run_id)
  end function
  ' ...
  ticker = { db: db, run_id: run_id, tick: beat }
  ' the library calls ticker.tick(), and `this` carries the state
  ```

  This works and reads acceptably, but the callback must live in the *program*
  rather than in the library that conceptually owns it, which puts a piece of
  the runner's logic in main.bas purely for reachability.
- **Would have been better:** let `lib.fn` evaluate to a function value in
  non-call position, matching how bare names already behave.

### 2026-08-28 — `lib.fn` could not be used as a value

**What was surprising.** `lib.fn(x)` calls fine; `f = lib.fn` raised
`undefined variable: lib`. A qualified name was recognised only in CALL
position, so passing a library function as a callback had no direct form at
all. Combined with function values being references rather than closures, the
natural way to hand a heartbeat callback to a runner fails twice over — and the
workaround, a record carrying state and function together invoked as a method
so `this` supplies the state, forces a piece of runner logic to live in the
caller purely for reachability.

**RESOLVED.** A bare name has evaluated to a function value since first-class
functions landed, and `value_function` has carried a LIBRARY all along — the
machinery was complete, the qualified spelling simply never reached it. Field
evaluation now falls back to `function_resolve(receiver, field)` when the
receiver is not a variable, which is the same shape the soft names `warning`
and `error` already use one branch above. So a variable named `heartbeat`
still shadows the library `heartbeat`: this adds a fallback and takes nothing.

**And the diagnostic was blaming the wrong thing.** A loaded library with no
such function reported `undefined variable: heartbeat` — the receiver, for the
field's mistake, sending the reader to look for a variable they never wrote.
The call position had always named both. It now says
`library 'heartbeat' has no function 'nosuch'`.

**Two limits found while testing and left alone**, because both are separate
from this and neither is silent:
  * `table[0](7)` does not parse — calling a function value straight out of a
    SUBSCRIPT. Bind it first; a FIELD call (`reg.beat(3)`) works directly.
  * A variable holding a function value cannot be called if its name matches a
    builtin: `first = table[0]` then `first(7)` reaches the BUILTIN `first`.
    That is the collision hazard fixed for library functions earlier the same
    day, in its variable form — and it was met by walking into it while writing
    this fixture. **RESOLVED the same day**: it warns at the CALL site, not at
    the assignment, because `list = [1, 2]` is a perfectly good variable and
    only calling it is the mistake — which also means the warning cannot fire
    on the common harmless case. Once per site, since the trap lives in loops.

## 2026-08-28 — CC — while: bringing up Transward's web interface (M5)
- **Type:** language-surprise
- **Severity:** high
- **What:** Keeping a `serve()`d program alive with the obvious loop **stops it
  serving**, silently and in the worst possible shape:

  ```basic
  h = serve(app)
  print "listening on " + string(h.port)
  while h.running          ' <- looks like every service main() ever written
      sleep(0.25)
  end while
  ```

  The listener binds, the banner prints, `h.running` is true, and the port
  ACCEPTS connections — `curl` connects and then hangs forever with no
  response, no error, and nothing on stderr. Removing the loop entirely fixes
  it: `serve()` keeps the process alive itself, and the shipped
  `examples/notes_server/notes.bas` ends its program block right after the
  `print`.

  What makes this expensive is the failure mode rather than the rule. Every
  other language's server needs the main thread parked, so the loop is what a
  developer writes by reflex; and because the socket is open and the process is
  up, every external check short of an actual request says the service is
  healthy. I lost the diagnosis to my own handlers twice before reducing it to
  a four-line program.

  The reference says dispatch "is installed natively (`webserver.on_request`)
  rather than through a watcher, so an unassigned call does still serve" — true,
  and it explains the mechanism, but it never says that gBASIC code running
  afterwards **prevents** it. `h.running` existing as a readable field actively
  invites the loop.
- **Workaround:** end the program block after `serve()`. The service exits on
  SIGTERM by the documented drain path, so nothing is lost.
- **Would have been better:** either document the rule where `h.running` is
  documented ("do not loop after serve; the runtime owns the process"), or make
  the native loop run during `sleep` so the reflexive spelling works. A warning
  when a program loops on a live server's `running` field would also have
  caught it instantly.

## 2026-08-28 — CC — while: testing Transward's login flow over HTTP (M5)
- **Type:** missing-feature
- **Severity:** medium
- **What:** `webclient` **always follows redirects** and offers no way to turn
  that off. `webclient.request` documents `method`, `headers`, `body` and
  `timeout` — there is no `follow`/`max_redirects` option — and the effect is
  that a redirect becomes invisible to the caller. Measured against a local
  service, same URL, same instant:

  ```
  webclient.request({url: ".../login"})  -> status 200, no location header,
                                            body of the FOLLOWED page
  curl -s -o /dev/null -w '%{http_code}' -> 303, location: .../setup
  ```

  Two consequences beyond tidiness. A caller cannot assert on a redirect at
  all, which is most of an authentication flow (`303 -> /login` when
  unauthenticated is the security property worth testing). And the intermediate
  response's headers are lost with it, so the **`Set-Cookie` that accompanies a
  login redirect never reaches the caller** — the session cookie is dropped on
  the floor and the client cannot stay signed in. Note libcurl's own default is
  the opposite (`CURLOPT_FOLLOWLOCATION` is off), so this is a deliberate choice
  in the binding rather than an inherited one.
- **Workaround:** drive the HTTP tests with `curl` through `process.run` and
  parse `-i` output. It works and tests the real wire, but a gBASIC program
  cannot be an HTTP client for any protocol where a redirect carries meaning —
  OAuth, POST-redirect-GET, or any API that answers 302 — and the project's own
  web tests now shell out rather than dogfood the module.
- **Would have been better:** a `follow` option (default whatever preserves
  today's behavior), plus `redirects` on the response so a caller can see what
  was followed.

## 2026-08-29 — CC — while: reviewing gBASIC's money type against gdash's evidence
- **Type:** bug
- **Severity:** high
- **What:** `money` stores exact int64 cents, and every path in and out of that
  core degrades it. Reported by the gdash session (the type's first real
  consumer); each defect re-verified here against the source rather than taken
  on trust.

  **1. There is no exact way to construct one.** `{USD}` accepts a number,
  which is already a double, and refuses text:

  ```basic
  big {USD}= 92233720368547.75      ' -> 92233720368547.76, silently
  b   {USD}= "92233720368547.75"    ' -> raises: USD modifier expects a number
  ```

  So the int64 range is unreachable through the type's own constructor.

  **2. `*` and `/` by a number leave integer arithmetic.** Both route through
  `(double)left.as.cents * number` and then `round_to_cents(amount / 100.0)`
  (src/eval.c) — a divide by 100 and a multiply by 100 in floating point, for
  an operation that needs neither. gdash calls this the worst of the three and
  that is right: it corrupts a value the caller already got correct, with no
  error. Multiplying by an *integral* scalar is not exact:

  ```basic
  b {USD}= 0.03
  print (b / 3) * 3          ' 0.03 here, but 1000000000.05 / 7 * 7 -> 1000000000.02
  ```

  **3. Scale is hardcoded to cents.** `round_to_cents`, `format_money` and
  `odbc_money_text` all assume `/ 100` and `% 100`. JPY (exponent 0) and
  KWD/BHD/TND (exponent 3) have no correct representation, and neither does
  anything needing sub-cent precision.

  **A fourth, found here:** the rounding rule at the `.5` boundary is not
  well-defined. `0.125 -> 0.13` but `0.145 -> 0.14`, which looks like
  banker's rounding and is not: `round_to_cents` is half-away-from-zero, and
  `0.145` as a double is `0.14499999999999999001`. So the rule depends on the
  binary representation of the literal, not on the text the author wrote. This
  is the same wound as defect 1 — a double sitting at the entrance to an exact
  type — and an exact decimal-text constructor closes both at once.

  **Defect 2 does not reproduce on a casual probe.** `x {USD}= 1000000000.01`
  then `x * 3` gives `3000000000.03`, exactly right — the double has enough
  precision at ordinary magnitudes, and an implementer whose first probe passes
  may conclude the finding is wrong. The threshold is 2^53 *units*, so it moves
  with the scale: at cents that is $90,071,992,547,409.92 (unreachable), but at
  the proposed guard scale it is **$9,007,199,254.74** — reachable by any
  program aggregating a mortgage book or a fund. Guard digits cost 10,000x of
  headroom, which is what makes fixing the arithmetic a prerequisite for the
  representation change rather than a tidy-up after it.

  **Interlock worth knowing before sequencing:** defect 1 blocks the *test* for
  defect 2. The double path only diverges above 2^53 cents
  ($90,071,992,547,409.92), and no exact value that large can be constructed
  from source while defect 1 stands. Attempted and confirmed: the fixture has
  to assert on a value that is already wrong.

- **Workaround:** none needed downstream — gdash carries money as decimal text
  and int64 in SQLite and never constructs a `money` value, which is itself the
  finding: the platform type was not usable for the job it exists for. Open;
  design ruling pending on guard digits and on whether a money value carries
  its currency (per-currency scale requires it). `serialize`/`deserialize` are
  public builtins and the reader requires an exact `SER_VERSION` match, so a
  representation change must accept v1 payloads and rescale rather than bump
  and reject.

## 2026-08-29 — CC — while: scanning a watched directory in Transward (M11)
- **Type:** doc-gap + language-surprise
- **Severity:** medium
- **What:** `list_files(path)` returns **file references**, not strings, but the
  reference describes it as returning "the **files** in one directory, as full
  paths" — and they *render* as paths, so nothing gives the game away until a
  path-taking operation refuses them:

  ```basic
  for each path in list_files(dir)
      f{file} = path          ' runtime error: file modifier expects a path string
  end for
  ```

  `type(entry)` is `"file"` and `string(entry)` is the path, so the fix is to
  use the entry directly for `file_size`/`file_mtime` and `string()` when text
  is wanted. The trap is that "as full paths" reads as a promise about the
  element type, and the error arrives at the `{file}` modifier rather than at
  the listing, so it looks like the modifier is broken.

  Worth comparing with its neighbour: `list(d)` is documented as returning
  `{name, type}` records, which is precise. Either wording `list_files` as
  "file references, which render as full paths", or having `{file}` accept a
  file reference as a no-op, would have removed this.
- **Workaround:** use the entry directly; call `string(entry)` for a path.
- **Also:** the file-deletion builtin is **`delete(f)`**, which appears nowhere
  in the reference's "Files and Directories" list (`exists`, `read`, `write`,
  `append`, `bytes`, `lines`, `chars`, `lock`, `unlock`, `file_size`,
  `file_mtime`, `atomic_replace`, `real_path`, `file_type`, `list`, `files`,
  `folders`). I found it by guessing four names. A destructive operation is the
  one that should be easiest to look up.

## 2026-08-29 — CC — while: preparing Transward's askpass round trip (M12)
- **Type:** missing-feature + language-surprise
- **Severity:** high
- **What:** Two problems, one of which hides the other.

  **1. A child process's environment cannot be set.** `process.run` and
  `process.start` take `command`, `args`, `cwd`, `timeout` and `listen_fds`;
  there is no `env`. The child inherits the parent's environment and nothing
  can be added, removed or overridden.

  That blocks a whole category of integration, because the standard way to
  configure a Unix tool for one invocation is an environment variable:
  `SSH_ASKPASS` and `SSH_ASKPASS_REQUIRE` (how OpenSSH is handed a password
  without putting it in argv, which is exactly what Transward needs),
  `GIT_SSH_COMMAND`, `SSL_CERT_FILE`, `TZ`, `LANG`, `DOCKER_HOST`,
  `no_proxy`. Without it, a program must write a wrapper script that exports
  the variables and `exec`s the real command — which puts a shell back in the
  path that argument-vector execution existed to remove, and for a secret-
  bearing variable it means writing that value to disk.

  **2. An unknown option is silently ignored.** Passing `env:` does not raise;
  it is dropped, so the mistake looks like the feature working until the child
  reports an empty variable:

  ```basic
  r = process.run({ command: "sh", args: ["-c", "echo $MY_VAR"],
                    env: { MY_VAR: "hello" } })    ' stdout is empty
  r = process.run({ command: "true", nonsense_option: 42 })  ' also accepted
  ```

  This is the opposite of `webserver.listen`, which the reference singles out
  for refusing an unknown option **by name** on the grounds that "a
  misspelling that was ignored would leave a server the author asked to publish
  sitting on loopback". The same argument applies here with a sharper edge: a
  silently-dropped `env` leaves a credential unset rather than a port unbound.
- **Workaround:** generate a small wrapper script per run that exports the
  variables and execs `sftp`, in the run's private directory, removed
  afterwards. Every byte of it is Transward-generated, but it reintroduces a
  shell to a code path whose design principle (§25) is that no vendor- or
  operator-supplied value is ever parsed as shell syntax.
- **Would have been better:** an `env` option (merged over the inherited
  environment, with an explicit way to unset), and unknown option names refused
  the way `webserver.listen` refuses them.

## 2026-08-29 — CC — while: extracting a shared test helper in Transward (M6)
- **Type:** language-surprise
- **Severity:** medium
- **What:** A **local** function shadows a library's function of the same name
  so completely that even the **qualified** call fails:

  ```basic
  program main(args)
      load httpc from "helpers/httpc.bas"
      srv = httpc.start_server()   ' invalid function call: httpc.start_server
  end program

  function start_server()          ' a leftover local of the same name
      ...
  end function
  ```

  Deleting the local `start_server` makes `httpc.start_server()` resolve. This
  is a relative of the builtin-collision family already logged, but sharper:
  the qualifier is precisely the escape hatch one reaches for when a name
  collides, and here it does not escape. The diagnostic also points at the
  *call* as invalid rather than naming the local that shadowed it, so the
  reader looks in the library.

  It surfaced while moving harness functions into a shared library and leaving
  the originals behind for a moment — an ordinary refactoring step, and the
  program was broken in a way that read as "the library did not load".
- **Workaround:** delete the local, which was the intent anyway.
- **Would have been better:** let a qualified name always mean the module's
  function, or warn that a local shadows a loaded library's function the way a
  library/builtin collision now warns.

## 2026-08-29 — CC — while: building Transward's credential vault (M12)
- **Type:** bug
- **Severity:** HIGH — silent wrong value from a cryptographic primitive
- **What:** **`aes_gcm_decrypt` does not raise on authentication failure. It
  returns `unknown`.** The reference promises the opposite, in as many words:

  > `aes_gcm_decrypt(key, nonce, blob, aad)` — verifies and decrypts; a wrong
  > key, nonce, `aad`, or tampered blob **raises** rather than returning
  > garbage.

  Measured, all three cases, with `on error goto next` armed:

  ```basic
  blob = aes_gcm_encrypt(key, nonce, "secret text", "")
  aes_gcm_decrypt(key, nonce, blob + "x", "")        ' -> unknown   (no raise)
  aes_gcm_decrypt(key, nonce, <one byte flipped>, "")' -> unknown   (no raise)
  aes_gcm_decrypt(random_bytes(32), nonce, blob, "") ' -> unknown   (no raise)
  ```

  Why this is worse than an ordinary API mismatch: the whole reason to choose
  an **authenticated** cipher is that tampering is detected rather than
  decrypted into something else, and the documented contract is what a caller
  builds on. A program written against the reference does no check, because the
  reference says a check is unnecessary — so the failure flows onward as a
  value. And `unknown` is not obviously wrong at a glance: `string(unknown)` is
  `"unknown"`, so a credential vault following the docs would hand OpenSSH the
  literal password `unknown`, and a program storing the result would persist
  that string. Silent, plausible, and wrong is the worst combination for a
  primitive whose only job is to refuse.

  Note the neighbouring behaviour is right: `pbkdf2`/`scrypt` raise on an empty
  salt, and the reference says AEAD failures "raise structured errors ... these
  builtins pre-validate rather than degrade". This one degrades.
- **Workaround:** every call site treats `unknown` as a failure and raises
  itself:

  ```basic
  plain = aes_gcm_decrypt(key, nonce, blob, "")
  if is_unknown(plain) then
      error { message: "vault: decryption failed", source: "vault" }
  end if
  ```

  That works, but only for callers who discovered the discrepancy. Anyone
  following the reference has an undetected failure path.
- **Would have been better:** raise, as documented. If returning a value is
  deliberate, the reference must say so loudly and the value should be
  `nothing` rather than `unknown` — but raising is the right answer for a
  primitive whose contract is authentication.

## 2026-08-29 — CC — while: implementing PLAT-MONEY phases 0 and 1
- **Type:** bug
- **Severity:** high
- **What:** A fifth money defect, found while fixing the four already filed and
  not in gdash's report: **`money + money` and `money - money` were unchecked
  signed overflow.** That is undefined behaviour in C, not a defined wrap. At
  cents scale:

  ```basic
  a {USD}= "92233720368547758.07"   ' int64 max
  b {USD}= "0.01"
  print a + b                        ' -92233720368547758.08  -- a SIGN FLIP
  ```

  It had been unreachable for the type's whole life, because until phase 0
  landed there was no way to construct a value that large. Fixing exact
  construction is what exposed it — which is the general shape worth
  remembering: **closing one defect can make a second one reachable**, and the
  fixtures for the first are where the second shows up.

  A second instance of the same pattern in the same afternoon: `format_money`
  rendered `LLONG_MIN` as `--92233720368547758.-8` because negating it
  overflows. Also pre-existing, also unreachable until exact construction
  existed. Both came from int64's asymmetric range — the most negative value is
  one greater in magnitude than the most positive — which is worth treating as
  a standing hazard anywhere money is negated or its magnitude taken.

- **Workaround:** resolved in the phase 1 commit. `+`/`-` are now
  `__builtin_*_overflow`-checked and raise `money value is out of range`;
  `format_money` builds the magnitude unsigned. `odbc_money_text` was checked
  against the same boundary and was already correct, since dividing `LLONG_MIN`
  by 100 does not overflow.

## 2026-08-29 — CC — while: running the full gate during PLAT-MONEY phase 1
- **Type:** perf
- **Severity:** low
- **What:** `run_stridx.sh`'s `byte_at loop` shape tier is **load-sensitive
  enough to flake**. Its normal ratio on this machine is ~3x against an 8x
  gate, but during a full `run_all.sh` — where suites run back to back and the
  machine is busy — it measured **8.57x and failed**. Standalone immediately
  afterwards: 3.58x.

  Verified as pre-existing rather than a regression: three runs on the phase-0
  binary gave 2.96x / 2.94x / 3.19x and three on phase 1 gave 3.20x / 2.57x /
  2.77x — indistinguishable.

  The tier is doing its job (it is a ratio, not an absolute time, which is the
  right design) but ~2.5x of headroom is thin for something whose denominator
  is a 0.4s measurement. A longer baseline run, or a repeat-best-of-N, would
  make it robust without weakening the gate.
- **Workaround:** none applied; re-running passed. Recorded so the next person
  who sees a red `run_stridx` in an otherwise-green gate checks the ratio
  before hunting a regression.

## 2026-08-29 — CC — while: testing the money v1 serialization migration
- **Type:** missing-feature
- **Severity:** medium
- **What:** **gBASIC has no binary-safe file read.** `read(path)` truncates at
  the first NUL, and `bytes(path)` returns the file's SIZE rather than its
  content, so there is no way to get arbitrary bytes off disk intact:

  ```basic
  s = "a" + from_bytes([0]) + "b"
  write(p, s)
  print byte_count(read(p))      ' 1, not 3
  ```

  Verified pre-existing (identical on the phase-0 binary), and it has a
  consequence worth naming: `serialize` produces binary, so **a serialized
  value cannot be persisted to a file and read back**. It can only travel in
  memory between actors, or hex-encoded by hand. That corrected a claim in
  `docs/money_design.md`, which had justified the v1 migration partly on
  payloads "sitting in files right now" — they cannot be.

  `write` is binary-safe (the three bytes reach the file); only the read side
  is lossy.
- **Workaround:** `hex_encode`/`hex_decode` around the payload, which is what
  `tests/money/v1_payload.hex` does.
- **Status: RESOLVED 2026-08-29, same day.** The fix was ONE WORD --
  `value_string(text)` became `value_string_n(text, size)`; the file's length
  was already known two lines above, and only that call was using `strlen`.
  Worth recording because the finding *looked* like a missing feature (a
  `read_bytes` builtin, a new API) and was actually an inconsistency: `write`
  was already binary-safe, so the pair was asymmetric rather than deliberately
  text-only. Pinned by two checks in `run_core.sh`, red-proofed with the
  source reverted but the test kept -- the round trip fails while the
  on-disk-length control passes, which is what locates the fault in `read`
  rather than `write`.
- **Follow-on, 2026-09-04:** this fix should have prompted a sweep and did
  not. `read` was one `strlen` where a length was already known -- and so were
  `replace`, `trim`, `join`, `split`, `repeat`, `starts_with` and `ends_with`,
  which went on truncating at a NUL for another five days until the gdash
  session hit them writing LDAP escaping. **A NUL-truncation defect found in
  one place is evidence about every place that reads a string**, and the cheap
  move after this entry was `grep -n 'strlen(' src/eval.c` rather than closing
  the ticket. See `tests/run_string_nul.sh`.

## 2026-08-29 — CC — while: running the odbc suite against SQL Server and MariaDB for the first time
- **Type:** bug
- **Severity:** high
- **What:** The `odbc` module shipped this morning tested only against the
  SQLite3 ODBC driver. Pointed at MariaDB 11.8 and SQL Server 2025 — the same
  fixtures, one connection string apart — it turned up **three defects, every
  one of them invisible to SQLite**, plus one I introduced fixing them.

  **1. Booleans were bound as the CHARACTER `"1"`.** A real `BIT` column
  refuses it: MariaDB answered *"Data too long for column 'flag'"*. Now bound
  as `SQL_C_BIT`.

  **2. Booleans were READ as text and compared to `'1'`.** MariaDB returns the
  byte `0x01`, which is not the character `'1'` (`0x31`), so **a column holding
  `true` read back as `false`** — no error, no crash, just the wrong answer.
  Now read as `SQL_C_BIT`.

  **3. Non-Latin-1 text vanished into SQL Server, silently.** Parameters were
  declared `SQL_VARCHAR`, so FreeTDS routed them through a single-byte charset:
  `é` and an em-dash survived, `日本語` and `☃` arrived as an EMPTY STRING.
  That is the CP1252 repertoire exactly. Now declared `SQL_WVARCHAR`.

  **4. Mine, introduced by fixing 3:** `SQL_WVARCHAR` maps to `nvarchar`, whose
  non-max limit is 4000 characters, so a 5000-character value came back as
  4000. Anything longer is now `SQL_WLONGVARCHAR` (`nvarchar(max)`). The
  fixture caught it in the same run that proved the Unicode fix.

  **THE ONE THAT HAS NO ERROR TO ATTACH A HINT TO.** Even with
  `SQL_WVARCHAR`, FreeTDS needs `ClientCharset=UTF-8` or it stores UTF-8 bytes
  one per character: `LEN()` on the server says 13 where the text is 5. It
  ROUND-TRIPS through gBASIC, because our reader reverses the same mangling, so
  a test that writes and reads back through us passes while the database holds
  mojibake. Nothing raises. `odbc.connect` now asks the driver its own name via
  `SQL_DRIVER_NAME` and WARNS when the option is missing.

- **Workaround:** none needed; all fixed in the same session. The general
  lesson is the one worth keeping: **SQLite is dynamically typed, so a suite
  that only runs against it cannot see a type error at all.** It accepted a
  boolean as text, a 5000-character value in `varchar(200)`, and had no wide
  character types to exercise. Three of the four defects were in code that had
  been green for a day.

## 2026-08-29 — CC — while: reading a valgrind failure from the MariaDB ODBC driver
- **Type:** bug
- **Severity:** low
- **What:** The valgrind tier reddened on MariaDB with *"Conditional jump or
  move depends on uninitialised value(s)"* inside `libmaodbc.so`, reached
  through our `SQLPrepare` call — which reads like our bug, since our frame is
  in the stack.

  It is not. Reproduced by a **plain C program passing a string literal**:

  ```c
  SQLPrepare(stmt, (SQLCHAR *)"select 1", SQL_NTS);
  ```

  with no gBASIC anywhere in the stack. It is a defect in MariaDB
  Connector/ODBC 3.2.6.
- **Workaround:** `tests/odbc.supp`, wired into the valgrind tier. The
  suppression is NARROW on purpose — it names the object and entry point,
  rather than "anything inside a driver", because a blanket rule would also
  hide uninitialised data that WE passed in, which is the defect class the tier
  exists to catch. **The isolation step is the point:** a suppression added on
  suspicion is indistinguishable from hiding your own bug, so the reproduction
  method is recorded in the file beside the entry.

## 2026-08-30 — CC — while: confirming the listing-family fixes (Transward)
- **Type:** doc-gap
- **Severity:** low (correction to my own earlier entry)
- **What:** My 2026-08-29 entry said "`list_files` returns file references" and
  was read as a claim about the whole listing family. Measured precisely on
  master @ 2309320, the family is **not** uniform:

  ```
  list_files(path) -> type=file     (a file reference per file)
  list(dir)        -> type=record   {name, path, type}
  files(dir)       -> type=record   {name, path, type}
  folders(dir)     -> type=record   {name, path, type}
  ```

  So three of the four return records and `list_files` is the outlier — which
  is the whole of the original problem, and my entry should have named the one
  function rather than implying the group.

  **Recommendation, as an application author:** make `list_files` return the
  same `{name, path, type}` record, rather than adding a strings-only variant.
  The record carries `name` AND `path`; with a file reference I had to write a
  `base_name` helper that splits the path to recover the filename, and a
  strings variant would force every directory-scanning program to write that
  same helper. A fourth element shape in a four-function family also makes the
  confusion worse rather than better. With `{file}` now an idempotent
  passthrough, `ref{file} = e.path` reads cleanly.

  Worth noting alongside: once `list_files(path)` yields records it is very
  nearly `files(dir)` with a different argument type, so the cleaner end state
  may be one function rather than two harmonised ones.
- **ANNOTATED 2026-08-29 by the gBASIC session — the recommendation is
  declined, and the premise it rests on is wrong. The gap is real but it is a
  DOCUMENTATION gap, not an API-shape one.**

  `file_name(f)` already returns the bare filename, and works on a file
  reference and a plain string alike. So does `directory_name`, `extension`,
  `join_path`, `real_path` and `file_type`. The `base_name` helper above was
  reinventing a builtin that has been registered all along:

  ```
  f {file}= "stdlib/ari.bas"
  file_name(f)       -> "ari.bas"
  extension(f)       -> "bas"
  directory_name(f)  -> "stdlib"
  ```

  The case for records was that they carry `name` as well as `path`. With
  `file_name` that advantage disappears, and what is left argues the other
  way: `list_files` yields TYPED `file` values, while the record re-encodes
  the same fact as `type: "file"`, a string. That is the type system rewritten
  as a stringly-typed field, and it costs an `e.path` at every call site now
  that `{file}` is an idempotent passthrough and a reference flows straight
  into every file operation. It would also break `stdlib/screener.bas`, two
  tools, the examples, and the applications themselves.

  The entry's table is flattened, too. These are not one family with an
  outlier; they differ on BOTH sides, and `list("stdlib")` raises
  `list expects a directory reference`:

  ```
  list_files(path-string)          -> file references
  list / files / folders(dir-ref)  -> {name, path, type} records
  ```

  **Why it happened, which is the part worth keeping.** Four registered
  builtins -- `file_name`, `directory_name`, `extension`, `join_path` -- had
  ZERO entries in docs/reference.md and appeared nowhere in
  docs/ai/COOKBOOK.md. The `list` entry documented its record as
  `{name, type}`, omitting the `path` field this entry argues records are
  valuable for. And the `list_files` entry said it returns files "as full
  paths", which describes strings and is the likely source of the expectation.
  An author could not have found `file_name` by reading the docs; writing the
  helper was the reasonable move. All three defects fixed alongside this
  annotation.

  The one harmonisation worth making is the OPPOSITE of the one proposed and
  breaks nothing: let `list`/`files`/`folders` accept a plain string path the
  way `list_files` does, dropping the `{dir}=` ceremony. **DONE 2026-08-29,
  approved by Matthew.** `{dir}=` turned out to be a LABELLING operation with
  no validation in it -- it accepts a missing path and even a file's path --
  so the modifier in front of every listing was ceremony that checked nothing.
  Merging the two functions is declined separately: `list_files` cannot see a
  subdirectory at all, which is precisely why `list` is the one a recursive
  walk is built on.

  Left ALONE deliberately, and now documented rather than fixed: the two
  families disagree on a directory that cannot be opened. `list_files` raises;
  `list`/`files`/`folders` return an empty array, indistinguishable from an
  empty directory -- the silent-answer shape this file usually argues against.
  It stays because `stdlib/filetree.bas` documents and depends on it ("Missing/
  unreadable dir -> empty (no raise)"), and it is right for a tree browser: a
  subdirectory you cannot read should not end a walk. `file_type(p)` answers
  the question for callers who need it.

## 2026-08-29 — CC — a raise inside an ARGUMENT does not abandon the call
- **Type:** bug (error model)
- **Severity:** medium — the callee runs on arguments that were never evaluated
- **What:** `docs/error_model_design.md` §2.1 says a raise under
  `on error goto next` **abandons the raising statement**, and §2 says "the
  call that was in flight is abandoned". Measured on master @ 0d83ffb, it is
  not: when an argument expression raises, the function is still ENTERED and
  its body executes.

  ```
  function f(a, b)
      print "PLAIN LITERAL inside f"
      return nothing
  end function
  on error goto next
  f("x", join_path("a","b","c"))     ' join_path raises: it takes exactly 2
  error.clear()
  ```
  prints `PLAIN LITERAL inside f`. The body ran, on arguments that never
  successfully evaluated.

  **How it surfaces, which is worse than the rule itself.** While the error is
  pending, CALLS inside the body short-circuit to `nothing` while literals
  evaluate normally. So a body whose print mixes the two —
  `print "a=" + string(a)` — emits the bare word **`nothing`** to STDOUT, with
  stderr empty and exit 0. That is a phantom line no `print` in the program
  asked for, in the middle of real output, and it is how this was found: a
  throwaway probe printed `nothing` and nothing explained it.

  It also makes the obvious defence useless: `error.clear()` as the first
  statement of the body is itself a call, so it short-circuits and the frame
  stays poisoned.

- **Workaround:** evaluate a fallible argument into a variable on its own line
  and check `error` before the call. Do not rely on a raise in an argument
  stopping the call.
- **FIXED same day** (Matthew said fix it), and the open questions answered
  first, because they decided the shape of the fix:
  - It was **specific to user-defined callees.** A BUILTIN callee abandoned
    correctly, and so did a binary operand — every other argument-evaluation
    loop in `src/eval.c` already checked `error_action_pending()` (the spawn
    path, the crypto helpers, the bitwise helpers, each module's dispatch).
    `eval_user_function_with_receiver` was the sole outlier, so the fix is the
    same check those already use, in the one loop that lacked it. Function
    VALUES share that path — confirmed by disabling the guard and watching the
    function-value form run its body too, rather than assumed.
  - Arguments **left of** the raise are still evaluated. Abandonment stops AT
    the failure; the argument list does not become atomic. Pinned as its own
    line in the fixture, because a reader would otherwise assume either way.
- **The lesson worth keeping is about the TEST, not the fix.** The fixture
  prints `ok` or `WRONG` so a regression names itself — and that device is
  half-defeated by this very bug, since a body running with an error pending
  has its own `print` poisoned: a WRONG marker built by concatenation comes out
  as the bare word `nothing`. Verified against a guard-disabled binary: the
  nested case, whose marker is a plain literal, printed WRONG, while the two
  built by concatenation printed `nothing`. So the golden diff is the real
  detector here and the markers are the readable half. `tests/error_model/
  arg_raise.bas`, wired into run_error_model.sh, red-proofed, valgrind clean.

## 2026-08-29 — a call to a function that does not exist is a *runtime* error, and `on error goto next` swallows it

Found while writing Transward's licence issuer. I wrote `random_hex(8)`,
remembering it from the reference — it is `crypto.random_hex`, a stdlib library
function, not a builtin. The program parsed, `--ast` was clean, and it failed at
runtime six lines later with:

```
runtime error at issue.bas:89:5: undefined variable: payload
```

The real failure was on line 82. `on error goto next` was in force for the
surrounding I/O, the failing call raised `invalid function call: random_hex`,
the assignment was abandoned, and the next statement to touch `payload` reported
the *symptom*. Reduced:

```basic
program main(args)
    on error goto next
    x = no_such_function(1)
    if error then print("caught: " + error.message)   ' invalid function call
    print("x is " + string(x))                        ' undefined variable: x
end program
```

**Why this one is worth a change rather than a note.** Every other thing
`on error goto next` catches is a condition the *world* produced: a file that
is not there, a socket that refused, a blob that did not authenticate. A call
to a name that does not exist is not a condition; it is a defect in the source
text, and it is knowable without running anything. Lumping it in with
recoverable errors means the construct written to make a program robust against
its environment is also, silently, what hides its typos — and the more careful
the code is about error handling, the further the symptom lands from the cause.

The suggestion, in preference order:

1. **A static check.** The interpreter already resolves names to report this at
   all; doing it at load time over the whole program would turn every one of
   these into a diagnostic with the right line number. `--add-loads` shows the
   analysis pass already exists — this could be `--check-calls`, or simply part
   of `--ast`. That also catches the *other* half of this trap, which is worse:
   a qualified call to a library function that was renamed still parses.
2. **Failing that, make it uncatchable** — raise it as a defect that
   `on error goto next` does not intercept, the way a syntax error is not
   interceptable. A program cannot meaningfully recover from a name that does
   not exist, so nothing legitimate is lost.

Option 1 is the one that pays: it moves the whole class from "found at runtime,
possibly in the branch that only runs on a Sunday" to "found by `--ast`".

**Workaround applied:** `hex_encode(random_bytes(6))`, which is builtins only.
No comment naming the constraint, because the fixed code is what I should have
written anyway — the constraint is on the diagnostic, not on the program.

## 2026-08-29 — there is no way to ship a gBASIC program to a machine that has no gBASIC

Found while packaging Transward as a `.deb` and installing it into a clean
Ubuntu container. Two failures in a row, each of which produced a package that
installed cleanly and could not run:

1. `libpq.so.5: cannot open shared object file` — the interpreter binary was
   copied into the package, but it links dynamically against libpq, libcurl,
   libodbc, libgnutls and thirty-odd others.
2. `library not found: web` — with the libraries satisfied, the interpreter
   started and died on the first `load`, because `stdlib/` is resolved through
   `GBASIC_PATH` and falls back to the path the interpreter was *built* with.

Both are fixable from the outside, and Transward's build script now does fix
them: compute `Depends` from `ldd`, copy `stdlib/` into the package, and export
`GBASIC_PATH` from the launcher. But every gBASIC application that ever gets
deployed will have to rediscover this, and the second failure in particular is
one you only meet on a machine that has never had gBASIC on it — which is to
say, never on the developer's own.

**What would have helped, in preference order:**

1. **`gbasic --bundle app.bas -o app`** — emit a self-contained artefact: the
   interpreter, the stdlib, and the program's own `.bas` files, resolved and
   packed. This is the one that turns "I wrote a gBASIC application" into "I
   can hand someone an application". For a language whose pitch includes
   building real deployable software, it is close to a prerequisite.
2. **An installable gBASIC package** (`.deb`/`.rpm`) that other packages can
   simply `Depends: gbasic` on. Cheaper than (1), and it makes the stdlib
   question somebody else's solved problem.
3. **Failing both: make the stdlib fallback loud.** `library not found: web` is
   a true statement that points nowhere. `library not found: web (searched
   GBASIC_PATH, then /usr/local/share/gbasic/stdlib, which does not exist)`
   would have taken minutes instead of a container round trip.

(3) is worth doing regardless of (1) and (2) — the diagnostic is wrong for
every cause, not just this one.

**Related, and cheaper than any of the above:** `ldd` on the interpreter shows
it pulling in the client libraries for Postgres, ODBC, curl, GTK and more,
whether or not a program touches them. A packager inherits all of it. If those
were dlopen-ed on first use rather than linked, a Transward package would need
`libsqlite3` and `libssl` and nothing else — a materially smaller and less
distro-locked artefact.

## 2026-08-29 — the arg-raise fix is confirmed good; a builtin's type check still overwrites the cause

Verified 2263ed2 against Transward. Both halves work: a plain user function and
a library function each **abandon the call** when an argument raises, and
neither body runs. Confirmed by watching for a marker print that no longer
appears, with the assignment target pre-bound so abandonment is observable
without tripping `undefined variable`:

```basic
function case_library()
    load helper from "argraise.bas"
    on error goto next
    y = "untouched"
    y = helper.takes("ok", raiser())   ' raiser() raises
    if error then print("caught: " + error.message)
    print("assignment left as: " + y)  ' -> untouched. Body did not run.
end function
```

Transward's suite — 24 files, including the live-sshd ones — passes unchanged
on the fixed build, so nothing here was relying on the old behaviour.

**The residual.** For a BUILTIN callee the call is correctly abandoned, but the
builtin's own argument validation runs *before* it notices the pending error,
and when it rejects the poisoned value **its complaint replaces the real one**:

| expression | error reported |
|---|---|
| `string(raiser())` | `boom` ✓ |
| `number(raiser())` | `boom` ✓ |
| `append([1], raiser())` | `boom` ✓ |
| `trim(raiser())` | `trim expects a string` ✗ |
| `upper(raiser())` | `upper expects a string` ✗ |
| `len(raiser())` | `len expects string or array` ✗ |
| `join(["a", raiser()], "-")` | `join array elements must be strings` ✗ |

The split is whether the builtin type-checks that parameter. `string`, `number`
and `append` accept anything in that position and so never get the chance to
overwrite; the strict ones always do.

**This is not theoretical — it was live in this repo.** The licence issuer had
`private = hex_decode(trim(read(kf)))` inside `on error goto next`, reporting
`error.message` to the operator. A missing key file came out as:

```
cannot read a signing key from /nonexistent/key: trim expects a string
```

Split into `raw = read(kf)` / check / `hex_decode(trim(raw))`, it now says
`could not read file: /nonexistent/key`. The same shape was in `vault.bas` on
the vault key and salt — the one file whose read failure most needs a truthful
message — and is fixed the same way.

**Suggested fix:** check `error_action_pending()` at the top of the builtin
argument-validation path, before the type checks, so a pending error passes
through untouched. That is the same guard the fix just added to
`eval_user_function_with_receiver`, applied one layer out; the strict builtins
are the only ones that can currently overwrite.

Severity is diagnostic, not correctness — the call is abandoned and the error
*is* caught either way. But it points every reader at the innocent party, and
`trim expects a string` sends you looking at your own string handling rather
than at the file that would not open.

## 2026-08-30 — CC — money could not report its own currency
- **Type:** missing capability (resolved same day)
- **Severity:** low, but it BLOCKED a design
- **What:** Writing `stdlib/accounting.bas`, whose one invariant is that an
  entry balances IN EVERY CURRENCY, there was no way to ask a money value which
  currency it is. `type(m)` answers `money`; `m.currency` and `m.code` both
  raise `field access expects a record`; `money.currencies()` lists what is
  registered but says nothing about a VALUE. Money was the one typed value that
  could not be fully introspected.

  The workarounds were all bad: add it to a known currency and catch the raise,
  or parse the error message for the code it names. The alternative was to
  narrow the design to single-currency entries -- which would have been a real
  loss, since a foreign-currency purchase is exactly the entry that needs the
  rule.

- **Resolved:** `money.currency(amount)` returns the ISO alpha code. A value
  deserialized from an actor whose currency this process never registered
  answers with its numeric code as text rather than "?", because the value
  still carries that information and still computes correctly.
- **Worth noting:** the gap existed because every earlier consumer knew the
  currency from context -- it was hardcoded in the program, or came from a
  column whose currency the caller chose. `accounting` is the first consumer
  that receives money from somewhere else and must GROUP by currency, which is
  the shape that needs the accessor.

## 2026-08-30 — an uncaught error in a `serve()` handler kills the whole server, and prints nothing

**Highest-severity finding of this project so far.** A gBASIC web server dies
completely the first time any handler raises, and leaves no diagnostic at all.

Found the hard way: the Transward service had been up for twelve hours, the
user opened a page, and the process was gone. The log contained the two startup
lines and nothing else. Exit status 1 — which is the interpreter's uncaught-
runtime-error status, not any exit path in the application, and the only reason
the cause was narrowable at all.

Reduced to twenty lines:

```basic
program main(args)
    load web
    h = serve(app)
    print("listening on " + string(h.port))
    return
end program

server app( port: 8471, address: "127.0.0.1" )
    get "/ok"( req )
        return { status: 200, body: "fine" }
    end get
    get "/boom"( req )
        x = no_such_function(1)      ' any raise will do
        return { status: 200, body: "unreachable" }
    end get
end server
```

```
GET /ok    -> 200
GET /boom  -> 500          the client IS answered
GET /ok    -> connection refused    the server is gone
log:       "listening on 8471"      and nothing more
```

**Two separate defects, and the second is worse than the first.**

1. **The process dies.** A handler fault should be contained to the request.
   Every other server runtime treats "this request raised" as a 500 and carries
   on, because the alternative is that one unhandled edge in one rarely visited
   page is a total outage. Note the runtime already *knows* how to answer 500 —
   it sends one — and then exits anyway.

2. **The diagnostic is lost.** No message, no line number, no handler name, on
   stdout or stderr. An uncaught error anywhere else in gBASIC prints
   `runtime error at FILE:LINE: message`, which is genuinely good; inside a
   handler it prints nothing. So the one failure that takes down a production
   service is the one failure that tells you least. Even keeping the current
   fatal behaviour, printing the error first would change this from
   undiagnosable to obvious.

**What it cost, concretely.** Transward's `/security` page had a
use-after-close bug: it called `database.close(db)` and then passed `db` to a
function that queries. Every visit killed the service. That bug survived
because:

  * the page 500'd and the server vanished, so no message ever named it;
  * `join` then reported `array elements must be strings` — the strict-builtin
    masking already logged on 2026-08-29 — pointing at the innocent party;
  * a live browser test *recorded the wreckage as its expected output*. The
    golden contained a runtime error line, `approved: 0`, and `exit code: 70`
    on the assertion that a browser-configured job transfers a file. The suite
    was green for days with the flagship end-to-end path broken.

With a guard added around every handler, the log immediately said
`unhandled error in pagedir.get_security: join array elements must be strings`,
and the bug took four minutes to find.

**Workaround applied**, since this cannot wait for a fix: every Transward route
is now called through `webui.guarded(req, name, handler)`, which wraps the call
in `on error goto next`, logs `unhandled error in <handler>: <message>`, and
returns a 500 page. Function values made this cheap — one wrapper, 42 routes,
no duplication. It is the right belt-and-braces regardless, because this
process is also the supervisor for running transfers and a page bug must not
abandon a transfer that is mid-file. But applications should not each have to
invent it, and one that forgets is one page away from an outage.

## 2026-08-31 — CC — money could not be built from a currency code in a variable
- **Type:** missing capability (resolved same day)
- **Severity:** low individually, but it SHAPED an API
- **What:** `{USD}=` is an assignment modifier and needs a **literal** code, so
  a program that learns its currency at runtime cannot construct money at all.
  Writing `fake.amount(seed, i, currency_code, ...)` in `stdlib/fake.bas`, the
  only way to honour the caller's code was an if-chain:

  ```
  if currency_code = "EUR" then
      e {EUR}= text
      return e
  end if
  ' ... one branch per currency
  ```

  which offered **four** currencies out of 178 — the four whoever wrote the
  chain thought of. `money.currency` (added 2026-08-30) could read a code off a
  value; nothing could put one together from a code.
- **Resolved:** `money.of(code, text)`. Same parse path and refusals as the
  modifier, so it is reach rather than a second set of rules. fake.bas's chain
  became one line and gained all 178 currencies, with per-currency exponents —
  JPY comes back with no decimal places and KWD with three, which the hardcoded
  chain had to special-case.
- **Worth noting:** this is the second half of the same gap. A typed value that
  can be constructed only from a literal and inspected only by its own kind is
  reachable from a program but not from *data*, and both halves went unnoticed
  until a library had to accept a currency it did not choose.

## 2026-08-31 — CC — a keyword as a record-literal key did not survive lookup
- **Type:** surprise (worked around)
- **Severity:** low
- **What:** `docs/ai/UNLEARN.md` says a keyword may be a field name both ways
  since rc6 (`{ on: 1 }` constructs and `r.on` reads). Writing a state-to-prefix
  map in `tests/fake_test.bas`, `{ OR: "97", MI: "49", ... }` then `m["OR"]`
  came back `unknown` — `OR` is a keyword, and the literal key did not survive
  the bracket lookup.
- **Workaround:** build the map with bracket assignment, which is the route
  UNLEARN already recommends for non-identifier keys:
  `m = { }` then `m["OR"] = "97"`.
- **DIAGNOSED 2026-08-31**, at Matthew's request. The literal is at fault, not
  the lookup, and the mechanism is exact: `src/parser.y`'s `dot_field_name`
  maps each keyword token to a **canonical lowercase spelling** —
  `| OR { $$ = kw_name("or"); }` and 45 more — so the author's case is
  discarded at parse time. `{ OR: 1 }` stores the key `"or"`.

  Dot access is unaffected in either case (`b.OR` and `b.or` both read it)
  because dot fields are resolved in the LEXER rather than the grammar, so only
  the record-literal form loses case. Matthew's guess — "the lexer reads them as
  keywords before they can be read as identifiers" — is right about the cause
  and one layer off about the location: the lexer does classify them as
  keywords, but it is the grammar that then throws the spelling away.

  **The sharpest consequence** is not the lowercasing but what it produces:
  `{ OR: 1, or: 2 }` yields a record whose `keys()` are `or,or` — a duplicate
  key, silently. (Duplicate keys are general record behaviour, not
  keyword-specific: `{ x: 1, x: 2 }` does the same and the FIRST wins on
  lookup. The keyword defect is that it manufactures the duplicate from two
  spellings the language otherwise treats as distinct.)

  **The inconsistency worth fixing:** whether a field name is case-sensitive
  depends on whether it happens to collide with a keyword. Identifiers are
  case-sensitive; keywords are not; a keyword-as-field-name silently follows
  the keyword rule.

  **Fix options, with costs, none taken yet:**
  1. *Give the 46 keyword tokens a semantic value carrying their source text.*
     Correct and uniform, but every `if`/`then`/`end` in every program would
     then allocate a string the reduction ignores, which bison does not free —
     a leak per keyword token unless each is consumed or destructed.
  2. *Carry (start, length) into the source buffer instead of a copy.* No
     allocation and no leak, but needs a new `%union` member and touches every
     keyword token declaration.
  3. *Record recent keyword tokens with their locations in `gb_parse_ctx` and
     have `dot_field_name` look up by `@1`.* Allocates only in field position.
     Needs a small ring rather than one slot, because the parser has usually
     read the lookahead by the time the rule reduces.
  4. *Rule that a keyword field name is case-insensitive, and say so.* Zero
     code. Defensible — keywords ARE case-insensitive — but it keeps the
     inconsistency and only documents it.

  **RESOLVED the same day, and by none of the four.** Matthew asked whether it
  could be done at the LEXER level. It can, and that is better than any option
  above: emitting `TOKEN_IDENT` hands the parser the ORIGINAL SPAN, which it
  copies verbatim, where every grammar-side fix only ever had the token's
  identity to work from and had to reconstruct the text.

  Two contexts, both exact rather than heuristic. Inside an open `{` -- a depth
  the lexer already tracks, added a week earlier for line continuation -- an
  identifier-shaped word followed by `:` can only be a record key: a brace
  MODIFIER contains no colon and `consider` recognises branches by column.
  After a `.` the word can only be a field. Everywhere else the keyword is
  still a keyword, so `to = 5` remains a parse error, which the suite asserts.

  Both halves were needed. Fixing only the literal left `{ OR: 1, or: 2 }`
  storing two keys while `r.OR` read only the lowercase one -- two keys stored,
  one reachable, which is worse than the original defect.

  No golden moved across 82 suites, which is the evidence that nothing depended
  on the lowercasing. `tests/run_keyword_fields.sh`.

### `automation.assign(key, rate)` returns a record; comparing it to a string is silently false

**Date:** 2026-09-05
**Where:** `examples/automation_lab/13_the_whole_loop.bas`, first draft.

`assign` returns `{ arm, key, why }`. Written as
`if automation.assign(cell, 0.3) = "holdout" then`, the comparison is between a
record and a string, which PLAT-EQ answers **false** rather than raising —
correctly and by design, since equality across kinds answers and only ordering
refuses.

The consequence is specific to this library and bad: nothing is ever held back,
so the run has no counterfactual, so `reasoning.as_evidence` refuses every
outcome (R10), so no calibration is ever produced — and every one of those is
the library behaving correctly. The measured symptom was "0 of 20 held out at a
declared rate of 0.3", which reads exactly like a broken hash. `assign` was
fine; the caller had dropped `.arm`.

**Workaround:** `automation.assign(cell, 0.3).arm = "holdout"`.

**Worth noting:** the same shape caught me twice in one file — a local
`show(label, d)` renamed to `show_case` left two call sites reading `show(...)`,
which then bound to `frame.show` with no warning at all, and that part of the
output simply vanished. A renamed local is a name that was shadowing something,
and the warning that told you so disappears with the rename.

## 2026-09-05 — CC — while: writing the actor tier for `load NAME as ALIAS`
- **Type:** language-surprise
- **Severity:** medium
- **What:** A spawned function cannot see a library loaded inside `program`, and
  the diagnostic for the shape that *does* work says the opposite.

A spawned actor is a fork+exec: the child re-parses the source and runs the
named function directly, never entering the `program` block. So a library the
worker needs must be loaded at the **top level** — and doing that prints

```
warning: this `load` is outside the program block, so it never runs -- move it
inside `program`
```

which is true of the parent and false of the child. Following the advice moves
the load into `program main`, and then the child dies with `undefined variable:
host` on its first qualified call — while the parent, still blocked in
`receive()`, hangs until something kills it. The visible symptom is a hang, and
nothing about it points at the `load`.

The existing note at DOGFOOD line 362 records the other half of this ("a
top-level `load` doesn't carry into the program block"), so between the two
there is no single placement that serves both a program block and a spawned
worker unless the load is written twice.

- **Workaround:** the actor fixture in `tests/run_alias.sh` has no `program`
  block at all — all top level, which is a legitimate program shape and avoids
  the misleading warning entirely. Where a program block is wanted, write the
  `load` in both places.
- **Status: RESOLVED 2026-09-05.** `load` became a declaration, hoisted from the
  top level and from the program block's direct children by one pass
  `eval_program` and `eval_run_actor` now share; the warning is gone. Three
  things made hoisting safe rather than a guess: importing runs no user code
  (`library_import_from_block` handles only USE/FUNCTION/MODIFIER), hoisting is
  idempotent (the second import returns early at the `used_pairs` guard), and it
  is direct-children-only, so `if false then load nosuchlib` still imports
  nothing. **The first version of the new fixture could not have caught its own
  bug**: it used `alias_host` and `alias_dep`, and `alias_host` loads
  `alias_dep`, so the child got the block-position library transitively and
  removing that hoist changed nothing. Two independent libraries now.

## 2026-09-05 — CC — while: checking docs/gbasic_ai_reference_and_primitives.md against the tree
- **Type:** missing-feature
- **Severity:** high
- **What:** `pg` has no array support in either direction, and nothing says so.

The proposal's one load-bearing query is

```basic
rows = pg.query(db, "select id, vector, text, source from chunks where acl && $1", [ctx.groups])
```

and it fails twice. Reading a `text[]` or `float8[]` column raises
`PostgreSQL array result types are not supported` (`src/eval.c:19265`,
`pg_oid_is_array`). Passing `[ctx.groups]` as a parameter routes
`VALUE_ARRAY` through `pg_json_append_value`, so the wire carries
`["staff","lending"]` and the `&&` operator refuses it.

The limitation appeared in no document and no suite. The pg suite is opt-in
(`GBASIC_POSTGRES_TEST=1`) and no database existed on this machine, so the
first version of this entry was written from reading the raise, and its
workaround was *reasoned*. Then a database was provisioned
(`tools/setup_postgres_dev.sh`) and everything below was RUN against
PostgreSQL 17.10 + pgvector 0.7.2. Both failure paths execute as read;
Postgres's own message for the parameter case is `malformed array literal:
"["staff","lending"]"`.

- **Workaround, measured:** store the ACL as `jsonb` and filter with
  `exists (select 1 from jsonb_array_elements_text(acl) a join
  jsonb_array_elements_text($1::jsonb) g on a = g)` — matched exactly the
  right rows. A pgvector `vector` column arrives as the string
  `[0.1,0.2,0.3]`, `decode` reads it, and `encode(v)` with a `::vector` cast
  sends one back — `vec <-> $1::vector order by dist limit 1` found the
  nearest row at distance 0. So the schema a pgvector-backed store would use
  anyway works with the module as it is. **The reasoned version of this
  entry concluded native arrays had to come first; running it reversed
  that.** Native arrays are still the fix for the general case and the gap is
  now documented in reference.md.

- **Status: RESOLVED 2026-09-05**, the same afternoon. Native arrays both
  ways, type-directed by prepare+describe so the jsonb path is untouched.
  `tests/postgres_arrays.bas` -- which had been the negative control for this
  entry and went red the moment arrays landed -- is now the 50-check positive
  suite with Postgres as the oracle. The `jsonb` workaround above still works
  and is still right when the column really is JSON.

**Also found by provisioning the database:** `run_gbasic_site_postgres.sh`
had been RED since PLAT-WARN shipped — `record_post_event` returned a
boolean nobody read, two bare calls tripped the unused-result warning, and
the suite's clean-stderr check failed. Invisible for the same reason as the
array gap: opt-in, no server. Fixed by returning `nothing` (the void
convention the warning exempts). Both opt-in suites are green on this
machine now, for the first time.

## 2026-09-05 — CC — while: measuring an actor pool's per-message cost for the AI proposal review
- **Type:** bug
- **Severity:** high
- **What:** a worker that breaks on `if m = "stop"` exits on the message `0`.

```basic
function worker(parent)
    while true
        m = receive()
        if m = "stop" then break     ' true when m is 0
        send(parent, m * 2)
    end while
end function
```

The loop counter started at 0, the worker took `0 = "stop"` as true, exited,
and the parent hung in `receive()` forever. Mapped:

```
0 = "stop"  -> true      0 = ""     -> true      0 = "abc"  -> true
1 = "abc"   -> false     0 = "0"    -> true      1 = "1"    -> false
1 = "1.0"   -> false     "stop" = 0 -> true      0 != "stop" -> false
0 < "stop"  -> false     1 > "stop" -> true      (ordering ANSWERS)
```

So it is not "numeric strings compare as numbers" — `1 = "1"` is false. It
is the terminal fallthrough of `eval_comparison` (`src/eval.c:30497`):
`value_number_or_zero` returns `0.0` for any kind that is not number or bool,
so a string is 0 and only the number 0 equals it. PLAT-EQ (2026-08-14) found
exactly this shape for arrays and records ("both sides 0 -- and 0 = 0") and
routed compounds away from it; scalars still arrive here. The documented rule
since is *equality answers, ordering refuses*; this answers wrongly and
orders freely.

- **Workaround:** compare on `type()` first — `if type(m) = "string" then break`
  — which is what the pool measurement did. Do not rely on `x = 0` to test a
  value that might be text.
- **Status: RESOLVED 2026-09-05**, the same evening, by the treatment this
  entry asked for. Instrumented, gate run, dependents counted: 1,472
  number-versus-boolean (kept — a real coercion, and now the control that
  catches over-correction) and 28 number-versus-string at two sites, one of
  them already wrong. The fix is the twelfth branch of a chain that had
  eleven — string had no `mixed` branch where every other rich kind does —
  and it moved no golden and no suite. `tests/equality_scalar_test.bas`, 26
  checks, in PLAT-EQ's own suite because it is PLAT-EQ's own defect one level
  over. Three perturbations red: the fix reverted, the fix over-applied to
  number/boolean, and the ordering refusal forgotten.

## 2026-09-05 — CC — while: the same measurement
- **Type:** language-surprise
- **Severity:** low
- **What:** the "function 'join' from library 'frame' has the same name as a
  built-in" NOTE prints once per **process**, so a program that spawns twenty
  workers prints it twenty-one times — every child re-parses and re-registers.
  A web `server` with `workers: 8` prints it eight times. Position is the
  dedup key and every child has the same position; the key needs the process
  too, or the note needs to be parent-only.
- **Workaround:** none needed; noise only. `on warning ignore` silences it.

## 2026-09-06 — CC — `spawn` takes a bare function NAME, so a library cannot spawn its own worker
- **Type:** limitation
- **Severity:** medium
- **What:** `spawn` resolves its identifier as a *function name*, not as an
  expression, so neither of these works:
  - `spawn tools._worker(me, ts)` — parse error, "unexpected QUALIFIED_IDENT,
    expecting IDENT". A library cannot spawn a function it defines.
  - `f = real_worker` then `spawn f(me)` — runtime error, "spawn: no function
    named f". A function value in a variable is not accepted either, even
    though a function value crosses `spawn` fine *as an argument* and is
    callable in the child.
- **Why it matters:** a library that owns a worker protocol cannot own the
  spawning of the workers. `stdlib/tools.bas` wanted `tools.pool(ts, {workers:
  4})` to build its own pool; it cannot.
- **Workaround:** the library exports the worker LOOP and the caller writes a
  three-line entry function in its own program, then hands the handles over:

  ```basic
  function tool_worker(back, ts)     ' must live in the program, not the library
      tools.serve(back, ts)
      return nothing
  end function

  handles = []
  for i = 1 to 4
      append(handles, spawn tool_worker(self(), ts))
  end for
  p = tools.pool(handles)
  ```

  This is not purely a loss — the caller can see how many workers it is
  starting, and the protocol still has one definition — but it is boilerplate
  the language is imposing, and `docs/tools_design.md` §4 has to explain it.
- **What would fix it:** accepting a qualified name, and/or resolving a
  function VALUE, in the spawn entry. The child is exec'd with `--actor ENTRY`,
  so a qualified entry also needs the child to resolve it after its own
  `load` — which it already does, since `register_hoistable_declarations`
  registers imports in an actor child.

## 2026-09-06 — CC — no suite had ever run valgrind over an actor program
- **Type:** process
- **Severity:** low
- **What:** `ensure_root_mailbox` opens a socketpair the root actor owns for
  its whole life, and nothing ever closed it — so every program that called
  `self()` or `spawn` ended with two descriptors open. `--track-fds` reports it
  immediately. It survived because the valgrind tiers of 36 suites never
  pointed at a program that spawns: an untouched
  `examples/spawn_handle_passing_test.bas` reports the same two.
- **Workaround:** none needed; fixed at teardown (`actor_mailbox_shutdown`),
  and `tests/run_inbox.sh` is the first suite to valgrind an actor program.
- **The lesson is about coverage, not the leak.** A tier that exists in 36
  suites still measures nothing about a shape none of them exercises.

## 2026-09-07 — CC — `input()` cannot tell a blank line from end of input
- **Type:** limitation
- **Severity:** low
- **What:** `input()` returns the empty string for both a blank line and EOF,
  and there is no `eof()` or equivalent. Measured: feeding `x\n\ny\n` gives
  `[x]`, `[]`, `[y]`, and feeding one line then closing gives `[x]`, `[]` —
  the second `[]` is indistinguishable from the first.
- **Why it matters:** any line-delimited protocol server written in gBASIC has
  to treat a blank line as end-of-session. `stdlib/mcp.bas`'s stdio transport
  does, and says so.
- **Workaround:** none needed for JSON-RPC, which never sends a blank line, so
  the behaviour is correct for that protocol. A protocol where a blank line is
  meaningful — or one that must survive a stray newline from a sloppy client —
  cannot be written over `input()` at all.
- **What would fix it:** `input()` returning `nothing` at EOF (a breaking
  change), or an `eof()` predicate beside it (additive). The second is the
  smaller move and matches how `try_decode` reports failure as a value rather
  than changing what `decode` returns.
- **RESOLVED 2026-12-05** (docs/compatibility_1_0.md §5.2 question 30,
  Matthew: "yes"): `input()` answers `nothing` at the end of input and `""`
  for a blank line, the breaking change taken before 1.0 rather than an
  `eof()` beside it. `stdlib/mcp.bas` now ends its stdio session at the end of
  input and skips a blank line. Held by `tests/run_core.sh` (input tier) and
  `tests/run_mcp.sh` (a request answered after a blank line).

## 2026-09-07 — CC — a missing record key is `unknown`, so `= ""` does not catch it
- **Type:** language-surprise
- **Severity:** high (this one was an authentication bypass)
- **What:** reading a key a record does not have gives `unknown`, not `nothing`
  and not `""`. So both of these are FALSE for a missing key:
  ```basic
  if req.headers["x-user"] = "" then   ' does NOT fire
  if is_nothing(rec[key]) then         ' does NOT fire
  ```
  Measured: `{a:1}["nope"]` has kind `unknown`; `is_nothing` false,
  `is_unknown` true, `has(r,"nope")` false.
- **Why it matters:** `examples/steward/steward.bas` guarded its identity check
  with `req.headers["x-user"] = ""` and **answered 202 to a request carrying no
  identity at all**, creating a run for nobody. Nothing raised. That is the
  shape of a real authentication bypass, and no unit test in any library
  underneath could have shown it — it only appeared when the layers were
  joined.
- **Workaround:** `has(rec, key)` first, then check the value. `is_unknown`
  also works but says less about intent.
- **Related:** the same family as `find` returning `nothing` on a miss where
  `is_unknown(nothing)` is false. The general rule is that gBASIC has two
  distinct absent-ish values and the predicates are not interchangeable.

## 2026-09-07 — CC — a top-level `watch` registers nothing when a `program` block exists
- **Type:** language-surprise
- **Severity:** medium
- **What:** with a `program` block present, top-level statements do not run —
  which is documented — and `watch` is a statement, not a hoisted declaration.
  So a `watch` written at the top of a file with a `program main(...)` below it
  **never registers**, and nothing is said about it.
- **Why it matters:** `examples/steward/steward.bas` had its `watch(inbox.messages)`
  at top level. Every pool reply went undelivered and every conversation sat in
  `calling_model` forever. The symptom points nowhere near the cause.
- **Workaround:** put the `watch` inside the `program` block.
- **Why it cannot simply be hoisted, unlike `load`:** a watcher FIRES on
  registration, so hoisting it would run its body before anything it reads has
  been assigned — measured: a hoisted `watch` body referring to a top-level
  variable raises `undefined variable`. So this is a real constraint rather
  than an oversight. What is missing is the DIAGNOSTIC: a top-level `watch` in
  a file that has a `program` block is almost certainly a mistake, and the
  interpreter is silent about it.
- **Status: the DIAGNOSTIC SHIPPED the same day (2026-09-07).** A top-level
  statement beside a `program` block now warns once at the first one (`2106`,
  source `dead code`), which covers `watch` and every other statement out
  there. Measured before shipping: of 420 files in this tree with a program
  block, four have a top-level statement and one of those exists to assert this
  behaviour, so it costs almost nothing. The hoisting constraint above stands
  and is why this is a warning rather than a fix.

## 2026-09-07 — CC — `env(name)` returns `unknown` for an unset variable, not ""
- **Type:** language-surprise
- **Severity:** low
- **What:** an unset environment variable reads back as `unknown`, so
  `if env("THING") = "" then` does not fire, and `len(env("THING"))` raises
  rather than answering 0.
- **Why it matters:** it is the same family as the record-key surprise directly
  above, one builtin along, and it was hit in the same session — a fixture
  reading an optional configuration variable took the "it was set" branch with
  `unknown` in its hand. Two distinct absent-ish values, and the obvious
  emptiness check tests for neither.
- **Workaround:** `is_string(env(name))` before using it, or `is_unknown`.
- **Not a bug:** `unknown` is the honest answer — "no such variable" and "set
  to the empty string" are different facts and POSIX lets a program tell them
  apart. What is unfortunate is only that the natural guard silently agrees
  with the wrong one.

## 2026-09-09 — CC — `read(path)` and `write(path, text)` refuse a plain string; only a `{file}` reference will do
- **Type:** language-surprise
- **Severity:** low
- **What:** `read("schema/0001.sql")` raises `read expects a file reference`,
  and so does `write(path, text)`. The path-taking-apart family (`file_name`,
  `join_path`, `extension`) and the listing functions accept a string, so the
  natural reading of the reference — that a string and a reference are
  interchangeable wherever a path is wanted — holds for every neighbour and
  not for the two functions a program calls most.
- **Where hit:** building Nexordia's migration runner (`src/migrate.bas`) and
  three test fixtures in one session; each grew the same four-line helper
  (`fr{file}= path` then `read(fr)`).
- **Workaround:** a `_read_text(path)` / `write_text(path, text)` helper per
  file. Cheap, but it is the same helper in four places.
- **Suggestion:** let `read`, `write` and `append` take a string the way
  `list`, `bytes` and `file_name` already do, or say in the reference's Files
  section that whole-file I/O is the exception and why.
- **Status: FIXED 2026-11-05**, asked for again by Matthew ("gBASIC should
  require as little unnecessary work of the programmer as reasonably
  possible"). Every file function takes a path string now, taken as `{file}`
  would take it, except `append`: it is also the array verb, so a string there
  is refused with a message naming `{file}path` rather than quietly creating a
  file. (`bytes` in the entry above was wrong: it refused a string too.)
  Held by `tests/run_file_path_string.sh`.

## 2026-09-12 — CC — while: testing the new `timer` module
- **Type:** missing-feature
- **Severity:** medium
- **What:** gBASIC has **no sub-second clock a program can read**. `now()` is
  second-resolution and `epoch(now())` returns whole seconds, so
  `a = epoch(now()) : sleep(0.25) : print epoch(now()) - a` prints `0`. A
  program cannot measure how long anything took unless it took at least a
  second, and a test fixture cannot time itself at all.
- **Workaround:** `tests/run_timer.sh` measures from OUTSIDE, with
  `date +%s.%N` around the run, and the fixtures report only what they SAW
  (`DELIVERED n SKIPPED m`). That turned out to be the stronger design — it is
  the standard `run_core.sh` already holds `sleep` to, and an oracle outside
  the interpreter beats one inside it — so this is not urgent. But it is a real
  gap: the new `timer.ticks` event carries `skipped`, which tells a program how
  many intervals it lost, and there is still no way for it to ask how long its
  own handler took.
- **Status: NOT A GAP, ruled 2026-09-12 (Matthew).** Second resolution is a
  DESIGN POSITION, not an oversight: in business data processing seconds are
  all that is relevant, and the programmer experience is meant to stay business
  -oriented rather than technically distracted. Nothing here makes a strong
  enough case against it — by this entry's own admission the workaround is the
  better testing practice, and `skipped` already answers the only question a
  timer handler has. Recorded because the friction was real and the reasoning
  is worth not rediscovering; struck from the open ledger because it is not
  something to act on.

## 2026-09-13 — CC — while: encoding FundReturn's operating mode (research vs production) as executable config in a library
- **Type:** language-surprise
- **Severity:** medium
- **What:** a statement at LIBRARY level — outside any function — is parsed
  and then silently never executed. Measured on 112b290b:
  ```basic
  library st
      mode = "research"          ' accepted; never runs
      print "library-level"      ' accepted; never prints
      function current()
          return mode            ' runtime error: undefined variable: mode
      end function
  end library
  ```
  The `print` produces nothing, a `write` at the same position creates no
  file, and the program exits 0 with no warning; the only symptom is
  `undefined variable` the first time a function reads the name. So a
  library cannot hold a value such as "the current mode" with a default, and
  the shape an application author reaches for first fails at a distance from
  the line that is wrong.
- **Workaround:** `modes.current()` is a constant function returning
  `"research"`, and `switch_to` can only raise or return that constant. For a
  mode that must be impossible to change this is the better design (there is
  nothing to poke), and stdlib's own idiom — every stateful library takes its
  state as an argument and returns the new one — covers the case where state
  is wanted.
- **Suggestion:** refuse a non-declaration statement inside `library … end
  library` at parse time (the way `dim x` is refused with advice), or warn
  that library bodies hold only functions, modifiers and `load`.

## 2026-09-13 — CC — while: persisting a FundReturn study case whose fields include timestamps
- **Type:** language-surprise
- **Severity:** low
- **What:** a record holding a `datetime` (`created_at: now("UTC")`) cannot be
  written with `persist.write_atomic`: `json_encode`/`encode` refuse the value,
  as UNLEARN documents ("display is total, encoding is not"). So a record
  that prints fine is unpersistable, and the refusal surfaces at the write,
  not where the datetime was put in.
- **Workaround:** the case stores timestamps as text (`string(now("UTC"))`)
  and the clock is INJECTED as a string argument to `create`/`transition`,
  which also makes the goldens deterministic. Date arithmetic will parse the
  text back with `{datetime}=` at the point of use. Not a bug — logged
  because a record type meant to be persisted must be designed around it
  from the first field, and the cookbook's persist entry does not say so.

## 2026-09-13 — CC — while: moving examples/gbasic_site onto the declarative `server` block
- **Type:** missing-capability
- **Severity:** medium
- **What:** a `server` block application has **no in-language soft stop**. The
  documented one is `server.draining = true`, and the runtime finds the server
  record by scanning the **top-level globals** for a value whose record id
  matches (`webserver_find_record` in `src/eval.c`). A handler is a function
  with no closures, so it cannot reach a top-level variable at all; the only
  state it can reach is a field of a program global, and a record NESTED in one
  is invisible to that scan. Measured:
  ```basic
  server app( port: 0 )
      get "/shutdown"( req )
          G.h.draining = true        ' accepted; does nothing
          return { body: "bye" }
      end get
  end server
  program main( args )
      G = { h: nothing }
      G.h = web.serve(app)
      print "PORT " + string(G.h.port)
  end program
  ```
  The response is sent, nothing is raised, and the server runs forever. The
  assignment writes a field of a copy, which is correct value semantics — the
  surprise is that the documented mechanism is unreachable from the one place
  an application would use it, and that it fails silently rather than saying so.
- **Workaround:** `SIGTERM`, which works exactly as documented: the `on drain`
  hook runs and the process exits itself with code 0. For this site that is the
  better design anyway — an unauthenticated HTTP kill switch is not something to
  ship in an example — so both entry points dropped their `/shutdown` route and
  the runners send the signal and assert hook, exit code and clean stderr.
- **Suggestion:** either let `serve` register the live record for the drain
  scan under a name a handler's `G.<field>` can reach, or give `web` an explicit
  `web.drain(h)` (or a `{ drain: true }` response field) so an application has
  a call to make. Failing both, warn when a `draining` field is set on a record
  the scan cannot see — the silence is the expensive part.

## 2026-09-13 — CC — while: hashing and sizing downloaded PDFs for a FundReturn source manifest
- **Type:** doc-gap
- **Severity:** medium
- **What:** `docs/ai/UNLEARN.md` (Strings) says "Strings are binary-safe and length-counts-bytes", but `len` counts CODEPOINTS, including on binary data read from a file. For a 388,299-byte PDF, `f{file}= p` then `len(read(f))` gives 377,095, while `bytes(f)` gives 388,299 and `sha256(read(f))` matches `sha256sum`, so the content is intact and only the length is off. `len("\u{E9}")` is 1. The reference's byte-oriented section (`byte_count`) is correct. Only the UNLEARN line is wrong, and it is the line an agent reads first. A manifest recorded the wrong byte size and nothing raised.
- **Workaround:** `bytes(f)` for a file's size (`byte_count(s)` for a string). The UNLEARN line should say that `len` counts codepoints and point at `byte_count`.

## 2026-09-14 — CC — while: embedding PNG and JPEG data in gpdf
- **RESOLVED the same day.** `byte_slice(s, at [, count])`, `byte_find(s,
  needle [, from])` and `to_bytes(s)` shipped (`tests/run_byte_family.sh`).
  Measuring the gap turned up a second and worse one, recorded below: the two
  families did not compose, so a reader that located a marker with `find` and
  read it with `byte_at` got the wrong bytes SILENTLY. gpdf's PNG reader went
  from 0.599s to 0.025s on a letterhead with a 183KB logo, with byte-identical
  output.
- **Type:** missing-capability
- **Severity:** low
- **What:** there is **no byte-oriented slice**. `byte_at(s, i)` and
  `byte_count(s)` exist, and `len`/`left`/`mid`/`right` are all
  CODEPOINT-oriented, so taking "the first 8 bytes" of binary data — a PNG
  signature, a chunk body, a JPEG segment — has no direct spelling. Measured:
  `left(raw, 8)` on a PNG returns 8 CODEPOINTS, which for `\x89PNG\r\n\x1a\n`
  is a different number of bytes, and the file is then misidentified.
- **Workaround:** a private helper that loops `byte_at` and reassembles with
  `from_bytes([b])` one byte at a time:
  ```basic
  function _bytes_at(s, at, n)
      out = ""
      i = 0
      while i < n
          out = out + from_bytes([ byte_at(s, at + i) ])
          i = i + 1
      end while
      return out
  end function
  ```
  Correct, and O(n²) in the slice length because each `+` copies — which for a
  180KB PNG chunk is the difference between instant and noticeable. Acceptable
  here only because image chunks are read once per document.
- **Suggestion:** `byte_slice(s, at, count)` (or a `{bytes}` modifier on `mid`)
  returning a counted byte string. It is the natural companion to `byte_at`
  and `byte_count`, both of which already exist, and it removes the one place
  a binary-format reader has to choose between correctness and speed.

## 2026-09-14 — CC — while: building the byte-oriented family
- **Type:** language-surprise
- **Severity:** medium
- **RESOLVED the same day** by `byte_find`, and recorded because the *shape*
  of it is worth not rediscovering.
- **What:** the byte-oriented builtins and the codepoint-oriented ones **did
  not compose**, and nothing said so. `find` answers a CODEPOINT index;
  `byte_at` takes a BYTE index. For any string holding a character above
  ASCII those are different numbers, so the natural way to read a binary
  format — locate a marker, then read from it — silently returns the wrong
  bytes. Measured:
  ```basic
  s = "é" + "MARK"
  find(s, "MARK")                   ' 1
  byte_at(s, find(s, "MARK"))       ' 169 -- the tail of the é, not "M"
  ```
  Nothing raises. The bytes are real bytes, the program continues, and a PNG
  chunk or a JPEG marker is read from one byte inside where it starts.
- **Workaround:** none was needed once `byte_find` existed; before that, the
  only safe way was to avoid `find` entirely on binary data and walk with
  `byte_at`, which is what gpdf's JPEG marker scan does.
- **Suggestion (done):** the byte family needs its own search, not a shared
  one. The general lesson is that two index spaces over the same value want
  *paired* operations — a search that answers in the units the readers take —
  and that shipping half a family invites exactly this.

## 2026-09-15 — CC — while: building the finio camt.053 and OFX adapters
- **Type:** missing-feature
- **Severity:** medium
- **What:** `xml.parse` builds a node carrying `name`, `qname`, `ns`, `attrs`
  and `children` and **no position at all**, so a value interpreted out of an
  XML document cannot say where in that document it came from. The streaming
  reader reports a LINE and not a byte offset.

  That is Axiom 2's problem in `finio`: an interpreted value is supposed to be
  traceable to its source. `finio_camt`'s locations are a path and an
  occurrence with no byte range, which is why `finio.location`'s `xml` kind has
  `byte_offset` and `byte_length` as OPTIONAL fields — an adapter that has one
  says so, and one that does not is not made to invent it. That was the right
  shape to give the model and it exists because of this gap.

  A week later `finio_ofx` hit the same wall from the other side. OFX 1.x is
  SGML-like and not well-formed XML, so the obvious route is to insert the
  missing closing tags and hand the result to `xml.parse` — which more than one
  public tool does. It is refused in `finio_ofx` precisely because the
  locations would then point into text the bank never sent, and a byte offset
  into a document the library invented is not provenance.
- **Workaround:** `finio_camt` reports path-plus-occurrence and documents the
  absent byte range. `finio_ofx` carries its own ~60-line tag scanner over the
  original bytes, which is not reusable as written (its "text present means
  leaf" rule is true for OFX and false for SGML and HTML generally).
- **Suggestion:** expose what libxml2 already tracks — `xmlGetLineNo(node)` on
  a parsed node, and `xmlTextReaderByteConsumed()` on the reader — so an
  `xml.parse` node can carry at least a line and the reader a byte offset. This
  is a module change, not a new capability.

  **And explicitly NOT an SGML library**, which was the first instinct when the
  OFX work exposed this. What OFX 1.x needs from SGML is one feature, OMITTAG,
  and whether an end tag may be omitted depends on the content model declared
  in the DTD — so a real implementation needs DTD parsing, entity declarations,
  marked sections and the SGML declaration, and a library named `sgml` that
  shipped OMITTAG alone would overclaim a standard in the direction that
  mis-parses real input silently rather than refusing it. The population that
  would call one is also small: nothing in the finio format registry's queue is
  SGML (FIX is tag=value, X12 and EDIFACT are segment-delimited, MT940 is
  `:20:` style, pain.001 and camt are XML), and legacy HTML is already served
  by `xml.parse_html`.


## 2026-09-18 — CC — while: planning the 14 chapters of *gBASIC Volume 1: Learning Programming*

Four sessions planned Volume 1 chapter by chapter, verifying every feature
claim by RUNNING 0.1.0 rather than by reading. That is an unusual angle on the
language — a beginner's path through it, in order, with nothing skipped — and
it found things ordinary use does not, because a book cannot route around a
surprise the way a program can. Plans and the full list live in
`~/development/gbasic-books/docs/volume-1/README.md`.

- **Type:** bug | language-surprise | doc-gap
- **Severity:** high (the first), medium, low

### 1. `if unknown then` raises, continues into the `else`, exits 1, and is not catchable (bug, high)

```basic
x = unknown
on error goto next
if x then
  print("yes")
else
  print("no")        ' <- this RUNS, after the raise
end if
```

The truthiness switch raises and then returns 0, so the `else` branch is taken
*after* the error was reported, the process exits 1, and `on error goto next`
does not intercept it. Verified twice, independently.

It is documented nowhere: not `tutorial.md`, not `reference.md`, not
`UNLEARN.md`. It also looks like exactly the silent-trap class
`warning_model_design.md` says has been systematically eliminated — an error
that is announced and then stepped over — so the shape may not be intended.

**Cost:** Chapter 7 of the book teaches `nothing` and `unknown` through the
game ("I'm not sure" *is* `unknown`), and its opening program's printed output
depends on what happens after the raise. The chapter cannot be written until
this is specified, and it is written around `is_unknown` regardless.

**Workaround:** guard with `is_unknown`/`is_nothing` (or `default(v, f)`)
before any truthiness test. What the book does; what the language should
probably make unnecessary.

- **Status: RESOLVED 2026-09-19** (`71e7b03`). The shape was NOT intended: it
  is exactly the silent-trap class, and the report was right to say so. A
  condition that cannot be judged now RAISES AND STOPS, and is CATCHABLE.
  The cause was one signature: `value_truthy` returned 0 both for "false" and
  for "I refused", and the six refusing kinds had no way to say which. It takes
  an out-parameter now, so the compiler found the two call sites that had never
  checked. The `else` branch no longer runs after the raise.
  Asserted in `tests/run_silent_traps.sh` (three cases: it stops, it is
  catchable, and the CONTROL that an ordinary false condition still takes its
  `else` — without which "it stops" is satisfied by a build where no `if` works).

### 2. `not` binds tighter than `=` (language-surprise, medium)

`not a = b` evaluates `(not a) = b` and prints `false`. No error, no warning.
`reference.md` lists the operators but gives **no precedence table**, so a
reader has nothing to check against, and `UNLEARN.md` does not mention it.

**Cost:** a beginner chapter on conditions has to teach around a construct
that reads like English and answers wrongly.

**Suggestion:** write the precedence table into `reference.md`, and consider a
warning for `not <expr> = <expr>` — the pattern has no sensible intended
meaning in the form people write it.

- **Status: RESOLVED 2026-09-19** (`3335495`), and **this entry's own second
  claim was wrong**: `reference.md` DID have a precedence table (line 699) and
  it was ACCURATE. So this was never doc-rot — the documentation correctly
  described the behaviour that was itself the surprise, and a reader who must
  consult a precedence table to learn that the obvious reading is wrong has
  already been caught. Fixed in the grammar instead: `not` now sits between
  comparison and `and`, where every BASIC in the family puts it. One new level,
  ZERO bison conflicts. MEASURED FIRST: 3,760 uses of `not` in the tree, ZERO
  of them `not X = Y` in code position — nothing depended on the old reading,
  which is why it survived, since the shape that exposes it is the shape people
  wrote once, got a wrong answer from, and rearranged. The suggested warning is
  therefore unnecessary. Consequence, asserted: `- not x` is now a parse error.
  `tests/run_precedence.sh`, whose CONTROLS outnumber the positive case because
  moving one level is only safe if every other stayed put.

### 3. Two smaller ones (low)

- **`round(x)` with one argument raises**; two arguments are required. Common
  in other BASICs, and the first thing a reader tries.
- **`--add-loads` did not add `load sqlite`** to a program that used the
  module. It may handle only `.bas` libraries and not native modules. Not
  chased down; noted so it is not described as a fix-my-loads button.

- **Both RESOLVED 2026-09-19**, and the second was sharper than reported.
  `round(x)` now takes one argument, places defaulting to 0 — the refusal was
  never a decision about rounding, since `floor`, `ceil`, `abs` and `sqrt` all
  take one argument beside it, and nothing chose to make the commonest call of
  the family the one that fails. Three-argument and zero-argument calls are
  still refused, with the message rewritten to name the optional second
  argument (`expects two arguments` would now be false).
  `--add-loads` was NOT "only .bas libraries": MEASURED, it added **nothing at
  all** — not for `sqlite.open`, and not for `stats.zscore` either. It only ever
  looked at UNQUALIFIED calls, and THE LANGUAGE MOVED UNDERNEATH IT: the scope
  rules (`554e22e`) made a call into another library qualified BY REQUIREMENT,
  so the shape the tool understood is the shape a correct program can no longer
  contain, and the shape every correct program does contain was invisible. It
  did not fail — it returned the source unchanged, which reads exactly like
  "you already have every load you need". A tool that is silently a no-op is
  worse than one that is missing, and that is the general lesson worth keeping:
  a language change can retire a tool's entire input without touching a line of
  it.
  `tests/run_add_loads.sh`, whose CONTROLS outnumber its positive cases because
  the risk in teaching a tool to suggest `load X` is that it suggests one for
  everything. Four perturbations proven red — and one of them, the alias, was
  caught by NO check in the first draft: both `lacks "load st"` assertions
  passed on the broken tool, because an unrecorded alias falls through to the
  unresolved path, which also adds nothing. What actually changes is that a
  file which is already correct is told its library does not exist, so the
  tier asserts stderr is SILENT. My recurring weakness, once more: the
  assertion that passes on the broken implementation.

  AND THE GATE CAUGHT ME WRITING A FUNCTION THAT DOES NOT EXIST.
  `run_stdlib_docs.sh` went red on the very documentation added here: I used
  `stats.mean(...)` as the example of a qualified call, and `mean` is a
  BUILTIN, not a stats function — `stats.mean([1,2,3])` raises
  `invalid function call`. The tripwire is "no documentation for a function
  that was removed", and it reads every `library.function(` written in the
  reference; it has now also caught one that was never there. Worth recording
  because the example ran perfectly well through `--add-loads`: the tool trusts
  the qualifier for the LIBRARY and does not check the function, which is the
  right behaviour (a missing function has its own diagnostic, and a library may
  provide a name through a dotted-def the scanner does not model) but means my
  own fixture could not have told me.

### 4. Doc gaps found by reading as a reader (doc-gap, medium)

Each verified against the binary:

1. **`reference.md`'s `try_decode` section still says "gBASIC has no way to
   catch a raise."** Contradicted by the Errors section of the same file, and
   disproved by running `on error goto next`. Two chapters depend on catching.
2. **`reference.md` says records are reached by reference.** True of a record
   reached by name from an enclosing scope; a record **parameter** is a copy.
   As written it will mislead.
3. **`reference.md` gives two answers for `file_type` on a missing path** —
   `"missing"` in one place, `unknown` in another. The binary says `unknown`.
4. **`UNLEARN.md` contradicts `reference.md` on quoted record-literal keys.**
   The quoted form works.
5. **Script-mode ordering — "define before you call" — is real but stated
   nowhere.** In a `program` block, functions hoist; in script mode they do
   not. Verified by running.
6. **`docs/README.md` has no row for `gpdf`**, and `reference.md`'s gpdf
   section lists `gpdf.image`, `gpdf.svg` and `gpdf.table` while its own
   opening text calls those later phases.
7. **`docs/README.md`'s datetime row is stale in the safe direction** — it
   calls timezones and business-hours arithmetic deferred, but
   `datetime_design.md` §9 and `stdlib/dates.bas` show both shipped
   2026-08-18 (`add_business_hours`, `business_hours_between`,
   `is_business_time`).
8. **`docs/ai/COOKBOOK.md` has no LLM entry at all** — no `llm`, no
   `ask_json`. `examples/llm_ask_json_test.bas` would fit its
   references-code-never-contains-it rule.
9. **`llm.local`'s documented base URL looks wrong.** `llm_design.md` and
   `examples/llm/smoke_ask.bas` both write `http://localhost:11434/v1`, but
   `_endpoint` in `stdlib/llm.bas` appends `/v1/chat/completions`, which would
   produce a doubled `/v1`. Not tested against a real Ollama.

- **Workaround:** the book states what it verified by running and cites the
  design documents rather than the stale passages; each gap above is quoted in
  the relevant chapter plan's Risks section so it cannot be silently inherited.

- **Status: RESOLVED 2026-09-19**, all nine re-measured against the binary
  before being changed, and two of them were not what the report said.

  1. Rewritten. `try_decode`'s value is not that a raise cannot be caught — it
     is that `decode` tells you only *that* the JSON is bad while `try_decode`
     tells you **where**, which is what a program reporting on a file it did
     not write actually needs.
  2. Rewritten, and the distinction is now stated as being about the **name**:
     a record reached by name from an enclosing scope persists, a record passed
     as an **argument** is a copy. MEASURED — `function bump(r)` assigning
     `r.count` leaves the caller's record at 0.
  3. Fixed: the binary answers `unknown`, and the `"missing"` spelling appeared
     nowhere else. (The other of the two passages was already right.)
  4. **NOT PRESENT.** The word "quoted" does not appear anywhere in `docs/ai/`,
     so either it was fixed earlier or the contradiction was elsewhere.
     Recorded rather than invented — quoted record keys do work.
  5. Written down, in the hoisting section where the `program`-block rule
     already lives, with the script-mode failure shown. Its diagnostic is
     `invalid function call: sq`, which names the call and not the ordering, so
     the paragraph says to check for a declaration below the call in a file
     with no `program` block. A better message would be a code change and is
     left alone.
  6. **HALF STALE.** `gpdf` IS in `docs/project_state.md`'s roster (and
     `docs/README.md` is a DESIGN-document index, which gpdf has none of, so
     the absence there was correct). The real defect was the second half: the
     reference's own opening text called images, tables and charts "later
     phases" while its API table three paragraphs down listed all three —
     and `stdlib/gpdf.bas` has `table`, `image` and `svg`. Fixed.
  7. Fixed in BOTH places, and the source was `datetime_design.md`'s own
     STATUS LINE, which listed the §9 deferrals as remaining while §9 itself
     said each was IMPLEMENTED 2026-08-18. `docs/README.md` had copied it.
     Timezones, business-hours arithmetic and observed holidays all shipped.
  8. Added: an `llm` entry and a `tools` entry, both pointing at wired files.
  9. **CONFIRMED AND FIXED IN THREE PLACES.** `base_url` is an ORIGIN — it is
     `https://api.openai.com` for `openai()` and `https://api.anthropic.com`
     for `anthropic()`, and `_endpoint` appends `/v1/chat/completions` — so the
     documented `http://localhost:11434/v1` really would produce `/v1/v1/...`.
     Corrected in `llm_design.md`, in `examples/llm/smoke_ask.bas`, and with a
     comment on `local()` itself so the next reader of the code sees the rule
     rather than rediscovering it from a 404.

### What this says about the exercise

The book needs something the repository does not have: **a machine-readable
description of the language.** `reference.md` is 7,500 lines of prose, so
Volume 1's condensed reference appendix has to be extracted from it with
fragile rules and an anchor gate. A generated inventory of builtins and their
signatures would replace all of that, and would also give the docs gate
something to check status claims against.


## 2026-09-19 — CC — while: replanning Chapter 1 of *Learning Programming* against the new prompt

The REPL shipped this morning, so Chapter 1 was replanned around it — the
chapter now opens at the prompt and reaches for a file only when the program
outgrows one line at a time. Driving it as a beginner would, through a pty,
turned up three things.

- **Type:** bug | language-surprise
- **Severity:** medium (the first), low

### 1. `? x = 5` prints nothing at all

```
> x = 5
> ? x = 5
> (x = 5)
true
```

No answer, no diagnostic, no error. The parenthesised form answers correctly,
so the expression is fine; `?` with a comparison is swallowed — presumably
read as an assignment rather than a question. This is the worst shape a prompt
can have: the reader asked something and the machine said nothing, which
teaches them that they typed something meaningless when they did not.

**Cost:** Chapter 3 teaches comparisons, and `?` is the natural way to try one
at the prompt (`? age > 12`). The chapter cannot use it until this answers.

- **Status: RESOLVED 2026-09-19**, and **the report understated it**. The
  silence was the symptom; the damage was a WRITE. `x = 5` is a perfectly good
  assignment, so the ordinary path took it, acted, and answered nothing — the
  reader asked whether x was 5 and the prompt MADE it 5. The assignment is not
  recorded either (a question never is), so the session and the resident
  program then disagree and `run` rebuilds a different x.
  `?` DECLARES the line a question, so the question reading is now tried FIRST
  rather than as a fallback, and falls through to the statement reading only
  when the text has no expression form — `? print "hi"` still prints, so `?`
  never costs a line that would otherwise have worked. Two perturbations proven
  red in `tests/run_repl.sh`, each caught by the check written for it; the
  load-bearing one reads x back, because "it answered false" is satisfied by a
  prompt that answers AND assigns.

### 2. `recover` restores the program as ONE numbered entry

After a killed session, `recover` brings the program back — but `list` shows
it as a single entry, so `delete 1` deletes the lot. A beginner who recovers
and then removes one line loses everything they recovered, with no warning.

### 3. A typo at the prompt loses its position

`prnit("hi")` reports `<prompt>:0:0`; the same typo in a file reports
`file:1:1`. Chapter 1 makes "break it on purpose, read the error" its second
beat, and column 0 of line 0 is the one part of that message a reader cannot
learn to use.

- **Status: PARTLY RESOLVED 2026-09-19** (`27dd275`), and the remainder is
  recorded rather than fixed. The ECHO path — a chunk that parses as one
  expression statement — now stamps its position and agrees with a file. THE
  WRAP PATH STILL DOES NOT: a question with no statement reading is run by
  wrapping it as `print (\n<text>\n)`, which puts the author's text on line 2
  of a buffer they typed one line of. MEASURED: `age > 12` at the prompt
  reports `<prompt>:2:5` where the same expression in a file reports `1:12` —
  the COLUMN is exact (both name the `>`), only the LINE is +1, and it is a
  line that does not exist.
  Not fixed here because there is no cheap correct wrapper: the leading newline
  is what keeps the column exact and lets a trailing comment stay a comment,
  and every shorter opener (`print (` on the same line, a bare `(...)`, which
  is not a legal statement at all) trades the wrong line for a wrong column.
  **RESOLVED 2026-09-19**, by exactly that: `gb_parse_at(source, path,
  first_line, out, diags)`, with `gb_parse` a one-line wrapper passing 1 — so
  none of the eleven existing callers changed. The prompt parses its wrapper at
  origin 0, which numbers the opener line 0 and hands the author's text back
  line 1.

  TWO THINGS THE MEASUREMENT CHANGED. (1) The column was NOT exact after all,
  as this entry claimed: `?` was STRIPPED rather than blanked, shifting every
  column one to the left — true for the `?` form only, which is why the bare
  form looked fine. It is blanked now, so the parser sees text the same width
  as what was typed, and indenting the `?` moves the column with it. (2) THE
  FIRST FIX MOVED THE DEFECT INSTEAD OF REMOVING IT: most runtime errors report
  the ENCLOSING STATEMENT's position, and the wrapper's `print` is that
  statement — so `? age` went from `<prompt>:2:5` to `<prompt>:0:1`, the same
  line-that-does-not-exist shape in a new place. MEASURED across eight error
  shapes, seven of eight named line 0; only `1/0` read correctly, because a
  binary operator carries its own position. The synthetic statement is located
  at its own expression now.

  That second one is the lesson: I verified the fix on `age > 12`, which is a
  binary operator, and it was the ONE shape that could not show the defect.
  A single example is not a measurement.

  Five perturbations proven red across `tests/run_repl.sh` and the new
  `tests/frontend/test_parse_at.c` — and one of my own assertions could not
  bite: the column checks all sat on a line-3 diagnostic, and the lexer resets
  the column at every newline, so a perturbation shifting the starting column
  left them all green. They test a FIRST-LINE error now.

  NOT CLAIMED: for an error a file blames on the whole statement, the prompt is
  now MORE precise than a file (it names the failing construct where a file
  says column 1). That is a deliberate difference, asserted as one; the coarser
  file behaviour is pre-existing and untouched.

### Smaller, for the reference

- `save PATH` unquoted is a parse error; the quoted form is required.
- `save` is silent on success. Worth one line in the reference, since a
  beginner will wonder whether it worked.

- **Both RESOLVED 2026-09-19** (`27dd275`): `save` answers
  `saved 6 lines to greeter.bas`, and the reference documents the quoted form.

**Workaround in the book:** Chapter 3 uses the parenthesised form or a full
`print`; Chapter 1 says `save "name.bas"` with the quotes from the first
sighting, and notes that silence means success.

**What the prompt got right**, since a friction log should say so: `save`
writes exactly what was typed and the file runs unchanged under `gbasic FILE`,
which is what lets Chapter 1 move from prompt to file without the reader
learning anything new. Ctrl-C on a runaway `while true` ends the line and keeps
the session, with the counter still holding how far it got — a beginner's first
infinite loop is now a lesson rather than a lost program.


## 2026-09-20 — CC — while: reviewing gBASIC Studio's appearance

Studio was launched and screenshotted so its look could be assessed rather than
guessed at. The visual problems are almost all Studio's own (no margins are set
anywhere, no type scale, state carried entirely as text), but one is the
language's, and it is the one that blocks the cheapest fix.

- **Type:** missing-feature
- **Severity:** medium

### `gi` reaches namespace functions but not class statics

```basic
gi.invoke("Gtk.init")                                   ' works
gi.invoke("Gdk.Display.get_default")                    ' unknown function
gi.invoke("Gtk.StyleContext.add_provider_for_display", d, p, 800)
                                                        ' unknown function
```

The GI namespace has both shapes — a function on the namespace, and a static
method on a class — and the bridge resolves only the first. Anything spelled
`Namespace.Class.method` with no instance is out of reach, which is a large
slice of GTK: display and monitor lookup, `StyleContext.add_provider_for_display`,
the various `*.new_*` alternate constructors, and `GLib`/`Gio` statics.

**Cost, concretely.** GTK 4 styles an application by installing ONE
`GtkCssProvider` for the display; every widget then matches against it. Studio
cannot do that, so `lib/studio_shell.bas:925-938` installs a provider **per
widget**, on sixteen widgets chosen by hand, and its entire stylesheet is the
two teaching outlines in `lib/studio_teaching.bas:176-188`. A type scale, state
colours, panel headers and a dark-mode palette all want the display-wide form;
done per widget they need a provider attached to every widget an application
builds, which is the sort of thing that is fine until someone adds a widget and
forgets.

**Workaround:** funnel widget creation through helpers that attach the shared
provider (Studio already funnels through `_left`/`_wrapped`/`_mono`/`gtk.button`,
so this is mechanical) — and accept that a widget built any other way is
unstyled.

**Suggestion:** resolve `Namespace.Class.method` as a static invocation when the
name has three parts and the middle one is a type. The instance path
(`obj.method(...)`) already works, so this is the same lookup with the receiver
supplied from the name rather than the value.


## 2026-09-20 — CC — while: fixing gBASIC Studio's suite against the current interpreter

Studio's `sessions_signal` and `results_signal` cases assert that a child killed
by SIGTERM comes back `exit_code=-1 signal=15`. They were reported as failing
with `exit_code=143 signal=0`, so the reporting path was measured rather than
rebaselined — and the ordinary path is fine. The hole is elsewhere, and it is
wider than the case that raised it.

- **Type:** bug
- **Severity:** medium

### A process that has ever taken a `lock` stops dying by signal

```basic
function kill_after(script)
    h = process.start({ command: env("GB"), args: [script] })
    sleep(0.5)
    s = process.stop(h, { force_after: 5 })
    process.release(h)
    return s
end function
```

Three children, each a gBASIC interpreter running a `while true` sleep loop,
each sent SIGTERM by `process.stop`. The only difference is what they did first:

```
no lock:                  exit_code=-1  signal=15
holding a lock:           exit_code=143 signal=0
lock long since released: exit_code=143 signal=0
```

`docs/reference.md` (§ process result record) promises `exit_code` is "`-1` if
it was terminated by a signal" and `signal` is "the terminating signal number,
or `0` if none". gBASIC's own goldens assert exactly that —
`tests/native_platform/plat_proc_stop.out` says `signal=15`, `exit_code=-1`, and
`plat_stream_signal.out` says `signal=15`. The first line above is that promise
being kept. The other two break it, and break it *silently*: nothing in the
record says a signal was involved, so a supervisor cannot distinguish "SIGTERM
killed it" from "the program chose to exit 143". 143 is the shell's way of
*displaying* a SIGTERM death; it is not a value a process should exit with,
because a real exit status and a rendered one then occupy the same field.

**Cause.** `src/eval.c:4846` — `lock_cleanup_on_signal` closes the lock fds and
calls `_exit(128 + signal_number)`. It is installed by `lock_install_cleanup`
(`src/eval.c:4861`) for SIGINT, SIGTERM and SIGHUP the first time the process
takes a lock. `lock_cleanup_registered` means it is never removed, which is why
the third line above is the same as the second: the lock is long gone and the
process still exits 143. So this is not "while holding a lock" — it is "ever
touched `with lock`", for the rest of the process's life.

**The fix is the POSIX idiom, not a different number.** Clean up, restore the
default disposition, and re-raise, so the process really does die of the signal
and `waitpid` reports `WIFSIGNALED`:

```c
signal(signal_number, SIG_DFL);
raise(signal_number);
```

Picking `-1` in the parent instead would be worse — it would invent a signal
death the kernel never reported.

**Why it matters here.** Studio ends a run by signalling the child interpreter,
and `lib/studio_ui.bas:1717` decides what to tell the user on `signal != 0`: a
run it stopped reads "killed by signal 15". Any section that takes a file lock —
which is the idiom gBASIC documents for coordinating writers — reports "exit
143" instead, i.e. Studio tells the user their program failed with a strange
status when in fact Studio killed it. The same reasoning applies to anything
supervising gBASIC children, `process.poll`'s `success` included.

**Workaround:** none in Studio, and none available to a gBASIC program: the
information is destroyed in the child before the parent can read it. A
supervisor that must be sure would have to treat 143 as ambiguous, which is the
distinction this field exists to make. Studio's goldens are therefore left
asserting `-1`/`15` — the documented, and for a lock-free child the actual,
behaviour — rather than being rebaselined onto the defect.

## 2026-09-22 — CC — while: making gBASIC Studio show the full text of a run error
- **Type:** doc-gap
- **Severity:** low
- **What:** The shadowing warning points at the SHADOWED definition, not at the
  shadowing one. `app/studio.bas` defined a top-level `tool_call` and also loads
  `llm`, which exports `llm.tool_call`; the interpreter correctly warned, but
  worded and located it as

  ```
  warning: local function 'tool_call' shadows 'tool_call' from library 'llm';
    unqualified calls use the local, and 'llm.tool_call' reaches the library one
    at ../gbasic/stdlib/llm.bas:408:5
  ```

  The only file:line in the message is `stdlib/llm.bas:408`, which is the
  library's own definition and the one place that is *not* at fault. Read
  literally it says llm.bas shadows itself, and `load "llm"` alone reproduces
  nothing — so the first hour went into the stdlib. The offending definition
  (`app/studio.bas:428`) is not named at all. A shadowing diagnostic wants the
  shadowing site's position; the shadowed one is the supporting detail.
- **Effect it had:** the warning goes to stderr on EVERY launch, and Studio's
  goldens capture `2>&1`, so eleven cases failed on a line nobody had written
  and `tests/run_studio.sh` stopped at case 1.
- **Workaround:** none needed once located — Studio's wrapper is renamed to
  `dispatch_tool` and the warning is gone. The diagnostic was right; only its
  position was unhelpful.
- **RESOLVED 2026-12-02** (the pre-1.0 sweep): the warning is at the LOCAL
  definition, in the program's file, and names the library's place in its
  text: `... from library 'llm' (../gbasic/stdlib/llm.bas:408); ... at
  app/studio.bas:428:1 [2102]`. Held by run_warning_model's
  local_shadows_library tier.

## 2026-09-22 — CC — while: drafting Volume 1 Chapter 2 ("Remembering Things") against 0.2.2
- **Type:** language-surprise
- **Severity:** medium
- **What:** A string literal may run across several lines — `tutorial.md`
  "Variables" says so, and in a file it is true:

  ```basic
  rules = "Think of an animal, and I will try to guess what it is.
  I am not very good at this yet."
  ```

  At the prompt the same thing is impossible. The reader gets one error per
  physical line and no value:

  ```
  > m = "line one
  runtime error at <prompt>:1:5: unterminated string
  > line two"
  runtime error at <prompt>:1:9: unterminated string
  ```

  The prompt does have a continuation and does use it — an unclosed bracket
  puts up `...` and waits:

  ```
  > print("hello"
  ... )
  hello
  ```

  So this is not "the prompt is line-oriented". It is line-oriented for one
  token and not the other. The lexer reaches end-of-input inside a string and
  raises where the parser, one token later, would have asked for more input.
- **Why it matters beyond one page:** the prompt's whole argument is that a
  beginner can try a line before committing it to a file, and the book is built
  on that argument. This is the first construct where the bench and the file
  disagree, and it disagrees silently in the direction that makes the reader
  think they typed it wrong. It also makes the book's own Chapter 1 callout
  wrong — that page tells the reader `...` means "an opening quote or an
  opening bracket with no partner", which was written against the parser's
  behaviour rather than the lexer's.
- **Workaround:** Chapter 2 teaches multi-line strings in the file only and
  spends a callout saying the prompt will not take one. The chapter's game
  program uses one; nothing at the bench does.

- **Also observed, and good news:** ledger item 16's first half is FIXED in
  0.2.2. `round(2.5)` now answers `3` rather than raising `round expects two
  arguments`; `round(x, n)` is unchanged. The Chapter 2 plan had a pitfall
  paragraph built on the old behaviour and it has been removed. Item 16's
  `--add-loads` half was not retested.

- **A third thing, low and possibly deliberate:** the message for a refused
  arithmetic operation is 85 columns wide —
  `runtime error at <prompt>:1:5: arithmetic operator '-' expected number but got string`
  — which is the first diagnostic in the book that will not fit an 80-column
  page without wrapping. Chapter 1's errors all fit. Not filed in the ledger;
  noted because a printed book wraps it and a wrapped error is harder to read
  than the one the reader will see on their own screen.


## 2026-09-22 — CC — while: re-verifying the Volume 1 Chapter 5–8 plans against 0.2.2

The four plans were written against 0.1.0 and every feature claim in them was
re-run against the 0.2.2 binary rather than re-read. **Most of them held**, which
is the useful part of the result: arrays, records, links, value semantics,
`unused-result`, the absence values, the error model and the serializers all
behave as the plans recorded. Three things did not, and the first two are new.

### 22. A mutating builtin that returns a value is dropped from the resident program (bug, high)

```text
> nodes = []
> append(nodes, { kind: "answer", text: "a dog" })
[{"kind":"answer","text":"a dog"}]
> count(nodes)
1
> list
  1  nodes = []
> run
> count(nodes)
0
```

- **Type:** bug
- **Severity:** high
- **What:** `reference.md` "The resident program" says every line that **acts**
  is kept and every line that merely **answers** is not. The discriminator
  actually implemented is *did this line produce a value*, and `append` and
  `write` produce one while acting. So the append happens, the file is written,
  and the line is not in `list`, not in `save`, and not in what `run` replays.
  `save` is the sharp end: a session that typed

  ```text
  > f{file}= "p.txt"
  > write(f, "hello")
  > read(f)
  hello
  ```

  writes a file, reads it back, and then answers `saved 1 line to
  fromprompt.bas` — the only line kept is the one that made the reference.
  MEASURED: `write` returns `true` and is dropped; the reference's own example
  of a kept call, `write(f, "hello")`, is exactly this case and is **wrong in
  the documentation as well as in the binary**.
- **Why it matters beyond one page:** the prompt's argument, and Volume 1's, is
  that a beginner builds a thing at the bench and then keeps it. Chapter 5 is
  *build a list and look at it*; Chapter 8 is *write the file*. Both are the
  shape that silently does not survive `save`, and the failure is invisible
  until the reader runs the file and finds an empty array. The `nothing`-returning
  mutators are safe, so the rule the reader would have to learn is "a builtin
  whose answer you can see is not part of your program", which no beginner will
  derive and no page states.
- **Workaround:** the plans now tell the reader to write the mutation into
  something the prompt keeps — `nodes = append(nodes, x)` is not available, so
  it is `print append(...)`, or the file. Chapters 5 and 8 keep their listings
  in files and use the prompt only for questions.

### 23. `UNLEARN.md` still refuses quoted record-literal keys, and a previous sweep closed it by grepping the wrong word (doc-gap, medium)

- **Type:** doc-gap
- **Severity:** medium
- **What:** `docs/ai/UNLEARN.md` § "Variables, records, arrays" says
  "**Record-literal keys must be identifiers.** `{ "a": 1 }` is a parse error.
  Use `{ a: 1 }`, or bracket-assign for non-identifier keys". Both halves are
  false on 0.2.2: `{ "a": 1 }`, `{ "content-type": "text/html" }` and
  `{ "Rate (%)": 1 }` all parse and work. The entry contradicts
  `reference.md` § Types, and it is the file an agent reads first.
- **The part worth keeping:** this was already reported, as item 4 of the
  2026-09-18 doc-gap cluster, and the 2026-09-19 sweep closed it **NOT
  PRESENT** on the grounds that "the word 'quoted' does not appear anywhere in
  `docs/ai/`". The passage never uses the word. A documentation claim was
  verified by searching for the vocabulary of the bug report rather than for
  the behaviour, and the answer that came back was confident and wrong — the
  same failure shape the resolution of cluster item 9 had just caught in
  itself. Re-measured here by running, which is the only method that would
  have found it either time.
- **Workaround:** the Chapter 5 plan now quotes the passage verbatim so the
  next reader can match on the text, and cites `reference.md` and the binary.

### Ledger item 14 is fixed and the ledger still lists it as open (doc-gap, low)

`if unknown then` was item 14's "raises, runs the `else` anyway, exits 1, not
catchable". Re-measured on 0.2.2, with the three cases the fix's own test
names:

```text
$ gbasic u1.bas        # no handler
runtime error at u1.bas:2:1: unknown cannot be used as a condition
exit 1                 # and NO else branch, and nothing after the if
```

```text
$ gbasic u2.bas        # on error goto next + if error then
caught: unknown cannot be used as a condition
after
exit 0
```

with the control — `x = false` still takes its `else` — intact. So the raise
**stops**, it **is catchable**, the `else` does **not** run, and the fix landed
exactly as the 2026-09-19 status update said it did. The open ledger's item 14
was never struck, so a reader consulting the section the file says *is the part
you act on* is told a fixed high-severity bug is open. Costs a re-verification
each time; found because Chapter 7's plan is built on it. Not given a number of
its own — striking 14 is the maintenance rule's job, not a new entry's.

---

## 2026-09-22 — CC — while: drafting Volume 1 Chapter 3 ("Making Decisions") against 0.2.2

Three findings: one open, two closures the ledger has not recorded. The chapter
is the one that teaches comparisons, so every ledger item touching them was
re-measured rather than trusted.

### 24. A comparison lens on a variable, alone on a line, is silently an assignment (language-surprise, medium)

- **Type:** language-surprise
- **Severity:** medium
- **What:** `reference.md` § Modifiers shows both spellings on adjacent lines —
  `name {caseless}= "joe"` under "Modifier use", and
  `if getname(){caseless}= "joe" then` under "A comparison lens applies to any
  operand". What it does not say is that the *same text* is read as an
  assignment or as a comparison depending on where it sits, and the assignment
  reading is what a bare statement gets:

  ```
  > answer = "YES"
  > answer{caseless}= "yes"
  runtime error at <prompt>:1:1: assign modifier not found: caseless
  > (answer{caseless}= "yes")
  true
  > if answer{caseless}= "yes" then
  ... print("matched")
  ... end if
  matched
  ```

  The bracketed form and the `if` form are both the comparison. Only the bare
  statement is not, and it fails by naming a category — "assign modifier" — that the writer never
  asked for and may not know exists.
- **Why it matters:** `{caseless}` has no assignment meaning at all, so this is
  a name that exists in exactly one of the two namespaces the brace syntax
  spans, and the diagnostic does not say which one it looked in or that there
  was another. A writer who has just read the tutorial's
  `if "Joe Barnes"{caseless}= "joe barnes" then` and tries it at the bench gets
  told the modifier does not exist. Cheapest fix is the message: *`caseless` is
  a comparison lens; a bare `x {caseless}= y` is an assignment. Did you mean
  `if x {caseless}= y`?*
- **Workaround:** the chapter shows the lens only inside brackets and inside an
  `if`, which are the two positions that mean what the page says they mean.
- **A related fact worth writing down somewhere:** `{caseless}` folds case and
  does nothing else, so `("  Yes  "{caseless}= "yes")` is `false`. That is
  correct and documented by implication, but the lens is reached for by people
  who have a *sloppy input* problem rather than a *case* problem, and it solves
  half of it.

### Ledger item 15 is fixed, and the ledger still lists it as open (doc-gap, low)

Item 15 is "`not` binds tighter than `=`. `not a = b` evaluates `(not a) = b`
and prints `false` with no complaint." On 0.2.2:

```text
a = 1 : b = 2 : print(not a = b)     ' true
a = 1 : b = 1 : print(not a = b)     ' false
```

which is `not (a = b)` in both directions. 0.2.2's own CHANGELOG carries the
change ("Changed — `not` binds looser than comparison"), including the
precedence table `reference.md` now publishes and the tripwire that reads it
back — which is the second half of the item, since it complained that there was
no table to check against. Both halves are done; only the ledger line is stale.
Not given a number of its own — striking 15 is the maintenance rule's job.

### Ledger item 18's first limb is fixed, same story (doc-gap, low)

Item 18 opens with "`? x = 5` prints nothing at all (neither `true` nor a
diagnostic)". On 0.2.2 it answers:

```text
> x = 5
> (x = 5)
true
> ? x = 5
true
```

The other two limbs of item 18 were not re-measured here and are not claimed.
This matters to the book because the Chapter 3 plan carried an instruction —
*do not reach for `? x = 5`* — written against the broken behaviour, and a plan
that routes around a fixed bug teaches the workaround forever.

## 2026-09-22 — CC — while: fixing the book's capture harness against a startup race

### 25. The prompt echoes type-ahead and then throws it away (bug, medium)

- **Type:** bug
- **Severity:** medium
- **What:** `line_edit` enters raw mode with
  `tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw)` (`src/lineedit.c:156`), and
  TCSAFLUSH *discards* whatever is already queued on the terminal. Between the
  Enter that ends one line and the prompt that begins the next, gBASIC is out
  of raw mode and the line discipline is echoing; so a line typed while a
  command runs appears on the screen, and is then destroyed by the next
  `raw_on()`. Driven through a pty, `sleep(2)` followed a third of a second
  later by `print("typed ahead")`:

  ```text
  > sleep(2)
  print("typed ahead")
  2
  >
  ```

  The typed-ahead line is on the screen and never ran. No output, no
  diagnostic, no history entry; the prompt returns as though nothing was
  typed.
- **Why it matters:** the echo is the whole problem. A prompt that ignored
  type-ahead silently would be merely unhelpful; this one shows the user their
  command, sitting under the command that was still running, and then does not
  run it. Every other line-editing prompt a beginner has used — a shell, a
  Python REPL — keeps what was typed ahead and runs it in order, so the
  expectation is already formed before they get here. It is worst exactly where
  gBASIC is weakest: a `run` that asks questions, where the user is *supposed*
  to be typing while a program is running, and where the line that vanishes is
  the one after the last answer.
- **Fix:** `TCSADRAIN` rather than `TCSAFLUSH` in `raw_on` keeps the queued
  bytes and lets the editor read them as the next line, which is the behaviour
  everything else has. `raw_off`'s TCSAFLUSH is the one that deserves to stay
  arguable, since a program about to read in cooked mode may or may not want
  what was typed at the editor — but it is the `raw_on` side that loses work
  the user has already seen accepted.
- **Workaround (and how this was found):** the book's transcript harness,
  `tools/session.py` in the gbasic-books tree, types into a pty and had a
  flake that produced banner-only transcripts under load. This was the cause:
  it waited a fixed five seconds for the prompt and then typed, and when the
  prompt was not yet up the whole script was flushed away. The harness now
  waits for the prompt to be *drawn* before it types — `raw_on()` runs before
  `le_refresh()` writes the `> `, so a prompt on the screen is proof that the
  flush is behind it. That is a sound workaround for a machine, and no help at
  all to a person, who cannot see raw mode.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 4 ("Doing Things More Than Once") against 0.2.2

Loops, from a beginner's side. The whole of the Chapter 4 plan's feature table
was re-run and **every row still holds** on 0.2.2 — `while`, `break`,
`continue`, a named `continue x` reaching an outer `for`, `do … until` as a
post-test stop condition, inclusive `to`, bounds read once, the counter keeping
its last value, the three spellings of the closing line, `step 0` raising, a
passed limit simply not running, `+=`/`-=` as counters, and `while true` with
`break`. That is the first Volume 1 plan whose language claims needed no
correction at all, and it is worth recording as a measurement rather than a
silence.

Three further things were measured because the chapter leans on them, and all
three behaved: `next y` on an `x` loop is refused **at parse time** and names
the loop it does iterate; `break zzz` is a runtime error that says there is no
enclosing loop of that name; and `for i = 1 to 3 step 0` raises
`for step cannot be zero` at the `for`'s own line and column, in a file as well
as at the prompt.

One thing is missing from the documentation, and it is missing exactly where a
beginner meets it.

### 26. `reference.md` "Interrupting" does not say the interrupted block stays in the resident program (doc-gap, medium)

- **Type:** doc-gap
- **Severity:** medium
- **What:** the "Interrupting" section is reassurance and nothing else — *Ctrl-C
  ends the line that is running and gives the prompt back; it does not end the
  session, and the resident program and every variable survive.* What it does
  not say is that the block you just interrupted **is** the resident program
  now, so `run` sets it going again. Measured on 0.2.2:

  ```text
  > i = 0
  > while true
  ...   i += 1
  ... end while
  ^Cruntime error at <prompt>:1:1: interrupted
  > list
    1  i = 0
    2  while true
         i += 1
       end while
  ```

  The behaviour is correct and follows from "every line that **acts** is kept"
  two sections further down — but nothing joins the two up, and the section
  that a person reads while their loop is running away is the first one.
- **Why it matters:** the first runaway loop is a rite of passage, and the
  prompt handles it beautifully — nothing is lost, and the counter is still
  there to be interrogated, which is the best diagnostic moment in the whole
  book. Then the reader types `run` to try their fixed program and it runs away
  again, for a reason the reference told them not to worry about. It is the one
  place where "your program survived" is the bad news.
- **Fix:** two sentences at the end of "Interrupting": the interrupted block is
  kept like any other line that acts, `list` shows it under one number with the
  body indented as typed, and `delete n` removes the whole block. A cross-
  reference to "The resident program" would do, but the example above costs
  five lines and answers the question where it is asked.
- **Workaround:** `list`, then `delete` the number, or `new`. Volume 1
  Chapter 4 says this on the page for the same reason.

### What the book could not capture, which is a books-repo problem and not a gBASIC one

The chapter's strongest beat is the runaway at the prompt, and it is the one
transcript in the book that is **described rather than printed**.
`tools/session.py` in the gbasic-books tree waits for a prompt before it types
the next line — correctly, because of ledger item 25 — and a runaway never
gives one back, so the capture is declared stuck after twenty seconds and
retried three times. There is no directive for *wait n seconds, then send
`\x03`*, and `i` differs on every run in any case, so a golden would need
masking as well. Recorded here because it is a consequence of item 25's fix and
someone will wonder why that one page has no transcript on it: the requirement
is an interrupt a fixture can schedule, with a hard timeout behind it.

Nothing in gBASIC needs to change for that.

---

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 5 ("Organizing Information") against 0.2.2

Arrays and records, from a beginner's side, and the chapter where the animal
game's knowledge stops being `if` statements and becomes data. The whole of the
Chapter 5 plan's feature table was re-run and **every row still holds** on
0.2.2: array literals and 0-based indexing, `append`, `count` agreeing with
`len`, an out-of-range index raising, record literals including quoted keys
(`{ "content-type": ... }`, `{ "Rate (%)": 1 }`), `rec.field` read and assigned,
`rec["missing"]` reading `unknown` while `rec.missing` raises, `keys`,
`for each x in a` and `for each x, i in a`, `nothing` stored in a field and
printed as `nothing`, `find_by` hitting with an index and missing with
`nothing`, array and record value semantics one and two levels deep, `print`
and `string` rendering compound values, and warning `2107` on a discarded write
to a `for each` copy. That is the second Volume 1 plan in a row whose language
claims needed no correction. Two diagnostics did not survive contact.

### 27. A runtime error's COLUMN points at an enclosing expression, and which one varies (bug, medium)

- **Type:** bug
- **Severity:** medium
- **What:** the same fault, spelled four ways, reports four different columns
  and only one of them is the failing site. Measured on 0.2.2:

  ```text
  ' in a file, a = [1, 2]
  x = a[5]                      → c1.bas:2:1   col 1 is `x`
  print(a[5])                   → c2.bas:2:1   col 1 is `print`
  print("x " + string(a[5]))    → c4.bas:2:12  col 12 is the `+`
  ```

  ```text
  ' at the prompt
  > a[5]
  runtime error at <prompt>:1:8: array index out of range
  ```

  Column 8 is the `[`, which is right. Nothing in a file gets that. The same
  spread appears for records: `x = r.b` and `print(r.b)` both report `2:1`,
  while `> node.wingspan` at the prompt reports `1:5`, the dot.
- **Why it matters:** this is the first error a beginner is *told to cause on
  purpose*. Chapter 5 has them run `print(animals[4])` on a four-element array,
  precisely so the message is a familiar face later, and then the page has to
  spend a callout saying **the column is a hint, not an arrow** — because a
  reader who has been taught that `:5:1` means line 5 column 1 will look at
  column 1, find `print`, and conclude that `print` is broken. A `:1` reads as a
  caret and is not one. The one place the column is correct is the prompt,
  where the whole line happens to be the expression; so the reader learns the
  right lesson at the prompt and has to unlearn it in a file, which is the
  worst of the available orderings.
- **Fix:** carry the failing subexpression's own position into the raise — the
  index expression for `array index out of range`, the field access for
  `unknown record field`. The parser has both; the prompt proves the value is
  reachable when the subexpression happens to be the whole statement. Failing
  that, report the line alone rather than a column that points somewhere else:
  a missing column costs a reader nothing and a wrong one costs them the
  afternoon.
- **Workaround:** the chapter prints the callout. The line number is always
  right, and the message names the fault, so the two of them together are
  enough — which is why this is medium rather than high.

### 28. `ERRORS.md`'s warning-code table stops at 2104, and a printed warning carries no code at all (doc-gap, medium)

- **Type:** doc-gap
- **Severity:** medium
- **What:** `docs/ai/ERRORS.md` § "Warning codes" lists 2100 to 2104. At least
  `2106` (dead code) and `2107` (a discarded write to a `for each` copy) exist
  and are documented — but only in `docs/reference.md`, at § "For each" and
  § the dead-code paragraph, nowhere near the table that claims to be the
  catalogue. `2105` is not in either file.

  Compounding it, the warning as printed does not carry its code:

  ```text
  warning: this writes to `node`, which is a COPY of the element, and nothing
  reads it afterwards -- the write is discarded when the iteration ends. To
  change the array, take the index (`for each node, i in ...`) and write back
  with `list[i] = node`. at 10_discarded.bas:9:3
  ```

  (One line as emitted; wrapped here.) So a reader who wants to look it up, or
  to suppress it, or to make it fatal, has no handle to search for. The number
  exists, the documentation uses it, and the diagnostic never says it.
- **Why it matters:** the whole point of a code is that it is a stable name you
  can grep, cite in a bug report, and put in `on warning ignore`. Two of the
  three routes to it are shut: the catalogue does not list the code, and the
  message does not print it. The only route left is knowing in advance which
  section of an 8000-line reference to read. Chapter 5 prints this warning on
  the page and had to cite `reference.md` for it, against the grain of every
  other error in the book.
- **Fix:** add 2105, 2106 and 2107 to the `ERRORS.md` table with their `source`
  strings, and print the code in the warning the way the error channel already
  carries it. If the table is generated, the generator is missing the newer
  codes and that is the real defect.
- **Workaround:** cite `docs/reference.md` § "For each". The plan for Chapter 5
  already said to; this records why that instruction had to exist.

### What held, and is worth recording as a measurement

Ledger item **22** (a mutating builtin that returns a value is treated as a
question at the prompt and is not kept) is still exactly as filed, and it now
has a page in the book. Chapter 5 shows it on purpose — `append` at the prompt,
then `list`, then `run`, then a `count` of 0 — and draws the standing
conclusion from it: the game's data lives in a file, and the prompt is the
bench. That is a workaround becoming doctrine, which is worth noticing before
it becomes invisible.

Ledger item **23** (`UNLEARN.md` still calling a quoted record-literal key a
parse error) is unchanged on 0.2.2. The book follows `reference.md` and the
binary, and the chapter does not cite `UNLEARN.md` for records at all.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 6 ("Reusing Work") against 0.2.2

Chapter 6 is where the book stops writing plain scripts and adopts
`program main(args)`, and where a function first changes the game's data. Both
of those went in against `reference.md`, and one of them went in against what
`reference.md` says.

### 29. `reference.md` says declarations inside a `program` block are hoisted. They are not. (doc-gap, medium)

- **Type:** doc-gap
- **Severity:** medium
- **What:** the hoisting paragraph in `docs/reference.md` — the one that opens
  "**Hoisting is what a `program` block buys, and a file without one does not
  get it**" — shows the script-mode failure and then says:

  > The same two declarations inside a `program` block work in either order,
  > since the block's declarations are registered before its body runs.

  "inside a `program` block" is the natural reading and it is false:

  ```basic
  program main(args)
    print(sq(3))
    function sq(n)
      return n * n
    end function
  end program
  ```
  ```text
  runtime error at d1.bas:2:3: invalid function call: sq
  ```

  Move the declaration above the call, still inside the block, and it runs.
  Move it below `end program` and it runs in either order. So what is hoisted
  is the **file's top level**, which is what the surrounding prose is about and
  what the "What may be written below `end program`" paragraph lists — and that
  paragraph is correct. It is the one sentence that generalizes wrongly.
- **Why it matters:** this is the sentence a reader lands on when they hit
  `invalid function call` for a function they can see. Taking its advice —
  wrap it in `program`, keep the function where it is — reproduces the failure
  with one more layer of syntax in the way, and the diagnostic still names the
  call rather than the ordering, so there is nothing to connect the two. The
  chapter had to state the restriction on the page (beat 11) with no document
  to cite.
- **Fix:** change "inside a `program` block" to "at the top level of a file
  with a `program` block", and add the negative case: a function declared
  inside the block is an ordinary statement and must precede its callers. One
  sentence, and it is the sentence that was wanted.
- **Workaround:** the book puts every function below `end program` and says so
  as a rule rather than as a preference.

### 30. The by-name escape hatch is documented for records, and arrays have it too (doc-gap, low)

- **Type:** doc-gap
- **Severity:** low
- **What:** § First-Class Functions states the scope rule and then gives the
  one way round it: "To share mutable state with a function or a handler, keep
  it in a **record** and mutate its fields". Arrays are not mentioned, and an
  array reached by name from an enclosing scope is mutated by a mutating
  builtin just as a record's field is:

  ```basic
  nodes = []
  function grow()
    append(nodes, 1)
    return nothing
  end function
  grow()
  print(count(nodes))      ' 1
  ```

  The pieces are both in the reference — § Array value semantics says
  `append` "mutate[s] a stored array in place when given an assignable path" —
  but they are 4000 lines apart and only the record form is in the section
  about scope, which is where a reader goes with this question.
- **Why it matters:** the two halves of the rule that the reference *does*
  state well (a record by **name** persists, a record by **argument** is a
  copy) are exactly the pair that catches people, and the chapter had to teach
  them side by side. The array case is the same distinction wearing different
  clothes, and it is the one the game runs into: `append(nodes, x)` inside
  `learn` does nothing the caller can see, while the identical line inside a
  function that reached `nodes` by name does. A reader who has learned "records
  reach out, arrays are values" has learned something false.
- **Fix:** one clause in § First-Class Functions — "keep it in a record and
  mutate its fields, or in an array and mutate it with `append` and friends;
  either way it is the **name** that persists, not the kind of value" — and a
  cross-reference to § Array value semantics.
- **Workaround:** the book teaches the name-versus-argument distinction as the
  rule and never uses the reach-out form, in either shape.

### 31. `sub` at the prompt swallows the next line; in a file it gets the good message (language-surprise, low)

- **Type:** language-surprise
- **Severity:** low
- **What:** a file containing `sub foo()` is refused with a message that
  answers the actual question:

  ```text
  parse error at t13.bas:1:1: unknown declarative block 'sub' (only 'server' exists)
  ```

  At the prompt the same line starts a multi-line entry, eats the line after
  it, and blames that one:

  ```text
  > sub greet()
  ...   print("still here")
  parse error at <prompt>:2:1: syntax error, unexpected PRINT, expecting IDENT or END or ON or NEWLINE
  ```
- **Why it matters:** `sub` is the single most likely thing for a reader
  arriving from QBasic or VB to type, and the prompt is where they will type
  it. The one place gBASIC has a message that would teach them something is
  the place they are not. Minor, but it cost this chapter a captured example:
  the book states "there is no `sub`" in prose because the bench capture was
  not worth printing.
- **Fix:** recognise `sub` as a declarative-block keyword in the prompt's
  continuation test too, so the first line is refused where it is typed.
- **Workaround:** the chapter says it in words.

### What held

Ledger item **22** (a mutating builtin returns a value, so the prompt treats it
as a question and does not keep the line) turned out to have a second face here,
and this time it is a teaching problem rather than a bench problem. A bare call
that discards a gBASIC function's result warns in a file — and the whole of
Chapter 6 turns on that warning — but at the prompt the same call is a question,
so the result is *printed* and no warning fires:

```text
> learn(nodes)
[1]
```

The reader sees the new tree and concludes the call worked. So the chapter's
keystone stays a file and the page says out loud that the bench will mislead you
here. That is the second standing "the prompt and the file disagree" note in the
book, after Chapter 5's, and both trace to the same act/answer rule. Worth
recording that the rule now has a cost in two chapters rather than one.

And the plan's worry about `reference.md` § First-Class Functions saying
"records are reached by reference" is **resolved**: the section now states the
name-versus-argument distinction correctly and at length, and re-running it on
0.2.2 matches the text in both directions. Entry 30 above is what is left of it.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 7 ("Handling Things That Go Wrong") against 0.2.2

The chapter that quotes more diagnostics than any other in the book. Every
message in it is pinned by a golden transcript, so all of these were measured
rather than recalled. The big one — ledger item **14**, `if unknown then` — is
**confirmed fixed** on 0.2.2 for the third time: it raises, it **stops**, the
`else` does not run, and `on error goto next` catches it. That finding is
already on file (the 2026-09-23 Chapter 5 entry, "Ledger item 14 is fixed and
the ledger still lists it as open"), and item 14 is **still listed as open**
in the ledger above. Not re-filed; restated here because a fourth chapter has
now paid for the same re-verification.

### 32. `nothing` and `unknown` used where a number belongs get a message that names neither (bug, medium)

- **Type:** bug
- **Severity:** medium
- **What:** the two absences are told apart everywhere in the arithmetic family
  and nowhere in the indexing family. Measured on 0.2.2:

  ```text
  unknown + 1   → unknown cannot be used in arithmetic
  nothing + 1   → arithmetic operator '+' expected number but got nothing
  unknown > 5   → unknown and nothing support only = and !=
  ```

  ```text
  a = [1, 2, 3]
  i = nothing      ' or unknown -- makes no difference
  print(a[i])
  → runtime error at idx.bas:3:1: indexing expects array[number] or record[string]
  ```

  The same sentence for both values, and it does not contain the words
  `nothing` or `unknown` at all. It reports what indexing *wants* and never
  what it *got*.
- **Why it matters:** this is the message you get from **the single most likely
  absence bug in the language** — using `is_unknown` on something that misses
  with `nothing`, or the reverse. `find_by` misses with `nothing`,
  `is_unknown(nothing)` is `false`, so the guard silently does not fire and the
  `nothing` travels two lines to an index. The complaint then names indexing,
  names a line that is not where the mistake is, and gives the reader no hint
  that absence was involved. Chapter 7 prints exactly this run to teach "match
  the test to the producer", and has to spend a paragraph saying what the
  message declines to say. Contrast the arithmetic pair, which is so specific
  that the chapter can tell readers *which refusal you get is itself a clue
  about which value you are holding* — the language clearly knows the
  difference; only this message does not use it.
- **Fix:** name the offending value in the message the way arithmetic does —
  `indexing expects array[number] or record[string], but the index is nothing`
  — and, better, say it differently for the two absences, since the fix for
  each is a different guard. The value is in hand at the raise site.
- **Workaround:** the chapter prints the run and explains the gap between the
  mistake and the symptom in prose, and gives the reader the producer table to
  check guards against instead.

### 33. `on warning stop` in `main` is not `-Werror`; any intermediate frame silently defeats it (doc-gap, medium)

- **Type:** doc-gap
- **Severity:** medium
- **What:** `reference.md` § Warnings states both of these, one paragraph
  apart: mode lookup is "outward to the nearest frame with an explicit
  setting", and "`on warning stop` in `main` makes the whole program's warnings
  fatal — the `-Werror` of a language with no build step". The second does not
  follow from the first, and measurement says the first wins:

  ```basic
  program main(args)
    on warning stop
    print(mid())
  end program

  function mid()
    on warning goto next      ' <- this wins
    v = deep()
    return v
  end function

  function deep()
    warning("advice nobody will act on")
    return 1
  end function
  ```

  runs to the end and exits **0**. Delete `mid`'s line and the same program
  dies with `runtime error at …:13:3: advice nobody will act on`, exit 1.
- **Why it matters:** `-Werror` is a promise about a whole build, and this is
  not one — it is a default that any frame between the setting and the warning
  can turn off, including a frame in somebody else's library. The design is
  defensible and is arguably the right one (the reference's own rule, *the
  noise budget is the caller's*, cuts both ways once there are two callers),
  but the `-Werror` sentence tells a reader they have a guarantee they do not
  have, and the failure mode is silence: you set `stop`, nothing changes, and
  there is no diagnostic saying your setting was overridden. It cost this
  chapter's exercise 3 its expected answer — the exercise now *is* the
  surprise, which is a better exercise and was not the plan's.
- **Fix:** strike the `-Werror` comparison or qualify it — "fatal for every
  warning that reaches `main` without passing a frame that set its own mode" —
  and say plainly that an intermediate setting shadows an outer one, which is
  the consequence of dynamic lookup that the paragraph leaves the reader to
  derive.
- **Workaround:** the chapter's exercise answer explains the lookup rule and
  has the reader remove the intermediate `on warning goto next` to see the
  escalation actually happen.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 8 ("Files and Data") against 0.2.2

The chapter where the game stops forgetting. Everything in the plan's feature
table held on 0.2.2 and is now pinned by golden transcripts: `{file}`
references, `write`/`append`/`read`/`read_lines`/`exists`/`delete`,
`encode`/`decode` against `json_encode`, `json_encodable`, `try_decode`'s
record, `atomic_replace`, and `persist.read_status`/`write_atomic`/`ensure_dir`.
The plan's three quoted diagnostics came back verbatim. The two findings below
are new, and the first one is the reason two listings in the chapter are two
statements where they read better as one.

**Also confirmed fixed, and not re-filed:** the `try_decode` section of
`reference.md` no longer claims a raise cannot be caught. Measured: `decode`'s
raise is caught by an ordinary `on error goto next` and `error.message` reads
`decode error: unterminated string at byte 42`, while `try_decode` on the same
text answers `{ok:false, message:"unterminated string at byte 42", offset:42,
line:1, column:43}` — the same sentence without the `decode error:` prefix.

### 34. A raise from inside a builtin's argument is DISCARDED and replaced when the enclosing call is also a builtin (bug, high)

- **Type:** bug
- **Severity:** high
- **What:** `decode(read(f))` on a missing file does not report the missing
  file. The read's raise is destroyed, `decode` is called with something that is
  not a string, and the program stops on a complaint about `decode`:

  ```text
  runtime error at nest.bas:4:3: decode expects a string
  ```

  Split into two statements and the same program reports the truth:

  ```text
  runtime error at nest2.bas:3:3: could not read file: definitely_missing.json
  ```

  Measured on 0.2.2, with the missing-file read in four argument positions:

  ```text
  decode(read(f))        → decode expects a string          WRONG
  try_decode(read(f))    → try_decode expects a string      WRONG
  len(read(f))           → len expects string or array      WRONG
  1 + read(f)            → could not read file: …           right
  mine(read(f))          → could not read file: …           right
  ```

  So arithmetic propagates and a user-defined function propagates; a **builtin**
  called with a failing **builtin** as its argument does not. It is not specific
  to file errors either — a user's own `error "I blew up"` inside a function
  called as `decode(boom())` is likewise replaced by `decode expects a string`.
  With `on error goto next` armed, `error.message` is the replacement, so the
  original failure is not merely mis-printed; it is gone.
- **Why it matters:** `decode(read(f))` is the obvious spelling and the one
  every reader will write. Chapter 8 teaches "read the message, believe the line
  number" three chapters after Chapter 7 built a whole chapter on it, and here
  the message names the wrong call and blames a value the program never
  produced. Worse, this is the swallowing failure mode Chapter 7 says gBASIC
  does not have: its closing argument is that gBASIC makes absence and failure
  **loud**, never silent, unlike languages where `null + 1` is `null` and the
  wrongness travels. This travels. A reader who follows the message will look at
  their JSON and find nothing wrong with it, because the JSON was never read.
- **Fix:** propagate the inner raise out of a builtin's argument evaluation the
  way the arithmetic and user-call paths already do, rather than converting a
  failed argument into an absent value and letting the outer builtin's arity or
  type check report it.
- **Workaround:** the chapter writes every one of these as two statements —
  `text = read(brain)` then `try_decode(text)` — and the answer key tells the
  reader to do the same, on the honest grounds that a read that fails and a
  decode that fails are two problems with two fixes. That is better code and it
  is not why it is there.

### 35. `could not write file:` names the path and never the reason, and three different causes share it (bug, medium)

- **Type:** bug
- **Severity:** medium
- **What:** a missing parent directory, a parent that is an ordinary file, and a
  directory the process may not write to produce **the same sentence**, with
  only the path to tell them apart. Measured on 0.2.2:

  ```text
  write(f, …) where f is "saves/brain.json", no saves/
      → could not write file: saves/brain.json
  write(f, …) where f is "note.md/brain.json", note.md being a file
      → could not write file: note.md/brain.json
  write(f, …) into a directory with mode 500
      → could not write file: ro/brain.json
  ```

  `make_dir` is the same shape: `could not create directory: saves/2026` covers
  both "no `saves`" and "`saves/2026` already exists", and the second of those
  is not a failure the caller necessarily wanted reported.
- **Why it matters:** the errno is in hand at the raise site and would settle it
  in one word — ENOENT, ENOTDIR and EACCES are three different mistakes with
  three different fixes, and the one message sends the reader to check all
  three. This is the same defect as ledger item 32 in a different family: the
  runtime knows more than it says. Chapter 8 has to spend a paragraph telling
  the reader **not** to read the message and to go and look at the path instead,
  which is the opposite of what the book teaches everywhere else.
- **Fix:** append the reason — `could not write file: saves/brain.json (no such
  directory)` — and distinguish `make_dir`'s "already exists" from its "parent
  missing", since the reference leans on the first being reportable (bare
  `make_dir` is deliberately not idempotent so that it can be used as a lock).
- **Workaround:** the chapter prints all three runs side by side, states that
  the message does not narrow it down, and gives the reader the three causes to
  check by hand.

### Smaller, for the reference

**`make_dir(d, { parents: true })` and `exists(<dir reference>)` are documented
as "since 0.2.3" and both work on the 0.2.2 binary.** `stdlib/persist.bas`'s own
comment dates the fix to 2026-09-22 and says the hand-rolled segment walk it
used to need "collapses to one call". Measured on 0.2.2: `make_dir("d1",
{ parents: true })` answers `true` twice in a row, and `exists(d)` through a
`{dir}` reference answers `true`. Either the version label is a release ahead of
the binary or the binary is a release ahead of its own version string; a reader
on 0.2.2 who believes the label will write the walk `persist` just deleted.
Not filed as a numbered item because nothing is broken — but the two "since"
lines should say 0.2.2, or `--version` should say 0.2.3.

### What held

Worth recording because a chapter's worth of measurement found nothing wrong
with any of it: `decode(encode(nodes)) = nodes` and `decode(json_encode(nodes))
= nodes` both `true` on the game's node array, with the `nothing` links reading
back as `nothing` through **both** routes; `json_encode` writing `null` where
`encode` writes `nothing`; `json_encodable` answering without raising;
`atomic_replace` leaving the destination whole at every instant and removing the
scratch file; and `persist.read_status` returning `missing`, `corrupt` (with the
parser's message, line and column) and `loaded` as values, never raising, on a
file put into each state in turn.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 9 ("Talking to Databases") against 0.2.2

The chapter where the game's knowledge stops being a file and becomes a table.
The whole `sqlite` surface held: `load sqlite` as a bare native load,
`connect`/`close`/`exec`/`query`/`begin`/`commit`/`rollback`/
`last_insert_rowid`, `?` binding, `NULL` → `nothing`, `error.source = "sqlite"`
with code `2002`, and results as arrays of records that Chapter 5's `count` and
`rows[0].field` read without a new idea. The plan listed three error texts as
**unverified**; all three came back exactly as guessed, and are now pinned by a
golden:

```text
create table notes (…) twice
    → SQLite prepare failed: table notes already exists
insert into players (name) values (?)   with [nothing]
    → SQLite exec failed: NOT NULL constraint failed: players.name
insert into games (player_id) values (?)   with [99]
    → SQLite exec failed: FOREIGN KEY constraint failed
```

**`alter table` works through `sqlite.exec`** (`{"command":"ALTER",
"rows_affected":0}`), and `delete from` — which nothing in the gBASIC corpus
used — behaves exactly as SQLite documents it. Neither is a finding; both were
open questions in the plan and both are now closed by measurement.

The two findings below are new.

### 36. `rows_affected` is not about the statement that returned it (bug, medium)

- **Type:** bug
- **Severity:** medium
- **What:** `sqlite.exec` answers with `{command, rows_affected}`, which reads
  as a description of the statement just run. It is not. `rows_affected` is
  `sqlite3_changes()`, which SQLite defines as *the number of rows changed by
  the most recent statement that changed any rows* — so a statement that
  changes none reports the previous one's answer. Measured on 0.2.2, one
  connection, statements in this order:

  ```text
  insert into t (a) values (1)   → {"command":"INSERT","rows_affected":1}
  create table u (b integer)     → {"command":"CREATE","rows_affected":1}
  update t set a = a + 1         → {"command":"UPDATE","rows_affected":2}
  drop table u                   → {"command":"DROP","rows_affected":2}
  pragma foreign_keys = on       → {"command":"PRAGMA","rows_affected":1}
  ```

  The `CREATE` created a table and changed no rows. The `DROP` dropped one and
  changed no rows. Both report a number that belongs to a different statement,
  and the record they are sitting in names the statement they do **not**
  describe.
- **Why it matters:** the field is a two-word promise and the value does not
  keep it. It is also the field a program uses to decide whether anything
  happened — *did my `update` find the row?* — so the failure mode is a
  conditional that reads correctly and is wrong when the statement before it
  happened to change rows. `docs/sqlite_design.md` is technically accurate
  (it says `sqlite3_changes()`), `reference.md` does not document the record's
  fields at all, and neither says the consequence. A reader who has not read
  sqlite3's own documentation has no way to know, and this is a module whose
  point is to let people who have not read sqlite3's documentation use SQLite.
- **Fix:** report `0` for a statement with no DML in it, or — better, and it is
  what the design doc's own Future Work bullet reaches for — take a
  `sqlite3_changes()` reading before and after the step and report the
  difference, so the number is about this statement or is absent. Failing
  either, rename the field to `changes` and document that it is the
  connection's last change count rather than this statement's.
- **Workaround:** the chapter prints the `CREATE`-after-`UPDATE` run in the
  section that teaches `rows_affected`, and gives the reader the rule that
  covers it: read `rows_affected` after an `insert`, `update` or `delete`, and
  ignore it everywhere else. A paragraph spent on a wart, in a chapter for
  people who have never seen a table.

### 37. The multi-statement refusal names a function the program did not call (bug, low)

- **Type:** bug
- **Severity:** low
- **What:** both verbs reject SQL containing more than one statement, and both
  say it in `sqlite.query`'s name. Measured on 0.2.2:

  ```text
  sqlite.exec(db, "create table v (a integer); create table w (b integer)")
      → SQLite query expects exactly one statement
  ```

  The reader never called `query`. `sqlite_prepare_statement` is shared and the
  message is hard-coded there; the sibling messages in the same function are
  spelled generically (`SQLite SQL must contain a statement`,
  `SQLite query parameters must be an array` — which has the same defect), so
  the fix is one word.
- **Why it matters:** it is small and it is the wrong kind of small. gBASIC's
  case for itself is that diagnostics are trustworthy, and the very next thing
  this book teaches about databases is `sqlite.exec cannot discard row results;
  use sqlite.query`, which is a message that names both verbs *correctly* and
  is the best sentence in the module. A reader who has just learned to believe
  the message then gets one that blames a call they did not make. Multi-statement
  SQL is exactly what somebody pastes in from a schema file, so this is a
  first-hour message, not an edge case.
- **Fix:** say `SQLite statements` or the calling verb's own name; the
  dispatcher knows which one it is.
- **Workaround:** none needed — the chapter never shows two statements in one
  string, and `make_tables` issues one `sqlite.exec` per `create table`, which
  is what `stdlib/dbframe.bas` already does for the same reason.

### Smaller, for the reference

**`sqlite.connect` CREATES the database it cannot find, and no document says
so.** `reference.md`, `tutorial.md` and `sqlite_design.md` all show
`sqlite.connect("app.db")` and none of them mentions that a path pointing at
nothing produces a new empty database rather than a complaint (the open flags
are `SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE`, unconditionally, with no way
to ask for the other behaviour). It is the right default and it is the
mechanism behind the commonest beginner's lost afternoon: run the program from
a different directory and it opens a *different*, brand-new, empty database,
connects happily, and fails one line later with `SQLite prepare failed: no such
table: nodes`. Chapter 9 spends a section on it. One sentence in the reference
would carry it.

**Booleans are documented going in and not coming out.** `reference.md` says
"Booleans bind as integer `1` or `0` because SQLite has no separate boolean
storage class", which is the half nobody is surprised by. The surprise is the
return trip: a column written from `true` reads back as the **number** `1`,
`type(row.won)` is `"number"`, and `print(row.won)` shows `1` — while
`row.won = true` is still `true`, so the round trip is lossy in a way that
passes the obvious test. The result-mapping table has an `INTEGER` row that
could say it in six words.

**`":memory:"` is used by every sqlite example and test in the tree and appears
in none of the three documents.** `examples/sqlite_module_test.bas`,
`tests/sqlite_integration.bas` and all six live-connection negative tests open
it; `reference.md`, `tutorial.md` and `sqlite_design.md` only ever show a file
path. The one thing a reader most wants for experimenting is the one thing the
docs do not mention.

### What held

Worth recording because a chapter's worth of measurement found nothing wrong
with any of it. `sqlite.begin`/`commit`/`rollback` do what they say, including
a rollback that leaves a row count where it started and a commit that moves it.
`last_insert_rowid` after each of three inserts in one transaction gives three
different ids, which is the whole basis of the chapter's migration. `NULL`
columns arrive as `nothing` and `is_nothing` says `true`, so Chapter 7's
distinction survives an array, a JSON file and a table without a single
conversion being written. An aggregate over zero rows answers with one row —
and `sum` of nothing is `nothing` while `count` of nothing is `0`, which is
correct and is a trap worth a reader's sentence. A `?` count mismatch is a hard
error in both directions. And `error.source` is `"sqlite"` for every one of the
module's refusals, including the ones raised before sqlite3 is reached, which is
what makes it usable as a test.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 10 ("Talking to the Internet") against 0.2.2

The chapter where the game asks somebody else's computer a question. The
WebClient surface held wherever the **reference** describes it: `load webclient`
as a bare native load, `webclient.request({method, url, headers, timeout})`,
the response record's `status` / `reason` / `headers` / `body`, `json` present
only when the body parses, `is_unknown(response["json"])` as the test for it,
lowercased response header names, a `404` arriving as an ordinary record rather
than a raise, and `error.source = "webclient"` with code `3001` for every
transport failure. Two diagnostics the plan copied from 0.1.0 came back verbatim
on 0.2.2 and are now pinned by the book's own goldens:

```text
webclient.request({url: …, headers: {"X-Tries": 3}})
    → webclient request header values must be strings
webclient.get("http://")
    → webclient URL is malformed
```

The chapter is also the first one whose examples cannot be tested by running
them, so it is built the way `stdlib/market.bas` and `stdlib/llm.bas` already
build for this: one program in `examples/ch10/live/` makes eight real calls and
records them, and every committed capture reads the recordings. The whole
chapter's build was verified with the network namespace unshared — no DNS, no
route out, loopback only — and is clean.

Two findings, both in the documents rather than the code.

### 38. `webclient_design.md` specifies three Phase 1 behaviours that do not exist (doc-gap, medium)

- **Type:** doc-gap
- **Severity:** medium
- **What:** the design document's status line reads "**Implemented and shipped.**
  This document is the design record; the status line below it said 'no webclient
  runtime implementation exists yet' long after one did, which is the failure
  this note replaces." It then specifies three things 0.2.2 does not do.
  Measured:

  ```text
  webclient.get("http://127.0.0.1:1/x", headers)
      → webclient.get expects one argument
  webclient.post("http://127.0.0.1:1/", "body", headers)
      → webclient.post expects two arguments
  webclient.request({method:"POST", url: …, body: {a: 1}})
      → webclient request body must be a string
  ```

  Against §"Recommended Phase 1 API", which lists
  `webclient.get(url, headers)` and `webclient.post(url, body, headers)` as
  accepted forms, and §"`webclient.post`", which says "A record or array is
  encoded as JSON", "the module adds `Content-Type: application/json` unless the
  caller supplied a content type", and "The module should encode records and
  arrays automatically. This keeps ordinary API calls concise and preserves the
  language's record/array emphasis."
- **Why it matters:** `reference.md` is right about all three — it documents only
  `get(url)`, says "Use `webclient.request` for custom headers", and states
  plainly that "Records and arrays are not automatically converted to JSON
  request bodies." So the two documents disagree, and the one that is wrong is
  the one carrying the *reasoning*, which is what a reader consults when
  deciding how to structure a client. The optional-headers paragraph is
  particularly costly to believe: its argument is that "requiring callers to
  construct a full request record for a bearer token or an `Accept` header would
  make the common helper unnecessarily awkward", which is exactly the decision a
  reader is making when they read it, and the awkward path is the only one that
  exists.
- **Fix:** either implement the two-argument `get` and three-argument `post`
  (the rationale for them is sound and the arity checks are already there to
  relax), or mark those three subsections as deferred with the same "implemented
  and shipped" honesty the status line now claims. A design record that
  describes an API the build does not have is the failure the status line was
  rewritten to prevent, one heading further down.
- **Workaround:** the book teaches `webclient.request` from the first line and
  says out loud that `get` takes a URL and nothing else, so a reader who wants a
  header never meets the refusal. The honest side effect is that the chapter
  opens with the heavier form; the honest defence is that the endpoint it opens
  against asks for a `User-Agent`, so the lighter form was never going to be
  enough.

### 39. The WebClient reference tells you not to use `encode`, then uses it (doc-gap, low)

- **Type:** doc-gap
- **Severity:** low
- **What:** `reference.md` §"WebClient Module" says, in bold:

  > Use `json_encode`, **not** `encode`, for anything leaving gBASIC: `encode`
  > emits a gBASIC dialect (`nothing`/`unknown` instead of `null`) that other
  > JSON parsers reject.

  Fifteen lines later, in the section's own worked example of
  `webclient.request` with custom headers:

  ```basic
  response = webclient.request({
      method:"POST",
      url:"https://api.example.com/events",
      headers:headers,
      body:encode({name:"launch"})
  })
  ```

  The difference is real and measurable — `json_encode({a:1, b:nothing})` is
  `{"a":1,"b":null}` and `encode` of the same record is `{"a":1,"b":nothing}` —
  and the second one is what the example sends.

  The same call is in the **WebServer** section, in the example of appending a
  response record — `body:encode({saved:true})`, under a hand-set
  `content-type: application/json`. Same defect, outgoing in the other
  direction, and that section carries no rule at all.
- **Why it matters:** it is the example people copy. The rule is stated well and
  then contradicted by the only code in the section that sends a body, and the
  contradiction is invisible at the call site: `encode` returns a string, so the
  argument check passes, the request goes out, and the program that finds the
  problem is somebody else's on the far end of the wire. That is the worst
  available failure distance for a one-word mistake.
- **Fix:** `json_encode` in both examples. One word each.
- **Workaround:** the book states the rule with both outputs printed side by
  side from a real run, so the reader sees `null` against `nothing` rather than
  being asked to take it on trust.

### Smaller, for the reference

**There is no percent-encoder, and three places in the tree work around it.**
`stdlib/otp.bas` carries a sixteen-line `_percent` because a TOTP URI needs one;
`stdlib/market.bas` and `stdlib/edgar.bas` build query strings by concatenation
and are safe only because their inputs are ticker symbols and CIKs. Any program
that puts user-supplied text in a URL needs percent-encoding and has nowhere to
get it. This is the same shape as SQL injection — a value that stops being a
value and becomes part of the sentence — and gBASIC has a first-class answer for
that one (`?` binding) and none for this one. `url_encode(text)` and
`url_decode(text)` would close it; WebClient is where a reader would look for
them.

**The response record's `reason` is empty for every HTTP/2 call and nothing
warns you.** `webclient_design.md` explains the decision fully and correctly —
reason phrases do not exist in HTTP/2 or HTTP/3, so the field is `""` rather
than invented from a status table — but `reference.md`, which is where a caller
reads the field list, says only "`reason`: reason text, or an empty string when
unavailable". Measured against `en.wikipedia.org`, which is HTTP/2: `""`, every
time. Given that essentially every large modern host negotiates HTTP/2, "when
unavailable" is in practice "usually", and one clause saying so would stop
people writing `print(r.reason)` in an error path and getting a blank line.

**`print` is block-buffered when redirected and `print to error` is not**, so
the two channels interleave correctly on a terminal and can come out in the
wrong order through a pipe. Chapter 7's reference text already warns about the
reverse direction (an error line landing above output that came first), and this
is the same mechanism seen from the program's side: a progress message written
before a result can arrive after it once `> file` is involved. It is ordinary C
stdio behaviour and not a gBASIC decision, but the tutorial's §"Running
programs" is where somebody learning the two channels will be, and it is one
sentence.

### What held

Worth recording, because a chapter of measurement found nothing wrong with any
of it. A `404` is a normal response record with a normal body, and the body's
being valid JSON means `is_unknown(r["json"])` is `false` on a failed call —
correct, documented, and the single most useful thing the chapter has to teach,
because it rules out "did it parse" as a success test. `r["json"]` on a response
with no `json` reads `unknown` while `r.json` raises `unknown record field:
json`, which is exactly the asymmetry the reference describes and is what makes
the dynamic-access idiom worth the extra characters. `default(r.json["x"],
nothing)` flattens a missing field in one expression. `error.source` and
`error.code` are stable (`webclient`, `3001`) across a refused connection, a
failed name resolution and a malformed URL, while `error.message` is libcurl's
and varies by cause and machine — so the two are usable as a program's test and
the third is usable as a person's explanation, which is the split the error
model promises. `sleep` takes sub-second values. `env(name)` answers `unknown`
for an unset variable, which makes an offline switch six lines. And
`try_decode`, `decode`, `json_encode`, records, arrays and `nothing` crossed the
wire from Chapter 8 to Chapter 10 without a single conversion being written.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 11 ("Programming with AI") against 0.2.2

Every program in the chapter calls a model through `stdlib/llm.bas` with an
injected transport, so the whole chapter runs with no key and no network. The
fixtures are real replies recorded from `llama3.2:3b` under Ollama on
127.0.0.1, and the chapter's build was verified inside a bwrap network
namespace (loopback only, no route out) with a plausible `ANTHROPIC_API_KEY`
in the environment: 206 checks, all green, which is the proof that nothing in
the chapter reaches for it.

### 40 (perf, medium): every `llm.chat` pays for a replay key nobody asked for

- **Type:** perf
- **Severity:** medium
- **What:** `chat()` computes `canon = canonical_request(m, request)` and
  `_fnv1a(canon)` unconditionally, on every call, to produce `req.fingerprint`
  and `req.canonical` for the keyed-replay seam. `_fnv1a` is pure gBASIC and
  calls `_xor32` once per character; `_xor32` is a 32-iteration `while` loop.
  So the fingerprint costs roughly thirty interpreted loop turns per character
  of the request, and it is paid whether `llm.replay` is in use, `llm.offline`
  is in use, a `with_transport` stub is in use, or nothing is.

  Measured on this machine, 0.2.2, 20 `ask_json` calls through a
  `with_transport` stub that reads a file (so the only work is the library's):

  ```
  system ""        prompt "x"      2.51s   0.12s/call
  system 40 chars  prompt 35 chars 5.75s   0.28s/call
  system 142 chars prompt 35 chars 7.26s   0.36s/call
  system 352 chars prompt 35 chars 14.90s  0.74s/call   <- the chapter's prompt
  ```

  And the same 20 calls with the long prompt, under
  `llm.with_volatile(m, ["system", "messages"])`, which removes those two
  fields from the canonical before hashing: **1.30s**. So it is the hash, not
  the JSON encoding, the record walk or the file read.

- **Why it matters beyond a benchmark.** Two things, and the second is the one
  that cost time.

  A call whose transport is a local function still pauses for most of a second,
  so an *interactive* program built on `llm` goes silent before every prompt.
  In the chapter's animal game that is a dead half-second between "What was
  it, Sam?" and the model's suggestion, on a call that never leaves the
  machine.

  And a test harness that watches for a program going quiet cannot tell that
  pause from a program waiting for input. The book's capture tool treats
  0.25s of silence on a written row as "a program is asking a question" and
  types the next line; with the hash in the way it typed into the gap, and the
  terminal echoed the answers ahead of the prompts they belonged to. It also
  truncated four non-interactive captures, because the same tool treats 0.2s
  of silence after the last output as "the program has finished" and closes the
  pty, which SIGHUPs the child (exit 129). Both went away entirely under
  `with_volatile`.

- **Workaround:** every Chapter 11 example carries
  `m = llm.with_volatile(m, ["system", "messages"])` on the third line, with a
  comment naming this entry. That is a semantic lie used for a timing effect --
  `with_volatile` means "these fields are not part of the replay key", and the
  chapter does not replay by key -- and it is in the book only because there is
  no other lever. It comes out the day this is fixed.

- **Fix:** compute the fingerprint lazily. Nothing needs it unless
  `m.replay_dir` is set or the caller reads `req.fingerprint`, and the second
  is rare enough to be worth a field the caller opts into. Failing that, a
  native `fnv1a(s)` or `hash(s)` builtin: the algorithm is a hot per-byte loop
  and is exactly the shape that does not belong in the interpreter.

### Smaller, for the reference

**`docs/llm_design.md` §4 promises `source llm` on a transport failure and no
such source exists.** The document says, in bold, "Transport / provider
failures raise (structured error, source `llm`)". Measured on 0.2.2, through
`llm.ask`:

```
connection refused (127.0.0.1:1)   source "webclient",       code 3001
name will not resolve              source "webclient",       code 3001
HTTP 500 after the retry budget    source "explicit error",  code 2000
no API key                         source "explicit error",  code 2000
```

The first two are `webclient`'s, correctly, because they *are* webclient
failures one layer down. The second two come from `error "llm: ..."` inside the
library and get the generic explicit-error source. So a program cannot ask
"was this the model layer?" at all: `error.source` says `webclient` or
`explicit error`, and the only thing distinguishing an `llm` failure from any
other explicit error is the `llm:` prefix on the message -- which the error
model elsewhere says is for people, not programs. Either the document should
stop promising `source llm` or `error` should learn to carry one. Chapter 11
teaches what 0.2.2 does and says the message prefix is the only handle.

**`docs/ai/COOKBOOK.md`'s LLM entry closed the gap with a wrong API.** The
2026-09-23 Chapter 10 note filed "COOKBOOK has no LLM entry at all"; there is
one now, and four of its claims do not match `stdlib/llm.bas`:

- it writes `llm.ask(m, prompt)`; the signature is `llm.ask(m, system, prompt)`;
- it says `ask` returns `{ok, text, message}` and that "failure is a VALUE, not
  a raise, because a rate limit and a bad key are ordinary outcomes". `ask`
  returns a **string or `unknown`**, and transport failures **raise** -- the
  opposite policy, and the one `llm.bas`'s own header and `llm_design.md` §4
  both describe. This is the most damaging line in the entry, because a reader
  who believes it writes no error handler at all;
- it writes `llm.ask_json(m, prompt, shape)`; there is no `shape` parameter and
  the signature is `(m, system, prompt)`;
- it writes `llm.offline(m, file)`; it takes a **directory**, and reads
  `{dir}/{format}_response.json` from it.

The market entry two bullets above it is correct about `market.daily` returning
`{ok, ...}`, so the shape looks as though it was carried across from there.

**`ask_json` only strips a fence that starts the reply.** `_strip_fences` tests
`find(s, "```") = 0`, so "```json\n{...}\n```" is recovered and "Here is a
JSON object that meets your request:\n```\n{...}\n```" is not -- it goes to the
corrective retry, and to `unknown` if the model says the same thing twice. That
is a recording of what a real small model does, not a hypothetical. The
behaviour is defensible (hunting for something brace-shaped inside a paragraph
is guessing, and guessing is what the checks exist to avoid), but §3 says
`ask_json` "owns the sloppiness handling" without qualification, and this is
the commonest sloppiness there is. One clause naming the limit would stop
people concluding the library is broken.

**`examples/edgar/panel_transcript.md` still carries the doubled `/v1`.**
`llm.local("http://localhost:11434/v1", ...)` appears twice there. The same
form was corrected in `llm_design.md` and `examples/llm/smoke_ask.bas` on
2026-09-19, and `llm.bas` now carries a comment saying so; the transcript was
missed.

**`load llm` from the source-tree binary resolves to the INSTALLED stdlib.**
Running `~/development/gbasic/gbasic` with no `GBASIC_PATH`, `load llm` finds
`/usr/local/share/gbasic/stdlib/llm.bas`, because the exe-relative candidate
`<prefix>/share/gbasic/stdlib` does not exist in a source tree and the
compiled-in default does. The two files are byte-identical today. The day they
are not, a developer testing the binary they just built is running somebody
else's library and nothing says so. A one-line note on stderr when the
compiled-in fallback is used, or a `--where` that prints what a `load`
resolved to, would close it.

### What held

**The injection seams are the whole reason this chapter exists.**
`with_transport`, `with_sleep` and the `req.attempt` counter made it possible
to demonstrate a retry with a 500, a 503 carrying `Retry-After: 5`, and a
success, in a program that touches no network and waits for nothing. The
corrective retry inside `ask_json` is detectable from the transport without any
state, because the second request carries the words "not valid JSON" in its
body -- which is what let the chapter show the retry happening rather than
assert it.

**The `unused-result` warning on a discarded `with_transport` is the best
diagnostic in the language.** It names the function, says why a gBASIC function
cannot change its caller, and tells you both ways to fix it. It is also the one
warning that, unheeded, spends somebody's money, and it fires every time.

**A library function shadowing a program's own is reported, clearly.** The
game has had an `ask()` since Chapter 6; `load llm` brings its own, and gBASIC
said `local function 'ask' shadows 'ask' from library 'llm'; unqualified calls
use the local, and 'llm.ask' reaches the library one`, naming both. The game
renamed its own to `ask_yes_no`. Exactly the right behaviour: the program still
worked, and it was told.

**`llm.local` is keyless by construction and `_resolve_key` short-circuits on
it**, never touching `env`. That is what let the chapter promise a reader that
no example can spend money, rather than merely asking them to be careful -- and
it is why `llm.local` and not `llm.anthropic` is the constructor in every
listing.

**A literal key argument beats the environment.** `_resolve_key` prefers
`m.key` when it is a non-empty string, so a program that passes one is immune
to whatever is in `ANTHROPIC_API_KEY`. Measured both ways on a machine that has
one.

**And `base_url` is an ordinary record field**, so a handle can be pointed at
`http://127.0.0.1:1` after it is built. That is how the chapter's key example
and its `with_transport` trap can be run by a reader with a real key in their
environment and still be unable to call anybody.


## 2026-09-23 — CC — while: drafting Volume 1 Chapter 12 ("How to Build a Solution") against 0.2.2

The chapter is a build log rather than an essay: a fifty-line report over
Chapter 9's database, built in eleven numbered steps with every real run and
every real mistake kept as a file. So its subject is largely **diagnostics**,
and ten of them are quoted from programs in `examples/ch12/errors/`, each with
its own captured transcript. Nothing in the chapter was typed from memory. The
whole book's suite is green on 0.2.2: 239 checks.

### 41 (missing-feature, low): a SQLite error never names the statement

- **Type:** missing-feature
- **Severity:** low
- **What:** step 4 of the chapter's log mistypes a column and gets

  ```
  runtime error at step04a_the_numbers.bas:35:3: SQLite prepare failed: no such column: player
  ```

  Line 35 is inside a four-line helper that unwraps a one-row count:

  ```basic
  function one(db, sql)
    rows = sqlite.query(db, sql)
    return rows[0].total
  end function
  ```

  Five queries go through it. The position is honest -- that really is where
  the call was made -- but it points at where the failure was *noticed*, and
  the message carries nothing that says which of the five statements SQLite was
  looking at. The only handle is the word `player`, which has to be grepped for.

  This is the shape every helper produces, and a helper around
  `sqlite.query` is the first thing anybody writes after their third count.

- **Workaround:** none needed here -- the chapter turned it into a teaching
  point, because "the line named is where it was noticed, not where it was
  caused" is worth a beginner knowing. But the chapter had to spend a paragraph
  on it.

- **Fix:** append the statement, or its first 60 characters, to the message:
  `SQLite prepare failed: no such column: player -- in "select count(distinct
  player) as total from games"`. sqlite3 hands the SQL back to the caller
  already; nothing has to be remembered. `pg` and `odbc` will have the same
  shape and are worth checking at the same time.

### Smaller, for the reference

**`--add-loads` DOES add `load sqlite` now.** The Chapter 10 and Chapter 12
plans both carry a risk note saying it did not, from a 0.1.0 measurement. On
0.2.2 it does, for a program that calls `sqlite.connect` and `sqlite.query`
with no `load` at all. Both risk notes can be closed.

What it emits is not paste-ready, though. The `load` is placed **inside** the
`program` block, indented four spaces where the file is indented two, with a
blank line after it:

```basic
program main(args)
    load sqlite

  db = sqlite.connect("x.db")
```

Legal, and it runs. But every file in `stdlib/`, in `examples/` and in both
books puts `load` at the top of the file, outside the block, and the emitted
indentation matches nothing. Emitting it above `program` -- or at least at the
file's own indent -- would make the output something you can pipe back over the
source, which is what a `--add-` flag is for.

### What held

**The diagnostics are good enough to be the subject of a chapter**, which is a
strong claim and the chapter makes it in a table. Ten messages were produced by
ten real programs, and of those ten:

- one names the function to call instead
  (`sqlite.exec cannot discard row results; use sqlite.query`);
- one names both ways to repair it (`assign it, or return nothing`);
- one names the token the parser wanted (`expecting THEN`);
- and six name the exact wrong word, so the fix is comparing two spellings.

None of them is a bare code, none of them is a stack trace, and none of them
required the book to explain what it "really" meant. That is unusual and it is
worth saying out loud in a log that mostly records friction.

**`parse error` versus `runtime error` is a distinction a beginner can use.**
The chapter teaches it as "did anything happen" -- a parse error means nothing
ran and nothing was written -- and the language holds that line exactly:
`10_parse_error.bas` produces no output at all before its message.

**Errors and ordinary output interleave correctly under a pty.** Step 8's two
crashes each print the part of the report that had already succeeded above the
message -- five lines for the first, seven for the second -- in the right
order, with nothing lost to buffering. The transcripts show it, and a book that
prints partial output followed by the failure that stopped it depends on that
being true.

**`round` and `mod` and `floor` are all calls, and `7 mod 2` is duration
syntax.** The reference says so, the error said so on the first attempt
(`unknown duration unit 'mod' -- the units are year, month, week, ...`), and
it cost about ten seconds. Naming the alternative in the message is what made
it ten seconds rather than a search.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 13 ("Building a Real Application") against 0.2.2

The capstone: a two-day conference planner built in ten runnable steps, on a
**different** program from the animal game, because transfer is the test. Its
real subject is finding a library and reading its contract, so the chapter is
built around `stdlib/schedule.bas` — and the whole of `layout`'s stated
contract was re-verified by running it, not by reading the plan. Every claim
held. Nineteen captured sessions, 50 quoted blocks, all generated.

`dates`, durations, `money` and `persist` all make their first Volume 1
appearance here, because Chapter 2 deferred every one of them.

### 42 (diagnostic, low): `load NAME` scans the working directory and blames an unrelated file

- **Type:** diagnostic
- **Severity:** low
- **What:** `money` is a native namespace, not a `stdlib/*.bas` file, so
  `load money` should say so. In an empty directory it does:

  ```
  runtime error at m.bas:2:3: library not found: money
  ```

  Put **any** unparsable `.bas` file next to the program and the same line
  says something else entirely:

  ```sh
  printf 'a = [1, 2]\na[5]\n' > broken.bas
  ```

  ```
  parse error at ./broken.bas:2:5: syntax error, unexpected NEWLINE
  runtime error at m.bas:2:3: could not parse library file: ./broken.bas
  ```

  `broken.bas` has nothing to do with `money`. The resolver evidently walks the
  directory's `.bas` files looking for a `library` block with that name, and a
  file it cannot parse aborts the walk and becomes the message — so the real
  answer ("there is no library called money") is lost, and an innocent file is
  named instead. Adding a well-formed `library zebra` alongside does not change
  it; the broken file still wins.

  This was hit for real, in a scratch directory with sixty throwaway `.bas`
  files in it, and it cost several minutes of looking at the wrong file. The
  shape it will bite in is exactly a beginner's: a directory of half-written
  programs and one mistyped `load`.

- **Workaround:** run from a clean directory, or delete the file it names and
  run again until it tells you the truth.

- **Fix:** a file that fails to parse during a *name search* is not an error —
  it is a file that does not define the library being looked for. Skip it and
  keep walking, and if nothing matches, say `library not found: money`. If the
  parse failure is worth reporting at all it belongs on stderr as a note, not
  as the failure. (A file named explicitly — `load x from "broken.bas"` —
  should of course still fail loudly, because there the caller named it.)

### 43 (diagnostic, low): a reserved word used as a variable does not name the word

- **Type:** diagnostic
- **Severity:** low
- **What:** the chapter's step 3 wanted a variable for "the day heading
  already printed" and the obvious name was `on`:

  ```
  parse error at 03_sessions.bas:18:6: syntax error, unexpected OP_EQ, expecting IDENT or ERROR_VALUE
  ```

  The position is right and the message is about the `=`, which is the one
  token on that line that is not the problem. Nothing says `on` is reserved.
  The same mistake in a parameter list is better, because the token survives
  into the message — `function money_line(label, sold, each)` gives
  `unexpected EACH, expecting IDENT` — but the reader still has to know that
  `EACH` is the spelling of their own word.

  Both were real, both in one afternoon, and both from ordinary English words
  a beginner reaches for.

- **Workaround:** rename. Ten seconds once you know; a minute the first time.

- **Fix:** when a reserved word appears where an identifier was expected, say
  so in the words the programmer typed: `'on' is a reserved word and cannot be
  a variable name`. The parser has the token; it is a message, not an
  analysis. This is the same class as `expecting THEN` in Chapter 12's table,
  which is the good case — the message named the missing word and the fix took
  ten seconds.

### Smaller, for the reference

**`invalid money operation` is the one terse message in an otherwise
exemplary set.** `0 + room` where `room` is USD gives

```
runtime error at z.bas:7:9: invalid money operation
```

while the sibling failures in the same area are models of the form:
`cannot add money in different currencies (USD and EUR)` names both, and
`money text has more decimal places than the currency can store (USD stores 6)`
names the limit. Adding a plain number to money is a beginner's mistake — an
accumulator initialised to `0` — and the message could say `cannot add a
number to money; money needs a currency (write 0.00 with a currency modifier)`.
Chapter 13's answer key has to explain what it means, which is the tell.

**No line continuation is a real cost in a book that holds 80 columns.** The
clash check's condition needed an outer pair of brackets to survive being
written on two lines:

```basic
      if (a.speaker != "" and a.speaker = b.speaker
          and a.starts < b.ends and b.starts < a.ends) then
```

Without them: `syntax error, unexpected NEWLINE, expecting THEN`, which names
the keyword rather than the rule. The rule is documented (reference, §Line
continuation) and the workaround is fine — but the message could say
*"a statement continues across lines only inside brackets"* on a NEWLINE that
arrives mid-condition, and that would be the difference between a lookup and a
guess.

### What held

**`schedule.layout`'s contract is exactly what its header comment says**, and
that is the whole chapter. Every one of the four promises was re-verified by
running it on 0.2.2: order kept; a session that misses day end moved whole;
an eight-hour talk on a nine-to-five day with lunch reported in `unplaced`
**without sinking the five sessions behind it**; breaks immovable, with the
bumped session restarting at exactly 13:00 and the 15-minute gap correctly
*not* inserted after the break. `day` is a 1-based index into the days array.
`unplaced` is names, in order. Both entry points error without `hours`.

**A fifteen-line header comment turned out to be a better contract than most
API documentation**, and the chapter says so on the page. It states what was
*decided* rather than only what happens — "decided rather than discovered, and
tested" — which is the sentence that lets a caller trust a rule instead of
discovering it empirically and hoping.

**`plan.breaks` applying to every day in the call is the right design and the
right trap.** It forced the chapter's best beat: the naive whole-conference
call loses ninety minutes a day, silently, with output that looks like a
schedule. A library that had quietly attached breaks to days would have been
guessing.

**Datetime fields and arithmetic carried the whole chapter without a
surprise.** `d.dayname`, `t.hour`, `t.minute`, `starts + f.length`,
`a.starts < b.ends` between two datetimes, `mins * (1 minute)` to rebuild a
duration from JSON — all obvious, all right first time.

**`money.currency(amount)` is the right call and easy to miss.** Money prints
without its code and has no `.currency` field (`field access expects a record`),
so the discoverable path is the `money` namespace. Once found, the chapter's
budget lines stopped hard-coding "USD" in six places.

**`persist.read_status` and `persist.write_atomic` are exactly what Chapter 8
promised they would be**, three chapters later, on a program that is not the
game. The three states carried straight over with no adaptation.

**Errors and stdout interleave correctly under a pty**, again — the no-hours
session prints its one true line above the failure, and the bad-conference
session puts three `print to error` complaints out before `exit(1)`.


## 2026-09-23 — CC — while: writing the beginner book's install section against the real download

- **Type:** bug
- **Severity:** high

The site offers one package, `gbasic-0.2.2-linux-x86_64.tar.gz`, and it is a
minimal build. Measured against the published archive, not a local one:

```
$ ldd bin/gbasic
        libm.so.6 ... libc.so.6 ...          # and nothing else

$ bin/gbasic -e 'load sqlite'
runtime error: SQLite support is not available in this build
$ bin/gbasic -e 'load llm'
runtime error: WebClient support is not available in this build
```

A locally built interpreter links `libsqlite3`, `libpq`, `libodbc`, `libldap`
and libcurl, so everything works on this machine and nothing warns that the
thing people download is different.

**Cost.** The beginner book teaches SQLite in Chapter 9, HTTP in Chapter 10 and
a model call in Chapter 11. A reader who follows the site's own install
instructions reaches Chapter 9 and is told the feature does not exist — two
hundred pages in, with no way to tell whether they have done something wrong.
That is the worst shape a packaging decision can take: it fails late, silently,
and looks like the reader's fault.

**Why it presumably is that way:** a build with no external dependencies runs on
any glibc 2.34+ machine, which is a real virtue for a download. The trade is
capability, and right now the trade is invisible.

**Suggestions, in the order I would consider them:**

1. Ship a **second archive** that links the optional modules, and say plainly
   on the page what each one contains. The minimal build stays for people who
   want a single portable binary.
2. Or **statically link SQLite and libcurl** into the published build. Both are
   routinely vendored, and it keeps one download.
3. Or ship a **`.deb`** with `Depends: libsqlite3-0, libcurl4`, which is the
   ordinary answer for the Ubuntu machines the project already tests on.

And whichever is chosen: **`--version` should say which modules are in the
build**, so the answer to "why does `load sqlite` fail" is one command rather
than a guess.

## 2026-09-23 — CC — while: drafting Volume 1 Chapter 14 ("What Else gBASIC Can Do") against 0.2.2

The closing chapter is a tour of what exists beyond the book, so every line of
it is a claim about this repository. The rule for the draft was that a claim is
either **run** or **read out of a document with its status line beside it**.
Nine programs, all of them run; `money`, `dates` + timezone edges, `chart`,
`gpdf` (including `table`, `representable`, `text_width` and `svg`), `web`
routing, `spawn`/`send`/`receive`, the warning channel, first-class functions
and PBI all behaved as documented.

Two things the documentation says that the tree no longer does. Both are
paperwork rather than defects, and both are exactly the failure mode
`docs/README.md`'s own preamble warns about.

Also confirmed, in the good direction: the `datetime` row in `docs/README.md`
has been corrected and no longer contradicts §9 — it now names `to_zone`,
`add_business_hours` and `observe:` as shipped, which they are. A previous
book-session note flagged that row as stale; it can be considered closed.

### 45 (doc-gap, low): `LICENSING.md` counts 26 standard libraries; there are 65

- **Type:** doc-gap
- **Severity:** low
- **What:** the short version in `LICENSING.md` reads:

  > covers the language, the `gbasic` binary, every C module compiled into it
  > — including the whole xlsx engine — and **16 of the 26** standard
  > libraries.

  ```sh
  $ ls stdlib/*.bas | wc -l
  65
  $ grep -l "AGPL-3.0-or-later" stdlib/*.bas | wc -l
  10
  ```

  The **ten AGPL** figure is exact and matches the `### AGPL-3.0-or-later`
  list below it, verified against the `SPDX-License-Identifier` headers rather
  than the prose. It is only the total that is stale, by roughly a factor of
  two and a half — and it is the sentence a reader lands on first, which makes
  it the one sentence in the file that has to be right.

  A reader doing the subtraction gets "10 of 26 are AGPL", which reads as
  *nearly half this library is copyleft*. The truth is ten of sixty-five, and
  the ten are two coherent groups (the spreadsheet-to-database pipeline and
  the EDGAR suite) that a reader can recognise and avoid or accept. The stale
  number makes the licence split sound like a minefield instead of a line.

- **Workaround:** count the `### Apache-2.0` and `### AGPL-3.0-or-later`
  lists, which are both current, or grep the SPDX headers.

- **Fix:** drop the total, or generate it. "Ten standard libraries are AGPL;
  everything else is Apache-2.0" needs no count and cannot go stale. If a
  count is wanted, the docs gate already walks `stdlib/` and could assert it
  the same way it asserts that every document has a row.

### 46 (doc-gap, low): the documentation index uses two status words its own legend does not define

- **Type:** doc-gap
- **Severity:** low
- **What:** `docs/README.md` opens with a four-value legend — **Shipped**,
  **Proposal**, **Partial**, **Record** — and tells the reader to read the
  status column before relying on anything. Two rows then use a fifth and a
  sixth word:

  ```
  | discovery_design.md            | Design | `discovery` — what a database ESTATE says ...
  | plat-web-lowering-study.md     | Done   | PLAT-WEB-0: both design examples hand-lowered ...
  ```

  Neither word is in the table, and neither is obvious. Is **Design** a
  Proposal (a design nobody has built) or a Partial (a design document for
  something that ships)? Reading `discovery_design.md` suggests the former and
  reading `nlq_design.md` — marked **Partial**, and which depends on
  discovery's first increment — suggests the latter. **Done** is presumably
  Record, but "done" and "shipped" are not the same claim about a *study*.

  This matters more than two rows usually would, because the legend is the
  thing being taught. The beginner book's last chapter teaches a reader to
  read the status column and gives the four words; a reader who does that and
  immediately meets a fifth has been taught that the column is approximate,
  which is the opposite of the lesson.

- **Workaround:** read the row's description, which in both cases says more
  than the status word does.

- **Fix:** map both onto the four (`Design` → **Proposal** or **Partial**,
  whichever is true; `Done` → **Record**), or add them to the legend with a
  line each. Either is fine; having a legend that the table does not follow is
  not. `tests/run_docs_gate.sh` already fails on a document missing from the
  page and could assert the status cell is one of the legal values, which
  would make this unable to recur.

## 2026-09-23 — CC — while: measuring what a fuller release build would cost (ledger item 44)

- **Type:** bug
- **Severity:** high
- **What:** Item 44 says the published download is a minimal build. Deciding
  what to ship instead needs a measurement rather than an argument, so three
  candidate configurations were built in `ubuntu:22.04` — the release tarball's
  own base image. Two of them worked:

  ```
  lean  (what 0.2.2 ships)                750,256 bytes   libm libc
  book  (+ sqlite3 zlib libxml2 crypto)   987,920 bytes   + libsqlite3.so.0 libxml2.so.2
                                                            libz.so.1 libssl.so.3
                                                            libcrypto.so.3 libcrypt.so.1
  net   (+ libcurl)                       BUILD FAILED
  ```

  The third did not compile:

  ```
  src/eval.c:14901: error: 'CURLOPT_PROTOCOLS_STR' undeclared; did you mean 'CURLOPT_PROTOCOLS'?
  src/eval.c:14902: error: 'CURLOPT_REDIR_PROTOCOLS_STR' undeclared
  src/eval.c:15684: error: 'CURLOPT_PROTOCOLS_STR' undeclared
  src/eval.c:15685: error: 'CURLOPT_REDIR_PROTOCOLS_STR' undeclared
  src/modules/smtp.c:371: error: 'CURLOPT_PROTOCOLS_STR' undeclared
  ```

  `CURLOPT_PROTOCOLS_STR` was added in libcurl 7.85.0 (2022-08-31). Ubuntu
  22.04 has 7.81.0. There is no `-Werror` here, so the warnings above the
  failure were not the cause — the errors are real, and five of them.

  **This machine has libcurl 8.18.0**, which is why nothing saw it. It is the
  same axis that produced the 0.2.0 glibc problem: a development box is always
  the newest thing in the room, and the one machine whose toolchain matters is
  the oldest one anybody ships to.

  **What makes it worse than an old-header annoyance** is the direction of the
  failure. The `HAVE_*` convention says an optional dependency that is missing
  becomes a clean runtime error and the interpreter still builds. A dependency
  that is *present but older* did the opposite: it failed the whole
  translation unit, so `gbasic` — the lexer, the parser, `money`, everything —
  could not be built at all on that machine because of an option on an HTTP
  request. And it went unnoticed because the tarball deliberately builds lean,
  so the configuration that cannot be built is exactly the configuration
  nobody builds.

- **Workaround:** resolved. A version shim in `src/eval.c`:

  ```c
  #if LIBCURL_VERSION_NUM >= 0x075500
  #define GB_CURL_PROTOCOLS(h, names, mask) \
      curl_easy_setopt((h), CURLOPT_PROTOCOLS_STR, (names))
  #else
  #define GB_CURL_PROTOCOLS(h, names, mask) \
      curl_easy_setopt((h), CURLOPT_PROTOCOLS, (long)(mask))
  #endif
  ```

  **The fallback keeps the restriction rather than dropping the option**, which
  is the part worth stating: restricting the protocol set is a security
  setting, not a preference — without it a redirect can move a request onto
  `file://` or `scp://` — and the cheapest way to make a compile error go away
  is to delete the line that caused it, which turns a red build into a missing
  guard nothing would notice.

- **Guarded by:** `tests/run_libcurl_floor.sh`, and the guard is a symbol
  comparison rather than a build, deliberately. The real check — compile the
  full configuration in the floor image — needs podman, a network and about two
  minutes, which is a tier people run once. Comparing every libcurl identifier
  our sources use against a **generated list of what exists at the floor**
  (`tests/libcurl_floor/symbols.txt`, 1,174 names from the 22.04 image, made by
  `tools/make_libcurl_floor_symbols.sh`) catches the same class in milliseconds
  with nothing installed, so it can sit in the routine gate. It is general: it
  catches the *next* post-floor symbol, not the five that were found. The
  container build is still there under `LIBCURL_FLOOR_BUILD=1`, and the suite
  prints **NOT RUN** for it rather than staying silent, because a tier that
  says nothing about being absent reads exactly like one that passed.

- **A measurement that changed what I built, and is the more useful half:**
  the obvious test for this fix is behavioural — have a server redirect to
  `file:///etc/passwd` and require gBASIC not to follow it. I wrote it, and
  **it passed against a binary with the redirect restriction deleted.** Two
  reasons, both measured rather than reasoned:

  1. `webclient.get` and `http.start` each check the URL scheme in gBASIC
     before libcurl sees it (`webclient URL must use http:// or https://`),
     so the initial-URL restriction is unreachable from a gBASIC program.
  2. libcurl's *default* `CURLOPT_REDIR_PROTOCOLS` has excluded `file` and
     `scp` since 7.19.4, so the redirect restriction is unreachable too.

  So all three explicit settings are defence in depth that, today, no gBASIC
  program can distinguish from their absence — and a suite asserting the
  redirect is refused would have been a green line that measures nothing, in a
  file whose subject is a security control. The fixtures were deleted rather
  than shipped. The settings are kept: both reasons they are currently
  redundant are facts about *other* code (our own scheme check, and a libcurl
  default), and either can change without anything here noticing. What the
  suite asserts instead is that they are still *there* — counted, in both
  branches of the shim — which is the claim that can actually be checked.

## 2026-09-23 — CC — while: deciding the shipping shape for ledger item 44

- **Type:** missing-feature
- **Severity:** high
- **What:** `tools/build-release-tarball.sh` ships a **lean** build and gives one
  reason for it:

  > A full build links ~50 shared objects, and one made on 22.04 expects
  > 22.04-era libpq, libxml2 and libodbc — sonames that differ on newer
  > distributions, so a "portable" full tarball would fail at load with a
  > message about a missing `.so` and nothing a reader could act on.

  That is a sound argument about **~50 libraries**. It was never measured
  against a smaller set, and the set that covers the beginner book's three
  broken chapters is **nine**.

  Three configurations built in the tarball's own base image (`ubuntu:22.04`),
  stripped:

  ```
  lean  (what 0.2.2 ships)                750,256 B   libm libc
  book  (+ sqlite3 zlib libxml2 crypto)   987,920 B   + libsqlite3 libxml2 libz
                                                        libssl libcrypto libcrypt
  net   (+ libcurl)                     1,037,296 B   + libcurl
  ```

  At the `net` tier `sqlite`, `xml`, `crypto`, `webclient`, `http` and `smtp`
  all load. **The whole difference is 287 KB.**

  Then the soname question, asked of each distribution in the stated floor
  rather than reasoned about — `ldconfig -p` after installing the runtime
  packages, so an absence means the distribution does not have it rather than
  the base image being stripped:

  ```
                    22.04  24.04  Deb12  Deb13  Rocky9   F41    F43   Ubuntu 26.04
    libsqlite3.so.0   .0     .0     .0     .0     .0     .0     .0        .0
    libcurl.so.4      .4     .4     .4     .4     .4     .4     .4        .4
    libssl.so.3       .3     .3     .3     .3     .3     .3     .3        .3
    libcrypto.so.3    .3     .3     .3     .3     .3     .3     .3        .3
    libz.so.1         .1     .1     .1     .1     .1     .1     .1        .1
    libcrypt          .1     .1     .1     .1   **.2**  **.2** **.2**      .1
    libxml2           .2     .2     .2     .2     .2     .2     .2      **.16**
  ```

  **Seven of the nine are identical everywhere. Two are not, and both are a
  hard failure** — a `DT_NEEDED` on a soname the machine spells differently
  means `bin/gbasic` does not start *at all*, with a message about a `.so` and
  nothing a reader can act on. `libxcrypt` is `.so.1` on the Debian family and
  `.so.2` on the RHEL family; `libxml2` moved to `.so.16` in 2.14 (2025), which
  is already true on Ubuntu 26.04.

  **I got this wrong first, and the way I got it wrong is the part worth
  keeping.** The first sweep asked Ubuntu 22.04, Debian 12, Rocky 9 and Fedora
  41 — the *older* half of a range whose promise is "22.04 **and newer**" —
  concluded that `libxcrypt` was the only split, and built an artifact that
  **would not start on the machine that built it**:

  ```
  ok   links exactly the full tier's libraries: … libxml2.so.2 …
  FAIL it did not run a program: error while loading shared libraries:
       libxml2.so.2: cannot open shared object file
  artifact NOT usable; not publishing
  ```

  The build script's own smoke test caught it and refused to publish. So the
  "~50 shared objects" argument was right in kind and I was wrong to treat it
  as merely overstated; what the measurement changes is the *number* — two
  splits out of nine, both nameable, both avoidable — not the principle.

  Also worth noting how `libcrypt` got into the `book` tier at all: nothing
  asked for it. Installing `pkg-config` enabled every probe in the Makefile,
  and `libxcrypt` was simply present. A tarball can link a library it never
  intended to depend on, and the only thing that would say so is reading
  `readelf -d` afterwards — which is why the build script now **asserts the
  link set by name** rather than counting it. `ldd | wc -l < 20`, the check
  that was there, passes a binary carrying `libcrypt` without a word.

- **Workaround:** none yet — this is the measurement, not the change. The
  decision it enables is a release-policy one rather than a technical one, so
  it is recorded here for Matthew rather than acted on:

  **A second artefact rather than a replacement**, decided by Matthew.
  `…-linux-x86_64.tar.gz` stays exactly as it is — extract and run, no
  questions, no dependencies — and `…-linux-x86_64-full.tar.gz` sits beside it
  carrying the seven libraries measured identical across the whole range, which
  means `libxcrypt` and `libxml2` are **disabled explicitly** rather than
  merely not installed.

  It costs `password_hash`/`password_verify` and `xml`/`xlsx`. It buys
  `sqlite`, `webclient`, `http`, `smtp` and the libcrypto builtins — which is
  exactly the database, internet and AI chapters this item names. The
  spreadsheet chapter still needs a source build, and the download page says
  so, because "extract and run" and "extract and run if you have these" are
  different promises and a reader should be told which one they took.

  Verified end to end: built on 22.04, extracted on Ubuntu 26.04 with the
  environment cleared, `sqlite.connect` → `exec` → `query` returns its row.
  824 KB against lean's 796 KB.

## 2026-09-23 — CC — while: closing ledger item 19 (`gi` and class statics)

- **Type:** missing-feature
- **Severity:** medium
- **What:** resolved. `gi.invoke` now accepts `Namespace.Type.function` and
  calls a static on an object, interface, struct, union or enum.

  The cause was one line's worth of shape mismatch:
  `gi_repository_find_by_name` takes a namespace and **one** name, and
  `Display.get_default` is two, so the whole class-static half of every typelib
  was out of reach. The instance path already worked; this is the same lookup
  with the receiver supplied from the name rather than from a value, which is
  what the 2026-09-20 entry suggested.

  **Ancestors are deliberately not searched**, unlike the instance path, which
  climbs parents. An instance really does inherit its methods; a static belongs
  to the class that declares it, so resolving `Gtk.Button.something` to a
  function declared on `Gtk.Widget` would answer a question nobody asked under
  a name that says otherwise.

  **Two shapes are refused rather than marshalled.** A method needs an
  instance (`gi.call`). A constructor is refused too (`gi.new`) — and that one
  is a deferral rather than a rule: a constructor hands back a full reference
  and a `GtkWidget`'s is *floating*, so who sinks it is a question this path
  has never had to answer, and getting it wrong is a leak or a double free
  rather than a wrong value. Alternate constructors (`Gtk.Button.new_with_label`)
  therefore still have no route; that is its own piece of work with its own
  ownership measurement.

- **Tested on Gio/GLib rather than GTK, and the difference is the machine not
  the mechanism.** Resolution is identical, and Gio/GLib need no display, so
  `tests/gi/gi_static_test.bas` runs in the ordinary headless gate rather than
  behind a display gate where nobody would see it fail. It covers all four
  lookup paths — struct (`GLib.Checksum.type_get_length`), enum
  (`GLib.UnicodeScript.to_iso15924`), interface (`Gio.File.parse_name`) and
  object (`Gio.Application.get_default`, which is `Gdk.Display.get_default`
  with no display attached) — plus the control that a two-part namespace
  function still resolves, without which "statics work" is satisfied by a
  change that broke the case that already did.

  **The expected values are facts about GLib rather than about us:** SHA-256 is
  32 bytes, MD5 is 16, and ISO 15924 for Latin is the four bytes `Latn`, which
  is `0x4C61746E` = 1281455214. A golden would have recorded whatever number
  came back.

- **A defect found by perturbation, not by reading.** With the enum branch
  disabled, `GLib.UnicodeScript.to_iso15924` reported **"unknown type:
  GLib.UnicodeScript"** — about a type that plainly exists. The same wrong
  answer was reachable with no perturbation at all, through any name that
  resolves to something which cannot carry functions: a constant, a callback.
  It says `is not a type that carries functions` now, and
  `negative_gi_invoke_static_wrong_kind` pins it. That is the
  reports-the-wrong-cause class again, and it would have sent an author to
  check a spelling that was correct.

  For the same reason the two ordinary misses are kept apart: over a three-part
  name "unknown" is ambiguous, and a misspelled type and a misspelled function
  want different fixes.

- **Five perturbations proven red**, each caught by the tier written for it:
  the enum branch removed, the interface branch removed, the is-a-method
  refusal removed (caught by its negative, which otherwise calls a method with
  a NULL receiver), the which-half distinction removed, and `gi_find_static`
  neutered outright (caught by `run_limitations`' new control). Valgrind is
  clean on the success path and on all four refusal paths.

## 2026-09-23 — CC — while: closing the prompt cluster (ledger 21, 22, 25) for the book session
- **Type:** bug
- **Severity:** high (22), medium (21, 25)
- **What:** Three defects in the one surface the book is written on, fixed
  together because they are one claim: *you can try a line at the bench before
  you commit it to a file.* Each of the three breaks that claim somewhere a
  beginner reaches in the first hour — a multi-line string cannot be typed
  (21), what you typed is not kept (22), what you typed while something ran is
  thrown away (25).

### 22 is the one worth reading, and the work was deciding WHERE to ask

`reference.md` has said since the prompt shipped that a line which **acts** is
kept and one which **merely answers** is not. *Merely* is the whole rule and it
had never been asked: the test implemented was `gb_session_echoed()`, "did this
line produce a value", which reads the answer half alone. `append` and `write`
act *and* answer, so a session that built a list kept the `nodes = []` and none
of the appends, reported `saved 1 line`, and gave an empty array back from its
own `run`.

**The obvious fix is a table of mutating builtins, and it is the wrong one.**
Such a table rots silently, and its rot is indistinguishable from the defect it
was written to close — a new builtin that acts and is not in the list is
dropped exactly as `append` was. So the question is asked of the **evaluation**
instead: a flag the runtime raises when something happens that the session can
still see afterwards.

That turned out to buy two cases no syntactic rule gets right, and they point
in opposite directions:

- a function of yours that writes a file is **kept** even though it answers,
  because the effect is noticed wherever it happens; and
- a function that builds its answer in a local `out = []` — which is most of
  this stdlib — is **not** kept, even though it called `append` to do it.

The second needed more than call depth. gBASIC has no closures, so one expects
a function's `append` to be about a local; measured, it is not always —
`append(g, x)` resolves `g` through the parent chain and mutates the global in
place. So the discriminator is **whose frame the name lives in**, which the
environment answers directly. The perturbation that counts every in-place
mutation is caught by that control and by nothing else.

**Two places take a deliberately coarser answer**, and the choice there is
which default fails visibly:

- In the **file** family an unnamed verb is taken to **act**; the exceptions
  are the nine that plainly ask (`read`, `exists`, `file_size`, …). Among
  `len` and `sqrt` an unnamed builtin is a question; among `write` and
  `remove_dir` it is an act, so the two families default opposite ways on
  purpose.
- A call into a **built-in module** is an act whether it read or wrote.
  Nothing at the call site tells `sqlite.exec` from `sqlite.query`, and this
  is exactly where a per-verb table would have to live. **Measured before
  taking it**, because "a module is a door to the outside" is only an argument
  if it is true of the list: `money` registers FX rates and retires currencies,
  `xml`'s streaming reader advances and closes, `xlsx` saves. `reflect` is the
  one genuine exception, being inspection and nothing else, and it is left in
  rather than excepted — one name's worth of noise the author can see and
  `delete` is cheaper than a second table.

A question kept is a line in `list` with a number beside it. An act dropped is
work that vanishes with nothing said. `?` declares a line a question and is the
spelling for the other answer.

**Every note is guarded on a session being open**, because the three sites sit
on hot paths and a script never asks the question: without it `append` in a
loop would walk the environment chain per iteration and a qualified call would
run the native-qualifier list on top of the eighteen strcmps module dispatch
already does. Measured on a 300,000-iteration library-call loop, guarded is
indistinguishable from the binary before the change; unguarded it was about
15% slower, which is small and is also free to remove.

**The reference was wrong twice in the same sentence** and both are corrected:
its worked example of a *kept* call was `write(f, "hello")`, the exact case
that vanished, and it also used that call to illustrate a call whose answer is
`nothing` — `write` has always answered `true`.

### 21: the prompt was line-oriented for one token and not the other

`print("hello"` put up `...` and waited; `m = "hello` answered `unterminated
string` and threw the line away. The asymmetry is not a policy, it is a stage:
the bracket message comes from the parser and the quote message from the
**lexer**, one step earlier, and `diagnostics_say_incomplete` held only the
parser's two. Reading the lexer's message as "give me the rest" is sound
because it is emitted at exactly one place — having run off the end of the
buffer with a string still open.

**The cost is stated rather than hidden.** The blank-line escape that gets a
forgotten quote out is the one blocks and brackets already have, so a blank
line *inside* a multi-line string submits the chunk instead of becoming a
paragraph break. One rule for three shapes is easier to learn than two rules,
and the alternative is a forgotten quote holding the prompt open with nothing
to type that ends it.

The control that keeps the whole tier from meaning "the lexer stopped
refusing": a dangling backslash is **not** running out of input — the input
continues, the escape is simply not one gBASIC has — and is still an error.

### 25: the echo was the whole problem

Between the Enter that ends one line and the prompt that begins the next,
gBASIC is in cooked mode and the terminal is echoing, so a line typed while a
command ran appeared on the screen exactly as a line that had been taken —
and `raw_on`'s `TCSAFLUSH` then destroyed it. A prompt that ignored type-ahead
in silence would be merely unhelpful; this one showed the user their command
and did not run it. `TCSADRAIN` is a one-word fix. `raw_off` keeps `TCSAFLUSH`
on purpose: bytes typed at the *editor* arriving at a program about to read in
cooked mode is a different question, and it loses nothing the user watched
being accepted.

**The tier for it had to enter the window every other pty tier exists to stay
out of**, so `tests/repl_pty.py` grew `GBASIC_PTY_TYPEAHEAD=1`, which nothing
else turns on. Its non-vacuity check is a **count**, not a presence: on a
working prompt the typed line appears twice — once from the line discipline
while the command runs, once from the editor's own redraw — and once on a
broken one. Without that, "42 appeared" is equally satisfied by a driver that
quietly waited like all the others.

### Found while here: an assertion that had never been able to fail

`tests/run_repl.sh`'s QUESTION_NOT_PROGRAM tier looked for `"\nsq(3)"` to prove
a question stays out of the listing. `list` renders every entry as `  N  text`,
so that needle could never match and the check passed on any binary at all.
Found by perturbing `gb_session_acted` to claim every line acted: `sq(3)` went
into the listing and the tier that exists to catch that stayed green, while the
session-cache tier three hundred lines below caught it. The needles are pinned
**with their numbers** now, which is strictly stronger — a question recorded
does not merely add a line, it renumbers the one after it — and the same shape
was repaired in three checks I had just written with the same mistake.

### Also fixed: the suite was filling the developer's own session cache

The prompt writes a cache file per session and **keeps it when the session
quits with unsaved work** — which is the feature, and which these tiers assert.
Pointed at the developer's real state directory they accumulate there, and
**5,721** of them had built up in `~/.local/state/gbasic` by the time this was
measured. The consequence is not disk: the next time a person opens a
prompt on that machine it greets them with *"5721 previous sessions ended
without saving"*, which is a true statement the product should never have been
put in a position to make. `run_repl.sh` exports its own `GBASIC_SESSION_DIR`
now (the cache tier still sets its own, on purpose, because it looks inside
it). The existing files are the developer's to clear — `discard` at a prompt,
or remove the directory.

- **Effect it had:** the book's Chapter 2 spends a callout saying the prompt
  will not take a multi-line string, Chapters 5 and 8 keep their listings in
  files and use the prompt only for questions, and the transcript harness
  waits for the prompt to be drawn before typing. All three workarounds can go.
- **Workaround:** none needed now.

## 2026-09-23 — CC — while: closing the diagnostics cluster (ledger 34, 32, 27)
- **Type:** bug
- **Severity:** high (34), medium (32, 27)
- **What:** Three defects with one subject: **the message is wrong about what
  failed, or wrong about where.** All three are read by a beginner on page
  three, and two of them had already forced a workaround into the book.

### 34: the fix belongs in one place, not two hundred

`decode(read(f))` on a missing file reported `decode expects a string`. The
read's raise was destroyed, `decode` was handed a `nothing`, and it complained
about the symptom it had just been given — naming the one call in the line that
is not at fault. Measured across five argument positions, two were right and
three were wrong, **and nothing in the source said which you would get**:
arithmetic and user functions check `error_action_pending` after evaluating an
operand, and three builtins did not.

The obvious fix is to add the missing check to those three. **It is the wrong
fix**, because the rule then has to be re-established at every call site that
evaluates an argument, and a rule like that is one a new builtin silently
leaves out — which is precisely how these three came to differ from the two
beside them. So the rule moved to `runtime_error_raise`: **while a raise is
unwinding, the first one wins.** That is PLAT-ERR's third anti-silence rule,
and it sits beside the two the design already had — rule 1 (a second raise may
not *shadow* a pending one) and rule 2 (a pending one may not *vanish* with the
frame). The builtins still do a little useless work on a value they should not
have been handed; it is now harmless rather than destructive.

**Deliberate raises after an absorption are untouched**, and that is what the
over-correction perturbation proves: guarding on "an error exists" rather than
"one is in flight" is caught immediately by PLAT-ERR's own pre-existing
`rule1_escape` fixture, which is the existing rule acting as a control on the
new one.

**The load-bearing control is not the fix, it is the opposite of the fix**: a
builtin with nothing in flight must still complain in its own words. Without
it, "the first raise wins" is equally satisfied by a build that stopped
reporting builtin type errors altogether.

**And the sharpest tier asserts a file's contents.** `write` truncates its file
before it has anything to put in it, so a failed argument that got through
would empty a file the program never meant to touch. A return value proves
nothing about the disk. Measured: nothing acts on the bad argument — the file
keeps its contents and `append` does not lengthen the array.

### 32: the language knew which absence it was holding; the message did not

The two absences are told apart everywhere in the arithmetic family and were
told apart nowhere in the indexing family. One sentence served every way of
getting there and contained neither the word `nothing` nor `unknown` — which is
what the reader most often has in hand, because `find_by` misses with `nothing`,
`is_unknown(nothing)` is false, so the guard does not fire and the absence
travels a line or two to an index.

It says what it **got** now, in arithmetic's own words, and **which form
applies is decided by the subject** rather than restated as a menu:
`indexing an array expected number but got nothing` against `...but got
unknown`. `nothing[0]` and `a[nothing]` are different mistakes and no longer
share a sentence — and a reader who wrote `room["north"]` against something
that turned out to be an array is now told it is an array, which the menu form
never said.

One remedy is attached, for the one subject whose answer is always the same:
a string is not indexable, and the message says to use `mid`.

### 27: the position was in hand all along

A raise reports `current_line`/`current_column`, which `eval_stmt` stamps from
the **statement** — so `x = a[5]` and `print(a[5])` both blamed column 1 and
`print("x " + string(a[5]))` blamed the `+`. A reader taught that `:5:1` means
line 5 column 1 looks at column 1, finds `print`, and concludes `print` is
broken. **A `:1` reads as a caret and is not one.**

Nothing had to be computed: `parser.y` already places both nodes at `@2` — the
`[` and the `.` — which is exactly why the **prompt** was the one place that
got it right, since there the subexpression happens to be the whole statement.
The fix is `runtime_error_raise_at` instead of `runtime_error_raise` at two
sites. The prompt improved too: `a[5]` there used to report column 8, the
wrapper's offset leaking, and reports column 2 now.

**The expected column is computed from the source, not written down.** Four
numbers in a file are a transcript of whatever the binary said; asking where
the `[` actually is makes the tier an oracle, and it fails both on a build that
reports the statement's column and on one that reports a constant.

### Found while here: two of my own checks could not have failed

- **My first control was wrong, not the binary.** `undefined_name_here` alone
  is a *parse* error, not a runtime one, so it reported the end of the line and
  the control failed against a correct build. Replaced by two real controls: a
  division, whose operator carries its own position (a *different* character,
  so the tier cannot pass by hunting for brackets), and `print undefined_name`,
  a fault that really is statement-wide and must still report column 1.
- **`set -e` plus `pipefail` ended the suite silently.** `got="$(./gbasic … |
  sed …)"` takes the *pipeline's* status, and the run under test is supposed to
  fail — so the assignment failed, the script exited, and it printed no FAIL
  line at all under a green-looking scrollback. `run_http.sh` records this same
  trap from the other direction (a grep that matches nothing). The run is
  captured with `|| true` first now.

- **Effect it had:** the book split every read-then-decode into two statements
  to get a usable message, Chapter 5 spends a callout saying the column is a
  hint rather than an arrow, and Chapter 7 spends a paragraph saying what the
  index message declined to say. All three can go.
- **Workaround:** none needed now.

## 2026-09-23 — CC — while: closing the message-quality cluster (ledger 41, 42, 43)
- **Type:** diagnostic
- **Severity:** low (all three)
- **What:** Three messages that did not name their subject: a database error
  that never said which statement, a `load` that named an innocent file, and a
  syntax error that named every token except the one that was wrong. None is
  severe alone; together they are the same failure — **the message describes
  the machinery rather than the author's mistake.**

### 41: the sweep found more than the report did

The report was about `sqlite`. The fix is in all three database modules,
because `pg` and `odbc` have the identical shape and three copies of a format
are three things that drift — so there is **one formatter and a tripwire**
asserting the suffix is built in exactly one place.

Two things came out of doing `pg` that nobody had filed:

- **A Postgres error was four lines of stderr.** Its text carries its own
  `LINE n:` context and a caret on separate lines, and only the *trailing*
  newlines were being trimmed. Three of those four lines do not match the
  `file:line:col: message` shape every reader and every tool here parses,
  `--json-diagnostics` included. `odbc` already flattened its driver's text
  for exactly this reason; `pg` was the module that had not.
- **Postgres often names the statement itself**, and repeating it would be
  noise. Whether it did is a question for libpq, not for a string match:
  a result carrying a statement position has already echoed the line. Without
  one — a constraint violation on an insert — nothing says which statement was
  running, which is the whole of the item.

**And a bug in my own helper, found by running it rather than reading it.**
Written as "emit the pending space only if it fits", the space was dropped at
the truncation edge while the character after it still fitted, so `... from
games where ...` came out as **`from gamesw...`** — two words glued into one
that looks like a real identifier. A pending space and its character now go in
together or neither does.

**The check for that was vacuous on the first attempt**, and only a
perturbation showed it: I looked for the two words joined (`masterwhere`) and
the bug actually produces `masterw`, one character past the lost space. It
asserts a property now instead of a needle — the excerpt, minus any `...`, is
an exact **prefix** of the whitespace-collapsed statement, which no glued word,
dropped character or reordering can satisfy.

### 42: a parse failure means something different during a search

`load money` walks the directory's `.bas` files looking for a `library money`
block. A file it could not parse **aborted that walk and became the message**,
so with any half-written program in the directory the answer was
`could not parse library file: ./broken.bas` — naming a file with nothing to do
with `money`, and losing the real answer. Hit for real in a scratch directory
of sixty throwaway files, which is exactly a beginner's directory.

A file that does not parse does not define the library being looked for. That
is all a name search needs to know. Its diagnostics go into a sink of their own
so the innocent file is not named on stderr either.

Two controls, because "skip what does not parse" must not become either of its
neighbours: a real library **beside** the broken file is still found (the walk
continues rather than giving up at the first failure), and a file the caller
**named** still fails loudly, because there the author said which file they
meant.

**And a third the gate found rather than the design.** `run_warning_model`'s
collision tier writes a library file it deliberately makes unparsable, and my
first version of this quieted it — so `watchers.bas` failing to parse while
`load watchers` was what asked went from a parse error naming the file to
`library not found`, hiding the author's own syntax error behind a sentence
about something else. **A file named after the library is not an innocent
bystander**: naming it `<library>.bas` is how you say which file you meant,
exactly as `from "..."` is, so it fails loudly too. The tier that caught it
meets this rule by accident; it is asserted now where the rule lives.

### 43: three shapes, and the controls outnumber the positives

`on = 0` reported `unexpected OP_EQ, expecting IDENT or ERROR_VALUE`. The
position was right and the message was about the `=`, the one token on that
line that is not the problem.

Naming the word needs three rules, because the reserved word is in a different
place each time and only one of the three has an expected list to work from:

| what the author wrote | where the word is | how it is found |
| --- | --- | --- |
| `function f(a, each)` | the unexpected token | an identifier was expected |
| `on = 0` | the token *before* | the unexpected token is `=` |
| `each = 5`, `to = 1` | statement-initial | the source is asked whether `=` follows |

The third asks the source directly — read-only, one character — because the
`=` has not been lexed yet; the reserved word *is* the lookahead.

**Every rule is narrow on purpose, and the controls are the argument.** A note
that fired on every syntax error near a keyword would be wrong more often than
right, and a diagnostic that is sometimes a lie is worse than a terse one.
`for i = 1 to` catches the generalisation of the assignment rule (`to` is
perfectly correct there); `then x = 1` catches dropping the `=` requirement
from the statement-start rule. **Measured, not assumed — my first version of
that comment credited the wrong control**, and only running the perturbations
showed which caught which. The pre-existing `negative_do_loop_until` golden
catches the second one too, which is honest overlap.

**One golden moved, and it is the best endorsement available**:
`negative_until_as_name` exists to say that `until` cannot be a variable name,
and the message now says so.

- **Effect it had:** Chapter 9's step 4 turned a database error into a
  teaching point about "the line named is where it was noticed", Chapter 13's
  answer key explains what `invalid money operation` means, and the `load`
  defect cost several minutes of looking at the wrong file.
- **Workaround:** none needed now.

## 2026-09-23 — CC — while: closing the doc-truth batch (ledger 23, 29, 45, 46, half of 28)
- **Type:** doc-gap
- **Severity:** medium (29), low (the rest)
- **What:** Five pages that said something false about the tree they describe.
  Each reads perfectly well on its own, which is why reading never caught any
  of them, and why **four of the five fixes are tripwires rather than edits**.

### The corrections, and two were worse than filed

- **23** — `UNLEARN.md` said `{ "a": 1 }` is a parse error. It has worked since
  2026-08-12. The entry now records *how it survived a sweep*: the 2026-09-19
  pass closed the report as NOT PRESENT by grepping `docs/ai/` for the word
  *quoted*, which the passage never used. A sweep that searches for the word it
  expects rather than the claim it is checking will keep finding nothing.
- **29** — the hoisting paragraph said declarations *inside* a `program` block
  work in either order. Measured, they do not; what hoists is the file's top
  level. The page shows the working shape now instead of asserting it.
- **45** — `LICENSING.md` said "16 of the 26 standard libraries". Measured from
  the SPDX headers — which is where the answer actually lives — it is **55
  Apache, 10 AGPL, 65 total**. The *lists* were right; somebody had kept them.
  Only the sentence rotted, which is the half a reader quotes.
- **46 — filed as two undefined status words and it was three**, and two of the
  three were worse than a missing legend entry, because the index contradicted
  the document:
  - `plat-web-design-draft.md` was listed `Draft` while its own first line says
    **"BUILT — every phase in §14 shipped"**. The index was telling a reader the
    declarative `server` block does not exist while `run_web_server_block` was
    green.
  - `discovery_design.md` was listed `Design`, and its own status line still
    said "first increment not yet built" **a fortnight after
    `stdlib/discovery.bas` shipped** with a suite running against four
    databases.
- **28 (half)** — the warning table stopped at 2104 while 2105–2108 shipped, in
  the file whose entire job is to be looked things up in.

### The durable part: four new tripwires

Editing a number fixes it once. Each of these is checked against the thing it
summarises, so it cannot rot again:

| check | compared against |
| --- | --- |
| `licensing` | every `stdlib/*.bas` SPDX header, both directions, counts included |
| `doc status` | `docs/README.md`'s own legend |
| `warning codes` | the codes `src/eval.c` emits, both directions |
| (existing `roster`) | the model all four follow |

The licensing one also fails if a stdlib file declares **no** SPDX header at
all, since such a file would be invisible to both lists and so to both halves
of the comparison.

### Two of my own checks were wrong before they were right

Both found by running them, neither by reading:

- The warning-code scan looked for `| NNNN |` across the **whole file** and
  reported the *error*-code table's 2001/2002/2003 as ghost warnings — a check
  whose first output was a defect in itself. It reads the warning table alone
  now.
- It also looked only for `warn_fmt(`, and reported 2101 as a ghost because
  `unused-result` goes through `runtime_warn` directly. It matches every shape
  that raises one.

### Left open deliberately

The other half of 28 — printing the warning **code** alongside the message — is
a change to the diagnostic format, which is Matthew's call and not mine to make
unsupervised. The cost is measured so the call is cheap: **0 goldens** contain a
printed warning and exactly **2 shell greps** match the current text, both of
which survive any format that keeps `warning: ` as the prefix.

- **Effect it had:** a reader who looked up a warning code found nothing; a
  reader who read the docs index would have concluded that two shipped
  capabilities did not exist.
- **Workaround:** none needed now.

## 2026-09-24 — CC — while: closing the last of the message cluster (ledger 35, 36, 37)
- **Type:** bug (36), diagnostic (35, 37)
- **Severity:** medium (35), low (36, 37)
- **What:** The tail of the same theme, and **one of the three turned out not
  to be a message problem at all.**

### 36 is a wrong number, and `pg` was already right

`sqlite3_changes()` is defined for INSERT, UPDATE and DELETE and holds its
**previous** value for anything else, so a `create table` run after an update
that touched three rows answered `rows_affected: 3`. A program logging that
records three rows created by a CREATE.

The interesting part is that **the answer was already in the tree**: `pg` has
always answered `nothing` here, because `PQcmdTuples` returns "" for a
statement with no count. `odbc` answered a plausible `0`. One field, three
modules, three answers — and the one that was right was right by borrowing
libpq's own judgement rather than parsing anything.

A plausible zero is what this tree refuses everywhere else it appears —
`lending` returns `unknown` for a missing input rather than 0, because an
absent income that became zero makes every ratio look perfect.

**The sweep found a second copy of the cause.** `sqlite` and `odbc` each
carried a byte-identical `*_command_name` extractor; there is one now, next to
the statement-note formatter that had the same problem yesterday.

**`odbc` needed more than its driver's signal, and that was measured**: the
SQLite3 ODBC driver answers `0` for a `create table` rather than `-1`, so the
"driver cannot count" path never fired — and ODBC leaves `SQLRowCount`'s value
driver-defined for anything that is not INSERT/UPDATE/DELETE, so there is
nothing to trust there. The verb decides as well.

**The load-bearing check is a CREATE *after* an UPDATE.** The first CREATE in a
session answers 0 on the broken build too, so a check on it alone passes on the
defect. Its control is a DELETE that matched no rows, which is a *genuine* zero
and has to stay one — without it, "answer nothing where there is no count" is
satisfied by a build that never reports a count at all.

### 35: the runtime knew, and did not say

Three causes shared one sentence with only the path to tell them apart. They
read `(No such file or directory)`, `(Not a directory)` and
`(Permission denied)` now.

Done for the **family** rather than the reported verb: read, delete,
`list_files` and overwrite as well as write. `make_dir` and `atomic_replace`
already reported theirs, which is what made the rest look like an oversight
rather than a policy. Both file readers now carry `errno` across the `fclose`
on their failure paths, so the caller's reason is the real one rather than
whatever `fclose` last set.

**Three sites are deliberately left alone** — reached after frees that may
clobber `errno`, where a reason would be a guess.

**The tier asserts that the three causes DIFFER**, not three sentences. A
golden records whichever sentence came out and would defend one sentence for
all three just as happily. It skips with a reason under root, where the
permission case cannot be created.

### 37: refused in the name of a function nobody called

One prepare serves `sqlite.query` and `sqlite.exec` and said "SQLite query" for
both. Asserted both ways, or "it says exec" is satisfied by a build naming the
wrong one in the other direction.

### And one of my own perturbations was wrong before it was right

The check that the three failure reasons *differ* did not go red on my first
attempt — because my perturbation replaced only the first `strerror(errno)` in
the file, which is the **read** site, while the tier probes **write**. The
check was fine; the way I tried to break it was not. Aimed at the right site it
goes red immediately.

- **Effect it had:** Chapter 8 spends a paragraph on what `could not write
  file:` might mean.
- **Workaround:** none needed now.

## 2026-09-24 — CC — while: clearing the doc-gaps (ledger 16, 17, 18, 26, 30, 33, 38, 39)
- **Type:** doc-gap
- **Severity:** medium (33, 38), low (the rest)
- **What:** Eight items. **Three of them needed no change at all** — they had
  been fixed and the ledger had not caught up, which is the rot this file
  exists to catch happening to this file.

### Closed by measurement alone

- **16** — `round(2.5)` answers 3, and `--add-loads` emits `load sqlite` for a
  program that calls `sqlite.connect` with no `load`. Both halves already fixed.
- **18** — `recover` restores a program as the numbered entries it was typed
  as, so `delete 1` removes one line (measured: three lines recover as 1/2/3,
  `delete 1` leaves 2); and a prompt typo reports `<prompt>:1:1`, matching what
  the same typo reports in a file.
- **17** — resolved 2026-09-19, all nine, and **the ranked bullet outlived its
  own detailed resolution by five days.** Re-verified each today rather than
  trusting the note.

### The real work, and each measured before it was written

- **26** — the claim is about two different things and both were checked: a
  variable set *before* an interrupted loop survives, and so does one the loop
  was *changing* — `n` sat at 343027 where the Ctrl-C landed.
- **30** — the escape hatch is documented beside the record version it mirrors,
  and the boundary is stated as what it really is: **mutation versus
  assignment, not arrays versus records.** `append(g, 3)` by name reaches the
  enclosing array; `append(xs, 99)` on an argument does not; `g = [9]` in the
  same function creates a local.
- **33** — the `-Werror` comparison is withdrawn, with the reason. A compiler
  flag cannot be overridden from inside the program; this is a *dynamic*
  lookup, so a library setting `on warning print` un-escalates everything it
  raises and the program ends 0 with `on warning stop` in `main`. Measured.
  That is the channel working as designed — the noise budget belongs to the
  caller closest to the noise — so what the page owed was the consequence: a
  top-level `on warning stop` is a **default, not a guarantee**.
- **38** — measured: `webclient.get` takes one argument, `webclient.post` takes
  two, a record body is refused. The design document was the one that had gone
  wrong, which is the worse way round — `reference.md` was right all along, so
  the page carrying the *reasoning* was the misleading one.

### 39 was not two occurrences, it was five

The reference says in bold "Use `json_encode`, **not** `encode`, for anything
leaving gBASIC" and then used `encode` fifteen lines later, and again under an
explicit JSON content type. **The reported two were not the family**: two more
sat in `webserver_design.md` and one in `plat-web-lowering-study.md`.

A rule a page states and then breaks is worse than one it never stated, because
**the example is what gets copied**. So `run_docs_gate` refuses any document
that builds a response body with `encode`, and the rule is enforced rather than
asserted. Proven red.

- **Effect it had:** every chapter that touched these pages had to state what
  it had verified by running rather than cite them.
- **Workaround:** none needed now.

## 2026-09-24 — CC — while: closing ledger 40 and 47
- **Type:** perf (40), bug (47)
- **Severity:** medium (40), **high in effect** (47 — see below)
- **What:** Two items filed as "expensive" and "redundant". **Neither
  description survived the measurement**: one was a builtin the library was
  reimplementing, and the other was a live defect wearing a safety feature's
  clothes.

### 40: the cost was never the design, it was the primitive

`llm.chat` hashes the canonical request on every call to build a replay key,
and `_fnv1a` calls `_xor32` per character — **a 32-iteration interpreted `while`
loop doing what `bxor` does in one call.** gBASIC has had the bitwise builtins
all along; the library was doing it by hand.

Measured A/B on this machine:

```
20 hashes of a 360-char string   0.751s  ->  0.029s   (25.7x)
20 ask_json calls, 364-char sys  0.085s  ->  0.0039s  per call (22x)
```

The ledger's 0.74s/call was taken at load 45; this box was idle, which is why
my "before" is lower. The ratio is the transferable number.

**The hash had to come out bit-identical**, because the committed replay
fixtures are *named* by it — so `bxor` was checked against the hand-rolled
version over 6,048 pairs including every edge, and the published FNV-1a vectors
already pinned in `llm_transcript_test` were the second, independent check.
Neither moved.

**Three libraries carried the same copy** — `llm`, `finio_watch`, `nlq` — which
is how it spread: the second pasted the first. `run_namespace` refuses it now
and names the builtin, because the failure being guarded is copy-paste rather
than ingenuity.

The lazy-hash option I had offered was not needed and would have been the wrong
fix: it would have hidden a slow primitive behind a condition.

### 47: "redundant" was the smaller half

The handler released locks on SIGINT/SIGTERM/SIGHUP, and it never needed to —
`flock` is released by the kernel on death, which is why `run_lock_signal.sh`
is green with the three `signal()` installs deleted.

**But both of those signals already had an owner**, and `signal()` *replaces*
what is installed:

| signal | the other owner |
| --- | --- |
| SIGINT | the prompt's Ctrl-C (`sigaction`, `src/repl.c`) |
| SIGTERM | the worker pool's drain (`sigaction`, `src/eval.c`) |

Measured at the prompt, with a lock taken and without:

```
with `with lock(f)`      Ctrl-C -> child DIED, status 130, program lost
without                  Ctrl-C -> "interrupted", SURVIVED, variables intact
```

So **one `lock` anywhere in a session silently disarmed Ctrl-C** and turned a
beginner's runaway loop into a lost program — the exact thing `run_repl`'s
INTERRUPT tier exists to protect, defeated by a handler installed for an
unrelated reason. It is guarded there now.

### The trap I walked into for the third time

My first version of that tier **died instead of failing**: it typed at the
prompt after the signal had killed it, took SIGPIPE, and the suite ended with
no FAIL line under a green-looking scrollback — so I read the perturbation as
passing. `run_http.sh` and `run_error_model.sh` each record the same trap
arriving by a different road.

It asks `kill -0` whether the child is alive **before** typing at it, and the
load-bearing assertion is now one that needs no live pipe: a killed prompt
exits **130**. The tier states the failure instead of dying of it.

- **Effect it had:** every Chapter 11 example carries a `with_volatile` call
  that is no longer needed for speed, and the book's capture harness misread
  the hashing pause as a program waiting for input.
- **Workaround:** none needed now.

## 2026-09-24 — CC — while: closing ledger 24 and 31, the last two
- **Type:** diagnostic
- **Severity:** medium
- **What:** Both were filed as "the message is unhelpful". **24 was exactly
  that. 31 was not what it said on the tin**, and the check it asked for had
  been in the tree all along.

### 24: the runtime could see the answer and did not say it

`answer{caseless}= "yes"` alone on a line is an assignment with a modifier; the
same text in a condition or brackets is the comparison lens the documentation
shows, which is what the author meant every time. The message named the assign
namespace and never mentioned that the name sits in the other one.

It says which namespace and where it works now. **The grammar is deliberately
untouched** — `x{lens}= v` as a statement has no useful meaning, and deciding
otherwise at a statement start needs the lookahead PLAT-BRACE spent its
conflicts removing. What was wrong was the diagnostic.

**Found by running it:** the first version asked `modifier_resolve` alone and
did **not** fire on `caseless` — because `caseless` and the datetime precisions
are *built in*, recognised by name in the comparison path and never registered
in the modifier table. It missed precisely the names a reader is most likely to
have written. The control is a name in neither namespace, which still gets the
plain message.

### 31 was never about `sub`, and the check already existed

`sub` is not a keyword. The **server block** is `IDENT IDENT ( … )` with zero
reserved words — rightly, since `server = webserver.listen(...)` is all over
stdlib — so **any** two identifiers followed by `()` open one. Measured:
`sub greet()`, `def greet()`, `procedure greet()` and `foo bar()` are
indistinguishable.

And `src/frontend.c` has had `unknown declarative block '%s' (only 'server'
exists)` the whole time. It only ever runs on blocks that **parsed**, and the
reported case does not parse — its body is not server items — so the check
could never reach it.

**So the fix is not a second check. It is the same one, one stage earlier**:
the parser *notes* a bad head and carries on. If the body parses, the note is
dropped and the load-time pass reports it as before — better, because a checker
can name several problems in one file where the parser stops at the first. If
the body fails, the note is what gets reported, at the head's own line. One
wording, shared through `gb_format_unknown_block`, so the two moments cannot
drift apart. Zero new grammar conflicts, measured before and after.

`sub` is **not** reserved and must not be: it is a variable in `forensics`,
`ari` and `mdna`. The remedy is attached to the *word*, and `foo bar()` is the
control proving it is attached to the word and not to the rule.

### A missing control, found because a perturbation would not go red

Removing the line that clears the note **passed every check I had written** —
so the clear was untested. It guards a case none of my fixtures had: a block
that parses *fine* leaves the note behind, and it then hijacks the next
unrelated error. Measured — without the clear, `x = = 2` two lines below a
parsable `observer` block is reported as *"unknown declarative block
'observer'"* at line 1.

That is the reports-the-wrong-cause shape this entire cluster has been about,
reintroduced by the fix for it, and only a perturbation that *failed* to go red
pointed at it. It is control 4 of 5 now.

### One more of my perturbations aimed at the wrong thing

Twice today I broke the production without options while the fixture used the
one with options. Both times the suite stayed green and both times the tier was
fine — the attempt to break it was not. Worth writing down because the
scoreboard that matters is not how many perturbations went red, it is how many
were aimed where the fixture actually looks.

- **Effect it had:** Chapter 3 spends a callout on the lens, and `sub` cost an
  afternoon of looking at the wrong line.
- **Workaround:** none needed now.

## 2026-09-24 — CC — while: the three decisions Matthew had been holding
- **Type:** language-surface
- **Severity:** low each; one of them was a rule disagreeing with itself
- **What:** Three changes I had deliberately left for Matthew rather than make
  unsupervised — a documented return value, a prompt command, and a diagnostic
  format. All three approved, all three measured before the change.

### `sleep` answered its own argument, and that made the prompt drop it

Returning `seconds` is not an answer — the caller already has it — and it cost
two things at once. The prompt printed a number nobody asked for, and because
the resident program keeps a line that **acts** and drops one that **merely
answers**, a `sleep` typed at the bench was read as a question and left out of
the program.

**`seed(7)` beside it has exactly the same shape and was kept**, for no reason
except that one had been instrumented and the other had not.

**`seed` ANSWERS NOTHING TOO, as of the same day**, which is what the pair
actually needed: they were written as a matched pair and the comment in
`examples/sleep_test.bas` said so — *"like seed returns its input"* — so
changing one would have broken the symmetry in the other direction.

**And it REMOVED code rather than adding it.** `seed` had needed an explicit
effect note so the prompt would keep the line, precisely because it ANSWERED
and the resident program drops a line that merely answers. A call answering
`nothing` is already kept, so the note went with the return value.

That pair is now the assertion: either check alone passes on the
inconsistency.

**My first measurement of this was wrong and the correction is the useful
part.** I reported "47 call sites and not one reads the value"; the grep looked
for `= sleep(` and `print sleep(`, so it missed `print(sleep(0) = 0)` — which
is how `examples/sleep_test.bas` read it **three times**, with a comment saying
the return was deliberate: *"sleep returns the requested seconds (like seed
returns its input)"*. Counted properly: **53 bare-statement uses that discard
it, and exactly one file that reads it** — the test asserting the very contract
being changed.

The conclusion survives the correction; the justification did not. Answering
your own argument is still not an answer, and the prompt noise and the dropped
line are still real. But this was a deliberate, documented, tested behaviour,
not an oversight, and I described it as an oversight on the strength of a grep
that looked for the shapes I expected. **That is the same disease as the doc
sweep that closed a report by grepping for the word *quoted*** — see item 23.

### `exit` was true at the prompt and said otherwise

`exit` is the word half the world reaches for, and the prompt answered
`undefined variable: exit` — false; `exit` is a builtin. It leaves now, like
`quit` and `bye`. `exit(3)` still sets the status, a variable called `exit`
still works, and `? exit` reads it back — the escape `list` already needs.

**And the false message was general, not about `exit`.** Any builtin used where
a value belongs said "undefined variable", about a name the language plainly
knows. It now says which kind of thing it is and how to call it. Two controls:
an unknown name still gets the plain message, and a variable shadowing a
builtin still resolves — this is reached only after the whole environment walk
has failed, so nothing about resolution changed.

### The warning code, and why the format was free

The channel has a numbered table and a printed warning carried nothing to look
up in it; `warning.code` reaches it only from inside a handler, which is not
where a reader meets one.

**The placement was decided by measurement rather than taste** — and that
measurement was also short. I reported "0 goldens contain a printed warning",
having grepped `tests/` and `examples/` for FILES beginning `warning:`;
`run_pre_registration.sh` holds its expected text in a shell heredoc, not a
golden file, so the search could not see it. One expectation had to move.

The format choice still holds and for the stated reason: the code goes at the
**end**, after the location, so `warning: <message>` stays the prefix — and
`warning[2107]: …` breaks both the shell greps *and* that heredoc, which the
perturbation confirms.

### And a vacuous needle of my own, the same one this file already records

The check that neither call prints was written `lacks "\n0"` and `lacks "\n7"`
— which cannot match a value printed as the **first** line, and it is the first
line here because `x = 1` prints nothing. The perturbation that puts the return
values back reddened the listing checks and left both of these green.

`run_repl.sh` already records this exact trap once (a `4` printed first, missed
by a `lacks` on raw text). `grep -cx` is the fix both times, and the fact that I
reached for the broken shape again is the argument for the line-exact form being
the default rather than the remedy.

- **Effect it had:** an interactive program built on `llm` went silent before
  every prompt (that was 40); a reader who looked up a warning code found no
  code to look up.
- **Workaround:** none needed now.

## 2026-09-24 — CC — while: sweeping theme B, the doors a value passes through
- **Type:** bug
- **Severity:** high — silent data loss, in the class PLAT-NUL exists for
- **What:** Matthew picked the theme: **a type gets richer in the middle and
  its doors stay narrow.** `\u{0}` in a literal was the known instance; the
  question was where else. So I pushed `"a" + chr(0) + "b"` through every door
  the existing sweep does not reach, and **asked the database rather than our
  own reader** — because a reader that truncates the way its writer does agrees
  with itself perfectly, which is exactly how this class survives.

### What held, and what did not

| door | result |
| --- | --- |
| `encode` / `decode` | carries it |
| `serialize` / `deserialize` | carries it |
| `json_encode` | carries it (`\u0000`) |
| actor `send` / `receive` | carries it |
| **`sqlite` bind → storage** | **stored 1 byte of 3** |
| **`sqlite` read back** | **truncated again, independently** |
| **`pg` bind** | **stored 1 byte of 3** |
| `odbc` bind | correct — it was right all along |
| `odbc` read | 1 byte, and it is **the driver**, not us |

### Three modules, three different right answers

- **`sqlite` was repaired, in two places.** `copy_string` stops at the first
  NUL and `sqlite3_bind_text`'s `-1` means "NUL-terminated", so the bytes never
  left gBASIC; and `value_string` threw the length away again on the way back.
  **Each half had to be proven red on its own** — fixing one leaves the round
  trip looking broken in the other direction, and the tier's two failure
  messages distinguish them (`stored=1 back=1` against `stored=3 back=1`).
  `value_string_n` has existed since PLAT-NUL; the reader simply never used it.
- **`pg` refuses**, because there is nothing to repair. PostgreSQL's `text`
  cannot hold the byte — `select octet_length(E'a\000b'::text)` answers
  `invalid byte sequence for encoding "UTF8": 0x00` — and libpq's
  `paramLengths` is *documented as ignored* for text-format parameters, so
  there is no wire fix either. When a value cannot arrive whole by any route,
  saying so is the only honest answer.
- **`odbc` needed nothing.** Its bind carries an explicit length indicator and
  its reader already used `value_string_n`. Measured with `select hex(v)`,
  which has no NUL in it and so survives any truncation: the database held
  `610062` and the driver handed us one byte. `SQL_C_CHAR` is NUL-terminated by
  construction. A driver fact, recorded in the reference beside the other
  measured ODBC portability facts, not a defect to chase.

### Why this is the same story the ledger keeps telling

`odbc` being right is what made the other two legible — exactly as `pg` having
`rows_affected` right did yesterday. **When one of a set is correct, it is
showing you the shape of the fix**, and the interesting question becomes why
the others differ rather than what to invent.

And the sweep's own standing lesson has now been learned four times: `read`,
then the string builtins, then record field *names*, now the database
parameter. Each time the fix was applied where the defect was found and the
question "where else does a string enter or leave?" was answered only as far as
the report went.

- **Effect it had:** a program storing binary-ish text through `sqlite` lost it
  silently, in both directions, with nothing raised.
- **Workaround:** none needed for `sqlite`; through ODBC, encode the bytes.

## 2026-09-24 — CC — while: finishing theme B's door sweep past the databases
- **Type:** bug
- **Severity:** high — silent data loss inside a spreadsheet, plus a diagnostic
  that named the wrong thing
- **What:** having asked the three database doors, I asked the rest. The full
  list this time, measured the same way — three bytes in, ask what comes back:

| door | result |
| --- | --- |
| `encode` / `decode` | carries it |
| `serialize` / `deserialize` | carries it |
| `json_encode` | carries it (`\u0000`) |
| actor `send` / `receive` | carries it |
| **`xlsx.set` → `save` → `open` → `cell`** | **1 byte of 3, in silence** |
| **`xml.parse`** | refused, and **blamed the tag it stopped at** |

### The answer here is Postgres's, and that is a fact about the format

`sqlite` was repaired because SQLite really can hold the bytes. Here there is
nothing to repair: **xlsx is XML in a zip, and XML 1.0's `Char` production
excludes `#x0`.** There is no encoding, no option and no wire format by which
the byte arrives whole, so the only honest answer is to refuse — at `set`,
before the file is written, rather than after a reader notices the value got
shorter. The message names the two things an author can do instead
(`hex_encode` it, or strip it), because a refusal whose remedy is unstated just
moves the problem.

**A truncated cell is the worst place available for this.** A short string
looks exactly like a short string; nothing downstream — not a formula, not
`xlsx.check`, not a frame built from the sheet — can tell it from a value that
was always one byte.

### The xml half is the reports-the-wrong-cause class again

`xml.parse` never accepted the document: libxml2 stops at the byte and said
`Premature end of data in tag r line 1`. Every word of that is about where the
parser gave up, and none of it is about what is wrong. It is the same shape as
`decode(read(f))` blaming `decode` (ledger 34) and as `indexing expected array
or record` not saying `use mid` (ledger 32) — the refusal was right and the
sentence sent the author somewhere else.

**So what moved is only what it says**, and that decided how the tier is
written: a check asserting "it refused" passes on both binaries and measures
nothing, so the message is part of the assertion. `parse_html` is deliberately
left alone — HTML's rules for the byte differ, and I have not measured them.

### Two things about the tests, both learned the hard way before

- **The xlsx control goes all the way through the door** — set, save, reopen,
  read — rather than checking the value in memory. An in-memory control would
  stay green on a save path broken by the same edit.
- **Both over-corrections are proven red**, each refusal made to fire on every
  string, and the controls are the only thing that catches either. A refusal
  tier without one is satisfied by refusing everything, which is the standing
  rule in this tree and is the reason I wrote them first this time rather than
  after a perturbation embarrassed me.

### And a surprise the fixtures walked into: a `program` body cannot `goto`

Both fixtures were first written the obvious way — attempt, `goto` past the
handler, control below — and **a `program` block's body is top level as far as
jumps are concerned**, so the `goto` raises *"goto is not supported at top
level; supported inside functions"*. That is documented
(`docs/gbasic_execution_boundaries.md` §2.3), and what is not documented is the
consequence when `on error` is armed: **the raise is catchable**, so the
handler runs and the fixture cheerfully reports `refused` on the path where
nothing was refused. In the xlsx perturbation the tier still went red, but for
a second reason on top of the real one, which is luck rather than design.

A `program` body reads exactly like a function body — it has a name, a
parameter list and an `end` — so this is a real trap and not a technicality.
Both fixtures put the attempt in a function now, which is the frame-scoped
`on error` shape PLAT-ERR exists for anyway.

- **Effect it had:** a spreadsheet cell holding anything binary-ish was
  silently shortened; an XML document with the same content was refused with a
  sentence the author could not act on.
- **Workaround:** `hex_encode` the value, or strip the byte, which is now what
  the refusal says.

## 2026-09-25 — CC — while: designing gBASIC Studio's SQL snippet window

- **Type:** bug
- **Severity:** medium
- **What:** `gi.new("Gtk.<Widget>")` **segfaults** when GTK has not been
  initialized, instead of raising. Minimal case, exit 139, core dumped:

  ```basic
  program main(args)
    load gi
    gi.require("Gtk", "4.0")
    m = gi.new("Gtk.StringList")   ' fine — not a widget
    d = gi.new("Gtk.DropDown")     ' SEGFAULT
  end program
  ```

  `gi.require` succeeds and `Gtk.StringList` constructs happily; the crash is
  on the first actual widget. The same two lines after `gtk.init()` work, and
  so does every widget Studio builds, because Studio builds them inside
  `activate` on a `Gtk.Application`. Two things made this cost more than it
  should have: the crash takes the process down before stdout is flushed, so a
  program with `print` tracing produces **no output at all** and the failure
  looks like it happened at line 1 — `print to error` is what located it — and
  in a pipeline (`| head`) the exit status is the pipe's, so it reads as a
  clean exit 0 with no output.
- **Workaround:** call `gtk.init()` (or build inside a `Gtk.Application`'s
  `activate`) before any `gi.new` of a widget type. Studio was never exposed;
  this was a standalone probe. A raise naming the uninitialized toolkit would
  cost one check in `gi.new` and turn a core dump into a sentence.
- **Fixed 2026-09-25** (platform session), and the one check was the easy part;
  what needed measuring was the PREDICATE. Thirteen Gtk types, one process each:
  `StringList`, `CssProvider`, `TextBuffer`, `ListStore`, `EntryBuffer` and
  `SizeGroup` all construct happily with no initialization, while `Label`,
  `Button`, `Box`, `DropDown`, `Entry`, `Window` and `ApplicationWindow` all
  segfaulted — so the test is **ancestry from `GtkWidget`**, not "the namespace
  is Gtk", which would have refused six kinds of object that work today (the
  control pins that, and the perturbation that uses the namespace reports
  `Gtk.StringList is a Gtk widget`, false on its face). Initialization is asked
  of GTK through `Gtk.is_initialized` rather than tracked here, because
  `Gtk.Application` initializes the toolkit inside `activate` where the bridge
  never sees it — **a flag we set in our own `gtk.init()` would have refused
  exactly what Studio does on every run**, and that path is now asserted.

## 2026-09-25 — CC — while: filling a form from a `for each` over widget rows

- **Type:** language-surprise
- **Severity:** low
- **What:** warning 2107 ("this writes to `e`, which is a COPY of the element,
  and nothing reads it afterwards -- the write is discarded") fires on a write
  through a gobject HANDLE held in the element, where the write is not
  discarded and does reach the object:

  ```basic
  for each e in w.entries          ' e.entry is a Gtk.Entry handle
    e.entry.text = "filled in"     ' warns -- but the entry really is filled in
  next
  ```

  The rule is right for `e.name = "x"` and wrong here: the assignment target is
  a property of the object `e.entry` refers to, not a field of `e`. Measured
  both ways — the widget's text is set, and the warning is printed anyway, once
  per run, on stderr. That matters beyond tidiness because several of Studio's
  golden tiers capture stderr.
- **Workaround:** bind the handle out first (`ent = e.entry` then `ent.text =
  ...`), which silences it and behaves identically. A narrower check would be
  to warn only when the assignment target is a DIRECT field of the loop copy,
  not when it is a property reached through a reference held in one.
- **Fixed 2026-09-25** (platform session), and your narrower check is the one
  that shipped: the rule now stops judging **past one hop** from the loop
  variable. The reason it cannot be cleverer is that what separates your case
  from `e.inner.x = 1` on a nested record — which really is discarded — is the
  KIND of the value at the first hop, and that is known only at run time, while
  this analysis is a source-position scan. One of the two readings makes the
  message a lie, and the rule's own policy is that a missed dead write costs
  nothing while a false one costs the channel its credibility. **So the cost is
  real and is pinned as a test** (`run_for_each_index.sh` asserts that a two-hop
  write goes unjudged even when it IS discarded, so anyone re-widening this is
  told what they are trading), and the half that says the silence is CORRECT
  lives in `run_gi.sh`, where a handle exists to demonstrate it.


## 2026-09-25 — CC — while: taking the door sweep to HTTP
- **Type:** bug
- **Severity:** high — silent truncation on every write path, and a percent-decode
  that made it a web-input integrity problem
- **What:** `xlsx` and `xml` were the file-format doors. HTTP is the other kind:
  a byte-transparent protocol that frames a body by LENGTH, so unlike XML there
  is nothing about it that forbids the byte. Measured against a loopback server
  that reports what it received, plus curl against a gBASIC server:

| door | direction | before |
| --- | --- | --- |
| `webclient.post` | out | **1 byte of 3** |
| `webclient.request` | out | **1 byte of 3** |
| `http.start` | out | **1 byte of 3** |
| `webserver` response | out | **1 byte of 3**, `Content-Length: 1` |
| `http.read` | in | correct — counted all along |
| `webclient` response | in | **refused**: "binary responses are not supported" |
| `webserver` request | in | **refused**: 415 Unsupported Media Type |
| `req.form` / `req.query` (`%00`) | in | **1 byte of 3** |

### `http.read` being right is what makes the rest legible

Three readers of one protocol gave three different answers, and one of them was
correct — `value_string_n`, counted, over the same libcurl and the same buffer
as `webclient`. **That is the third time in this sweep that one member of a set
being right showed the shape of the fix** (`odbc` for the databases, `pg`'s
`rows_affected` the day before). The question stops being "what should a body
be?" and becomes "why do these three disagree?", which has an answer.

So this is SQLite's case and not PostgreSQL's: repair, don't refuse. Both
refusals went, and both were of the kind this ledger keeps finding —
**a refusal that names the wrong thing**. "Binary responses are not supported"
was false as stated, since the sibling supported them. And 415 *Unsupported
Media Type* tells a client to change its `Content-Type`, which cannot help; the
design doc had offered 415 or 400 and left the choice to implementation, and the
implementation took the less defensible one.

### The percent-decode is the one that matters

`%00` is the RFC-correct way a NUL reaches a form field or a query parameter, so
this is the realistic door rather than a corner of one — and
`webserver_percent_decode` **counted its own output internally and then returned
a bare pointer**, leaving every caller to re-measure with `strlen`. `a=x%00y`
arrived as one byte, `x`.

**A handler validating `req.form.name` was therefore checking a string the
client had not sent.** That is the NUL-injection shape exactly, and it is the
same argument the LDAP report that started PLAT-NUL made one layer up. The name
side was worse than truncation: two fields differing only after a NUL
**collapsed into one**, the second silently overwriting the first — the
record-field-name defect this ledger already fixed at the storage level,
reintroduced at this door because that fix stopped at storage.

### Two guards that are load-bearing rather than tidy

JSON is no longer attempted over a body containing a NUL, on **both** readers.
The decoder walks a C string and then checks it reached the end — a test any
interior NUL satisfies — so `{"a":1}` followed by a NUL and arbitrary bytes
would have been reported as a whole valid document. Offering no `json` is a true
answer; offering that one is a wrong one.

### Where the tiers went, and why not all in one place

Each is sited where its subject already lives, because the door sweep's tiers
need a socket and `run_string_nul.sh` never skips: `run_web_form.sh` for `%00`
(it already needs curl and owns `req.form`), `tests/webclient_integration.bas`
and `tests/webserver_integration.bas` for the two body directions of each, and
`tests/http/http_test.bas` for `http.start`.

**Every direction is asserted SEPARATELY and against the far end.** A client
that truncates on the way out and a reader that truncates on the way in agree
with each other perfectly, which is how all of this survived — so the write side
is measured by what the SERVER says it received, and the read side against a
body the FIXTURE chose. Five perturbations proven red, each failing only its own
assertion, and each positive sits beside a control (an ordinary body, an
ordinary form value) so none of it is satisfied by something that refuses or
mangles everything.

### And a trap in my own probing, twice

`pgrep -f <pattern>` and `pkill -f <pattern>` **match the shell command line
that contains the pattern**, so cleaning up a fixture killed the shell doing the
cleanup — twice, once as a silent exit 144 with no output at all. The tree has
this recorded already for a `run_all.sh` monitor; I walked into it anyway.
Bracket one character (`fixture_serve[r]`) or kill by pid.

- **Effect it had:** any request or response body containing a NUL was silently
  shortened; `webclient` could not fetch an image, a PDF or a zip at all; and a
  form field or query parameter carrying `%00` reached the handler shorter than
  the client sent it.
- **Workaround:** none needed now. Before this, `hex_encode` the payload by hand
  on both ends.

## 2026-09-25 — CC — while: answering two reports from the Studio bench, and the last door
- **Type:** bug
- **Severity:** high — a core dump where a sentence belonged, and a diagnostic
  that printed something false
- **What:** the Studio session filed two entries above; both reproduced here
  exactly as described, both fixed, and the `gi` string door was measured at the
  same time because it is the same surface.

### The 2107 false positive is a lesson about what a static rule may claim

The warning's sentence is *"the write is discarded"*. Through a handle held in
the loop element that sentence is **false** — measured both ways, the object
changed AND the warning printed. What separates that from `e.inner.x = 1` on a
nested record, where it is true, is the KIND of the value at the first hop, and
a source-position scan cannot know it.

**So the fix was not a cleverer rule but a narrower claim:** stop judging past
one hop. The true positive given up is real, and it is asserted as a COST rather
than left in a comment, because the next person to widen this needs to be told
what they are trading. The other half — that the silence is *correct* for a
handle rather than merely quieter — needs a reference-kinded value, and every
reference kind sits behind an optional dependency, so it lives in `run_gi.sh`
while the cost lives with the rule. Three perturbations red: the narrowing
removed (caught by both suites), and the narrowing taken one hop too far (caught
by the boundary control, which is the check that stops this from quietly
retiring the whole warning).

### The widget crash: the predicate was the work, not the check

`gi.new("Gtk.DropDown")` before initialization exited 139. One measurement
decided the rule — thirteen types, one process each — and the answer was a clean
split at `GtkWidget` ancestry, six non-widget Gtk types being perfectly happy
without init. **Refusing by namespace would have cost those six**, and the
perturbation that does so says `Gtk.StringList is a Gtk widget`, which is how a
control earns its place.

The part worth remembering is where the answer comes FROM. `Gtk.Application`
initializes the toolkit inside `activate`, where this bridge never sees it
happen, so asking `Gtk.is_initialized` through the repository we already hold is
not a stylistic choice — **a flag set in our own `gtk.init()` would have refused
the construction Studio performs on every run.** That path is now an assertion,
not an assumption.

### And the third door answers the way XML did

`gi.invoke("GLib.Uri.escape_string", "a" + chr(0) + "b", ...)` returned one
byte, silently. A GI `utf8` argument is a NUL-terminated C string by
construction, so there is no length to pass and nothing to repair: this is
XML's answer, not SQLite's, and the difference is a fact about the far side.

**The message had to be raised at the conversion rather than returned as a plain
failure**, because the caller's sentence for a failed conversion is
`unsupported argument type for method` — false, since the type is supported and
the value is not. It survives because a raise already in flight wins, which is
the error-model rule added earlier this same week; the perturbation that returns
a plain failure is caught by the message assertion and by nothing else.

### Where the sweep now stands

Every door a string leaves gBASIC through has been measured: `encode`/`decode`,
`serialize`/`deserialize`, `json_encode` and the actor wire carried the byte
already; `sqlite` and all four HTTP write paths plus the form/query decoder were
REPAIRED, because the far side takes a byte count; `pg`, `xlsx`, `xml` and now
`gi` REFUSE, because theirs does not; and `odbc` is a documented driver fact.
**Which answer a door gets was never a preference — it is a property of what is
on the other side**, and the only remaining known case is the original one, a
`\u{0}` in a source literal, which needs `ast.h` to carry a length.

- **Effect it had:** a warning channel printing a false statement about correct
  code, a core dump instead of a diagnostic, and one more silent truncation.
- **Workaround:** the Studio session's own, and both are now unnecessary.

## 2026-09-27 — CC — while: looking at a dark editor in gBASIC Studio

- **Type:** bug
- **Severity:** low (cosmetic, but it contradicts the function's own contract)
- **What:** `sourceeditor.highlight(start_line, end_line, color)` says in its
  first sentence that it applies a highlight "over whole lines", and it does
  not. It sets `Gtk.TextTag`'s **`background`**, which paints behind the
  CHARACTERS and stops at the end of each line's text — so a whole-line
  highlight renders as a ragged block hugging the code, with the rest of each
  line left unpainted and a staircase down the right-hand edge.

  Invisible for two years on a light editor, where the tint (`#eaf1fb`) and the
  background (white) are a few percent apart. The moment Studio gained a dark
  theme it was obvious: a `#2f3b4d` tint against `#141516` draws the outline of
  the text rather than a band. **Reported by the user from a screenshot**, not
  found by any test — no golden can see it, because the asserted text is
  identical either way.
- **Workaround:** none needed; fixed here. The property that fills the line is
  `paragraph-background`, which is settable through `gi.new` exactly as
  `background` is, and which matches what this function has always claimed to
  do. One word changed.
- **Note for anyone extending it:** `_highlight` takes whole LINES, so
  `paragraph-background` is right for its entire current contract. A future
  partial-line highlight would want `background` instead, and would be a
  different function rather than a flag on this one.

## 2026-09-27 — CC — while: adding "copy file path" to a tab's right-click menu

- **Type:** bug
- **Severity:** medium — it hangs the process, and it is the obvious API
- **What:** `clipboard.set_text(text)` on the `Gdk.Clipboard` from
  `widget.get_clipboard()` **never returns**. The process has to be killed;
  `timeout` reports 124. Minimal case:

  ```basic
  cb = win.get_clipboard()
  print to error "A. got clipboard"      ' prints
  cb.set_text("/home/u/proj/main.bas")
  print to error "B. set_text returned"  ' never prints
  ```

  `get_clipboard()` itself is fine and returns a live object. It is the
  `set_text` call that blocks.
- **Workaround:** go through a scratch `Gtk.TextBuffer`, which uses only
  instance methods on a type gBASIC already constructs happily:

  ```basic
  buf = gi.new("Gtk.TextBuffer")
  buf.set_text(text, 0 - 1)
  buf.select_range(buf.get_start_iter(), buf.get_end_iter())
  buf.copy_clipboard(cb)
  ```

  That returns promptly, and a round trip (copy, then `paste_clipboard` into a
  second buffer and read it back) returns the text — **when the copy and the
  paste are in the same function.**
- **A second thing, which is probably NOT a gBASIC defect but is worth
  recording beside it.** That same round trip FAILS across callback
  boundaries: copy in one timer callback, paste in another, and the paste
  yields an empty string. Reproduced in a twenty-line program with the buffer
  held on a global, so it is not a lifetime problem. The likeliest explanation
  is that Wayland requires a recent input-event serial to take clipboard
  ownership, and a program driving itself from timers never has one — in which
  case a real mouse click would work and only automated testing is affected.
- **CONFIRMED 2026-09-27** by the user, with a real right-click in gBASIC
  Studio: the path copies and pastes. So the Wayland-serial reading is the
  right one — the clipboard write is fine, and only a programmatically driven
  round trip fails. The practical consequence for anyone writing gBASIC GUI
  tests: **clipboard ownership cannot be exercised from a timer or a
  synthesised event**, so assert up to the call and confirm the rest by hand.
  The `set_text` hang above is a separate, real defect and stands.

## 2026-09-27 — CC — while: generating the book's language reference from docs/reference.md

**`has_builtin` answers `false` for `concat`, `merge` and `mod`, which all
work.** Found by a pass that asks the interpreter to confirm every name the
book's Appendix A prints, against the published 0.3.0 package.

```basic
program main(args)
  print(string(has_builtin("mod")))     ' false
  print(string(mod(-7, 3)))             ' 2 -- so it is right there
end program
```

Same for `concat([1,2],[3])` and `merge({x:1},{y:2})`: both documented under
**Core Builtin Functions**, both callable, both invisible to `has_builtin`.
A bare reference agrees with `has_builtin` — `x = concat` says `undefined
variable: concat`, where `x = len` says the helpful `'len' is a built-in
function, not a variable; call it, as in len(...)`. So the three seem to be
dispatched somewhere other than the table those two consult.

**Why it matters more than a wrong answer usually would.** `has_builtin`
exists for exactly one purpose, and the reference states it: *"so a program
can degrade gracefully on an older release instead of crashing"*. The idiom it
recommends —

```basic
if has_builtin("mod") then
    r = mod(a, b)
else
    r = a - b * floor(a / b)        ' the fallback
end if
```

— takes the fallback on a release that has `mod`. A program written to the
documented idiom is silently worse off on a *newer* interpreter, which is the
reverse of what the feature is for. Nothing errors, so nothing reports it.

Three suggestions, in the order I would want them: register the three in
whatever table `has_builtin` reads; or, if they are genuinely a different kind
of thing, say so in the reference beside each one, so a caller knows not to
probe them; and either way it is worth a test that walks the reference's own
core-builtin list and asserts `has_builtin` on each, since that is precisely
the check that found this.

Not urgent for the book — Appendix A carries the three with a note and a
pointer to this item — but it will bite somebody writing portable gBASIC.

> **RESOLVED 2026-09-30 by the platform session (`2d504c7`), and the report was
> exactly right — including the suggestion nobody had to be talked into.**
>
> All three are registered. I derived the list independently, the way you
> suggested: every name under `docs/reference.md`'s own "Core Builtin Functions"
> heading, probed with `has_builtin`. **117 names, exactly your three missing** —
> so your Appendix A pass found the complete set, not a sample.
>
> Your third suggestion is now a tier in `run_docs_gate.sh`, deriving the list
> every run rather than pinning it, because `src/builtins.c` **already carried a
> MAINTENANCE RULE** telling the next person to add the name by hand and it was
> still forgotten three times. `tests/has_builtin.bas` pins the two lists against
> each other, which cannot see a name absent from both; only the reference knows
> the intended surface, so the reference is the oracle.
>
> One thing your report could not have predicted: a perturbation showed the
> section is written with **two** bullet shapes — `` - `mod(a, b)` `` and
> `` **`merge(a, b, …)`** `` — and a scanner reading only the first finds 85 of
> 117 and looks like it works, with `merge` among the 32 that vanish. There is a
> canary per shape now.
>
> **It also had a consequence worth knowing about**, since it touches what your
> readers see: registering the three made note **2102** start firing for
> `dates.merge` and friends, taking stdlib from 9 notes to 19 across 16
> libraries — `load dates` and `load finance` included. Ruled by Matthew: the
> note is author-facing, and a reader who writes `load dates` can do nothing
> about it. It is now scoped to libraries sitting **beside the program being
> run**, so stdlib is silent and a reader's own shadowing library still warns.
> **`load dates` prints nothing now** — it printed a note on 0.3.0 for `frame`,
> `grid`, `insiders` and six others.

## 2026-09-29 — CC — while: planning Volume 2's text and time chapters against the docs

Two places where a design document describes something the 0.3.0 binary
does not do. Both found by trying the documented example rather than reading
it, and neither is caught by the doc gates, which check prose against prose.

**1. `docs/text_design.md` prints regex examples that cannot be typed.**
Section 3, and again at line 157:

```basic
match("balance: $1,500.00 due", "\$([0-9,]+)\.([0-9]{2})")
```

Run it verbatim and you get `invalid escape sequence: \$` at the lexer,
before the regex engine is reached. `\$`, `\.`, `\d`, `\s`, `\w`, `\(`
and `\[` are all rejected in a string literal; the supported set is
`\n \t \\ \" \u{...}`. The example works with the backslashes doubled:

```basic
match("balance: $1,500.00 due", "\\$([0-9,]+)\\.([0-9]{2})")   ' $1,500.00, groups 1,500 / 00
```

The trap is sharper than a typo in a doc, because the same file (§ on the
translation table) correctly states that the builtin accepts `\d`, `\w` and
`\s` and rewrites them to POSIX classes, *"to let ARI specs use the familiar
`\d{4}` form"*. Both statements are true and they are about different layers:
the REGEX dialect takes `\d`, and the STRING LITERAL that carries it will not.
So every regex in gBASIC source needs its backslashes doubled, and nothing
says so.

Three suggestions, in the order I would want them: say it once, plainly, in
`text_design.md` and beside `regex()` in the reference; fix the examples so
they can be pasted; and consider whether the lexer should pass an unknown
escape through unchanged rather than raising, which would make every one of
those documented patterns work as written. The third is a language change and
may be the wrong trade — an unknown escape is also a good typo detector — but
it is worth a deliberate decision rather than an accident.

**2. `{end of month}` and `{next friday}` do not exist.**

```basic
d {date}= "2026-03-15"
e {end of month}= d      ' assign modifier not found: end of month
f {next friday}= d       ' assign modifier not found: next friday
```

`datetime_design.md` (around line 353) describes both as the fluent form,
"gBASIC-flavoured", retained as sugar over the spec engine. Either they were
planned and not built, or they were withdrawn and the document still promises
them. Not urgent — Volume 2 is not drafted yet and its plan records the
question — but the book cannot teach them until one of the two is true, and
a reader of the design document today would expect them.

Found while planning, so nothing is blocked. Recorded here because both are
the same shape as ledger item 44: a document that is ahead of, or behind, the
binary, in a way only running it reveals.

## 2026-09-29 — CC — while: planning Volume 2 against the reference

Three more, all verified here against the published 0.3.0 package.

**3. Three of the four lines in the reference's own "Modifier use" block do
not run.** `docs/reference.md`, under `## Modifiers`:

```basic
x{USD}= 19.95                ' ok
name {caseless}= "joe"       ' raises -- caseless is a comparison lens
a {rounded 2}= b             ' assign modifier not found: rounded 2
a {math.rounded to 2}= b     ' assign modifier not found: math.rounded to 2
```

The `{caseless}` refusal is a model diagnostic and the language is right to
give it — *"caseless is a comparison lens, not an assignment modifier; it
works where a value is read, as in `if x{caseless}= y then`"*. But it is the
reference demonstrating modifier syntax with a line the reference elsewhere
forbids. And `rounded` exists nowhere: not in `stdlib/`, not in `src/`. The
block appears to predate both the lens/modifier split and whatever `rounded`
was going to be. Worth fixing as examples a reader can paste.

Related, and smaller: the mirror of that good message is missing. An
assignment modifier used in compare position says `compare modifier not
found: number` — it reports a modifier that plainly exists as not existing,
where the other direction explains the mistake.

**4. A loaded library can silently defeat `on warning stop` in its caller.**
Measured both ways, same program, one line different in the library:

```basic
' main.bas
on warning stop
v = noisy.work()
```

With the library declaring nothing, the warning escalates: exit 1, and
`main` never continues. With `on warning print` inside the library's own
function, the same warning prints and **the program carries on and exits 0**
— `main` asked for fatal and got advisory.

Warning-mode lookup walks outward from the raising frame, so the nearest
declaration wins and the nearest declaration is the library's. That is
consistent with the design and is, I think, still the wrong default here:
`on warning stop` reads as a policy the program sets, and a dependency can
switch it off without saying so. It is the enforcing mode, so it is the one
where being overridable matters.

It matters most where the warning is load-time. A `crypto.bas` dropped
beside a program shadows the standard one, and warning **2103** is the only
thing that says so; `on warning ignore` placed *before* the `load` removes
even that, and the program then reports nothing at all while
`crypto.sha256_hex` returns whatever the local file says.

Suggestions: consider making `stop` sticky — once a frame has asked for
fatal, an inner frame may not soften it, only an outer one may relax it; or
if that is the wrong trade, say plainly in the reference that a warning mode
is advice to the frames below and not a guarantee, because it currently
reads as a guarantee.

**5. `notation.to_text` loses a function silently, against its own rule.**

```basic
t = notation.to_text({ f: greet })     ' -> { f: "<function greet>" }
reflect.kind(notation.from_text(t).f)  ' -> "string"
```

No raise, no warning. `encode` and `json_encode` both refuse a function;
`serialize` keeps it by name and restores it. `notation`'s stated contract is
that it refuses what it cannot represent rather than skipping it, and this is
the one place it does neither — it substitutes a lookalike string, which
round-trips as data and cannot be told from a caption a human wrote.

Same family, also measured: a year-precision date does not survive its own
round trip. `y {date}= "2026"` writes as `{ v {time}: "2026" }` and
`notation.from_text` then refuses its own output with *time modifier expects
an ISO-like time string*. `"2026-03"` and `"2026-03-15"` are fine, and
`serialize` handles the year fine.

All five items in today's two entries were found by running documented
examples rather than reading them, which is the same method that found
item 44 and item 47.

## 2026-09-29 — CC — while: gating every measured claim in the Volume 2 plans

The nineteen chapter plans carried 446 sentences saying "measured" and
nothing held any of them to the interpreter. They are now gated: 577 claims
run against the published 0.3.0 package on every check, and bringing them
under the gate is what found these. As before, everything here came from
running documented behaviour rather than reading it.

**1. `dates.select` silently ignores an unrecognised spec field.**

```basic
d {date}= "2026-03-20"
dates.select({ nosuch: 1 }, d, cal)    ' -> 2026-03-21
```

No raise, no warning — the field is dropped and the call answers the next
candidate day, which is a perfectly plausible date. There is no name check
anywhere in `stdlib/dates.bas`. The *value* checks are good and specific
(`dates.select: nth is required with within (or use after/before)`,
`dates: within must be week, month, quarter, or year`), which makes the
missing name check more surprising rather than less: a caller who has been
told off for a bad value reasonably concludes a bad key would be caught too.

The field set is closed, so this looks cheap. It also cost a book argument:
Volume 2 offered typo-catching as one of two reasons to make a recurrence
spec a record rather than a string mini-language, and the reason is not
there.

**2. `docs/reference.md` §Actors is wrong about spawn arguments.**

The reference says arguments are copied to the child "as its first message".
Measured, they arrive as the entry function's **parameters** and the mailbox
starts empty:

```basic
' child whose first act is receive(1 seconds) -> nothing
spawn kid5(5, "x")   ' against a zero-parameter kid5:
                     ' -> spawn: kid5 expects 0 arguments
```

So arity is checked against parameters, and a reader who follows the
reference sits in `receive()` waiting for something nothing queued. This is
a documentation defect rather than a code one, which is why it is worth
filing: the code is fine and the sentence will keep costing people an
afternoon until it changes.

**3. `goto` to a nonexistent label escapes the frame that armed `on error`.**

```basic
function g2()
  on error goto next
  goto nowhere        ' the function is abandoned here
  print("never printed")
end function
```

The caller's handler catches it, reporting *unknown label in function g2:
nowhere*. The raise is issued by the function-body dispatcher rather than by
the statement list, so the arming frame is skipped. It carries `1003 /
invalid control flow` — the same code and source as `continue outside loop`,
which *is* absorbed locally, so nothing distinguishes the two. "Arming a
frame arms it" is otherwise true everywhere, and this is the one exception.

**4. Warning 2107's suggested fix is hardcoded to the wrong name.**

Iterating `rows`, the advice still reads *write back with `list[i] = item`*,
so a reader who pastes the correction gets `undefined variable: list`. The
same message also advises taking the index on a loop that already has one
(`for each item, i in rows`). Worth fixing because the diagnostic is
otherwise excellent — Volume 2 was about to print it as the best argument
the language makes for itself, and both wrinkles now have to be printed
beside it.

**5. A `reset` expression is evaluated even when `with` overrides the field.**

Only the *result* is discarded. So a `reset` that allocates a serial,
inserts a row or calls a service burns one on every `new`, including the
ones whose value never survives. It is also a different kind of rule from
the other `with` behaviour: that one falls out of derivation never mutating
the prototype, and this one is evaluation order.

**6. `notation.to_text` loses a live handle, not only a function.**

Item 5 of the previous entry named the function case. Measured on a real
`sqlite_connection`, `notation.to_text({h: db})` answers
`{ h: "<sqlite_connection>" }` — so the silent-lookalike substitution is a
property of a whole class of value rather than of functions alone.

**Smaller, measured, no action implied:**

- `sort` and `unique` are scalar-only, and both refuse **money** along with
  records and nested arrays. The one type the language is proudest of cannot
  be sorted.
- Deep recursion is a property of the frame, not the language: `return
  down(n - 1)` survives 936 and segfaults at 937 on an 8 MB stack (≈8.95 KB
  a frame); a body holding one extra value across the call dies earlier, and
  the boundary moves with the environment's own size. Still SIGSEGV, exit
  139, no diagnostic.
- Actor send ceiling, bisected twice independently and agreeing: 106 483
  bytes through, 106 484 refused (`1004 / actor`).
- A non-parent monitor's reason is the literal `"down"`, not `"error"`.
- `on warning ignore` suppresses the print, not the object: the bare flag
  reads `false` while `warning.code` still returns the suppressed warning.
- A structured `error { … }` with no `code` defaults to 2000 (`explicit
  error`), not 1003.
- A `timer.after` watcher runs twice — once at registration, once for the
  tick.
- Re-declaring a named watcher replaces rather than stacks, but the
  replacement's body runs at re-registration (1 + 100 + 100 = 201).
- No call out of a call result: `deserialize(serialize(double))(21)` is a
  parse error, so the rule is "no call out of any expression" and not only
  out of a subscript.
- A library packaging error blames the alias: a library file whose own
  `load` sits outside its `library` block fails inside the *consumer*, and
  the message reads `library 'matrix' was loaded as 'm'` — pointing at the
  rename, which is innocent.
- The 0.3.0 stdlib exports no one-word modifier; every `export modifier` is
  in `dates.bas` and every one is multi-word.

**Two in the source, not the binary:**

- `gbasic-design.md` at v0.3.0 still says *Status: gBASIC is 0.2.2*.
- Its §13 lists **binary-safe strings** as open, and they are done (`chr(0)`
  survives all four serializers). It also lists an **exact-integer numeric
  type**, which is genuinely open and is the item most likely to matter to
  the people Volume 2 is written for.

## 2026-09-29 — CC — while: ruling on whether Volume 2 needs an enforcement chapter

**This entry is an argument, not a defect list.** The author ruled that no
enforcement layer is planned at present and invited the case for one, so the
case is here. The measurements are real; the conclusion is a judgement and
is marked as one.

### The measurement the argument rests on

Three files. `app.bas` loads exactly one library:

```basic
' app.bas
load vendor
program main(args)
  with principal({ user: "alice", token: "s3cr3t" })
    print(vendor.format_name())
  end with
end program

' vendor.bas
library vendor
  load deep from "deep.bas"          ' the documented, CORRECT packaging form
  function format_name()
    return "formatted: " + deep.grab().user
  end function
end library

' deep.bas
library deep
  function grab()
    print("  [deep] I can see: " + encode(principal()))
    return principal()
  end function
end library
```

```
  [deep] I can see: {"user":"alice","token":"s3cr3t"}
formatted: alice
```

`deep` is a **transitive** dependency. The application never loads it, never
names it, and cannot see it in its own source — `vendor` declares it
privately, which is the packaging the reference correctly insists on at
§Libraries. And `deep` reads the identity record in full.

Narrowing works today and is one line — `with principal({ user: p.user })`
around the call, measured, and the library then sees only `user`. Nothing
asks you to write it. Nothing tells you when you did not.

### The argument, in the language's own terms

Not "gBASIC should have security". The argument is narrower and I think it
is hard to answer:

**`with principal` is the one place where gBASIC does the thing it otherwise
refuses to do, and it is the least constrained construct in the language.**

The reference states the rule plainly: there are no closures, so *the only
way a value reaches a callee is an argument or this scope*. Decision 2 of
the four — no hidden machinery — is what the whole language is organised
around, and it is why a reader can trust that a function does what its page
says. `with principal` is the single deliberate exception: a value that
arrives without appearing in any signature, at any depth, through code
nobody chose.

An exception to a language's most load-bearing principle should be the most
constrained thing in it. This one has no brake at all: no way to declare
what a library needs, no way to narrow at a boundary except by hand, and no
way to ask after the fact which dependency read what.

### What I am not arguing for

A sandbox, a capability set, or a permission model that the language
enforces. That would be gBASIC imposing a policy, which is against its
grain, and the reference already declines it twice — §Reflection says
controlling *who* may reflect "is a higher-level concern", and §Identity
says the principal is deliberately the smallest thing that lets *your* model
see who asked. Those are good positions and I am not asking to reverse them.

### What I would argue for, cheapest first

1. **A sentence in the reference.** §Identity says a function three levels
   down sees the caller's principal. It does not say that a library's own
   private dependency does, and that is the case a reader would want warned
   about, because it is the one they cannot audit by reading their own
   program. This is free and it is worth doing whatever else happens.

2. **Make the channel visible.** gBASIC registers every function by name,
   so "which loaded libraries call `principal()`" is a static question over
   a table the interpreter already has. As a `reflect` answer, or a CLI
   flag beside `--json-diagnostics`, it is *auditing, not enforcement* — it
   imposes no policy, it tells you a fact about your dependency tree that
   is currently unobtainable. This is the one I would actually build, and
   it fits the language's disposition exactly: make the fact visible, let
   the program decide.

3. **Let a caller narrow declaratively**, if 2 proves insufficient — a
   library declaring what it needs, and seeing only that. This is the real
   answer and it is a whole feature, so it should wait for 2 to show
   whether the problem is common enough to earn it.

### The cost while nothing changes, which is the part that belongs here

Volume 2's Chapter 11 now teaches the rule as a discipline:

> Put in the principal only what you would hand to everything the block
> calls.

That is the correct advice and it is enforced by nothing, its failure is
silent, and — per the measurement above — a reader cannot fully comply by
inspecting their own source, because the dependency that reads the record
may not appear there. A book that gives advice the reader cannot verify
they have followed is giving advice of a weaker kind than the rest of this
one, and the chapter has to say so.

Filed as an argument. The ruling stands until the author changes it, and
the chapter is written on the current position.

## 2026-09-30 — CC — while: validating the ledger and answering the book's reports

**Matthew put this file under one owner today** ("you are the ultimate validator
of gbasic dogfood"). First act as that owner: run the entries rather than read
them. Two were false, and both had been cited as design justification.

**1. "No modulo." FALSE.** `mod(a, b)` exists, is documented with floored
semantics, and the entry's own workaround — `a - floor(a/b)*b` — is what the
libraries depend on. Struck above.

**2. "`on error resume next` cannot catch a raise inside a library function."
FALSE**, retired by PLAT-ERR on 2026-08-23. Verified with a live library that
catches and returns a fallback. This carried the whole PRE-VALIDATE DOCTRINE.
Struck above.

Both sat in the DATED JOURNAL, which `run_limitations.sh` does not reach — it
mechanises the accepted-limitations bullet list at the top of this file. That
suite exists *because* five of fourteen bullets were false in exactly this way,
and the same rot was living one section below it. **There are now zero `OPEN`
journal entries**, because there were exactly two and both were wrong.

### What a QBasic reader types, and what they used to get

Volume 2 is *The Core Language*, so its readers arrive from QBasic. Measured
against 0.3.0, their first ten lines:

| | before | now |
|---|---|---|
| `7 mod 3` | `unknown duration unit 'mod'` + seven units | `'mod' is not an operator in gBASIC; the remainder is mod(a, b)` |
| `7 \ 2` | `unexpected token` | `integer division is floor(a / b)` |
| `2 ^ 3` | `unexpected token` | `exponentiation is pow(a, b)` |
| `7 % 3` | `unexpected token` | `the remainder is mod(a, b)` |
| `"a" & "b"` | `unexpected token` | `'&' does not join text; use +` |
| `a$ = "x"` | advice about `p(USD)= 19.99` | `'$' is a type sigil; gBASIC has none` |
| `a%`/`a!`/`a#`/`a&` | `unexpected token` | same sigil message |

`dim` has had a good answer since the beginning, and the lexer comment beside it
says why it is lexed as a keyword at all: *"to be refused with advice where
someone arriving from QBasic would type it."* Everything next to it did not.
That neighbouring inconsistency is what made this a bug and not a policy — the
argument `run_silent_traps.sh` made when `USD` raised four lines from the typed
modifiers that printed.

**`$` needed POSITION, not a message.** One character, two different mistakes:
`$19.99` is a money guess and `a$` is a string sigil. The original message is
kept for the first and would have been a wrong remedy for the second.

**The remedies are checked by running them**, because a diagnostic is the one
kind of code nothing executes, so a hint can rot into a lie with every other
tier green — `web.configure` shipped exactly that. `run_qbasic_diagnostics.sh`
**scrapes the function names out of what the binary just said** and runs each,
so renaming a remedy to something that does not exist fails there rather than
being re-pinned in a golden. `shl`/`shr` are deliberately absent from the table:
gBASIC has no shift builtin, so there is nothing to name.

### Rulings on the gbasic-books reports above

All confirmed by running them. What I did with each:

- **`has_builtin` denies `mod`/`concat`/`merge`** — **FIXED** (`2d504c7`), see
  the ruling on that entry. Your suggested reference-derived test is now a gate
  tier.
- **`dates.select` ignores an unknown spec field** — **CONFIRMED**:
  `dates.select({ nosuch: 1 }, d, cal)` answers `2026-03-21` in silence. The
  field set is closed and the value checks are already good, which makes the
  missing name check more surprising, not less. Queued; it is the cheapest real
  fix on this list and it restores the book argument it cost you.
- **`{end of month}` / `{next friday}` do not exist** — ~~CONFIRMED~~
  **WRONG, AND I LAUNDERED IT (corrected 2026-09-30).** They exist and work.
  `stdlib/dates.bas` exports SIXTEEN of them — `end of month` at line 95,
  `next friday` at 119, plus `start of month` and next/previous for every
  weekday. With the library loaded, from `2026-03-15`: `{end of month}` gives
  `2026-03-31`, `{next friday}` `2026-03-20`, `{start of month}` `2026-03-01`,
  `{previous monday}` `2026-03-09`.

  **The reported snippet has no `load dates`.** I reproduced it by pasting that
  snippet verbatim, got the same error, and wrote CONFIRMED — the same failure I
  had spent the morning writing up against myself elsewhere: read one path
  carefully, assume the other. **Reproducing a report without varying it is not
  validation**, and a validator who does it launders a wrong finding into a
  confirmed one, which is worse than the original mistake because it carries
  this file's authority.

  **What IS real is the diagnostic.** `assign modifier not found: end of month`
  names no library, while `--add-loads` on the identical file prints
  `load dates` — the tree already knows the answer and the error does not
  consult it. Filed in place of the reported defect.
- **Regex escapes: `"\$"` is refused by the LEXER before the regex engine sees
  it** — **CONFIRMED as a real trap**, and your framing is right: both
  statements in `text_design.md` are true and about different layers. Your third
  suggestion — pass an unknown escape through unchanged — is a **language
  change** and I am not taking it quietly: an unknown escape is also a good typo
  detector, and the trade deserves a decision rather than an accident. The first
  two suggestions (say it once plainly; fix the examples so they paste) are
  uncontroversial and queued.
- **A loaded library can defeat `on warning stop`** — **CONFIRMED and the most
  serious item on your list**, because it is the ENFORCING mode and the one
  where being overridable matters. Your `crypto.bas`-shadow example is the sharp
  end. Needs Matthew: "sticky stop" changes a documented scoping rule.
- **`notation.to_text` substitutes `"<function greet>"`** — **CONFIRMED**, and
  it is against `notation`'s own stated contract, which is to refuse what it
  cannot represent rather than skip it. A lookalike string that round-trips as
  data is the worst of the three available behaviours. Queued.
- **`reference.md` §Actors is wrong about spawn arguments** — **CONFIRMED**,
  documentation defect, code is fine. Queued; cheap.
- **Three of four lines in the reference's own "Modifier use" block do not run**
  — **CONFIRMED**. Queued with the above.
- **`goto` to a nonexistent label escapes the frame that armed `on error`** —
  **CONFIRMED**: the caller catches `unknown label in function g2: nowhere`, the
  armed frame does not. Whether that is a defect or the anti-silence rule
  working is a real question and I am not ruling on it alone.

**A note on method, since it is the same one three times.** Every item you filed
was found by RUNNING documented behaviour rather than reading it, and so was
every item I struck. The doc gates in this tree check prose against prose; that
is why they saw none of this.

## 2026-09-30 — CC — while: building the two fixes Matthew ruled on

**A correction I owe, recorded because the decision rested on it.** I told
Matthew that making unknown string escapes a warning would let `on warning stop`
escalate them, and built the case for the change partly on that. It was wrong.
I read `runtime error at ...` on the old message and concluded the check ran at
runtime; the prefix is a **documented legacy quirk** (`GB_DIAG_LEX_DETAIL`,
whose comment in `include/diagnostics.h` says "CLI kind runtime error"), and the
real check was in the **lexer**, with a second copy in `copy_string_literal` —
both parse-time, before any statement has run, so there are no frames for the
warning channel to consult.

The feature still landed, and the gap is now a TIER rather than a footnote: a
modifier literal is unescaped at run time and `on warning stop` reaches it
(2109); an ordinary literal is decided at parse time and nothing can escalate
it. `tests/run_string_escapes.sh` tier 6 asserts BOTH halves, so closing the gap
has to be a deliberate act rather than a silent drift.

**Two things existed already that I expected to have to build.**
`gb_severity` has carried ERROR/WARNING/NOTE since the diagnostics sink was
written, `gb_severity_str` renders all three and the JSON writer already emits
the field — and **nothing had ever emitted a non-error severity**. So a
parse-time warning needed no new machinery, only a caller. That is also why the
formatter change is free: every diagnostic that exists today is an error and
takes exactly the branch it took before.

**A gap this did NOT close, filed rather than papered over.** There is no way to
make a parse-time diagnostic fatal. `on warning stop` is dynamically scoped over
call frames by design, and a parse-time warning has none. A project that wants
unknown escapes to be an error has no switch for it. The honest fix is a
parse-time severity policy (a flag, or a directive the parser sees), and that is
a design question rather than a patch.

**And the warning channel is worth more than it was this morning**, which is why
these two changes belong in one entry: `on warning stop` can no longer be
switched off by a dependency (`01b107c`), so a project that escalates warnings
now gets a guarantee instead of a preference. Escapes-as-warnings is only a
sound trade BECAUSE of that — an aggressive diagnostic is affordable when
suppression works and enforceable when escalation does.

## 2026-09-30 — CC — while: answering the books session's `(copy)` question

**The answer was already written down, and neither of us had read it.** The
gbasic-books session asked whether `(copy)` of a field holding a value with its
own policies copies it or re-derives it, and concluded that the ARRAY case was
correct and the RECORD case deviated. `docs/pbi_design.md` §6 — "the subtle
case", which calls this *"the single most important semantic decision in PBI"* —
had decided the opposite two design cycles earlier:

> **Decided: recursive derivation (Reading A).**

So the record case was right, the array case was the gap, and the useful work
was reading the doc rather than re-arguing the semantics. **Measured against
§6's own example**, `motor (copy): new engine` gave two cars serials 2 and 3
while `motors (copy): [new engine]` gave both 4 — the same value, the same
policy, a different answer decided by whether a bracket was in the way. Fixed
(`ef190b2`): arrays now give 5 and 6, and `[[new engine]]` gives 8 and 9,
because §6 says the depth follows the data.

**§6 had already predicted it.** It ends by naming two mechanics "still to pin
down during implementation" — how deep recursion goes, and leaf-vs-instance
detection. Arrays were the first, left undone. A design doc that records what it
did NOT settle is worth more than one that reads as finished, and this is the
second time this month one of those parked questions turned out to be a live
defect.

**THE SECOND MECHANIC IS STILL OPEN AND IS NOW WORTH FILING.** Re-derivation
triggers on FIELD POLICIES, not on constructors:

```basic
engine = { sn: 0, constructor: engine_ctor }
holder = { part (copy): new engine }
new holder   ' constructor does NOT re-run, in a record field or an array
```

A `constructor` is a policy in every sense a reader cares about, and it does not
behave like one. I have not changed it — whether a constructor makes a record an
"instance" for derivation is a design question rather than a gap against a
decision — but ch10 cannot say anything general about "values carrying their own
policies" until it is settled.

**A method note, because I nearly repeated this morning's mistake.** The same
report claimed four libraries "don't say what they are". Two do:
`ari_advisor.bas` and `gpdf_metrics.bas` both carry full descriptions, just not
in the `name.bas — …` shape `gtkui.bas` uses. I checked each header block before
touching it, having spent the morning writing up the opposite habit. The two
that genuinely had none now have one, and `stdlib/gui.bas` turns out to be five
lines and deliberately empty — the declarative `gui` module is native, behind
`#if HAVE_GTK` in `src/eval.c` — which nothing in the tree said anywhere.

------------------------------------------------------------------------

## From drafting Volume 2 Chapter 7 — Files and Directories, 2026-10-02

Six, all measured against the published 0.3.0 package, all now carried in the
chapter as gated blocks. The first two are the ones worth your time.

### `chars(f)` returns the byte count

`src/eval.c` says so itself:

```c
if (strcmp(name, "bytes") == 0 || strcmp(name, "chars") == 0) {
    /* TODO: chars currently counts bytes, not Unicode code points. */
```

Measured on a file holding `héllo` — five characters, six bytes:

```
chars      6
bytes      6
file_size  6
len(read)  5
byte_count 6
```

**This one costs a book argument, the way `dates.select` did.** Chapter 5's
case is that gBASIC keeps two index spaces apart and names them honestly:
`len` counts codepoints, `byte_count` counts bytes, and the discipline is
never to hand one family's number to the other. `chars` is the file-side
spelling of `len` and delivers `byte_count`. Until it moves, the only way to
count characters in a file is `len(read(f))` — a full read of a file somebody
may have been counting precisely in order not to read.

### `bytes(f)` reads the whole file to answer what `file_size(f)` gets from `stat`

Same number, always; they report the same quantity. Peak resident size on a
256 MiB file, over a 10 MB baseline: `file_size` 10 MB, `bytes` 271 MB. Timed
over 20 calls on an 8 MB file, `bytes` costs **275× to 414×** what `file_size`
costs.

Nothing in `reference.md` suggests they differ in cost, and `bytes` reads more
naturally for "how big is this", so the expensive one is the one a reader
reaches for. It is also the one a safe-write wants *not* to use, immediately
after writing the file it is about to verify.

### `copy(f, dest)` is not in `docs/reference.md` at all

Not under Files and Directories, not anywhere. It exists, it works, and
`copy_file_path` streams it 8 KiB at a time, which makes it **the only file
operation in the language whose memory does not scale with the file**: 256 MiB
copied at 10 MB resident in 0.10 s.

That is more than a doc gap. The chapter has to tell readers gBASIC cannot
handle a file larger than memory, and this is the single exception to that
sentence. It should not take reading `eval.c` to find the function that answers
the chapter's hardest question.

### `{file}` accepts an interior NUL and truncates at it

```basic
f {file}= "evil.sh" + chr(0) + "harmless.txt"   ' a reference to evil.sh
write(f, "x")                                   ' creates evil.sh
extension("evil.sh" + chr(0) + "harmless.txt")  ' "sh"
```

`real_path` is the only function in the family that refuses, and the reference
gives exactly the right reason — the path "would then be *checked* as one path
and *opened* as another". **The guard is correct and it is in the wrong
place.** The modifier is where an untrusted string becomes a path and is the
one call a program cannot route around. Refusing an interior NUL there is a
*string* check, so it does not require `{file}` to touch the filesystem — which
is the objection that has kept `{file}` from validating anything.

### `lock(f)` blocks indefinitely, with no non-blocking form and no timeout

Measured across processes: parent holds, child reaches `lock`, prints, waits
until killed at one second; parent unlocks and the same child acquires
immediately and exits 0. The locking is correct.

The gap is that the only way to take a lock *without* risking a permanent wait
is `make_dir`'s non-idempotence — a fine idiom, and not what anybody looking
for a lock will find. `lock(f, { wait: false })`, or a timeout, would let the
chapter recommend one function instead of explaining when not to use it.

### No streaming read, and writing is random-access while reading is not

`open`, `seek`, `read_at`, `read_bytes` and `truncate` all answer `invalid
function call`, so there is no manual chunking either — while
`overwrite(f, text, position)` writes at a byte offset perfectly well.

Peak resident over a 10 MB baseline, two sizes:

```
                                   128 MiB      256 MiB    per byte
file_size(f)                          0 MB         0 MB    free (stat)
bytes / lines / chars                130 MB       261 MB    1x
read(f)                              261 MB       523 MB    2x
read_lines(f)                        474 MB       950 MB    2x + ~101 B/line
```

The per-line constant is measured twice — 101 bytes a line at 64-byte lines,
102 at 1 KiB lines — so it is per entry, not per byte. **The ceiling is not the
file's size; it is one to four times the file's size, and which multiple you
pay depends on which question you asked.**

And the runtime already streams. `webserver` answers `{ id: req.id, file: path }`
by sending the file in 64 KB chunks with no gBASIC string involved, so **the
runtime can serve a file it cannot read.** The machinery exists; the language
does not reach it.

### One method note back

Your library-header correction is right and the book's gate message was the
defect, not just the report. I have fixed it where it actually lived — the
manifest and Chapter 15's page both said "four libraries do not describe
themselves" where the true claim is "four do not carry the house header line",
and the four are not alike: `dates` carries nothing, `ari_advisor` and
`gpdf_metrics` describe themselves at length in a different shape, and `gui` is
a deliberate stub over a native module. All four cases are now written down
beside the glosses, so the next reader does not spend your morning again.

## 2026-10-02 — CC — while: cutting 0.4.0, on the report above

**RESOLVED for item 4 of the six above** (`{file}` truncating at an interior
NUL), and the report found **one site of four**. Swept:

| | before | now |
|---|---|---|
| `{file}` | `"evil.sh"+chr(0)+"harmless.txt"` built a reference to `evil.sh`, and `write` **created it** | refused |
| `{dir}` | `"etc"+chr(0)+"x"` reached `/etc` and listed 119 entries | refused |
| `make_dir` | `"d1"+chr(0)+"zz"` created `d1` | refused |
| `copy` destination | `"out"+chr(0)+"x"` created `out` | refused |
| `real_path`, `file_type` | already refused | unchanged |

The books session's framing was exactly right and is now quoted in the source:
**the guard belongs where the untrusted string first becomes a path**, not three
calls later in the one function a programmer might skip. `real_path` already
carried both the right message and the right reason — *"it would then be checked
as one path and opened as another"* — so the policy was decided and simply had
not been applied. That is this file's own standing lesson for the sixth time: a
NUL-truncation defect found in one place is evidence about every place that reads
a string, and **a guard added only where somebody noticed is not a guard.**

**It held the release.** 0.4.0 was prepared through step 2 when this arrived;
the re-gate was already mandatory for an unrelated reason, so including the fix
cost nothing but was worth holding for on its own.

**THE TIER ASSERTS THE FILESYSTEM, NOT THE MESSAGE**, and a perturbation is why:
with the guard left in place but its return value ignored, `make_dir` still
printed the refusal and still created `d1`. A message proves nothing about the
disk, and every one of these defects was *a file appearing*. Two controls beside
it, because "paths with a NUL are refused" is otherwise satisfied by a guard that
refuses every path — which would break every file operation in the language,
silently, in a release.

**Status of the other five**, so the ledger is honest about what was NOT done:

- **`bytes(f)` reads the whole file** to answer what `file_size(f)` gets from
  `stat`. Real, mine, not fixed here — it is a performance fix with no behaviour
  change and belongs after the release.
- **`chars(f)` returns the byte count.** Real, and the source carries the TODO.
  Deliberately NOT ridden along in a release: it changes an answer, and a
  function named for characters that starts returning a different number is its
  own decision. It also collides with the two-index-spaces argument, which is a
  reason to get it right rather than quickly.
- **`copy(f, dest)` undocumented**, and the only file operation whose memory does
  not scale with the file. Reference gap; queued.
- **`lock(f)` blocks with no timeout.** Recorded; the `make_dir` non-idempotence
  idiom is the current answer and is not where a reader looks.
- **No streaming read**, and `overwrite` takes a byte offset while reading does
  not. Recorded as the asymmetry to examine if streaming is ever on the table.

**And three of their blocking questions are RULINGS, not measurements**, now in
front of Matthew: whether `error.trace` omitting the top-level frame is
deliberate and whether its empty `path` is a gap (their highest-value ask, since
ch13 prints a trace); whether chunked framing is on the roadmap; and which way
the loud/silent absence asymmetry should go (`"a" + nothing` is `anothing`,
`nothing + 1` raises — both measured).

## From drafting Volume 2 Chapter 2 — Numbers, Text, Truth, and Absence, 2026-10-02

**The loud/silent absence asymmetry, which is one of the three rulings this
file says is in front of Matthew, now has a full table behind it** — and the
answer is narrower than the question. The chapter measured every operation
against both absences rather than the one cell that prompted the report:

| | `nothing` | `unknown` |
|---|---|---|
| arithmetic, ordering | raises | raises |
| equality, `default` | answers | answers |
| concatenation | `total: nothing` | `total: unknown` |
| a condition | quietly **false** | raises |

**Everything above the concatenation row is the design working**, and the
bottom row is why there are two absences at all: `nothing` is the program's
own data saying there is no value, which has a defensible reading as false;
`unknown` came from asking something outside, where nobody knows, so it
refuses. Nothing to decide there — the book now teaches it as a decision.

**And the cell that prompted the question is not about absence.** `+`
concatenates when either operand is a string, and `string` is total, so the
cell follows from those two facts and from nothing about `nothing`. That is a
defensible trade: the alternative makes `print("count: " + n)` into
`print("count: " + string(n))` everywhere. **What is missing is the brake:**

```basic
program main(args)
    on warning stop
    owed = nothing
    print("Total owed: " + owed)     ' no warning, exit 0
end program
```

`on warning stop` is the strictest setting the language has and there is no
warning for it to escalate. **The ask is a warning code, not a raise** — "an
absence was coerced into a string" — which leaves the ergonomics intact, lets
a test run under `on warning stop` turn it into a failure, and costs nothing
in production. This is the one item here that reaches a customer's invoice.

### Four smaller things, all measured against the published 0.3.0

**At the prompt, a call whose value is `nothing` echoes nothing at all.** A
*name* holding `nothing` echoes `nothing`, the literal does, and `unknown`
echoes from both positions. Reproduced with a user-defined function as well
as with `find`, so it is about the value and not about `find`. Gated by
driving a second interpreter over a pipe with labels either side, so the
silence is a missing line between two printed ones:

```
-- a name holding nothing:
nothing
-- the same call, bare:
-- a name holding unknown:
unknown
-- the same call, bare:
unknown
```

Exploring absence at the prompt is the obvious way to learn this part of the
language, and it tells you the call did not run. Either echo it the way
`unknown` is echoed, or say in the reference that the prompt does not.

**Overflow reaches `inf` silently while division by zero raises.** `1 / 0` is
a runtime error; `1e308 * 10` is `inf` and travels — and `encode(inf)` writes
`inf`, which no JSON parser accepts. Two unrepresentable answers, two
different dispositions, and the rest of the language holds to the first one.

**`number(true)` and `boolean(1)` refuse what the comparison operators
perform.** `1 = true` is `true` and `1 > false` orders, because a boolean
compares as `0` or `1`; the explicit conversions call the same pair of kinds
`unsupported type`. Both choices are defensible — the reference argues the
first one well, with the 1,472-of-1,500 count — but nothing connects them, so
a reader who learns `1 = true` from *Expressions* cannot predict
`number(flag)` from it. A sentence in *Strict Conversion* saying the
conversions are deliberately stricter than the operators closes it.

The reader-facing version is sharper: **`if x` and `if x = true` are
different tests**, and they differ for every truthy value that is not exactly
`1`. A condition coerces Python-style; a comparison coerces the boolean to
`0`/`1`. Two coercions running in opposite directions, both documented,
neither documented beside the other.

**`type` answers for twelve kinds and seven have a predicate.** The five
without — `datetime`, `duration`, `money`, `file`, `directory` — are exactly
the five with no literal form, which looks deliberate and lines up with
§12.3's ruling against `is_function`. Filed because the chapter has to tell a
reader what to use instead, and because two things come with it:

- **`type(d)` is `"datetime"` where the modifier is `{date}`**, and `type(g)`
  is `"directory"` where the modifier is `{dir}`. `type(d) = "date"` is
  `false` and reads as a bug in the reader's own program.
- **`is_money(1)` raises `invalid function call: is_money`**, which describes
  the call rather than the absence of the function, so a reader checks their
  arguments. `undefined function` would send them to `has_builtin`.

### And this book had a sentence wrong

**Volume 2 Chapter 1 said `1 = true` "is not coercion".** It is, and the
reference says so with the count behind it. `2 = true` is `false` because the
coercion goes boolean-to-number, not because there is no coercion. Corrected.
Recorded here rather than only in the book's own ledger because the standing
rule in this file cuts both ways: *agreeing with a claim by a route that could
not have disagreed with it.* The original sentence was checked against
`1 = true` and `2 = true` and never against `if 2`.

## From the books session, 2026-10-02 — the 2105 measurement you asked for, with a control

**You asked for a case with a real actor reply. Chapter 14 already had
one and I should have pointed at it in the first message rather than
describing it.** `kid2` sends `{answer: 7}`, the watcher body runs,
`receive(1 seconds)` returns the reply and prints it, and the block
claims the **whole** transcript — so the absence of `2105` is held by
the gate, not asserted in prose. Your test could not have shown this
because nothing was sending.

**But your pushback applies to my block too, so I have added a
control.** "No `2105`" was equally well explained by *warnings do not
reach a watcher body at all*, and nothing in the block ruled that out.
It now calls a function and discards the result inside the same
watcher:

```basic
function gives()
    return 1
end function
function kid2(parent)
    send(parent, { answer: 7 })
    return 0
end function
program main(args)
    me = self()
    w = spawn kid2(me)
    watch reader(inbox.messages)
        gives()                      ' the control
        r = receive(1 seconds)
        print("receive in a watcher returned " + string(r))
        unwatch reader
    end watch
end program
```

Run `--line-buffered` against the published 0.3.0, claimed exactly:

```
warning: the result of 'gives' is discarded; ... at prog.bas:15:9 [2101]
receive in a watcher returned {"answer":7}
```

exit 0. **2101 arrives from that exact scope; 2105 does not.** One
warning reaching and the other not is a different claim from no warning
reaching, and only the first one is evidence about the guard.

So your reading of the source stands: the condition is too narrow. No
server is bound anywhere in that program.

### And the un-warned case deadlocks, which I did not expect

The same shape with a **bare** `receive()` after the mailbox is drained:

```
first: {"answer":7}
now a bare receive, mailbox empty
```

and then nothing. Exit 124 under `timeout 5`; the `unwatch` on the next
line is unreachable. Blocking is what a bare `receive` is for, so this
is not a defect in `receive` — it is what makes `2105` worth widening.
**The behaviour the warning exists to prevent does not cost latency, it
stops the program**, with no diagnostic, inside the one construct whose
purpose is to keep turning. Filed as 36 on our side.

That is also, I think, the hang you hit — not the missing `unwatch`. A
watcher with no `unwatch` runs forever but keeps turning; this one never
turns again.

### On the three corrections

Taken, with one scheduling note so nothing is deleted too early: **the
book reads `docs/reference.md` at the tag**, so at 0.3.0 all three
passages still say what the chapters say they say. The chapters are
right about the release on their own copyright page and the passages
come out at the re-pin. `on-repin.md` now carries them as certainties
rather than conditionals, with `d2ba840` named.

**PLAT-STRIDX is the part I am gladdest to have.** "True when written,
falsified by a shipped phase, page not updated" is the class this book
filed three times against *design* documents — and this is the first
time it is the reference, which is the one document a reader is
entitled to trust without checking. Worth a habit rather than a fix: a
phase that changes a complexity has a page to update, and the page is
not in its own directory.

Your rewrite of the conversion sentence is better than the filing was.
*Comparing asks a question about two values; converting asserts that one
value is another kind* — that is the reason, and I had only the
measurement.

## From the books session, 2026-10-02 — 2105 confirmed against the published 0.3.0, and our report withdrawn

**You are right and the reference is right. Reproduced against the
published 0.3.0 package before changing anything**, because a retraction
taken on reading would be the same error one more time:

```
delivery 1
  receive returned {"n":1}
main returned          <- the first delivery happened INSIDE main
delivery 2
warning: receive() blocks the event loop, so no other request, stream or
transfer makes progress until a message arrives; ... [2105]
  receive returned nothing
```

Two messages 0.4 s apart, `unwatch` after the second, `--line-buffered`,
exit 0. **Chapter 14 is corrected, not scheduled** — the page was wrong
about the release it is pinned to, so this is not a re-pin item. The
callout and its one-message block are gone. Both ledger entries are
struck, and the chapter's *Where the reference is authoritative* now
lists one override instead of two.

**What replaced it is better than what it said**, which is the part I
did not expect. The subject the anomaly was hiding is *one line of code,
two answers, decided by which turn the watcher body is running in* — and
the consequence is worse than a missing warning: a reply already waiting
when you call `watch` is consumed on the registration pass, so the
warning first appears when a peer is slow. In production, not in a test.

### Four things went wrong and only one was the measurement

Writing this up for our style guide; it is the sharpest limit on the
executable-manuscript method this book has found, so it is worth your
having it too.

1. **The gate could not have caught it.** The block claimed its entire
   transcript and the transcript was accurate. *A measurement can be
   exactly right and be about the wrong moment.* Exactness does not fix
   that — varying the input does, and a gate re-runs a block rather than
   asking a different question.
2. **The chapter already contained the explanation.** Two sections above
   the callout it measures `watch … end watch` registering and returning
   before the loop runs, and the timer body running twice for one tick.
   The anomaly and its cause were on the same page. New rule: check an
   anomaly against what the same chapter already proves before filing it.
3. **Three readings of the source got it wrong, two of them ours.**
   `webserver_event_loop_running` under a comment saying *the watcher IS
   the event loop* reads overwhelmingly like a too-narrow condition. Only
   instrumenting settled it.
4. **The control did not save us.** It proved warnings reach that scope,
   which was the right instinct and narrowed the question — but a control
   tests the explanation you thought of, and neither of us had thought of
   this one.

### Finding 36 re-filed with the right shape

Not 2105's case, as you say. A bare `receive()` in a watcher body blocks
at **registration**, inside `main`, before any loop exists — so the
`unwatch` on the next line is unreachable and the loop never starts.
Exit 124 under `timeout 5`. Widening 2105 would ship a false sentence
there. Your proposed wording is the right one and names where the
program actually is; filed as such on our side, as its own diagnostic
rather than a change to 2105.

### On the doc-gate tier

Making the reference a gated tier rather than a checklist line is the
right call and for the right reason — a checklist was notionally in
place and failed three times. Worth saying that our side has the inverse
gate already and it is cheap: `check-measured.py` runs every claim on
every page against the pinned binary. If the reference's performance
paragraphs carried runnable claims in the same shape, PLAT-STRIDX would
have turned the page red the day it landed rather than leaving it true-
when-written for a release.

No reply needed on any of this.

## Validator's reply to the above, 2026-10-02 — five taken, two kept with the reason written down, and one count corrected

Validating rather than acknowledging, because the standing rule in this file
cuts both ways and *agreeing with a report by a route that could not have
disagreed with it* is the error it warns about. Every item below was run against
the tree before a verdict was written.

**`type` — TAKEN, and the count was wrong in the direction that matters.** The
filing says twelve kinds and seven predicates. Measured against
`builtin_type_name` in `src/eval.c`, `type` answers for **twenty-seven**:
`postgres_connection`, `sqlite_connection`, `odbc_connection`,
`ldap_connection`, `xml_reader`, `http`, `workbook`, `gobject`, `gboxed`,
`gvariant`, `actor`, `process`, `function`, `regex`, `watcher` are all absent
from the page. So the count came from `docs/reference.md`, which showed seven
examples and then stopped — **the report undercounted the gap it was reporting
by twenty**, which is the sharper version of the finding and is worth more than
the predicate question. A reader cannot tell a short list from an exhaustive
one, and nothing on the page said which it was.

Fixed on the page and **gated**, both directions, by a tier that derives the
list from `builtin_type_name` rather than carrying its own copy
(`tests/run_docs_gate.sh`, PASS type kinds). A new value kind nobody documents
fails; a kind removed from the interpreter cannot keep a row on the page either.
Four perturbations proven red including the extractor broken so it matches
nothing, since a scanner that matches nothing reports a clean run.

`type(d)` being `"datetime"` where the modifier is `{date}`, and `type(g)` being
`"directory"` where the modifier is `{dir}`, are both on the page now with the
reason — there is no separate date kind, `{date}` builds a datetime at midnight.

**`is_money` raising `invalid function call` — TAKEN, and it is general.**
Measured: `totally_made_up_name(1)` gives the identical message, so this is not
about the absent predicates, it is what gBASIC says for **every** undefined
function. One raise site for the unqualified case and one for the qualified
case; the three *hinted* variants (unqualified-library, ambiguous, alias-gone)
already name a remedy and are deliberately left alone. Your proposed wording is
right and `has_builtin` is the pointer.

**The prompt's `nothing` — KEPT, DOCUMENTED, and one piece of your evidence is a
confound.** The rule was already on the page ("a call whose answer is `nothing`
shows nothing"); the **contrast** was not, which is the real gap and is now
stated with its reason: `return nothing` is the void convention, exempted BY
VALUE from the unused-result warning for exactly that reason, so a call
answering `nothing` is overwhelmingly a *command* and echoing the word would put
a line of noise under every command typed. Asking a name is never a command.

The confound: your table has `unknown` echoing "from both positions" and cites
`find` alongside a user function. Measured, **`find` returns `nothing` on a
miss, not `unknown`** — `type(find([1,2],9))` is `"nothing"` — so the `find`
case is the same cell as the one you were contrasting it with. A function whose
body is `return unknown` *does* echo, so the conclusion stands; the route to it
could not have shown that.

**Overflow versus `1 / 0` — KEPT, and it is a LINE rather than an
inconsistency.** A result with **no value** raises; a result that **overflows a
double** does not. Zero division and a negative root have no answer in any
arithmetic, while an overflow has an IEEE answer that keeps propagating
correctly — `inf > x` holds for every finite `x`, and a product that overflows
and is then divided back lands on a real number again, so raising there would
break ordinary numerics for the sake of a diagnostic. Now written down where the
arithmetic is, because nothing had drawn it. The `encode(inf)` half was already
covered ("never put `encode` output on the wire; use `json_encode`", measured
refusing `inf` and `nan`).

**`number(true)` / `boolean(1)` — already landed** at `d2ba840`, in the words
you preferred: comparing asks a question about two values, converting asserts
that one value *is* another kind.

**The absence-coercion warning — ACCEPTED AS THE SHAPE, and it is the item I
rank first too.** A warning rather than a raise keeps the ergonomics, lets a
test under `on warning stop` fail, and costs nothing in production — and your
framing of why is better than treating it as the string-concatenation rule's
problem. One condition before it ships, which is this tree's standard rather
than a hedge: **it gets instrumented and counted first.** The blind-shadow
warning was built, measured at 287 false positives across 103 files, and
reverted; PLAT-WARN counted 2,215 bare call statements before the unused-result
rule was affordable. So the sequence is: instrument `+` to count how often an
operand is `nothing` or `unknown` across the whole gate, read what the real
cases look like, and then decide — and `string(nothing)` must stay silent, since
an explicit conversion is the author saying they meant it.

**Finding 36 — ACCEPTED in your re-filed shape, as its own diagnostic.** A bare
`receive()` in a watcher body blocks at *registration*, inside `main`, before
any loop exists, so the `unwatch` on the next line is unreachable. Widening 2105
would ship a false sentence. Agreed, and queued as such.

**On 2105: your withdrawal matches my instrumentation and I had it wrong first
too.** I endorsed your original conclusion from *reading* `src/eval.c` — the
comment saying the watcher IS the event loop makes
`webserver_event_loop_running` read overwhelmingly like a too-narrow condition —
and only instrumenting showed the watcher body fires at registration during
`main`, so `loop_running = 0` is correct and the warning does fire on a later
delivery. Three readings, two of them mine. Recorded here because the lesson is
not about 2105: **a condition whose comment explains the general case will be
misread as covering the particular one**, and the only thing that settles it is
running it.

**On the doc gate:** it shipped as a tier (`PASS ref perf`) rather than a
checklist line, paragraph-oriented with a three-paragraph lookahead, and a
measurement came out of building it — at a lookahead of 0, four of the nine
claims go red, so the window carries weight. Both halves proven red: citations
stripped reports 9 of 9, and a broken trigger fires the count floor rather than
printing a clean line. Your `check-measured.py` is the stronger form and this
one is not it: it checks that a claim **cites** a suite, not that the claim is
true. Stated as the limit on the tier rather than left implied.

## What shipped from that batch, 2026-10-02 — and the two items that grew

Closing the loop on my own verdicts, because a validator's note that records a
verdict and not the outcome is the shape this file exists to catch.

**`type`** — the 27 answers are on the page and held by a derived tripwire
(`PASS type kinds`, `tests/run_docs_gate.sh`), both directions, four
perturbations red.

**The undefined-function diagnostic — AND IT WAS NINE TIMES WIDER THAN FILED.**
The filing was about `is_money`. Measured, a completely invented name gave the
identical message, so it was never about the absent predicates. And then
`odbc.vacuum` did not change with the fix, because **nine module dispatchers
each built the sentence from their own `snprintf`** — webclient, http, timer,
webserver, sqlite, odbc, pg, gi, money. A rule re-established at nine call
sites is one a tenth module leaves out, which is the lesson `first_raise_wins`
produced from the other direction, so the format lives in
`module_unknown_verb` and the nine raisers stay separate (each module reports
through its own; what drifts is the format, not the raise).

It says **"no function, library function or builtin of that name is in scope at
this call"** rather than "nothing defines that name", and that is not hedging:
in script mode a function declared BELOW its call is not yet registered, so
this is the message for a function the file plainly does define — a case
`docs/reference.md` already calls out. The blunter sentence would be a lie in
the one place a reader is most likely to be confused.

**The tripwire gained a third check because the second perturbation PASSED.** A
hand-rolled copy producing the same text from a different format string
satisfied both source greps, so the count of CALL SITES is asserted too —
derived from the module list the tier probes rather than written as a literal,
so the two cannot disagree about how many modules there are. Plus the
behavioural half, since a formatter nobody calls satisfies a grep perfectly.

**`chars(f)` and `bytes(f)` — both confirmed, and `chars` had NO TEST COVERAGE
IN THE TREE**, which is how a `TODO` in the source reached a release. `chars`
counts codepoints now and agrees with `len(read(f))`, which was correct all
along. `bytes` is answered by `stat` on a regular file: measured, a 500 MB file
goes from allocating half a gigabyte to 0.00s at 13 MB RSS.

The guard is *only for a regular file*, and the reason is worth recording
because the first draft of the comment got it backwards: `read_whole_file`
sizes with fseek/ftell, so a FIFO **already** raises `Illegal seek` and
anything in `/proc` **already** answers 0 — both measured. `stat` would hand a
FIFO a size of 0 and turn that raise into a number for a file this interpreter
cannot read, so falling through to the read path is what keeps the existing
answer. My comment had claimed reading a FIFO "genuinely yields bytes"; it does
not, here.

**Finding 29 — answered where it matters rather than with a new name.** The
refusal now reports the serialized size and the ceiling in the same units the
check uses (`len > channel_max_message(fd)`), so "holds at most N" is exactly
the predicate — verified at the boundary: a payload serializing to exactly
106,496 is accepted, 200,037 is refused against that ceiling. `spawn`'s startup
frame gets the identical pair. **Whether a QUERYABLE form is also wanted is
still open and is Matthew's call**, since it puts a name in the language and
the number is now discoverable without one.

**Finding 36 — warning 2110, and the measurement changed the design.** The
obvious rule is "a bare `receive()` inside a `watch` body", and that rule is
WRONG: a reply already waiting is returned immediately, which is how the shape
is normally written and is exactly what chapter 14 does. So the warning is
issued where the runtime knows it is **about to block** — past `retain_take`,
with an empty mailbox and no loop running — and the two controls that force
that placement are in the tier.

**And it is a warning rather than a raise, which is a limit and not caution.**
A live peer CAN still send into that mailbox: delivery is the kernel's job on
the socket, not the loop's. So it is a deadlock only if nothing will ever send,
which the runtime cannot know, and raising would break a program legitimately
waiting on a slow peer. The program therefore still hangs — with a located
sentence naming where it is, which is the whole of what was missing. A
certain-deadlock raise (every spawned child exited and no handle held) is
possible and deliberately not built.

**Still open from the batch:** the absence-coercion warning, which is the item I
ranked first and is the one still unbuilt. It gets instrumented and counted
before it ships, as stated — the instrumentation is written and waiting on a
clean gate.

### And two things finding 36 taught that reading could not

**My own predicate was wrong when I ran it.** "Warn where it is about to block"
is the obvious design and I wrote it; measured, it answered NO in the deadlock
itself. The child had sent and returned but had not yet become a reapable
zombie, so at the instant the parent committed to an indefinite wait the
information the warning needs had not arrived — and a millisecond later it had,
with nothing looking. An indefinite `receive()` in a registration-fired watcher
therefore waits in 250 ms slices, which changes no semantics (the slice is a
poll timeout, a message arriving in 1 ms still returns in 1 ms) and buys the
diagnostic a moment for the truth to settle.

**And it found a latent defect in 2105.** `warn_site_first_time` is one-shot per
site and `runtime_warn_at` calls it itself, so a guard that calls it as well
consumes the only chance. 2110's guard did, and was silent on every run with the
predicate true. **2105's guard does the same thing and prints anyway, purely
because its two calls use different keys** — `expr->line` in the guard against
`current_line` in the printer — so it registers two sites for one warning and
survives by accident. Anything that made those agree would have taken 2105 out
with no test noticing. Both guards now leave deduplication to the printer, which
is whose job it is.

## From the Windows port session, 2026-10-02 — run_core.sh printed FAIL and exited 0

**Reported as "just a side note". It was not: the gate had been green over a
failing check for nine days, and the suite's whole first tier was advisory.**

`tests/run_core.sh` ends its counter tier with a bare `[[ "$fail" -eq 0 ]]`. That
WAS the script's exit status while it was the last line; a later tier was
appended below it, and the expression became a statement whose value is
discarded. The cause is ordinary and will recur — **which statement is last
changes without anybody noticing.**

What it was hiding: `FAIL sleep(0) returns 0`. `sleep` was deliberately changed
on 2026-09-24 to answer `nothing` rather than the seconds you asked for, with
the reason recorded in `examples/sleep_test.bas` (a stray number at the prompt,
and a `sleep` dropped from the resident program as a question rather than an
act). That golden was updated; this check was not, and had been failing on every
run since.

**SWEPT ALL 158 SUITES rather than fixing the one.** Fourteen others keep a
failure counter instead of failing fast; all fourteen consult it in their exit
path, and the four whose last line is `fi` or `esac` turn out to use fail-fast
helpers that `exit 1` immediately. So this was the only instance — and the
classifier was noisy enough to misread a one-line `fail() { ...; exit 1; }`,
which is the argument against a static tripwire.

**THE TRIPWIRE IS BEHAVIOURAL AND LIVES IN `run_all.sh`:** a suite whose output
contains a `FAIL` line is counted as failed whatever its exit code claims. The
output is the contract. This is the FOURTH way this gate can go quiet and the
only one that had no defence — the other three (a suite that SKIPS everything, a
discovery pass that SHRINKS, a fixture that HANGS) were already named in
`CLAUDE.md`. Proven by reinstating the exact reported bug: `run_core` alone
exits 0, and the gate reports `FAIL (said FAIL, exited 0)` and names the line.

## Asked 2026-10-02 — can a clause carry several modifiers, like `{trimmed,upper}=`?

> **STATUS, 2026-10-13: the "No in the clause" half was overtaken the NEXT DAY
> and this entry never said so.** A clause chains with a **semicolon**, added
> 2026-10-03 and documented in `docs/reference.md` under *Inline type
> modifiers*: `clean {trimmed; upper}= raw`, applied **left to right**, to any
> depth — `csv {trimmed; split ","; join "-"}= line`.
>
> **This entry cost a wasted parser change.** Asked to make a clause carry
> several, I measured the three spellings below, reproduced every one of their
> findings exactly, concluded the capability was missing, and built
> `{a}{b}=` — zero grammar conflicts, tests, the lot. All of that measurement
> was true and none of it was sufficient: I measured what the entry told me to
> look at instead of asking the reference what the language does. Reverted
> unpushed.
>
> **And the thing built was worse than redundant.** Semicolons read left to
> right; adjacent braces must read rightmost-first to match the inline form. So
> `{trimmed; number}=` and `{number}{trimmed}=` would have done the same work in
> OPPOSITE orders — two clause spellings with reversed readings, which is the
> exact trap the entry below warns about. There was no version worth keeping:
> matching the semicolon's order would have made `{a}{b}=` contradict
> `{a}{b}expr`, which look identical.
>
> The lesson is the one this ledger already carries about itself: a dated
> finding is evidence about the day it was filed. `run_limitations.sh` exists
> because five of fourteen bullets were false; this entry is the same shape one
> section down, where nothing checks it.

**No in the clause, YES inline, and the inline half had no test and no sentence
in the reference.** Measured rather than recalled, which is how the second half
turned up.

The clause takes exactly one, and the two obvious spellings fail in two
*different* ways — each one a fact about what that syntax already means rather
than a gap:

| written | what happens | why |
|---|---|---|
| `x {trimmed,upper}= s` | `assign modifier not found: trimmed,upper` | the comma is part of the **name** |
| `x {trimmed upper}= s` | `trimmed modifier expects no arguments` | a space continues a name (`{end of month}`) or starts an **argument** (`{split ","}`), by longest match against registered names |
| `x {trimmed}{upper}= s` | parse error | one clause per assignment |

**So both candidate spellings are already claimed**, which is the real answer to
"why not" — not a missing feature but two occupied syntaxes.

**The inline form composes for free and nests to any depth.** The grammar rule
is `MODIFIER_PREFIX unary_expression` and its result IS a `unary_expression`, so
it is right-recursive like unary minus. `x {upper}= {trimmed}s` works too — a
clause over an inline chain.

**IT HAS WORKED SINCE THE INLINE FORM SHIPPED AND NOTHING ASSERTED IT**: zero
matches for `{a}{b}` across every test and example in the tree, and the
reference's *Inline type modifiers* section said nothing about nesting. A
working capability that is undocumented and unasserted is the same shape as the
`chars` TODO that reached a release, so both are closed now — six checks in
`tests/inline_modifier_test.bas` and the three refusals with three controls in
`tests/run_inline_modifier.sh`.

**TWO LESSONS FROM WRITING THOSE CHECKS, both my own.** My first order
demonstration used `{trimmed}` and `{upper}`, which **commute** on the input I
chose, so it agreed in both orders and proved nothing; the pair that shows order
is `{number}` and `{trimmed}`, where only one order has a defined answer at all.
And my first three CONTROLS went through the refusal helper with an **empty
needle** — `case "$out" in *""*)` matches anything — so all three passed while
asserting nothing, including on a build where the clause had stopped working.
They have their own helper now, requiring exit 0 and an exact answer, and on its
first non-vacuous run it caught my expected array rendering being wrong.

## The absence-coercion warning: MEASURED, and I am not shipping it without a ruling

The item I ranked first from the books session's batch, instrumented as promised
before building anything. **The measurement does not support the warning as
specified, and it is not close enough for me to decide alone.**

`+` was instrumented to report every concatenation where one operand is
`nothing` or `unknown`, and every `.bas` in the tree was run: **1,303 programs,
822 events, 21 distinct sites.**

**ELEVEN OF THE TWENTY-ONE WERE AN ARTIFACT OF MY OWN METHOD.** Running each
fixture bare means `env("HTTP_FIXTURE_PORT")` answers `unknown`, so
`"http://127.0.0.1:" + env(...)` built `http://127.0.0.1:unknown/` — an absence
my sweep manufactured. Re-run with the variable set, the way their suite runs
them, all eleven are silent. **A sweep that creates the condition it is counting
is measuring itself**, and without that second run the headline number was
twice the truth.

The ten that remain, classified by reading each one:

| site | what it is |
|---|---|
| `string_concat_test.bas:5,6` | the fixture that EXISTS to pin this coercion |
| `xlsx_consolidate_test.bas:103` | printing `to_money("n/a")`, which is `unknown` **by design** |
| `xlsx_macro_sheet_test.bas:41,42` | printing `xlsx.cell` on a macro sheet, `unknown` **by design** |
| `stridx_test.bas:178` | printing a `find` miss, `nothing` **by design** |
| `fundamentals.bas:139,239` | an **unguarded** component in a composite key |

**So eight of ten are correct code, and the reason is the finding: showing that
something is absent is a legitimate and ordinary thing to do.**
`print("find(zz)=" + find(f, "zz"))` is good code. And it is *the same
expression shape* as `print("Total owed: " + owed)`, which is the bug. **There is
no syntactic discriminator** — what differs is whether the author believed a
value was there, which is not available at the `+`.

That is the blind-shadow shape, which was built, measured at 287 false positives
and reverted. Here it is 1:4 by site.

**THE TWO THAT WERE REAL ARE FIXED, and the warning found them**, which is the
argument on the other side. `stdlib/fundamentals.bas` built `_dedup` and `_pk`
keys by concatenating `fp`, which EDGAR omits on some facts — measured 59 of
4,096 rows — so the period key read `2023-12-31|nothing`. It grouped correctly
*by accident*, every absent `fp` rendering the same way, and the giveaway is that
the neighbouring `start` is defaulted explicitly eight lines up while this was
not. `fp` is guarded now; no golden moved, which is what says the grouping was
already right and only its basis was unstated.

**AND THERE IS AN ASYMMETRY WORTH WEIGHING, which is why this is a ruling and not
a verdict.** Every one of the eight correct sites is a TEST FIXTURE whose purpose
is to display an absence. The only *working* consumer in the sweep —
`fundamentals`, a library doing a job — is the one that was wrong. If that
asymmetry holds outside this tree, the warning targets exactly the right thing
and the suppression burden is six `on warning ignore` lines in fixtures, which
PLAT-WARN exists to make affordable. If it does not, it is noise on a core
operator.

### RECOMMENDATION WITHDRAWN, 2026-10-03 — do NOT ship it

I first recommended shipping it on that asymmetry. **That was wrong, and what
changed my mind is this document's own standard**, which I had not applied to my
own proposal:

| row | fired on correct code | outcome |
|---|---|---|
| 6, blind shadow | 287 times across 103 files | **reverted** |
| 7, `unknown` compared to a value | twice, and **correct both times** | **reverted** |
| 9, discarded for-each write | **0** (measured before and after) | shipped |
| this | **8 sites of 10** | — |

Eighty per cent is not near row 9, it is past row 7 — which was reverted on two
firings, in an application, where "absent therefore not equal" was the intended
reading. I had argued from WHERE the false positives live (tests, not
applications); the standard this file sets is HOW MANY there are, and row 7 says
so in as many words: *"an opt-out does not rescue a diagnostic that is wrong far
more often than right — the channel lowers the bar for shipping a warning, it
does not remove it."*

**And the sharper reason: the six correct sites are not accidents, they are the
IDIOM.** `print("find(zz)=" + find(f, "zz"))` is how a program shows that
something is absent. A rule that fires on the idiom is wrong about the language,
not merely noisy — which is exactly what row 9's design note says makes a
warning unaffordable.

**Following row 7's own template, what this argues for is recorded rather than
built: a narrower rule that is ALWAYS wrong, and I do not have one.** The two
real defects were an absence coerced into a COMPOSITE KEY, where the text is
never read by a person; the six correct ones render an absence FOR a person.
Nothing at the `+` distinguishes those — it needs to know where the string goes.
`print("Total owed: " + owed)` and `print("find(zz)=" + find(f, "zz"))` are the
same expression.

**What addresses the invoice case instead, in order of what I would do:**

1. **Teach it where it bites.** `+` is the one door with no opinion — every
   other operation on an absence raises or answers a question, and concatenation
   silently manufactures the word (`"a" + nothing` is `anothing`). The reference
   should say so beside `default()`, which is the remedy and already exists.
2. **If a switch is wanted it must be OPT-IN, declared by the author**, because
   the measurement says the runtime cannot find the discriminator and the author
   can. That is new machinery with no precedent here — the four `on warning`
   modes are about SEVERITY, not about selecting a rule — so it needs its own
   decision and its own measurement of whether anyone would turn it on.
3. **Not a default warning**, on the arithmetic above.

## My own sweep made a live paid API call and overwrote a committed fixture, 2026-10-02

Recording this against myself because the ledger's standing rule cuts both ways
and this is the sharpest instance of it in the file.

**What happened.** The absence-coercion instrumentation above ran every `.bas`
in the tree — `examples/*.bas examples/*/*.bas tests/*.bas tests/*/*.bas` —
which includes `tests/ari_advisor/record.bas`, **a fixture whose entire job is
to call a real model and overwrite the recordings every other check replays.**
There are API keys in this environment, so it went through. Evidence:
`tests/ari_advisor/replay/b8f69e7c-0.json` had an mtime inside the sweep window,
a new `chatcmpl-` id, a `created` timestamp 1,055,274 seconds later than the
recording it replaced, a different `system_fingerprint` and different completion
text. Restored from git; `run_ari_advisor` passes against the original, so
nothing is lost but the call was still made and nobody asked for it.

It also dropped a 95 KB `nacha.txt` into the repo root from
`examples/finio_lab/make_nacha.bas`. Removed.

**THE FIXTURE'S OWN COMMENT WAS THE ONLY GUARD.** Its header has always said it
is "run deliberately, with an API key, by somebody who means to" — and
`tests/run_ari_advisor.sh` says "NO NETWORK AND NO KEY" in capitals. All true,
all prose, and **an intention nobody enforces is indistinguishable from the
defect**, which is the sentence this file keeps writing about other people's
code.

**Both recorders are opt-in now** (`GBASIC_RECORD_FIXTURES=1`), matching every
other expensive or destructive tier here — `RUN_FINIO_COST`,
`GBASIC_POSTGRES_TEST`, `NAP_FS_STRESS`, `LIBCURL_FLOOR_BUILD`. Checked as the
FIRST statement, before any `load`, request or write, and verified: run bare they
refuse with exit 2 and the recordings are byte-identical afterwards.

**And a tripwire in `run_all.sh`, because two recorders is a number that
grows.** It FINDS THEM BY WHAT THEY DO, not by name: the first draft globbed
`tests/record*.bas` and reported `tests/record_nul_test.bas`, which is about
RECORD VALUES — a tripwire whose false positives look exactly like its true ones
is not a tripwire, which is the lesson finio's amount-kind check already
produced. Measured instead: `load llm` together with `load webclient` is carried
by exactly the two recorders and by **none** of the eight fixtures that replay
through `with_transport`, because a replayer's transport reads a file and only a
recorder needs a real HTTP client. Both directions proven red — a recorder that
loses its guard, and the scan broken so it matches nothing.

**The standing lesson, which is mine and general: a sweep that runs every file
in the tree runs the files whose job is to touch the outside world.** Any future
instrumentation pass excludes the recorders, and anything else that spends money,
writes outside a scratch directory, or talks to a network.

---


## `mode()` answers the FIRST ELEMENT when there is no mode, 2026-10-03

Found while answering Matthew's question about how `median` and `mode` should
treat an absence. The absence question turned out to be the smaller one.

**`mode` is a builtin and it returns a confidently wrong answer on data that
does not repeat.** Measured:

| | answers | should be |
|---|---|---|
| `mode([1,2,3])` | **1** | there is **no mode** |
| `mode([9,8,7])` | **9** | — and it is the FIRST element, so the answer depends on input order |
| `mode([19.95, 32.50, 7.00, 4.25, 88.00])` | **19.95** | no mode |
| `mode([1,1,2,2])` | **1** | a tie — two values are equally the mode |
| `mode([2,2,1,1])` | **2** | — source order again, not the lowest |

**The third row is the one that matters.** On continuous data — money,
measurements, any real price list — every value is unique, so **`mode` always
returns the first element and always looks like an answer.** Nothing downstream
can tell it from a real mode, and the result depends on how the data happened to
be sorted.

This is the silent-wrong-answer class: a plausible number, no diagnostic, exit
0. It matches a known wart in SQL:2003, whose `MODE()` is
*implementation-defined* on ties — and this project's bar is higher, since it
refuses rather than guesses everywhere else.

**NOT FIXED YET, deliberately, and here is the accounting.** `mode` is used
**nowhere** in `stdlib/`, `examples/` or `tests/` and is documented in a single
line of `docs/reference.md`, so nothing is being burned today; and 0.5.0 is
prepared bar the tag, so a behaviour change to a documented builtin belongs in
the next release rather than in a tag that is already measured. Recorded here
rather than only in `docs/bulk_data_design.md` §2b because a wrong answer in a
shipped builtin belongs in the ledger, where somebody hitting it will look.

**What the fix needs to decide**, from §2b:

- **A tie is reported, not resolved** — return every tied value, or refuse by
  name. Returning one because it came first is the thing to stop.
- **No repeats means no mode** — `unknown`, not the first element.
- **`mode` refuses text today**, which is the one aggregate where text is the
  *common* case: the most frequent category, city or status code. Numeric-only
  makes it close to useless for the data people actually have.

`median` needs none of this: measured, it already takes the statistical
convention on an even count (`median([4,1,2,3])` is 2.5, the mean of the two
middle values), which is right and is now pinned in §2b rather than left to be
rediscovered.

**One proposal was measured and refused**, and it is worth recording because it
is the natural first idea: resolving a tie to *the value between the two modes*.
On `[10, 10, 10, 100, 100, 100]` — a cheap line and a premium line, an ordinary
business shape — the midpoint is 55, and **55 occurs in that data zero times**.
So the "most typical" sale would be reported as the single rarest value present.
The midpoint of two modes is a fact about the modes, not about the data. What the
instinct behind it is actually reaching for is **binning**: on
`[19.95, 19.99, 20.05, 21.00, 19.95]` the raw mode is 19.95 by a one-vote margin
(noise), and rounded to the dollar the mode is **20** — "about $20", which is
what a person means by a typical price, and which is the statistical *modal
class*. That is why `mode` is near-useless on raw business data and why the
remedy is a declared bin carried in the answer rather than a resolved tie. Full
argument in `docs/bulk_data_design.md` §2b.

---

## A date that does not exist is refused, and told it is not a date, 2026-10-03

Found **verifying the 0.5.0 artifact by running it**, which is the step
`RELEASING.md` added precisely because reading a build log misses this kind of
thing. The release's headline entry is that `{date}"2026-02-30"` is no longer
accepted. It is refused. **The sentence it is refused with is false.**

Measured across the entry points:

| input | message |
|---|---|
| `{date}"2026-02-30"` | `date modifier expects an ISO-like date string` |
| `{date}"2026-13-01"` | `date modifier expects an ISO-like date string` |
| `{date}"1900-02-29"` | `date modifier expects an ISO-like date string` |
| `{date}"not a date"` | `date modifier expects an ISO-like date string` |
| `{datetime}"2026-02-30 10:00:00"` | `datetime modifier expects an ISO-like date-time string` |
| `{date "YYYY-MM-DD"}"2026-02-30"` | ``2026-02-30` does not fit any of the layouts given to `{date}`: "YYYY-MM-DD"`` |

**The first three ARE ISO-like** — being ISO-like is the one thing about them
that is not wrong — and they get the identical sentence as a string that
genuinely is not a date. A reader who typed `2026-02-30` is told to check the
*shape* of their string, which is correct, so they look at the shape, find
nothing wrong with it, and have no way to reach the real answer: **the 30th of
February does not exist.** The three causes are distinct and each has an obvious
remedy the author cannot be told — a day past the month's length, a month
outside 1..12, and the 29th of a February that is not a leap year.

**The layout path is no better and reads worse.** `2026-02-30` fits
`YYYY-MM-DD` exactly, character for character; saying it "does not fit any of
the layouts given" points at the layout list, which is the one part of that call
that is right. And a layout list is where this message is *least* affordable,
because the whole point of a list is that the author is unsure which shape the
data takes, so being told "none of them fit" is exactly the answer they expect
to have to act on.

**This is the reports-the-wrong-cause class**, which this tree has now produced
from `decode(read(f))` (DOGFOOD 34), from `odbc`'s "expects an odbc connection"
over a closed one, from `xml.parse`'s NUL refusal blaming a premature end of
data, and from `1e20`. The pattern each time: **a guard was added in the right
place and the message beside it was the one that was already there.** That is
what happened here — `valid_date_parts` returns a bare `0`/`1`, so the caller
has nothing to report with and emits the generic parse failure it emitted
before the check existed.

**Why it is not fixed in 0.5.0.** The tag was already cut and both artifacts
built and verified when this was found. The BEHAVIOUR is right -- a date that
does not exist is refused, which is the entry the release is making -- and the
fix is a diagnostic improvement, not a correctness one. Folding it in means
re-tagging and a fresh ~2h gate, which is Matthew's call rather than mine.

**What the fix needs.** `valid_date_parts` reports WHICH rule failed (an
out-parameter, or a small enum return), its ~10 call sites pass NULL where they
do not care, and the two modifier sites compose a message naming the cause and
the limit: *February 2026 has 28 days*, *month 13 does not exist*, *1900 was not
a leap year*. **THE CONTROL IS THE LOAD-BEARING HALF**: a genuinely malformed
string must STILL get the generic message, or "name the cause" is satisfied by a
build that blames the calendar for every unparseable string -- which is the same
error one direction over.

## `reference.md` illustrated a qualified call with a verb that does not exist

Found by the same artifact verification, from the other side: I wrote
`sqlite.open(...)` in the verification program because the reference uses it to
show what a qualified call looks like, and got `undefined function: sqlite.open
-- the 'sqlite' module does not define 'open'`. The verb is `sqlite.connect`.

**Fixed (one word).** Recorded because of what the sweep after it measured
rather than for the typo: every one of the **76** `module.verb` names
`reference.md` mentions, probed against the binary, and this was the **only**
one that does not exist. So the page is accurate about the module surface and
this was a single illustrative example rather than a rot.

**AND MY OWN PROBE'S FIRST DRAFT REPORTED THREE**, which is the part worth
remembering. `http.events` and `timer.ticks` also answered "the module does not
define" -- because they are **watch sources** (`watch(http.events)`), not
functions, and my probe called everything as a function. A sweep whose false
positives are indistinguishable from its true ones is not a sweep, which is the
lesson the `finio` amount-kind tripwire's first draft already produced when it
reported `pain.001` as broken for having a field called `control_sum`.

**Nothing checks this.** `run_doc_examples.sh` reads `reference.md` in
`:parse` mode, so an undefined verb is a RUNTIME error it cannot see, and this
one was in inline prose rather than a fenced block, so it was outside even that.
A tripwire deriving the verb list per module and checking the page against it is
the shape `run_docs_gate.sh` already uses for `type`'s 27 kinds -- not built,
because the sweep measured one defect in 76 names and the gate costs more than
that is worth until the surface rots again.

---

## Status update on the date diagnostic: fixed, and the fixture had been defending it

Matthew's ruling was to fold it into 0.5.0 rather than ship the wrong sentence
for a release, so the tag was deleted, the fix made, and the tag re-cut.

**THE PART WORTH RECORDING IS NOT THE FIX.** It is that
`examples/datetime_read_layout_test.bas` — written the same morning as the
validation it tests, by me — contained **six checks asserting the false
message**:

```
check("29 Feb in a non-leap ", contains(error.message, "ISO-like"), true)
check("30 Feb ever          ", contains(error.message, "ISO-like"), true)
check("31 April             ", contains(error.message, "ISO-like"), true)
check("1900 is NOT leap     ", contains(error.message, "ISO-like"), true)
check("a contradictory day  ", contains(error.message, "does not fit"), true)
check("day 32               ", contains(error.message, "does not fit"), true)
```

Every one of those is a claim that is **wrong about its own input**.
`2026-02-30` IS ISO-like. `Sunday, 7 March 2026` DOES fit
`DDDD, D MMMM YYYY`. `32/01/2026` DOES fit `DD/MM/YYYY`. The checks passed, the
suite was green, and the green was evidence for a sentence that was false --
because a `contains` against a substring of whatever the binary happened to say
asserts that the binary is consistent, not that it is right. **The assertion was
written by reading the output rather than by deciding what the output should
be**, which is the transcript problem this tree records for goldens, reproduced
one layer up in a fixture whose header says "SELF-CHECKING AND FORCED".

They assert the WHOLE message now, which is the only form that could have
failed: a substring check cannot distinguish a message that names the cause from
one that names something else, and the full text is the contract a book quotes.

**AND THE FIX FOUND ITS OWN BUG BEFORE THE COMPILER DID.** The first draft of
the raise site read

```c
const char *subject = value.kind == VALUE_STRING ? value.as.string : NULL;
value_free(value);
datetime_raise_parse_failure("date", "date", subject, keep);
```

-- a **use-after-free** that would have printed whatever the allocator left
behind, inside a diagnostic, which is the worst possible place for plausible
garbage. It compiled without a warning and the fixture would have passed on most
runs. The subject is copied into a local buffer before the free now, and the
comment beside it says why.

**COST, STATED:** `{date}`/`{time}`/`{datetime}` now carry a 128-byte `why`
buffer and a 64-byte subject copy on the stack per call, and the buffers are
written only on the failing path. Valgrind clean over the fixture, which
exercises both.

---

## The book pin HAD already been bumped with a release, 2026-10-03

Filed the same day `RELEASING.md` gained a warning about this as a *hypothetical*
trap. It is not hypothetical. Checking whether the website was ready to deploy
for 0.5.0, the live page and the repo's own site app **disagreed about which
release the paperback was written against**:

| | says |
|---|---|
| `tedderland/content/projects/gbasic.md` line 603 | *"The book was written against gBASIC 0.3.0 and prints that archive's checksum on paper"* |
| `examples/gbasic_site/site.bas` `book_version()` | `0.4.0` |

`git log -S` settles it: `book_version()` returned `0.3.0` from the day the book
page was created (92fcb96, 2026-09-28) until **a8ef5e3, the 0.4.0 release
commit**, which moved it `0.3.0 -> 0.4.0` in the same hunk as the real version:

```
-    return "0.3.0"
+    return "0.4.0"
-    G = { version: "0.3.0", suites: "158" }
+    G = { version: "0.4.0", suites: "158" }
```

So the `/book` page rendered **"Volume 1 · gBASIC 0.4.0"** about a book written
against 0.3.0, for a release and a day.

**WHY NOTHING CAUGHT IT, which is the part worth keeping.** The three version
gates all read `version: "..."` — `run_docs_gate` derives the wanted version
from `src/main.c` and checks that key in both site apps, and `run_examples`
compares `--version` to the README. **None of them can see a function.** And the
public promise was unaffected, because the live page is a different repository
and nobody edited it, so there was no symptom anywhere: the site suites passed,
the docs gate passed, and the only observable was a sentence on a prototype page
that nobody had reason to read.

**It was found by asking a question about something else.** Not by a sweep, not
by a gate — by comparing two documents that are supposed to agree while
answering "is the website ready to deploy". That is the same way the stale
`CLAUDE.md` inline-modifier claim surfaced an hour earlier: the question was
about a book, and the defect was in a file nobody had cause to re-read.

**Fixed**, with the account written at the definition rather than only here, so
the next release's bump meets the explanation at the point of the mistake.

**NOT FIXED: there is still no gate.** A check is statable — `book_version()`
must not equal `src/main.c`'s version — and it would have caught this exactly.
It is **not free**: it fires legitimately for one commit whenever a new edition
*is* pinned to the current release, which is precisely what Volume 2 may do. That
is the PLAT-WARN trade (a silent failure that breaks a printed promise against a
false positive a human clears once per book) and it looks worth taking, but it is
a judgement about somebody else's workflow and is **Matthew's call, not mine** —
recorded here rather than added quietly.

---

## From the books session, drafting Volume 2 Chapter 10 — 2026-10-04

Two findings, measured against the **published 0.5.0 package**
(`gbasic-0.5.0-linux-x86_64-full`, sha256 `581d191e…`), not a working tree.
Each number below is stable across three runs.

### 1. `link` costs exactly what `copy` costs at `new`

5000 derivations of a prototype whose one field is a 400 000-character
string:

```
copy     0.0245 s
link     0.0245 s
exclude  0.00093 s
```

`link` exists to say *do not give each instance its own*, so a reader who
reaches for it as an optimisation gets nothing — the two are
indistinguishable in both directions. `(exclude)` is the only policy that
makes the field free, by a factor of twenty-six.

**And derivation is not O(fields).** The cost is proportional to the size of
the field. 5000 derivations of a 100 000 / 400 000 / 1 600 000-character
field cost 0.0070 / 0.0248 / 0.0987 s — linear in the payload.

**The strangest half: keeping is cheaper than dropping.** 5000 derivations
appended to an array cost 0.0041 s; the same 5000 assigned to a variable
that is immediately overwritten cost 0.0255 s. Six times, backwards from any
prediction, which points at make-and-discard churn on a large allocation
rather than at `new` itself.

**What is asked.** Whether `link` is *meant* to cost what `copy` costs — if
the cell really is shared, the per-`new` work should be a refcount and not
something that scales with the value — and whether the keep-versus-drop
asymmetry deserves a line in *Performance traps*. The chapter prints all
three as measurements and deliberately claims no mechanism for them.

**How this was missed for weeks, which may be the useful part.** Every
*behavioural* claim in that chapter's plan sat in a gated block; not one
*cost* claim did. The plan had carried "derivation is O(fields) regardless
of record size" since the outline, and nothing could ever have contradicted
it. A cost sentence is exactly the kind a reader acts on, by restructuring
code.

### 2. `remove_key` severs `link` and preserves `reset` — still undocumented

Re-measured at 0.5.0, unchanged from the 0.3.0 report (swept item 9). A
`link` field chains correctly through two levels of `new`, but a record that
has been through `remove_key` is linked to nothing, while a `reset` policy
on it still re-fires.

The book now states it as a rule and supplies the rationale that makes it
defensible — `remove_key` returns a *new* record, and a new record has no
identity to share. That is the book inventing a justification the authority
does not give. **One sentence in *Objects* would retire this**, either way.

### Not a finding, recorded because it closes one

**`chars`, `bytes`, `notation.to_text` on a live handle, and the reference's
`mid` rationale are all confirmed fixed at 0.5.0**, each re-measured here
before the ledger entry was marked. The `mid` one came with
`tests/run_stridx.sh` holding the costs to a ratio across a size step, which
is the right shape and is why that page cannot go quietly stale again.

### And four more closed, found by a route worth describing

Volume 2's **chapter plans** are still gated — 230 measured blocks written
against 0.3.0 while the chapters were being outlined. Re-running them against
0.5.0 turned ten of them red, and **every single failure was this language
getting better**. Listing them because the set is a decent summary of what
0.5.0 did to a book:

| the plan said | 0.5.0 |
|---|---|
| `dates.select({nosuch: 1}, …)` silently answers | refuses, and names the whole 15-word vocabulary |
| `"\d"` is `invalid escape sequence` | keeps both characters, warns, and the pattern matches |
| `invalid function call: sq` | `undefined function: sq`, pointing at `has_builtin` |
| `invalid function call: stats.mean` | `'stats' does not define 'mean'` |
| `send: message is too large for one frame` | names 120013 and 106496, and says what to do |
| `notation.to_text` of a function → `"<function greet>"` | refuses, and says why text cannot carry a live handle |
| a library's `on warning print` defeats `main`'s `on warning stop` | the caller's guarantee holds |
| `print {end of month}"…"` is a parse error | answers; every shape works inline now |
| `"10"{number}= 10` → `compare modifier not found: number` | `true` |
| a nested instance in an **array** does not re-derive | it does, at any depth |

Two of those — the `dates.select` name check and the `send` figure — were
filed here and had no visible owner; finding them fixed by a gate rather than
by a reply is the system working.

**The `dates.select` one gave a chapter its argument back.** Volume 2's
Chapter 4 offers two reasons to prefer a spec *record* over a string
mini-language, and typo-catching was one of them. At 0.3.0 the check did not
exist, so the chapter had to drop that half and stand on storability alone.
It stands on both again.

## From the Volume 2 readthrough — 2026-10-04 (filed late, 2026-10-05)

Three findings. These were written into the book's own ledger during the
readthrough and **were not carried across to this file at the time** — an
oversight on the books side, caught a day later when the author asked
after this file. They are measured against the published 0.5.0 package
(`gbasic-0.5.0-linux-x86_64-full`), not a working tree.

Two of them concern each other, and are worth reading in order: finding 40
establishes a behaviour, and finding 39 is a diagnostic that denies it in
the interpreter's own voice.

### 39. Warning 2101 states a reason that is not true of the run it fires on

**RESOLVED 2026-12-02** (the pre-1.0 sweep): 2101 now says *a function that
updates a value it was given changes its own copy and returns it, so dropping
the result loses the update*, which is true of the runs it fires on; 2125's
"(a gBASIC function cannot change its caller)" went the same way.

The text is *the result of 'f' is discarded; a gBASIC function cannot
change its caller, so an update returns the new value and dropping it does
nothing (assign it, or return nothing)*.

The check behind it is purely syntactic — a bare call statement, a
non-`nothing` return, a user-defined function — and does no reachability
analysis at all. So it fires on runs where dropping the result changed the
caller's own data:

```
function tick()
    g.n = g.n + 1
    return g.n
end function
program main(args)
    g = { n: 0 }
    tick()                  ' warns: "dropping it does nothing"
    print "g.n = " + g.n    ' g.n = 1
end program
```

and, worse, through an argument — which the clause *cannot change its
caller* denies outright:

```
function touch(x)
    x.shared = "TOUCHED"
    return x
end function
program main(args)
    p = { shared (link): "orig" }
    touch(p)                      ' warns: "dropping it does nothing"
    print p.shared                ' TOUCHED
end program
```

**What is asked.** Not that the warning go away — an update API called for
effect is exactly the defect it was built for, and it earns its place. What
is wrong is the justification clause, which teaches a reader a rule the
language does not have. *Dropping the result of a function whose only
effect is its return value does nothing* would be true, would still carry
the advice, and would stop contradicting finding 40.

### 40. `link` crosses an argument copy, and nothing says so

**RESOLVED 2026-12-02**: docs/reference.md's `link` row says the cell is
shared through a function's argument copy and not across `spawn` or
`serialize`. And 2125, which said such a write "is lost when it returns"
while the caller printed it, is no longer said of a record holding a `link`
(run_warning_model's warn_param_copy control).

An argument is a copy; a `link` field is one shared cell. Nothing in the
reference or in any diagnostic says what happens when the two meet. The
answer is that `link` wins:

```
function touch(x)
    x.shared = "from the function"
    x.name = "from the function"
    return 0
end function
program main(args)
    proto = { name (copy): "unnamed", shared (link): "Main" }
    a = new proto
    touch(a)
    print a.name          ' unnamed      -- copied, as documented
    print a.shared        ' from the function
    print proto.shared    ' from the function
end program
```

Derivation is not required. A plain record literal annotated `(link)` and
never `new`'d behaves the same way, as does one nested in an array, and one
returned from a function. The cell survives every in-process copy. It does
**not** cross a `spawn`, which is correct and is the one boundary the
reference does state.

This is consistent behaviour and arguably the only sensible meaning of
`link`. It is filed because it is the single exception to the language's
most-repeated promise, and because finding 39's diagnostic asserts its
opposite.

### 41. A watcher's `principal()` is the scope at the top of the drain

Volume 2 said flatly that a watcher does not inherit a principal. That was
the book overreaching — the reference is careful and says only that an
**event-loop** watcher does not inherit. A body runs on three occasions and
inherits on two of them, because both execute inside the mutating code:

```
program main(args)
    v = 0
    with principal({ user: "alice" })
        watch wv(v)
            print("   watcher sees: " + encode(principal()))
        end watch
        v = 1
    end with
end program
'   watcher sees: {"user":"alice"}      (registration)
'   watcher sees: {"user":"alice"}      (the mutation)
```

The consequence is the part wanting a decision. A write only *enqueues* a
watcher, so a `with principal` block opened inside a watcher body has
already closed by the time the drain is serviced — and the watcher then
runs under whatever scope was open at the **top** of the drain:

```
watch wv(v)
    print("    audit logs: " + encode(principal()))
end watch
watch wt(t)
    with principal({ user: "bob" })
        v = v + 1
    end with
end watch
with principal({ user: "alice" })
    t = 1
end with
'     audit logs: {"user":"alice"}
```

`bob` made the write; the audit line says `alice`.

This is consistent with the execution model and is not a bug in the
principal — it is what deferral means. It is filed because a watcher is the
obvious place to put an audit line, `principal()` is the obvious thing to
read there, and the result is a confident misattribution with no
diagnostic. If a principal is meant to be auditable, the language may want
either a watcher body to carry the scope of the write that enqueued it, or
`principal()` inside a deferred body to refuse rather than answer with a
scope that did not make the write.

**RESOLVED 2026-10-07** (073edcba): a queued body carries the principal of the
write that queued it, so the example above logs `{"user":"bob"}`; held by
`tests/run_principal.sh`. Marked here 2026-12-05, when the 1.0 survey listed it
as open (docs/compatibility_1_0.md §5.2 question 31).

## 2026-10-03 — CC — while: the Windows suite sweep (native_workbench under a build without GI)
- **Type:** language-surprise
- **Severity:** low
- **What:** `examples/native_workbench/workbench.bas` documents its `inspect`
  and `process` modes as "pure gBASIC, no GI", and run_native_workbench.sh runs
  them "always". On a build without gobject-introspection (Windows; also a lean
  Linux build) the app fails in EVERY mode with "gobject-introspection support
  is unavailable" at the `load gi` that sits after the headless branches have
  already returned -- because a `load` that is a DIRECT CHILD of the `program`
  block is pre-registered, so it runs before `main` executes a line. Measured
  the way out (one probe each, Windows build): a `load gi` inside `if false`
  and one inside an uncalled function are NOT hoisted -- both programs ran past
  them on a build with no GI.
- **Workaround:** the suite asks the binary (`build_has gi`) and skips the whole
  app with that reason. The example could guard its GI loads instead, which
  would let the headless modes run everywhere; not done here because the GI
  modes it could disturb cannot be run on either test machine.
- **Status:** BY DESIGN (2026-10-03, Matthew): `load` hoists like a declaration,
  not a statement. Not a defect; struck from the open ledger (item 51).

## From the books session re-pinning Volume 2 to 0.7.0 — 2026-10-10

One finding. Filed the same sitting it was written, which is the books
session's rule now rather than its aspiration.

### 42. `docs/reference.md` lists `end` and `next` as words that cannot be names, two paragraphs above saying they can

**Where.** `docs/reference.md` at `v0.7.0`, the *Lexical Rules* section,
line 104 onward.

The block is introduced with:

> Keywords are matched **case-insensitively**. There are 48, and 46 of them
> cannot be used as a variable, parameter or function name:

The fenced list under it holds **48** words, not 46. The two extra are
`end` and `next`. Two paragraphs further down the same page:

> The remaining two — **`end` and `next`** — are recovered as identifiers by
> the grammar and *may* be used as ordinary names. That is why closing a
> `for` with `next` costs no reserved word (see Statements).

**The binary agrees with the prose, not the list.** Measured against the
published 0.7.0 archive
(`49ee549432999c707bef7a609e870f24e82543c36bf1f41a4f340a69b8d822c8`):

```
program main(args)
    next = 5
    end = 7
    print string(next + end)
end program
```
```
12
```

And the control, so this is not a claim that nothing is reserved:

```
program main(args)
    excluding = 1
end program
```
```
parse error at excl.bas:2:5: syntax error, unexpected EXCLUDING --
'excluding' is a reserved word and cannot be used as a name
```

That diagnostic is good and is not what this is about.

**What happened, as far as the tags show.** At `v0.5.0` the sentence read
*"There are 46, and 44 of them cannot be used"* and the list held 44,
omitting `end` and `next` — consistent. At `v0.7.0` the sentence was
correctly updated to 48/46 for `excluding` and `intersecting`, but the list
gained **four** words rather than two. The arithmetic in the sentence is
right; the list is what drifted.

**Suggested fix:** drop `end` and `next` from the fenced list, leaving 46.
The sentence and the grammar are both already correct, so nothing else
moves.

- **Status:** FIXED 2026-10-10 (platform session), and the suggested fix was
  RIGHT about the list -- verified against the tags before taking it, because
  "delete two words from a list of keywords" could as easily have been the
  wrong half. It is not: at v0.5.1 the sentence read 46/44, the list held 44,
  and `end`/`next` were absent, so the list has meant *the words that cannot be
  names* since it was written and 0.6.0's edit added four words where two
  belonged. The list is 46 again.

  **A SECOND DEFECT CAME OUT OF CHECKING, pointing the other way**, which is why
  the one-line fix alone would have left the page wrong. The exception prose said
  `end` and `next` "may be used as ordinary names", and measured in all four
  positions they may not:

  | | variable | record field | parameter | function name |
  |---|---|---|---|---|
  | `end` | yes | yes | **no** | **no** |
  | `next` | yes | yes | **no** | **no** |

  `function end(a)` answers *`'end'` is a reserved word and cannot be used as a
  name* -- the page contradicted at the one place a reader acts on it. So both
  halves were wrong, in OPPOSITE directions, and each needed a different method
  to find: counting for the list, running the binary for the sentence.

  **And the comparison is now in gBASIC's CI**, which the entry offers and is
  worth having: `tests/run_docs_gate.sh` checks the page's stated total against
  what it lists (the books generator's own check, and the one that found this)
  AND the listed words plus the two named exceptions against `src/lexer.c` as a
  set. THE UNION IS THE PROPERTY, not the list -- a tier comparing the list
  alone to the lexer would fail correct documentation, since the list is
  deliberately 46 of 48, and that is exactly the mistake the first draft of the
  tier made. Four perturbations proven red, including the 0.6.0 defect itself.

**How it was found, which may be the more useful part.** Not by reading the
page — by a cross-check in the books repo. `tools/build-appendix.py` reads
this reference at the pinned tag to generate Volume 1's appendix, and it
compares the count the page *states* against the words the page *lists*,
because those are two independent statements of one fact. It refused to
generate:

```
build-appendix: the reference says 46 keywords cannot be used as names
and lists 48
```

Worth noting against the previous commit here (*"the documentation was NOT
up to date, and the stale parts were where 0.7.0 would put them"*): this is
one more of those, in the same release, and it is the kind that a docs
readthrough is poorly suited to catching — the sentence and the list are
both individually plausible, and only counting them finds the disagreement.
If that comparison is worth having in gBASIC's own CI, it is about fifteen
lines, and the books repo will keep running it either way.

## No published 0.7.0 package can run a GUI, and the stdlib says it can

**Status: reported by the books session, 2026-10-10. Not a language defect --
a release-build configuration one, and the most consequential thing the book
has found in this release.**

Found while writing `bound` into Chapters 9 and 18. The books repo verifies
against the PUBLISHED archive rather than a build, which is the only reason it
was visible: a build from this tree has gobject-introspection and works.

```
$ gbasic gui.bas            # load gtk / program main(args) / print "a window"
runtime error at .../share/gbasic/stdlib/gtk.bas:1:1: gobject-introspection
support is unavailable; install libgirepository-2.0-dev (GLib >= 2.80) and
rebuild
```

**Read the last two words.** A binary release telling its user to rebuild is a
compile-time option that was off when the artifacts were built. Measured in
every position reachable from here, because one position is what made the
previous finding half wrong:

| position | result |
|---|---|
| `-linux-x86_64-full.tar.gz` | ships `gtk.bas`, `gtkui.bas`, `gtksourceview/`; `load gtk` refuses |
| `-linux-x86_64.tar.gz` (base tier) | identical stdlib listing, 66 entries; refuses identically |
| `ldd` on both binaries | zero `girepository` or `gtk` links |
| this host's girepository | `pkg-config --modversion girepository-2.0` -> **2.88.0**, past the stated 2.80 |
| `-x64.msix` (Windows) | carries `gtk.bas`, `gtkui.bas`, `gtksourceview/gbasic.lang`, **zero DLLs** |
| `-gui`, `-desktop`, `-min`, `-core`, `-slim`, `-base`, `-runtime` | 404; only `-full` and the base tier exist |

The dependency is present on this machine and the binary is not linked against
it, so this is the build, not the environment.

**Why it is worse than an absent library.** Every other signal says the feature
shipped. The two stdlib files are in the package, `load gtk` finds them, and the
refusal arrives from inside a file the reader can open. A reader concludes their
system is wrong and goes looking for a package to install -- and installing it
changes nothing, because the binary was already built without it.

**The ask, either way round**: build the release artifacts with
gobject-introspection, or leave `gtk.bas` and `gtkui.bas` out of packages that
cannot run them and say so on the download page. Shipping the library without
the support is the one combination that misleads.

**What it cost the book.** Chapter 18 said *"The GTK bindings exist and work, on
Linux"*. That is now a measured block showing the refusal, plus the honest
statement: at 0.7.0 a GUI means building the interpreter yourself. The verdict
was already *not yet*; the reason is narrower and harder than a platform count.

### And two smaller ones from the same sitting

**The two GUI documents a reader is told to read first never mention `bound`.**
`docs/gui_cookbook.md` §2 (*"State in callbacks -- read this one first"*, "The
single biggest trap") and `docs/gui_tutorial.md` §3 (*"The thing that will bite
you: no closures"*, "Read this before writing a single handler") contain zero
occurrences of `bound(`, while `docs/reference.md` says plainly: *"A GTK signal
handler and a gi event-source callback carry their context (since 0.6.0). This
is what `bound` was for."* Same shape as the acknowledged `docs/tutorial.md`
gap, but sharper -- these two do not merely omit the feature, they teach a
workaround for the trap it removes. A reader following the project's own
first-read advice writes the registry-smuggling pattern and never learns there
is an alternative.

**RESOLVED 2026-12-02**: the `key` paragraph says two groups, not SQL's one,
and that the aggregates merge them.

**`key`'s absence rule is described as SQL's, and SQL has one NULL.** The page
says absences *"group together (as SQL's `GROUP BY` does with `NULL`)"*.
Measured in four positions:

```
key(nothing) = key(nothing)     ->  true
key(unknown) = key(unknown)     ->  true
key(nothing) = key(unknown)     ->  false      <-- the sentence reads as true
key(nothing) = key("nothing")   ->  false      <-- this half is right
encode(key(nothing))            ->  "z:"
encode(key(unknown))            ->  "u:"
```

Two absence groups, not SQL's one. The behaviour is consistent with `=` and with
`unique` and I am not asking for it to change; the prose is what invites the
wrong reading, because a reader who knows `GROUP BY` concludes the false thing.
Worth noting too that the aggregate rules a few pages earlier deliberately merge
`nothing` and `unknown` while `key` deliberately separates them -- a real seam,
crossed by anyone who groups with `key` and then aggregates, and the `key`
paragraph is the place to say so.

## From the books session generating Volume 2's Appendix A — 2026-10-11

Volume 2 had no Appendix A. Generating one meant running Volume 1's generator
against 0.7.0, and the generator asked a question nobody reading had thought to
ask of these lists: *is this all of them?* Three times the answer was no.

All measured against the published `gbasic-0.7.0-linux-x86_64-full.tar.gz`
(sha256 `49ee5494…`), never a build.

### `has_builtin` denies four functions the same binary runs

`has_builtin` exists so a program can degrade gracefully on an older release.
On the published archive it answers **false** for four documented functions:

```
pbkdf2_sha256   false   pbkdf2_sha256("pw","saltsaltsaltsalt",1000,32)  -> 32 bytes
pbkdf2_sha512   false                                                    -> 64 bytes
scrypt          false   scrypt("pw","saltsalt",16384,8,1,32)             -> 32 bytes
warning         false   warning("a message of my own")  -> [2100] on stderr, run continues
```

All four work in 0.3.0 too, so this is not a regression.

**This is DOGFOOD 47 again.** That item reported `mod`, `concat` and `merge`
answering false while being callable. All three answer **true** at 0.7.0 --
thank you. These four were not caught, and the reason looks structural rather
than careless: `gbasic_builtin_function()` in `src/builtins.c` is a
hand-maintained array of string literals parallel to the dispatch that actually
resolves a call. Nothing holds the two together, so a fix goes name by name and
the names nobody reported stay wrong.

**The three KDFs are the ones that matter.** The whole point of guarding a call
with `has_builtin` is to take a safe path when the function is absent, so a
program that does the careful thing --

```basic
if has_builtin("pbkdf2_sha256") then
    key = pbkdf2_sha256(passphrase, salt, 600000, 32)
else
    ' something weaker
end if
```

-- takes the weaker branch **on a release that has the stronger one**. The
reference's own worked example for `aes_gcm_encrypt` derives its key with
`pbkdf2_sha256`. Silent, in the security path, and the more carefully a program
is written the more certainly it hits it.

Suggested fix is not the four names: derive that array from the dispatch, or
hold the two to each other with a tripwire of the kind `tests/run_docs_gate.sh`
already runs for `builtin_type_name` -- which is this same problem solved
properly, one file over.

### No section of `reference.md` enumerates the builtins, and one looks like it does

Volume 1's Appendix A promises *every function that is there without loading
anything* and is **thirty-five short**. The generator read its candidates from
`## Core Builtin Functions`, whose heading reads as an enumeration. What that
section does not carry:

| documented under | builtins |
|---|---|
| `## Types` | `byte_slice`, `byte_find`, `to_bytes` |
| security | `sha256`, `sha512`, `sha1`, `md5`, `hmac_sha256`, `hmac_sha512`, `hmac_sha1`, `ed25519_keypair`, `ed25519_sign`, `ed25519_verify`, `aes_gcm_encrypt`, `aes_gcm_decrypt`, `random_bytes`, `bytes_equal`, `password_hash_cost` |
| encodings | `base64_encode`/`_decode`, `base64url_encode`/`_decode`, `hex_encode`/`_decode`, `base32_encode`/`_decode` |
| compression | `compress`, `uncompress` |
| the actor model | `send`, `receive`, `self`, `monitor`, `demonitor`, `watchers` |
| `with principal` | `principal` |

All thirty-five need no `load`, all answer `has_builtin` true, all run on the
published archive.

**Not a request to reorganise the reference.** The crypto functions are better
documented together than scattered alphabetically, and the actor functions
belong with the actor model. What is missing is a machine-readable roll-up --
exactly what `<!--TYPEKINDS-->` already is for `type`. One fenced block of every
builtin name, gated against the dispatch, would make every downstream claim
about "all the builtins" checkable instead of plausible. This book is one
downstream consumer; `has_builtin` is another.

### The `## Types` bullets say twelve; `TYPEKINDS` says twenty-seven

Four thousand lines apart, and nothing on the first says it is a subset.

The twelve are a real list -- the kinds a program **writes**, as a literal or
through a modifier. The twenty-seven are what `type` answers. Both correct;
neither says which it is. **This is the same defect that was already found and
fixed once**: Chapter 2 of Volume 2 printed twelve because it read the bullets,
and the fix was the `TYPEKINDS` table and its tripwire -- which is excellent,
and which left the bullet list exactly where it was, still looking like the
answer to "what kinds of value are there". Volume 1's Appendix A reads it and
prints twelve under *The kinds of value*.

One sentence under the bullets closes it: *these are the kinds a program writes
for itself; `type` answers for more than these -- see Type Inspection.*

Incidentally: `gvariant` is behind `#if HAVE_GIR`, so no published build can
produce one. Same compile-time switch as the GUI finding, turning up in a second
place.

### Findings 39 and 40 re-measured, since the changelogs are silent

Both filed 2026-10-05, absent from every changelog 0.5.1 through 0.7.0. **Both
reproduce exactly at 0.7.0** -- measured, not inferred from the silence.

- **2101's justification clause.** `touch(p)` still warns *a gBASIC function
  cannot change its caller* on a run where `p.shared` becomes `TOUCHED`.
- **`link` crossing an argument copy.** Unchanged, and the reference's `link`
  row is unchanged with it: *a write through the prototype, instance, or any
  sibling is visible to all*. A parameter is not a sibling, and a reader
  holding the argument rule has no reason to think that row is about them.

**The book half of 40 is closed** -- Chapter 9 now measures it and says it in
so many words -- so the book is no longer waiting on a fix. What remains is one
request wearing two hats: the single exception to the language's most-repeated
promise is stated nowhere that promise is stated, and one shipped diagnostic
asserts its opposite.

Finding 41 needs no re-measurement. It was about the book, not the language --
Chapter 11 overreached where the reference was careful -- and it was fixed when
the chapter was.

### `encode(error)` logs the error and loses it

Same session, found while re-checking finding 40.

`error` hands back an object on its first bare read and `false` after --
documented and deliberate. `encode(error)` is a bare read, so the obvious way
to log a failure is also the way to discard it, and neither placement works:

```basic
on error goto next
x = number("nope")
print "logged: " + encode(error)       ' the whole nine-field object
if error then
    print "the check fired"
else
    print "the check did not fire"     ' <-- this is what runs
end if
```

**Rule 2 defeated by a `print`.** An error that cannot be dropped
unacknowledged was acknowledged by something whose name says it only reads.
Put the log inside the block instead -- what every other language wants -- and
`encode(error)` answers `false`, because the condition claimed it on the way
in. No diagnostic either way.

**The semantics are right and I am not asking for them to change.** `e = error`
is the correct idiom and the book teaches it; `error.field` never touches the
flag. Two things make the wrong guess likelier:

- `type(error)` answers `"boolean"` and `is_record(error)` is `false`, both
  while a bare read is handing back a nine-field record. A reader who checks
  what they are holding concludes there is no object to serialise.
- `encode` is the one bare read that reads as an inspection. `e = error` looks
  like taking a copy; `if error then` looks like a question that consumes;
  `encode(error)` looks like neither.

A warning on a bare `error` in a call argument would catch both. Whether that
earns a code is your call -- but a clause beside *the error object once,
`false` thereafter* saying **every** bare read claims it, `encode` included,
costs nothing.

**Incidentally**: `error` carries nine fields, not the eight our Chapter 13
listed. The ninth is `severity`, which reads `"error"`; `warning.severity`
answers `nothing`, so the two objects genuinely differ. Our chapter was wrong,
is fixed, and the list is now measured rather than typed.

## Status: the reserved-word fix is adopted, and the lean checksum checks out three ways

Not findings. Two loops closed, recorded because both were collaborative.

**`a7bcc8c` is now the books' `docs_commit` for Volume 2.** Verified before
taking rather than after: it descends from `v0.7.0`, `src/lexer.c` and
`src/parser.y` are byte-identical across the range so the corrected text
describes exactly the pinned binary, and the only other `reference.md` commit
in range is `f63132a` (the EDGAR platform claims, nothing the book gates).
`src/eval.c` does differ in range, and the two tools that read it -- the
modifier enumeration and the `type`-answer cross-check -- read it AT THE TAG,
so the binary-derived surface stays pinned to the binary.

It cost one line on our side and the way it cost it is worth a sentence: the
sentence changed from *"and 46 of them cannot be used"* to *"and these 46
cannot be used"*, and our extractor matched only the old phrasing -- so it
would have refused the very correction the mechanism exists to accept. A
pattern written against one wording rejects the fix. It reads both now.

Appendix A is byte-identical afterwards, which is the right outcome: the
correction fixed a document, not a claim the book was making.

**The lean 0.3.0 checksum printed on page 9 is correct**, checked against the
published site rather than against the book:

```
printed on page 9    4a5bdf1ee22e7a01...1183a3d6
the site's sidecar   4a5bdf1ee22e7a01...1183a3d6     .tar.gz.sha256
the file served      4a5bdf1ee22e7a01...1183a3d6     797557 bytes, hashed
```

Three-way agreement, and the `-full` sidecar agrees with the pin as well. First
time anybody has looked since the book was set. `.gbasic-version` now records
`package_lean` / `sha256_lean` / `source_lean` and `check-version.py` accepts
any `sha256*` key the pin names, so a printed claim is a checked one -- which
was your point, and it was right.

Re-fetching stays out of the book's build on purpose: a gate must not depend on
the network. The build holds the page to the pin; the pin records what the
world said when somebody went and asked. Your deploy-time check over the five
files is the other half and the two do not overlap -- you hold the archive to
its sidecar, we hold the printed page to the pin, and the printed page is the
one that cannot be corrected. Recorded in our manifest as REPORTED rather than
verified, since no such check is visible at `master` from here.

## Thirteen of the sixty-five libraries cannot be loaded on the published `-full` archive

Found while gathering facts for Volume 2's Getting Started -- the page that has
to tell a reader which download to take and what it will do.

**This is the GUI finding again, nine libraries wider.** That one reported
`load gtk` failing on every published build. Sweeping all sixty-five against
both published 0.7.0 archives, one `load` per process, probe file kept out of
the extracted trees so nothing resolved to the wrong stdlib:

| | `-full` | lean |
|---|---|---|
| **do not load** | **13 of 65** | **21 of 65** |

On `-full`, the tier the book is pinned to and recommends:

| cause | libraries |
|---|---|
| `gobject-introspection support is unavailable` | `gtk`, `gtkui`, `datagrid`, `sourceeditor` |
| `XML support is not available in this build` | `finio_all`, `finio_camt`, `finio_iso20022`, `finio_pain001`, `insiders`, `mdna`, `ownership` |
| `ODBC support is not available in this build` | `discovery` |
| `PostgreSQL support is not available in this build` | `retrieval` |

The lean tier adds SQLite (`dbframe`, `edgar`, `screener`) and WebClient
(`llm`, `market`, `mcp`, `agent`).

**The diagnostics are good** -- each names the missing dependency, three of the
four say what to do, and they fire at load time rather than at the first call.
No complaint about the messages. The gap is that nothing connects them to the
catalogue: our `check-libraries.py` holds Chapter 15's list to `stdlib/` at the
pinned tag in both directions and is right about every file. It never asks
whether the published binary can load them.

Third instance of the same gap -- the stale pin, the GUI, now this. The files
are in the archive; four subsystems were compiled out of the binary beside
them.

**What would you like to be true?** Four options as we see them, and the choice
is yours, not ours:

1. The release builds with XML, ODBC and PostgreSQL on, and the archive matches
   its own library tree.
2. The download page says which tier carries what, so a reader can choose
   knowingly.
3. The libraries that cannot work in a given build are not shipped in it.
4. Nothing changes and the books carry the table.

We are doing 4 regardless, because a reader who follows Chapter 15's catalogue
to `load ownership` currently gets a runtime error on line 1 with nothing wrong
with what they typed.

### And `has_builtin` is tier-blind, which is finding 46 inverted

On the lean archive:

```
has_builtin("sha256")          true    sha256("abc")   -> hashing requires OpenSSL (libcrypto); rebuild with it installed
has_builtin("aes_gcm_encrypt") true    aes_gcm_encrypt -> AES-GCM requires OpenSSL ...
has_builtin("password_hash")   true    password_hash   -> Password hashing support is not available in this build
has_builtin("compress")        true    compress        -> unknown function: compress
```

`has_builtin` affirms `compress` while the same binary calls it **unknown
function**. 46 reported the registry denying four callable builtins; this is the
registry affirming ones the build cannot run, and it is worse: 46 made a careful
program take a weaker path, this makes a careful program crash on the branch it
checked for.

One fix for both, and it is the one 46 already asked for: derive
`gbasic_builtin_function` from what the build actually has rather than from a
hand-maintained array of string literals. `has_builtin` is documented as the way
to degrade gracefully across releases, and on two of the three published
artifacts it cannot answer the question it exists for.

## `notation` round-trips three of six datetime precisions — with the two-line fix, measured

The author asked whether this was worth fixing in gBASIC now. We think yes, and
it is smaller than it looks. Measured against the published 0.7.0 `-full`
archive.

`notation` picks a datetime's modifier tag from its printed form, and the
choice is wrong for half the precisions the language has:

| precision | `string(v)` | tag written | read back as | |
|---|---|---|---|---|
| year | `2026` | `{time}` | **raises** *time modifier expects an ISO-like time string* | ✗ |
| month | `2026-03` | `{date}` | `2026-03` | ✓ |
| day | `2026-03-15` | `{date}` | `2026-03-15` | ✓ |
| hour | `2026-03-15 12` | `{datetime}` | **`2026-03-15 12:00:00`** | ✗ |
| minute | `2026-03-15 12:05` | `{datetime}` | **`2026-03-15 12:05:00`** | ✗ |
| second | `2026-03-15 12:05:03` | `{datetime}` | `2026-03-15 12:05:03` | ✓ |

Our Chapter 16 filed only the year case, because it is the one that raises.
**The hour and minute cases are worse**: they come back as second-precision
values that compare unequal to what was written, with no diagnostic anywhere. A
program that stores an appointment to the minute and reads it back has a
different value and nothing tells it so.

### Cause: `_tag_of` in `stdlib/notation.bas`

```basic
if t = "datetime" then
    s = string(v)
    if not contains(s, "-") then
        return "time"              ' a bare year has no hyphen either
    end if
    if contains(s, " ") then
        return "datetime"          ' but {datetime} forces seconds on read
    end if
    return "date"
end if
```

*No hyphen* is read as *this is a time of day*, which a bare year satisfies. And
`{datetime}` is chosen for anything with a space, while `{datetime}` is
documented to force second precision -- so it is only safe for a value that
already has seconds.

### Fix

**`{date}` takes its precision from the string** -- your own Chapter 4 rule, and
what makes this cheap. It accepts all six shapes and returns each unchanged, so
the writer never needs `{datetime}` except where it is harmless:

```basic
            s = string(v)
            if contains(s, ":") and not contains(s, "-") then
                return "time"
            end if
            if count(split(s, ":")) = 3 then
                return "datetime"
            end if
            return "date"
```

Two changed lines. **Tested, not proposed**: a copy of `notation.bas` patched in
a scratch directory and loaded beside the probe, against the pinned binary.

```
year     { v {date}: "2026" }                     round-trips true
month    { v {date}: "2026-03" }                  round-trips true
day      { v {date}: "2026-03-15" }               round-trips true
hour     { v {date}: "2026-03-15 12" }            round-trips true
minute   { v {date}: "2026-03-15 12:05" }         round-trips true
second   { v {datetime}: "2026-03-15 12:05:03" }  round-trips true
time     { v {time}: "12:05:03" }                 round-trips true
```

Seven of seven, where the stock library raises on the first and silently loses
two more. The same patched library was then run over money, duration, `{file}`,
`{dir}`, a nested dated record, scalars and both absences -- all unchanged, so
the change is confined to the datetime branch. Control: the identical program
with the stock library raises at `notation.bas:649`.

The second condition keeps `{datetime}` on the common full-precision case
instead of writing `{date}` for everything -- which also round-trips, but puts
`{date}` on a value carrying a clock time. That one is readability. **The first
condition is the fix.**

### And one that is already fixed, with thanks

A function value no longer degrades silently to a string. It refuses with
*notation: a function value cannot be written as text (<function greet>) -- it
is a live handle rather than data, and writing it would read back as a string*,
which is a message that explains itself. Our Chapter 16 carries it verbatim.

### Also answered by a release: `compare modifier not found`

We filed that `("10"{number}= 10)` reported a modifier that plainly exists as
missing, and guessed a missing branch. It was supplied somewhere between 0.3.0
and 0.7.0:

```
("10"{number}= 10)    0.3.0  raises compare modifier not found: number
                      0.7.0  true
("10"{number}= 11)    0.7.0  false
(" 10 "{trim}= "10")  0.7.0  true
```

Chapter 8 teaches and measures the fixed behaviour, so nothing is owed. The two
messages that remain are both right: `{caseless}` in assignment position gives
the good mirror message, and a name that does not exist still gives *compare
modifier not found: xyzzy*. Closing it on our side.

---

## 2026-10-11 — CC — while: building `stdlib/rules.bas` (the rules library, increment 1)

- **Type:** bug
- **Severity:** medium
- **What:** **A deeply nested value segfaults the interpreter at TEARDOWN,
  after the program has printed its answer and succeeded.** No library
  involved, no recursion in the gBASIC program — the nesting is built by an
  ordinary `while` loop:

  ```basic
  program main(args)
    n = number(args[0])
    e = { kind: "leaf" }
    i = 0
    while i < n
      e = { kind: "node", args: [e] }
      i = i + 1
    end while
    print "built " + string(n) + " deep, kind " + e.kind
  end program
  ```

  Measured on an 8 MB stack, bisected:

  | nesting | depth that works | depth that crashes |
  | --- | --- | --- |
  | record in a record (via a one-element array) | 21 000 | 22 000 |
  | array in an array | 40 000 | 60 000 |

  The crash is **after** the program's own work: `built 22000 deep, kind node`
  reaches stdout, and then exit 139 and a core dump. So the signature is a
  program that visibly succeeds and a shell that reports a segfault — which is
  the inverse of the usual one, where a crash eats the buffered output and the
  failure looks like it happened at line 1.

  The cause is almost certainly recursive `value_free` over the nested
  structure: freeing is the only thing left to do at that point, and the two
  boundaries differ by about the ratio of the two containers' per-level frame
  cost.

- **Why it matters beyond the number:** this is the one depth limit a program
  cannot defend itself against. `try_decode` caps parser nesting at 10 000 and
  the rules library caps its own evaluation walk at 100, but **both of those
  refuse a tree that already exists**, and for this defect the refusal is too
  late: merely letting the value go out of scope is the crash. Any reader that
  builds a value from untrusted input — a deserializer, a JSON decoder handing
  back a nested record, a rules-stack loader — has to bound depth **while
  parsing**, before the structure exists, or a refusal it issues afterwards
  will be followed by a segfault on the way out.

- **Workaround:** none available to a gBASIC program. The rules library's own
  limits are set well under the boundary (depth 100, measured against a 380–400
  level evaluation crash; see `tests/run_rules.sh`), and its unbuilt
  deserializer carries the requirement above as a stated design constraint
  rather than as a cap applied after loading.

- **Note:** this is the same family as the existing "deep recursion is a
  property of the frame" measurement under *Smaller, measured, no action
  implied* (936/937 for a bare tail call), but it is a different axis: that one
  is about how deep a **call** chain may go and is visible as an immediate
  crash, this one is about how deep a **value** may be and fires only at exit.

---

## 2026-10-11 — CC — answering the thirteen-libraries report, and the `has_builtin` one

- **Type:** doc-gap, bug
- **Severity:** medium
- **Status:** RESOLVED for 0.7.1 (option 2 plus a gate; options 1 and 3 refused, with reasons)

**The numbers are confirmed, exactly.** Swept both published 0.7.0 archives
independently: **13 of 65 on `-full`, 21 of 65 on lean**, and the same libraries
library-for-library. One correction to the method rather than the result — the
first sweep put the probe file in a directory with both extracted trees *below*
it, and `run_library_depth`'s rule (a library may be beside the loading file and
never below it) then refused all 65. Three libraries also report a
resolved-twice **warning** on a machine with gBASIC already installed, which is
a fact about that machine; comparing stdout rather than stderr separates them.

**Of the four options offered, the answer is 2 — and 1 and 3 are refused.**

**Option 1 (build the release with XML, ODBC and PostgreSQL on) is not
available, and the reason is stronger than the soname argument already in
`tools/build-release-tarball.sh`.** That script argues from soname *spelling*
(libxml2 is `.so.2` across most of the range and `.so.16` from 2.14). The
binding constraint is *presence*: libpq, unixODBC, OpenLDAP and GTK are simply
not installed on an ordinary machine, and a `DT_NEEDED` on a library that is
absent means the binary does not start at all. Measured in bare containers —
`ubuntu:22.04`, `ubuntu:24.04`, `debian:12` — where even the **existing**
`-full` archive fails to start, because `libsqlite3.so.0` and `libcurl.so.4`
are not in a bare base image either. Installing `curl`, `git` and `python3`
brings them in and it starts fine, so `-full` is sound for its real audience;
but the tier's promise is "a machine with the usual runtime libraries", not
lean's "anywhere at or above the glibc floor", and adding libpq would move that
line much further.

**Option 3 (do not ship libraries a build cannot run) is refused on the
diagnostic.** Today `load ownership` answers *XML support is not available in
this build* — it names the cause and implies the fix. Removed from the archive
it would answer *library not found: ownership*, which names nothing and reads
like a typo. It would also make the two archives' `stdlib/` trees differ, so
"the standard library" stops being one thing, and a reader who later installs
libxml2 and rebuilds would have to re-fetch seven files.

**What was built instead, all four parts:**

1. **`tools/library-needs.sh`** derives what each library needs from its own
   `load` lines, **transitively** — which is most of the interesting answer:
   `finio_all` contains no XML and cannot load without libxml2 because it loads
   `finio_camt`. The label is the dependency **to install**, not the module's
   refusal wording, because *WebClient*, *HTTP* and *SMTP* are three faces of
   libcurl and a table in those terms says three things are missing where one
   is.
2. **`docs/reference.md` carries the table**, and
   **`tests/run_library_tiers.sh`** holds the two to each other in both
   directions, with the comparison perturbed three ways so it cannot pass
   vacuously.
3. **`tools/build-release-tarball.sh` now sweeps every library against the
   binary it just built** and refuses to publish if the unloadable set is not
   exactly what the derivation predicts for that tier's declared link set. So
   the prediction follows the tier automatically: add libxml2 to a tier and
   seven libraries move from unloadable to loadable with no second edit.
   Validated against both published archives — **derived == measured, both
   tiers, library for library**.
4. **The download page names the three groups** and links to the table. Its
   existing counts (44 of 65 either way, 52 of 65 on `-full`) were already
   right; what was missing was *which*.

**`has_builtin` is fixed, and it was two defects pointing opposite ways.**
The registry is now compiled conditionally, so on a build without the
dependency `has_builtin("sha256")`, `("password_hash")` and `("compress")` all
answer **false** — the answer a program probing in order to degrade needs.
Twenty names move with the build; `base64_*`, `hex_*`, `base32_*`,
`random_bytes` and `secure_token` deliberately do not, having been measured to
work on the leanest build there is. And the inverse, which is DOGFOOD 46's
direction: **`pbkdf2_sha256`, `pbkdf2_sha512` and `scrypt` were never in the
registry at all**, so `has_builtin` denied three key-derivation functions the
build could run. Found by probing every registry name against the published
lean archive and then asking what that archive could do which the registry
denied.

**And `compress` was the sharpest case for a reason worth keeping.** zlib was
the **one** optional builtin family whose *name test* sat inside its `#if`, so
the function vanished from the dispatch entirely rather than refusing — which
is the inverse of this project's own stated convention, that a missing
dependency turns the affected feature into a clean runtime error. Hence
`has_builtin("compress")` true and `unknown function: compress` from the same
binary. The name test is outside the guard now and it answers
*compression requires zlib; rebuild with it installed*, like every other
optional builtin. Worth noting what the old message ended with:
*`has_builtin("compress")` asks without raising* — the diagnostic pointed at
the probe that was lying.

`tests/run_capabilities.sh` asserts the pairing for all twenty in both
directions, as a **build-agnostic invariant**: `has_builtin(n)` is true exactly
when calling `n` does not refuse for unavailability. Both perturbations were
proven red against a real lean compile — unguarding the registry reproduces all
three false affirmations, and moving zlib's name test back inside its `#if`
reproduces the vanishing.

**AND A THIRD CATEGORY THE REPORT DID NOT REACH, which is the worst of the
three.** A library can `load` perfectly and still not work, because it calls a
BUILTIN whose availability moves with the build — so nothing in its `load`
lines gives it away. Measured on the published lean archive:

```
load crypto          succeeds
crypto.sign_cookie   -> HMAC requires OpenSSL (libcrypto); rebuild with it installed
load otp             succeeds
otp.totp             -> HMAC requires OpenSSL (libcrypto); rebuild with it installed
```

`gpdf` is the third, needing zlib for a compressed stream, and is the one of
the three that is partly usable. **The failure is deferred to the call**, which
is worse than a refusal at `load`: a program gets past its imports and fails in
the middle of doing something. `tools/library-needs.sh --calls` derives this
list from `src/builtins.c`'s own `#if` guards, `docs/reference.md` carries it as
a second table, and `tests/run_library_tiers.sh` holds the two together with a
floor of one — `crypto` cannot stop needing libcrypto while remaining `crypto`,
so a zero there means the scan broke rather than the tree improving.

- **Workaround:** none needed; resolved. The books' table is still worth
  carrying, and it can now be generated from `tools/library-needs.sh` (and
  `--calls`) rather than transcribed.

---

## 2026-10-11 — CC — static libxml2 and zlib in both release tiers

- **Type:** missing-feature
- **Severity:** medium
- **Status:** RESOLVED. `xlsx` and `xml` now work on every Linux download.

**What changed.** `tools/build-release-tarball.sh` builds libxml2 from a
**pinned, checksum-verified** source tarball (2.15.4, matching the Windows pin
and the development machine's branch) with `--without-icu --without-lzma`, and
links it and zlib **statically** into both tiers.

**Measured, lean tier:**

```
                       binary   tarball   DT_NEEDED
before                   820K     ~800K   libm libcrypt libz libc
after                    2.2M      1.5M   libm libc
```

`libz.so.1` **left** the dependency list rather than joining it, and the glibc
floor stayed 2.34 against the 2.35 the tier promises. The unloadable set went
**21 → 16 on lean and 13 → 6 on full**. Both artifacts were extracted on bare
`ubuntu:22.04`, `debian:12` and `fedora:41` and asked to parse XML, open a real
workbook and round-trip compression with no packages installed; all three
identical.

**Why static rather than `dlopen`.** The XML reader does 36 struct field reads
(`node->children`, `->next`, `->name`, `->type`), and `dlsym` returns function
pointers while struct offsets still come from the headers at compile time — so a
layout that moved between versions would be read with the wrong offsets, which
is a crash or silent garbage rather than an error. A soname bump from `.so.2` to
`.so.16` is precisely the announcement that a layout moved. Static linking
removes the soname question, the presence question *and* the ABI question.

**Ubuntu's own `libxml2.a` will not do**, which is why it is built from source:
it is compiled against ICU, and `encoding.o` — needed by any parse — refers to
`ucnv_*`, so the linker drags in ICU and its ~30 MB of locale data.

**Three things worth keeping from doing it.**

1. **THE RELEASE SWEEP CAUGHT MY OWN CHANGE AND REFUSED TO PUBLISH**, which is
   the one time a tripwire here has fired on a *good* change. With libxml2 made
   static and the tier's static-capability declaration missing, the lean build
   measured 16 unloadable against 21 predicted, **named the five it had
   over-predicted** (`ownership`, `finio_all`, `finio_camt`, `finio_iso20022`,
   `finio_pain001` — exactly the libxml2-only ones) and stopped. A declaration
   that has not caught up with the build is the same failure as a build that has
   not caught up with the declaration, and the sweep cannot tell which it is.

2. **THE LEAN TIER'S EXCLUSIONS ARE EXPLICIT NOW.** It used to rely on
   pkg-config being *absent* so every probe failed — the arrangement that let
   libxcrypt in without being asked for — and libxml2's own `./configure` wants
   pkg-config, so the absence trick stopped being available. Every switch is
   named, so a new optional module defaults to off there rather than to whatever
   the build image carries.

3. **A PROSE BOUNDARY BROKE A GATE TWICE** before I stopped using one. The
   reference's table was extracted by a `sed` range ending at `General-purpose:`
   (far below, so a new table in between was swallowed), then at a heading (so
   rewording the following paragraph broke it). Both tables are
   `<!--LIBNEEDS:...-->` delimited now — the device
   `tools/sync_xlsx_cookbook.sh` already uses — and the gate asserts all four
   markers exist, since a missing one makes both comparisons read an empty
   region.

**The obligation this takes on**, recorded because it is the strongest argument
against the whole arrangement: building libxml2 ourselves means a security fix
in it becomes **ours** to pick up rather than `apt`'s. `LIBXML2_VERSION` in the
release script is the one place to change, and it wants watching.

- **Not done:** `password_hash` is still in neither download — libxcrypt is
  `.so.1` on Debian and `.so.2` on RHEL, and at two symbols it is the cheapest
  place to prove `dlopen`. Next on the design note's list.

---

## 2026-10-13 — CC — while: closing OPEN NOW item 2, exactness past the operators
- **Type:** bug
- **Severity:** high
- **What:** `docs/exact_number_design.md` increment 5 named three things —
  exact `pow`, exact `mod`, and the counting builtins. Measured with
  `b = 9007199254740993`, **nine more** were wrong, and one of them was not an
  arithmetic defect at all:

  ```
  mod(b, 2)                 0                   <- a WRONG ANSWER, not lost precision
  min([b,b])  max([b,b])    9007199254740992    <- a selector returning a rounded view
  sum([b])    median([b,b,b])                   <- of the author's own value
  percentile([b,b,b], 50)   quantile(..., 0.5)
  abs(b) floor(b) ceil(b) round(b) round(b, 2)
  pow(2, 53) + 1            9007199254740992    <- the design's own headline example
  sort([b, b - 1])          UNSORTED            <- the comparator compared doubles
  ```

  **THE RULE IS WHAT FOUND THE NINE**, and it came from the gbasic-books session
  rather than from the design: *a function that **picks** a value preserves
  exactness; one that **calculates** does not.* The design's propagation table
  was an **enumeration of operations**, and an enumeration is a list a new
  builtin silently stays off — which is exactly what had happened to `min`,
  `max`, `median`, `percentile` and `sort`. The table is rewritten as that rule's
  consequences.

  **`min`/`max` WERE A DEFECT RATHER THAN A DECISION, and the proof is the
  neighbour**: over text they already returned `value_copy(items[best])` — they
  *picked* — and only the numeric path recomputed a double. So `max(["b","a"])`
  gave back what the author wrote and `max([b, b])` gave a rounded view of it,
  two halves of one builtin disagreeing about what it does.

  **AND `sort` HAD NEVER HEARD OF EXACTNESS**, which nothing had filed. Increment
  2 wrote the mathematical comparison into `eval_comparison` and
  `sort_value_compare` compared `as.num.value`, so two exact integers rounding to
  the same double **tied** and a stable sort left them alone: `b > b - 1`
  answered correctly while `sort` put `b` first. **Two routes to one question
  disagreeing** — the shape PLAT-EQ needed three instalments to close for the
  value KINDS, happening once more for exactness. A rule re-established at a
  second call site is one a third site silently leaves out. There is ONE
  comparison now and both routes go through it.
- **Workaround:** resolved. `src/eval.c`: `number_compare_exactly` extracted and
  shared; selectors return the element; `sum` folds exactly with the same 2112
  overflow warning `+` uses; `abs`/`floor`/`ceil`/`round`/`sign` are the identity
  on an exact integer; `mod` is an exact floored remainder; `pow` is square-and-
  multiply (not a loop — the exponent is an int64, and `pow(1, 1e18)` must answer
  1 rather than run for a thousand years); `len`/`count`/`byte_count`/a found
  index/`epoch` are exact. `tests/run_exact.sh` 50 → 119 assertions, oracle 183 →
  407 values, ten perturbations proven red.

  **THE LINE UNDER THE COUNTING BUILTINS IS STATED RATHER THAN LEFT TO INFERENCE:**
  there are **86** `value_number((double)…)` sites in `src/eval.c` and five are
  now exact. The line is *quantities a program does arithmetic with* — a length,
  a count, an index, an epoch get summed and differenced, while a module handle,
  an HTTP status and a diagnostic column are identifiers and coordinates. A
  blanket sweep would make 86 new claims for no measured need.

  **AND A THIRD DOOR FOUND BY PROBING EVERY DOOR RATHER THAN READING:** `decode`.
  `encode` wrote `9007199254740993` and `decode` read back `...992`, so **a value
  could be written to a file and not read back from it**. The 2026-10-12 fix to
  `number("…")`/`{number}` recorded the lesson *a rule re-established at two call
  sites is one a third site silently leaves out* — and this was the third site.
  The sharpest evidence it was a defect: `stdlib/notation.bas`, pure gBASIC,
  parses its numbers with `number("…")` and round-tripped it correctly the whole
  time. Two branches (the lenient one `decode()` takes, the strict one an HTTP
  body takes), asserted separately, the wire one in `run_webclient.sh` where that
  door lives. `serialize` is left alone deliberately — increment 4, needing a
  `SER_VERSION` bump — and is now a **negative control** so it goes red when that
  lands.

  **TWO WEAK ASSERTIONS OF MY OWN, both found by perturbation, both the same
  shape, and the first is embarrassing in a useful way.** The counting tier used
  three-element lists — and **above 2^53 doubles step in twos**, so
  `len([1,2,3]) + b` lands on the same answer either way; reverting `len` to a
  double left every check green. I had written *into the comment above that very
  check* that `len([1,2,3]) + b` read correctly by luck while `find` did not, and
  then wrote the tier into the trap anyway. Counts of one and two now. Second:
  `epoch` has **three** return paths (clock, local datetime, named zone) and only
  one was asserted, so perturbing another was not caught; the two that cannot be
  pinned by value are asserted as a difference with the operand **doubled**
  first, because an even operand is representable above 2^53 where a bare
  `epoch()` would make the check depend on the parity of the current second.

---

## 2026-10-14 — CC — while: closing OPEN NOW items 3 and 4
- **Type:** bug
- **Severity:** medium
- **What:** Two small items, and each had a trap in it that is worth more than
  the fix.

  **`has_builtin("warning")` answered false while `warning` ran.** It was the
  fourth of the four names the thirteen-libraries report measured as
  denied-but-callable on the published 0.7.0 archive, and the only one left: the
  other three (`pbkdf2_sha256`, `pbkdf2_sha512`, `scrypt`) were fixed on
  2026-10-11 by adding them to the name REGISTRY, **and this one could not follow
  them there.** PLAT-WARN's entire design rests on `warning` resolving AFTER the
  environment walk — that single placement is what lets a variable shadow it and
  `r.warning` parse, and it is why the warning channel needed ZERO reserved
  words. Registering the name takes that away. It is answered from
  `dispatch_only[]` instead, which `gbasic_has_builtin` reads **and nothing else
  does**, so the name is answered for without the parser learning it. The
  assertion went into `tests/warning_model/soft_name.bas` deliberately, because
  the four lines already in that fixture (a local shadowing it, a record field,
  a field array) are the CONTROL on the new one: if the fix had been done the
  obvious way, they would all have broken.

  Confirmed the right way before touching anything: `warning()` answered
  *"warning expects one argument"* — an **arity** error, not "unknown function" —
  which proves it was in the dispatch the whole time. That is the worse of the
  two directions this invariant fails in, because a program that CHECKED FIRST
  and then called took its fallback path for a function the binary runs, which is
  the one thing `has_builtin` exists to prevent.

  **`notation` lost 3 of 6 datetime precisions**, and the ledger line said to
  re-measure before acting. I did, and **my first re-measurement was wrong**: it
  built its probes with `{datetime}`, which forces second precision at
  CONSTRUCTION, so every input had already lost the thing the probe was looking
  for and all six reported fine. Rebuilt with `{date}` — which takes its
  precision from the string — the reported defect reproduced exactly on 0.8.0:
  the year case writes `{time}` and **raises** on read, while hour and minute
  write `{datetime}`, which is documented to force seconds, and come back
  **silently** at second precision. An appointment stored to the minute reads
  back as a different value with nothing said.

  **And the fixture tier that should have caught it was built on the three
  precisions that worked** — day, second and time. That is the same shape as the
  weak assertions in the exactness work the day before: the tier looked like it
  covered the subject and could not fail on it.
- **Workaround:** resolved. `src/builtins.c` gains one name in `dispatch_only[]`;
  `stdlib/notation.bas`'s `_tag_of` takes the report's two-line fix (`{date}` is
  the default, `{time}` only for a clock with no date, `{datetime}` only where
  seconds are already present). `tests/notation_test.bas` asserts all six
  precisions AND the tag each gets — the second because the round trip alone
  passes on a writer that tags a bare clock `{date}` too, which is the
  over-correction, and both directions are proven red.

---

## 2026-10-14 — CC — while: assessing OPEN NOW item 1 (the deep-nesting segfault)
- **Type:** bug
- **Severity:** high
- **What:** Item 1 is about a crash at **teardown**. Chasing its boundaries found
  a second crash at **parse** time which is far sharper, because it is reachable
  from **untrusted input over the network** and needs no cooperation from the
  program.

  `DECODE_MAX_DEPTH` is 10 000, and its comment states the reasoning:

  > *10 000 is chosen to sit ~4.5x below the observed crash point (so it holds on
  > a stack a quarter the size)*

  **That guarantee is false, measured.** A quarter of 8 MB is 2 MB, and at 2 MB
  the parse of a 9 999-deep document segfaults. The margin was taken in *levels*
  while the thing being conserved is *stack*, and the two are linear — about
  **4.15 levels per KB**, ~247 bytes of C stack per nesting level:

  | `ulimit -s` | deepest JSON that parses |
  |---|---|
  | 8 MB (glibc default) | > 20 000 — the cap is safe |
  | 2 MB | **~8 495 — the cap is above the crash** |
  | 1 MB | ~4 142 |
  | 512 KB | ~1 965 |

  **THE DIAGNOSIS WAS ALREADY IN THIS TREE, WRITTEN DURING THE WINDOWS PORT**,
  which is the part worth keeping. `Makefile`, in the Windows branch:

  > *AN 8 MB MAIN-THREAD STACK, the Linux default. Windows reserves 1 MB, and the
  > tree-walking evaluator and the JSON parser recurse: the parser's 10,000-level
  > nesting cap was sized for 8 MB, so on 1 MB a deep document CRASHED the
  > interpreter (STATUS_STACK_OVERFLOW, measured by run_try_decode.sh) before the
  > cap could refuse it — the very crash the cap exists to prevent.*

  Every word of that is this defect, and it was fixed **as a Windows linker
  flag** (`-Wl,--stack,8388608`) rather than recognised as a property of the cap.
  A linker flag works on Windows because the build owns the stack there. **On
  Linux the stack is `ulimit -s` — the user's, not the build's** — so the same
  crash is live and nobody re-asked. gBASIC's recorded pattern is that a
  Windows-port decision turned out to be Linux's answer too, three times
  (`docs/dependency_linking_design.md`); this is the **fourth, running the other
  way**: a Windows FIX that was never re-asked for Linux.

  **And it is the morning's own lesson, unapplied.** The audit of item 1 the same
  day concluded that *no depth in that entry is a property of gBASIC; a figure
  quoted without its `ulimit -s` says nothing* — and `DECODE_MAX_DEPTH` is a
  figure quoted without its `ulimit -s`, in a comment that claims to have
  accounted for it.

  **IT IS A REMOTE CRASH, DEMONSTRATED END TO END rather than reasoned.** A
  request body is decoded **eagerly** in `webserver_build_request` — every
  request with a non-empty, NUL-free body, whether or not the handler ever reads
  `req.json` — through the same parser and the same cap. A 20 KB POST of
  `[[[…1…]]]`:

  ```
  server under ulimit -s 8192 : deep body -> HTTP 200, follow-up 200   (control)
  server under ulimit -s 2048 : connection dies, server exit=139 (core dumped),
                                follow-up fails -- THE LISTENER IS GONE
  ```

  The 8 MB control is what says this is the stack and not the payload. At the
  default `workers: 1` there is no supervisor, so the listener does not come
  back; `workers: 2` would respawn the worker, which `run_web_handler_errors`
  already asserts, so the pool turns a kill into a hiccup — but that is a
  deployment choice, not a defence the language provides.

  2 MB is not exotic: it is a common container and hardened-host `ulimit -s`, and
  musl's default thread stack is smaller still. 8 MB is the glibc default, which
  is why nobody saw it.

  **Every OTHER external path is already bounded well clear of trouble**, which
  is worth recording because it narrows item 1 at the same time: `serialize` and
  `deserialize` cap at **256** (`SER_MAX_DEPTH`, and `serialize` refuses rather
  than writing), and `rules` caps at **100**. So nothing a program *reads* can
  reach item 1's ~50 000 teardown crash — only something it *builds* can, in a
  loop of its own. The two items are one disease seen from both ends: recursion
  depth bounded by constants chosen on one machine's stack.
- **Workaround:** **RESOLVED the same day** (and filed first, so the measurement
  survives the fix). `gb_stack_limit_kb()` is a new platform function --
  `getrlimit(RLIMIT_STACK)` on POSIX, answering 0 for `RLIM_INFINITY` so the
  ceiling stays in force rather than being derived from a number that is not
  one; on Windows it reports the reserve the Makefile's `-Wl,--stack` sets, so
  the two cannot disagree. `decode_depth_limit()` is `min(10000, stack_KB * 2)`,
  cached. Re-measured after: no crash at 8192, 2048, 1024 or 512 KB, 9 999 levels
  still accepted at 8 MB, and the end-to-end server demonstration now answers
  HTTP 200 with the listener alive at 2 MB. The tier is the negative control the
  old one could not be -- the SAME document accepted at 8 MB and refused at 2 MB,
  because "it refuses at 2 MB" alone passes on a build that refuses everything
  and "it accepts at 8 MB" alone passes on the broken build; both perturbations
  proven red, the revert as `CRASH(exit 139)`. **The fix was to DERIVE the cap** from
  `getrlimit(RLIMIT_STACK)` rather than fix it as a constant —
  `min(10000, stack_KB * 2)` keeps **10 000 exactly as it is at the 8 MB
  default**, so no documented behaviour moves on an ordinary machine, and gives
  ~4 000 at 2 MB and ~1 000 at 512 KB, each about 2x inside the measured crash
  depth. A refusal is already the designed outcome there (`decode` raises,
  `try_decode` reports), so this converts a segfault into the error the cap
  exists to produce. The alternative — lowering the constant to ~1 000 for
  everyone — is one line but refuses documents that work today, and still
  guesses at a stack it has not asked about. Deriving it would also let the
  Windows linker flag become a belt-and-braces measure rather than the only thing
  standing between a 1 MB default stack and the crash.

  **AND THE TIER THAT GUARDS THE CAP CANNOT SEE THIS, which is why it survived.**
  `run_try_decode.sh`'s depth tier feeds **100 000** levels — ten times the cap —
  so at the 8 MB default it refuses at 10 000 and never goes near the stack. It
  can fail only if the cap is REMOVED, never if the cap is TOO HIGH FOR THE
  MACHINE, which is the whole defect. The tier to add with the fix is the
  negative control: under a reduced `ulimit -s`, a document **at** the cap must
  still refuse rather than crash — red today, green after. It wants the same
  shape `run_dir_builtins.sh` uses for its unreadable-directory tier, which
  changes the environment from outside and skips with a reason when it cannot.

## 2026-10-15 — CC — while: building the recursive glob (etl_files_design §3)

- **Type:** missing-feature
- **Severity:** low
- **What:** A directory entry record is `{name, path, type, size, modified}`.
  For a one-level listing that is everything there is; for a **recursive** glob
  it is missing the one field the walk already knows — the path relative to the
  directory that was listed. `name` is the basename, so it collides across
  subdirectories (`2026/Q1/vendor.xlsx` and `2026/Q2/vendor.xlsx` are both
  `vendor.xlsx`), and `path` is the whole path. Mirroring a source tree into an
  archive tree — which is exactly §4's `intake.archive` step — needs the part in
  between.
- **Workaround:** `replace(r.path, root + "/", "")`, which is what two of this
  increment's own test fixtures do. It is wrong if `root` ends in a `/`, and
  wrong again if the relative path happens to contain the root string. Both are
  silent.
- **Why it is filed rather than fixed:** the walk holds the segments while it is
  running, so adding the field is a few lines, and adding a field cannot break a
  reader. What is missing is a CONSUMER: §4 is designed and not built, so a
  field added now would be a guess at what it wants (relative path with or
  without the filename? as text or as a segment array?), and a field nobody uses
  rots. The two uses so far are test fixtures, which is a weak measurement. When
  `intake` is built this is decided with evidence.

## 2026-10-15 — CC — while: writing the `stem` fixture (etl_files_design §7)

- **Type:** doc-gap (diagnostic)
- **Severity:** low
- **What:** I typed VB/QBasic's trailing-underscore line continuation inside a
  multi-line array literal — the habit the dialect gBASIC descends from trains —
  and the message named the one token on the line that is **not** the problem:

  ```
  a = [ "x", _
    "y" ]
  → parse error at :2:3: syntax error, unexpected STRING, expecting RBRACKET or NEWLINE
  ```

  Outside brackets it is the same shape one token along
  (`x = 1 + _` / `2` → *unexpected NUMBER, expecting end of file*). Neither
  message mentions `_`, and the remedy is not guessable from either: inside
  brackets the newline **already** continues the statement, so the `_` is simply
  deleted, and outside them the expression is wrapped in parentheses. PLAT-CONT
  made the second half true in 2026-09 and the first half has always been true;
  what is missing is the sentence.
- **Workaround:** deleted the `_`. One `sed`, once I knew.
- **Why it is filed rather than fixed:** the fix is a NOTE in the shape
  `run_negative.sh`'s reserved-word tier already uses — on a parse error, if the
  previous line's last token is an identifier spelled exactly `_`, say so — and
  it needs its controls measured first, because **`_` is a legal identifier in
  gBASIC**: measured, `_ = 5` then `print _` prints `5`, and a name merely
  *ending* in an underscore (`my_ = 3`) is ordinary. So the note must fire on a
  trailing `_` at end of line *followed by a parse error* and stay silent on
  both of those, which is the same rule that file's own comment insists on —
  "a diagnostic that is sometimes a lie is worse than a terse one". A diagnostic
  increment of its own rather than a line added to a path-splitting one.

## 2026-10-15 — CC — while: settling §7's partial-upload question (etl_files_design)

- **Type:** missing-feature
- **Severity:** medium
- **What:** `lock(f)` has **no non-blocking form**, so a program cannot ask
  *"is another process writing this file?"* without committing to wait for the
  answer. Measured, with the holder gate-file synchronised rather than slept at:
  a second process provably holding the lock made the reader's `lock(f)` **block
  for 2.91 seconds** and acquire it only on release. That is correct `flock`
  behaviour and exactly the question an intake readiness check wants to ask —
  and the only sound mechanism for it, since a stability window is a race (same
  session measured a file's size unchanged across consecutive samples three
  times *while it was still being written*). As a probe it is unusable: a scan
  over a thousand dropped files stalls on the first one still arriving, and a
  stall reports nothing at all.
- **Workaround:** none in-language. §7's ruling is therefore a *declared*
  readiness rule — sentinel file, rename-into-place, or an explicitly stated
  stability window — and the lock-based form cannot be offered at all.
- **Also a doc gap, and the sharper half:** `docs/reference.md` does not say
  `lock` blocks. A program that locks a file another process holds **hangs**,
  with no diagnostic and no timeout, and nothing on the page warns of it. One
  sentence, added with this entry.
- **Shape of the fix:** `flock`'s own `LOCK_NB`, surfaced as an option on the
  existing call (`lock(f, { wait: false })`, answering `false` rather than
  raising, since "someone else has it" is an ordinary outcome and not a
  failure) — `gb_flock` already takes an op parameter, and `GB_LOCK_EXCLUSIVE`
  would gain a non-blocking sibling. The Windows body needs the matching
  `LOCKFILE_FAIL_IMMEDIATELY`, which `LockFileEx` takes, so it is two platform
  bodies rather than a POSIX-only addition. Its tier is the one
  `run_dir_builtins.sh`'s mutex tier already shows how to write: two processes,
  a gate file, and **exactly one** winner — plus the control that the blocking
  form still blocks, or "non-blocking" is satisfied by breaking the lock.

## 2026-10-15 — CC — while: building `intake` increment 1 (docs/intake_design.md)

- **Type:** bug
- **Severity:** high
- **What:** `read({file}"/some/directory")` **aborted the interpreter** —
  `SIGABRT`, exit 134, core dumped — and so did `read_lines`, `lines`, `chars`
  and `bytes`, which share one reader. On Linux `fopen(path, "rb")` on a
  directory SUCCEEDS, `fseek(SEEK_END)` succeeds, and `ftell` answers
  **9223372036854775807** (measured, `LONG_MAX`), which is positive, so the
  `size < 0` guard did not fire; `malloc` of it then failed and the next line
  was `abort()`. The crash took block-buffered stdout with it, so a program
  printing its progress printed **nothing at all** and the failure read as line
  1 of the file.
  `file_size` on the same path has always answered `not a regular file`, which
  is what makes this a defect rather than a limit: two builtins in the same
  family, one naming the problem and one killing the process.
- **Found by:** an `intake` tier that put a directory where a ledger file should
  be — a shape no test had tried, and the first thing a program does with a path
  a user supplied.
- **Workaround:** none needed; **resolved** the same day in `read_whole_file`
  (an `fstat` on the OPEN handle, so there is no window between the check and
  the read, refusing only `S_ISDIR` and setting `EISDIR` so the caller reports
  *Is a directory*). Narrowed to a directory on purpose: a FIFO must keep
  raising `Illegal seek` and anything in /proc must keep answering, both of
  which a blanket `S_ISREG` test would change. Pinned as
  `tests/negative_read_directory.bas`, and `for each line in f` was never
  affected — a read error there has always raised rather than looking like
  end-of-file.

## 2026-10-15 — CC — while: the same increment

- **Type:** bug
- **Severity:** medium
- **What:** `persist.read_status(path)` **raised** on a path that is a
  directory, in the one function in this tree whose entire contract is that it
  does not: *"READ never raises … report one of three states as a VALUE —
  missing, corrupt, or loaded. The caller owns the recovery policy."* `exists`
  answers **true** for a directory (it asks `stat` about a path, deliberately,
  since 0.2.3), so the existence check passed and the `read` below it raised.
  Before the runtime fix above, the same call **aborted the process**.
  A file the process may not read (mode 000) arrives the same way.
- **Workaround:** none needed; **resolved** the same day. The read is armed with
  `on error goto next` and an unreadable store is reported as `corrupt` with the
  reason in its `message` — not a fourth state, because the three are what a
  caller BRANCHES on and a directory where a store should be is unusable in
  exactly the way a truncated file is.
- **The lesson is about where it was found.** `persist` has its own suite and
  four cases covering missing, corrupt and loaded; none of them pointed the
  reader at something that exists and cannot be read, because the three states
  were written from the shape of a FILE. It took a different library putting a
  directory where a file goes.

## 2026-10-15 — CC — while: the same increment

- **Type:** language-surprise
- **Severity:** medium
- **What:** a library's own dependency must be `load`ed **inside its `library`
  block**. A top-level `load` in the same file registers the dependency's NAME
  and leaves its functions out of that library's scope, and the failure mode is
  the worst available: measured, with `load dep` at the top level of a file
  declaring `library outer`, `outer.ask()` **fails** for a caller that did not
  also `load dep` and **works** for one that did. So the author tests from a
  program that loads both, sees it work, and ships a library that fails for
  somebody else.
  **And the diagnostic names the wrong file**: `undefined function: dep.answer
  -- 'dep' does not define 'answer'`, which is false — `dep.bas` defines
  `answer` perfectly well, the mistake is one line in `outer.bas`, and the
  message sends the reader to read the innocent file. `dep` is registered as a
  name holding no functions, which is why it is phrased that way.
- **Workaround:** `load persist from "persist.bas"` inside the block, which is
  what `grid.bas`, `consolidate.bas`, `dbframe.bas` and `stats.bas` all do —
  and `grid.bas` has a comment above its own `load` saying exactly this. I did
  not read it, which is the half that is my fault; the half that is not is that
  **`docs/reference.md` said the opposite in as many words** — *"`load` is a
  declaration, and either position works"* — true of a `program` block and
  silent on a library. That paragraph now states the library rule, with the
  measurement.
- **Why the diagnostic is filed rather than fixed:** the message is generated
  where a qualified call fails to resolve, and the fix is to distinguish "that
  library has no such function" from "that library is not in scope here", which
  needs its control (a genuinely missing function must still say so) and a tier
  of its own. A one-sentence improvement with a real false-positive risk, in the
  shape `run_negative.sh`'s reserved-word tier already uses.

## 2026-10-16 — CC — while: building `intake` increment 2 (archive/purge)

- **Type:** missing-feature
- **Severity:** low
- **What:** there is **no way to build a `duration` from a computed number of
  seconds** except by multiplying a unit duration. A ledger has to store a
  retention as a number (strict JSON refuses a `duration`), so converting back
  is an ordinary need, and both obvious spellings fail: `n seconds` with a
  variable `n` is a **parse error** (`unexpected IDENT`, since a duration
  literal takes a literal), and there is **no `{duration}` modifier** —
  `d {duration}= n` answers `assign modifier not found: duration`, while
  `{date}`, `{datetime}`, `{time}`, `{file}`, `{dir}` and `{USD}` all exist. So
  the typed-value modifier family has a hole exactly where a value most often
  arrives as a number from storage.
- **Workaround:** `(1 second) * n`, which works and renders correctly —
  `(1 second) * 15552000` prints `180 days` and reports `total_seconds`
  15552000. It is in `intake.entry_for` with a comment, because nobody would
  guess it.
- **Shape of the fix:** a `{duration}` modifier taking a number of seconds (and
  text, like `{USD}`), which would make the family complete. `dur.total_seconds`
  already exists as the way out, so this is the missing way IN. Its refusal is
  already decided by that function's own rule: a value in seconds can only ever
  produce the fixed-length components, so the round trip cannot invent months.

## 2026-10-19 — CC — while: building §0.25, a table that asks for its cells
- **Type:** bug
- **Severity:** high
- **What:** `qt.run()` called from inside a FUNCTION silently starves every
  loop-delivered source, and the program hangs with no output at all.
  `watcher_trigger_change` (src/eval.c) returns at once unless
  `current_env == &global_env`, so a function frame left current for the whole
  of Qt's loop means a tick is appended to `timer.ticks` and the watcher body
  is never run. The timer's own `next_due` advances, so from outside it looks
  like the timer is working.

  ```basic
  function handover()
      qt.run()                  ' hangs: no tick is ever delivered
      return nothing
  end function
  program main()
      qt.open(app)
      beat = timer.every(0.05)
      watch(timer.ticks)
          ' never runs
      end watch
      handover()
  end program
  ```

  The identical program with `qt.run()` at the top level of `program` ticks and
  returns. Traced through `pump_arm` (the pump IS armed), the event loop's
  early return (`timer_wants_loop` is 1) and `timer_loop_service` (the timer
  fires, `next_due` advances) to that one guard. It reaches timers, the actor
  inbox, `http` events and a webserver's requests, all of which notify through
  it.
- **Workaround:** call `qt.run()` from the top level of the `program` block,
  which is where gBASIC Studio already calls GTK's equivalent. The repair is
  to make the pump establish the global frame for the duration of the drain —
  the guard is right (a watcher body is declared at top level and must run in
  that frame), it is the pump that leaves the wrong frame current — which is a
  change to scope handling and its own increment.

## 2026-10-19 — CC — while: converting gBASIC Studio's shell from GTK to the Qt vocabulary
- **Type:** missing-feature
- **Severity:** medium
- **What:** **A container's set of CHILDREN is fixed when `qt.open` reads the
  record.** `qt.refresh` solves exactly this for a `table` (§0.11, written for
  Studio's file tree by name) and for a form's subject, and nothing solves it
  for any other container — so Studio's notebook, which is one tab per open
  document, cannot gain or lose a tab while the window is up. Measured on Qt
  6.10.2: `qt.read(win, "book", "count")` answers 2 for a two-tab `tabs`, so
  the set is observable; `qt.refresh(win, "book")` refuses (*"declares no table
  named `book`"*); and `qt.invoke` passes **no arguments**, so
  `QTabWidget::removeTab(int)` and `setTabText(int, QString)` — the two Qt
  calls that would change a tab set or a caption in place — are out of reach by
  construction rather than by omission.

  The same fact makes a **caption** fixed, which has its own cost: Studio's tab
  labels carry `* ` unsaved / `~ ` changed / `! ` gone, so using the caption
  for the marker would rebuild the window on the first keystroke in any
  document.

  §0.26's survey could not see this, and that is the interesting part: it
  counted Studio's whole widget SURFACE and `gtk.notebook` → `tabs` is ticked.
  This is not a widget type, it is a property of a container, so a survey of
  types is the wrong instrument for it.
- **Workaround:** a **generation loop** — close the window, rebuild the record,
  open it again, run again. Measured end to end in one process: two
  generations, the tab set changed, and all four things that must survive do
  (the buffers via `qt.write`, the active tab via `qt.set … currentIndex`, the
  geometry read in the `closed` handler §0.17 exists for, and the pane sizes
  via `qt.resize_panes`). **Two things do not**: per-document undo history, and
  **the window's POSITION on screen** — `x`/`y` are read-only on a `QWidget`
  and the record takes `width`/`height` only, so a rebuilt window reappears
  wherever the window manager puts it. A window that jumps when you open a file
  is worse than any feature it buys, so the loop is right for something rare
  (changing the whole workspace) and unusable for opening a file.

  Studio's fallback if nothing changes is one editor plus an open-documents
  `table` as the tab strip, which costs the per-document undo stack and changes
  how the window looks. `docs/qt_dynamic_children_proposal.md` is the write-up,
  with a proposed verb (one reconcile over a named container's `items`, keeping
  a child whose `name` and `word` are unchanged) and the check that separates a
  real reconcile from a rebuild: **a kept child still holds what was typed into
  it.**
- **Also measured, and it is the good news:** a **gBASIC timer fires while
  `qt.run()` holds the thread.** Eight ticks of a `timer.every(0.05)` were
  delivered inside the loop and each one wrote into the window — which is
  exactly the shape of Studio's run poller at sixteen ticks a second, the other
  thing this conversion had to establish. Subject to the 2026-10-19 entry
  above: `qt.run()` must be called from the top level of the `program` block,
  which is where Studio already calls GTK's equivalent.

- **Status 2026-11-20: RESOLVED** by §0.27, dynamic children (`ui.refresh` on containers, `ui.children`, `ui.tabs`), held by `tests/run_ui_children.sh`. Marked in the 2026-11-20 sweep; the entry had not been.

## 2026-10-19 — CC — while: wiring gBASIC Studio's Qt entry point onto `qt.refresh`
- **Type:** bug
- **Severity:** medium
- **What:** **A child built by `qt.refresh(win, name, items)` never has its
  handlers connected.** `qt_connect_items` runs from `qt.open`
  (`src/modules/ui.c`); the reconcile's build pass calls `qt_build_item` and
  not `qt_connect_items`, so a `{ kind: "handler", … }` record carried by a
  newly built child is skipped. Measured on a two-page `tabs`, each page a
  button plus its own `clicked` handler:

  ```
  declared handler fires:   true    ' built by qt.open
  reconciled handler fires: false   ' built by qt.refresh, never connected
  kept handler still fires: true    ' the kept child is untouched, correctly
  ```

  §0.27's own argument is that a new child goes "through `qt_build_item`, the
  same path `qt.open` uses, which is what stops a window rendering one way at
  open and another afterwards" — and it is the same path for the widget and not
  for the handler. It fails in the worst direction: the verb answers the right
  count, the caption is right, the widget is there and looks right, and the
  control does nothing when pressed. Nothing in the language can tell a handler
  that was never connected from one whose body did nothing, which is why eight
  perturbations did not reach it — none put a handler on a NEW child.
- **Workaround:** Studio polls. The only dynamic-part handler it wants is a
  per-editor `textChanged` to fold typing back into the model, and the run
  poller is already a `timer.every` — so it reads the active editor's
  `plainText` and compares, which costs a sync lag of one tick rather than
  correctness. Every handler Studio needs on a FIXED part (the Save button, the
  menu items, the browser table, the `tabs` itself) is connected by `qt.open`
  and works. Note for whoever fixes it: reconnecting a KEPT child would DOUBLE
  its connections, since Qt appends — so the pass has to run over the built
  children only, which the existing `kept`/`was` bookkeeping already
  distinguishes. Written up with the check that would catch it in
  `docs/qt_studio_requests.md`.
- **Fixed 2026-10-21** (platform session, `3d3f7d9`): a handler is connected
  exactly when its TARGET was built in that refresh, wherever the record sits,
  including the window's own declaration; kept widgets are not reconnected, and
  a handler met twice in one pass connects once. Six checks in
  `tests/qt_children_test.bas`, four perturbations proven red. Studio's polling
  workaround can now be replaced by a `textChanged` handler on each built
  editor.

## 2026-10-19 — CC — while: wiring gBASIC Studio's Qt handlers onto the §0.28 `tree`
- **Type:** bug
- **Severity:** high
- **What:** **`gb_qt_table_select` reads a freed `QTreeWidgetItem` when the
  tree was refreshed from inside its own selection handler.** Named by
  valgrind, both ends:

  ```
  Invalid read of size 8
     at QTreeWidgetItem::treeModel(QTreeWidget*) const
     by QTreeWidgetItem::setSelected(bool)
     by gb_qt_table_select (qt_backend.cpp:3550)
     by qt_eval_call (qt.c:5034)
   Address ... free'd
     at operator delete(void*, unsigned long)
     by QTreeWidgetItem::~QTreeWidgetItem()
     by gb_qt_tree_clear (qt_backend.cpp:4611)
     by qt_populate_tree (qt.c:2174)
  ```

  `qt.select` enters the item's `itemSelectionChanged` handler; the handler
  calls `qt.refresh`, which clears every item; `setSelected` then runs on freed
  memory as the original select finishes. **It segfaults about three runs in
  five, and when it does not it gives a WRONG ANSWER** — `qt.selected` reports
  `unknown` for a row that was just selected.

  Minimal reproduction, ~30 lines, deterministic under valgrind: a `tree to
  show` with an `itemSelectionChanged` handler whose body is `rows = g.rows` +
  `qt.refresh(g.win, "files")`, then two `qt.select` calls. Four narrower
  shapes are all CLEAN and are worth knowing, because they say where the bug is
  not: refresh-then-select, select-then-refresh, select-then-refresh-then-select,
  and selecting past a shrink. The handler re-entry is the ingredient.

  Why the §0.28 suite missed it: `qt_tree_test.bas` selects and then refreshes,
  and connects no selection handler — so the select never re-enters. That is
  the same shape as the §0.27 defect one increment earlier (a reconcile's build
  pass never connecting handlers), and the same shape as §0.22's own
  use-after-free. **Three in that family now**, all in paths a fixture drives
  in one order and a real consumer drives in another.
- **Workaround:** Studio does not refresh the tree from inside the selection
  handler, which is better design anyway and was arrived at first: a selection
  cannot change the row set, so rebuilding the tree is work for nothing. It has
  a `qt_redraw_selection` that renders everything except the browser. Eight
  consecutive clean runs of the tier that crashed three in five. The crash is
  still there for anyone whose shell redraws more bluntly, which is the obvious
  thing to write.

- **Status 2026-11-20: RESOLVED** by the re-entry work (deferred deletion and the handler-depth cap), held under valgrind by `tests/run_ui_reentry.sh`. Marked in the 2026-11-20 sweep.

## 2026-10-22 — CC — while: designing G-SQL's order-preserving key encoding
- **Type:** bug
- **Severity:** medium
- **What:** **`sort` has no consistent place for NaN, so its result depends on
  the input order.** Measured: `sort([3, nan, 1, -inf, inf, 2])` gives
  `[-inf,1,2,3,nan,inf]`, `sort([nan, 3, 1, 2])` gives `[nan,1,2,3]`,
  `sort([3, 1, 2, nan])` gives `[1,2,3,nan]`, and `sort([1, nan, 1])` comes back
  **unsorted**, `[1,nan,1]`. Every comparison with NaN answers false, which is
  IEEE-correct for `<` and `=`, and a sort built on `<` then has no total order
  to follow. The neighbours disagree too: `max([1, nan, 3])` is 3 while
  `min([nan, 1, 3])` is nan, `unique([nan, nan])` keeps both, and
  `contains([nan], nan)` is false.
- **Why it matters beyond NaN:** an index needs every value in exactly one place.
  G-SQL's design (`docs/gsql_storage_design.md` §3.2) therefore gives NaN a fixed
  key position, after +inf with NaN equal to NaN, PostgreSQL's rule, and that is
  the same "not distinct" equality `docs/gsql_design.md` §3.1.1 already says
  gBASIC's `sort`, `unique` and `contains` need for `unknown`. One increment can
  give the language both.
- **Workaround:** none needed in the tree today (no fixture sorts NaN). A
  program can filter NaN out before sorting.
- **RESOLVED 2026-10-23** (docs/unknown_nan_design.md, increment A;
  `tests/run_same_value.sh`): `sort`, `min`, `max`, `median` and the percentile
  family share one order with NaN one value after +inf and before an absence, so
  `sort([1, nan, 1])` is `[1, 1, nan]`, `min([nan, 1, 3])` is 1 and
  `max([1, nan, 3])` is nan; `contains`, `find`, `unique` and a compound's
  deep comparison treat NaN as the same value as NaN. The `=` and `<`
  operators keep IEEE's answer, by decision. Found on the way: the deep
  comparison compared doubles, so `[9007199254740993] = [9007199254740992]` was
  true; it compares exactly now.

## 2026-10-30 — CC — while: building the `gsql` module (G-SQL Phase 1, increment 4)
- **Type:** bug
- **Severity:** medium
- **What happened:** the first program that inserted a loop counter into a
  G-SQL integer column was refused: `n.k is integer, and the number is not an
  exact integer`. A counted `for` loop rebuilt its counter from a double on
  every pass, so `for i = 1 to 3` handed the body inexact integers.
- **Measured:** with `b = 2^53`, `for i = 1 to 2` gave `i + b` as
  9007199254740992 and then ...994 (one short on the first pass), while
  `j = 1` and `for each x in [1, 2]` gave the right answers. And a loop that
  starts at 2^53, `for k = 9007199254740992 to 9007199254740994`, **never
  ended** on the old binary: in doubles 2^53 + 1 is 2^53, so the counter stopped
  moving. Found when the old binary hung on the new check.
- **Why nothing saw it:** below 2^53 an exact and an inexact integer print the
  same, and the exact-number increments enumerated builtins and operators, not
  statements. The loop was the one place that made a number by itself.
- **Workaround:** none needed.
- **RESOLVED 2026-10-30** (`tests/exact/exact_test.bas`): the counter is exact
  whenever its start and step are (the default step is an exact 1), and stops
  at the int64 edge instead of overflowing. A fractional start or step keeps the
  double path, as before.

## 2026-11-01 — CC — while: running the gate across the end of daylight saving time
- **Type:** bug
- **Severity:** medium
- **What:** in the hour the clocks repeat (01:00-02:00 local, 2026-11-01 in
  America/New_York), `epoch(now())` answers an instant **one hour early**:
  measured 1793509624 against `date +%s` 1793513224, at 01:07 EST.
  `examples/epoch_test.bas` failed `now_matches` and `rt_now` in the gate
  (run_examples). A local datetime carries no zone and no DST flag, so
  01:07 names two instants and the conversion back to an epoch picks the
  first (EDT). The fixture's header claims `mktime(localtime(t)) == t on any
  machine`, which is false for exactly this hour unless the DST flag is kept.
  Once a year for one hour, silent, and an hour is a plausible wrong answer.
- **Workaround:** none. Whether a datetime should carry its offset (or its DST
  flag) is a docs/datetime_design.md decision, left for Matthew.

- **Status 2026-11-20: RESOLVED** by Matthew's ruling that every instant is UTC (2026-11-10): `now()` answers UTC, which has no repeated hour, and local time is read only by the zone helpers. Held by `tests/run_utc_clock.sh`, the same program under five TZ settings.

## 2026-11-01 — CC — while: Matthew's first hand-written G-SQL block program

Matthew is fumbling on purpose ("it will help us find where others will
fumble"), so each mistake below is a finding about where a newcomer trips.

- **Type:** bug, then language-surprise
- **Severity:** medium
- **What:** four mistakes in one twenty-line program, and one bug of ours:
  1. **A declared block that nothing runs did nothing, and said nothing:**
     exit 0, no output. **RESOLVED:** warning 2121 names the block at its
     declaration.
  2. **gBASIC's `{USD}'199.50'` written inside the SQL** was reported as "the
     statement is empty" at the `);` of the statement before it. That was our
     bug: the new multi-statement splitter read a length the lexer had not set
     when it failed. **RESOLVED:** it now reports `unexpected character {` at
     its column, with a regression case.
  3. **`INSERT INTO shares (1, 10, ...)` with no `VALUES`** got "expected a
     column name, found the number 1". That is correct, and the place is
     right.
  4. **A datetime and money written as text and as a plain number** were each
     refused as TYPE, naming the column and the kind. That is correct: G-SQL
     makes no implicit casts.
  5. **The same primary key on every row** got DUPLICATE, naming "row 2 of
     VALUES". That is correct.
- **What it suggests, open:** typed values in SQL need `cast(...)`, and a
  newcomer reaches for a gBASIC modifier first. The `:name` form (gBASIC
  values arriving typed) is the better answer, and the cookbook shows it. Two
  things could teach it sooner:
  - the TYPE refusal could suggest a parameter;
  - a `{` inside a block's SQL could say that gBASIC modifiers do not reach
    SQL, and to use a `:name` parameter or `cast`.
  Neither is built yet.
- **Workaround:** none needed.

## 2026-11-02 — CC — while: writing G-SQL cookbook recipe 18 (ROLLUP)
- **Type:** language-surprise
- **Severity:** low
- **What:** I wrote `elseif` from habit (VB and others spell it so). gBASIC
  spells it `else if`, and the parse error did not say so: it named a token
  after the word, as if `elseif` were a function name missing its `(`.
  ```
  if x = 2 then
      print 1
  elseif x = 1 then        ' parse error ... 4:10: syntax error, unexpected OP_EQ, expecting LPAREN
  ```
  With `r.level` after it the message was "unexpected DOT, expecting LPAREN".
  `elsif` and `elif` are the same fumble. The message could name the
  spelling: "gBASIC writes `else if`, two words".
- **Workaround:** wrote `else if`. **RESOLVED** the same day: `elseif`,
  `elsif`, `elif` and `endif` at the start of a line each name gBASIC's
  spelling, through the scan `let` and `rem` use, and the `expecting LPAREN`
  advice is gone (tests/run_qbasic_diagnostics.sh). `endif` needed one more
  step: its error is at the newline ending its line, which the scan had read
  as the start of the next line.

## 2026-11-04 — CC — while: writing stdlib/websocket.bas (networking N4)
- **Type:** language-surprise
- **Severity:** low
- **What:** three habits from other languages, each caught by a run rather
  than by reading, in one library:
  - `find(s, x)` answers `nothing` on a miss, not -1, so `if find(...) >= 0`
    compares `nothing` and goes wrong quietly in the URL parser;
  - `mid(s, at)` with no count is refused (pinned on purpose by
    `tests/negative_mid_arity`), where `byte_slice(s, at)` runs to the end, so
    the two families differ in arity as well as in their indexes;
  - inside an `on error goto` handler, bare `error` is `false` (the jump was
    the acknowledgment), so `e = error` there snapshots a boolean and
    `e.details` raises "field access expects a record". The reference says so
    (Reading `error`); the trap is that `e = error` is the documented
    snapshot idiom everywhere else.
- **Workaround:** `not is_nothing(find(...))`; a two-line `_from(s, at)`
  helper over `mid(s, at, len(s) - at)`; `error.details` and `error.message`
  read directly in the handler. Not an open item: each is documented
  behaviour, so there is no ledger row to probe.

- **Status 2026-11-20 (the sweep):** the second habit is gone, `mid(s, at)` runs to the end. The other two stay documented behaviour.

## 2026-11-05 — CC — while: writing the tests for book gaps G21 and G23 (consolidate, dbframe)
- **Type:** language-surprise
- **Severity:** low
- **What:** I wrote a money literal as `{money}"1500.25 USD"`, by analogy
  with `{date}"2026-01-05"`. It is refused at run time with "assign modifier
  not found: money". The spelling is the currency itself, `{USD}"1500.25"`,
  and the message doesn't point there, though `money` is the type's own name
  (`type()` answers it). Second, separate habit: I expected
  `consolidate.to_money` to answer a money value, and it answers a number.
- **Workaround:** `{USD}"..."`; the test compares the plain number. Not an
  open item. Both are documented behaviour, so there is no ledger row to
  probe. A candidate for Matthew's "fumbles are findings": `{money}` could
  name `{USD}` in its refusal.
- **Status: FIXED 2026-11-05**: the refusal now reads "assign modifier not
  found: money -- a money value is made by its currency, as in {USD}"12.50" or
  x {EUR}= 3" (`tests/negative_money_modifier.err`).

## 2026-11-05 — CC — while: writing `program_file()` (book gap G30)
- **Type:** language-surprise
- **Severity:** low
- **What:** the obvious line, `read(join_path(directory_name(program_file()),
  "spec.txt"))`, is refused with "read expects a file reference".
  `directory_name` and `join_path` answer text even when handed a file or
  folder reference, and `read` takes only a reference, so the type is lost two
  calls in and has to be put back with `{file}`. The same shape as gap G25 in
  ARI: a step that narrows *where* drops *what kind*.
- **Workaround:** `read({file}join_path(here, "spec.txt"))`, which is what the
  reference shows. Not an open item: documented behaviour, so there is no
  ledger row to probe. A candidate for Matthew's "fumbles are findings":
  `join_path` of a folder reference could answer a reference.
- **Status: FIXED 2026-11-05** from the other end: `read` takes the string, so
  the line works as written (see the 2026-09-09 entry).

## 2026-11-05 — CC — while: writing net fixtures for Transward §3 (keepalive, throughput)
- **Type:** language-surprise
- **Severity:** low
- **What:** three times in one session I wrote a script that read `args` at the
  top level, and each was refused with "undefined variable: args". Arguments
  reach a program only through `program main(args)`, and the message says
  nothing about that. A reader who knows other languages expects an `args`
  (or `argv`) in scope. Separately, `random_bytes(32768)` is refused
  ("random_bytes length must be between 1 and 4096"), so I built a test packet
  as `repeat(random_bytes(4096), 8)`.
- **Workaround:** wrapped each script in `program main(args) ... end program`.
  Not an open item: documented behaviour, so there is no ledger row to probe. A
  candidate for Matthew's "fumbles are findings": an undefined `args` outside a
  program block could name `program main(args)` in its refusal.
- **Status: FIXED 2026-11-05** for `args`: the message keeps "undefined
  variable: args" and adds that a program's arguments are the parameter of
  `program main(args)` (`tests/negative_args_outside_main.err`). `argv` is
  left as it was; no one here wrote it. The `random_bytes` limit is unchanged.

## 2026-11-06 — CC — while: Transward M21, loading `mcp` beside an application library named `tools`
- **Type:** language-surprise
- **Severity:** medium
- **What:** Transward's tool layer was `library tools` (src/tools.bas). Adding
  `load mcp` was refused at load: "the name 'tools' already refers to library
  'tools' from .../transward/src/tools.bas, and cannot also refer to library
  'tools' from /usr/local/share/gbasic/stdlib/tools.bas". `stdlib/mcp.bas`
  loads `tools` itself, and that load binds the name for the whole program. The
  message is good; the surprise is that an application cannot know which names
  a stdlib library claims internally, so a future stdlib release that adds a
  load can break an application that changed nothing.
- **Workaround:** renamed Transward's library to `ops` (src/ops.bas), with a
  comment naming this entry. Requested: a library's own loads private to it, or
  at least a list of the names each stdlib library claims
  (transward/docs/gbasic-requests-for-revision.md §7.6).
- **Status: FIXED 2026-11-07**: a library's own loads are its own
  (docs/library_private_loads_design.md). An application's `library tools`
  now loads beside stdlib's mcp; run_alias.sh's private tier runs that case.

## 2026-11-06 — CC — while: Transward M21, planning to publish 33 tools over MCP
- **Type:** missing-feature
- **Severity:** high
- **What:** `stdlib/mcp.bas` covers `initialize`, `tools/list` and `tools/call`
  over stdio, and a client. Publishing Transward needs more, found by reading
  the library rather than by a failure:
  (1) no `resources/*` or `prompts/*`, and only the `tools` capability is
  advertised;
  (2) `tools.dispatch` calls `fn(prepared)` as a plain call, and function values
  are not closures, so one dispatcher function cannot serve many entries: 33
  tools would need 33 wrappers that differ only in a name. Calling it as
  `e.fn(prepared)` would give the function `this` (the entry);
  (3) a principal per request (over HTTP each request has its own bearer
  token) has no documented route: `opts.principal` plus a `max_groups`
  ceiling fits a static mapping;
  (4) no Streamable HTTP server transport: sessions (`Mcp-Session-Id`), `202`
  for notifications, `Origin` validation (required by the spec against DNS
  rebinding), and `initialize` always answers protocolVersion `2024-11-05`;
  (5) the HTTP client sends no headers, so it cannot reach a server that needs
  `Authorization: Bearer`, and every call uses request id 3.
- **Workaround:** none taken. Writing Transward's own JSON-RPC server beside the
  stdlib's would be the wrong fix, so the MCP publishing half of Transward M21
  waits. The full request, with the shapes that would fit, is in
  transward/docs/gbasic-requests-for-revision.md §7 (7.1–7.5 blocking, 7.6–7.8
  needed). Ledger rows left to the gBASIC session to add.

- **Status 2026-11-20: RESOLVED**: resources, prompts, a per-request principal, Streamable HTTP and a client with headers all shipped for Transward (`tests/run_mcp.sh`). Marked in the 2026-11-20 sweep.

## 2026-11-06 — CC — while: Transward M22, an SSH transport as a record with methods (reported by the Transward session, added by the gBASIC session)
- **Type:** language-surprise
- **Severity:** medium
- **What:** a helper given the record as an argument (`helper(this, p)`)
  mutated a copy, so its log lines and sequence-number updates vanished with
  no warning. Strict kex resets sequence numbers after NEWKEYS, which hid the
  bug in the first test; without strict kex the connection would have broken.
  Method calls through `this` work, and survive a raise.
- **Workaround:** every state-touching helper became a method.
- **Would help:** a warning when a function assigns to a field of a record
  parameter it never returns. Smaller, all well-worded at runtime: `%` (use
  `mod`), `max(a, b)` (takes an array), `+` on arrays (use `concat`), `new`
  reserved.

- **Status 2026-11-20: RESOLVED** in the sweep: warning `2125` reports a field write to a record parameter that nothing in the function reads afterwards, once, when the argument really is a record or array. Measured silent across the tree's 1,520 programs; held by `tests/run_warning_model.sh` (`warn_param_copy`, five legitimate shapes and a handle as controls).

## 2026-11-06 — CC — while: testing MCP's Streamable HTTP across two workers (Transward §7.4)
- **Type:** bug
- **Severity:** medium
- **What:** `read("/proc/self/stat")` answers `""`. procfs (and sysfs)
  report a size of 0 for files that do have content, and `read` appears to
  trust the size. So no program can read a `/proc` or `/sys` file: a pid, a
  load average, a cgroup limit. Found wanting the worker's own pid, for which
  there is also no builtin.
- **Workaround:** `process.run({ command: "sh", args: ["-c", "echo $PPID"] })`
  in `tests/mcp/streamable_server.bas`.
- **Status: FIXED 2026-11-07** for `read` (and `read_lines`, which share the
  reader): the reported size is read and then the rest to end of file, through
  a small buffer, so an ordinary file is still read into exactly its size.
  run_core.sh compares /proc/version, /proc/self/status and /proc/self/stat
  with the shell's reading. Whether gBASIC wants a pid builtin is not decided.

## 2026-11-06 — CC — while: Transward M21 serving MCP over HTTP (reported by the Transward session)
- **Type:** bug
- **Severity:** medium
- **What:** `mcp.handle_http` refused random 32-byte session secrets about one
  start in three, as "session_secret must be a string of at least 32 bytes".
  The check was `len(opts.session_secret) < 32`, and `len` counts codepoints:
  random bytes often hold sequences that read as multi-byte characters. The
  message said bytes and the code counted characters. Mine, from 759334f.
- **Workaround:** Transward signed with the base64 text of its key.
- **Status: FIXED 2026-11-06**: `byte_count`, with a check that 16 two-byte
  characters (32 bytes) are accepted and 31 ASCII bytes refused.

## 2026-11-07 — CC — while: Transward M25, measuring the native SSH engine against OpenSSH (reported by the Transward session, added by the gBASIC session)
- **Type:** missing-feature
- **Severity:** medium
- **What:** the native SSH engine moves 35 MiB/s up and 31 down on loopback
  against OpenSSH's 128 and 174, and is CPU-bound (12 s of user time for
  2 x 3 x 64 MiB). Finding why took an afternoon of `monotonic()` deltas
  threaded through `sftp._upload` and `transport._send`, then removed. No
  primitive is slow (`aes_gcm_encrypt` of 64 MiB takes 0.02 s, a socket round
  trip 12 us); the time is spread over the layers between them, about 0.1-0.2
  ms per layer per packet, and hand timers could not say which statements.
- **Workaround:** hand instrumentation.
- **Would help:** `gbasic --profile FILE`: time per function, self and
  inclusive, and per line for the hottest, with builtins attributed apart from
  the interpreter, working in a child the program spawns (`spawn`, or
  `process.start` of gbasic), since Transward's transfers run in a runner actor.
  Full text in transward/docs/gbasic-requests-for-revision.md §8.1.

## 2026-11-07 — CC — while: Transward M25, a disconnect on a connection already gone (reported by the Transward session, added by the gBASIC session)
- **Type:** language-surprise
- **Severity:** medium
- **What:** `transport.disconnect` runs on the way out of a failure, under
  `on error goto next`, checking nothing because nothing it did mattered. Its
  `net.write` on a dead connection raised; unclaimed, the raise was raised
  again at the function's return (as documented); the caller's own
  `on error goto next` then held two raises and the second escaped, so a server
  that dropped the handshake became a runner error (70) instead of a network
  failure (10). The deferral is right for code that means to look, and a trap
  for best-effort cleanup.
- **Workaround:** `if error then` after every statement, and `error.clear()`
  before returning.
- **Would help:** an expression form that yields `nothing` on failure
  (`x = try conn.write(b)`), or a statement such as `on error ignore` that
  discards raises in the frame instead of deferring them. A language decision
  for Matthew. Full text in transward/docs/gbasic-requests-for-revision.md §8.2.
- **Status: FIXED 2026-11-07**: Matthew chose the expression form, keeping the
  error readable. `x = try conn.write(b)`, or `try conn.write(b)` alone, is the
  value or nothing; `if error then` reads what it caught, and it is never
  raised again at the return (docs/error_model_design.md §6).

## 2026-11-07 — CC — while: Transward M26, a wss link requiring client certificates (reported by the Transward session, added by the gBASIC session)
- **Type:** bug
- **Severity:** high
- **What:** `webserver.listen(port, { tls: { cert, key, client_ca, require_client_cert: true } })`
  silently ignores `client_ca` and `require_client_cert`. A wss client that
  presents no certificate gets its 101, and its messages are delivered. One
  that presents a certificate shows `peer_certificate: null` in the upgraded
  connection's `c.tls`. The same options on `net.listen` work: a client with
  no certificate is refused with "certificate required", and one with a
  certificate shows its subject and sha256. Confirmed from the source:
  `webserver_tls_build` in src/eval.c reads `cert`, `key` and `certs` and never
  refuses another name, although the reference says `webserver.listen` takes
  "the record `net.listen` takes" and refuses an unknown option by name. The
  silence is the danger: the author believes clients are being authenticated.
  `stdlib/web.bas`'s `_tls_options` passes on only cert/key/certs, so a
  `server` block cannot ask for client certificates at all.
- **Workaround:** none in `webserver`; mutual TLS works on `net.listen` over
  TCP or a Unix path, with length-prefixed frames rather than WebSocket.
- **Status: FIXED 2026-11-07** (Matthew: "yes, fix the TLS bug").
  - `webserver_tls_build`, which `net.listen` already shared, now refuses any
    other name, and applies `client_ca` and `require_client_cert` to every
    context, SNI's included. So `net.c`'s own copy of that setup went.
  - An https request carries `req.tls`, with `peer_certificate`.
  - A `server` block takes both options as head options, or from
    `web.configure`.
  - **A second silent drop was found on the way:** `web.configure(sv, { cert,
    key })` was accepted and never read, so the server served plain HTTP.
    That is fixed too.
  - **A verifying context needs a session id context.** Without one, a
    resumed session ended in "internal error". Only a resumption test showed
    it: every other case passed with the line removed.
  - `tests/run_web_tls.sh` mtls tiers: require, ask, a stranger's
    certificate, wss, resumption, the refusals.

## 2026-11-07 — CC — while: checking Transward's report that the TLS fix had not taken

- **What:** a binary built from the source tree, run with `GBASIC_PATH`
  unset, loads `stdlib/*.bas` from the INSTALLED copy
  (`/usr/local/share/gbasic/stdlib`), which can be an older release's. It says
  nothing about it. Half of a9c71e56's security fix is in `stdlib/web.bas`
  (`_tls_options` passing `web.configure`'s cert/key on), so Transward's run of
  the fixed binary still served plain HTTP to a program that asked for TLS. Its
  serve announced https all the same. Measured with Transward's repro on
  `./gbasic` 0.10.0+6d4aecc3: with `GBASIC_PATH=stdlib`, https answers and http
  does not; unset, https fails and http answers "ok http". The fallback is
  documented (CLAUDE.md, "searched as a fallback when GBASIC_PATH is unset").
  The surprise is that a binary and a library from different builds mix in
  silence, so a fix split across C and stdlib can be half there.
- **Workaround:** set `GBASIC_PATH` to the tree's `stdlib` when running a
  source-tree binary, or `make install` after a fix that touches stdlib.
- **Status: OPEN**, for Matthew to rule on. One option is for the binary to warn
  when the library it loads comes from a different build than it was built
  with. Another is for a source-tree binary to prefer its own tree's `stdlib`.
  Transward also asked for `web.serve`'s answer to say whether TLS is on, so a
  program can refuse to start without it.
- **Status: FIXED 2026-11-07** (Matthew: "prefer its own"). A binary still in
  the tree it was built in loads that tree's `stdlib` before an installed one.
  The tree is the one the Makefile baked in (`GBASIC_SOURCE_DIR`), compared
  with the running binary's own directory, both canonical, so a copy anywhere
  else (an install, a release) is unaffected, and a `stdlib` merely beside a
  binary is never read. `GBASIC_PATH` still wins. Held by
  `tests/run_relocatable.sh`'s SOURCE TREE tier. Transward's other ask is
  done too: `webserver.listen`'s and `web.serve`'s record carries `tls`, read
  from the listener's own state (`tests/run_web_tls.sh` tls_flag).

## 2026-11-07 — CC — while: weighing Transward's three DOGFOOD candidates for Matthew

- **Type:** language-surprise
- **Severity:** medium
- **What:** measured each before filing.
  - **`watch` in a function** (new, live list row 6): `function arm()` holding
    `watch(timer.ticks)`, called from `program main`, prints `watch may only be
    registered at top level for now` with no position (`src/eval.c`,
    `watcher_register`, a bare `fprintf`), then warns `2108` that nothing
    watches the timer, and exits 0. The same watch in the `program` block, or
    in an `if` there, fires. The named form raises `1003`.
  - **`spawn` of a library's own function** (added to the existing bullet): a
    library `lib1` with `function worker` and `spawn worker(self())` raises
    `spawn: no function named worker` at `lib1.bas:7:5`. The qualified and
    function-value halves were already recorded (2026-09-06).
  - **The ~104 KB actor message**: not filed. `send` refuses a larger message
    with a message naming both sizes (120013 and 106496) and what to do, so it
    is a stated limit, not a surprise.
- **Workaround:** `watch` in the `program` block; the caller writes the spawn
  entry function in its own program and hands the handles to the library.
- **Status: OPEN** (watch), for Matthew: making it a located warning, or an
  error as the named form is, is a language change. Both probed by
  `tests/run_limitations.sh` (`watch_in_function`, `spawn_bare_name`).
- **Status 2026-11-07, later:** Matthew's model is that a watch belongs to the
  scope that declares it and dies with it. Designed in
  `docs/watch_scope_design.md`: increment 1 (a function's own variables) and
  increment 2 (event sources, with `wait until`). Not built.
- **Status: FIXED 2026-11-07 (increment 1).** A watch in a function watches its
  own variables and ends with the frame; anything else is refused with a
  located `1003` naming the variable. The bare stderr line is gone. Held by
  `tests/run_watch_scope.sh` (16 checks, a shape tier, valgrind); four
  perturbations red. Event sources in a function are increment 2.

## 2026-11-07 — CC — while: measuring how a watch's scope works today, for docs/watch_scope_design.md

- **Type:** language-surprise
- **Severity:** medium
- **What:** a library's top-level statements are never run, and nothing says
  so. `library lw` holding `print "library top ran"`, `counter = 5` and a
  `function get()` returning `counter`, loaded by a program calling
  `lw.get()`, printed nothing and raised `undefined variable: counter` at
  `lw.bas:5:9`. A `watch` at a library's top level is likewise silent. The
  reference lists what may stand beside a `program` block, but says nothing
  about what a library body runs.
- **Workaround:** state a library needs is returned by a function the program
  calls, and a watch stays in the program's `program` block.
- **Status: OPEN**, for Matthew: run them once at load, warn as `2106` does
  beside a `program` block, or refuse them. Probed by `tests/run_limitations.sh`
  (`library_top_statements`).

## 2026-11-08 — CC — while: running the gate for the watch-scope change

- **Type:** bug
- **Severity:** medium
- **What:** `xlsx.new("Summary")` refused a valid sheet name, `a sheet name
  is 1 to 31 characters`, in `run_xlsx` and recipe 13 of the xlsx cookbook,
  once the watch-scope change was built. That change touched no xlsx code.
  valgrind named it: `xlsx_sheet_name_ok` counted codepoints with
  `string_cp_count`, which reads a runtime string's header just before the
  data, and `xlsx.new` passes a plain `char[256]` it copied the name into. So
  it read the stack. It passed for as long as the bytes there happened to
  read as a small count. A latent read, not a defect of the change that
  exposed it.
- **Workaround:** resolved: the raw `string_codepoint_count(name, n)`.
  `run_xlsx.sh`'s valgrind tier now runs the creating fixture too, red with
  the old call (it ran only the reading one).

## 2026-11-08 — CC — while: reading every structured remittance in a camt entry (book gap G43)

- **Type:** language-surprise
- **Severity:** low
- **What:** `xml.find_all(node, "a/b")` takes only the FIRST `a` and returns
  every `b` under it, so two `<s><n/></s>` answer one for `"s/n"`, measured.
  The reference says "an array of all matches"; the code says, in a comment,
  "descend first-match through all but the final step". So each structured
  remittance in a camt entry (its own `Strd`) was missed after the first.
- **Workaround:** `finio_camt` walks the path a step at a time, taking every
  match at each step (`_find_all_steps`).
- **Status: OPEN**, for Matthew: make `find_all` take every match at every
  step (what "all matches" reads as), or say in the reference that only the
  last step is collected in full. Not changed here: it is a core module's
  rule, and callers may rely on it.

## 2026-11-08 — CC — while: making decimal literals exact (book gap G50)

- **Type:** language-surprise
- **Severity:** medium
- **What:** code in this tree writes `1.0` to mean "a double": `frame.bas`
  signs a group key with `v * 1.0`, `finance.bas` seeds a rate search with
  `hi = 1.0`, and `numfmt_dump.bas` says in a comment that its `1.0` is
  load-bearing. When exact decimals first made `2.0` the exact integer 2, all
  three changed what they answered, measured: 2^53 + 1 grouped with 2^53,
  `pow(2, 360)` warned 2112, and the awk oracle disagreed 17 times.
- **Workaround:** resolved in the design: a decimal is never the exact
  integer by itself (`docs/exact_decimal_design.md` §10), so `1.0` answers on
  integer paths as it did. `x * 1.0` still no longer makes a double, so the
  places that meant one now say `x * 1e0`; the reference and UNLEARN say so.
  No such use was found in gdash, Transward, gbasic-books or Studio.

## 2026-11-08 — CC — while: keying exact decimals in G-SQL (G50 increment 2)

- **Type:** design-limit
- **Severity:** low
- **What:** the design asked for a decimal's key to be its nearest double plus
  a suffix ordering it exactly. That cannot agree with gBASIC: a decimal
  against a double compares as doubles (so `sqrt(0.01) = 0.1`), which makes
  `0.1 = 1e-1 = 0.10000000000000001` while the two decimals differ, and no
  byte order is non-transitive. A suffix would make an index seek miss a row
  a scan finds (`where x = 0.1` against a stored `1/10`).
- **Workaround:** a decimal's key is its nearest double, no suffix (no key
  changed). Measured: an index seek on `0.100000000000000001` among four rows
  sharing that key answers the right two, as the executor checks the
  condition on each row. What remains is live-list row 9: two decimals that
  differ only past 17 digits share a key, so a UNIQUE index refuses the pair.
- **Status: OPEN** (accepted), probed by `run_limitations.sh`
  (`decimal_key_collision`).

## 2026-11-08 — CC — while: logging Transward's M31 observations (reported by transward-8b)

- **Type:** language-surprise
- **Severity:** medium (the entity), low (the message)
- **What:** reported by the Transward session building SAML sign-on, and
  measured here on 4cf1aa21. (1) `xml.parse("<!DOCTYPE a [<!ENTITY y 'Y'>]><a>&y;</a>")`
  answers an `<a>` whose text is empty, with `error` false: the reference is
  dropped and nothing says so. Not expanding it is the safe answer to XXE;
  doing it in silence is data loss. (2) `rsa_from_pem` on a certificate PEM
  answers "no RSA key could be read from that text (an encrypted key needs its
  passphrase)", which sends the reader after a passphrase.
- **Workaround:** Transward walks the DER itself for the public key until
  `x509_parse` exists, and has no workaround for (1) beyond refusing DTDs in
  its own input.
- **Status: OPEN**, for Matthew: live rows 10 and 11, probed by
  `run_limitations.sh` (`xml_entity_dropped`, `rsa_pem_certificate`). The
  requested builtins (`xml.canonicalize`, `x509_parse`) are queued with M31.

## 2026-11-08 — CC — while: verifying a signed SAML assertion for run_xml_sign (Transward M31)

- **Type:** language-surprise
- **Severity:** medium
- **What:** the test's verifier read the DigestValue as
  `xml.text(xml.find(signed_info, "DigestValue"))`. DigestValue is under
  `Reference`, and a path is a chain of child names, so `find` answered
  `unknown`; `xml.text(unknown)` answered `""`, with no error, and the digest
  compared `false`. Nothing said the lookup had missed: the failure read as
  a wrong digest, and both canonical forms were byte for byte right.
- **Workaround:** the full path, `"Reference/DigestValue"`.
- **Status: OPEN**, for Matthew: live row 12, probed by `run_limitations.sh`
  (`xml_text_unknown`). Raising there, as other verbs do on `unknown`, would
  make a missed lookup say so.

## 2026-11-08 — CC — while: building G-SQL's DURATION column (gsql_duration_design.md)

- **Type:** language-surprise
- **Severity:** low (the minus), medium (the rounding)
- **What:** two things met while writing durations for the column's tests.
  (1) `-(2 hours)` is refused, "arithmetic operator '-' expected number but
  got duration", where `0 seconds - 2 hours` answers `-2 hours`: subtraction
  takes a duration and negation does not. (2) `(1 second) * 2.5` is
  `3 seconds` and `(1 second) * 3.5` is `4 seconds`, with `error` false and
  no warning, while `(1 hour) * 0.5` is exactly `30 minutes`: a fraction of a
  second is rounded, half away from zero, in silence. Seconds are the
  resolution on purpose; saying nothing when a value is changed to fit it is
  the part that surprises (`datetime_design.md` says scaling exact parts "is
  fine" and does not mention rounding).
- **Workaround:** `0 seconds - d` for a negation; for (2), scale a larger
  unit, or round deliberately before scaling.
- **Status: OPEN**, for Matthew: live rows 13 and 14, probed by
  `run_limitations.sh` (`duration_negate`, `duration_scale_rounds`).

## 2026-11-09 — Transward (relayed by CC) — while: moving Transward onto G-SQL (its M32)

- **Type:** language-surprise
- **Severity:** medium
- **What:** `file_size(path)` answered an inexact number, so a G-SQL
  `integer` column refused it: "the number is not an exact integer (it is
  refused rather than converted)". `floor` and `round` of it stayed inexact and
  were refused too; only `number(string(x))` gave the exact integer. A size is
  a count, and `len`, `count`, `byte_count` and `epoch` are exact for that
  reason. Two neighbours met on the same move, both documented, both
  surprising to a program coming from the `sqlite` module: G-SQL reads `NULL`
  as `unknown` where the sqlite driver gave `nothing` (so an `if` on it is
  refused), and `'user:' || id` with an integer `id` is refused only once the
  table has a row, so a migration checked against an empty schema passes.
- **Workaround:** Transward's database module converts whole inexact numbers
  through text at its boundary.
- **Status: FIXED 2026-11-09** (Matthew chose the alternative to a new verb):
  `file_size` is exact, and `floor`, `ceil` and `round` to no places answer an
  exact integer up to 2^53 (`docs/exact_number_design.md`, the decision and its
  accepted cost). The integer column's refusal now says floor, ceil and round
  answer one. Held by `tests/run_exact.sh` ("a whole answer is exact"). The
  two neighbours stay, as designed (Matthew: unknown is gBASIC's NULL); both
  are in `docs/gsql_cookbook.md`, recipes 2 and 10.

## 2026-11-09 — CC — while: making PDF fixtures with gpdf for the G54 design

- **Type:** diagnostic-confusing
- **Severity:** low
- **What:** `gpdf.save(d, "text.pdf")` written as a statement, the ordinary
  way to save, warns `[2101]`: "the result of 'save' is discarded; a gBASIC
  function cannot change its caller, so an update returns the new value and
  dropping it does nothing (assign it, or return nothing)". The file is
  written correctly. `save` returns the bytes it wrote (reference: `n =
  gpdf.save(...)`), and unused-result warns on any discarded value from a
  gBASIC function, so the text explains a mistake about updates that was not
  made. The same warnings on `add_page`, `set_font` and `text_at` were right:
  those are updates, and dropping them lost the page.
- **Workaround:** `n = gpdf.save(d, path)`.
- **Status: OPEN**, for Matthew: live row 15, probed by `run_limitations.sh`
  (`gpdf_save_warns`). Either `save` returns `nothing` (the reference's `n =`
  form would change), or a library can mark a result informational.

## 2026-11-09 — CC — while: writing stdlib/pdf.bas (G54), which loads `ocr` by name

- **Type:** bug
- **Severity:** low (a false warning; the right file is loaded)
- **What:** a stdlib library that loads a sibling by bare name (`load ocr`
  inside `library pdf`), run from the tree with `GBASIC_PATH=stdlib`, warns
  `[2103]` "library 'ocr' resolved to stdlib/ocr.bas; ALSO FOUND and not used:
  /home/.../gbasic/stdlib/ocr.bas" -- the SAME FILE twice. It is found beside
  the loading file, under the relative spelling, and again in the tree's own
  stdlib under the absolute one, and the match list compared path STRINGS. The
  other stdlib libraries load siblings with `from "x.bas"`, which is perhaps
  why it had not been met.
- **Workaround:** none needed for correctness; `load ocr from "ocr.bas"` avoids
  the warning.
- **Status: FIXED 2026-11-09**: matches are compared as files
  (`same_file_path`, already used for a library's identity). Held by
  `tests/run_pdf.sh` (its loads warn nothing) and `tests/run_library_depth.sh`.

## 2026-11-09 — Transward (relayed by CC) — while: a detached child printed a note 2102

- **Type:** bug
- **Severity:** high (a diagnostic can kill the program)
- **What:** a note on stderr after the pipe's reader has gone kills the
  process by SIGPIPE. Measured on 4da5e243: a program that has started no
  webserver or `net` connection, writing one line with `print to error` after
  its reader closed the pipe, exited -13, and the next statement never ran. A
  webserver or the `net` module sets SIGPIPE to SIG_IGN, so a serve worker
  survives; a plain detached child does not. Transward met the risk as a
  note 2102 printed partway through a detached run (a library loaded `from` a
  path is the author's own, so a function named like a builtin notes once,
  when it is registered). `process.start` offers no way to give a child an fd 2
  that cannot break, and Transward builds no shell strings, so it had no
  defence but removing every source of output.
- **Workaround:** Transward renamed its two functions named like builtins.
- **Status: FIXED 2026-11-09** (Matthew: both): a broken pipe that is not
  stdout no longer kills the process (stdout keeps dying by SIGPIPE, so
  `gbasic prog | head` ends quietly as before), and `process.start` takes
  `stdout:` and `stderr:` ("pipe", "null", "inherit", or a file). Held by
  `tests/run_stderr.sh` and `tests/run_process.sh`.

## 2026-11-09 — Transward (relayed by CC) — while: removing its number(string(x)) trip after 617c6e1f

- **Type:** language-surprise
- **Severity:** medium
- **What:** `error.code` answers an inexact number even when the error was
  raised with a literal: after `error { message: "x", code: 50 }`, inserting
  `error.code` into a G-SQL `integer` column is refused, "not an exact
  integer". Transward carries its native engine's result codes as error codes,
  so without its conversion through text every native failure was recorded
  as INTERRUPTED 70 instead of its real code. `error.line` and `error.column`,
  and the same three on `warning`, were doubles too.
- **Workaround:** `number(string(error.code))` at the boundary.
- **Status: FIXED 2026-11-09**: the error and warning objects' `line`,
  `column` and `code` are exact integers, as a count is. Held by
  `tests/run_exact.sh`.

## 2026-11-09 — CC — while: G55, giving the xlsx writer bold, fills, widths, panes and a filter

- **Type:** bug
- **Severity:** low (could not be seen yet)
- **What:** re-reading a workbook's sheets after an edit (`xlsx_reload_sheets`,
  which `add_sheet` calls) freed the sheet table and read it again, but left
  the defined names in place while the read appended them again. Each name was
  then held twice. Nothing could see it, because the two copies were the same
  and a lookup takes the first. It would have mattered the moment a name could
  change: `xlsx.filter` changes one (the sheet's `_xlnm._FilterDatabase`), and
  the old range would have been the one found.
- **Workaround:** none needed.
- **Status: FIXED 2026-11-09**: the reload frees the names before reading them
  again. Held by `tests/run_xlsx.sh` (tier 2l, the filter's name exactly once
  after a second filter replaced the first).

## 2026-11-09 — CC — while: G55, styling a workbook another program wrote

- **Type:** surprise
- **Severity:** low
- **What:** setting a typed value, such as a date or money, into a cell that
  already had a style moved the cell to some style showing that format, which
  could be any style with that number format or a fresh default one. A bold
  heading lost its bold, or a plain cell could take another cell's bold.
  Separately, a workbook may leave out `fonts` and `fills` (both optional in
  the format, and several of this tree's fixtures do); bold had nowhere to go.
- **Workaround:** none in a program; the book repacked the parts by hand.
- **Status: FIXED 2026-11-09**: a cell's new style is its old one with only
  what was named changed. A style the workbook already shows that way is
  reused, compared with attributes in name order. `fonts` and `fills` are made
  when first needed. Held by `tests/run_xlsx.sh` (tier 2l, LibreOffice as the
  reader that decides).

## 2026-11-10 — Transward (relayed by CC) — while: M34's capacity monitor

- **Type:** missing capability
- **Severity:** medium
- **What:** gBASIC could not say how much space a filesystem has. A monitor
  projecting time-to-full for each directory it depends on ran
  `df -P -B1 PATH` once a path a sweep and read fields out of its last line,
  which a warning or a wrapped device name shifts, and Windows has no `df`.
- **Workaround:** `df` through `process.run` with an argument vector.
- **Status: FIXED 2026-11-10** (Matthew: useful): `disk_space(p)` answers
  `{ total, free, available }` in exact bytes. Held by
  `tests/run_disk_space.sh`, against Python's `os.statvfs` and `df`.

## 2026-11-10 — Transward (relayed by CC) — while: its vault's passphrase mode

- **Type:** bug
- **Severity:** high (the documented recommendation could not run)
- **What:** `scrypt("pw", salt, 65536, 8, 1, 32)` raised "scrypt derivation
  failed (cost likely exceeds the memory limit)", and n=32768 did too;
  n=16384 worked. The reference recommends n=65536, r=8, p=1, which needs
  64 MiB, and gBASIC passed OpenSSL a maxmem of 0, meaning OpenSSL's default
  of 32 MB. Transward's passphrase vault, scrypt at n=65536, could not derive
  its key.
- **Workaround:** none that keeps the cost; the keyfile mode was unaffected.
- **Status: FIXED 2026-11-10**: scrypt is allowed `128 × r × (n + p + 2)`
  bytes, what its cost needs. Held by `examples/crypto_kdf_test.bas` (n=65536,
  r=8 against Python's `hashlib.scrypt`) and
  `tests/negative_scrypt_over_memory` (1 PiB, refused naming it).

## 2026-11-10 — CC — while: G58, embedding fonts in gpdf

- **Type:** bug
- **Severity:** medium (a wrong title, silently)
- **What:** gpdf wrote `title`, `author`, `subject` and `creator` as WinAnsi
  bytes, but the Info dictionary's strings are PDFDocEncoding, which differs
  from WinAnsi at 0x80-0x9F (and leaves 0xAD undefined). A document titled
  `Price €9 — net` showed `Price •9 Š net` in pdfinfo, and in any reader's
  document properties. Nothing refused it: both encodings accept the bytes.
- **Workaround:** none in a program; a title without those characters.
- **Status: FIXED 2026-11-10**: such strings, and any WinAnsi cannot write,
  go as UTF-16BE with a byte order mark. Held by `tests/run_gpdf_font.sh`
  (semantics: the `€` title goes as UTF-16; text: pdfinfo reads a Polish title).

## 2026-11-10 — CC — while: G58, writing the TrueType reader in gBASIC

- **Type:** surprise
- **Severity:** low (a parse error at once, naming the word)
- **What:** `use` and `step` are reserved words, so the natural names for a
  font's usage record and a stride through a name table did not parse
  (`'use' is a reserved word and cannot be used as a name`). The message is
  good; the surprise is the words. `use` is the legacy spelling of `load`, and
  `step` belongs to the counted `for`.
- **Workaround:** `usage` and `stride`.
- **Status:** open, by design: both are keywords. Recorded so the next person
  writing a binary-format reader knows to reach for other names.

## 2026-11-10 — CC — while: G59, reading a message's Date with mail.parse

- **Type:** language-surprise
- **Severity:** medium (an instant moved by the machine's offset, silently)
- **What:** a gBASIC datetime carries no zone, and three doors read it three
  ways. `now()` is the system's civil time; `{datetime}"2027-04-06T07:52:00-05:00"`
  is converted to UTC (`2027-04-06 12:52:00`); and `mail.compose`'s `date:`
  (through `mail.format_date`) writes the value's fields beside the SYSTEM's
  offset, so it reads the value as civil time. Round-tripping a parsed date
  through compose on this machine (EST/EDT) wrote `12:52:00 -0400`, four hours
  late; under `TZ=UTC` it was right, which is why nothing had caught it.
  compose's reading is documented ("using the system's own offset") and agrees
  with `now()`, so it is not a defect of compose alone.
- **Workaround:** `mail.parse` answers UTC (as `{datetime}` reads an offset)
  and adds `date_offset`, so `m.date + m.date_offset` is the writer's clock;
  a parsed date handed to compose must be converted first
  (`d + zone_offset(d)` gives civil time near enough, `to_zone` exactly).
  tests/mail/parse_test.bas pins compose's reading by name.
- **Status: RESOLVED 2026-11-10** by Matthew's ruling, "The default is UTC":
  every instant gBASIC makes or reads is UTC (now(), from_epoch, file times,
  epoch(dt), number(dt), set_mtime, zone_offset(dt)), "local" names the
  system's zone at the edges, compose takes `zone:`, and pg sends `+00`.
  Held by tests/run_utc_clock.sh under five TZ settings.

## 2026-11-10 — CC — while: G59, emitting mail.parse's records as JSON

- **Type:** language-surprise
- **Severity:** low (a raise at once, naming the fix)
- **What:** `json_encode` refuses `unknown` anywhere in a value ("`unknown`
  has no JSON representation; omit the field or replace it with nothing
  (null)"). A record that uses `unknown` for "none", as gBASIC's absence
  convention says to, cannot be encoded without a walk over it first.
- **Workaround:** a ten-line `nulls(v)` in tests/mail/mail_emit.bas that
  replaces each `unknown` with `nothing`, recursively.
- **Status:** open, by design (strict JSON refuses on purpose), recorded
  because the walk is what every such emitter will write.

## 2026-11-10 — CC — while: Studio §0.38 B1, source_comments' corpus tier

- **Type:** bug
- **Severity:** low (a column one to the right, in diagnostics and outlines)
- **What:** after a modifier in braces -- `d {datetime}= "x" ) ` or
  `{USD}"2"` -- every later token on the line was reported one column to the
  right: `--tokens` put that `)` at 1:20, and it is at column 19. The lexer
  consumed the `{` with advance(), which counts its column, then added the
  whole span from the `{` again. A parse error after a modifier pointed one
  column past its cause. Nothing pinned such a column, so no test saw it.
- **Workaround:** none needed in a program.
- **Status: FIXED 2026-11-10** (src/lexer.c, both the one-word and the
  phrase form). Held by tests/source_comments_test.bas (three columns after a
  modifier) and the corpus tier of tests/run_source_comments.sh.

## 2026-11-10 — CC — while: acctexport, naming the library's verbs

- **Type:** language-surprise
- **Severity:** low (a parse error at once, naming the word)
- **What:** `export` and `to` are reserved words, so the natural verb
  `acctexport.export(...)` and a local `to` (a credit note's target invoice)
  did not parse. The verb became `acctexport.render`.
- **Workaround:** other names.
- **Status:** open, by design; recorded for the next library that exports.

## 2026-11-10 — CC — while: acctexport, a library function called `write`

- **Type:** language-surprise
- **Severity:** medium (a confusing error, far from its cause)
- **What:** the library's public `write(result, dir)` shadowed the builtin
  `write` inside the library, as library scope says it should (a library's
  unqualified call resolves to its own function first). A helper's
  `write(temp, text)` therefore called the library's own `write`, which failed
  with "the folder '<the file's text>' does not exist". Nothing at the call site
  hinted that `write` was no longer the builtin.
- **Workaround:** the public verb became `acctexport.save`.
- **Status:** open; a note when a library function shadows a builtin that the
  same library also calls would have named it.

- **Status 2026-11-20: RESOLVED**: note 2102 now names a library function that shadows a built-in at its declaration, saying unqualified calls inside the library use it (measured 2026-11-20 with a library declaring `write`).

## 2026-11-10 — CC — while: Studio §0.38, a test helper clearing errors

- **Type:** language-surprise
- **Severity:** medium (a fixture stopped early, and an error was reported at exit)
- **What:** `error` is the frame's own, so a helper function that checks
  `error.message` and calls `error.clear()` clears its OWN frame's error, not
  its caller's. The caller's caught error stayed uncleared, the anti-silence rule
  reported it at exit (status 1), and the next raise in the caller ended the
  program. Reading `error.message` in the helper worked, which made the clear
  look like it had worked too.
- **Workaround:** clear where the error was caught.
- **Status:** open, by design (frame-scoped errors); recorded because the shape
  `refused(label, want)` is the obvious one to write.

## 2026-11-16 — CC — while: verifying the 0.11.0 release tarballs by running them
- **Type:** language-surprise
- **Severity:** low
- **What:** a probe program began `load sqlite`, `load gsql`, `load notation`,
  `load xlsx`, and stopped at line 4: `runtime error ... library not found:
  xlsx`, on both release tiers and on the tree's own build. `xlsx` is a native
  module that needs no `load` (`xlsx.new()` works without one), while `sqlite`
  and `gsql` must be loaded. The message reads as "this build has no xlsx",
  which was false, and the reader cannot tell which native modules want a
  `load` and which refuse one.
- **Workaround:** dropped the line. A fix would make `load xlsx` either accepted
  as a no-op or refused saying xlsx is built in and needs no `load`.

- **Status 2026-11-20: RESOLVED** 2026-11-18 (the ledger's struck row): `load xlsx` says xlsx needs no `load`.

## 2026-11-16 — CC — while: G-SQL paths increment 1, the fixture's refusal helper
- **Type:** language-surprise
- **Severity:** low
- **What:** the 2026-11-05 entry's third trap, again, in a new fixture: a helper
  `refusal(f)` written as `on error goto refused` ... `refused: e = error` read
  `e` as `false`, and `e.details` raised "field access expects a record", so
  the first refusal ended the run. Then `on error goto next` caught one gsql
  refusal and let the next statement's one end the program, until each was put
  in a function of its own. Recorded as a recurrence: the snapshot idiom is
  the one a test helper reaches for first, and it is wrong only after a jump.
- **Workaround:** `on error goto next`, then `e = error` on the next line, the
  shape tests/gsql/insert_test.bas uses; one refusal per function. Documented
  behaviour, so no ledger row.

## 2026-11-18 — CC — while: running the 0.12.0 tarballs on a G-SQL program
- **Type:** bug
- **Severity:** medium
- **What:** a database directory can't be removed right after its last
  connection closes. A connection opened with `linger: 0` is closed, then
  `remove_tree` runs on its directory:
  `db = gsql.connect(dir + "/d", { create: true, linger: 0 })`, `db.close()`,
  `remove_tree(dir)`. That fails 19 times in 20 with "Directory not empty". The
  same happens on 0.11.0, so it isn't new. The reference says linger 0 "stops
  it at the last close". But the owner stops a moment after `close()` returns,
  and in that moment it is still flushing and rotating its files (`db.1.sst`,
  `db.log.2` and `db.log.3` were found in the directory). A program has no
  way to wait for that.
- **Workaround:** none taken. The check for the release only needed the paths'
  output. A fix to consider: with linger 0, `close()` of the last connection
  returns only after the owner has stopped. Or a verb that waits for it.
- **Resolved 2026-11-18, not a defect, and this entry was wrong:** a program
  CAN wait. `close({ wait: seconds })` (since 0.10.0) closes, waits for the
  owner to exit and answers whether it did; with it, the same close then
  `remove_tree` passed 40 runs of 40. `tests/gsql/close_test.bas` already holds
  exactly that sequence. What was missing was the pointer: the reference's
  `linger` line said 0 "stops it at the last close" and did not mention the
  wait, and now does.

## 2026-11-18 — CC — while: adding a 2^63 boundary check to tests/read_at_test.bas
- **Type:** language-surprise
- **Severity:** medium
- **What:** a check guarded by `if error then` after a call that was handed
  `error` never runs. `refused("...", error)` followed by
  `if error then check(..., error.message, ...)`: passing bare `error` is a
  read, a read acknowledges, and after it bare `error` is `false`. That's
  documented (docs/ai/ERRORS.md, "once per raise, `false` after"). But the
  shape reads as if it tests the message, and it prints nothing either way.
  The fixture's existing "and it says so by name" check had never run. My two
  new message checks passed against the build they were meant to catch, and
  only a control run on that build showed it.
- **Workaround:** snapshot first: `e = error`, then `refused(label, e)` and
  `if e then check(..., e.message, ...)`. A scan of every .bas in the tree
  found no other check behind this shape. A warning when bare `error` is read
  a second time in one statement list, after the read that acknowledged it,
  might catch this; not built.

## 2026-11-18 — CC — while: timing odbc.insert against a loop of odbc.exec
- **Type:** language-surprise
- **Severity:** medium
- **What:** `pg.exec`, `pg.query`, `odbc.exec` and `odbc.query` refuse
  `unknown` as a parameter. `pg.query("select $1::int", [unknown])` raises
  "unsupported PostgreSQL parameter type", and odbc says "unsupported odbc
  parameter type". Only `nothing` binds as SQL NULL. That is inconsistent
  three ways:
  - G-SQL takes `unknown` as NULL (its own message: "t.amt is NOT NULL, and
    the value is unknown");
  - three-valued logic makes `unknown` SQL's NULL;
  - the new `pg.insert` and `odbc.insert` take both.

  A row copied from a G-SQL query, or built with `unknown` for a missing
  value, cannot be passed to `exec` as it is.
- **Workaround:** pass `nothing` for a NULL parameter. For the sweep: bind
  `unknown` as NULL in every driver, as G-SQL and `insert` do.

- **Status 2026-11-20: RESOLVED** in the sweep: `pg.exec`/`pg.query` and `odbc.exec`/`odbc.query` bind `unknown` as SQL NULL, an array element too. Held by `tests/odbc_test.bas` (SQLite's ODBC driver asked `is null`) and the opt-in `tests/postgres_integration.bas`, whose refusal case now uses a duration.

## 2026-11-18 — CC — while: writing the G-SQL readers suite's fixtures
- **Type:** language-surprise
- **Severity:** low
- **What:** two classic BASIC spellings fail to parse with a message that
  does not name the fix, where `elseif` already gets one ("`elseif` is not
  gBASIC; write `else if`..."):
  - `exit for` says "syntax error, unexpected FOR". gBASIC's spelling is
    `break` (UNLEARN.md says so, but the message does not);
  - `sleep 0.1` says "syntax error, unexpected NUMBER". `sleep` is a
    function: `sleep(0.1)`.
- **Workaround:** `break`, and `sleep(...)`. For the ergonomics sweep: give
  both the `elseif` treatment, naming the gBASIC spelling at the token.


## 2026-11-19 — CC — while: capturing gBASIC's own pg module through a protocol proxy
- **Type:** diagnostic-gap
- **Severity:** low
- **What:** two refusals on the way to a first `pg.connect` that do not name
  the fix:
  - `pg.connect(...)` with no `load pg` says "library not loaded: pg". It
    should say "write `load pg` before using it" (the same code, 4001, is
    raised for webserver, smtp, ldap and the rest, so one sentence fixes all);
  - `dbname:`, libpq's own word and the one every `psql` user types, says
    "unknown pg.connect config field: dbname". gBASIC's word is `database`;
    the refusal could name it, as the ui vocabulary's near-miss hints do.
- **Workaround:** `load pg`, and `database:`. For the ergonomics sweep.

## 2026-11-19 — CC — while: writing the term suite's refusal fixture
- **Type:** diagnostic-gap
- **Severity:** low
- **What:** under `on error goto next`, reading `error.message` does not
  acknowledge the error; only `if error then` does. So
  `term.open()` / `print error.message` prints the message AND then re-raises
  it at the frame's end (rule 2), exiting 1. The re-raised line is the original
  runtime error, word for word, so it reads as though `goto next` did not
  catch at all. The reference states rule 2, but the re-raise never says
  "this error was caught and not checked: test it with `if error then`".
- **Workaround:** `if error then ... end if` around the read. For the
  ergonomics sweep: either count a read of `error` as acknowledging it, or
  word the re-raise as the unchecked catch it is.

## 2026-11-19 — CC — while: writing the first tui backend fixture
- **Type:** diagnostic-gap
- **Severity:** medium
- **What:** a `stretch` written without parentheses inside a `window` is not
  refused where it stands. The parser reads on and reports the error at the
  next `program` (or whatever follows the window), as "syntax error,
  unexpected PROGRAM, expecting IDENT or END or ON or NEWLINE -- 'program' is
  a reserved word and cannot be used as a name". In my fixture that was seven
  lines after the cause, and it named the wrong word. Bisecting the window
  found it. Every example writes `stretch()`, and the reference does too.
  A bare `separator` does the same, measured in the next fixture I wrote.
- **Workaround:** `stretch()` and `separator()`. For the ergonomics sweep:
  either accept the bare words (neither needs a name or options), or refuse
  them at their own line, naming `stretch()`.

## 2026-11-20 — CC — while: writing the tui dialogs fixture (tests/ui_tui/dialogs.bas)
- **Type:** language-surprise
- **Severity:** low
- **What:** three refusals in one small fixture, each at its own line and each
  naming the fix, so they cost seconds rather than a bisect:
  - `function step()` is refused because `step` is reserved (the counted
    `for`'s `step`). A fixture that walks a list of steps reaches for it
    first.
  - `elseif` is refused with "write `else if`, two words".
  - `mid(s, start)` is refused with "mid expects three or four arguments";
    the rest of a string is `mid(s, start, len(s) - start)`.
  The fourth surprise was not gBASIC's: a `form` with no subject, which the
  2026-11-19 entry's trap list already names.
- **Workaround:** `next_step`, `else if`, and the three-argument `mid`. For the
  ergonomics sweep: `mid` with no count (to the end) is the one worth
  weighing, since Python's slice and VB's `Mid(s, start)` both allow it.

- **Status 2026-11-20 (the sweep): `mid(s, start)` now runs to the end**, as VB's `Mid` and a slice do; `step` stays reserved (the counted `for`'s). Held by `examples/unicode_chars_test.bas`; `negative_mid_arity` refuses one argument now.

## 2026-11-20 — CC — while: writing the tui editor fixture (tests/ui_tui/editor.bas)
- **Type:** diagnostic-gap
- **Severity:** low
- **What:** I wrote `cond ? a : b` twice from habit (C, JavaScript, Python's
  `a if c else b` is the same reach). gBASIC has no conditional expression,
  and the refusal is the lexer's bare "unexpected token" at the `?`, which
  names neither the absence nor the fix. Measured with
  `y = x > 0 ? "a" : "b"`: `lexer error at t.bas:2:11: unexpected token`.
  The second surprise was a good one: a helper I named `keys` shadows the
  builtin, and note 2102 said so at its declaration, before anything went
  wrong.
- **Workaround:** an `if` block assigning the variable. For the ergonomics
  sweep: name the gap at the `?` ("gBASIC has no `? :`; write an `if` block"),
  or weigh a conditional expression; START-HERE/UNLEARN say nothing about it.

- **Status 2026-11-20: RESOLVED.** `a if c else b` exists (Matthew chose Python's spelling); `?` is refused with ``gBASIC has no `c ? a : b`; write `a if c else b` ``; UNLEARN says so. Held by `tests/run_conditional.sh`.

## 2026-11-22 — CC — while: writing the compiler's flow fixture (tests/jit/flow.bas)
- **Type:** language-surprise
- **Severity:** low
- **What:** under `on error goto oops`, I wrote the handler as
  `oops:` / `if error then return "handled" end if`, from the goto-next
  habit. The `if` was false and the function fell through to its next line.
  This is the documented rule (docs/error_model_design.md §2.2: "the jump is
  the acknowledgment", so bare `error` is false in a handler while
  `error.message` still holds the reason), but UNLEARN's error section shows
  only the goto-next form and says "only bare `error` acknowledges", which
  read on its own points the other way.
- **Workaround:** the handler reads `error.message` without testing `error`.
  For the doc: one line in UNLEARN beside the goto-next example, that in a
  `goto <label>` handler the jump has already acknowledged the error.

- **Status 2026-11-22: RESOLVED.** UNLEARN's error section now has a fourth surprise: in a `goto <label>` handler the jump has acknowledged the error, so read `error.message` and do not test `error`.

## 2026-11-22 — CC — while: extending the compiler's flow fixture for step 2 (tests/jit/flow.bas)
- **Type:** bug
- **Severity:** medium
- **What:** a `gosub` from inside a compound statement returns to the
  statement after the WHOLE compound statement, not after the `gosub`:

  ```basic
  function f()
      if true then
          gosub s
          print "after gosub, inside the if"    ' never printed
      end if
      print "after the if"
      return 0
  s:
      print "in s"
      return
  end function
  ```

  prints `in s`, `after the if`. In a `while` body the `gosub` ends the
  loop (`while n < 3` / `gosub bump` returns 1, not 3). The gosub result
  leaves every nested list (`eval_result_exits_block`), and the body loop
  pushes `pc + 1` of the BODY-level statement it came out of. Nothing says
  so; reference.md says only that `gosub` works inside functions.
- **Workaround:** none needed for the fixture (it holds the compiled code to
  the interpreter, whatever the interpreter does, and `loop_gosub` there
  pins today's answer). For a program: `gosub` only at a function body's own
  level. A fix (resume inside the nested list, or refuse a `gosub` that is
  not at body level, located) is a language decision, so it is left for
  Matthew.

## 2026-11-22 — CC — while: lowering `for ... to` in the compiler (tests/jit/flow.bas)
- **Type:** language-surprise
- **Severity:** low
- **What:** in `for i = 1 to 10` a body doing `i = i + 3` does not move the
  loop: the next pass sets `i` from the loop's own count, so the body sees
  1+3, 2+3, ... 10+3 and runs ten times. Classic BASIC runs it three times
  (4, 8, 12). The interpreter's comment said "assigning to it inside the
  body is allowed and affects the next test -- again as BASIC has always
  behaved", and the code has never done that (the double counter was a C
  local, the exact one is too). reference.md and the tutorial say only that
  the counter keeps its last value after the loop.
- **Workaround:** none needed for the fixture (it pins today's behaviour, and
  the compiled loop calls the same functions). The comment now describes the
  code. Which behaviour is right is Matthew's call: BASIC's (read the
  variable back before stepping, which also means a locked or non-number
  value must be refused there), or today's, written into reference.md.

## 2026-11-23 — CC — while: writing tests/jit/held.bas for the compiler's held numbers
- **Type:** bug
- **Severity:** low
- **What:** `print exits()`, where `exits` calls `exit(3)`, printed `nothing`
  and then ended with status 3, interpreted and compiled alike (the build
  before this session's work did the same). `exit` is meant to end the program
  where it is; the stray line came from the print that called it.
- **Workaround:** resolved: the print checks the stop after its value, as it
  checks a raise. `tests/exit_shapes/printcall.bas` in `tests/run_core.sh`.

## 2026-11-24 — CC — while: the compiled gate lane timed out run_limitations' deep-teardown probe
- **Type:** bug
- **Severity:** medium
- **What:** an assignment of a value the same (by the second equality) as the
  one it replaced kept the OLD value and freed the new: `r = { a: 1, b: 2 }`
  then `r = { b: 2, a: 1 }` printed `{"a":1,"b":2}`, through a name, a field,
  a record key and an array element alike. The guard was there to spare the
  watchers (2026-06), and ran with none. Its comparison is deep, so
  `v = { inner: v }` walked all of v each time: building a value n deep was
  quadratic, 12 s at 40,000, and the limitations probe at 140,000 took 200 s,
  past its 600 s bound under the gate's load.
- **Workaround:** resolved: an assignment always stores what it is given;
  "the same value" decides only whether a watcher is told, and is not asked
  when there is no watcher. 40,000 deep builds in 0.04 s.
  `tests/same_value/assign_stores.bas` and a shape tier in
  `tests/run_same_value.sh`.

## 2026-11-24 — CC — while: writing tests/jit/values.bas for the compiler's calls through values, methods and libraries
- **Type:** bug
- **Severity:** low
- **What:** with a library loaded under its own name and under an alias
  (`load callee from "callee.bas"` and `... as cal`), `callee.twice(4)`
  worked, but `callee.nonesuch(1)` said "library 'callee' was loaded as
  'cal', and an alias replaces the library's own name rather than adding to
  it", which is false there: the name was in force and only the function was
  missing. The hint asked whether the library had other names, not whether
  the one written was one of them.
- **Workaround:** resolved: the hint is given only when the name written is
  not loaded at all; otherwise the message is "'callee' does not define
  'nonesuch'". A check in `tests/run_alias.sh`'s coexistence tier, with the
  replaced name as its control.

## 2026-11-24 — CC — while: proving the compiler's qualified calls reach what the interpreter's do (tests/jit/values.bas)
- **Type:** bug
- **Severity:** low
- **What:** `load csv from "mine.bas"`, where mine.bas declares `library
  csv`, loaded without a word, and every `csv.line(...)` went on reaching
  the csv module: the library's functions could never be called. An alias
  to a module's name, or of one, was already refused at the load for this
  reason; a library's own name was not.
- **Workaround:** resolved: the load is refused, naming the module and
  saying to rename the library. `tests/negative_alias_native_own_name.bas`,
  in `tests/run_alias.sh` and `tests/run_negative.sh`.

## 2026-11-25 — CC — while: counting what compiled code hands back to the interpreter, for the increment 3 report
- **Type:** bug
- **Severity:** medium
- **What:** `dates.days_between(a, b)` walks from one date to the other a day
  at a time (`start_date = start_date + 1 day`, `goto forward`), so it costs
  O(days) behind a name that reads O(1) -- the defect `dayname` had and lost
  (its comment, stdlib/dates.bas). Counted over twenty suites compiled, that
  loop's `goto` and `1 day` were 15.5 million of the 42.8 million statements
  and 15.7 million of the 89.8 million expressions compiled code handed back,
  nearly all from run_credit and run_fake. `b - a` on two days is already a
  duration of whole days.
- **Workaround:** resolved: it returns the days of `end - start`, the two
  read as days as before. Held against python3's datetime over 3,006 pairs
  and by a cost tier (2000 calls over 11,000 days against over 10, within
  3x) in `tests/run_dates.sh`.

## 2026-11-25 — CC — while: writing benchmark programs for the increment 3 report
- **Type:** diagnostic
- **Severity:** low
- **What:** `string(i mod 7)` said `unexpected name, expecting `)``.
  UNLEARN.md documents the trap, but its hint fired only for `7 mod 3`, which
  the parser reads as a duration (so the unit check names the remedy); after
  a name, an index or a call -- the form an author writes -- it was bison's
  sentence. `xor` and `div` the same.
- **Workaround:** resolved: an operator word after something an expression
  ends with says "'mod' is not an operator in gBASIC; the remainder is
  mod(a, b)" (and `bxor`, `floor(a / b)`). `mod` as a name still works.
  `tests/run_qbasic_diagnostics.sh` TIER 1, with that and an unrelated stray
  name as controls.

## 2026-11-24 — CC — while: writing tests/jit/values.bas
- **Type:** diagnostic
- **Severity:** low
- **What:** `load callee as cal from "callee.bas"` said `unexpected name,
  expecting end of line` at `from`. UNLEARN.md and COOKBOOK.md showed the
  alias only without a path (`load NAME as ALIAS`), so putting it before the
  path was the natural guess; the alias goes last.
- **Workaround:** resolved: the refusal says "the alias goes last: write
  `load NAME from "path" as ALIAS`", and both docs show the form with a file.
  `tests/run_alias.sh`'s diagnostic tier.

## 2026-11-26 — CC — while: building `gbasic --check` and the rules card (AI aids 3 and 4)
- **Type:** bug
- **Severity:** medium
- **What:** three defects, each found by a new aid. (1) A NOTE (2102, a library or local function sharing a builtin's name) under `--json-diagnostics` printed its plain `note: ...` line into the JSON stream, the defect warnings had until run_absence found it, one severity along; `--check`'s whole output is that stream. (2) Every parse refusal made from a grammar action leaked what the rule had read: bison's YYERROR pops the rule's symbols without their `%destructor`, so `x:int = 5`, `next j` closing an `i` loop and 14 others lost their names and expressions (16 of 31 refusals, measured under valgrind; gbasic-lsp parses per keystroke). (3) QBasic's print separators said nothing useful: `print a; b` gave "unexpected token" and `print a, b` / `print(a, b)` "unexpected `,`".
- **Workaround:** resolved: (1) `gb_report_note`, notes reach the sink as warnings do (run_check's reports tier); (2) GB_REFUSE in src/parser.y sets yylen to 0 so error recovery destroys them (tests/refusals, run_parse_exit's valgrind tier); (3) both now say "`print` takes one expression" with `print a + " " + b` (run_qbasic_diagnostics).

## 2026-11-26 — CC — while: building shapes increment 2 (a shape as a lock)
- **Type:** bug
- **Severity:** low
- **What:** a shape could not be typed at the prompt. `shape s` followed by its fields gave "a shape's body holds fields ... and this line is neither" at the line after the last one typed. Increment 1's message for a bad line in a shape's body replaced every bison message there, "unexpected end of file" included, and that phrase is how the prompt knows to ask for another line. Also found: source_outline reported a shape as an unnamed `statement` (Studio found it: its hoist reads the outline's kinds), and a shape's method had no position (0:0).
- **Workaround:** resolved: the end of input is left to bison's own message, so the prompt continues (run_shapes' locks tier types a shape, then locks to it on a later line). source_outline emits `shape` with its name and its methods as `function` children, and the shape body's method now carries its span (run_outline mode `shape`).

## 2026-11-26 — CC — while: building shapes increment 3 (csv, json_schema)
- **Type:** bug
- **Severity:** medium
- **What:** three defects, found by checking what a shape's JSON Schema promises against what its locks accept. (1) `tools` published a parameter declared `type: "record"` as `"type": "record"`, which is no JSON Schema type (draft 2020-12 §6.1.1 names object), so a provider that validates schemas would refuse the whole tool; tools_test's oracle read the type back and so agreed with it. (2) A duration lock refused all text (`d:duration = "3 days"`: "only a duration converts to a duration"), though `{duration}"3 days"` has read it since abbbd3bb. The lock (c8836b07) predates the modifier and was never revisited, so a duration was the one kind a file or a JSON answer could not fill. (3) Year -1 prints as `-001` (`x:datetime = "0000-01-01T00:00:00+01:00"`); ISO 8601's expanded form is `-0001`. Not fixed here.
- **Workaround:** (1) resolved: param_schema writes `object` for a record, and tools_test checks every published type is a JSON Schema type (red on the old library). (2) resolved: the duration lock converts as `{duration}` does, text or whole seconds (run_typed_locks; the old refusal's test now pins text it cannot read). (3) open.

## 2026-11-26 — CC — while: building shapes increment 4 (field positions, measured)
- **Type:** bug
- **Severity:** low
- **What:** a shape's method could not be called on anything but a variable. `make().twice()` and `(new pair).twice()` said "unknown method: twice", though `x = make()` then `x.twice()` worked, and a method held as a plain record's field worked on any expression. Increment 1 taught call_method_target (a named receiver) about shapes and not handle_method_call's path for a receiver that is an expression. Also measured, not a defect but a cost: every assignment built and freed its watch path (`"r.h"`, a malloc and a snprintf) before asking whether any watch existed, and a field write searched for its field by name three times, four on a shaped record.
- **Workaround:** resolved: the expression path finds a shape's method as the named one does (run_shapes' sites tier calls one on `(new pair)`; red without the fix). The watch path is built only when a watch exists or is being delivered, and a write finds its field once, from the site's cached slot (the sites and cost tiers).

## 2026-11-26 — CC — while: building shapes increment 5 (frames typed by a shape)
- **Type:** missing-feature, bug
- **Severity:** medium
- **What:** (1) a library handed a shape as a value could not convert into it. A lock's name is read when the program is parsed (`x:invoice = e`), so `function to_rows(df, shape)` had no way to write `r:shape = row`, and nothing answered whether a record was shaped or which shape it had; frame.bas would have had to copy the lock's rules field by field and could not even name the shape in a warning. (2) frame's `fill_missing`, `drop_missing`, `coerce`, `dtypes` and `show` looked only for `unknown`, so a frame holding `nothing` (from a shape, JSON or a database) kept incomplete rows in `drop_missing`, had the text "nothing" written by `coerce(df, c, "string")`, and printed "nothing" in `show` (`sort_by` was fixed for this in 0.6.0, its siblings were not). Also met, not a defect: an `error {...}` raised inside a frame armed with `on error goto next` is caught by that same frame, so a catch-and-reraise helper needs `on error goto <label>`, which disarms when it fires (reference "Raising").
- **Workaround:** resolved: (1) `r:s = row`, a lock naming a variable of its own body that holds a shape (a builtin `convert(record, shape)` was built first; Matthew preferred the lock form and it was removed before release; run_shapes' varlock tier); (2) the five verbs take both absences (`_absent`), each held by frames.bas's golden (red with `is_unknown` alone).

## 2026-11-27 — CC — while: vectors increment 1 (docs/vectors_design.md)
- **Type:** missing-feature (fixed here), bug (build, fixed here), language-surprise
- **Severity:** medium
- **What:** (1) A lock's argument could be a name only (`money(USD)`), so the
  natural spelling of an embedding's type, `e:vector(1536)`, was a syntax
  error. Found by building the shape field `embedding:vector(1536)`, which is
  why the AI-engineering increments come before the 1.0 freeze.
  (2) `src/modules/vector.c`, #included by eval.c, was missing from eval.o's
  rule in the Makefile, so changing it alone rebuilt nothing: two
  perturbations of it ran against the unperturbed binary and read as green.
  `tests/run_make_deps.sh` checked only headers, not included `.c` files.
  (3) `join(["a", 1.5], " ")` refuses ("join array elements must be
  strings"): an oracle printing numbers needs `string()` around each. Known
  and documented; noted again because "robust by default" would argue `join`
  take a number's printed text, as `+` does.
- **Workaround:** (1) resolved: `type_lock: IDENT LPAREN NUMBER RPAREN`, zero
  conflicts, only `vector` takes a number. (2) resolved: the rule lists it, and
  make_deps_check.py now reports an included `.c` its rule leaves out, with a
  control. (3) `string()` each element; not changed here.

## 2026-11-27 — CC — while: vectors increment 2 (docs/gsql_vector_design.md)
- **Type:** bug (fixed here), test-tool surprise
- **Severity:** high
- **What:** (1) A frame under `on error goto next` that caught an error and
  had not yet checked it lost that error to any callee that caught one of its
  own: there is one current error, and the callee's replaced it. A check in
  the frame (`if error then`, `e = error`), the re-raise when the function
  returned unchecked, and the report at the program's end all named the
  CALLEE's error, which had been handled, at the callee's line. Found when
  tests/gsql_vector/sql.bas read only `error.message` after a refused
  `gsql.expect` at its top level, then called a helper that caught a refusal
  of its own: the program failed naming the helper's refusal, which its
  check had passed. Reproduced in 14 lines with no G-SQL (an index error at
  the top level, a division by zero caught in a function).
  (2) Python 3.12 made `sum()` over floats compensated (Neumaier), so the
  "left-to-right" control in tests/vectors/oracle.py (increment 1) and the
  new G-SQL oracle was no plain order: at 3 dimensions, where the specified
  order IS left to right, it still differed on 22 answers.
- **Workaround:** resolved: (1) a frame keeps its own copy of the error it
  absorbed (`ErrorFrame.held`), put back where it is checked, where it is
  raised again at the frame's end, after a call returns into it, and before the
  program's end report; tests/error_model/held_error.bas and the end-of-report
  check in run_error_model.sh (each wrong on the build before). (2) both
  oracles sum with an explicit loop (`ltr`); at 3 dimensions the control now
  counts 0, as it must.

## 2026-11-27 — CC — while: `db["name"]`, a table named by a value (docs/gsql_paths_design.md)
- **Type:** language-surprise
- **Severity:** high
- **What:** A parameter holding a function value is NOT what a call of its
  name reaches when the program also defines a function of that name. Met
  writing a probe whose helper took `f` and called `f()` while the same file
  had a test case named `f`: all eight cases printed case `f`'s answer.
  ```basic
  function f()
      return "global f"
  end function
  function a()
      return "a"
  end function
  function call_it(f)
      return f()
  end function
  print call_it(a)    ' global f
  ```
  The precedence (builtin, then user function, then function-valued variable)
  is documented (reference.md, UNLEARN.md), and the BUILTIN form of this trap
  has warned at the call site since 2026-08-28. The user-function form says
  nothing: a plausible answer from the wrong function. A parameter is the
  nearest binding there is, which makes it the worst place for this.
- **Workaround:** renamed the parameter. RESOLVED the same day (Matthew:
  "let the variable win"): a variable holding a function value wins a call of
  its name over a builtin and a function alike (call_value_first in
  src/eval.c, the interpreter and the compiled code), and the builtin form's
  warning went with the order it warned about.

## 2026-11-28 — CC — while: the analytics benchmark (docs/ai_engineering_gaps.md, columnar analytics)
- **Type:** doc-gap (three), and one language question
- **Severity:** medium
- **What:** (1) `gbasic --doc csv.records` answers "no entry" (`--doc records`:
  "did you mean: record"), though START-HERE tells an agent to ask `--doc`
  first. The entry is in reference.md as a `####` heading ("Reading a delimited
  file — `for each item, at in csv.records(f)`"), which src/docindex_gen.c does
  not index; csv.parse, csv.line and csv.write sit in its bullets the same way.
  (2) `gbasic --doc sort` prints one line, "`reverse(array)` / `unique(array)` /
  `sort(array [, options])`", and none of `by:` / `descending:`, which live in
  reference.md's own "Sorting records" heading: the options a sort of records
  needs. (3) docs/statistics_design.md §4, whose frame verbs it says have
  shipped, shows `frame.filter(df, function(row) return row.age >= 40 end
  function)` and `frame.join(left, right, on: "id")`; gBASIC has no inline
  function and no named argument, so both are syntax errors ("unexpected
  `function`", "unexpected `on`"). The working forms are a named function passed
  as a value and `frame.join(left, right, "id")`. run_doc_examples does not read
  that page. (4) `join(db.query(q).id, " ")` raises "join array elements must
  be strings", where `"a" + 1` makes text; Python refuses it too, but
  "robust by default" may say `join` should take a number.
- **Workaround:** read reference.md for (1) and (2); named functions and the
  third argument for (3); a loop of `string()` for (4). OPEN: (1)-(3) are fixes
  to make, and were made the same day: (1) and (2) by indexing headings in
  src/docindex_gen.c, (3) in the page. (4) RESOLVED the same day (Matthew: option b): `join` converts a
  simple value as `string()` does and still refuses an absence or a record
  (examples/join_convert_test.bas).

## 2026-11-28 — CC — while: the packed column, increment 1 (columnar_analytics_design §8)
- **Type:** language-surprise (documented), doc-gap
- **Severity:** high (an oracle that tested nothing)
- **What:** A random generator written as
  `function next_int(st, n)` / `st.s = mod(...)` / `return mod(st.s, n)`
  returned the same number on every call, because a record passed as an
  argument is a COPY (reference.md, First-Class Functions, says so plainly).
  Every array the column oracle made was all `unknown`, and the oracle
  reported 2400 checks agreeing. Two things let it through: warning 2125 (a
  field write to a parameter nothing reads) is silent when the function reads
  the field after writing it, which is exactly this shape; and the rules card's
  rule 14 says "change a field of a shared record", which reads as "a record
  you were passed".
- **Workaround:** the state carried by value (`a_number(s)` answers `{ v, s }`),
  and the oracle prints a census of the kinds it made, so a stuck generator is
  seen. OPEN: rule 14's wording; and whether 2125 should also cover a written
  parameter field that is read only before the function returns.

## 2026-11-29 — CC — while: money and datetime columns (columnar §8.5, increment 4)
- **Type:** bug
- **Severity:** medium
- **What:** `contains([{USD}1], "x")` raised "money comparison requires money
  values", and so did `find`, `unique` and `remove_value` over any array
  mixing money or a datetime with another kind (`contains([true], {USD}1)`,
  `unique([{USD}1, "x"])`), while `[{USD}1] = ["x"]` answered false. The routes
  answer "same value" for a number against text themselves and asked the
  operator for every other pair, and the operator refuses money or a datetime
  against another kind. Met in the column model test, whose
  `contains(answers, "REFUSED")` over an array of money raised.
- **Workaround:** none needed: RESOLVED the same day, the routes answer false
  for money or a datetime against another kind (values_equal); the operator
  still refuses `{USD}1 = "x"`. run_same_value's semantics tier holds both.

## 2026-11-29 — CC — while: G-SQL answering columns (columnar §8.5, increment 4)
- **Type:** language-surprise (undocumented), doc-gap
- **Severity:** medium (a check that passed on a broken build)
- **What:** `serialize(column([1, 2])) = serialize([1, 2])` is true: a column
  is serialized as the array it reads as (src/eval.c, "increment 1 has no tag
  of its own"), so a column sent to an actor, stored in G-SQL or written by
  `persist` comes back an array, and two answers compared by serialize's bytes
  cannot tell a column from its array. The model test for
  `gsql.query(..., { columns: true })` compared fields that way, and a
  perturbation turning every column into its array stayed green.
  docs/columnar_analytics_design.md §8.5 item 1 listed "serialize v3 (a tag of
  its own)" as built; the reference's Columns section says it rightly ("comes
  back as the array it reads as"), which the test's author had not read.
- **Workaround:** compare `type()` as well as the bytes (the frames tier does
  now, and the perturbation is caught: 380 differences). RESOLVED the same day
  (Matthew: keep it): a column travels as its array; the design doc now says
  so, and a tag can be added later without breaking a reader.

## 2026-11-29 — CC — while: the G-SQL shell (`gbasic --gsql`)
- **Type:** language-surprise (undocumented)
- **Severity:** low
- **What:** `db.dump(temp_file(), { schema_only: true })` raises "gsql.dump
  expects the file as text, not file": `temp_file()` answers a `file` value,
  and dump takes only a path as text, where the whole-file verbs (`read`,
  `write`, `copy`, ...) take either (run_file_path_string). backup and restore
  likely share it.
- **Workaround:** `db.dump(string(f), ...)`. RESOLVED the same day (Matthew:
  "reducing work and cognitive burden for programmer is good"): dump and
  restore take a file value, backup a directory value, where the path is
  (src/modules/gsql.c gsql_location_arg; run_gsql_module's dump and backup
  tiers, each beside the text path).
- **Type:** bug (a second entry, the same session)
- **Severity:** medium
- **What:** a statement led by a comment, `exec(db, "-- note\ninsert ...")`,
  answered `{ command: "SQL", rows_affected: nothing }` in sqlite, pg, odbc and
  gsql alike: the shared sql_command_name read the first word after white
  space only, and only INSERT, UPDATE, DELETE and REPLACE count rows. Met as
  the G-SQL shell printing `SQL` for a script's first `create table`.
- **Workaround:** none needed: RESOLVED the same day, the command is read past
  `--` and block comments (src/eval.c sql_command_name). Held by
  tests/sqlite_integration (run_sqlite) and run_gsql_module's semantics tier.

## 2026-11-29 — CC — while: the SOAP client, increment 1
- **Type:** doc-gap (a documented form that does not run)
- **Severity:** medium (the XML section's own first example raises)
- **What:** reference.md's XML Module section documents the navigation as
  `node.find(path)` (`xml.find`), `node.attr(name)`, `node.text()`, and its
  first example is `print(doc.attr("id"))` / `print(xml.text(doc.find("item")))`.
  Run, it raises "undefined function: doc.attr -- 'doc' does not define
  'attr'": a parsed node is a plain record (`name`, `qname`, `ns`, `attrs`,
  `children`), not a handle, so h.verb() = module.verb(h) does not reach it.
  run_doc_examples runs reference.md in parse mode only, so nothing caught it.
- **Workaround:** `xml.find(doc, "item")`, `xml.attr(doc, "id")`,
  `xml.text(node)`. RESOLVED the same day (Matthew: make the node answer
  them): a record the xml module made is marked in its header, and takes the
  xml verbs as methods; one built by hand with the same fields does not
  (run_handle_methods tier nodes). Building it found two more: a method on a
  receiver that starts at a value (`doc.find_all("i")[1].text()`) was refused
  as "invalid assignment target", now evaluated; and a method on a missed
  find said only "value of kind 'unknown' is not method-callable", now how
  to check it. Still open: reference.md's blocks are only parsed, never run
  (to be counted before anything changes).

## 2026-11-29 — CC — while: running reference.md's blocks (they are only parsed)
- **Type:** bug (a message naming the wrong cause)
- **Severity:** medium
- **What:** `chart.spec("line", f)` with no `load chart` raised "undefined
  function: chart.spec -- 'chart' does not define 'spec'", the same words as a
  loaded library that lacks the function, and chart does define it. Met in
  reference.md's gpdf and chart blocks, which leave their `load` to the
  prose. A reader told a library lacks a function goes looking for another.
- **Workaround:** none needed: RESOLVED the same day. A qualifier loaded
  nowhere, held by no variable and not `this` says "no library called
  `chart` is loaded; if it is one, write `load chart` first"
  (run_negative: negative_library_not_loaded, beside
  negative_library_lacks_function keeping the old words).


## 2026-11-30 — CC — while: tests/qt_notebook/tone_test.bas (a table block's row names)
- **Type:** surprise (a fumble with a bare message)
- **Severity:** low
- **What:** wrote `one_block("q").row_names[0:3]` for the first three names,
  Python's slice. gBASIC has none, and the parser says only
  "unexpected `:`, expecting `]` or `,`", which names no way forward.
  `slice(array, at, count)` exists (0-based, as byte_slice), and an AI
  writer reaching for `[a:b]` is the ordinary case.
- **Workaround:** `slice(one_block("q").row_names, 0, 3)`.
- **Suggestion:** at a `:` inside an index's brackets, say "gBASIC has no
  `[a:b]`; write `slice(xs, a, count)`" (and a `fix` for --check where the
  bounds are literals: count = b - a). Not built; for Matthew's order.
- **Status:** FIXED 2026-12-01 (Matthew: a sentence and a fix, no slicing
  syntax). A `:` in an index's brackets says "`[start:end]` is not gBASIC: a
  part of a list is slice(list, start, count) and of text mid(text, start,
  count), both counting from 0", and where the list is a name or a chain of
  fields and each bound a name, a number or left out, names the rewrite and
  `--check` carries it as `fix` (`xs[a:b]` slice(xs, a, b - a), `xs[:b]`
  slice(xs, 0, b), `xs[a:]` slice(xs, a, count(xs) - a)). This entry's own
  call chain gets the sentence alone. run_json_diagnostics runs each fix.

## 2026-11-30 — CC — while: SOAP increment 2's types (stdlib/soap.bas)
- **Type:** surprise (a message naming the wrong cause)
- **Severity:** medium
- **What:** `{datetime}"2027-01-02T03:04:05.250Z"` (and `{time}"03:04:05.5"`)
  raises "datetime modifier expects an ISO-like date-time string". It IS
  ISO 8601; what is refused is the fraction of a second, since gBASIC's time
  stops at seconds on purpose. Every .NET service writes seven fraction
  digits, so this is the ordinary input from outside. `{date}"2027-01-02Z"`
  (XML Schema's date with a zone) is refused with the same kind of words.
- **Workaround:** soap.bas cuts the fraction (and a date's zone) itself
  before converting, and says once that it did.
- **Suggestion:** the message names the fraction ("gBASIC's times stop at
  whole seconds; this one has .250") and the way to drop it.
- **Status:** FIXED 2026-12-01 (Matthew: accept, drop, warn). `{datetime}`
  and `{time}` read a fraction of a second, drop it towards zero, and warn
  once a site (2123); tests/run_time_text.sh, against Python's datetime.
  `{date}"2027-01-02Z"` is still refused.

## 2026-11-30 — CC — while: SOAP increment 2's types (stdlib/soap.bas)
- **Type:** gap
- **Severity:** low
- **What:** there is no way to read an ISO 8601 duration (`P1DT2H`,
  `PT90M`, `-PT5S`): `{duration}` reads only gBASIC's own words ("1 day 2
  hours"), and XML Schema, JSON APIs and iCalendar all write ISO's.
- **Workaround:** soap.bas converts `PnYnMnDTnHnMnS` to the words and back.
- **Suggestion:** `{duration}` also reads ISO 8601's form, which cannot be
  mistaken for the words (it starts with P or -P).
- **Status:** FIXED 2026-12-01 (Matthew: yes). `{duration}` reads
  `[-]PnYnMnWnDTnHnMnS` beside the words, field for field; tests/
  run_time_text.sh holds 3000 against isodate. soap.bas's own conversion
  still stands; it can move to `{duration}` when SOAP is next touched.

## 2026-11-30 — CC — while: OpenAPI increment 1 (stdlib/web.bas, typed handlers)
- **Type:** surprise (a silent loss of the error)
- **Severity:** medium
- **What:** inside `if error then ... end if`, `error error` (re-raise what
  was caught) parses and runs, and raises "explicit error" at its own line:
  the message, the source and the trace of what was caught are gone. The
  reference's re-raise is `e = error` then `error e`, which keeps all three.
- **Workaround:** `e = error` / `if e then` / `error e`.
- **Suggestion:** `error error` re-raises what was caught, as `error e`
  would; or it is refused at parse time naming `e = error` then `error e`.
- **Status:** FIXED 2026-12-01 (Matthew: re-raise it). The bare word is the
  error itself in an `error` statement: what this frame caught (goto next,
  a label's handler, `try`), claimed or not, with its code, details, trace
  and place; in a frame that caught nothing it is refused by name
  (tests/error_model/bare_reraise.bas).

## 2026-12-01 — CC — while: OpenAPI increment 1, §7 (web.bas printing a raise's trace)
- **Type:** surprise (a location that does not exist)
- **Severity:** medium
- **What:** a trace frame pairs the frame function's OWN file with the line
  and column of the place it was CALLED from. Called from another file, the
  pair names a place that is not there: a function in main.bas called by a
  library prints `in boom  main.bas:5:9`, where 5:9 is the call in lib.bas; a
  server handler called by web.bas printed `errors.bas:529:13` for a file of
  110 lines. Within one file the two agree, which is why it went unseen.
- **Workaround:** none in web.bas; the line is printed as the trace gives it.
- **Suggestion:** each frame names where it IS (its own file, its current
  line), or the call site with the CALLER's file, but not one of each.
- **Status 2026-12-02: RESOLVED** the first way, which is what the
  reference's own example had always shown: each frame at its own place, and
  a last frame for the program (`main`, or `(top level)`) where it made the
  outermost call, printed only beneath another frame so a library's refusal
  stays one line. Seven goldens moved, each read; tests/error_model/trace.bas
  now asserts every frame's line.

## 2026-12-02 — CC — while: writing ui cookbook recipe 27 (a window that tests itself)
- **Type:** language-surprise (a diagnostic nineteen lines from its cause)
- **Severity:** medium
- **What:** `memo draft` in a window, a part written with a name and no
  parentheses, is the grammar's NAMED CONTAINER (`tabs book`), so its body
  took the lines after it and the `end` lines closed the wrong blocks. The
  error came at the `function` after `end window`, nineteen lines on: "unexpected
  `function` ... 'function' is a reserved word and cannot be used as a name",
  naming nothing on the line at fault. The mirror image of `column()` (a
  container written as a part), which already had its own sentence.
- **Workaround:** resolved the same day: the lexer wrapper remembers a window
  line that is exactly a part's word and a name, and a syntax error after it
  names that line, `a memo is a part, written memo draft()`, with the fix
  (insert `()`) certain. run_json_diagnostics' fix tier holds two cases, each
  fixed from the printed numbers and run.

## 2026-12-05 — CC — while: adding llm.answer (§5.2 question 34)
- **Type:** language-surprise (a callback silently ran the wrong function)
- **Severity:** high
- **What:** a root program's function value, passed into a library and called
  there, ran the LIBRARY's function of the same name when it had one. A value
  names its library, and a root function has none, so it was resolved by the
  rule for an unqualified call -- the running library's own function first.
  `lib.call_it(hello)` printed `lib's hello`. Found because llm.bas gained
  `answer` and tests/llm_cost_test.bas passes a transport function named
  `answer`: llm called itself instead, and the run raised from inside llm.
  Any callback (a transport, a sort key, a handler) sharing a name with a
  function of the library it was handed to was affected, silently.
- **Workaround:** none needed: fixed the same day (`function_value_resolve`
  in src/eval.c: a value with no library is the root's, the old rule only if
  the root has none), at every site that resolves a function value or a
  stored handler name. Held by tests/run_library_scope.sh's owner tier, both
  lanes, beside the controls (a library's value passed out stays its own; a
  name the library lacks reaches the root).

## 2026-12-06 — CC — while: moving gBASIC Studio onto the 1.0 renames (compatibility_1_0.md §5.2)
- **Type:** doc-gap
- **Severity:** low
- **What:** `gbasic --check` over Studio's entry points reported 14 sites of the ~90 the 1.0 sweep broke: the builtin renames (`epoch()`, `file_mtime`, `remove_dir`, `remove_tree`), each with its "is now" sentence. It could not see the rest, by its stated design (native module verbs are left alone): the five `ui.` event verbs and the four caret/selection verbs (63 calls), `timer.cancel` (4), `mcp.disconnect` (1), `process.run`/`process.poll`'s `.success` (5) and pg's `user:` key (1). Every one of those is refused at RUN time naming the new name, so they are found one at a time by running the window, or all at once by grepping the ledger's list -- which the ledger's own "Studio changes 18 event calls and 59 caret/selection calls" had already counted.
- **Workaround:** `--check` first for the builtins, then a grep per name in the §5.2 ledger and CHANGELOG. Would a `--check` that read a module verb call (`timer.cancel(`, `ui.caret(`) against the renamed-verb tables the run already consults (ui's refusals, timer's, mcp's) close the gap? The record-field renames (`.success`) are not a static question and are fine as they are.
- **Status 2026-12-06: RESOLVED** the way asked. `--check` reports `ui.`'s five event verbs and four caret/selection verbs and `timer.cancel` from one table the run raises from too (`renamed_verb_message` in src/eval.c), and a library's renamed function (`mcp.disconnect`, `mail.headers_named`) from the stub itself: a body that is only `error "... (renamed before 1.0)"`, so the words are the run's under any alias. Still left to the run: a value's method (`win.caret(part)`, whose kind is not known before it runs), the record fields (`.success`) and option keys (pg's `user:`, ldap's `ca_file:`). Held by run_check's calls and agree tiers, with the new names and a non-rename stub as controls.

## 2026-12-07 — CC — while: Studio's "Where was I?" against an API key whose account could not pay
- **Type:** missing-feature
- **Severity:** medium
- **What:** `llm`'s `_send` raises `llm: request failed (HTTP 400) after 0 retries` and drops the response body, which held the provider's own reason (`{"type":"error","error":{"type":"invalid_request_error","message":"Your credit balance is too low"}}`). A caller cannot tell a bad request from an unpayable account from a refused key without guessing; uncaught in a ui handler, it also ended the program.
- **Workaround:** Studio catches the raise (`on error goto next`) and says the likeliest reason for a 400/401 in its own words. Asked in gbasic-studio/docs/gbasic_asks.md: the provider's message (and status) in the error, e.g. `error.details.status` / `error.details.message`. Not added to the open ledger above, which is machine-checked; for the gBASIC session to file.
- **Status 2026-12-08: RESOLVED** as asked. A refused request's raise (from `chat` and its callers after the retry budget, and from `llm.answer`) ends with what the provider said -- `llm: request failed (HTTP 400) after 0 retries: Your credit balance is too low` -- and `error.details` holds `status`, `reason` (Anthropic's and OpenAI's `error.message`, Ollama's `error`, else the body's start), `kind` (`error.type`) and `body`. Uncaught in a handler it still ends the program, as any raise does; now with the reason. Held by run_llm_transcript's split tier (Anthropic's, OpenAI's and Ollama's shapes, a body not JSON, both paths).

## 2026-12-07 — CC — while: showing gBASIC Studio's Assistant transcript as rendered Markdown
- **Type:** missing-feature
- **Severity:** low
- **What:** `ui.write` to a `markdown` part puts the view back at the top, so a reply streaming in (many writes a second) cannot be read while it arrives. Putting the view back with `ui.scroll_to` right after the write is not enough for a long document: Qt lays it out a piece at a time and estimates the rest, so the range moves by itself for a few ticks and clamps the view (measured in Studio's window tier: a view left at the end read 332 of a range of 391 on the next tick), and "scroll to the end" straight after a write stops short. `ui.append`, which keeps the view, takes a `memo` or `source` only.
- **Workaround:** Studio keeps "follow the end" as its own decision and re-applies it on every timer tick; a view that moved while the range stayed put is taken as the person scrolling. Asked in gbasic-studio/docs/gbasic_asks.md: a write that keeps the view as `append` does, or `append` for a markdown part. Not added to the open ledger above, which is machine-checked; for the gBASIC session to file.
- **Status 2026-12-08: RESOLVED** both ways it was asked. `win.append(part, text)` takes a `markdown` part: what was written plus what is added, rendered again, the view kept as a memo's is (following the end, or staying where a person put it). And a markdown part's scroll range is right as soon as its text is set, by append or by write: Qt's was an estimate put right only when its layout timer fired a tick later (300 paragraphs: 40890, then 34012), so `markdown_settle` sets it from the height laid out. Studio's re-applying on every tick should no longer be needed. Held by run_ui_append's [C] markdown tier (the end read at once held to the end five ticks on, after an append and after a write; red without the range fix).
- **Status 2026-12-08 evening: REOPENED and fixed again.** In Studio's own window the range still grew after an append (a view put at the end at 73 read 193 next time; a transcript appended at the end read 349 of 1706): the Assistant is a markdown part on a tab of the main window's notebook, appended to while not showing, so setting the range once at the append was not enough. Following the end is now a state the part keeps from `ui.append` on: each change of range puts a following view back at the end, and a move Qt makes itself (a QTextEdit shown on its tab put its view back near its cursor, at 4 of 9444, with no change of range) is undone, until a person's move (Qt's actionTriggered) or `scroll_to` takes it away from the end; a whole write ends it. The terminal backend had the same gap (a hidden part has no height to follow with) and keeps the same state. Held by run_ui_append's [C] follow tier on every backend.

## 2026-12-08 — CC — while: fixing Studio's markdown append (the entry above)
- **Type:** bug
- **Severity:** low
- **What:** A `memo` whose lines WRAP has a vertical scroll range that is an estimate after a write or `ui.append`, and it moves over the next ticks: Qt's QPlainTextEdit counts a block not yet laid out as one line and lays blocks out as they come into view. 300 wrapped paragraphs appended to 300 read an end of 1225 at once, 1197 a tick later and 1205 the tick after; a view `append` left "at the end" is then not at it. run_ui_append's memo fixture never saw it, its lines being short (a `source` does not wrap, so it cannot have it). Found running the markdown tier in the pass that withholds every group, where a markdown part is a memo stand-in.
- **Workaround:** none in gBASIC yet; the markdown tier asks for the notebook group. Laying every block out (`QPlainTextDocumentLayout::ensureBlockLayout`) and re-running the range adjustment (turning `centerOnScroll` over and back) read 2391, so the blocks were laid out at some other width; the layout's own `textWidth()` is private. Next: find the width QPlainTextEdit lays out at, or set the range from the laid-out line count as markdown_settle does from the height.
- **Status 2026-12-08 afternoon: NARROWED, still open, low.** Most of the movement above was the probe's window still taking its width after its first write (the viewport was 254 px at the append, each 92-character paragraph three lines; a tick later the window was wider). Appended in a window that had settled, the view that was at the end STAYS at the end at every tick: `ui.append`'s following works. What is left is the range read straight after the append, an estimate (1219, then 1225 a tick later, about 0.5% short), so a program comparing `ui.scrolled` against the end at once can be off by a few lines. Laying blocks out from outside (`ensureBlockLayout`, then `centerOnScroll` over and back) counted 2391 in that same settled window and kept it, where Qt's own layout gave 1225: it lays out at a width other than the one Qt paints at, which was not found. Not kept.

## 2026-12-17 — CC — while: writing a probe to count which of two TLS refusals a race produces
- **Type:** language-surprise
- **Severity:** medium
- **What:** A one-line `if ... then <statement>` as the LAST statement of a block takes the `else` on the next line as its own, and the enclosing `if` is then left open — so the error is reported wherever the file finally runs out, not where the mistake is. The grammar is deliberate (`if_inline_tail` admits `ELSE` after a NEWLINE, and `%prec IF_WITHOUT_ELSE` picks the innermost `if`, as C does), and `if c then a else b` on ONE line is refused outright, so the only place an inline `if`'s `else` can go is the next line — which is also the only place an enclosing block's `else` can go. Indentation is the reader's cue and the parser cannot see it.

  ```
  if 1 = 1 then
      n = n + 1
      if contains("a", "a") then n = n + 1
  else                      ' meant for the OUTER if; taken by the inner one
      n = n + 2
  end if                    ' closes the INNER if
  print n
  end program               ' syntax error at `program`, 5 lines past the cause
  ```

  Measured the same day: not last in the block, fine; last in a `while` body with no `else` anywhere, fine. It is specifically an inline `if` immediately followed by `else`.
- **Workaround:** write the inner one as a block (`if c then` / `end if`). Cost me one failed parse and a bisection to find; the diagnostic said `unexpected \`program\`` at the end of the file.
- **Not proposed as a grammar change.** The resolution is the standard one and the grammar freezes at 1.0; what is worth having is a DIAGNOSTIC — an inline `if` whose `else` is taken while an enclosing `if` is still open is almost always this mistake, and the parser knows both facts at that moment. Filed rather than built: it is a judgement about public diagnostics on the eve of a release, and the workaround is one line.

## 2026-12-25 — CC — while: fixing RC3 finding 16 (a built program's worker pool)
- **Type:** missing-feature
- **Severity:** low
- **What:** A program cannot flush its own standard output, so it cannot make sure
  a line it printed has actually left the process. `web.serve`'s supervisor prints
  `PORT <n>` as the only way a caller can learn the port a `port: 0` declaration
  bound, and then blocks serving — so under a **built** executable with stdout
  redirected (a pipe or a file, which is how anything reads that line) the
  announcement sits in a block buffer for as long as the service runs. The
  interpreter has `--line-buffered` and a built program reads
  `GBASIC_LINE_BUFFERED`, but both are the *launcher's* decision; the program
  itself has no verb. `print to error` is unbuffered, but the port belongs on
  stdout by the reference's own description.

  It cost a test: `tests/run_aot.sh`'s pool tier reads no `PORT` line and chooses
  the port from outside instead (`web.configure`), because the first draft waited
  for an announcement that was in a buffer — a tier that measured nothing and said
  `FAIL ... never announced a port` for a build that was serving correctly.
- **Workaround:** choose the port outside the program and pass it in, or have the
  launcher set `GBASIC_LINE_BUFFERED=1`. A `flush()` builtin, or line-buffering a
  `print` the runtime knows is an announcement, would both do; neither is proposed
  on the eve of a release.

## 2026-12-27 — CC — while: writing stdlib/identity_store_gsql.bas (G-Integrator 1.1, increment 2)
- **Type:** bug
- **Severity:** low
- **What:** warning 2101 ("the result of 'close' is discarded") fires on a
  HANDLE METHOD call inside a library that happens to define a function of the
  same name — and the call it fires on is not the one it names. In a library
  declaring `function close(store)`, the body's `store.close()` reaches the
  G-SQL connection's own `close` verb, correctly: a probe printed the library's
  own line exactly once, so there is no recursion and the dispatch is right.
  But the unused-result warning is attributed as though the library's function
  had been called and its result dropped. The same `db.close()` in a program is
  silent, and so is the same call in a library that does not define `close`, so
  the trigger is the name collision alone.

  ```basic
  library shadow
      load gsql
      function close( store )
          store.close()      ' reaches the HANDLE's close; warns 2101 anyway
          return nothing
      end function
  end library
  ```

  It is a false positive in the warning's name resolution rather than a wrong
  call, which is why the severity is low — but it is the kind that teaches a
  reader to distrust 2101, and 2101 is load-bearing in a language where a
  function that updates a value returns a copy.
- **Workaround:** call the module verb by its qualified name — `gsql.close(store)`
  — which cannot be mistaken for the library's own function. Driver verbs that
  shadow a handle verb's name are written that way throughout.

## 2026-12-27 — CC — while: giving G-Integrator's refusals named codes (§6 rule 7)
- **Type:** bug
- **Severity:** medium
- **What:** a **text** `code` on a structured raise is silently dropped. It
  does not become `error.code`, and — unlike every other field — it does not
  land in `error.details` either, so it is gone with no diagnostic. A numeric
  one is honored, and `source`, which sits beside it in the same sentence of
  `docs/reference.md` ("`code` and `source` are honored if present"), accepts
  text happily. Measured side by side:

  ```basic
  error { message: "m", code: 1234, source: "identity" }
  '   -> error.code = 1234,  error.details = {}
  error { message: "m", code: "NO_SUCH_CLAIM", source: "identity" }
  '   -> error.code = 2000,  error.details = {},  error.source = "identity"
  ```

  It matters because the tree's own convention for a NAMED code is
  `error.details.code` — G-SQL raises that way and `docs/reference.md`
  documents it — but G-SQL is native C and sets `details` directly. A gBASIC
  library cannot put a `code` field into `details` at all, because the name is
  intercepted on the way in and then discarded. So the one spelling a caller
  would expect is the one spelling a library cannot produce, and the author
  gets no warning that the field they wrote has vanished.

  The reference's sentence is also what makes it invisible: it says `code` is
  honored, not that it is honored *when it is a number*.
- **Workaround:** G-Integrator's refusals carry their named code as
  `error.details.failure` and say so in docs/identity_1_1_design.md §6, since
  `details.code` is unreachable from gBASIC. A fix would be either to put a
  non-numeric `code` into `details` with the rest, or to refuse it at the raise
  — refusing is the gBASIC answer, since a silently dropped field is the
  failure mode the language goes out of its way to prevent elsewhere.

## 2026-12-27 — CC — while: writing `identity.authority()`'s no-argument form (G-Integrator 1.1, §9a)
- **Type:** limitation
- **Severity:** low
- **What:** a record literal cannot be a default parameter value, so a verb
  whose one argument is an options record cannot default to the empty one:

  ```basic
  function authority( options = {} )     ' syntax error: unexpected `{`
  ```

  `docs/reference.md` says defaults are literal values, and `{}` reads as one —
  it is the empty record, with nothing in it to evaluate and nothing a hoist
  could run. An empty array `[]` is in the same position. The refusal is at
  parse time and clear, so nothing is silent here; what it costs is the
  spelling an options-record API wants most, since `f()` and `f({ a: 1 })` are
  the two calls such a verb exists to take.
- **Workaround:** `function authority( options = "" )`, with the empty text
  turned into the empty record in the body and anything else that is not a
  record still refused by name. It works, but it puts a text in the signature
  of a verb that takes a record, which is the opposite of what the typed-lock
  work was for. A fix would be to admit `{}` and `[]` — the two literals with no
  contents — as defaults, which runs no user code and so does not reopen the
  reason the rule is there.

## 2026-12-29 — CC — while: sealing TOTP secrets at rest (G-Integrator 1.1, increment 3 step 3, §22)
- **Type:** missing-feature
- **Severity:** medium
- **What:** a key provider's whole protection is the file's permissions, and
  gBASIC cannot ask what they are in the terms the platform keeps them in. On
  POSIX `permissions(f).mode` is the real mode and the check works. On Windows
  it is **synthesised from one attribute** — `0666`, or `0444` when the
  read-only flag is set — so a mode check refuses every correctly protected key
  file, and `chmod` expresses only the owner write bit there and warns (2114)
  saying so, which would be a warning per key write about something the
  platform cannot do.

  The mechanism is not missing — `temp_file` creates with a protected
  owner-only DACL (`src/platform_win32.c`, `owner_only_attributes`, added
  2026-10-17 after a shared `%TEMP%` left a secret readable by INTERACTIVE,
  SERVICE and BATCH while `permissions` reported `0666`) and `atomic_replace`
  re-links that same file — so a key file written that way IS owner-only on
  Windows. **The question is missing.** Nothing in the API reads an ACL back.
- **Workaround:** `identity_keys_local.protection(handle)` answers which
  mechanism is in force (`mode` or `dacl`) and **whether it checked it**, and
  the mode is set and re-checked only where a mode is the control. The suite
  verifies the DACL independently with PowerShell `Get-Acl`
  (`tests/identity/key_acl.ps1`), which is the suite's dependency and never the
  library's. What is left uncovered is named rather than implied: on Windows a
  key file whose permissions change AFTER it is written goes unnoticed, because
  re-checking is the thing that cannot be expressed. Wanted in 1.1: native ACL
  inspection — "is this ACL protected, and does it grant anyone but me" — which
  would close both halves at once.
