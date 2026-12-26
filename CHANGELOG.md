# Changelog

All notable changes to gBASIC are recorded here.

This project uses [semantic versioning](https://semver.org/). **From 1.0.0 the
language surface is stable within 1.x**: a name that works in 1.0 works in
every 1.x release, and anything deprecated keeps working and warns once a site
naming its replacement (warning `2130`) rather than being removed. The
deprecation list is empty for 1.0.

---

## Unreleased

Kept current as work lands, so a book revising against the next release has the
list already written rather than reconstructed. `./tools/since-release.sh`
reports the mechanical half of this — which pinned diagnostics and goldens moved
since the last tag — and is a floor on what changed, never a ceiling: it sees
only messages a golden pins. This section is the curated half and is the one a
reader sees.

Nothing yet since 1.0.0.

## 1.0.0 — 2026-12-26

**The language surface is finished and frozen for 1.x.** A name that works in
1.0 works in every 1.x release; anything deprecated keeps working and warns
once a site naming its replacement (warning `2130`), and the deprecation list
is empty. What this release contains is in the candidate sections below — read
rc4's if you are revising a book or a program, because that is where the
behavioural changes are. rc5 and rc6 changed packaging and one Windows path and
nothing a program can observe.

**What it took to get here, since it is the argument for the version number.**
rc3 was cut, published, and then read by a bug hunt with no stake in it, which
found nineteen defects with a reproduction each — on a tree where 287 suites
across two lanes had just passed. Those were fixed, and rc4 was cut to be
exercised rather than released. rc4 could not be packaged on Windows at all.
rc5 packaged, installed, ran and spawned from a signed MSIX on a machine that
had never held a gBASIC build — and could not compile a program there, because
`--build`'s scratch directory was a hardcoded `/tmp`. rc6 fixed that and was
qualified the same way. **Four candidates, each one found something the one
before could not have told you**, which is what candidates are for.

**`gbasic --build` works from an installed Windows package.** It did not, in
any release before this one: the scratch directory came from a hardcoded
`/tmp/gbasic-build-XXXXXX`, and on Windows that path means `C:\tmp`, which an
install has no reason to have — so every `--build` from a packaged gBASIC
refused with `not built: no scratch directory`. It asks the platform now
(`GetTempPathW` on Windows, `TMPDIR` then `/tmp` on POSIX), which is the same
source `spawn`'s mailboxes already used, and is why the same package could
spawn and could not build. **Nothing changes on Linux**, where `/tmp` is always
there; a program that builds today builds the same way.

Found by installing rc5 on a Windows machine that had never held a gBASIC
build, which is the one place it could be found.

## 1.0.0-rc5 — 2026-12-25

**Nothing changes for a program that runs today.** rc5 is rc4 with one line of
a packaging script put back; the interpreter, the standard library and every
artifact's behaviour are rc4's, and rc4's qualification evidence carries over
unchanged. If you are reading this to find out what to revise, read rc4's
section below -- that is the release with behavioural changes in it.

**The Windows package could not be built from the rc4 tag.** Extracting the
four-number version mapping into `tools/msix-version.sh` removed the block
defining `pre="${reported%%+*}"` while the portable `.zip`'s name ninety lines
below still used it; under `set -euo pipefail` that aborts before either
artifact exists. The version forms are now all derived in one place, and
`tests/run_packaging.sh` gained a dry run of the real script -- `MSIX_DRY_RUN`
stops it before the first Windows-only step -- so the region nothing could run
is now checked by something. The guard fails against the original defect and
passes after the correction.

**And an audit of what the release evidence rests on.** Four measurements were
lost in one day to output shaping and quoting rather than to anything the code
did, each producing something that looked like success; every qualification
claim is now classified with its evidence named in
`docs/rc4_qualification.md`, and the two rules it cost are in `CLAUDE.md` and
`AGENTS.md`.

## 1.0.0-rc4 — 2026-12-25

**The candidate rc3's own defects produced.** rc3 was cut, published, and then
read by a bug hunt with no stake in it, which found nineteen defects with a
reproduction each -- fourteen in the language or the standard library, two of
them answering wrongly in silence. 287 suites across two lanes had passed on
rc3 and those nineteen were still there, which is the argument for this
candidate existing rather than a release: a release must not be the first
build anyone exercises.

**Nineteen defects an independent bug hunt found in rc3, fixed.** The hunt ran
against the released candidate and reported each with a reproduction; every one
was reproduced here before anything was changed, and four turned out to be
samples of a wider defect, so what is fixed and tested is in those cases the
sweep rather than the instance. Fourteen touched the language or the standard
library, which is why they landed before the tag rather than after it.

**WHAT CHANGES FOR A PROGRAM THAT RUNS TODAY.** These are the entries that can
turn a running program into one that refuses — deliberately, because each was
answering wrongly in silence:

- **A zero byte in a source file is refused**, located, before a statement runs.
  It was the lexer's end of input, so `print 1` + `chr(0)` + `print 2` printed 1
  and exited 0, and `--check` — whose whole job is to find this without running
  anything — said nothing at all. A library with one in it loaded as the prefix
  before the damage, so every declaration below it was reported as missing.
- **A zero byte in text being converted to a value is refused.** gBASIC strings
  are counted bytes and a NUL in one is content, but every parser read to a
  terminator: `number("1.25" + chr(0) + "9")` answered 1.25 — four of the six
  bytes the string holds — while the same field with a *space* in that position
  was refused as malformed. One damaged field, two answers. Measured at all nine
  doors (`number`, `money.of`, `{USD}`, `{date}`, `{time}`, `{datetime}`,
  `{duration}`, and the `x:number` and `x:money(USD)` locks), not the two
  reported. Text handling is untouched: `trim` still returns all six bytes.
- **`decode` and `try_decode` no longer end a document at a NUL**, so
  `"0" + chr(0) + "1"` is trailing text rather than the value `0` with `ok`
  true.
- **`json_decode` keeps RFC 8259 where it was keeping C's answers**: whitespace
  is the RFC's four bytes, so a form feed or vertical tab after a value is
  trailing text rather than space (and the accepted set is no longer the
  locale's); and the document must be valid UTF-8, so a lone Latin-1 byte is
  refused instead of coming back as a string `valid_utf8` calls false. The
  permissive dialect is deliberately unchanged and still preserves a string's
  bytes.
- **A duration is refused when scaling leaves part of a second, at any size.**
  The refusal used a relative tolerance that reached half a second once the
  result passed 500 million, so `(1000000001 seconds) / 2` was accepted — and
  came back equal to `(1000000002 seconds) / 2`, two different durations halving
  to one answer, with doubling the result adding a second to the original. An
  integer factor is done in integers now, where `%` decides it exactly.
- **A CSV header that names no columns is refused.** Trimming the unnamed tail
  could take every column, and no names is how `header: false` is represented,
  so every width check was skipped and a data row came back as an array with
  `ok` true — two lines after warning 2133 promised that a record with something
  in an unnamed column is refused. `sku,` refused such a row and `,` did not.
- **A spreadsheet cell whose stored value is not what its type says reads as
  `unknown`** instead of as a number nobody wrote. `strtod` and `strtol` were
  never asked where conversion stopped, so `1,250.5` read as `1` — a ledger
  amount losing 1249.5 of itself in silence, and a `SUM` over it totalling that
  `1` — and a shared-string index of `x` read as `0`, answering with entry zero:
  a header in a data row. In the formula evaluator such a cell is an error cell,
  so a sheet refuses to total rather than totalling the wrong thing.

**WHAT NOW WORKS THAT DID NOT.**

- **Money keeps its currency across a file or an actor.** Registered currency
  numbers are handed out in order from one base, so the first code each process
  registers gets the same number — and a reader that could not resolve a code
  kept the writer's number, so a value written as `PTS` came back as `ABC` and
  **added to it**. The code is registered now, from the exponent the value
  carries. An actor is the ordinary case, not an edge: actors are fork+exec, so
  the child's table starts empty and every registered code it receives is one it
  has never heard of.
- **`notation` reads back every duration it writes.** Its reader was written
  when gBASIC had no text form of a duration and diverged from its own writer
  three ways: it knew four of the seven units, so a *week the writer produced*
  came back as a refusal; it composed the value arithmetically, and arithmetic
  normalises, so `24 hours` reloaded as `1 day` with an hours field of 0; and it
  walked pairs while two tokens remained, so `2 hours 3` silently read as two
  hours — a hand-edited time limit quietly shortened. It is the `{duration}`
  modifier now. A money tag may be 2 to 6 capitals, `money.register`'s own rule,
  rather than exactly three.
- **A built program's worker pool starts.** `web.serve` with `workers: 2` built
  the worker command the way the *interpreter* takes it, while a built
  executable takes every argument as the program's — so `--line-buffered` was
  never consumed, the worker's readiness line sat in a block buffer, and the
  supervisor gave up at its ten-second deadline. `workers: 2` could not start at
  all under `--build`, on every build and every package. The flag and the script
  path also arrived as the handler's own arguments.
- **The AlmaLinux compiler add-on installs.** `gbasic-build`'s dependencies were
  collected by asking `make` what the link names — of a *different* build from
  the one being packaged — so on a target that leaves the syntax highlighter out
  the add-on required its development files, which the stock image cannot
  resolve. The runtime package installed and worked throughout, and its own hint
  sent users straight at the add-on.

**ADDED**

- **`process.self()` answers `built`**, whether this is an executable `--build`
  made. It is how a program launches another copy of itself, and the one part of
  that it could not ask: the interpreter is launched as
  `interpreter [--line-buffered] script args…` and a built program takes every
  argument as the program's, so a launcher that cannot tell them apart cannot
  build either command line.

**ALSO**

- A registered currency number could run off the end of its range and wrap into
  ISO's, giving a new currency a number a standard one already uses.
- `--licenses` reading a notices file no longer goes through the source reader,
  so a notices file is never reported as a damaged program.

## 1.0.0-rc3 — 2026-12-25

**A candidate whose Windows package works.** rc2's packages were complete and
installed cleanly on a machine that had never seen a gBASIC build — which is
what a release candidate is for, and what it found was a defect no test suite
could see. Twelve commits, no language change.

- **`spawn` did not work from the installed MSIX at all.** Actors are a core
  feature the books teach, and in the package every `spawn`, and the prompt's
  own, failed with `actor: could not create mailbox`. MSIX redirects a packaged
  app's writes to `%LOCALAPPDATA%`, so gBASIC measured a 37-character `%TEMP%`
  against AF_UNIX's 108-byte limit while the kernel bound a 91-character
  redirected path — **the length check was validating a path that was not the
  path bound**. The inbox now chooses `%USERPROFILE%\.gbasic\`, outside the
  virtualised area, where the path composed is the path bound. Confirmed in a
  packaged install on the machine that measured the failure.
- **A portable Windows `.zip`**, so a machine with no Microsoft Store can run
  gBASIC at all. App Installer is what handles `.msix`, and Windows 11
  Enterprise LTSC ships without the Store, as do many locked-down corporate
  images; until now the MSIX was the only Windows download. Extract and run,
  GUI included.
- **A candidate no longer collides with its release.** Every rc packaged as
  MSIX version `1.0.0.0`, so Windows refused to replace one build with another
  and a user who installed a candidate would never be offered the release. `rcN`
  now packages as `.N` and the release as `.99`.
- **A shipped licence notice promised source we do not publish**, which became
  untrue the day the package was first hosted. Removed; the LGPL obligation is
  met by MSYS2's published recipe and the written offer, both of which remain.
- **KSyntaxHighlighting's licensing, surveyed rather than assumed**: of four GPL
  files in its source, the two under GPL-2.0-only — the licence that would
  matter beside Apache-2.0 — are test data and ship nowhere; two syntax
  definitions under GPL-3.0-or-later are embedded in the library. The notice now
  names both licences and carries both texts.
- **Three ways of shipping the wrong thing are now refused** by the Windows
  build: a shell without Qt, a binary missing modules, and a tree that is not
  the tag it claims to package. Each guard was written after a real mistake.

## 1.0.0-rc2 — 2026-12-20

**A candidate whose packages hold what they claim.** rc1 was tagged before the
distribution work was finished, and finishing it found that neither platform's
package had ever been checked against its own contents. Ten commits, no
language change but one:

- **G67, the one language fix.** A fractional duration literal was CUT, not
  carried: `5.5 hours` meant five hours, silently, while `5.5 * (1 hours)` was
  right. The fraction now carries down the scale's own units (years to months,
  weeks and below through days, hours, minutes and seconds) and a fraction the
  scale cannot express — half a month — is refused at PARSE time rather than
  rounded. Found by the gBASIC book's own session against the gap ledger.
- **A Linux package is now installed before it is believed.** The build script
  had promised since 2026-12-08 that each package is "installed into a second
  container to be tried" and had never done it. It does, and it immediately
  found the AlmaLinux package uninstallable: RHEL keeps KF6
  KSyntaxHighlighting in CodeReady Builder and EPEL, which the build container
  enables and a plain system has not. AlmaLinux is now built without the
  highlighter by decision; the terminal still highlights everywhere, src/ksyntax.c
  being KDE's rules in plain C.
- **The MSIX is now asked what it is before it is packaged.** A release built
  from an ordinary shell packaged and SIGNED a gBASIC with no GUI and no HTTP
  client — 89 files against 124, no Qt DLL in it — because Qt on Windows is
  kept only by `WINDOWS_QT=1` in the environment and libcurl was found under a
  `$HOME` that differs between an interactive MSYS2 shell and one Windows
  OpenSSH starts. Both are fixed at the cause, and the package build now reads
  `--modules` from the binary and refuses to package a release missing any.
- **tools/build-linux-package.sh is run by a suite** (tests/run_linux_package.sh),
  having been called by nothing since it was written.
- A group-commit tier asserted a ratio of two throughputs and so measured the
  machine's load; it counts commits per sync now, with the ungrouped case
  measured beside it in the same run as the floor.

## 1.0.0-rc1 — 2026-12-18

**The first candidate for 1.0.** 599 commits since 0.12.0, and what the number
means: from 1.0.0 the language surface is stable within 1.x. The compatibility
questions behind that are settled rather than deferred — docs/compatibility_1_0.md
§5.2 put 38 of them to a ruling and each one is built and gated.

What is *not* claimed by this tag: the download. Hosting, the release
signature, a clean-machine install and SmartScreen's behaviour are open
(docs/release_readiness_1_0.md §3), which is why this is a candidate and not
1.0.0. The engineering side is what the candidate is for: both gate lanes clean
on the same commit, and a full Windows sweep at 270 passed, 0 failed.

- **The compiler builds against LLVM 21 and later**: LLVM 21 removed `LLVMOrcThreadSafeContextGetContext` from its C API, so `jit.c` did not compile against AlmaLinux 10's LLVM 22 though "18 or later" was claimed; it now makes the context itself where the version needs it.
- **gBASIC as `.deb` and `.rpm` packages** (`tools/build-linux-package.sh`, one release per run: Ubuntu 24.04, Debian 13, Fedora 42, AlmaLinux 10): `gbasic`, every module with Qt, its dependencies read from the binary; and `gbasic-build`, which brings what `--build` links with (the compiler, LLVM, each library's development files), which a packaged gbasic names when `--build` fails.
- **The application's text size**: a theme record's `font_size` (points) sizes menus, popups and every part, a part with its own `font_size` keeping it; absent or cleared, the platform's. Asked by gBASIC Studio ("the other fonts in the application seem a bit small").
- **A view an append left at the end keeps following it**: a markdown part or memo appended to while its tab was hidden, then shown, was left short of the end (gBASIC Studio's Assistant). Following is now kept until a person or `scroll_to` moves the view up, through tabs shown, resizes and the toolkit's own moves, on Qt and the terminal.
- **The Windows probe measures again**: `tools/cross-build-windows.sh` builds in a copy of the tree (it had run `make` in the checkout and deleted `./gbasic` and the objects) and defines every `HAVE_*` switch the Makefile does; and `near`/`far`, which Windows' headers define to nothing, are undefined so the tree's did-you-mean variables compile. 116 errors → 67 (docs/windows_port_status.md §38).
- **Good BASIC**: the "g" in gBASIC stands for **Good**, and the full name is now said where a reader first meets it -- `gbasic --version` reads `gBASIC (Good BASIC) 0.12.0`, the prompt's banner, the README, the tutorial, the design notes, the site prototype, the Windows installer and winget descriptions and the VS Code extension. Anything reading `--version`'s first word as the version reads its last word instead.
- **Hovering in an editor**: `on <part>.hover` runs when the pointer rests over a `source` or `memo`; `ui.event()` says the line, column and word there, and `win.tip(part, text)` shows a tip at that point -- a variable's value from the last run, in gBASIC Studio. `ui.hover(win, part, line, column)` drives it. Asked by gBASIC Studio.
- **Buttons on a block's header**: `actions: [{ id, label }]` on a `ui.blocks` item draws them at the right of its header, each press the `block` event `act` with the action's id as its target. Asked by gBASIC Studio (an Open Table under a section's table).
- **A window's shortcut wins over an editor's key**: Shift+Return bound to an item typed a line break into a focused `source` and the item never ran; a key bound to an enabled item of the window now runs it, except undo, redo, cut, copy, paste and select all, which stay the editor's. A clearable field holding text keeps Escape (a window's Esc item had taken it). Asked by gBASIC Studio.
- **`ui.dock` says which tabbed pane is in front**: `front`, true for the one of a tab group a person sees, where `visible` is true for every pane of one. Asked by gBASIC Studio.
- **An asking table block's function is told which block asks**: an `ask` (or `ask_row_name`, `ask_column_name`, `ask_row_align`) declaring one parameter more is given the block's `id`, so one function can serve several asking blocks. Asked by gBASIC Studio.
- **`ui.append` on a markdown part, and its view where it was put**: an assistant's reply streamed into a `markdown` part by writing the whole text put the view back at the top each time, and a view moved to the end stopped short a tick later. `win.append` now takes a markdown part, keeping the view as a memo's append does, and a markdown part's scroll range is right as soon as its text is set. Asked by gBASIC Studio.
- **`llm` says what the provider said**: a refused request raised `llm: request failed (HTTP 400) after 0 retries` and dropped the body, where the provider says why ("Your credit balance is too low", a key refused, a request malformed). The message now ends with that reason, and `error.details` holds `status`, `reason`, `kind` and `body`; `llm.answer`'s refusal alike. Asked by gBASIC Studio.
- **A theme record draws a radio's ring**: under `ui.theme({...})` a radio's indicator was left to Qt's palette and had no ring against a dark `base`, the checked one a faint dot. It is now a ring in `faint` over `base`, `fg` on hover, the checked one's centre filled in `fg`, as a check box's indicator is drawn from the theme. Asked by gBASIC Studio.
- **`gbasic --build` works on riscv64**: its "generic" target there was rv64i with the soft-float ABI, so every executable failed to link beside libgbasic.a. Generic on riscv64 is now the distributions' baseline, rv64gc with the lp64d ABI. Found building natively on a HiFive P550.
- **`endwhile` is named, with its fix**: a while closed by `endwhile` said only `unexpected end of line`; the reader of classic-BASIC words stopped at six letters, so it never reached the check written for it. Found by gcc 13 on riscv64, which saw the comparison could never match.
- **`gbasic --check` finds the module verbs renamed before 1.0**: `ui.wheel()`,
  `ui.caret(...)` and the rest of ui's event and caret verbs, `timer.cancel`,
  `mcp.disconnect` and `mail.headers_named` are reported with the sentence the
  run would raise, as the renamed builtins already were. A method on a value
  (`win.caret(part)`) is still found only when it runs.
- **`gbasic --build FILE [-o OUT]`** (docs/aot_design.md, ruled 2026-12-05):
  an executable of a program -- its text, every library it loads and each
  library's `X/` data directory, and each function it can reach compiled to
  machine code ahead of time, linked with this gbasic's runtime by the system's
  C compiler. It answers as `gbasic FILE` does, starts as the interpreter does
  (LLVM only builds it) and is never measurably slower, up to 3.6x faster on
  loops. Every argument is the program's; gbasic's flags become environment
  variables (`GBASIC_LINE_BUFFERED`, `GBASIC_FULL_TRACE`,
  `GBASIC_JSON_DIAGNOSTICS`). **Its source can be read out of it.** It needs a
  gbasic built from source or by `./install.sh` with LLVM 18 or later (which
  `install.sh` now installs where the system packages it); a prebuilt download
  has no `--build` and says how to get one. Linux x86-64 for 1.0. A built
  program runs where the glibc its runtime was compiled against, or newer, is.
- **`here()`**: the directory of the file a call is written in, absolute -- a
  library's own, also when another library calls it back -- so a library finds
  the data it keeps beside itself (`rates/` beside `rates.bas`), which
  `gbasic --build` carries. A program's own `here` still wins. In a built
  program `program_file()` is the executable.
- **`gbasic --licenses`**: the notices to ship with gbasic and with what it
  builds. Two compiled-in tables had none in the tree, now in `licenses/`,
  NOTICE and LICENSING.md: the Unicode Character Database's (Unicode License
  v3) and KDE's syntax-highlighting themes (MIT).
- **`make LEAN=1`**: every optional module left out whatever is installed;
  its built programs need only libc, libm and PCRE2.
- **Faster everywhere**: a builtin call no longer costs a function call per
  name tested (18% of a builtin-heavy program's instructions); interpreted,
  `bench/codegen` ran 20-30% faster on most programs. The compiler lowers
  element and field writes (`xs[i] = e`, `r.f = e`) and re-reads only the
  numbers a statement can assign (docs/codegen_report.md §3a).
- **`{regex}"[0-9]+"`** says `regex is a function, so call it: regex("...")`
  after `assign modifier not found: regex` (a builtin's name as a modifier).
- **`--check` resolves every call** (docs/compatibility_1_0.md §5.2 question
  37, ruled 2026-12-05): a call the run would refuse -- a builtin that does not
  exist, a misspelt function, a library function the library lacks, another
  library's function unqualified -- is reported before anything runs, with
  "did you mean" where a name is near.
- **Case is Unicode's** (docs/compatibility_1_0.md §5.2 question 36, ruled
  2026-12-05): `upper`, `lower` and `{caseless}` folded ASCII alone; they use
  Unicode's full case mappings and folding now, in every locale, as Python's
  do. `upper("straße")` is `"STRASSE"`, `"Émile" {caseless}= "émile"` is true.
  A program that relied on a non-ASCII letter passing through unchanged sees
  it change.
- **A window's table or form may bind to a field** (docs/compatibility_1_0.md
  §5.2 question 35, ruled 2026-12-05): `table parts to show g.rows`, `form to
  edit g.story`, so a handler replaces a table's list with `g.rows = ...` and a
  refresh.
- **`llm.request` and `llm.answer`** (docs/compatibility_1_0.md §5.2 question
  34, ruled 2026-12-05): the request `llm.chat` would send, as a record
  `http.start` takes, and what `chat` answers read from the response that came
  back, so a window or a server handler can carry a model request without
  blocking. `chat` is built on them.
- **A function value passed into a library calls the function it named.** A
  root program's function value, called inside a library, ran the library's
  own function of that name if it had one (`lib.call_it(hello)` ran
  `lib.hello`). It is now always the root's.
- **`input()` answers `nothing` at the end of input** (docs/compatibility_1_0.md
  §5.2 question 30, ruled 2026-12-05): it answered `""` there as for a blank
  line, so a loop could not tell them apart. `while line != nothing` reads to
  the end. A NUL inside a line is kept. `mcp`'s stdio transport skips a blank
  line and ends at the end of input (a blank line ended it).
- **`pg.commit` raises when nothing was committed** (docs/compatibility_1_0.md
  §5.2 question 29, ruled 2026-12-05): after a failed statement inside a
  transaction, Postgres turns the COMMIT into a rollback, and `pg.commit`
  answered as though it had saved. A statement refused in a failed transaction
  (25P02) now says to `pg.rollback(db)`; closing, or letting go of, a
  connection with a transaction open rolls it back and warns, 2134.
- **xml keeps the space between words in mixed content**
  (docs/compatibility_1_0.md §5.2 question 27, ruled 2026-12-05): white space
  is dropped by default only where it is indentation, in an element holding no
  other text; `<p>a <b>b</b> <i>c</i> d</p>` no longer runs `b` and `c`
  together. Attributes keep the document's order, on read and on `encode`.
- **`web.query_all(req, name)` and `web.form_all(req, name)`**
  (docs/compatibility_1_0.md §5.2 question 23, ruled 2026-12-05): every value
  of a name given more than once (a checkbox group, a multi-select), in order;
  `req.query`, `req.form` and `req.headers` keep the last, for good. A request
  record carries `query_text`, the query string as received.
- **`show:` and `edit:` refused as a ui part's options** (docs/compatibility_1_0.md
  §5.2 question 22, ruled 2026-12-05): they were accepted and did nothing (a
  field declared `show: acct.balance` opened empty). A part is bound by its
  form or table, `form f to edit record` or `table t to show rows`. `type:`,
  which the reference called not yet acted on, has been read for some time:
  a field's or column's value folds back as its kind.
- **`ui.event()` and the caret and selection properties** (docs/compatibility_1_0.md
  §5.2 question 18, ruled 2026-12-04): a handler asks `ui.event()` for the
  event it is handling, one record with its `kind`, where it asked
  `ui.wheel()`, `ui.which_tab()`, `ui.gutter_click()`, `ui.block_event()` or
  `ui.link()`; a text editor's caret and selection are read and set as
  properties, `win.read(part, "caret")` and `win.set(part, "caret", { line,
  column })`, where they were `caret`/`caret_to` and `selection`/`select_text`.
  The old verbs are refused, naming the new.
- **Small names made to match their neighbours** (docs/compatibility_1_0.md
  §5.2 question 18, ruled 2026-12-04): `byte_equal`, `byte_xor` (were
  `bytes_*`), `vector_to_bytes` (was `vector_bytes`), `rsa_keypair` (was
  `rsa_generate`), `mcp.close` (was `disconnect`), `timer.stop` (was
  `cancel`), pg's `username:` (was `user:`), ldap's `ca:` (was `ca_file:`),
  `mail.header_all` (was `headers_named`). Each old name is refused, naming
  the new.
- **A duration divided by a duration is a number, and the epoch is for the
  edges** (docs/compatibility_1_0.md §5.2 question 17, ruled 2026-12-04):
  `gap / 1 days` answers how many days, so nothing needs seconds or 86400.
  `epoch(dt)` is `to_epoch(dt)`, the pair of `from_epoch(n)`, and `epoch()`
  is gone (the time is `now()`; timing work is `monotonic()`); `epoch` is
  refused, naming them. Rules card rule 17.
- **`file_mtime` and `set_mtime` are `file_modified` and `set_modified`**
  (docs/compatibility_1_0.md §5.2 question 16, ruled 2026-12-04), the word a
  listing entry's `.modified` uses. The old names are refused, naming the new.
- **Every result says `ok`, and `message` for why not** (docs/compatibility_1_0.md
  §5.2 question 14, ruled 2026-12-03): `process.run` and `process.poll`
  answer `ok` (was `success`) and a launch failure's `message` (was `why`);
  pdf, ocr, web's worker pool, ari_discover's infer and variants, mcp,
  finio_rates, finio_nacha and finio_watch's observed record say `message`
  (was `why`); csv's location record `message` (was `problem`); discovery
  `message` (was `reason`); otp's answer `code` (was `reason`). Callers
  reading the old names change; Studio reads `.success` 15 times.
- **`list_files(d)` is gone into `files(d)`** (docs/compatibility_1_0.md §5.2
  question 13, ruled 2026-12-03): the same entries as records; an entry's
  `.path` is the file. The old name is refused, naming it.
- **`delete` is the disk verb, `remove` the collection verb**
  (docs/compatibility_1_0.md §5.2 question 12, ruled 2026-12-03): `delete(p)`
  now removes an empty folder too (`remove_dir` is gone into it), and
  `remove_tree` is `delete_tree`. The old names are refused, naming the new
  verb. Apps calling remove_tree or remove_dir change.
- **`type()` of a `{dir}` value answers `"dir"`** (docs/compatibility_1_0.md
  §5.2 question 11, ruled 2026-12-03), the word `x:dir` and `{dir}` use; it
  answered `"directory"`. The reference now says which of dir, folder and
  directory goes where.
- **`bytes(f)`, `lines(f)` and `chars(f)` are renamed** `file_size(f)`,
  `line_count(f)` and `char_count(f)` (docs/compatibility_1_0.md §5.2
  question 10, ruled 2026-12-03): they answered counts under names that read
  like content. The old names are refused, naming the new one, and are free
  for a program's own functions.
- **A time is a number of seconds or a duration everywhere** (docs/compatibility_1_0.md
  §5.2 question 9, ruled 2026-12-03): `sleep`, `timer.after`/`every`, the
  timeouts of webclient, `http.start`, `process.run` and `smtp.send`,
  `http.wait` and `webserver.listen` took a number only; `receive(tag, t)`
  a duration only. A duration holding months is refused everywhere (`receive`
  and `process.wait` read a month as 30 days), and the refusals share one
  wording, so several messages changed.
- **A server block drops a body's unknown field instead of refusing it**
  (docs/compatibility_1_0.md §5.2 question 8, ruled 2026-12-03): it was a 400
  `UNKNOWN_FIELD`, so a client one field newer broke every older server. The
  handler gets the shape's fields, the server says each dropped field once
  (2126, the route named), and the document publishes a request's shapes with
  `additionalProperties: true`.
- **No redirect from https to http** (docs/compatibility_1_0.md §5.2
  question 7, ruled 2026-12-03): a webclient or http request begun over https
  follows redirects only to https; one to http is refused, naming
  `follow: false`. It was followed, sending the rest in clear text.
- **sqlite waits for another writer** (docs/compatibility_1_0.md §5.2
  question 6, ruled 2026-12-03): `sqlite.connect(path, { wait: seconds })`, 5 s
  by default, before `database is locked`; there was no wait, so a second
  writer failed at once. `wait: 0` is the old behaviour.
- **`websocket.receive` waits by default** (docs/compatibility_1_0.md §5.2
  question 5, ruled 2026-12-02): it gave up after 30 s of silence, where
  `net`'s reads wait; and a timeout inside a frame now closes the connection
  (1006) instead of leaving the stream out of step.
- **csv reads past a header's accidents, and writes a missing field empty**
  (docs/compatibility_1_0.md §5.2 question 4, ruled 2026-12-02): a delimiter
  ending every line (Excel's `a,b,`) was refused at open, and is now an
  unnamed column dropped (a value in it still refused); spaces around a header
  name are trimmed; both said, 2133. `csv.write` writes a missing field as an
  empty cell (2127) and still refuses an extra one. `frame.to_rows` and
  `frame.conform` match a frame's columns to a shape as a csv header is (case,
  spaces and `_` ignored).
- **A UTF-8 byte-order mark is skipped where text is read as text**
  (docs/compatibility_1_0.md §5.2 question 3, ruled 2026-12-02): a `.json`
  Notepad saved was "not JSON at byte 0", and `read_lines` kept the mark on
  line 0. Now `json_decode`, `decode`, `try_decode`, webclient's `json`,
  `read_lines` and `for each line` skip it with warning 2132; `read(f)` keeps
  the file's bytes.
- **`pg.connect` gives up after 30 s, and says when a remote server went
  unverified** (docs/compatibility_1_0.md §5.2 question 2, ruled 2026-12-02):
  a default `connect_timeout` (a dropped-packet host took 134 s, now 30), a
  `ca:` option, and warning 2131 when another machine is reached with no
  `sslmode` chosen, where libpq's `prefer` checks no certificate.
- **`pg`: a `timestamptz` is a UTC datetime, an `interval` a duration**
  (docs/compatibility_1_0.md §5.2 question 1, ruled 2026-12-02). Both came
  back as the server's text, a `timestamptz` in the session's zone
  (`"2026-11-10 03:00:00-05"`), though every instant is UTC since 0.11.0. **A
  program that parsed that text must now take the value**; to keep the text,
  cast in the query (`t::text`).
- **Deprecation, ready and unused: warning 2130** (docs/compatibility_1_0.md
  question 3). A name due to go in 2.0 still works in every 1.x release and
  says so once a site, naming its replacement; `on warning` decides as for any
  warning, `gbasic --check` reports each call with a `fix` where the
  replacement is a plain rename, and `gbasic --doc deprecated` lists them.
  Nothing is deprecated: the list is empty, and docs/reference.md's
  Deprecated section is held to it.
- **`sort`, `reverse` and `unique` stay in place, and say so first**: rules
  card rule 16 (`gbasic --rules`), UNLEARN, and the first sentence of their
  `--doc` entry say they change the list they are given, with the copy idiom.
- **A traceback's frames name real places** (DOGFOOD 2026-12-01): each frame
  is at its own position, the innermost at the raise and each other where it
  called the next, and a last frame is the program's own (`main`, or
  `(top level)`). A frame used to carry the line it was called from beside its
  own file, which across two files named a line that was not there.
  `error.trace` gains that last frame; a library's refusal still prints as one
  line.
- **`"\"` written for a backslash is named** (scifi-writer's findings): the
  `\"` is a quote inside the string, so the string ran on and the error came
  after it, lines later when it spanned them; the error now points at the
  string and says a backslash alone is `\\` or `chr(92)`.
- **A `markdown` part takes `write`, and its `text` is what was written**
  (scifi-writer's findings): `win.write` was refused as "has no `text`
  option", and `text` read back Qt's re-serialisation (`* * *` as `- - -`,
  blank lines dropped).
- **A part written with a name and no parentheses is named at its line**:
  `memo draft` in a window is read as a container, and the error used to land
  lines later on whatever came next; it now says `a memo is a part, written
  memo draft()`, with that as a fix `--check` can apply.
- **ui cookbook recipe 27, a window that tests itself**: a test that presses
  a button whose work finishes later, waits for it with `wait until ... for`,
  and reads the window, without `ui.run()`.
- **A `window` in a library is refused** (2026-12-02, scifi-writer's
  findings), when the library is loaded and by `--check`, as a `server` is: it
  passed both and then nothing, inside the library or out, could reach it.
- **A run whose `ui` handler raised exits 1**: the raise is printed and ends
  that handler, the window goes on answering, and the program runs to its end
  as before, but then exits 1 rather than 0 (an explicit `exit(n)` still
  wins). Documented in the reference beside a raise in a `watch` body, which
  ends the program at once.
- **`gbasic --doc` answers for every builtin, and for a reserved word**
  (2026-12-02, scifi-writer's findings): eighteen builtins had no entry it
  could find, among them `copy`, `floor`, `ceil`, `exp`, `log10`,
  `percentile`, `source_outline` and the zone functions; each has one now.
  `--doc for` suggested `bor`; a reserved word is now answered as one, and
  `gbasic --doc reserved` prints the list.
- **The `calendar` part**: a month always shown, holding a date (Qt's
  QCalendarWidget, the terminal's drawn month), bound as a date. `ui.key`
  takes `PgUp`/`PgDown` on the terminal too.
- **The `progress` part**: how far a piece of work has gone, a number of
  steps out of `max`, or busy with no `max` (Qt's QProgressBar, the
  terminal's `[█████░░░░░]  52%`). A negative number in a window option
  (`-5`) is a number now; it reached the part as nothing.
- **Spin boxes and sliders**: a `field` with `step:` (and `min:`/`max:`) is
  a spin box, one with `slider: true` a slider, holding a number (Qt's
  QDoubleSpinBox and QSlider; the terminal's field with ▲▼ and
  `├───●───┤ 42`), bound as a number.
- **Regular expressions are compiled to machine code** (PCRE2's JIT): a
  match over one large block no longer grows with the block's square
  (Studio's fixed-width check, 1.6 s for 12,000 lines, is now about 1 ms).
- **The terminal's `to edit` tables take typing in their cells** (F2, or
  a key that types; Enter puts it in, Escape leaves it).
- **A spin box typed with a currency holds money**: `field price( type:
  {USD}, step: 0.25 )`, shown to the minor unit and bound as money.
- **The terminal's date field draws a ▾**, and a press on it opens the
  month, as F4 does (the press's own release had closed it at once).
- **The `picture` part**: an image from a file, or SVG text (a chart's),
  set and read as `file` and `svg`; a placeholder on the terminal.
- **Colour and font choosers**: `ui.choose_color(win[, "#rrggbb"])` and
  `ui.choose_font(win[, font])`, answering a colour's text or a font
  record, or `unknown`; a ninth capability group, `pickers`, which the
  terminal backend has not (it answers unknown and says so once).
- **`ui.notify(win, text[, seconds])`**: a notice at the window's foot for a
  while, nothing stopped for it; `ui.read(win, name, "notice")` reads it.
- **`ui.ask(win, prompt[, start])`**: a box asking for a text, answering it
  or `unknown` when cancelled; `ui.answer(text)` answers it from the program.
- **A masked field**: `field f( mask: "999-99-9999" )` in Qt's input-mask
  letters, `complete` saying every place it needs is filled. A field's
  `changed` on Qt now follows its text: with a mask, Qt said it for a key it
  refused.
- **A search field**: `field q( clearable: true )`, a clear button at its
  end while it holds text, and Escape empties it.
- **A collapsible group**: `group extra "Extra"( collapsible: true )` (a
  group's head may carry a name, a caption and options), `collapsed: true`
  to start shut, `collapsed` read and set, `changed` when it moves.
- **A switch**: `check c( label: "...", switch: true )`, a check drawn as an
  on/off switch (Qt's track and knob, the terminal's `[ ON]`/`[OFF]`).
- **An editable choice**: `choice c( options: [...], editable: true )` takes
  typing as well as a pick; its text is kept whether or not the list holds
  it (index -1 when not), and `changed` follows the text.
- **`win.append(part, text)`**: text added to the end of a memo or source,
  the view kept (following the end, or staying where the person scrolled),
  for a reply streaming in.
- **A table choosing many rows, and checklists**: `table t( multi: true )
  to show rows` (a table's options in its head) keeps a set of chosen rows,
  a press or Space toggling one; `ui.selected` answers a list and
  `ui.select` takes one. A boolean field is a check box in its cell. **A
  cell reads back as its column's kind** (it was always text: a tick read
  as `"false"`), `ui.cell(win, t, row, column, value)` puts one, a held
  table says `changed`, and `ui.subject` takes a table's name. A `to show`
  container beside a `to edit` one on the same subject was folded after it,
  putting the original values back over the edits; it is not folded now.
  The refusal for a subject nothing binds says "no form or table bound".
- **Edit events**: a `source` or `memo` declared `edits: true` logs each
  edit, and `ui.edits(win, part)` answers them (`{ line, column, line2,
  column2, removed, inserted }`, plus `lost` on overflow), so a program keeps
  its copy of a large text in step without reading it whole per keystroke.
- **A table's current cell** (Studio's data view): `ui.current(win, table)`
  answers `{ row, column }`, `ui.select(win, table, row, column)` moves it, and
  a move along a row is a `chosen`. **An asking table (`to ask`) has `chosen`
  on Qt**; it was refused there ("a `part` has no `chosen` event").
- **Date, time and datetime entry**: a `field` typed `{date}`, `{time}` or
  `{datetime}` is the toolkit's own entry (a calendar on Qt; F4's month on the
  terminal), reading and writing gBASIC's text, held to UTC. **A form shows
  `nothing` as an empty field**, not the word "nothing" (which an untouched
  form then saved as text); a radio choice in a Qt form shows its caption.
- **A GUI feature a backend cannot have never stops the program** (Matthew,
  2026-12-01): a capability group the backend lacks is said (warning 2129)
  and gone on without -- its verbs answer `unknown`, a window is shown
  without what it cannot have (markdown as text, docks as boxes, a
  highlighter or a named icon left off), a second window at once is not
  opened (`ui.open` answers `false`). It was a stop, by name. A window's
  `needs:` still refuses.
- **A box in a `cells` row is drawn** (Studio, 2026-12-01): a `row` or
  `column` there takes the row's next column, as a part does, so a stretch
  right-justifies a caption or centres buttons under a column; it was
  accepted and never drawn, and the next part took its column. **A part's
  `x` and `y` are from its window's corner on every backend**; Qt's were
  from the part's parent.
- **Radio buttons**: `choice ... radios: true` (or `"down"`), a choice drawn
  as one radio per item on Qt and the terminal, with everything a choice
  has; the first of docs/ui_widgets_1_0.md's widgets. **The terminal's
  choice now says `changed` for a program's pick too**, as Qt's always did.
- **`auth: { scheme, check }` on a server block** (2026-12-01,
  docs/web_openapi_console_design.md §11): every route behind a login the
  program's `check` decides, the handler run `with principal(p)`; a route
  marked `public` after its header answered for anyone; a 401 problem with
  its challenge; the OpenAPI document's security parts. `public` is a
  contextual word, an ordinary name everywhere else.
- **Time written elsewhere, read in** (2026-12-01): `{datetime}` and `{time}`
  accept a fraction of a second, drop it and warn once (2123), as a
  database timestamp's already was; `{duration}` reads ISO 8601
  (`P1DT2H30M`, `-P1Y`, `PT1.5S`) beside its own words. The earlier refusal
  ("expects an ISO-like date-time string") is gone for these. **The schema
  `json_schema` publishes follows**: a datetime's and a time's pattern admit
  a fraction (`.` and digits), so an API answers such a body rather than a
  400; `tests/web_openapi/billing.openapi.json` rebaselined for it.
- **`error error` re-raises what was caught**, code, details and trace kept;
  it raised "explicit error" before. A frame that caught nothing is refused.
- **`xs[a:b]`** is answered with `slice` and `mid`, and a `fix` where certain.
- **`source_sections(text)`** (2026-12-01): a document's sections as gBASIC
  Studio cuts it (declarations alone, runs of statements split by `''` prose,
  `'' ---` step breaks, Studio's fingerprints), the one rule Studio and the
  coming terminal notebook share, held to fixtures Studio generates.
- **Swagger UI, bundled** (2026-12-01, docs/web_openapi_console_design.md
  §10): `openapi: { ui: "/docs" }` serves Swagger UI (swagger-ui-dist 5.35.0,
  Apache-2.0, shipped in `stdlib/web/swagger-ui/` and installed beside the
  standard libraries) pointed at the server's document, with nothing loaded
  from elsewhere and the online validator off; `branding:` adds a header
  above Swagger's own layout.
- **Every server error one RFC 9457 problem, and a page for a browser**
  (2026-12-01, docs/web_openapi_console_design.md §7, §9): no route, the
  wrong verb, a bad request, a handler's raise, a missing file, and the
  webserver's own 400/408/413/501/504 are `application/problem+json`, or an
  HTML page when `Accept` names `text/html`: the built-in one in
  `branding: { title, logo, accent }`, a designer's `error_pages:` files with
  escaped `{{slots}}`, or `error_page: fn`. **A raising handler now answers a
  500 with a reference** (message and trace on stderr under it) before its
  worker dies; a 404's body was the text `Not Found` and is now a problem.
  The OpenAPI document lists each route's statuses. A pool's workers write
  to the supervisor's stderr (their errors reached no log before).
- **Server handlers written with locks, and the OpenAPI document made from
  them** (2026-12-01, docs/web_openapi_console_design.md, increment 1):
  `get "/invoices/{id}"( req, id:number, limit:number = 50 ):invoice`. Each
  parameter after the request comes from the path, the query string, or the
  JSON body for `body`, converted by its lock as a function's argument is;
  a body is held to its shape's published schema; what does not convert is a
  400 RFC 9457 problem naming the field. A declared type's answer is written
  as its JSON Schema says (a date `"2026-12-01"`, money a decimal string, a
  datetime in UTC with `Z`), or a 500 with a reference and the reason on
  stderr. `error web.problem(404, "...")` answers a handler's own error.
  `web.openapi(sv)` and the head option `openapi: { title, version }` (served
  at `/openapi.json`) give the OpenAPI 3.1 document, the comment above a
  handler its summary. A handler `(req)` is unchanged.
- **`gbasic --kernel`, a live session for a notebook** (2026-11-29,
  docs/kernel_design.md, increment 1): the prompt's session as a protocol,
  newline-delimited JSON on stdin and stdout; output framed by request,
  diagnostics at the document's lines, SIGINT keeping the scope. Increment 2
  (the same day): an `interrupt` request, answered even when the chunk is
  stuck in a call; a server or timer a chunk starts goes on between chunks;
  a server declared again while it serves takes the new declaration, on the
  same port when its options are unchanged (note 2128, at the prompt too).
- **WS-Security for SOAP** (2026-11-30, increment 3): the option `security`
  on `soap.client` and `soap.service` sends a username and password (as
  text or as the profile's digest) and a timestamp, signs requests with a
  certificate, and checks that an answer is signed by the service's pinned
  certificate, over its Body (a signature over something else is refused).
- **SOAP from a WSDL** (2026-11-30, increment 2): `soap.service(wsdl)`
  reads a WSDL 1.1 (a URL, a file or its text, its imports followed) into
  its operations and their XML Schema types, and `svc.call("GetQuote",
  { symbol: "ACME" })` builds the request from the schema and answers
  values of its types: exact decimals and integers, UTC datetimes, dates,
  durations, bytes. A value that cannot be its type is refused before
  anything is sent. `soap.describe(svc)` lists the operations and types.
- **A block's `tone`** (2026-11-30, Studio's ask): `ui.blocks` items take
  `tone: "output"`, `"error"` or `"note"` (`"plain"` the default) to be set
  apart from the code around them. Qt draws a bar down the block's edge in
  the theme's accent or new optional `error` colour, and tints its
  background slightly. Read back by `ui.blocks(win, part)`. And a table
  block's column may be `{ name, align }`, `align` read back as Qt draws it.
  A block's title bar raises the `block` event as `title`, and
  `resizable: true` gives a block a grip the user drags taller, `resize`
  said on release and the chosen `max_height` read back. A table block may
  ask for its cells, `{ columns, count, ask }`, as a `table x to ask` part
  does: only what is shown is asked for. A table block numbers its rows
  down the left, or names them (`row_names`, or an asking table's
  `ask_row_name`), and its corner raises the `block` event as `corner`, for
  Studio's wide and tall views. An asking table may ask for its column
  headings too (`column_count`, `ask_column_name`), and a table may be
  aligned by row (`row_align`, `ask_row_align`): a million columns by a
  million rows draws as fast as three by three.
- **`spawn` in a kernel's chunk, and `vars`** (2026-11-29, increment 3): an
  actor re-reads a file the kernel keeps of the session's declarations and
  loads. Before this, a chunk whose path was a real document spawned from
  the document as last saved, not from what the session ran. `vars` lists
  the globals with their kinds and text. A restart is `shutdown` and a fresh
  launch, so it needs no request of its own.
- **An interrupt ends a `sleep`** (2026-11-29): Ctrl-C at the prompt, or a
  kernel's `interrupt`, stops it where it used to sleep on to the end.
- **G-SQL's catalog** (2026-11-29, Studio's ask): `db.tables()`,
  `db.columns({ table })`, `db.primary_keys`, `db.foreign_keys` and
  `db.indexes`, answering as ODBC's catalog calls do, under ODBC's column
  names.
- **At a prompt, a shape typed again replaces it, and an `sql` block may be
  on a database an earlier line declared** (2026-11-29): both were refused,
  and both are what a live session needs.
- **A library loaded nowhere is named as such** (2026-11-29): `chart.spec(...)`
  without `load chart` says no library called `chart` is loaded, rather than
  that chart does not define `spec`.
- **A parsed XML node takes the xml verbs as methods** (2026-11-29):
  `doc.find("item").text()`, `node.attr("id")`, `doc.find_all("i")`,
  `doc.encode()`, as the reference already documented them (they raised). A
  record built by hand with the same fields gets none. Also: a method on a
  receiver starting at a value (`f()[1].m()`) is no longer refused as
  "invalid assignment target", and one on `unknown` says a missed find
  answers unknown.
- **`gsql.dump`, `gsql.restore` and `gsql.backup` take a file or directory
  value** (2026-11-29): `db.dump(temp_file())`, `db.restore({file}"shop.sql")`,
  `db.backup({dir}"copy.gsql")`, as the whole-file verbs do; text still works.
- **`load soap`: a SOAP 1.1 and 1.2 client** (2026-11-29, docs/soap_design.md
  increment 1): `soap.client`, `soap.element` (escaped XML from a record,
  qualified or not), `soap.call` answering the Body's first element and
  raising a Fault with `error.details { fault, subfault, reason, actor,
  detail, status, version }`, `soap.values` (text kept exactly). Held by
  run_soap against spyne's validating services, every answer zeep's.
- **`gbasic --gsql DATABASE [--create]`, a SQL prompt on a G-SQL database**
  (2026-11-29): statements end with `;` outside quotes and comments as
  SQLite's own rule has it, BEGIN/COMMIT/ROLLBACK through the protocol, rows
  as an aligned table, `.tables`, `.schema`, line editing and its own history
  at a terminal; through a pipe no prompt and the first error ends the run
  with exit 1. Access is the database directory's (0700). Held by
  run_gsql_shell (a golden script, SQLite's `sqlite3_complete` as the
  splitter's oracle, a real pty, valgrind).
- **A statement led by a comment** (2026-11-29): `exec(db, "-- note\ninsert
  ...")` answered `{ command: "SQL", rows_affected: nothing }` in sqlite, pg,
  odbc and gsql; it is the statement's own command and count now.
- **What a model call used and what it cost** (2026-11-29, docs/llm_design.md
  §11): `r.usage` is `{ input, output, cache_read, cache_write }` from both
  providers (OpenAI's cached tokens taken out of `input`, which counted them
  twice); `llm.cost(usage, price)` prices it from the caller's money per
  million tokens, `unknown` with a count or a needed price missing;
  `llm.add_usage` sums exactly, so a run is priced once; `llm.with_prices`
  gives each response its `cost`; `llm.count_tokens` asks Anthropic's count
  endpoint. `agent` sums the cache counts too. Held by run_llm_transcript's
  cost tiers, the oracle Python's decimal.
- **`gsql.query(db, q, params, { columns: true })` answers a frame of columns**
  (2026-11-29, columnar §8.5 increment 4): each result column packed as
  `csv.columns` packs (an array where no column holds the values), gathered
  from the owner's batches with no record made per row; measured at 200,000
  rows, about 0.3 s against 0.4 s for the rows and a fifth of their peak
  memory. Options go after the parameters, as `pg.query`'s; the record in the
  parameters' place naming `columns` is refused with where it goes. Held to the
  same query's rows by run_gsql_module's frames tier.
- **Columns hold money and dates** (2026-11-29, columnar §8.5 increment 4):
  money in one currency (a second currency refused by name) and datetimes of
  every precision, each element read back exactly, so `csv.columns` with a
  shape's money and date fields gives columns where it gave arrays. A date less
  a date over columns answers the array of durations, since no column holds
  one. Held to arrays by run_columns' typed tier (three currencies, every
  precision, every operator, the aggregates and frame filters).
- **`contains`, `find`, `unique` and `remove_value` beside money or a date**
  (2026-11-29): `contains([{USD}1], "x")` raised "money comparison requires
  money values" while `[{USD}1] = ["x"]` was false; the routes now answer
  false. The operator still refuses `{USD}1 = "x"`.
- **Warning 2125 widened: a record parameter written and never handed back**
  (2026-11-29, DOGFOOD 13, Matthew): reading the field back (`return st.seed`)
  no longer keeps it silent, since the caller still never sees the write; only
  using the parameter as a whole (returned, passed on, assigned) does, and
  writes in a loop are judged. Found in no library or example; the rules
  card's rule 14 now says a passed record is a copy, with a tested pair.
- **`csv.columns` packs as it reads** (2026-11-28): each column is gathered
  straight into a packed column, text interned from the cell's bytes and a
  plain number cell parsed without a string or the lock (when no program's
  `number` modifier could answer). A million rows into six typed columns
  0.71 s -> 0.28 s and 415 MB -> 78 MB, answers unchanged; the analytics
  benchmark is now faster than pandas on load, filter, group and month.
  run_csv, tier columns, holds packed to `packed: false` cell for cell.
- **`frame.sort_by(df, by, options)`** (2026-11-28): several keys and
  `{ descending: true }` or `{ descending: ["amount"] }`, ordering exactly as
  `sort(frame.to_rows(df), { by, descending })` does without making a row. A
  top ten of a million rows, 5.46 s through records, is 1.26 s. run_frame,
  tier differential.
- **`ui.blocks`' `header: false`** (2026-11-28, gBASIC Studio's ask): a block
  drawn with no title bar or collapse control, so prose reads as part of the
  page; with `collapsed: true` it is refused. run_ui_notebook (blocks_test).
- **`GBASIC_PATH` is separated by `;` on Windows** (2026-11-28, gBASIC Studio's
  ask), as `PATH` is there, so an absolute entry (`C:\lib`) no longer comes
  apart at its drive letter. `:` elsewhere, unchanged. One macro
  (`GB_PATH_LIST_SEP`, include/platform.h) for all four readers: the loader,
  `--add-loads`, `--doc` and `runtime()`.
- **`normal_path`, `is_absolute_path`, `same_path` and `user_data_dir`**
  (2026-11-28, gBASIC Studio's ask): a lexical normaliser (the path need not
  exist; held to Python's posixpath over 3000 paths), the absolute test gBASIC
  already used for `load` (a Windows drive included), a same-file comparison
  of two spellings (case ignored on Windows), and the platform's per-user data
  directory for an application. run_path_split, tiers normal and datadir.
- **`process.run(... input: text)`** (2026-11-28, gBASIC Studio's ask): the
  text is the child's standard input, then its end; `input: ""` is end of input
  at once, so a child that reads cannot wait on the caller's terminal. Not
  `stdin:`, which is process.start's mode. run_process, tier input.
- **`process.exec(options)`** (2026-11-28, gBASIC Studio's ask): the program
  becomes the command, as the same process, so a launcher written in gBASIC can
  hand over and a terminal's Ctrl+C reaches what it started. Only descriptors
  0-2 are inherited (a held `with lock` is released), signals are as the
  program was given them (gBASIC's own SIGPIPE ignore undone, a `nohup`'s kept), a
  `term` screen is closed and output flushed first; a command that cannot run
  raises with the environment and directory put back. Refused on Windows for
  now. tests/run_process_exec.sh.
- **A line ending in a binary operator continues onto the next** (2026-11-28,
  gBASIC Studio's ask): `"total: " + string(n) +` at a line's end goes on with
  the next line, as an open bracket already did. The operators are `+ - * /`,
  `and`, `or`, `excluding`, `intersecting` and the comparisons other than `=`;
  a field named `or` or `and` after a dot still ends its line, and a file
  ending in an operator is refused naming it and its line. No program in the
  tree changes meaning: every line that ended in one was already inside
  brackets (tests/run_continuation.sh, tier operators).
- **`frame.summarize`, `frame.join` and `frame.sort_by` work natively**
  (2026-11-28, columnar §8.6): the groups, a join's matches and a sort's order
  found in C, the rows gathered there, under the same names with the same
  answers. At a million rows a group-by 4.78 s → 1.35 s and a join 13.5 s →
  1.5 s. The internals (`_frame.*`) are frame.bas's and not promised.
- **`csv.columns` packs** (2026-11-28, §8 increment 3): each column of
  numbers, text or booleans comes back a column, so the file is a frame at
  once (`packed: false` for arrays). frame.bas's verbs take a frame of columns
  as they take one of arrays.
- **A frame answers brackets** (2026-11-28, §8 increment 2): a record whose
  fields are columns or arrays of one length takes `t[.region = "West", .qty >=
  10]` as an array of records does, answering the frame of the rows that pass,
  6.6 times the same filter over records at a million rows. It was refused.
- **Columns** (2026-11-28, docs/columnar_analytics_design.md §8, increment 1):
  `column(values)`, a value kind holding numbers, text or booleans packed and
  shared, each element reading back exactly as it went in; elementwise
  `+ - * /` answered as the operator answers each pair; `sum` and the
  aggregates over it. About 16 times the loop over arrays for a million
  multiplied and summed. `column` is a new builtin name. `tests/run_columns.sh`.
- **A leak in `contains`, `find` and the other routes**: an `unknown` element
  met by a value that owns memory (text, a record) kept it, for every
  comparison. Found by the column oracle under valgrind.
- **`csv.columns(f, [shape,] options)`** (2026-11-28,
  docs/columnar_analytics_design.md §5 B): a file as a frame, a record of
  equal-length columns, in one call, each cell converted as
  `csv.records(f, shape)` converts it. 3.2 times the loop a program writes at
  200,000 rows; a million rows into six typed columns in 1.2 s.
  `tests/run_csv.sh`, tier columns.
- **Converting a typed value is three times cheaper**: every modifier applied
  by name asked the currency table first (about 360 string comparisons), so
  `x:number = "5"`, a shaped field and a typed column paid it per value; a name
  that is no currency code is now refused before a table is read.
- **`gbasic --doc` reads headings** (2026-11-28): a heading whose code names a
  call is that call's entry, so `--doc csv.records` answers (it said "no
  entry") and `--doc sort` shows `by:` and `descending:`.
- **`join` takes simple values** (2026-11-28, Matthew): a number, a boolean,
  a date or time, a duration or money joins as `string()` shows it, as
  `"id " + 5` already made text, so `join(ids, ", ")` needs no loop. An
  absence (`unknown`, `nothing`) and a record, array or handle are still
  refused, each saying why. `examples/join_convert_test.bas`; the two
  negative goldens now refuse a record and an unknown.
- **`frame.summarize` and `frame.join` by hash** (2026-11-28): both scanned,
  so 10,000 rows in 10,000 groups took 83 s and a 10,000-by-10,000 join did
  not finish in 300 s; now 1.0 s and 1.3 s, each mostly reading the file. The
  answers and their order are unchanged. `tests/run_frame.sh`; the benchmark
  that found it is `tools/bench_analytics`, its findings
  `docs/columnar_analytics_design.md`.
- **A variable holding a function value wins a call of its name**
  (2026-11-27, Matthew's ruling), ahead of a builtin and of a function the
  program defines. **This changes what existing code means**: `first = my_fn`
  then `first(xs)` used to run the builtin `first` (with warning 2102), and a
  parameter `f` holding a function value lost `f()` to the program's own `f`,
  silently. A variable holding anything else changes nothing. The 2102 warning
  for the builtin case is gone with the order it warned about.
- **`db["name"]`: a G-SQL table named by a value** (2026-11-27), the path
  `db.name` is, for a name computed at run time or one a dot cannot reach
  (`db["ef_search"]` is the table, `db.ef_search` the attribute; reserved
  words; spaces). A number, a filter, two names and anything but a non-empty
  text are refused. It also fixes a segfault: `db[.cond]{ a }` read the
  connection as a path. `tests/run_gsql_paths.sh` (tier names).
- **Builtins found by number, not by name** (2026-11-21), the first slice of
  increment 1 of `docs/llvm_backend_design.md`. A call's name, and a module
  call's qualifier, are looked up once per call site and kept on the node, so
  the builtin chain and each module's verbs compare integers instead of text
  (about 125 string comparisons a builtin call before). A string-handling
  program runs 2.00x fewer instructions and a record-handling one 1.77x
  (callgrind). Operators are read as codes, variables are found by comparing
  pointers to one interned copy of each name, and the function a call
  reaches is kept on the call: a tight arithmetic loop runs 1.50x fewer
  instructions and a recursive function 1.26x. Nothing a program can see
  changes. `tests/run_resolve.sh`.
- **`gbasic --profile`: builtins as rows, and JSON** (2026-11-21), increment
  3 of `docs/profiler_design.md`. `sort`, `pg.query` and a handle's methods
  (`db.query()` as `gsql.query`) get rows of their own, marked `[builtin]`,
  with exact calls and their time; a function's `self` no longer includes
  them, and their line still does. `--profile=FILE.json` writes every row
  for a tool, as samples that add up exactly, each file absolute.
- **`gbasic --profile`: where the time goes** (2026-11-21), increment 2 of
  `docs/profiler_design.md`. Each function's `total` and `self` and each
  line's `self`, as shares of samples a thread takes 10,000 times a second
  (`GBASIC_PROFILE_HZ`; `0` for counts only), and waiting (`sleep`,
  `receive`, an idle event loop) as a row of its own. Ctrl-C, SIGTERM and
  SIGHUP write the report and then end the program by the same signal; an
  ignored signal or a server's drain is left as it was. Off, the hooks cost
  1.0044 of a build without them, in instructions. `tests/run_profile.sh`.
- **`gbasic --profile`: exact counts** (2026-11-21), increment 1 of
  `docs/profiler_design.md`. After the run, standard error gets each
  function's calls and each line's runs, in the program and its libraries;
  `--profile=FILE` writes every row. The program's output and exit status are
  unchanged. Off, the hooks cost no measurable instructions (0.9994 of a build
  without them, by callgrind). `tests/run_profile.sh`.
- **`gbasic --help`** no longer splits `--line-buffered`'s description around
  `--full-trace`.
- **`a if c else b`, the conditional expression** (2026-11-20), Python's
  spelling: `label = "one" if n = 1 else "many"`. Only the chosen value is
  evaluated; the condition follows `if` (`unknown` raises, error 1003); a
  chain groups to the right; it binds looser than `or` and tighter than `try`.
  Zero grammar conflicts. `c ? a : b` is refused naming this form. In a G-SQL
  path's brackets it may choose a value but not test a column (refused with
  the filter's sentence). `tests/run_conditional.sh`.
- **One word for a file written wrong: `syntax error`** (2026-11-20). A stray
  character, a grammar error, an unterminated string and a misspelled
  `window`/`server`/`sql` option all print `syntax error at FILE:LINE:COL:`.
  They printed `lexer error`, `parse error`, or — for a lexer refusal with a
  message, such as `unterminated string` or `'$' is not a money literal` —
  `runtime error`, though nothing had run. The parser's own `syntax error, `
  is no longer printed twice: `syntax error at f.bas:1:1: unexpected RPAREN`.
  `--json-diagnostics` is unchanged (its codes and messages stay). Anything
  matching the old words on stderr must match `syntax error`; the VS Code
  problem matcher takes both.
- **A syntax error names what you typed**, not the parser's name for it:
  `unexpected `)`, expecting end of line` where it said `unexpected RPAREN,
  expecting NEWLINE`; a keyword is its own word (`` `until` ``), a name is
  `name`. In `--json-diagnostics` and the LSP too, since the message itself
  changed.
- **The DOGFOOD sweep (2026-11-20)**, each from an entry in DOGFOOD.md:
  - **`{duration}`**: a duration from a number of whole seconds or from its
    text (`{duration}"2 hours 30 minutes"`), the typed modifiers' missing
    way in.
  - **`mid(s, start)`** runs to the end, as VB's `Mid` and a slice do.
  - **`pg` and `odbc` bind `unknown` as SQL NULL**, as G-SQL and their own
    `insert` verbs already did.
  - **Directory entries carry `relative`**, the path under the directory
    listed, for mirroring a tree.
  - **Warning `2125`**: a function that changes a field of a record
    parameter and never reads or returns it loses the change, since the
    parameter is a copy; now it is said, at the write.
  - **Messages that name the fix**: `c ? a : b` (gBASIC has no conditional
    expression), `exit for` (write `break`), a built-in called bare
    (`sleep 0.1`), a VB trailing `_`, `pg.connect`'s `dbname` (write
    `database`), "library not loaded" (write `load pg`), a library's `load`
    outside its block (named at its line, not blamed on the other file), and
    a caught error nobody checked (now says it was caught). The money advice
    for `$` named a refused spelling and names `p = {USD}19.99` now, the
    inline form, which works in any expression.
  - **A bare `stretch` or `separator`** in a window is accepted.
  - **Qt's refusals name the part's word** (`button`, `item`), never its Qt
    class.
  - **A printed G-SQL path** says what it walks and that it has not run.
  - **The editor example's Dark item** uses the theme record, so it works
    on the terminal.
- **Braces on plain data**: G-SQL's `{ fields }` on gBASIC's own records
  and arrays (Matthew's ask, for one spelling across both). `r{ a, b }` is a
  record of those fields; `rows{ item, amount }` a record per row;
  `rows{ item }.customer{ name }` one flat record per row, the fields in path
  order then brace order, as G-SQL's join gives; a step into an array gives a
  row per element. A missing field is `unknown` in a row of many and raises
  for one record, as projection and a scalar read already do. A name two
  levels both give is refused in G-SQL's words. A call's answer takes braces
  too (`made(x){ a }`): the lexer now reads `{` after `)` as it did after a
  name or `]`.
- **Brackets on plain data**: `rows[.paid, .amount > 20]` is the rows a
  condition holds for, as a G-SQL path's filter. `.field` is the row's field
  (unknown when it has none), a row is kept when every condition is true
  (so unknown drops it, as SQL's WHERE does), and commas are `and`. Any
  gBASIC expression may be a condition, brackets inside one filter that row's
  own array, and in a brace chain a filter is a step:
  `rows[.paid]{ item, amount }`. An index is still an index.
  - The refusal that braces on a record used to give is gone; braces on a
    G-SQL connection itself say to name a table first.
- **Escape then Tab leaves a terminal editor forward** (Matthew's ask): Tab
  types a tab in a `memo` or `source`, and many terminals send Ctrl+Tab as a
  plain Tab, so Ctrl+Tab could not be relied on to leave. Escape keeps its
  meaning (a modal window is still rejected by it); pressed quickly, the two
  arrive as Alt+Tab, which leaves as well. Shift+Tab still leaves backward.
- **Syntax highlighting in the terminal** (`docs/tui_design.md` increment
  7): a `source` with `language:` is coloured from KDE's syntax definition of
  that name, read by gBASIC's own C reader (`src/ksyntax.c`) and applied by
  KDE's rules, and `theme:` takes `"light"`, `"dark"` or any of KDE's 30
  themes by name, as on Qt. The terminal backend now has the `highlighting`
  group where the build has libxml2. It reads definitions from files, so a
  language KDE's library carries compiled in but nobody has installed as a
  file is warned about (`2115`) on the terminal and the editor stays plain;
  gBASIC's own definition is always there.
  - Held to KDE's own library character by character: every one of its 451
    definitions, gBASIC's tests under each of its 30 themes, and real files
    in six languages, each character's format and colours identical.
  - **In the terminal, a `choice` in a form now shows its caption**, which it
    did not, and `ui.label` answers a caption only for a part whose label is
    one (a check's or a button's is its own text), as on Qt.
  - **`ui.click` on a button the terminal has no room to show** presses it,
    as Qt's click does.
  - `GBASIC_TUI_STYLES=PATH` writes each row's colours beside the
    `GBASIC_TUI_DUMP` text, for a suite.
  - run_ui_source's second language is now a definition the suite installs
    (`tests/qt_source_other.xml`) rather than KDE's FreeBASIC, which only
    Qt's engine carries; its fixture holds one window at a time.
  - 11 of the 14 `examples/ui` programs run on the terminal; `editor` joined
    them.
- **`memo` and `source` in the terminal** (`docs/tui_design.md` increment
  6): a multi-line editor in a frame. A `memo` wraps at words; a `source`
  does not, and carries line numbers and marks in its margin. Every editor
  verb works as on Qt and refuses in Qt's sentences (`ui.caret`,
  `ui.select_text`, `ui.replace_text` as one undo step, `ui.highlight_text`,
  `ui.mark`, `ui.gutter_press` and the rest). Enter, Tab, the arrows with
  Shift, Ctrl+Z and Ctrl+Y, a bracketed paste and the mouse (press, Shift and
  press, drag) edit as a person expects; Shift+Tab or Ctrl+Tab leaves.
  - `ui.copy` and `ui.clipboard` work in the terminal: the clipboard is the
    program's own, and a copy is also sent to the terminal (OSC 52).
  - `colors` reads the colours a part is drawn in, in the terminal too.
  - **In the terminal, a program's text into a field (`ui.write`, `ui.set`,
    a form filling it) fires `changed`**, and so does a program's change
    to a check, as Qt's do; an unset `max_length` reads 32767, as Qt's.
  - **Every GUI suite now runs on the terminal backend as well as Qt**, except
    run_ui_keys, which names why (`UI_SUITE_OFF_TUI`). 10 of the 14
    `examples/ui` programs run there; the other 4 are refused by name for a
    group the terminal lacks.
- **Dialogs, the file chooser and modal windows in the terminal**
  (`docs/tui_design.md` increment 5). `ui.inform`, `ui.confirm`,
  `ui.answer` and `ui.dialog()` draw and answer a box over the window; the
  chooser is the terminal's own, so the `tui` backend now has the
  `file_dialogs` group; `ui.open_modal` draws the window as a box over the
  one under it.
  - **`ui.open_modal` no longer needs the `windows` group** on any backend:
    a modal window is a dialog over its owner, not a second window. Only
    `ui.open` of a second window asks for `windows`.
  - Fixed in the terminal backend: a handler that closed its own window
    (`ui.close` from a menu item) freed it while the press was still being
    handled.
- **The terminal backend draws tables, trees, menus and tabs** (`docs/tui_design.md`
  increment 4). Added:
  - `table`, both held and `to ask`, which is asked only for the rows on
    screen;
  - `tree`, `choice` (its list drops below it), menus with submenus and
    checkable items, `popup`, `toolbar` and `status`;
  - `tabs`, `split`, `scroll` and `cells`.

  Keys: F10 or Alt+letter opens a menu, Ctrl+PgUp and Ctrl+PgDn turn
  pages, the arrows walk rows, and the mouse presses rows, captions and
  entries. Every handler connected to one event now runs, in order. Two
  of Qt's refusals that named a Qt class name the part instead:
  "`files` is a `table`, not a popup menu" and "`open_it` is an `item`,
  which has nothing to click".
- **Windows in the terminal: the `tui` backend** (docs/reference.md, *The
  terminal backend*; `docs/tui_design.md` increment 3). The same `window`
  declaration, drawn in cells, with:
  - `row`, `column`, `form`, `group`, `field`, `button`, `check`, `text`,
    `stretch()` and `separator()`;
  - forms bound, Tab and the mouse, and Ctrl-Q to close.

  Other parts are refused, naming the increment that draws them. **With no
  backend named, the first that can draw is used**: Qt when a display is
  reachable, the terminal otherwise. `--ui=tui` or `GBASIC_UI=tui` chooses by
  name. Two new window options come with it:
  - **`needs: ["docking"]`** makes the choice skip a backend lacking a group;
  - **sizes in characters**, such as `width: 40 columns` or `min_height: 12
    rows`. Qt converts them by its font, and a new backend member,
    `cell_size`, makes that 149 members.

  `ui.check` warns (2124) about a part with an icon and no label.
  `tests/run_ui_tui.sh`.
- **`term`: the terminal as a screen of cells** (`load term`; docs/reference.md,
  *Term Module*). Full-screen programs in a terminal, over SSH too, on our own
  layer rather than ncurses:
  - keys, the mouse, paste and resize as events, waited (`term.wait`) or
    watched (`watch(term.events)`);
  - a screen buffer whose `term.show` draws only what changed;
  - colour degraded to what the terminal has;
  - Unicode 16 widths for CJK and emoji.

  The terminal is restored on every ending: close, the end, an uncaught error,
  SIGINT, SIGTERM, SIGHUP and Ctrl-Z. Standard error written while the screen
  is up is shown after it closes. This is POSIX only; on Windows `term.can()`
  answers false. It is increment 1 of `docs/tui_design.md`, the layer the
  `tui` backend will stand on. `tests/run_term.sh`.
- **G-SQL over PostgreSQL's wire protocol: a design note** from captured
  client traffic (`docs/gsql_pgwire_design.md`, `research/pgwire/`). Nothing
  built.
- **`load` of a module that needs none says so.** `load xlsx` (or `money`,
  `ui`, `csv`, `zip`, ...) used to say "library not found: xlsx", which read as
  "this build has no xlsx". It now says "xlsx needs no `load`: it is part of
  gbasic, not a library file. Remove this line". It is still a refusal, and a
  name that is neither a module nor a library file still says "library not
  found" (DOGFOOD #10, struck).
- **`read_at` and `overwrite` at a position of exactly 2^63** are refused as
  too large, like every larger position. The bound let that one value through
  to the OS, which answered "Invalid argument" (found by clang 20).
- **`linger: 0` points at `close({ wait })`.** The owner stops a moment after
  the last `close` returns, so a program that will delete the database's
  directory closes with `{ wait }`, which answers once the owner has stopped.
  The reference now says so; the behaviour is unchanged.
- **G-SQL reads on more than one core.** A read still working after its
  first slice (a `GROUP BY`, a sort no index gives, an aggregate) is finished
  by a reader the owner forks, whose snapshot is the fork, while the owner
  serves everyone else. Four programs running a `GROUP BY` at once finished
  2.4x to 3.3x faster than sliced, and point reads beside them stopped
  waiting for slices. Answers are unchanged: 14 statements gave byte-identical
  rows forked and sliced. `GBASIC_GSQL_READERS` sets how many at once (the
  core count less two by default; 0 for none). Reads inside a transaction
  are still sliced. One read alone is about 15% slower forked
  (`docs/gsql_parallel_readers_design.md`, `tests/run_gsql_readers.sh`).
- **`pg.insert` and `odbc.insert`**: many rows in one call, the bulk load
  enterprise data work most needs. `pg.insert` goes through Postgres's `COPY`
  (14-22x a loop of `exec` here); `odbc.insert` uses parameter arrays (2x
  with SQLite3, 8x with PostgreSQL's driver). Both follow `gsql.insert`'s
  contract: an array of records, all or nothing, the refused row named by
  `error.details.index`. Every row names the same columns
  (`docs/bulk_insert_design.md`).
- **`gbasic --modules`** lists each part a build can leave out (`odbc`,
  `ui`, `tls`, ...), whether this build has it, and what it needs.
  `install.sh` now reports from it. It used to read `--capabilities`, which
  lists every module whatever the build has, so on a machine with no unixODBC
  it reported ODBC as built, and the first `load odbc` was refused (found on
  RHEL 10.3 by the gBASIC books). Since 0.12.0 renamed `qt` to `ui`, it would
  also have reported Qt as left out on every machine. Each row is held to what
  the binary does, in a full build and a lean one.
- **`install.sh` on RHEL, Alma and Rocky** names the command that enables
  CodeReady Builder (`crb`) when a package is left out, since unixODBC-devel
  is there and those repositories ship disabled. It names the command and
  does not run it.
- **The build prints no warnings on clang 20** (four before: two were the
  2^63 bound, one an unused counter in G-SQL's LSM, one Bison's unread
  `yynerrs`).

## 0.12.0 — 2026-11-18

**Read this first.** Two things change what an existing program sees. **The GUI
module is `ui`, not `qt`**, and a window speaks gBASIC's own words rather than
Qt's, so every GUI program needs `qt.` renamed and its Qt property names
replaced; each old name is refused with the new one to write. And **a name
after a G-SQL connection is a table** (`db.customer`), the start of a path.
Everything else is added: G-SQL **paths**, reading and writing tables as
`shop.customer[3].invoice` beside SQL; a GUI **backend table** that a second
toolkit can fill, with `ui.can`; recursion **about eight times deeper**; and an
interpreter **built optimised**, 1.3 to 2.2 times faster.

### What a program written for 0.11.0 sees differently

- **A name after a G-SQL connection is a table.** `db.timeout` used to be
  refused as an attribute that is not there; it is now a path to a table
  called `timeout`, refused when used if there is none (`max_recursion` is
  still the connection's attribute).

- **The GUI module is called `ui`, not `qt`.** Every `qt.` verb is now
  `ui.` (`ui.open`, `ui.read`, `ui.run`, …), `--capabilities` lists `ui`,
  and a window handle's methods are `ui`'s. The name says what the module is
  for, not which toolkit draws it, so a second backend can serve the same
  programs (docs/ui_design.md). There is no alias. A program still calling
  `qt.open` is told `the qt module is called ui since 0.12.0: write ui.open`,
  unless it loaded a library of its own called `qt`, which then owns the
  name.
- **A window speaks gBASIC's words, not Qt's.** A part's options,
  `ui.read`, `ui.set`, `ui.invoke` and a handler's event take one vocabulary
  that every backend shares (the reference's *Words*): `text` for
  `plainText`, `hint` for `placeholderText`, `press` for `click` and
  `trigger`, `on save.pressed` for `on save.clicked`, `chosen` (the selection
  moved) and `activated` (a row opened) for the item signals, and so on.
  Qt's own names are refused, each naming the word to write, and a window's
  options are now checked **at load time**, so a misspelling stops the
  program before it runs. A built window's handler says `event:` where it
  said `signal:`. Refusals name the part's word (`a \`button\` has no
  \`checked\``), never a Qt class.
- **A theme is a record.** `ui.theme({ bg, base, ctl, hi, fg, faint, line,
  sel, on_sel })` themes the whole application on any backend, and on Qt it
  moves the palette as well as the stylesheet, so lists and check boxes
  follow a dark theme. `colors` reads what a part is drawn in. A per-part
  `styleSheet` is gone: a part stands out with `emphasis: "outline"` or
  `"strong"`, a heading takes `bold: true` and `font_size`. `ui.theme(text)`
  still takes a Qt stylesheet, as Qt's own, and a part is `#name` in it.
  `ui.theme("")` clears either kind of theme, and it works on every backend,
  including one without stylesheets.

### What was added

- **gBASIC is built optimised.** Nothing set an optimisation level, so the
  tree and every release were compiled `-O0`; the default is now `-O2`
  (`make OPT=-O0` for debugging). Measured on six workloads with identical
  output: G-SQL 2.2x faster, recursion 1.9x, an arithmetic loop 1.5x,
  records 1.45x, JSON 1.4x, strings 1.3x. The four warnings `-O2` raised
  (three possible truncations, one false uninitialised) are fixed at their
  cause, checked on GCC 11, 13 and 15, full and lean.

- **Recursion goes about eight times deeper.** A gBASIC call took about 17 KB
  of C stack and now takes about 2 KB, so the recursion guard refuses near
  3 900 calls at the default 8 MB stack (it was 483) and 870 at 2 MB (it was
  108). The interpreter's busiest functions keep the locals of their rarer
  branches out of the frames every call passes through.

- **G-SQL paths, increment 1: a table read by path** (docs/gsql_paths_design.md).
  `shop.customer[3]` is the row's record or `unknown`; `shop.line[17, 2]` a
  key of two columns; `shop.customer[.city = "Rome", .active]` a result like an
  `sql` block's select, run when used, with `for each`, `query()`, `count()` and
  `sql()` (the statement it is, nothing run). A path is one SQL statement the
  owner writes from the catalog, every program value a parameter, rows in
  primary key order. Two pieces of grammar: `.name`, a column inside a path's
  brackets, and a list in brackets, `[a, b]`; each is refused elsewhere.
- **G-SQL paths, increment 2: steps across foreign keys.**
  `shop.customer[3].invoice` is a customer's invoices; `shop.invoice[11].customer`
  the invoice's customer, read as a record. A path is still one statement.
  One or many is decided from the foreign keys the connection holds and
  checked by the owner on every request, so keys that have gone stale cost a
  round trip (the new code `STALE`, handled for you), never a wrong answer.
- **G-SQL paths, increment 3: writing by path.** `shop.customer[3] = { email: v }`
  writes the columns named, and inserts the row by `INSERT`'s rules when a
  key of one table names none; `path.insert(rec)` answers the row as stored
  (through `shop.customer[3].invoice` the foreign key comes from the path);
  `path.delete()` answers how many. Each is one statement.
- **G-SQL paths, increment 4: columns in braces.** `shop.customer[3]{ name, phone }`
  reads those columns; braces before a step join:
  `shop.customer[3]{ id, name }.purchases{ item, price }` is a row per purchase
  carrying its customer's columns. A `{` right after a name or `]` with no
  `=`, compound assignment or comparison after its group is a path's; every
  other `{` means what it did.
- **The G-SQL cookbook has a Part 4, paths**: recipe 19 reads by path, each
  path printed beside the `sql` block it equals; recipe 20 writes by path.

- New words where a program needed one: `secret` (a password field),
  `default` (the button Enter presses), `clear`, `select_all`, `fit_columns`,
  `focused`, `fixed_width`, `shown_text` (a markdown part as rendered) and
  `direction` (which way a separator runs).
- **`GBASIC_UI` chooses the GUI backend** where a build has more than one.
  Today's builds have one, Qt, so it is chosen when the variable is unset.
  Naming a backend the build lacks is refused at the first verb that needs
  one (`GBASIC_UI names \`whisker\`, and this build has no such backend --
  it has: qt`); `ui.check`, `ui.can_display` and `ui.is_open` still answer,
  as they do on a build with none. Behind it, the module is one front
  (`src/modules/ui.c`) over a backend table (`include/ui_backend.h`, which
  states the event-loop contract a backend owes), so a second backend is a
  table and not a fork of the module.
- **`ui.can(group)` and `ui.backend()`.** What one backend can do and
  another may not is eight capability groups (`highlighting`, `docking`,
  `stylesheet`, `figures`, `file_dialogs`, `notebook`, `icons`,
  `windows`); `ui.can` answers whether this one has a group, and using a
  group it lacks is refused by name before anything is built, never by a
  part that does nothing. Qt has all eight, so no program's answers change.
  `GBASIC_UI_WITHHOLD="docking notebook"` takes groups away, to try a
  program against a smaller backend before one exists.
- **Paths that moved with the name:** the GUI examples are in
  `examples/ui` (was `examples/qt`), the cookbook is `docs/ui_cookbook.md`
  over `examples/ui_cookbook` (was `qt_cookbook`), and the GUI suites are
  `tests/run_ui_*.sh` (`run_qt_loop`, a probe of Qt itself, keeps its
  name).

---

## 0.11.0 — 2026-11-16

**Read this first.** This is the largest release so far: 550 commits over a
month, and **it changes answers an existing program gets**. The first part
below is what a program written for 0.10.0 may see differently; read it before
upgrading anything that runs unattended. The second part is what was added.
Every item names the section below that has the detail.

### What a 0.10.0 program may see differently

**Removed.** GTK and the `gi` bridge, with the `gui`, `gtk`, `gtkui`,
`gtkui_gtk`, `sourceeditor` and `datagrid` libraries. A GUI is a `window`
declaration rendered by Qt (*Recorded at release*, and the Qt sections).

**Different answers**, the ones most likely to matter first:

- **Every instant is UTC.** `now()`, `from_epoch`, `file_mtime` and a listing's
  `modified` answer UTC; `epoch(dt)`, `number(dt)` and `set_mtime` read UTC.
  Ask for local time by name: `now("local")`, `to_zone(dt, "local")`
  (*BREAKING: every instant is UTC*).
- **`unknown` is three-valued.** `unknown = 1` is `unknown`, not false, so
  `if x = v` with `x` unknown raises; write `not is_unknown(x) and x = v`
  (*Recorded at release*).
- **Decimal numbers are exact.** `0.1 + 0.2 = 0.3` is true, `round(2.675, 2)`
  is 2.68, and `x * 1.0` no longer makes a double (write `x * 1e0`). The
  database drivers bind exact numbers as exact (*Exact decimal numbers*).
- **Whole numbers are exact** wherever they arise: `file_size`,
  `floor`/`ceil`/`round`, `error.code`, positions from `process.run`,
  `byte_find` and xml, SQLite integers past 2^53, a `for` counter, and the
  deep comparison of arrays and records (several sections).
- **`serialize` writes version 3.** Old payloads still read; an exact 7 and an
  inexact 7.0 now serialize differently, so compare values with `=`, not
  their serializations (*Recorded at release*).
- **Regular expressions run on PCRE2**: the first alternative that matches
  wins (`a|ab` on "ab" is "a"), and PCRE2 is now required to build
  (*Regular expressions on PCRE2*).
- **`"\r"` and `"\f"` are a carriage return and a form feed**; write `\\r`
  and `\\f` for the two characters.
- **`exit(n)` ends the program from any depth**, where the rest of the calling
  function used to run (*the core half of the books' last gaps*).
- **Files and listings:** `read` of a `/proc` or `/sys` file returns its
  contents, not `""`; a listing labels a dangling link `unknown` and a FIFO or
  socket `other`, where both were `file`; a broken stderr no longer kills a
  program.
- **Spreadsheets and XML:** an xlsx date, time or percent cell comes back
  typed rather than as a serial number; XML attributes are keyed as written
  (`r:id`, not `id`); `xml.find` and `xml.find_all` reach every match.
- **Libraries:** `grid`, `consolidate`, `frame.write_csv`, `market.daily`,
  `ocr`, `camt`, `llm.from_response` and `ari` each moved an answer; their
  sections say how.
- **Smaller:** money that rounds to zero prints `0.00`, not `-0.00`;
  `--version` on a build that is not a tag reads `0.11.0+<revision>`; `./gbasic`
  inside its own source tree loads that tree's stdlib first; deep recursion
  raises error 1005 instead of crashing.

**Now refused**, where it used to run:

- `try` is a reserved word; rename a variable or function called `try`.
- A statement at the top level of a `library` (an assignment, a `print`):
  a library is declarations, and a loaded library is checked as a program is.
- A `watch` in a function on a global, which used to register nothing.
- A duration scaled to a fraction of a second: `(1 second) * 2.5`.
- `decode` of an object with a key written twice; a regex replacement naming
  a group that is not there; an XML entity declared in a DTD; `xml.text`
  of `unknown`.
- `frame.read_csv` on a row with the wrong number of fields (it padded it).
- `csv` and `zip` are native module names, so `load mylib as csv` is refused.
- Loading `finio_rates` needs libcurl; `process.start` refuses a `stdout:`
  that is not one of its four words; an LDAP host too long for an address.

**Messages reworded**, so anything quoting one verbatim must re-capture it:
the file verbs say "expects a path string or file reference"; `append`
names the `{file}path` form; `for each` lists "an array, a file, an sql block
or a csv source"; `pg.query` and `odbc.query` take "two to four arguments";
scrypt's memory refusal states the memory needed; a named watch outside its
scope explains the rule; `elseif` and `endif` name gBASIC's spelling. New
warnings: 2121 (an `sql` block never used), 2122 (`1 = "1"` is false), 2123
(a database timestamp's fraction dropped), 2112 (an exact decimal past 2^53).
`./tools/since-release.sh v0.10.0` lists every pinned message that moved.

### What was added

- **G-SQL, gBASIC's own database**: SQL with `sql` and `database` blocks,
  windows, recursive queries, cascades, upserts, `RETURNING`, savepoints,
  backups, dumps, and an owner process shared by every program using a
  database.
- **A GUI on Qt**: the `window` declaration rendered by Qt, with tables,
  trees, a code editor, menus, docks and dialogs, and `qt.capture` for
  pictures of a window.
- **Networking**: `net` (TCP, Unix sockets, TLS, UDP), WebSockets, client
  certificates on the web server, and MCP over Streamable HTTP.
- **The language**: typed variables (`x:number = e`), `try expr`, `wait until`,
  a watch scoped to its function, methods on handles (`h.verb()`), exact
  decimals, and recursion that raises rather than crashes.
- **Files, processes and formats**: `csv`, `zip`, PDF reading and embedded
  fonts, `mail.parse`, text encodings, `read_at`, scratch files, file
  metadata, `disk_space`, and a child's memory limit.
- **Cryptography**: SSH's primitives, and what verifying a SAML signature needs.
- **Business libraries**: `acctexport` for an outside accountant, ECB exchange
  rates, and the remaining gaps the gBASIC books found.
- **Ports and installation**: riscv64 and s390x pass the gate (on an Orange Pi
  RV and under QEMU), `./install.sh` builds and installs on Debian/Ubuntu,
  Fedora and Arch, and the build prints no warnings.

This is a minor release by the rule 0.6.1 set: things are added, removed and
reworded. Until 1.0.0 the language surface may still change between releases.

### The build prints no warnings, and six of them were defects (2026-11-15)

- A fresh clone built on gcc 11 printed 22 warnings, which a newcomer took for
  errors. Each is fixed at its cause, and six were pointing at real defects:
  - `--add-loads` never looked inside a counted `for`, a `do` loop or an
    `unwatch`, so a library call there got no `load` line (the statement
    walk had no case for them);
  - a numeric literal longer than 63 characters was cut to its first 63, so
    `1` and 69 zeros read as 1e62 while `number()` on the same text gave
    1e69; a literal of any length is now converted whole;
  - an LDAP host too long for the 1023-byte server address was cut to fit, so
    a connection went to a host that was not the one named; it is refused;
  - `--ast` printed an `unwatch` as an empty line and hung the next statement
    on it, and `--tokens` printed `excluding` and `intersecting` as UNKNOWN;
  - an xlsx refusal's name too long for its buffer was cut silently; it ends
    in `...` now, so a cut name cannot pass for a whole one.
- The rest: three functions nothing called, removed; helpers used only by Qt,
  libcurl, ODBC/PostgreSQL or xlsx guarded as their callers are; a bison
  destructor bison never applied; a vendored OpenSSH constant that is 32 bytes
  of data by design. Checked on gcc 11 and gcc 15, with every module and with
  all of them and each of them switched off. CI now fails on a warning, in the
  newest-compiler job and the 22.04 job, without `-Werror`, so a newer
  compiler cannot break the build for someone cloning it.

### `wait:` on gsql.connect and in a database block (2026-11-15)

- How long a connect waits for the database's owner to answer, or for one it
  started to say it is ready, was a fixed 10 seconds, and nothing could change
  it: an owner slow to open (a large recovery, slow storage, a loaded machine)
  was refused `NO_OWNER` while it was still coming up. `gsql.connect(path,
  { wait: seconds })` sets it, more than 0 and up to 3600, a number or a
  duration, as `gsql.close`'s `wait` is; a `database` block's head takes the
  same `wait:` as a literal. Found by s390x under QEMU, where an owner with its
  client under valgrind took longer than the 10 s. When the default runs out
  the refusal now names the option.
- A block head's `linger:` out of 0 to 86400 was SILENTLY the owner's default,
  where gsql.connect refuses it; a block head's `linger:` and `wait:` are now
  held to connect's ranges when the program loads, located at the block.
- When a connect gave up on an owner it had started, the process it forks to
  start one kept the program's streams for as long as it waited (10 s), so a
  `$(...)` capture or a pipe reading the program stayed open after the program
  had exited. That process gives them up now, as the owner always did.

### `./install.sh`: from a clone to an installed gbasic (2026-11-15)

- Debian/Ubuntu, Fedora and Arch: installs the packages gBASIC builds against
  (shown and asked first; Qt, being large, asked about separately), builds,
  installs under `~/.local` (`--system` for `/usr/local`), and runs a program
  that loads a standard library from outside the tree. `--minimal`, `--qt`,
  `--no-qt`, `--prefix`, `--no-install`, `--yes` and `--dry-run`. A package a
  release does not carry is left out and named rather than failing the whole
  install. `tools/deps.list` is the one list of dependencies and each
  distribution's package for them, shared with `tools/check-deps.sh`, which
  now names Fedora's and Arch's packages too. `tests/run_install_script.sh`
  holds the list to the Makefile both ways and checks every family's command;
  with `INSTALL_CONTAINER_TEST=1` it installs in fresh Ubuntu 22.04 and 24.04,
  Debian 12, Fedora 41 and Arch containers, where it found two wrong names
  (Fedora's zlib, Ubuntu 22.04's Qt SVG) the first version had passed.

### The s390x gate's second run (2026-11-15)

- `tests/portable.sh`'s scaled `timeout` is a shell function, so in
  `timeout ... & pid=$!` the pid was a subshell, and killing it left the real
  timeout and its command running for the whole scaled bound: run_net left
  five servers per run on s390x for over three hours. In a subshell the
  wrapper now runs the command behind it and passes TERM, INT and HUP to the
  whole tree below it; its shell fallback's watchdog sleep, which outlived a
  finished command in a pipeline and held the caller's pipe, is killed with it.
  run_portable holds both, and fails against the old wrapper.
- Bounds that were absolute and are now multiplied by `GATE_TIME_SCALE`: the
  TLS client's deadlines (run_net), the modal-dialog fixture's click, now
  gated on a file the suite writes after its control request (run_qt_dialog),
  the G-SQL lease timings with every bound stated in them (run_gsql_owner),
  stdin_lines' one-second echo bound, and ws_peer's socket, HTTP and
  websockets-library timeouts (run_websocket). run_inbox's readiness probe was
  a whole request under `curl -m 1`, each making its fixture spawn a worker and
  block, so on s390x all 300 timed out on a server that was up; it is a bare
  connect now.
- Failures that said nothing now say why: run_websocket's valgrind tier sent
  its peers' output to /dev/null, FAIL lines included, and exited 1 having
  printed only passes; run_net's TLS client tier and the G-SQL valgrind tiers
  (run_gsql_module, run_handle_methods) print the exit and the program's own
  stderr.
- run_text_encoding's oracle wrote plain `utf-16` with Python's codec, which
  writes the machine's order (big-endian on s390x); it writes it as gBASIC
  documents it, FF FE then little-endian, and the 4120 cases are now the same
  bytes on every machine.
- tests/qt.supp gains five s390x entries (a label's style sheet, a combo box's
  popup and model signals, a key typed into a line edit), each reproduced by
  tests/qt_valgrind_probe.cpp with no gBASIC and each value's origin in Qt's
  own construction; the probe reports nothing on x86.

### Recursion too deep for the stack raises instead of crashing (2026-11-14)

- A gBASIC call takes about 13 KB of C stack on x86 and nothing guarded it:
  recursion about 600 calls deep crashed the process with a segmentation fault
  at the default 8 MB stack (about 150 at 2 MB), with no message and nothing
  `on error` could catch. A call that would leave less than 256 KB of stack is
  now refused with error 1005, source `recursion`, naming the function and the
  stack size, and the program can catch it and go on. The depth reachable is
  measured, about 480 calls at 8 MB on x86 and about 100 at 2 MB, and stated in
  the reference.
- The same change found an out-of-bounds read: the frame array behind
  `error.trace` was written only for the first 256 frames while the depth kept
  counting, so a raise deeper than that read past the array and printed frames
  named `?` at 0:0. It is a ring now, and the innermost 64 frames are always
  real.

### Decoding measures the stack instead of assuming a frame size (2026-11-14)

- `decode`/`try_decode` refused a document past a depth cap derived from the
  stack limit at x86's ~247 bytes per level. s390x takes 518, so at a 2 MB
  stack the cap (4 096) sat past the crash point (~4 044) and a deep document
  SEGFAULTED there -- the remote crash the cap exists to prevent (a request
  body is decoded eagerly). The decoder now also measures the stack IN USE
  (from where `main` began) and refuses within 128 KB of the limit, which
  holds on any architecture and also counts stack the program already holds:
  on x86 a 3 500-deep document decoded 100 calls deep crashed at 2 MB and is
  now refused. Nothing moves at the default 8 MB stack. Embedded in another
  program, where the stack's start is unknown, the cap alone applies, as before.

### `deserialize` reads old payloads from a machine of either byte order (2026-11-14)

- `serialize` versions 1 and 2 wrote integers, doubles and date, duration and
  money structs in the WRITING machine's byte order and recorded nothing of
  it, so a payload written on x86 was refused as corrupt on s390x (the money
  suite's v1 fixture, on the s390x VM). `deserialize` reads a v1 or v2 payload
  in this machine's order and, only if that does not parse exactly, once more
  byte-swapped; everything that read before reads the same way, and a payload
  that parses in neither order is still refused. Version 3 is unchanged (it
  was always little-endian everywhere). `tests/serialize/other_order.py`
  writes a payload's other-order twin; the v1 and v2 twins are committed and
  read as their originals on both machines.

### `mail.parse` decodes encoded words written with no space between (2026-11-13)

- `=?utf-8?q?_?==?utf-8?q?M=C3=BCller?=`, encoded words with nothing
  between them, is now decoded (` Müller`) in unstructured headers and display
  names, where it was left as written. RFC 2047 says encoded words are
  separated by white space, but Python 3.13 and older fold headers into this
  form, and Python and other mail readers decode it; found by the Orange Pi
  RV's gate, whose Python is 3.13. Only a token made entirely of encoded words
  is read so: text glued to a word (`glued=?utf-8?q?a?=x`) is still left as
  written.

### The gate on real riscv64 hardware and on s390x (2026-11-13)

- First full gate on real riscv64 hardware (Orange Pi RV, StarFive JH7110,
  3.8 GB): 227 passed, the one failure the `mail.parse` change above. No
  wrong answer from gBASIC; what it found was the harness's:
- On a machine `GATE_TIME_SCALE` calls slow, suites built with AddressSanitizer
  turn LeakSanitizer off and say so (`premise_leak_scan`): its scan at every
  exit took seconds there, the G-SQL owner tiers end owners in bursts, and 958
  waiting processes held 3 GB until the board stopped answering.
- `run_gsql_store` starts its jobs within a memory budget (60% of
  MemAvailable, each job at its measured peak) instead of all at once: its
  store tier needs 5.6 GB together even on x86, so any machine with less
  failed, and the 3.8 GB board stopped answering.
- `owner_test`'s reply bound and `repl_pty.py`'s total timeout scale with
  `GATE_TIME_SCALE` (only the total: scaling its idle and quiet windows as
  well put 15 s of waiting into the tier that measures the editor, and its
  linear-redraw ratio read 39.55x on the Orange Pi RV); `run_outline`'s 20 s pathology ceiling scales rather than
  skips; the `lifetime` turnover floor is 2 on a slow machine.
- `sql_owner_test` waited on a detached owner with `waitpid`, which fails
  (ECHILD) for a process that is not your child, and read an uninitialised
  status: 0 on x86 by luck, 127 on riscv64. It now waits for the process to
  be gone, with SIGTERM sent while a client is still connected (with none, the
  owner leaves on its own and the check passed with the kill deleted).
- s390x's valgrind found the SQLite3 ODBC driver (Debian 0.99991-2) reading
  an uninitialised value in `SQLColumns` when no column pattern is given, as
  `discovery` gives none. `tests/odbc_driver_probe.c` now makes that call too,
  from plain C with literal arguments, which reproduces it; `tests/odbc.supp`
  suppresses it narrowly (innermost frame inside the driver), and the probe's
  deliberate caller defect is still reported under it.
- `run_gsql_key`'s checker read serialize v3's little-endian double with a
  `memcpy` into a host double, byte-swapped on s390x, and classified values by
  converting doubles outside `long long`'s range (undefined; x86 and s390x
  answered differently): 8 false mismatches there. Fixed, both machines now
  agree exactly (180 values held to their bytes, 234 204 checks, 0
  mismatches); the key encoding itself was right on big-endian throughout.
- `run_gsql_module`'s capture check asks whether the owner is still lingering
  when `$(...)` returns, rather than whether it returned in 2.5 s: the program
  alone took 2.8 s on s390x, and a scaled bound would have hidden a 3 s hold.
- `run_gsql_owner`'s churn bound is 8 s on a slow machine rather than 2 s:
  it separates an ordinary open from a client sitting out its whole 10 s wait,
  s390x opened in up to 2.5 s, and a bound scaled past 10 s would hide it.
- `run_http`'s NO_WATCH and `run_inbox`'s no-watcher control compare against
  a baseline run whose request or reply takes 0 s, instead of "under 1500 ms",
  which start-up alone exceeded on s390x. A program that waits for the reply
  or the request still fails it (measured). `run_http`'s server waits scale by
  at most 10, keeping every request inside the clients' 30 s timeout (40 s at
  100x timed out), and the incremental-read tier's chunks are spaced by it.
- On the s390x VM valgrind reported "conditional jump on uninitialised value"
  inside Qt's own text shaping, layout sizing (forms, grids, menu bars, tab
  bars), line editing, image scaling and raster filling under every Qt suite.
  `tests/qt_valgrind_probe.cpp`, windows built as gBASIC builds them with no
  gBASIC in them, reproduces every one, and `--track-origins` put every value
  in a Qt allocation; nothing was an invalid read or write. `tests/qt.supp`
  suppresses them (22 entries, each named by the Qt function involved), and
  only on s390x (`tests/valgrind_tier.sh`), since there it would also hide
  uninitialised text passed into Qt; x86 keeps the full check. The VM's
  "fixture wrote to stderr" was Qt's warning about a `C` locale: ssh forwards
  `LC_*=en_US.UTF-8`, which the VM has not installed, so runs there need
  `LC_ALL=C.UTF-8`.
- Also: `run_net`'s TLS floor counts the expired-certificate checks only where
  openssl can make one; `run_http`'s concurrency waits scale; `run_portable`
  clears the scaled `timeout` an outer gate exported; `run_absence` uses
  `match()` as POSIX awk has it (mawk, Debian's default, refused gawk's form).
### Windows: the worker pool, process.start's streams and limits, TLS (2026-11-12)

- **`web.pool` and `server` blocks with `workers:` above 1 run on Windows.**
  Workers get the listener by handle inheritance. `webserver.inherited()`
  reads `LISTEN_SOCKETS` and checks that its parent is the process named in
  `LISTEN_PARENT`. A worker drains on `process.stop`'s Ctrl-Break.
- **`process.start`'s `stdout:`/`stderr:` (`"null"`, `"inherit"`, a file) and
  `limits: { memory }` work on Windows.** A file is appended to at the handle,
  which MSYS2/Cygwin programs cannot write through. The memory limit is the
  child's Job Object limit, and `peak_memory` is its peak working set.
- **TLS on Windows**: the webserver and `net` terminate and make TLS
  connections. A refusal whose alert is followed by a reset reads as `reset`
  there, because Windows discards the alert when the reset arrives.
- **`net`: closing a TLS connection behind a slow reader now sends
  close_notify** once the send buffer has room, on every platform. It was
  dropped when the kernel's buffer was full, and the peer saw a truncation.

### `GATE_TIME_SCALE`: the gate on a slow machine (2026-11-11)

- `GATE_TIME_SCALE=N tests/run_all.sh` multiplies every `timeout` bound in the
  suites (and the gate's own per-suite limit) by N, the `-k` grace with it, so
  a hang is still caught and only the patience changes; tiers that assert an
  absolute speed measured on x86 (the xlsx 1200 ms ceiling, fake's 60 s and
  90 s, G-SQL's commits per sync, the kernel keepalive timers' remaining
  seconds) skip and say what went unjudged. For riscv64 under QEMU, about 48x
  slower than x86, where 13 of the first gate's 29 failures were time alone.

### What the riscv64 port found (2026-11-11)

gBASIC built cleanly on riscv64 (Ubuntu 24.04 under QEMU) and gave no wrong
answer. The full gate there found these, each fixed here:

- **A crash in a selection handler that refreshes, on every platform.** A table
  shrunk by the program under its selected row, with a selection handler that
  refreshes it, crashed in `setRowCount` every run (x86 too). Qt announced the
  lost selection from inside the rows' removal and the handler changed the
  table in the middle of it. The tree had the same shape (`qt.refresh` from its
  own selection handler); Qt 6.10 survived it and 6.4 crashed. Both now announce
  the lost selection once the rows are gone, so a refreshing handler hears each
  change and no longer recurses (8 calls where it was 68). And `qt.select` on a
  tree makes the selection with Qt's signals held and announces it once Qt is
  done: a handler run from inside `setCurrentItem` that refreshed the tree
  removed the row Qt was making current, and 6.4 crashed in Qt's own handling
  (19 of 20 runs on riscv64). The handler still runs before `qt.select`
  returns.
- **`qt.set(..., "icon", file)` accepted a file that is not an image on Qt 6.4**:
  `QIcon` is lazy, and whether it says so is Qt's version's. It is asked of the
  file's contents now (`QImageReader`).
- **A reordered box read its old positions on Qt 6.4** until the next event;
  a reorder now lays out at once, as a drop already did.
- **The test harness:** Qt suites on a build with Qt and no
  KSyntaxHighlighting (Ubuntu 24.04 has no KF6) skip what needs it, by the
  build's own link line; C++ probes link what the build linked; G-SQL's
  sanitizer probes run their program (GCC 13's ASan cannot start one under a
  riscv64 sv48 kernel) and fall back to UBSan; `sql_parse.c`'s test links
  `-lm` (x86 inlines `floor`); tiers that needed `zip` or `/usr/bin/time` say
  so; the xlsx shape tier no longer passes on runs that failed; the mail
  checker accepts Python 3.12's one header-fold difference.
- **`tools/check-deps.sh`** lists every library the Makefile probes (it had
  lost PCRE2, which is required, and six optional modules) and reports drift.

### A scan fed through sideways (book gap G66, 2026-11-10)

- **`pdf.read_page(..., { ocr: true })`** carries the turn `ocr` found as
  `scan_rotation` and `scan_rotation_confidence` (`rotation` stays the PDF's
  own `/Rotate`), and answers a turned scan **as read**: its words, pictures,
  `width` and `height` in the upright page. A quarter-turned scan's words had
  been scaled on the wrong axes. Every page now carries `units: "points"`.
- **`ocr.read_page`** turns word boxes about the picture's own size rather
  than the words' extent, which had moved every box on a sideways page by its
  margin (19 pixels on the suite's fixture), and answers `width`, `height` and
  `units: "pixels"` for the page as read.
- **`ocr.grid`**'s skew refusal names the page's own units: points on a page
  from `pdf`.

### Accounting exports for an outside accountant: `acctexport` (2026-11-10)

- **`stdlib/acctexport.bas`**, a companion to `finio` (why not part of it:
  docs/accounting_export_design.md §2). An application's customers, invoices
  and credit notes with their lines, payments with their allocations, refunds,
  processor fees and payouts become files under an explicit **target profile**:
  `general` (one CSV per record type and link, a README, nothing lost),
  `qbo.invoices`, `qbo.bank`, `xero.invoices`, `xero.credit_notes`,
  `xero.bank` and `qbd.iif`. Each batch carries a **manifest**: batch id,
  profile and version, every file's rows, bytes and SHA-256, every record and
  where it went, counts and totals by type and currency, what was skipped and
  every accepted loss. Output is deterministic.
- **Researched from the vendors' own pages** on 2026-11-10, with the sources and
  dates in each profile's registry entry (checked by
  `finio.check_registry_entry`): QuickBooks Online's invoice import (1,000 rows,
  100 invoices, no negative charges, US sales tax refused) and bank upload;
  Xero's invoice, credit note and bank statement imports; Intuit's IIF Import
  Kit for QuickBooks Desktop. Payments, refunds and payouts are not file
  imports in QuickBooks Online or Xero; they go as bank or clearing-account
  statements. Gaps are recorded in the design doc.
- **Validation before anything is written:** line amounts against quantity x
  price - discount under the application's declared rounding, totals, currencies,
  allocations against what is left of an invoice, refunds against their payment,
  payouts against their payments less refunds and fees, a payment paid out twice.
  Every export is classified representable, lossy or impossible; a lossy one is
  refused unless each loss is named, an unsupported record type unless it is
  skipped by name, and a missing account, tax or item mapping always. No account,
  tax treatment, conversion or journal entry is invented, and the manifest says
  the files were generated, not imported.
- New suite `tests/run_acctexport.sh`: 51 semantic checks; a layout tier where
  Python's csv and decimal hold 13 rendered batches to the documented layouts and
  hand-worked amounts (24,038 checks), optionally against Intuit's own kit files;
  determinism; two runnable examples; the cookbook's every block quoted from
  them; valgrind. 25 perturbations each went red; the one that first stayed green
  (Xero dates written month-first) produced checks on date values, not shapes.
  Nothing has been imported into a vendor's product.

### Studio's notebook, part 3: mcp content blocks, stdin in the loop (2026-11-10)

- **`mcp.content([mcp.text(t), mcp.image(bytes, mime_type)])`** (§0.38 D2):
  a tool answers an image as well as text, sent as MCP's own content array;
  `mcp.call` adds `blocks`, images decoded to bytes, when a reply holds a block
  that is not text (a text-only result keeps its shape). Dispatch by name was
  already there: a tool's `fn` runs as a method of its entry, so `this.name`
  names the tool.
- **`watch w(stdin.lines)`** (§0.38 D3): standard input's lines delivered by
  the event loop, one per delivery, with `stdin.closed` at the end, so a program
  waiting for its input keeps serving everything else -- under `qt.run()`, a
  window keeps working. New suite `tests/run_stdin_lines.sh` (a python3 driver
  is the oracle: 3,000 lines of every kind, a slow writer, a window driven from
  stdin while a timer fires); 7 perturbations, each red.
- **Reworded, deliberately:** the refusal of a watch in a function on a global
  lists `stdin` among the event sources; tests/watch_scope/scope_test.bas and
  the golden tests/negative_watch_named_scope.err pin it and were updated.

### Studio's notebook, part 2: blocks, folds, a markdown part (2026-11-10)

- **`qt.blocks(win, part, items)`** (§0.38 A, B3): content shown between a
  `source`'s lines -- `text`, `table`, `image` (PNG or SVG, by path or bytes)
  and `markdown` -- replacing the whole set, reconciled by `id` so an unchanged
  block keeps its widget. **None of it is document text**: plainText, the undo
  stack, the modified flag, the revision, the caret and the line count do not
  move (a C++ probe linking the real backend measures each). A block follows
  its line through edits, stays under the second half of a split line, moves
  with a line joined onto the one above, and is dropped when its line is
  deleted or emptied. `max_height`, `collapsed` and `covers` (drawn over its
  line rather than under it); `qt.blocks(win, part)` reads back what Qt holds
  now, line included. Blocks follow the editor's palette, so a dark editor's
  are dark.
- **The `block` event** on a `source`: a click on a block, its collapse
  control, or a link in a markdown block (never followed); `qt.block_event()`
  answers `{ id, action, target }`, and `qt.block_press` drives it.
- **`qt.fold(win, part, ranges)`** (B2): folds that keep their first line and
  hide the rest, layout only, anchored through edits; a fold that hides the
  caret's line moves the caret to its first line.
- **A `markdown` window word** (B4): a read-only rendered-prose part, set with
  `qt.set(win, part, "markdown", text)`; a link is the `link` event, read with
  `qt.link()`, and never navigates. `qt.link_press` drives it.
- **Found while building it:** QPlainTextEdit recomputes its scrollbar's range
  only when the line count changes, so with blocks in the text the end of the
  document could be unreachable (`caret_to(40)` scrolled six lines and stopped
  short). The layout now announces a size change on every relayout.
- `tests/run_qt_notebook.sh` grows a blocks tier (55 checks), the C++ probe
  (20 checks), block pixels (an SVG image block drawn; a dark editor's block not
  a white box) and valgrind over both fixtures. 17 perturbations, each red; one
  that first stayed green (anchoring by the line's start rather than its end)
  produced the split-line check.

### Studio's notebook, part 1: comments, figures, themes (2026-11-10)

Asked for by gBASIC Studio (docs/qt_gui_design.md §0.38): a `.bas` file that
reads like a notebook. Every ask was measured first with an offscreen probe
(29 checks); all are feasible. This is the first batch.

- **`source_comments(text)`** (B1): every comment run the parser read, as
  `{ start_line, end_line, start_column, start_offset, end_offset, text, raw,
  trailing }` in `{ ok, comments, diagnostics }`. It parses with the lexer's
  own comment reader recording, so a `'` in a string or an `sql` body is not a
  comment. Suite `tests/run_source_comments.sh`: 22 checks by hand, and a
  corpus tier over all 1,544 `.bas` files in the tree (each comment is exactly
  its bytes; blanking them all leaves `source_outline`'s answer unchanged;
  every comment line is reported), 65,687 checks.
- **Fixed: a column after a `{modifier}` was one too far right.** The lexer
  counted the `{` twice, so every token after `x {date}= ...` or `{USD}"2"` on
  a line (and every diagnostic pointing at one) was a column off. Found by the
  corpus tier above. No golden pinned such a column.
- **`qt.render_svg(svg, file, { width, height, scale })`** (C): an SVG as a PNG
  for print, on white, no alpha, the same bytes twice on one machine, its text
  antialiased in gray. Built on QtSvg, a new optional dependency riding Qt's
  switch (`HAVE_QT_SVG`).
- **`theme:` names a KSyntaxHighlighting theme** (D1): one it ships
  (`"Printing"` is a gray one) or one in `themes/*.theme` on the syntax path;
  an unknown name is refused with the near miss or the list.
  `qt.highlighting` now answers the theme the highlighter holds.
- **Measured, not changed:** `qt.capture` draws widget text with subpixel
  antialiasing, so glyphs have colour fringes (467 coloured pixels in an
  editor whose theme is gray throughout); drawing into an image with alpha does
  not change that for `QWidget::render`. Recorded for Studio's print figures.
- New suite `tests/run_qt_notebook.sh`: 25 checks plus 11 pixel checks by
  PIL, valgrind; 16 perturbations across this batch each went red.

### BREAKING: every instant is UTC (2026-11-10)

- **`now()` returns UTC**, and so do `from_epoch(n)`, `file_mtime(f)` and a
  directory entry's `modified`. **`epoch(dt)`, `number(dt)` and
  `set_mtime(f, dt)` read a datetime as UTC**, and **`zone_offset(dt)`** is
  the system zone's offset at the instant `dt`. All of them were the system's
  LOCAL time, while `{datetime}"…-05:00"` was converted to UTC; a program
  holding both was wrong by the machine's offset and nothing said so. Matthew's
  ruling: store UTC, convert at the edges. Civil values (dates, calendar
  rules, all-day values) are unchanged.
- **`"local"` is a zone name** for the system's own zone, in `now`,
  `to_zone`, `from_zone`, `zone_offset`, `zone_resolve` and `epoch(dt, zone)`.
  `to_zone(dt, "local")` is how a stored time is shown to a person here;
  `now("local")` is the wall clock; `{day}= now("local")` is today on this
  machine's calendar (`{day}= now()` is today in UTC).
- **`pg` sends a datetime parameter with `+00`**, so a `timestamptz` column
  stores the same instant whatever the session's zone; a `timestamp` column
  ignores the offset (both measured against PostgreSQL in America/New_York).
- **`mail.compose` takes `zone:`** for the zone its Date header is written in
  (default `"local"`), and `mail.format_date(when [, zone])` reads `when` as
  UTC. A date read by `mail.parse` now goes through `compose` unmoved.
- **What to check in a program:** anything that shows `now()` or a file time
  to a person (it now reads UTC; use `to_zone(..., "local")`); `{day}= now()`
  used as "today" (it is UTC's today); and anything that stored `now()` as
  text before this change and compares it with `now()` after (the stored
  values are local, by the old offset). `epoch(now())`, `epoch()`, and
  durations between two `now()`s are unaffected.
- New suite `tests/run_utc_clock.sh`: the same program under five TZ settings
  (UTC, New York, Kolkata, Chatham +13:45, St John's -03:30), the system
  offset held to Python's zoneinfo, file times to `stat`, a block that must
  print identical bytes in every zone and whose instants are Python's, a
  source tripwire that local time is read only by the zone helpers, and
  valgrind. Six perturbations (each piece put back to local, `"local"`
  refused) each went red.
- **Rebaselined, deliberately:** `examples/datetime_zone_test` (its checks
  pinned the old local reading; they now pin UTC and `"local"`, 8 checks to
  9) and `tests/smtp/refusals.out` (compose's field list names `zone`).

### Reading a received message: `mail.parse` (book gap G59, 2026-11-10)

- **`mail.parse(raw)` reads a message's bytes** into its headers (unfolded,
  RFC 2047 encoded words decoded), `from`/`to`/`cc`/`reply_to` as
  `{ name, address }` with groups opened, `subject`, `date` (the instant in
  UTC) and `date_offset` (the writer's), the ids, every leaf part with its type,
  charset, disposition, filename (RFC 2231 sections and charsets, or encoded
  words), transfer encoding undone (`body`) and text in UTF-8 (`text`), a
  `message/rfc822` part read as a message, and `text`/`html`: the parts a
  person would read, chosen by the rule Python's `email.message.get_body`
  applies. A `format=flowed` text is unflowed in `m.text`.
- **Nothing in a received message raises.** What could not be read is a
  sentence in `problems`, naming the part, and the rest is still read; a text
  that cannot be decoded is `unknown` with its bytes kept. Charsets read:
  us-ascii, utf-8, iso-8859-1, windows-1252, utf-16. Others (koi8-r,
  iso-8859-2, the CJK sets) are named as not read.
- **`mail.unflow(text [, delsp])`** (RFC 3676), **`mail.own_text(text)`**
  (the text above a quotation, naming the convention it cut at and any
  unquoted lines below the cut), **`mail.header(m, name)`** and
  **`mail.headers_named(m, name)`**.
- **Where Python and the RFCs part, the RFC is followed:** white space
  between adjacent encoded words in a display name is dropped (RFC 2047 6.2;
  Python keeps a space, "Anna Kowalsk a"); trailing white space on a
  quoted-printable line is deleted, so `= ` ending a line is a soft break
  (RFC 2045 6.7; binascii keeps both); a two-digit year 50-99 is 19xx
  (RFC 5322 4.3; Python makes 50-68 20xx).
- **A zone question, ruled the same day:** `mail.compose` read its `date` as
  the system's civil time while `parse` answers UTC. Matthew ruled that every
  instant is UTC (the entry above), and compose now agrees.
- New suite `tests/run_mail_parse.sh`: by hand from the RFCs (135 checks,
  every problem parse can report), and Python's `email` package reading the
  same bytes for 1200 messages made per run (half written byte by byte, half
  by Python's EmailMessage; the generator refuses a corpus missing any of the
  40 forms it claims), about 43,000 checks; valgrind. 29 perturbations of
  `stdlib/mail.bas` each went red; two of the first ones hung, and one of
  those was a real hang (a quoted parameter ending in a lone backslash), now
  fixed and checked.

### Embedded fonts in gpdf (book gap G58, 2026-11-10)

- **`gpdf.font_file(path [, { name, index }])` reads a TrueType font**, and
  `gpdf.set_font(d, font, size)` sets text in it. The PDF carries the font
  subset to the glyphs drawn (and every glyph a composite is built from) as a
  Type0/CIDFontType2 font with a ToUnicode map, so a statement can name a
  customer in Łódź, İzmir or Новосибирск and the text extracts as written.
  `text_width`, `wrap`, `paragraph`, `table`, `number_pages` and `svg` text all
  measure with it; `representable(s, font)` asks the font.
- **Refused by name, as WinAnsi's characters are:** a character the font has no
  glyph for; one from a script that needs shaping (Arabic, Hebrew, the Indic
  scripts and their neighbours), which drawn a glyph at a time prints a wrong
  word; a control character; CFF (`.otf`) outlines; and a licence that forbids
  embedding. Kerning is not applied.
- **The WinAnsi refusal's wording changed** to point at `gpdf.font_file`
  instead of saying embedded fonts are a later phase. No golden pins it.
- **Document information strings mended.** `title`, `author`, `subject` and
  `creator` went into the PDF as WinAnsi bytes, but the Info dictionary is
  PDFDocEncoding, which differs at 0x80-0x9F: a title `Price €9 — net` read as
  `Price •9 Š net` in a reader's document properties (pdfinfo, measured). Such
  strings, and any WinAnsi cannot write, now go as UTF-16BE.
- New suite `tests/run_gpdf_font.sh`: a fixture font made per run by fontTools,
  each drawn glyph's outline, advance, bearing and width held to the original
  font after mupdf rewrites the PDF, every codepoint U+0000-U+2FFF looked up
  through cmap formats 4 and 12 against fontTools, three readers, and
  pdftotext giving back what was asked for.

### scrypt is allowed the memory its cost needs (Transward §12.1, 2026-11-10)

- **`scrypt` at the recommended `n = 65536, r = 8, p = 1` raised** "scrypt
  derivation failed (cost likely exceeds the memory limit)": OpenSSL was given
  no limit and used its own 32 MB, and that cost needs 64 MiB. It is now
  allowed `128 × r × (n + p + 2)` bytes. A cost that cannot be had is still
  refused, with a new message naming the memory it asked for:
  `tests/negative_scrypt_over_memory.err` is rebaselined, and its cost moves
  from the RFC's 1 GiB vector, which now derives, to 1 PiB.

### disk_space(path) (Transward §11.1, 2026-11-10)

- **`disk_space(p)` answers `{ total, free, available }`** for the filesystem
  holding `p`, in exact integer bytes. `available` is what an unprivileged
  writer may still use, and `free` also counts root's reserve. A capacity
  monitor ran `df` once per path per sweep for this, and there is no `df` on
  Windows.

### A readable worksheet, and zip.write (book gap G55, 2026-11-09)

- **`xlsx.set` and `xlsx.set_formula` take `{ format, bold, fill }`.** Each
  changes only what it names, starting from the cell's own style: a heading
  made bold keeps its number format, and a money value written into a bold cell
  stays bold. `fill` is six hex digits (`"D9D9D9"`) or `"none"`. `set_formula`
  took no options before, so a `SUBTOTAL` over money cells could only be
  `General`.
- **A behaviour change on `set`:** a typed value, such as a date or money,
  written into a cell that already had a style used to move the cell to a plain
  style showing that format, which dropped bold and anything else the old style
  had. It now keeps the rest of the cell's style. A workbook with no `fonts` or
  `fills` (both optional) gets them made when they are first needed.
- **`xlsx.column_widths(wb, sheet, widths)`, `xlsx.freeze(wb, sheet, rows,
  columns)` and `xlsx.filter(wb, sheet, range)`**, each replacing what the
  sheet had: `freeze(.., 0, 0)` and `filter(.., "")` take theirs off. A filter
  is also written as the sheet's hidden `_xlnm._FilterDatabase` name, as Excel
  writes it.
- **`zip.write(f, members)`** writes a ZIP holding `{ name, data }` members, in
  order. The same members give the same bytes, because every member is dated
  1980-01-01. It refuses what `zip.extract` would refuse, and anything needing
  ZIP64.
- Fixed along the way: re-reading a workbook's sheets after an edit (as
  `add_sheet` does) appended its defined names a second time. Nothing could see
  that until a name could change; `filter` changes one.

### gpdf.save returns nothing; an error's code is exact (2026-11-09)

- **`gpdf.save(doc, path)` returns `nothing`.** It returned the bytes
  written, so the ordinary statement drew a 2101 warning about a dropped
  update. **`n = gpdf.save(...)` still runs, but `n` is now `nothing`**; the
  size is `file_size(path)`.
- **`error.code`, `error.line` and `error.column` are exact integers**, and so
  are `warning`'s, and a trace frame's `line` and `column`. Transward carries a
  native engine's result codes as error codes into a G-SQL `integer` column,
  which refused them as inexact.

### A broken stderr no longer kills a program; process.start's stdout: and stderr: (2026-11-09)

- **A diagnostic can no longer kill a program.** With SIGPIPE at its default,
  a warning or note written to a stderr whose reader had gone killed the
  process (exit -13, mid-run). Transward met the risk in a detached child.
  Now only a broken *stdout* ends a program by SIGPIPE, so `| head` behaves as
  before. A write to stderr, or to a child's stdin, fails instead, and the
  program goes on.
- **`process.start` takes `stdout:` and `stderr:`**: `"pipe"` (the default),
  `"null"`, `"inherit"`, or a file such as `{file}"run.log"`, which is
  appended to. A bare string other than those words is refused. (On Windows
  only `"pipe"` was taken until 2026-11-12, above.)

### Reading a PDF: `pdf` (book gap G54, 2026-11-09)

- **`stdlib/pdf.bas`** reads a PDF's pages over poppler's programs, the
  poppler-utils package, which it runs rather than links. It offers:
  - `pdf.info`: the page count, title and producer, and each page's size;
  - `pdf.read_page` and `pdf.read`: words with positions, and the pictures
    on each page with their places;
  - `pdf.text`: a page's text laid out as printed;
  - `pdf.image`: a picture taken out as stored.
- **Every page says how it was read**: `text`, `scan`, `ocr` or `blank`.
  OCR runs only with `{ ocr: true }`, through the `ocr` library.
  Its words come in `ocr.read_page`'s shape, so `ocr.grid` lays out a PDF
  page as it does a scan.
- **The awkward pages:**
  - A searchable scan's text layer is named as a layer, and is set aside
    when the picture is read.
  - Small pictures are listed and never read.
  - Two page-sized pictures are refused, as a value.
  - A damaged file is a value carrying poppler's own words.
- **A library found twice is one library.** A stdlib library loading a sibling
  by name warned `[2103]` "ALSO FOUND and not used", naming the same file
  under two spellings, and then also named the installed copy.

### A whole number is exact: file_size, floor, ceil and round (2026-11-09)

- **`file_size` answers an exact integer**, as `len` and `byte_count` do. It
  answered a double, which a G-SQL `integer` column refuses.
- **`floor`, `ceil` and `round` to no places answer an exact integer**, from
  an inexact or decimal number too, up to 2^53. Past 2^53 the answer stays a
  double. This is the way to make a whole inexact number exact:
  `round(x)` goes into an `integer` column. `round(x, places)` is unchanged.
  One consequence: `floor(a / b)` is exact, although `/` is not. It is right
  whenever `a` and `b` are below 2^53.
- The integer column's refusal says that floor, ceil and round answer an
  exact integer.

### xml paths reach every match; a library's top level is declarations (2026-11-09)

- **`xml.find_all` answers every element a path reaches**, in document order.
  `xml.find` answers the first of them. Both used to follow only the first
  element at each step but the last, so `find_all(d, "s/n")` missed the `n`
  under every `s` but the first, and `find` missed an `n` that only a later
  `s` held. A path of 1024 bytes or more, or more than 64 steps, is refused,
  where it used to be cut short in silence.
- **A statement at the top level of a `library` block is refused** when the
  library is loaded, at its own line: an assignment, a `print`, a `watch`, an
  `if`, or a `function obj.f()` attached to a value. A library's body is
  `load`, `function`, `modifier`, `database` and `sql`. These statements used
  to be skipped in silence, so `counter = 5` there left a function that read
  `counter` with "undefined variable". Every library in `stdlib/` still loads.

### Errors in place of plausible answers: xml and durations (2026-11-09)

- **`xml.parse` refuses an entity a DTD declares, when it appears in text.**
  The entity is still never expanded, as a defence against XXE and
  billion-laughs attacks. The reference used to be dropped, so `<a>&y;</a>`
  read as an empty `<a>`. Now the parse raises, naming the entity and its line,
  and so do `xml.parse_file`, `xml.read` and `xml.subtree`.
- **`xml.text` of `unknown` raises.** `unknown` is what `xml.find` answers when
  nothing matched, and `xml.text` used to answer `""` for it, so a miss read as
  an element with nothing in it. It also raises, naming the kind, for anything
  that is not an element or a text child. **A program that read a missing
  element as `""` through `xml.text(xml.find(...))` now raises**: check the
  find with `is_unknown` first. `stdlib/insiders.bas` and `ownership.bas` have
  been changed to do that. Rebaselined golden: `examples/xml_form4_test.out`'s
  last line, `text_of_unknown=[]`, is now `text_of_unknown_raises=true`.
- **`-d` negates a duration**, field by field, so `-(90 minutes)` is
  `-90 minutes`. It used to be refused as not a number.
- **A duration scaled to a fraction of a second is refused.** `(1 second) * 2.5`
  used to answer `3 seconds`, silently; now it raises, saying to round the
  seconds first. `(1 hour) / 7` raises the same way. `(1 hour) / 3` is still 20
  minutes.

### G-SQL stores durations (Matthew's ruling 2026-11-08)

- **A `DURATION` column** holds a duration as given, field for field:
  `24 hours` comes back as `24 hours`, not `1 day`. Text stored into one is read
  in the form a duration prints in (`'1 month 14 days 1 minute 30 seconds'`), and
  so is `CAST(... AS DURATION)`; a number is refused, having no unit. A duration
  may be stored inside a record as well. `DUMP TO` writes one as
  `CAST('<text>' AS DURATION)`, and a restore puts back the same bytes.
- **It is never keyed**: a primary key, `UNIQUE`, an index, `GROUP BY` and
  `DISTINCT` refuse it, because `1 month` has no order against `31 days`. The
  refusal says to keep its `total_seconds` in a number column beside it.
  `=`, `<` between exact durations, arithmetic and `ORDER BY` work, as gBASIC's.
- **`dbframe.schema` gives each column's gBASIC `kind`** (`date`, `datetime`,
  `time`, `duration`, `money(USD)`, `boolean`, `number`, `text`) beside its
  SQLite `type`, and **`dbframe.gsql_create_sql(table, df)`** writes a G-SQL
  `CREATE TABLE` from it, so a date column is advised as `DATE` rather than
  `TEXT` (the books' Chapter 6). A whole number is `number`: a G-SQL integer
  column refuses an inexact whole value, which a sheet's numbers can be.
- `INTERVAL` is refused as a type, naming `DURATION`. An older build refuses a
  table with a duration column as `CORRUPT` (it is not) and serves the others.
- The "grouped or made DISTINCT" refusals said a kind had "no single equality
  G-SQL can key", which was false of a duration; they say "G-SQL has no key for
  it" now. `gsql_storage_design.md` §3.2's claim that `1 day` and `24 hours` are
  not `=` is corrected: they are.

### What verifying a SAML signature needs (Transward M31 §10)

- **`xml.canonicalize(text, options)`**: Exclusive XML Canonicalization 1.0
  (or Canonical XML 1.0) over libxml2's c14n, of a document or of one element
  chosen by `id` or by `element` and `namespace`, with `exclude_signature` for
  the enveloped-signature transform and `inclusive_prefixes`. It refuses a DTD,
  an ID held twice and a name matched twice (the signature-wrapping attack).
  `signed_info: true` canonicalizes the `ds:SignedInfo` of the element's own
  signature, so a Response signed beside its signed Assertion (Okta, ADFS) can
  be verified; asked for by Transward the same day.
- **`x509_parse(cert)`**: a certificate's subject, issuer, dates, serial,
  SHA-256 fingerprint, DER and public key, the key in the record shape
  `rsa_verify` and `ecdsa_verify` take. It checks nothing.
- `tests/run_xml_sign.sh`: canonical forms written by hand from the
  specifications, certificates held against openssl, and an assertion signed
  by openssl over hand-written canonical bytes that gBASIC verifies, with a
  tampered and a wrapped copy failing.

### A closed G-SQL database keeps no logs, and `gsql.space` (gdash B3, second half)

- **A closed database kept two logs at full size**, up to one memtable each
  (32 MB at the default), for as long as it sat closed. Closing now drops the
  spare log and cuts the one in use past its last record, and when everything
  is flushed, which is how the owner closes, the logs go to nothing. Six
  swaps of a 5,000-row table close to 0.70 MB (0.70 MB of it table), against
  6.28 MB before (5.58 MB of logs).
- **`gsql.space(path or connection)`** answers `{ total, logs, tables }` in
  bytes, read from the directory, so it answers for a closed database without
  starting an owner. An open database's logs can reach two memtables.

### A row cap that does not buffer past it (gdash B2)

- **`pg.query(db, sql, params, { max_rows: n })`** and the same on `odbc.query`:
  one row past the cap raises with `details.code` `"MAX_ROWS"` instead of
  answering a partial result. `pg` reads in libpq's single-row mode and
  cancels the query (33 MB against 655 for a million rows); `odbc` closes the
  cursor, though a driver that buffers its whole result still holds it.
  The arity messages for `pg.query` and `odbc.query` now say two to four
  arguments.

### A child's memory limit (gdash B1)

- **`process.start({ ..., limits: { memory: bytes } })`** runs the child under
  `RLIMIT_DATA` and with no core dump. A gBASIC child past it dies by SIGABRT;
  a limited child's status adds `memory_limit` and `peak_memory` (its peak
  resident bytes), since the kernel does not say a limit was hit. Unknown limits
  are refused by name.

### G-SQL gives back a dropped table's space beside a live one (gdash B3)

- **A table swapped in again and again kept its old rounds' space**: a staging
  table renamed over live grew gdash's directory to 90 MB for about 18 MB of
  live rows (first reported as 5.5 MB: the recipe's rounds were 110,000 rows,
  not 20,000, as gdash found), because each sorted file mixed a live round with dead ones and only a
  routine compaction ever rewrote it. A file holding a dropped table's rows is
  now compacted when nothing else is wanted; the same recipe's sorted files
  peak at one flush (17 MB). The two logs, up to one memtable each, are
  unchanged and are most of what remains.

### Exact decimal numbers (book gap G50)

- **A number written or read with a decimal point is exact**
  (`docs/exact_decimal_design.md`, increment 1): `6331.475 - 2182.855` is
  `4148.62`, where it was `4148.620000000001`, and `0.1 + 0.2 = 0.3` is
  `true`. Literals, `number("…")`, `{number}`, typed locks and `decode` all
  give one; `+ - *`, `sum`, `round`, `floor`, `ceil`, `abs`, `pow` to a whole
  power, the picks and a `for` counter with a decimal step keep it. Division
  and functions are the double.
- **Answers that move, each one that was wrong:** `round(2.675, 2)` is `2.68`
  (was `2.67`); `for x = 0 to 1 step 0.1` ends on `1` (was
  `0.9999999999999999`); `0.1 < 0.10000000000000001` is `true`.
- **Exact against inexact still compares as doubles**, so `sqrt(0.01) = 0.1`
  stays `true`.
- **`x * 1.0` no longer makes a double**, since `1.0` is exact; write `x * 1e0`.
  A decimal never becomes the exact integer by itself, so paths that ask for an
  integer answer for `2.0` as before. `stdlib/frame.bas` used the idiom and was
  changed.
- **Digits that do not fit** give the double: silently when only far fractional
  places go (compounding), with warning 2112 at 2^53 and past it.
- **Stored and sent as digits** (increment 2): `serialize` writes a decimal as
  exactness byte 2 with its scale and mantissa (an older build refuses it
  rather than misreading it), so the actor wire and G-SQL rows keep it. SQL
  literals with a point are decimals. **`dump` now writes a double with an
  exponent** (`1e-1`, `2000e0`), since plain digits restore as a decimal. A
  G-SQL index keys a decimal by its nearest double; a UNIQUE index refuses two
  decimals that differ only past 17 digits (DOGFOOD row 9).
- **Parameters keep their digits** (increment 3): `pg` sends a number as its
  own digits (`0.1` arrived in a `numeric` as `0.10000000000000001`); `odbc`
  declares a decimal `SQL_DECIMAL` with its scale; **`sqlite` binds an exact
  integer as an integer** (a defect found here: 2^53 + 1 was stored as 2^53).
  New suite: `tests/run_exact_decimal.sh`.

### A watch belongs to the scope that declares it

- **A `watch` in a function watches that function's own variables**, its body
  runs in that call and sees its locals, and it ends when the function returns
  (Matthew's ruling; `docs/watch_scope_design.md`). It used to register
  nothing and print an unlocated line on stderr.
- **Anything else in a function is refused** (`1003`, naming it): a global, a
  variable not yet assigned, or an event source, which still belongs at the top
  level of the `program` block until `wait until` (designed, not built).
- **A named watcher may be declared in a function** (`watch w(x)`); a handle
  that outlives its function names an ended watch.

### The gBASIC books' last gaps, the library half (G31-G35, G43-G45, G52, G53, G60)

- **Report discovery** (G31-G35): a refusal names the near miss (two row
  families differing at one token); the detail rows' start pattern is tested
  against the heading it must not match; column spans come from the printed
  rule line; with several money columns each run total is read under its own
  column (it read the hours as the total); discovery and ARI share one type
  vocabulary and ARI refuses an unknown field type when it reads a
  specification (an unknown type gave every value as the whole line);
  `ari_advisor.adopt` rewrites the specification; the advisor's prompt names
  no domain of its own and takes `domain:`.
- **finio** (G43-G45): camt reads remittance, referred documents, debtor,
  creditor and the bank's reference, picks the counterparty by direction (it
  named the company on every incoming payment), and notes uninterpreted
  `TxDtls` as a loss; NACHA gives return and NOC codes a direction and reads
  type-98 and type-99 addenda with their own layouts; `finio.render` writes a
  record from a layout, refusing a value of the wrong width.
- **ocr** (G52, G53): the grid keeps a space between words; `ocr.grid_lines`
  says which words each line is made of; a page whose drift passes half its
  line pitch is refused, and `max_skew` can be set.
- **llm** (G60): `parts_of` reads provider-shaped tool turns, and
  `from_response` gives the arguments rather than `{ ok, value }` (which
  `to_wire` would have sent as the call's input).

### The gBASIC books' last gaps (volume 3, G31-G65), the core half

- **`exit` ends the program from any depth** (G63, G48). A bare `exit(70)` in
  a function two calls deep let the rest of that function and its caller run,
  with the status still 70, and a statement run that way could print a stray
  `nothing`. A refusal could carry on.
- **Integers by nature are exact** (G62, G39, G46): `process.run`'s exit code
  and signal, positions from `xml.parse` and `byte_find`, ids, statuses,
  ports, sizes, row ids and counts, so a G-SQL `integer` column takes them;
  and SQLite's `INTEGER` past 2^53 comes back exact, not as the nearest double.
- **`xml.parse` positions give an element's content and each attribute's
  value** (`content_start`/`content_end`, `attribute_bytes`) (G39).
- **Money negates** (`-amount`) (G56), and its two construction refusals say
  which they are in `error.details` (G41).
- **`runtime()`** says which gBASIC is running (G36).
- **`lock(f, { wait: false })`** answers whether it took the lock, never
  waiting (G42); **`process.alive(pid)`** and **`process.info(pid)`** (start
  time and command line), with `started`, `uid` and `user` on
  `process.self()` (G64); **`permissions()`** names the owner and group (G65).
- **`json_decode(text)`**: RFC 8259 and nothing else (G61); `webclient` says
  `json_error` when a body it was told is JSON does not parse, and `encode`
  is documented as not JSON (G51).
- **A `date` lock refuses a time of day** (G40); **`default(r.field, x)` takes
  a missing field** (G37).
- **`pg` and `odbc` warn (2123) when a timestamp's fraction is cut** (G47);
  **`odbc` returns a binary column as its bytes**, where the whole query was
  refused (G49).
- **`intake` identity `"path+content"`**: a repeat says whether its bytes are
  the same (G38).

### `wait until`: a function can wait for events

- **`wait until <condition> [for <limit>]`** runs the event loop from where it
  is written until the condition is true, delivering to the watches of every
  scope still running. So a function can watch a timer, its inbox, a transfer,
  a socket or a server it holds in a local, and wait for what it needs.
- **It raises rather than hangs:** when its limit passes, when nothing is left
  that could make the condition true, and past 16 waits inside one another.
- **`qt.run()` from inside a function no longer starves the loop.**
- `wait` is a keyword only before `until`; a variable called `wait` is
  unaffected.

### xlsx.new could refuse a valid sheet name

- **`xlsx.new("Summary")` could be refused** as `a sheet name is 1 to 31
  characters`, depending on what was on the stack: the length check read a
  string header a plain buffer does not have. Found by valgrind; the
  creating path is under valgrind in `run_xlsx.sh` now.

### `process.self().pid`

- **`process.self()` answers `pid`, this process's id** (Transward). A spawned
  actor is a process of its own and answers its own.

### Whether a server is serving TLS is on its record

- **`webserver.listen` and `web.serve` answer a record with `tls: true` or
  `false`**, read from the listener's own state, so a program can refuse to
  run without TLS rather than trust what it asked for (Transward).

### A source-tree binary loads its own stdlib

- **`./gbasic` run from the tree it was built in loads that tree's `stdlib`**,
  not an installed one, when `GBASIC_PATH` is unset. An older installed
  `web.bas` had silently undone half of the TLS client-certificate fix for a
  binary run this way. A copy installed or moved elsewhere is unaffected, and
  `GBASIC_PATH` still wins.

### G-SQL: a DATE column refuses text with a time of day (gdash's A7)

- **Storing `'2026-01-15T10:00'` into a `date` column is refused** (`TYPE`),
  naming the text and the time it would lose. It used to be stored as
  2026-01-15, the time dropped in silence. Text at midnight
  (`'2026-01-15T00:00'`) loses nothing and is stored, as a date is.
- **`CAST('2026-01-15T10:00' AS DATE)` still takes the date,** so taking it
  is now written down where it happens.
- **A comparison with such text is refused too** (`EXPRESSION`): `where d =
  '2026-01-15T10:00'` was true of the 15th. `where d = '2026-01-15'` and
  midnight text still compare as the date.

### G-SQL: an open no longer stalls 10 s at linger 0 (gdash's G20-15)

- **A client told `busy` by an owner it started, whose winner then left, starts
  again at once.** It used to wait out its 10 s for a socket that was gone.
- **A connect and close is not an owner's first client.** Another owner's
  check reached a new owner before its starter and, at linger 0, stopped it.
- **A client keeps trying for its wait (10 s), not for five tries,** since
  each try can now be lost in milliseconds.

### Client certificates on the webserver (a security fix)

- **`webserver.listen` honours `tls.client_ca` and `tls.require_client_cert`**,
  which it used to drop in silence: a server meant to authenticate its
  clients served any client, and reported a client's certificate as none.
  Any other name in `tls` is now refused by name. An https request carries
  `req.tls` (version, cipher, server_name, peer_certificate), and a websocket
  upgraded from it keeps the same session. A `server` block takes both
  options as head options or from `web.configure`.
- **`web.configure(sv, { cert, key })` takes effect.** It was accepted and
  then ignored, so the server served plain HTTP.

### G-SQL: ON DELETE CASCADE, the upsert, RETURNING, `?`, and `key` as a name

- **`REFERENCES t ON DELETE CASCADE`**: deleting a row deletes the rows that
  reference it, to the end of the chain, a table referencing itself included.
  A `NO ACTION` key anywhere below refuses the whole delete. `NO ACTION` is
  now checked against what the statement leaves, so one `DELETE` may remove a
  parent together with the rows pointing at it, which used to be refused.
  `SET NULL`, `SET DEFAULT`, `RESTRICT` and `ON UPDATE` actions are still
  refused by name (Transward §6).
- **`INSERT ... ON CONFLICT (cols) DO NOTHING`** and **`DO UPDATE SET c =
  excluded.c, ... [WHERE ...]`**, PostgreSQL's spelling. The row there is
  read by the table's name and the proposed one as `excluded`; a bare column
  could be either and is refused, saying what to write. One statement may not
  change one row twice. SQLite's `INSERT OR IGNORE` and `INSERT OR REPLACE`
  are refused with the `ON CONFLICT` form to write.
- **`key` is no longer reserved** in G-SQL's SQL, as in PostgreSQL, so a
  column may be called `key` unquoted.
- **`INSERT ... RETURNING`**: a row back for each row written, as stored, so
  a program learns the id a serial gave. `db.query` answers the rows;
  `db.exec` answers them beside the count. `RETURNING` is now a reserved word
  in G-SQL's SQL, as in PostgreSQL. Not yet on `UPDATE` or `DELETE`.
- **`?` parameters**, numbered in order (the k-th `?` is `$1`...`$k`), as
  SQLite, ODBC and JDBC write them. A statement uses one kind: `?` beside `$n`
  or `:name` is refused.

### SSH's cryptography

- **`x25519_keypair`, `x25519_public`, `x25519_shared`** for
  `curve25519-sha256`. A peer key giving an all-zero secret raises.
- **RSA over the six parts SSH carries**: a key is a record of big-endian
  byte strings, `{ n, e, d, p, q, iqmp }`. `rsa_generate`, `rsa_public`,
  `rsa_sign`/`rsa_verify` (PKCS#1 v1.5 over SHA-256 and SHA-512; SHA-1
  verifies only), `rsa_from_pem` (PKCS#1, PKCS#8, encrypted, public) and
  `rsa_to_pem`. A key whose parts do not belong together is refused.
- **`aes_ctr(key, counter, data)`** answers `{ data, counter }`, the next
  counter, so packets chained by it are one keystream.
- **`bcrypt_pbkdf(passphrase, salt, rounds, length)`**, the key derivation
  of passphrase-protected `openssh-key-v1` files. It is OpenSSH's own code,
  vendored in `src/vendor/bcrypt_pbkdf.c` under its ISC and BSD-3-Clause
  notices, which `NOTICE` now carries. These are the first files in the tree
  not under Apache-2.0, and both licences are permissive. A gBASIC program
  opens keys `ssh-keygen -a N` encrypted (`tests/crypto_ssh_keyfile_test.bas`).
- **`chacha20` and `poly1305`**, the raw parts of
  `chacha20-poly1305@openssh.com` (not RFC 8439's AEAD); the counter carries
  as OpenSSH's 64-bit one.
- **ECDSA and ECDH on P-256, P-384 and P-521**: `ec_keypair`, `ec_public`,
  `ecdsa_sign` (answers `{ r, s }`, with the curve's own hash),
  `ecdsa_verify` and `ecdh_shared`. A point off the curve raises.
- **Classic Diffie-Hellman**, `dh_keypair(p, g)` and `dh_shared(p, x, peer)`,
  for groups 14, 16 and 18. A peer value ≤ 1 or ≥ p − 1 raises.
- **`hkdf(hash, ikm, salt, info, length)`**, and **`sha384`/`hmac_sha384`**.
- **Incremental hashing**: `hash_start`, `hash_update`, `hash_finish`. The
  state is a value (`s = hash_update(s, chunk)`), so it can be copied, and a
  forged one is refused.
- Asked for by Transward's SSH work. Checked against RFC 7748, NIST
  SP 800-38A, RFC 8439, RFC 5869, FIPS 180-2 and RFC 4231 vectors; ChaCha20,
  Poly1305 and HKDF written independently in Python from the RFCs; DH against
  Python's `pow`; Python's `cryptography` both ways (signatures equal
  byte for byte), `ssh-keygen` and `openssl dgst`
  (`docs/crypto_design.md` §9, `tests/run_crypto_ssh.sh`).

### Networking and files for SSH: keepalive, a faster full buffer, fsync

- **`keepalive:` on `net.connect` and `net.listen`**: `true`, `false`, or
  `{ idle, interval, count }`, with a listener's setting given to each
  connection it accepts. `c.keepalive` and `c.nodelay` read back what the
  socket is doing. TCP_NODELAY was already on for every TCP socket.
- **A waited reader behind a faster peer is about 100 times faster.** A full
  receive buffer moved everything it held on every refill, so at the default
  16 MiB a reader took 1.3 ms per 32 KiB packet (24 MiB/s on loopback). It
  now refills in time proportional to what it consumed. Loopback with
  AES-GCM per packet at both ends measured about 1,200 MiB/s afterwards. Found
  by the throughput measurement Transward asked for
  (`docs/networking_design.md` §3, `tests/run_net.sh` tiers 9-10).
- **`fsync(f)`** puts a file, or a directory's entries, on stable storage and
  raises if it cannot. With `append` and `read_at` it gives the
  chunked-encryption pattern Transward asked for
  (`tests/read_at_chunks_test.bas`).

### MCP over Streamable HTTP, both ends

- **`mcp.handle_http(srv, opts, req [, caller])`** serves MCP from a
  `server` route: the Origin checked against `opts.origins` (403), one message
  per POST, 202 for a notification, GET and DELETE 405, and signed session ids
  that every worker can check (`opts.session_secret`), so `workers: N` works.
  **`mcp.session_of(opts, req)`** says which client a session belongs to
  (Transward §7.4).
- **`initialize` negotiates the version**: the client's, when spoken, else
  2025-06-18. It answered 2024-11-05 to everyone.
- **`mcp.connect`** takes `headers` (a bearer token, never in argv) and
  `client`, keeps the session id and version from `initialize`, sends
  `notifications/initialized`, and uses random request ids, not always 3
  (§7.5).
- **A `server` handler's status goes out with its reason phrase.** Every
  status but ten went out as "OK": `404 OK`, `403 OK`, `202 OK`.

### MCP: resources, prompts, and a principal per request

- **`mcp.server(ts, { resources, templates, prompts })`** declares resources
  (with URI templates such as `app://runs/{run_id}/transcript`) and prompts
  beside a toolset; `mcp.handle` answers `resources/list`,
  `resources/templates/list`, `resources/read`, `prompts/list` and
  `prompts/get` from it (Transward §7.1).
- **A tool's function is called as a method of its entry**, so `this.name`
  lets one function serve many tools (§7.2).
- **`mcp.handle(ts, opts, line, caller)`** runs the call under a principal
  verified for this request, passed through untouched (§7.3).

### `try`: one expression that may fail

- **`x = try expr`** is the value, or `nothing` when it raised; `if error then`
  reads what it caught, and it is never raised again at the return. It changes
  no `on error` mode. `try conn.close()` alone is best-effort cleanup.
- `try` is a reserved word now. Two names in this tree were renamed (a local
  in `stdlib/gpdf.bas`, a helper in the G-SQL cookbook); a program using `try`
  as a variable or function name must rename it.
- `try` alone on a line and `catch` are parse errors that name this form.

### A library's own loads are its own

- A name a `load` gives belongs to the file that wrote it, so a library can
  load what it needs without claiming the name for the whole program.
  `stdlib/mcp.bas`'s own `load tools` refused an application's
  `library tools`; both now coexist, each file reaching its own (Transward
  §7.6). One file loading two libraries under one name is still refused.

### G-SQL: substring, extract, GROUP BY by position or alias, and waiting for an owner by path

- **`substring(x, start [, length])`**, counting characters from 1 (gdash A5).
- **`extract(part FROM value)`** for `year`, `quarter`, `month`, `week` (ISO
  8601), `day`, `hour`, `minute` and `second` (gdash A5).
- **`GROUP BY 1`** and **`GROUP BY alias`**, as `ORDER BY` took them; a name
  that is also a column stays the column. `GROUP BY 1` used to group by the
  constant 1 and blame the select list.
- **`gsql.wait_for_owner(path, seconds)`** answers whether no owner holds a
  database, for a program that never held its connection.

### MCP structured results

- A tool's record result is sent as `structuredContent` as well as text, and
  a tool may declare `output`, published as its `outputSchema` and checked
  against every result (Transward §7.7).
- `mcp.connect` takes `env` for a stdio server, merged over this process's,
  so a token reaches the child without a command line.

### Reading files whose size says 0

- `read` and `read_lines` of a file in `/proc` or `/sys` answered `""`: such a
  file reports a size of 0, and the size was trusted. They read to the end of
  the file now.

### Knowing a G-SQL owner has stopped

- **`db.close({ wait })`** waits up to `wait` for the database's owner process
  to exit and answers whether it did, so a program can delete a database it
  has just closed (gdash's A4).
- `mcp.handle_http` counted `session_secret` in codepoints, so about one random
  32-byte key in three was refused as shorter than 32 bytes. It counts bytes.

### A G-SQL query described without running it

- **`db.columns(sql [, parameters])`** (`gsql.columns`): the result columns,
  `[{ name, kind }]`, from the query's plan, with nothing run (gdash's A2).
  `db.columns("select * from t")` gives a table's columns.

### Many rows into G-SQL in one call

- **`db.insert(table, rows)`** (`gsql.insert`): rows are records keyed by
  column name; a column a row leaves out takes its default; all or nothing,
  with the refused row named as the caller's, `rows[1234]`, and in
  `error.details.index`. Inside a transaction it is a savepoint (gdash's A3).
- A statement with more than 1024 parameters was refused as if it had none
  ("no value was given for the parameter $1"). It runs now, and a statement's
  parameters are read once rather than once per reference.
- A multi-row `INSERT` refused by a CHECK, NOT NULL or foreign key now says
  which row, as a conversion or a duplicate key already did.

### Money text padded with zeros

- Money text with zeros past what the currency stores is accepted:
  `{USD}"1100.00000000"`, the way PostgreSQL and ODBC send a `numeric(19,8)`,
  is 1100. A nonzero digit there is still refused, as before. The same holds
  for text stored into a G-SQL `money` column (gdash's A6).

### A database's owner is found from the database itself

- The owner's socket is now `db.sock` inside the database directory, so
  every process that can reach a database reaches the same owner. Before, it
  was in `$XDG_RUNTIME_DIR/gbasic` or `/tmp/gbasic-<uid>`, so two systemd
  units with `PrivateTmp=true`, or a service and an administrator's shell,
  each looked somewhere else; the second was refused after 10 seconds, or
  retried for longer than 100 (gdash's A1).
- A database path longer than a socket address (about 108 bytes) works, on
  Linux and FreeBSD.
- A database directory that other users can write in is refused, with
  `chmod 700` in the message. One they may only read is allowed.
- A filesystem that cannot hold a socket file falls back to the runtime
  directory, which clients try second (not measured on a real one; SMB is
  the expected case).

### Three messages that name the fix

- `args` read outside `program main(args)` still raises "undefined variable:
  args", and now says that a program's arguments are that block's parameter.
- `{money}"12.50"` still raises "assign modifier not found: money", and now
  says a money value is made by its currency, `{USD}"12.50"`.
- `serialize(wb)` and `send(pid, wb)` on a workbook raised "serialize:
  unsupported value"; they now say a workbook is a file parsed in this process
  and to send its path or the values read from it.

### One file loaded by two spellings is one library

- **A library file is recognised as one file however its path is spelled.**
  A program that loads `util.bas` and a library in `web/` that loads
  `../util.bas` used to be refused before running: "the name 'util' already
  refers to library 'util' from ./util.bas, and cannot also refer to library
  'util' from ./web/../util.bas". Loads are now compared as files (after
  resolving `..` and symbolic links), so this is one library, parsed once.
  Two *different* files declaring one name are still refused, and a cycle
  spelled two ways is reported as a cycle rather than as a name collision.
  Found by Transward, whose service would not start
  (`tests/run_alias.sh`, tier `spelling`).

### Capturing a window as a picture

- **`qt.capture(win, file, { part, scale })`**, also `win.capture(...)`, writes a
  window or one named part of it to a PNG file at a chosen scale, offscreen. It
  answers `{ file, width, height }`. It was added for the books' figures of
  Studio (volume 3's ledger, S1), so a figure can be retaken by a build instead
  of by hand. A focused editor's caret is drawn steady, so two captures of an
  unchanged window are the same file. (`docs/qt_gui_design.md` §0.37,
  `tests/run_qt_capture.sh`.)

### File functions take a path string

- **Every file function takes a path string or a `{file}` reference.**
  `read`, `write`, `exists`, `delete`, `read_lines`, `bytes`, `lines`,
  `chars`, `overwrite`, `read_at`, `file_size`, `file_mtime`, `lock`,
  `unlock`, the source of `copy` and `move`, and `with lock` refused a string,
  while `join_path`, `list`, `csv.records`, `zip.read` and `xml.parse_file`
  took either. A string is taken as `{file}` would take it. So
  `read(join_path(here, "spec.txt"))` works, where it needed `{file}` in front.
- **`append` still refuses a string**, because it is also the array verb and
  `append(name, "-2026")` would create a file by accident. Its message now
  says to write `{file}path`.
- **`append` reaches a `{file}` in a record field or written inline.**
  `append(cfg.log, line)` and `append({file}"run.log", line)` were taken for
  the array verb and refused; only a `{file}` variable worked.
- **Refusal wording**: the eight pinned messages "<verb> expects a file
  reference" now read "<verb> expects a path string or file reference" (and
  `copy`/`move`: "... for both source and target"). The negative goldens that
  pinned them now pass a number, since a string is no longer refused.
  `append` given a string adds the `{file}path` hint, which moves
  `negative_append_type.err`.

### Reading print-image reports: overflows, wrapped lines, two-digit years

Gaps G24 to G30 from the gBASIC books (volume 3's gap ledger, Chapter 7).

- **`last money` no longer reaches back past an overflow.** When an amount is
  too wide for its picture, the report prints asterisks, and `last money`
  returned the money before it, the unit price, with nothing said. A run of
  three or more `*` or `#` after the match now makes the field `unknown`, with
  `overflow-after-money`. The same applies to `last integer` and `last decimal`.
  Other text after the amount, such as a days-past-due column or a one-star
  flag, is still fine.
- **`last money within columns a-b` is money**, where it was text, and it now
  takes the last amount in the window rather than the first. The inner locator
  of `down 1 of "X" last money` keeps its type too.
- **A section with `ends(...)` and no `starts(...)` ends where it says.** It
  used to run to the end of its parent, terminator included, and its first row
  was the parent's heading. With `repeats`, each `ends` line closes one
  instance.
- **`wraps` on a field**, inside `rows continue(<pat>):`, joins the field's text
  from every line of the record with one space. `ari.trace` claims each piece
  on its own line. `rows continue(...)` itself was already there; the spec
  language page wrongly listed multi-line records as unsupported.
- **Two-digit years under a declared century.** With `using century: 20`,
  `11/15/26` reads as 15 November 2026. With `using no date: 00/00/00`, that
  token reads as `nothing`, with no diagnostic. Without a century, the field
  stays `unknown`, but the reason is now `two-digit-year` rather than
  `no-date-found`, and `ari.inspect` names the declaration. This strikes ARI
  limitations B4 and B5.
- **`\f` in a string is a form feed**, the page break of a print-image report.
  It used to keep both characters and warn. Code that meant the two characters
  `\f` now writes `\\f`.
- **`program_file()`** answers the running program's own file, as an absolute
  file reference with links resolved, so a program can find a file beside
  itself: `read({file}join_path(directory_name(program_file()), "spec.ari"))`.
  It answers `unknown` at the prompt.

### ZIP files

Gap G11 from the gBASIC books (volume 3's gap ledger).

- **`zip.members(f)`, `zip.read(f, name)` and `zip.extract(f, folder)`**:
  the members of a ZIP file, listed from its central directory, read with
  their CRC-32 checked, and extracted with every name checked first, so a
  `..`, absolute or link member writes nothing. Store and deflate; ZIP64,
  encryption and other methods are refused by name. Needs only zlib, and no
  `load`. `zip` is a native qualifier now, so a library can no longer be
  loaded under that alias.

### Spreadsheets into data: merged headers, refused cells, and G-SQL loading

Gaps G19-G23 from the gBASIC books (volume 3's gap ledger).

- **A merged header spans what its merge spans (G19).** `xlsx.grid` answers
  `merges`, and `grid` takes a parent heading from the merge a cell is in.
  *Behaviour change:* on a sheet that declares merges, an unmerged parent is
  no longer carried right across blank cells (South's `Parts` named the
  `Warranty` column beside it). A sheet without merges keeps the carry;
  `carry_parents: false` turns it off.
- **`grid.extract` says what it left out (G20)**: `rows`, `dropped` (`{row,
  label, why}`), `header` and `notes`. A heading written twice is two
  columns, the second `"<heading> (2)"`, where the record kept one. The drop
  checks read `label_col`; they read the first column.
- **`consolidate.merge` reports refused cells and its mapping (G21)**:
  `refused` (`{source, row, column, canon, value, why}`) for a cell its kind
  could not read, `mapping` per source, `exact: true` on a rule, and a source
  in which two columns match one rule rejected, naming both. *Behaviour
  change:* that source was merged from whichever column came first.
- **"<name> subtotal" is a total (G22)**: `total_pattern()` also matches a
  label ending in *total* or *subtotal*.
- **`dbframe.to_gsql` (G23)** loads a frame into an existing G-SQL table,
  binding every value; each refused row is reported with its code and undone
  alone. `dbframe` now loads `gsql` as well as `sqlite`.

### Spreadsheets: number formats, creating workbooks, and XML attributes

Gaps G13-G18 from the gBASIC books (volume 3's gap ledger).

- **Cells typed by their number format (G13).** A cell record now carries
  `format`, `format_id` and `serial`, and a number formatted as a date, time
  or percent comes back as `date`, `datetime`, `time`, `duration` or
  `percent`, the value a gBASIC date, datetime, time or duration. The 1900
  and 1904 date systems are honoured. `xlsx.grid` (so `grid`, `consolidate`,
  `dbframe`) sees the same. *Behaviour change:* a date cell's `kind` was
  `number` and its `value` the serial.
- **Creating a workbook (G14):** `xlsx.new([first sheet])`, `add_sheet`,
  `set` making a missing cell in row and column order, typed values written
  as a serial and a number format (`{ format: "..." }` for any code), money
  as its amount with the currency in the format, and `set_formula`.
- **Whole numbers are exact (G15)**: cell values, row numbers, counts.
  `xlsx.try_open` also answers `value`, the `try_decode` field name.
- **`recalc`'s `changed` (G16)** counts what the save would write differently,
  to Excel's 15 digits; a float's last bits are not a change.
- **A rebuilt part keeps the original's bytes around its root (G17)**: no
  newline after `</worksheet>`, Excel's CRLF after the declaration.
- **XML attributes keyed as written (G18)**: `r:id` keeps its prefix, so a
  plain `id` beside it is no longer overwritten, and an encode writes it back
  in its namespace. *Behaviour change* for code reading `attrs.id` for `r:id`.

### G-SQL: savepoints, atomic statements, and three small gaps

Gaps G6-G9 from the gBASIC books (volume 3's gap ledger).

- **Savepoints, as nested transactions (G8).** A `gsql.begin` inside a write
  transaction is a savepoint: its `commit` keeps what was done since, its
  `rollback` undoes that and nothing before. A unit of work written as
  begin/commit is one unit alone or inside a caller's transaction. In the
  engine: an undo log of before-images while a savepoint is open, bounded at
  four times the cache.
- **A statement refused part way inside a transaction is undone alone**,
  under a savepoint of its own; it used to fail the transaction.
  *Behaviour changes:* a nested `begin` is no longer refused as `STATE`, and
  a multi-statement `sql` block inside a program's transaction now owns a
  savepoint, so a block refused part way undoes its own earlier statements.
- **`CREATE VIEW IF NOT EXISTS` (G9)**, as tables take it.
- **A missing folder is named (G7)** where the open said only `IO`.
- **A library's blocks take the method spelling from outside (G6)**,
  `store.add.exec(row)`, and a program may declare `sql mine on store.shop`.

### Text encodings, and duplicate JSON keys

Gaps G10 and G12 from the gBASIC books (volume 3's gap ledger).

- **`transcode(text, from, to)`** converts between `utf-8`, `latin-1`,
  `windows-1252`, `utf-16`, `utf-16le` and `utf-16be`, strictly: undefined
  bytes and unmappable characters raise, naming the byte offset or character
  index (`error.details.offset` / `.character`). Nothing is replaced.
- **`first_invalid_utf8(text)`**: the byte offset of the first invalid
  sequence, or `nothing`.
- **`decode` and `try_decode` refuse a key written twice in one object**, at
  the second key. It was kept twice, with `.a` reading the first.
  *Behaviour change*: a document that decoded before may now be refused.

### WebSockets: `load websocket`

Increment N4 of docs/networking_design.md: RFC 6455 client and server, as a
gBASIC library over `net`. Needs libcrypto (the handshake's `sha1`).

- **Server:** a route returns `websocket.accept(req [, { protocols,
  max_message, idle }])`. For a handshake it is a 101 response with
  `upgrade: true`; the webserver writes it and hands the socket, with its TLS
  session, to `net`, where it is an `accepted` event carrying the request.
  For anything else it is a 400 (426 for another protocol version).
- **Client:** `websocket.connect("ws://..." | "wss://..." [, options])`,
  waited (returns once the handshake is answered) or watched (an `open`
  event).
- **`websocket.events(e)`** turns a `net` event into WebSocket events: `open`,
  `message` (`data`, `binary`), `ping`, `pong`, `closed` (`code`, `reason`,
  `clean`), `error`. Pings are answered and peer closes echoed for you.
  Waited, `websocket.receive(c [, timeout])`.
- `send`, `send_binary`, `ping`, `close(c [, code, reason])`, `is_request`.
- Protocol violations close with the RFC's code: 1002, 1007 (text not
  UTF-8), 1009 (past `max_message`, default 8 MiB).
- **New in the webserver:** a response with `upgrade: true` (status 101).
- **New in `net`:** `c.set_state(name, value)` and `c.state`, per-connection
  values for a library over `net`.
- **New builtins:** `bytes_xor(data, key)` and `valid_utf8(text)` (strict RFC
  3629).

### `net`: datagrams (UDP)

Increment N3 of docs/networking_design.md. Core; no library needed.

- **`net.datagram({ port, address, max_datagram })`** makes a UDP socket.
  With a port it is a server's, on loopback unless `address:` says otherwise;
  with neither, a client's, on any address and a port the system picks.
- **`send_to(bytes, { address | host, port } [, timeout])`** sends one
  datagram; a received datagram's `from` is a valid target, so a reply is
  `u.send_to(answer, e.from)`. No send queue: the system takes it before
  `send_to` returns.
- **`receive([timeout])`** (waited) answers `{ data, from, truncated, size }`;
  watched, each datagram is a `datagram` event with the same fields and the
  socket as `socket`. A datagram is never split or joined.
- **Truncation is reported**: past `max_datagram` (default 65536), `data`
  holds what fit, `truncated` is true and `size` is what was sent.
- A datagram longer than UDP carries is `too_large`; IPv6 and an IPv4 address
  sent from a socket bound to `"::"` work.

### `net`: TLS

Increment N2 of docs/networking_design.md. Needs libssl in the build; without
it a `tls:` option is refused with a sentence.

- **`tls:` on `net.connect`**: `true`, or `{ server_name, ca, verify, cert,
  key }`. Verification is on by default (the system store, the name checked
  against the certificate); `verify: false` is spelled out. A failure raises
  `tls_verify` with libssl's reason in `error.details.reason`.
- **`tls:` on `net.listen`**: the record `webserver.listen` takes (`cert`,
  `key`, `certs` for SNI), loaded by the same code, plus `client_ca` and
  `require_client_cert` for mutual TLS. Certificates load at `listen`.
- **`c.start_tls(tls [, timeout])`** upgrades an open connection, as
  PostgreSQL's SSLRequest and STARTTLS need. It refuses bytes already buffered
  (`unexpected_data`), which is the STARTTLS injection.
- **`c.tls`**: `{ version, cipher, server_name, peer_certificate }`, the
  certificate as `{ subject, issuer, not_before, not_after, sha256 }`. New
  event `tls`; new codes `tls_verify`, `tls_failed`, `unexpected_data`.
- `webserver`'s certificate loading now reports into a buffer so both modules
  share it; its messages are unchanged.
- **Fixed (N1): `writable` for a queue at exactly 64 KiB.** It armed only
  above the mark, so a program writing "while `queued()` is under 64 KiB"
  could stop at exactly 65536 and never be told to continue. It now arms at
  the mark and fires below it. Seen once under the gate's load; the check
  builds the boundary byte by byte.

### `net`: TCP and Unix sockets, and `pack`/`unpack`

Increment N1 of docs/networking_design.md (Matthew, 2026-11-04), the layer
under an SSH client/server and a networked RDBMS.

- **`load net`**: `net.connect` and `net.listen`, TCP or Unix, waited (block,
  with timeouts) or watched (events in `net.events`: `accepted`, `connected`,
  `data`, `writable`, `full`, `idle`, `error`, `closed`). Watched sockets join
  the existing event loop, so they are served with a Qt window or a modal
  dialog up.
- **Framing in the module**: the take family (`take_exactly`, `take_until`,
  `take_line`, `peek_exactly`) never blocks; the read family blocks with a
  timeout and tells a timeout from a close.
- **Bounded by default**: a receive ceiling at which reading pauses, a send
  ceiling past which a write is refused, idle and connect timeouts, a
  connection cap, loopback unless `address:` says otherwise.
- **Named failures**: code 1004, `error.details.code` (`refused`, `timeout`,
  `reset`, `closed`, `name_not_found`, `address_in_use`, `too_long`, ...).
- **Unix peer credentials** (`c.peer_credentials`: pid, uid, gid).
- **`pack(format, values)`, `unpack(format, bytes [, offset])`,
  `pack_size(format)`**: integers at fixed widths, with no default byte order
  and no wrapping.

New suite: `tests/run_net.sh`.

### Qt: a captioned part in a box moves and drops with its caption

`qt.refresh` on a `column` or `row` holding captioned parts (`field`,
`choice`) left every caption at the end of the box after a reorder, left a
dropped part's caption on screen, and `qt.children` listed captions as
nameless children. A caption now travels with its part (docs/qt_gui_design.md
§0.27).

### `finio_rates`: the ECB's exchange reference rates, published and derived

- **`fetch("ecb_fx", { from:, to: })`** fetches the European Central Bank's
  euro reference rates (about thirty currencies, daily, keyless) for a date
  window. The four "indicative" series the ECB stopped in 2020 are excluded and
  named.
- **`fx_on(series, from, to, d)`** gives the rate effective on a date, no
  older than a week by default (`max_age`), so a series that has stopped
  answers `unknown` rather than its last value. Published rates (EUR to a
  currency) are `derived: false`; the inverse and crosses through the euro are
  `derived: true`, with `how` and the published observations in `via`.
- **`load_fx(series, pairs)`** records the pairs with `money.rate` so
  `money.convert` uses them, and reports each pair loaded or skipped with its
  reason.
- **Fixed: a live `finio_rates.fetch` had never worked.** The library did not
  load `webclient`, and called `webclient.get` with a timeout it does not take.
  The tests replay recordings and never reached the transport; the first run of
  the live check found both. Loading `finio_rates` now needs libcurl, as
  `market` does.

### Typed variables: `x:number = e` locks a variable to a type

Matthew's design, 2026-11-03 (docs/typed_variables_design.md). A name, a colon
and a data type lock the variable: every later plain `=` converts into the
type, as the brace modifier of that name converts, or is refused with a message
naming the lock. `x:text = ...` relocks. The types are `number`, `string`/`text`,
`boolean`, `date`, `time`, `datetime`, `duration`, `money(USD)`, `file` and `dir`.

- `nothing` and `unknown` are allowed in a locked variable.
- `n += "1"` on a locked number is 43: a text operand converts first.
- A comparison with a locked variable reads text as its type: `x = "1"` is true
  for `x:number`, with no warning 2122.
- A loop does not bind a locked variable, except a number lock on a counter.
- `x:int`, `x:str`, `x:bool` and `x:USD` are parse errors naming the gBASIC
  spelling.

- **Parameters and return types**: `function f(qty:number):money(USD)`. Each
  argument and default converts into its parameter, refused at the call; every
  `return` with a value converts into the return type, refused at the return.
  `nothing`, `unknown` and falling off the end are allowed. A lock on a
  modifier, program or server handler parameter is refused at load.

Nothing changes for a variable or function without a type. New suite:
`tests/run_typed_locks.sh`.

### `csv`: delimited files read correctly, and told where they went wrong

`frame.read_csv` split each line on `,`, so a quoted comma, a quoted line break
or a doubled quote moved fields into the wrong rows with no error, and
`market` dropped any row with an extra comma without a word. The gBASIC books
measured it on a three-record catalog that came back as four.

- **`for each item, at in csv.records(f)`** streams a delimited file a record at
  a time, in bounded memory. `item` is a record of text keyed by the header;
  `at` says where it came from: `line` (counted from 1, the line the record
  starts on), `offset`, `record`, `ok`, `problem`.
- **A record that does not fit the header raises, naming its line**, with
  `error.details.line`. `problems: "deliver"` hands it to the loop instead.
- **`csv.parse(text)`** is the same over text; **`csv.line`** and **`csv.write`**
  write, quoting only what needs it.
- **Changed behaviour.** `frame.read_csv` raises on a record with the wrong
  number of fields, where it used to pad a short one with empty cells.
  `frame.write_csv` quotes a field holding a comma, a quote or a line break.
  `market.daily` fails, naming the line, where it dropped a row. `csv` is now a
  native module name, so a library loaded under the name `csv` is refused.
  `for each` over something it cannot loop over now names a csv source among
  what it can.

### Regular expressions on PCRE2

Matthew's decision, for gBASIC Studio's find and replace. The surface is
unchanged (`regex`, `match`, `match_all`, the `contains`/`split`/`replace`
overloads, the `i`/`m`/`s` flags, codepoint positions).

- **New syntax:** `\b`, lazy quantifiers, lookahead and lookbehind,
  backreferences, named groups (also in the match record as `m.named`), inline
  `(?i)`, and `[\D]` inside a bracket.
- **Replacement:** `\1` beside `$1`, `${12}` and `${name}`.
- **Changed behaviour:** the first alternative that matches wins, not the
  longest (`a|ab` on `"ab"` is `"a"`); measured across the whole gate, one
  generated pattern in `ari_discover` depended on it and was fixed. A
  replacement naming a group the pattern does not have **raises**, where it
  expanded to nothing (`"$5.00"` became `".00"`). A pattern that backtracks
  without end raises instead of hanging. A NUL in a pattern is accepted.
- **Fixed:** `regex("a.b", "ms")` and `regex("a[^x]b", "m")` reported a capture
  group the pattern did not have.
- **Build:** PCRE2 (`libpcre2-dev`) is required. On Windows it replaces TRE.

### `--version` names the build

A release built from its tag says `gBASIC 0.10.0` as before. Any other build
adds its revision, `gBASIC 0.10.0+4fa2559`, so a development build cannot be
mistaken for the installed release (gBASIC Studio's false test result). A source tarball says the version
alone. **Changed behaviour** for anything parsing the output: split at `+`.

### Qt: find and replace in a `source`, a caption for a `choice`, and a left click

Asked for by gBASIC Studio.

- **A `choice` in a `form`, a `row` or `cells` shows its `label:`**, which it
  silently dropped. **Changed behaviour:** in a `form`, a `memo`'s or a
  `source`'s `label:` is the row's caption, not its first text; outside a form
  it is still the text. `win.label(part)` (`qt.label`) reads a part's caption
  from Qt.
- **`qt.set(win, part, "whitespace", true)`** shows tabs, spaces and line ends
  in a `source` or a `memo`; `qt.read` reads it back.
- **`qt.select_text`** selects a range and **`qt.selection`** reads it.
- **`qt.replace_text`** replaces one range or many as **one undoable edit**,
  every position referring to the text before the call.
- **`qt.highlight_text`** marks every match (Qt's extra selections, replaced as
  a list) and **`qt.highlights`** reads them back.
- **`qt.click(win, part [, row])`** is a left click aimed as `qt.right_click`
  aims, so `itemClicked` and `cellClicked` can be driven.
- **Changed behaviour:** `qt.caret` and `qt.caret_to` count columns in
  codepoints, as `len` does. They counted UTF-16 units, so they differed after
  an emoji.

### `1 = "1"` is still false, and now says so (warning 2122)

A number compared with `=` or `!=` against text that reads as a number (G-SQL's
reader: trimmed, a number written plainly) warns, naming both sides and the
remedy, `number()` or `{number}`. The answer does not change: text is never a
number. Text that is no number (`0 = "stop"`, `x = ""`) stays silent, and so do
`contains`, `find`, `unique` and `consider`. Said once per site.

### G-SQL: a comparison reads text as the other side's kind

`where id = '7'`, `where id = $1` with a form value, `where day >= '2026-10-01'`
and `where amount > 1000` (money, in its currency) now answer instead of being
refused, and an index seeks on them, as T-SQL does. The text is read with
storing's readers. Text that does not read as the kind is still refused, naming
it, and so are a boolean against anything else, a date against a number and an
ordering across currencies. Arithmetic still converts nothing. **Changed
behaviour:** these comparisons were refused as `EXPRESSION`.

### A cast of money to text, and csv.write, keep every digit

`CAST(m AS string)` in G-SQL and `csv.write`/`csv.line` write money with every
digit it holds, never fewer than its currency's places: `1250.7512` USD stays
`1250.7512`. They rounded to cents. `print` and `string()` still show the
currency's places, and `money.text` is still the lossless form in a program.

### Money that rounds to zero shows no sign

`-0.005` USD is shown as `0.00`, not `-0.00`. The value is unchanged: it is
still less than zero, and `money.text` still gives `-0.005000`.

### Text that is a number is stored into an integer or number column

`insert into item (qty) values ('25')` stores 25, so an import from CSV, where
every field is text, needs no `cast(:x as integer)`. The rule is narrow: an
optional sign and digits, within 64 bits, with spaces around them trimmed, so
`' 25'` is 25. `'2.5'`, `' 2.5'`, `''` and `'1e3'` are still refused, each
saying why, and so is a number that is not exact. `'007'` is 7. A `number`
column takes text that is a number (`'2.5'`, `'1e3'`), trimmed the same way. **Changed behaviour:** such a store was refused
as `TYPE` before. A refused conversion in a statement of several rows now names its row,
for a date or amount as well, and `INTEGER DEFAULT 'x'` is refused as `TYPE`
rather than `SCHEMA`.

### `intake.repeats`: a file sent again is reported

`intake.repeats(led, root, pattern)` lists the files `arrived` leaves out because
their content (or path, or stamp) was already taken, each with the record of the
file it repeats, and `intake.set_aside(entry, { to: dir })` moves one out of the
drop folder without touching the ledger. A resend used to sit there unreported.

### G-SQL refusals name their table, column and constraint

`error.details.table`, `.column` and `.constraint` sit beside `code` on a refused
row, so a program can route a reject by what was wrong without reading the
message. Each is absent where it does not apply.

### G-SQL blocks inside a library

A `database` or `sql` block written in a library is the library's own: its
functions reach it by bare name, before any program global of that name, and
`store.cheap` reaches one from outside. Two libraries may each have a
`database shop`. These used to be accepted in a loaded library file and bound
nowhere. **A loaded library file is now checked as a program's file is**, so a
mistake in a `sql`, `database`, `server` or `window` block there is refused at
its line before anything runs, where it used to pass unnoticed.

### `\r` in a string is a carriage return

`"\r\n"` is CRLF. It used to keep both characters and warn, so the line ending
of most files a business receives was written `chr(13) + chr(10)`. A program
that meant the two characters `\r` now writes `\\r`.

### G-SQL: gBASIC's own database

New since 0.10.0. A database is a directory; a stored value comes back as the
gBASIC value it was, money, dates and exact integers included; one **owner**
process per database serves every program using it, started by the first and
stopping by itself when the last has gone. Nothing to install. A program
writes its SQL in `database` and `sql` blocks, checked when the program loads,
with values reaching it only as `:name` parameters:

```basic
load gsql

database shop( file: "shop.gsql", create: true )

sql make on shop
    create table item (name string primary key, price money)
end sql

sql add on shop
    insert into item (name, price) values (:name, :price)
end sql

sql cheap on shop
    select name, price from item where price < :limit order by price
end sql

make.exec()
add.exec({ name: "apple", price: {USD}"0.50" })
add.exec({ name: "melon", price: {USD}"3.25" })

limit {USD}= 1.00
for each row in cheap
    print(row.name + " costs " + string(row.price))
end for
shop.close()
```

The SQL: tables with primary keys, `UNIQUE`, `NOT NULL`, defaults, `CHECK`,
foreign keys, `SERIAL` and `RANDOM` keys; views; joins (`INNER`, `LEFT`,
`CROSS`, nested loops and hash joins, read in the order row counts choose);
aggregates; `DISTINCT`; `UNION`/`INTERSECT`/`EXCEPT`; subqueries; derived tables
and `WITH`; `INSERT ... SELECT`; `EXPLAIN`; backup while in use, and dump and
restore as SQL text. Where each rule comes from and how it is tested:
`docs/gsql_overview.md`, then `docs/gsql_cookbook.md` (18 recipes, every one run
by the gate) and `docs/gsql_practices.md`.

**Added 2026-11-02**, for the books' volume 3:

- **Window functions:** `row_number`, `rank`, `dense_rank`, `percent_rank`,
  `cume_dist`, `ntile`, `lag`, `lead`, `first_value`, `last_value`, `nth_value`,
  and `count`/`sum`/`avg`/`min`/`max` `OVER (PARTITION BY ... ORDER BY ...)`, with
  `ROWS` frames and `RANGE` from `UNBOUNDED` or `CURRENT ROW`. A window in
  `WHERE` is refused, and the message shows the derived-table form that filters
  on one, which is how the latest row per key is kept
  (`docs/gsql_window_design.md`, cookbook recipe 16).
- **`WITH RECURSIVE`**, with SQL's `CYCLE ... SET mark USING route`, which marks
  the row that closes a loop and stops there, so a cycle in a bill of
  materials is reported rather than run forever. A recursion still adding rows
  after 1 000 000 rounds, or holding more than 1 GiB, is refused rather than
  ending the owner; a program whose recursion should run longer sets
  `bank.max_recursion = 5000000` on its `database` block
  (`docs/gsql_recursive_design.md`, recipe 17).
- **`ROLLUP`, `CUBE`, `GROUPING SETS` and `GROUPING()`**: report subtotals in one
  query, answered in the order a report reads them (each group's rows, its
  subtotal, the grand total last) (`docs/gsql_rollup_design.md`, recipe 18).
- **Large queries spill to disk** instead of holding their rows: `ORDER BY`,
  `GROUP BY`, `DISTINCT`, the set operations, derived tables, `WITH`, a hash
  join's inner side, `INSERT ... SELECT` and window functions each keep within a
  64 MB budget, answering exactly as they do in memory. Measured at 6 million
  rows: a sort 247 MB against 1.7 GB, a `GROUP BY` of 6 million groups 198 MB
  against 4.0 GB (`docs/gsql_operator_spill_design.md`). An owner starting
  removes the sort and spool files a crashed process left behind.
- **Fixed on the way:** the external sorter opened every run at once, which
  past about a thousand runs met a common open-file limit; it merges in passes
  of 128 now.

Each feature is checked against an implementation that is not G-SQL's: every
window, recursive and grouping-sets answer in the gate's differential tiers
is computed by SQLite, in memory and spilled.

### The Qt backend: a `window` is rendered, and "no display" is a sentence

The `window` block shipped as a declaration with no Qt at all — parsed,
validated, refused and bound to an introspectable record, headless on every
platform. This is the half that renders it: a `qt` module over Qt 6 Widgets,
behind `#if HAVE_QT`, and the **first C++ in the tree** (every other optional
module is a `.c` file `#include`d into `src/eval.c`; this one cannot be, so it
is a separate object behind a C seam, with `moc` in the build).

```basic
program main
    if not qt.can_display() then
        print "no display -- running as a report instead"
        report()
        stop
    end if
    qt.open(customer)
    qt.write(customer, "name", cust.name)
    qt.run()
end program
```

**The surface:** `qt.can_display()`, `qt.open(win)`, `qt.read(win, name)`,
`qt.write(win, name, value)`, `qt.invoke(win, name, method)`, `qt.run()`,
`qt.stop()`.

**The address of a window is its declaration, not a handle** —
`qt.open(customer)` takes the record the block bound, exactly as
`web.routes(app)` takes a server record. So there is **no 28th value kind**,
which would owe answers for rendering, `encode`, comparison and copying;
PLAT-EQ's lesson is that a new kind silently opted into the numeric coercion and
was found *by adding one*.

**No `load`**, the one place this departs from the optional-module convention,
and deliberate twice over: a `window` block implies no import, so neither does
rendering one; and `load qt` on a build without Qt would raise at the **import**,
taking the whole program with it. The refusal belongs at the call — and
`qt.can_display()` **answers** there rather than raising, including on a build
with no Qt at all, which is the shape `has_builtin` already has and for the same
reason: a program asking whether it may open a window is degrading gracefully.

**NO DISPLAY IS A SENTENCE, NEVER AN ABORT**, and the hazard is worse than "it
will not work". Measured: with no display Qt calls `qFatal` and **aborts** —
SIGABRT, exit 134, core dumped — `qFatal` cannot be caught, and a crash takes
block-buffered stdout with it, so a program printing its progress prints
**nothing** and the failure reads as line 1. That is exactly the defect GTK
produced and `run_gi.sh` records at exit 139. **And the environment cannot be
read instead**, which was the obvious guess: measured, Qt found Wayland through
`XDG_RUNTIME_DIR` with `WAYLAND_DISPLAY` unset, so its own detection is richer
than any reimplementation and would drift as Qt changes. So the refusal asks
**Qt itself in a forked child** — a process we can afford to lose — and the
parent reads a status. The message names **a display**, not a Qt plugin failure,
which names the one thing the author cannot fix.

**gBASIC runs completely on a text-only machine**, which was the question that
produced that requirement. The lean release builds with no GUI toolkit at all, a
program with no `window` block is untouched, and a window block still parses,
validates and introspects with no Qt — only *opening* one needs a display.
`QT_QPA_PLATFORM=offscreen` stays something a **user** may set, so a GUI program
can render on a headless server.

**Qt owns the loop**, which was measured before any of this was written
(`docs/qt_gui_design.md` §5.1): under the other arrangement gBASIC's `poll()`
never runs while a **nested** Qt loop is up — a modal dialog, `QMessageBox`,
`QMenu::exec()`, drag-and-drop — measured at a 651 ms gap over a 600 ms dialog,
which is a webserver answering nothing and every timer missing. So the event
loop's body is now a function of its own with **two callers sharing it**: the
ordinary `while`, and a Qt timer while a window is open. One body, because a
second copy is a second thing that can disagree — and a disagreement here means
a source serviced under one arrangement and starved under the other.
`tests/run_qt_backend.sh` asserts it through the interpreter: a webserver is
still answered while `QApplication::exec()` holds the thread.

**Construction is a table; everything else is by name.** Eight words need a
table because a `QWidget` constructor is not `Q_INVOKABLE`; properties, methods
and signals go through `QMetaObject`. Eight entries against the **75 properties
`QPushButton` alone exposes** *is* the argument for the by-name route. It also
closes the one refusal set the declaration leaves open on purpose: a leaf's
options are widget properties, which cannot be a closed set without Qt in the
build, so `button go( texx: "Go" )` is refused **by name** here — with the
control that two real properties on the same widget are accepted, or the rule
would be satisfied by a backend refusing every option there is.

**A handler is a hidden function, so the record carries something callable.** `on
save.clicked` becomes a function registered under a name user code cannot spell,
and the window record's handler entry carries a function **value** — the shape
`web.routes` already uses for a route. A backend therefore needs no registry and
no name-mangling scheme of its own.

**Declared and not yet acted on, said out loud rather than dropped in silence:**
`type: {USD}` is carried and unused, so a field is a plain text editor;
`show:`/`edit:` **cannot** be acted on from the record at all, because a
non-literal option is recorded by name and not by value — `show: cust.id` names
a place to read in the frame where the subject lives — so population is the
program's and the watcher pair that makes `form to edit` two-way is the next
increment.

### Studio's editor on Qt: the definition this repo already ships works

No Qt code ships. `docs/qt_gui_design.md` §0.1 records that Studio is to move
from GTK to Qt, and called its **editor** the one piece with no Qt counterpart —
GTK's answer being `GtkSourceView` plus a language file. **Measured, that was
wrong in the helpful direction**, and the correction is recorded rather than
quietly edited, because the paragraph said the existing language file *"does not
carry over"* and it does.

The nearest Qt answer is KDE's **KSyntaxHighlighting**, which *is* the extracted
Kate highlighting engine — and this repo already ships `editors/kate/gbasic.xml`,
whose own header reads *"Kate / KSyntaxHighlighting definition for gBASIC"*.

| | measured against libkf6syntaxhighlighting 6.24.0 |
|---|---|
| **Licence** | **MIT** (`Files: *`). The GPL-2.0-only items are one bundled definition, a test fixture and Debian packaging — so **unlike Qt itself it is statically linkable** and Apache-2.0 compatible |
| **Weight** | one 2 MB `.so`; libc, Qt6 Core/Gui/Network, libstdc++. No KDE desktop, no KParts. The `-data` package is only translations |
| **Our file** | **loads unchanged** — 20 formats over five lines |
| **Needs a widget?** | **No.** `AbstractHighlighter` is a pure callback interface, so highlighting is testable **headlessly** — better than GtkSourceView, where the equivalent needs a widget |

**A trap that does not announce itself:** `*.bas` is claimed by **two**
definitions at the same priority — the bundled FreeBASIC one and ours — and
lookup *by extension* picks FreeBASIC. No error; just *plausible but wrong*
highlighting, FreeBASIC being a near neighbour. A host must ask **by name**.

`tests/run_ksyntax.sh` keeps all of it measurable, and is **live** on the
development machine. It still skips cleanly where the library is absent, saying
the definition went unchecked.

The figures were *first* taken against an extracted package through a
`KSYNTAX_INCLUDE`/`KSYNTAX_LIB` override — which exists so the live path could
be **run before being committed**, a tier whose only exercised branch is its
skip being the green line that measures nothing — and the installed run then
reported **the same numbers**, which is what makes that method trustworthy
rather than merely convenient. The override earned its place at once, exposing
two defects in the suite's own parsing: a whole-value extractor that reported
the definition **missing on a correct run**, and then a first-token one that
truncated a list at `Normal Text`. Two shapes of value, two extractors.

### The `window` block: parsed, validated, and no Qt

The declarative half of `docs/qt_gui_design.md`, built on the measurements §5.2
and §5.1 record. **No Qt, deliberately** — a declaration is *data*, and
everything decidable about it is decidable without the thing it eventually
drives. That's the `web.routes` bet: a route table proven with no socket. So
the whole surface — every refusal, every position, the JSON — is gated
headless, on every platform, before a widget exists.

**Two lexer tokens and nothing reserved.** `window` is still an ordinary
identifier — a variable, a record key, a field, arithmetic — because the opener
fires only on the exact three-token shape `window IDENT (`, measured safe at
**153 uses of the word in the tree and zero instances of that shape**. The
other token is a bare `{IDENT}` where a `,`, `)` or newline follows, which is
how `type: {USD}` names a type at zero conflicts; `=` and `}` are deliberately
not in that set, so `x {date}= s` is untouched and a bare modifier inside a
*record literal* still refuses.

**`type: {USD}` works inside a declaration and `m = {USD}` is a located parse
error** naming the two spellings that do work — the declaration-only decision
enforced where an author can see it rather than when the line runs.

**Fifteen load-time refusals**, in the same pass and sink the `server` block
uses, so they reach `--json-diagnostics` and an editor's error list for nothing.
The sharpest is the one load-time validation exists for: **`on cancel.clicked`
with no `cancel`** is a handler that can never fire, and nothing at run time
would ever say so — the button simply isn't there to connect. The vocabulary is
closed, because a misspelled directive is a widget nobody sees; `table` is
**absent until it exists**, so writing one today is refused rather than silently
ignored. What is *not* checked says so: a leaf's options are widget properties
and Qt exposes 75 on a button alone, so that set cannot be closed without Qt.

**The near-miss hint had to learn transpositions**, and the lesson is that the
first version could not see the example its own comment claimed to catch:
`colunm` for `column` is a transposition, like `feild` and most of what fingers
do, and needs two edits under a plain one-edit rule.

**The declaration binds its name** to an introspectable record — nested
containers, each form's subject and direction, labels, parts and their options,
handlers as `{ target, signal }` — so a backend reads it with **no new
builtin**, exactly as `web.routes` reads a server record. It is **hoisted**, so
the block may sit below the program that names it, and `run_pre_registration`'s
tripwire caught that change and named both of its sets before anything was
committed, which is what that suite is for.

**A non-literal option is visible by name and not by value.** `show: cust.id`
names a place to read when something renders, in the frame where the subject
lives, so there is no value to report at load time. The head's options are all
literals and never unknown. That is a statement about what a declaration can
*know*, not a gap.

An earlier tier in this increment asserted that evaluating a window **refused**
— "declared but not yet executable" — which was right while nothing observable
happened and is now simply false; it was replaced by the positive claim it had
been standing in for. What still does not exist is anything that **renders** a
window, and that is a missing backend rather than a missing declaration.

**Three defects caught inside the increment, all by building it:**

- The refusal first landed in `outline_walk`, the walker behind
  `source_outline`, where it would have made **an editor's outline fail on any
  file containing a window block**. A window is a structural node and belongs
  *in* the outline, which is what it now gets.
- The new parse-context counter read as **garbage** — `gb_parse_ctx` is
  initialised field by field with no `memset`. The symptom was the giveaway:
  `type: {USD}` refused *inside* a declaration while `m = {USD}` succeeded
  *outside* one. Wrong in both directions at once is an uninitialised read, not
  inverted logic.
- Two of the suite's own premises were wrong: `field a` followed by a body is no
  production at all, and nor is a container word with options and no body — the
  grammar refuses both before the checker sees them, which is the zero-conflict
  discipline working rather than a gap.

### The Qt `window` grammar, priced in bison conflicts

No grammar ships — `src/parser.y` is untouched and still reports **zero**.
`docs/qt_gui_design.md` §5 listed the grammar cost of `window customer( … )` as
the second thing that had to be measured before any Qt code is written, against
a standard of zero. Ten shapes were put through bison; §5.2 records all of them.

**Zero is reachable, and getting there changed two things in the design's own
example** — which is the reason for measuring rather than reasoning:

- **`column margin: 8` becomes `column( margin: 8 )`.** Every conflict in the
  near-miss shape was *inside a record field's value expression*, not in the
  body question at all: an unparenthesised field list has no closing token, so
  the parser cannot tell where a value ends. Options go in parens everywhere.
- **`stretch` becomes `stretch()`.** A body-less bare word collides with `row`,
  a body-bearing one.

Behind both is the discipline that makes the existing `server` block free, and
it is not luck: **every item shape is decided by what follows the first
identifier**, so no two shapes share a prefix while differing in whether a body
follows. A window obeying that rule needs no reserved words and can grow its
vocabulary.

**The opener needs its own token from the lexer**, which costs no reserved word:
sharing the `server` block's `IDENT IDENT (` head measures **2 reduce/reduce**,
because after `IDENT IDENT ( … ) NEWLINE` the parser cannot tell which body is
coming.

**And `type: {USD}` does not parse today** — measured, a bare modifier is not a
value; it needs something to apply to. Admitting one as a primary expression
costs **4 shift/reduce**, which is exactly the count that got `IDENT expression`
rejected as a statement form, and the cause is inherent (`{USD} -5` is the
discriminating case). **Letting the lexer decide costs zero**: `{IDENT}` is
already one token, the lexer may look past the `}`, and a `,`, `)` or newline
means *value* while anything else means *applied*. That is a language addition
rather than a window feature, since a modifier as a value is useful wherever a
type needs naming, and it should be decided as one.

### The Qt event loop, answered by measurement

No Qt code ships here — this is the **experiment** `docs/qt_gui_design.md` §5
named as the one thing that had to be measured before any was written, now
`tests/run_qt_loop.sh` over `tests/qt/` so the answer stays measurable instead
of being written down once.

**The question is whose loop waits.** gBASIC's own is a single `poll()` over the
webserver's descriptors, libcurl's descriptors and the root mailbox, with timers
riding the timeout. Qt has a loop of its own and needs to be the one waiting,
because it watches the keyboard and the mouse — and because Qt opens **nested**
loops: a modal dialog, `QMessageBox`, `QMenu::exec()`, drag-and-drop and
`QProgressDialog` each run an event loop inside the first.

| | ordinary | with a modal dialog up |
|---|---|---|
| **B** — gBASIC owns, Qt pumped | 30 polls, 15 Qt ticks, worst gap **52 ms** | 18 polls, worst gap **651 ms** over a 600 ms dialog |
| **A** — Qt owns, gBASIC source as `QSocketNotifier` | 4 of 4 served | **4 of 4**, three *during* the dialog |

Same on the offscreen platform and on a real display. **Direction A is the
architecture and B is ruled out by measurement** — B is flawless until something
opens a nested loop, and then a webserver stops answering and every timer misses
for as long as a message box is up. A `form` that validates its input will want
a message box.

**Both shapes are measured on purpose, because the one that fails does not fail
in ordinary operation**, and the B tier asserts the *starvation* — so it goes
red if a future Qt makes the nested loop cooperative, which would reopen a
decision taken on this measurement.

**A finding §5 did not predict, now a stated contract:** a `QSocketNotifier` is
level-triggered, so the first version of the probe — which never read its pipe —
fired **545,066 times for one byte**. Same defect class PLAT-HTTP already
recorded. Every gBASIC source registered with Qt must be drained by its handler,
and the tier asserts a ceiling on the activation count rather than merely that
the source was served.

**And it now carries a requirement for the first backend commit.** Asked after
the question *"will gBASIC still run on a text-only computer?"* — **it will,
completely**: the lean release builds with `GTK_AVAILABLE=0`, this repository's
test binary carries `HAVE_GTK=0`, and a program with no `window` block is
untouched. Only *opening* a window needs a display, and a window block still
parses, validates and introspects with no Qt at all.

The hazard is worse than "it will not work", and the suite measures all of it:
**with no display Qt calls `qFatal` and aborts** — SIGABRT, exit 134, core
dumped — and `qFatal` cannot be caught, so by the time the process knows it is
gone. A crash also takes block-buffered stdout with it, so a program printing
its progress prints nothing and the failure reads as line 1: exactly the defect
GTK produced, which `run_gi.sh` records as a widget built before `gtk_init`,
exit 139.

**And the environment cannot be read instead** — the obvious guess, and wrong:
Qt found Wayland through `XDG_RUNTIME_DIR` with `WAYLAND_DISPLAY` unset. So the
refusal asks **Qt itself, in a forked child** — a process we can afford to lose
— and the parent reads a status. Proven rather than planned: **no** where Qt
aborts, **yes** on a real display, **yes** under `QT_QPA_PLATFORM=offscreen`
(which stays something a *user* may set, so a headless server can render to an
image), and the parent exits cleanly in every case so a diagnostic can still be
printed.

**What it does not answer, stated rather than implied:** re-entry into the
evaluator (the probe proves a real Qt signal reaches a C callback through a
`moc` translation unit; `invoke_function` from there is inferred from
`gi_signal_marshal`, which ships it for GTK), and Windows, where
`QSocketNotifier` works on **sockets only** so direction A will need
`QWinEventNotifier` for anything else.

**For an author, nothing changes**: a GUI stays one optional part of a program.
A program with no window is untouched; one with a window hands the thread to
`QApplication::exec()` and everything else carries on being served. The change
is inside the interpreter, not in the language.

Three design questions were also settled (§7): `field` keeps `type:` rather than
gaining a directive per kind; `column`/`row` stay the layout pair and a table's
parts are `field`; and a `window` may carry the subject as a shorthand, which a
`form` shadows and a `table` never inherits — a table wants a list and a
window's subject is one record, so inheriting there would be a guess dressed as
a shorthand.

### `tests/premise.sh`: a tier that cannot build its premise says so

Six suites failed on Windows for reasons that were facts about the **harness**
and not about gBASIC (`docs/windows_port_status.md` §30): `chmod 000` does not
bite where permissions are ACLs, `mkfifo` does not exist, `/usr/bin/time -f %M`
is not installed, and the stack size is the linker's rather than `ulimit`'s. A
suite that fails for the wrong reason is one people learn to ignore.

Most of the tree already had the discipline — `run_dir_builtins`,
`run_finio_nacha`, `run_web_routes`, `run_repl` and `run_file_stream` each
guard their own premise, one of them in the words *"Asked of the FILE, not the
platform"* — and four sites had missed it. They are guarded now, and the shared
probes have a home.

**The probes ask the machine, not `platform()`**, which is stronger rather than
lazier: `chmod 000` also fails to bite on a Linux FAT or CIFS mount and under
any root shell, a container may ship no `/usr/bin/time`, and MSYS `ln -s`
silently makes a **copy** — so a test on the platform *name* would be right
about Windows and wrong about all four. `platform()` is for the language's own
divergences; a harness probes the capability.

**Which way a broken premise fails decides the treatment**, and both cases are
in the tree. In `run_scratch` a copy-instead-of-link *satisfies* the conclusion
— deleting a copy leaves the original alone, which is exactly what that tier
concludes — so a failed premise must **fail**. In `run_glob` the same copy makes
`through=` answer 1 and the tier reports that the walk *does* follow links, a
false failure about gBASIC from a fact about `ln -s` — so there it must **skip**.

**The hazard it adds is a silent shrink**, which is why the tripwire is in
`run_portable.sh`: a suite that calls a probe without sourcing the file gets
127, which `if ! premise_x` reads as "cannot", so every guarded tier skips and
the suite stays **green** while measuring nothing. Demonstrated, not reasoned,
with a vacuity control on the scanner — and it caught its own stale pattern
within the hour, the rename sweep being unable to match the filename spelled
`premise\.sh` inside a regex.

**And the skips are provable.** On a full machine every probe answers yes, so
every skip is unreachable and therefore untested; each probe reads its cache
from the environment (`_premise_rss=no ./tests/run_read_at.sh`), which is how
each one was checked to say the right thing rather than merely to compile.

It also fixed a pre-existing defect of exactly its own class: `run_portable`'s
`/proc` tier extracted `gb_have_proc` with `declare -f` but not the helper it
calls, so it printed `_gb_portable_forced: command not found` on every run and
then answered **correctly by luck** — the missing call returns 127, the `&&`
short-circuits, and the real test below it runs. That also meant
`GB_PORTABLE_FORCE=noproc` could not be exercised, leaving the answers-no half
of that function unreachable on every machine in the gate.

### Paths read either separator on Windows, and `read_at` reaches past 2 GB

Both came from a **Windows run** of the metadata increment
(`docs/windows_port_status.md` §28, answered in §29), which is the only thing
that can execute `src/platform_win32.c` — the cross-compile ratchet proves it
compiles and nothing more.

**`read_at` and `overwrite` refused every file over 2 GB on Windows.** Both
positioned with `fseek`/`ftell`, whose `long` is 32 bits there even in a 64-bit
build, and capped their arguments at `LONG_MAX`. Measured on a 3 GB sparse file,
`read_at(f, 0, 4)` raised `(Invalid argument)` **at zero**, because both ask the
file's size first — so the two functions that exist for large files refused
every large file. `gb_fseek`/`gb_ftell`/`GB_OFF_MAX` are in the platform layer
now (`_fseeki64`/`_ftelli64` on Windows, the same calls as before on POSIX,
where `long` is already 64 bits). A tier runs on every platform over a 3 GB
sparse file.

**`temp_file` built its path with a backslash while the four path splitters
scanned for `/` only**, so the increment disagreed with itself:
`file_name(temp_file({prefix: "vendor-"}))` answered the whole path and
`directory_name` of a file made `in:` a directory answered that directory's
**parent**.

Two fixes, and **neither is a translation**. `\` is a **legal filename
character** on Linux — measured, `touch "we\ird.txt"` succeeds on ext4 — so
normalising at the door would corrupt real files. Python does not translate
either: `os.path` *is* `ntpath` on Windows, a second implementation reading both
separators, while `posixpath` keeps the backslash.

- **gBASIC speaks `/` and the platform layer normalises at the boundary**, which
  is the rule `gb_realpath` and `gb_exe_path` already followed with the argument
  written beside them. The temp bodies join with `/` now — conformance, not a
  new decision.
- **A path arriving from outside gBASIC is read with either separator, on
  Windows only.** `file_name`, `directory_name`, `extension`, `stem` and
  `join_path` read `path_is_sep` — which already existed, carrying this exact
  argument, and had simply never been applied here. `join_path` still *writes*
  `/`. **Nothing changes on POSIX**, which `tests/path_split_test.bas` now
  asserts with its control.

**`ln -s` is not a portable way to get a symlink, and the premise is the fix.**
MSYS `ln -s` **copies** by default, so `run_scratch`'s symlink tier built three
copies on Windows and **passed vacuously** — deleting a copy leaves the original
alone, which is exactly what that tier concludes. Making the links with
gBASIC's own `symlink()` inherits the same hazard, so what removes it is
**asking whether it worked**: those tiers assert `is_symlink()` on each link
before anything is removed, and a failed premise is a *failure*, not a skip.
Proven by perturbing `symlink` into a hard link.

### Metadata: `permissions`, `chmod`, `set_mtime`, `is_symlink`, `symlink`

`chmod` was the last outstanding item of the five
`docs/etl_files_design.md` §1 called absent — and **measuring around it found
three defects rather than one gap**.

- **`file_type` follows a symlink**, so nothing could ask whether a path *is*
  one. Measured: a link to a file answers `file`, a link to a directory answers
  `folder`. `gb_is_symlink` had been in the platform layer since the recursive
  glob needed a cycle guard, exposed by nothing — and `remove_tree` had just
  made the distinction user-visible (*"is a symlink, not a tree"*).
- **Nothing could create one.** Three runners build links with `ln -s`, and
  `tests/run_scratch.sh` states that its load-bearing tier lives in bash
  because gBASIC could not make a symlink.
- **The listing disagreed with `file_type`.** It fell back to `"file"` for
  anything that was not a directory, so a **dangling symlink, a FIFO, a socket
  and a device all arrived labelled `file`** while `file_type` said `unknown` or
  `other`. Two routes to one question disagreeing, and the listing held the
  wrong one: there is no file there. `if e.type = "file" then read(e.path)`
  raises on the first and **blocks forever** on the second, and
  `files(d, "**/*")` shares the code.

`permissions(p)` answers **two different questions on purpose**: `mode` is what
the file says, `readable`/`writable`/`executable` are what *this process* can do
(`access(2)`). Root reads a `0000` file and a `0644` file on a read-only mount
is not writable, so conflating them is the classic bug. **The mode is text and
that is forced**: gBASIC has no octal literal — `0o600` is a parse error, `0600`
is the number six hundred — so `chmod` refuses a number **by name**, with the
arithmetic in the message, because six hundred is a perfectly good `mode_t` that
would set bits nobody asked for *and succeed*.

`set_mtime(f, when)` is the write half of `file_mtime`; `copy` does not preserve
a timestamp, so an archive step that keeps the source's own time had no
spelling. A number is refused naming `from_epoch(n)`, and a time-only
`datetime` is refused because it names no instant.

**Windows**, under the ruling that a divergence be minimal and named rather than
refused: `is_symlink` and `set_mtime` are identical; `symlink` names
`SeCreateSymbolicLinkPrivilege` when it is not held, because "permission
denied" sends an author to the filesystem for a policy decision;
`permissions.executable` is **`unknown`**, Windows deciding by extension rather
than by a bit; and `chmod` applies the owner write bit as
`FILE_ATTRIBUTE_READONLY` and **warns** (`2114`) about the eleven bits it cannot
express. No ACL is attempted — `src/platform_win32.c` is syntax-checked against
real `windows.h` and executed by nothing here, so ACL code would be a claim with
no evidence. `tests/windows/scratch_metadata.bas` and
`docs/windows_port_status.md` §27 hand that measurement over.

`tests/run_metadata.sh` — 57 fixture checks plus the tiers a fixture cannot
hold: `stat -c %a` as an **oracle** for the mode (`chmod` then `permissions` is
two calls into one implementation and passes on any self-consistently wrong
rendering — the decimal 420 for 0644 reads as an answer), the mode-versus-access
question answered **either way round** (as an ordinary user a `0000` file is
unreadable and the two agree; **as root** it is readable while the mode still
says `0000`, which is the divergence itself), a **FIFO** — the one file kind
gBASIC cannot create and the one that makes the old `"file"` label dangerous
rather than merely wrong — and a source tripwire for warning 2114, which is
unreachable on POSIX where every bit is honoured.

Seven perturbations proven red, and one of them found **two checks of mine that
could never have failed**: passing `error` to the `refused()` helper *claims* it,
so the `if error then` immediately after was false and the two message
assertions inside it never ran. Caught by disabling the numeric-mode refusal and
watching the file stay green — falling through to the ordinary type check still
refuses the call, while naming nothing a reader can act on.

### Scratch space: `temp_file`, `temp_dir`, `remove_tree`

Three builtins for one job — make somewhere to work, and get rid of it
afterwards — and before them a program had **neither end**. There was no way to
ask for a unique name, so `persist.bas` writes `path + ".tmp"` beside its
destination and two writers of one file share one temp name; and `remove_dir`
removes only an *empty* directory, so nothing in the language could remove a
tree it had just built.

`temp_file([options])` and `temp_dir([options])` **create** the file or
directory rather than naming one, because a function that answers an unused
name hands back a race. Both answer a reference, so `write`, `read`,
`atomic_replace`, `files` and `remove_tree` compose with no modifier. Options
are `in:` (which directory) and `prefix:` (a name hint), each refused by name
if misspelled; a prefix containing a path separator is refused, since one that
could climb out would put the file somewhere the caller did not name.

**`in:` exists because of a measurement, not a preference.** The brief for a
temp file is the safe-write pattern — write a temp, swap it in — and written
the obvious way *that does not work*: `atomic_replace` is same-filesystem only,
and the system temporary directory is routinely on another filesystem. Measured
here, `/tmp` is tmpfs against the repository's ext4, so a temp file in `/tmp`
cannot be swapped onto a destination beside the program's own data. With
`in: directory_name(dest)` it can.

On POSIX the file arrives at **0600** and the directory at **0700**, which is
what lets a program hold a secret in one — gBASIC has no `chmod`, so there is
no narrowing it afterwards. On Windows it inherits the directory's ACL and that
promise cannot be made; the divergence is the mode, not the uniqueness.
**Nothing is removed automatically**, deliberately: in the safe-write pattern
the temp file is *meant* to outlive the call that made it.

`remove_tree(d)` removes a directory and everything in it. It gets its own name
rather than an option on `remove_dir`, which was already decided in the comment
above `remove_dir`: the option it would be offered is a recursive delete, and
that "belongs to a decision nobody should make by passing a flag".

- **A symlink inside the tree is unlinked, never followed** — the load-bearing
  property, and the one its own fixture cannot assert, gBASIC being unable to
  create a symlink. The suite builds a tree holding a link to a directory
  outside it and requires the target to survive *with its content*; the
  perturbation that descends the link destroys it while still reporting success.
- **A symlink given as the top path is refused, naming it.** `rm -rf` on a link
  removes the link and stops, which is safe and silent — and a function called
  `remove_tree` answering "done" having removed no tree is worse than a refusal.
- **Depth is bounded at 256**, the glob's bound, and the refusal names the
  **top** of the tree: the first version named the path 256 levels down, 512
  bytes of separators that did not fit in the message, so it reported a
  truncated path with its reason cut off the end.
- A failure may leave the tree **partly removed**, which is why the message
  names the path it stopped at.

`tests/run_scratch.sh` — 39 fixture checks plus the four tiers the fixture
cannot reach (the symlinks, the 0600/0700 modes read with `stat`, the
cross-device difference, the depth bound with its control). Seven perturbations
proven red, each by the tier written for it. Two defects in the runner found by
those perturbations and both worth recording: a fixture that *died* reported only
the death and swallowed the `MISMATCH` it had already printed, and
`fmode=$(stat ...)` on a file a perturbation never created ended the suite
**silently** under `set -e` — the seventh instance of that trap in this tree, in
the one tier whose whole job is to notice a missing file.

### `read_at(f, position, count)` — the other half of `overwrite`'s offset

`overwrite(f, text, position)` has written at a byte offset since it shipped and
**nothing could read at one**, so a program could rewrite the middle of a file
it had no way to inspect and the only reader was whole-file.

That asymmetry also made **binary input unstreamable**: `for each line in f` is
the only other bounded reader and a line is unbounded, so a file with no newline
byte in it is read whole however the loop is written. Measured on 50 MB of such
a file — **14.8 MB resident chunked against 115 MB by line**, and flat across a
4× change in file size.

```basic
pos = 0
while true
    chunk = read_at(f, pos, 65536)
    if chunk = "" then break
    handle(chunk)
    pos = pos + byte_count(chunk)      ' NOT len(chunk)
end while
```

**Advance by `byte_count`, never `len`** — a position is bytes and `len` is
codepoints. On text they agree; on anything else the loop advances short,
re-reads what it already had, and reassembles a longer corrupted copy in
silence. Measured, a 65,536-byte chunk of random bytes has `len` 62,800. The
suite's own 3 MB reassembly tier found this; its 50 MB tier could not, because
NUL is a single-byte codepoint and comfortable data hid it.

A count past the end is clamped and **the allocation follows the file rather
than the argument**, so a generous chunk size costs nothing and needs no
size check first. At or past the end the answer is `""`, because that is how a
reader terminates — `overwrite` refuses past the end for the opposite and
equally good reason: writing there would have to invent the bytes in between.

---

### Recorded at release: changes that landed without an entry

These landed in this release with no section of their own and were found by
reading the commit list against this file when it was closed. Each is dated by
its commit.

#### GTK and the `gi` bridge are removed; Qt is gBASIC's GUI (2026-10-22, 19a830fe)

- **REMOVED.** The GTK 3 `gui` module, the `gi` GObject-Introspection bridge,
  the `gobject`/`gboxed` value kinds (`type()` no longer answers them), the
  `gtk`, `gtkui`, `gtkui_gtk`, `gui`, `sourceeditor` and `datagrid` libraries,
  `stdlib/gtksourceview`, and the `HAVE_GTK`/`HAVE_GIR`/`HAVE_GIO` build
  switches. A GUI is a `window` declaration rendered by Qt now (see the Qt
  sections above). `gi` went with GTK because nothing used it for anything
  else. `bound` was kept: it is a general feature. The last commit containing
  the GTK stack is `d997c94`.

#### `unknown` is three-valued: SQL's truth tables (2026-10-24, 4f3eb1ed)

- **ANSWERS CHANGE.** `unknown` is gBASIC's SQL NULL, so `not`, `and` and `or`
  follow Kleene's tables and `unknown` propagates through comparison and
  arithmetic: `unknown = 1`, `unknown > 1`, `-unknown` and even
  `unknown = unknown` are all `unknown`. `unknown and false` is `false` and
  `unknown or true` is `true`. `if`, `while` and `until` still refuse an
  unknown, so **`if x = v` with `x` unknown now raises** where it was false:
  write `not is_unknown(x) and x = v`, or `default(x, ...)`. The same-value
  routes (`contains`, `find`, `unique`) still treat `unknown` as itself;
  `nothing` stays two-valued. Three cookbook recipes now print `unknown`
  where they printed `false`. `unknown > 5` now says "unknown cannot be used
  as a condition" where it said "unknown and nothing support only = and !=".
  `tests/run_three_valued.sh` holds SQL's tables, written by hand.

#### The second equality, and one order for NaN (2026-10-23, f8859430)

- The routes that ask "is this the same value" (`contains`, `find`,
  `remove_value`, `unique`, the deep comparison of arrays and records, a
  watcher's change test) treat NaN as the same value as NaN; `sort`, `min`,
  `max`, `median` and the percentiles put NaN after +inf and before any
  absence. `=` and `<` keep IEEE's answer.
- **ANSWER CHANGES:** the deep comparison compared numbers by their double, so
  `[9007199254740993] = [9007199254740992]` was true while the scalar
  comparison said false. It compares exactly now.

#### `serialize` writes version 3, the portable encoding (2026-10-23, f0313ef6)

- **BYTES CHANGE.** `serialize` copied integers in the writing machine's byte
  order and carried only a number's double, so a payload was readable only by
  the same kind of machine and 2^53 + 1 came back as 2^53. Version 3 is
  little-endian, carries a number's exactness, writes dates and durations
  field by field and money with its currency code, and is the encoding G-SQL's
  rows share. The reader still accepts versions 1 and 2 (and, since this
  release, from either byte order). **An exact 7 and an inexact 7.0 now
  serialize differently while `=` calls them equal**, so code that compared
  serialize output as a stand-in for `=` must compare with `=`. A 0.10.0
  binary cannot read a version 3 payload.

#### A counted loop's counter is exact (2026-10-30, 27432622)

- `for i = a to b` rebuilt its counter from a double on every pass. It is an
  exact integer whenever its start and step are (the default step is an exact
  1): invisible below 2^53, but `i + 2^53` came out one short and a loop
  starting at 2^53 never ended.

#### `{date}`, `{time}` and `{datetime}` take a datetime (2026-10-31, 7a3df4b4)

- A datetime value converts to its date, its time of day, or a datetime; a
  value lacking what the kind needs is refused naming what it lacks
  (`tests/run_datetime_convert.sh`). G-SQL's `CAST AS DATE` takes text's date.

#### Methods on handles (2026-11-01, 6a9d3aec, e4a472e3)

- `h.verb(args)` is `module.verb(h, args)` for G-SQL connections and blocks,
  Qt windows, and sqlite, pg, odbc, ldap, xml reader, process, http and xlsx
  workbook handles: a handle's methods are its module's verbs, derived rather
  than listed. A record's own function field and a variable named like the
  module still win (`tests/run_handle_methods.sh`).

#### `platform()` (2026-10-17, 2c977d63)

- `platform()` answers `"linux"`, `"windows"`, `"macos"` or `"posix"`, so a
  program (or a test) can ask rather than assume; merged with the Windows
  port's path-separator fixes.

#### `elseif`, `elsif`, `elif` and `endif` name gBASIC's spelling (2026-11-02, 815395dd)

- They said `unexpected DOT, expecting LPAREN` (the word parsed as the start of
  a call). Each now says what to write: "write `else if`, two words, and one
  `end if` closes the whole chain"; "an if ends with `end if`, two words". A
  function named `elseif` still works.

#### The Qt widget surface (2026-10-17 to 2026-11-03)

- The Qt sections above describe the backend's opening and its later
  additions; the widgets between landed without sections of their own. A
  `window` can hold, and a program drive: form binding, `table` (and a table
  that asks for its rows), `tree`, `tabs`, `cells`, `text`, `memo`, `choice`,
  `source` (a code editor with gutter marks), `split`, `scroll`, menus,
  context menus, docks, a toolbar and a status bar, dialogs and the file
  chooser, a modal window, icons, the wheel, keyboard shortcuts, the
  clipboard, column alignment, and a window built at run time as a record (the
  builder, checked by `qt.check`). `docs/qt_gui_design.md` and
  `docs/qt_cookbook.md` are the reference; each feature has its own
  `tests/run_qt_*.sh`.

## 0.10.0 — 2026-10-16

**Read this first.** This release is the **file substrate an ETL job needs**,
and three things in it change what an existing program gets.

**Two diagnostics were reworded**, so anything quoting one verbatim — a book
passage, a test, a support note — has to re-capture it:

| was | is |
|---|---|
| `for in expects an array` | `for in expects an array or a file` |
| `list/files/folders expects one directory argument` | `list expects a directory and an optional pattern` |

**Five path builtins now refuse a path containing an interior NUL** where they
used to truncate it. This is the one change that can stop a program that used to
run — and the answer it used to give was about a different path: `file_name` of
`"/a/b" + chr(0) + "x/c.txt"` answered `"b"`, the basename of `/a/b`. `read`,
`read_lines`, `lines`, `chars` and `bytes` **on a directory** likewise refuse by
name rather than, as before, ending the process with `SIGABRT` and a core dump.

**And this is a MINOR release**, by the rule 0.6.1 set and 0.9.0 restated: a
patch is *nothing is added, nothing is removed, and no message changes*. This
adds a builtin (`stem`), a library (`intake`), an optional pattern argument to
three builtins and two fields to the listing record — and two messages moved.
Nothing is removed.

### Large files: `for each line in f` streams

A file read no longer has to fit in memory. Iterating a **file reference** walks
it a line at a time, holding only the longest line:

```basic
for each line, n in extract
    if not parses(line) then
        print to error "line " + string(n) + " will not parse"
    end if
end for
```

Measured on a 161 MB, 4-million-line CSV: **13.3 MB resident, against 750 MB for
`read_lines` over the same file** — 56× less, and flat across a 21× range of
input where the whole-file route is proportional. A 10 GB extract is ordinary
rather than impossible.

The loop owns the handle, so there is no `open`/`close` to pair: it closes when
the loop ends, on `break`, on a `break` naming an outer loop, on a `return` from
inside it, and when a raise passes through. A **read error raises** rather than
ending the loop quietly — a truncated read reported as end-of-file is the
difference between a failed load and a silently short one.

**`read_lines` was truncating a line at an interior NUL**, while `read(f)` on the
same file returned every byte. Lines are counted bytes now, so the two agree.

**And `break` out of a named `for each` leaked its iterable** — 112 bytes per
occurrence. Found by reading the loop before adding a file to it.

### Finding files: `files(d, "**/vendor_*.xlsx")`

`list`, `files` and `folders` take an optional **glob pattern**. With no pattern
they list one level, exactly as before; with one they walk, and the pattern is
matched against the path relative to the directory:

```basic
for each f in files({dir}"/data", "**/vendor_*.xlsx")
    load_workbook(f.path)
end for
```

The language is glob as a shell with `globstar` means it — `*` and `?` within a
segment, `[a-z]` classes, and `**` for zero or more whole segments. **Verified
against `bash`**, not against a golden of our own output: twelve patterns over
one tree, expanded by both, required to agree exactly.

- A **pattern that matches nothing is an empty array**, never an error. A run
  with no new files is a normal day.
- A **leading `.` must be matched explicitly**: `*.json` does not return
  `.intake.json`, and `**` does not walk into `.git`. With no pattern every
  entry comes back, dotfiles included — `ls` against `ls *`.
- The walk is **pruned by the pattern**, so `files(d, "2026/*/*.xlsx")` opens
  that year's folders rather than the estate.
- The walk **does not follow symlinks to directories**, because `ln -s .. loop`
  would make it run forever and a hang reports nothing at all. Name the link as
  the directory, or resolve it with `real_path`. A symlink to a **file** is an
  ordinary entry.
- A pattern that cannot be *meant* is **refused** rather than left to match
  nothing — empty, absolute, an empty segment, or containing `.` or `..` —
  because a pattern usually comes from configuration, where "found nothing"
  hides a typo.

### Directory entries carry `size` and `modified`

The listing record is now `{name, path, type, size, modified}`. **Both were
already being paid for**: the listing stat'd every entry to decide `type` and
threw the rest of the result away. Reading `e.size` is a field read where
`file_size({file}e.path)` is a call, which is what an incremental load needs
when the decision to process a file is a filter over thousands of them.

`size` is **`unknown` for a folder** — never `0`, which would read as an empty
tree — following `file_size`'s own refusal. Both fields are `unknown` when the
entry could not be stat'd, which a long walk does meet.

**One thing this takes away:** because `modified` is a `datetime`, an entry no
longer goes through `encode`, which refuses typed values. It is kept a datetime
so that it agrees with `file_mtime` — two routes to one question disagreeing
about the type is the defect, not the convenience — and because
`if e.modified > last_run` is the whole of an incremental load. Use
`notation.to_text`, which round-trips a whole entry including the datetime, or
`epoch(e.modified)` for a number.

### Listings come back sorted by path

`readdir` order is the directory hash's: neither alphabetical nor stable across
machines. Every caller had to sort (`stdlib/filetree.bas` did it by hand), and a
recursive walk interleaves depth-first in an order nobody can predict.

### An unreadable subdirectory warns instead of ending the walk

A directory you **named** that cannot be read still raises — you got none of
what you asked for. A subdirectory reached by a recursive pattern is different:
one locked folder must not throw away a scan of ten thousand files, so it emits
**warning `2113`** naming the path and the OS reason, and the walk continues.
`on warning ignore` silences it; `on warning stop` turns it back into an error
for a job that needs completeness.

### `file_mtime` was already there

The ETL design listed `modified` as missing. It is not: `file_mtime(f)` has
answered this for months, as a `datetime`, in local time, on directories as well
as files, with a Windows body that reads through `gb_file_mtime` so a TZ
difference cannot shift it. Found by looking at the platform layer before
writing the easy half of an increment. It is documented, and the design doc now
carries the correction — a list of what is missing is a claim about the tree, and
one that nothing runs rots like any other.

### Taking a path apart: `stem`, and two thirds that were already there

`stem(p)` is the last component with its extension taken off — the business key
a filename usually carries:

```basic
for each f in files({dir}"/data/intake", "**/*.csv")
    key = stem(f.path)                                  ' vendor_2026-03
    done = join_path(directory_name(f.path), key + ".done")
end for
```

It is the other half of one cut, so it and `extension` always agree about where
the boundary is: with an extension, `stem(p) + "." + extension(p)` is
`file_name(p)`; without one, `stem(p)` *is* `file_name(p)`. Everything that is
not an extension therefore stays — `stem(".bashrc")` is `".bashrc"`, `stem("..")`
is `".."`, `stem("a.")` is `"a."`, and `stem("archive.tar.gz")` is
`"archive.tar"`, the last suffix coming off rather than the first.

**That invariant is what found the only real design question in it.**
`extension` answers `""` for two different reasons — no dot at all, and a dot
with nothing after it — and only the first means "nothing to strip". Before the
trailing-dot rule, `stem("a.")` answered `"a"` while `extension("a.")` answered
`""`, and `stem("..")` answered `"."`: two ordinary-looking filenames that a
golden would have recorded as expected. `extension` is unchanged, having already
answered `""` in both cases, so no golden moved. Checked against python3's
`posixpath.splitext` over the same battery, an independent implementation: 17 of
18 agree, and the one that differs is `"a."`, where python can answer `"."`
because its extension keeps the dot and ours is documented as dropping it.

**The rest of path splitting already existed.** The ETL design listed
`basename`, `dirname` and `stem` as missing; `file_name`, `directory_name` and
`extension` have been builtins for months, documented, taking a plain string or
a file or directory reference alike. That is the **second** item in that one
list to turn out already shipped — `modified` was the first — and the design doc
now carries both corrections. `stdlib/edgar.bas` hand-rolled `directory_name` as
a 17-line segment walk; it is one call now, with all 252 example goldens
byte-identical.

### Every path builtin refuses an interior NUL

`real_path` and `file_type` have refused a path containing a NUL byte since they
shipped. The other five in the same function did not, and the argument for the
refusal was written three lines above the branches that ignored it: a path
crosses into the system as a NUL-terminated C string, so one with a NUL inside
would be **checked as one path and opened as another**.

Measured with `p = "/a/b" + chr(0) + "x/c.txt"` before the refusal was widened:
`file_name(p)` answered `"b"` — the basename of `/a/b` — `directory_name(p)`
answered `"/a"`, and `join_path("/a" + chr(0) + "b", "c")` answered `"/a/c"`.
Three plausible paths, none of them about the path the program was holding, and
nothing raised. All seven refuse now, including **both** arguments of
`join_path`, since a rule applied to the first alone is one a caller walks around
by swapping them.

If you were relying on the truncation — you were not; it answered about a
different path — the explicit spelling is to split the text yourself.

### `intake`: what arrived, what was taken

The half of an ETL cycle that needs **state**. Everything else the file work
added was a primitive, because it was a thing the language could not do; *"have
I already imported this?"* is different in kind — a program could always answer
it, and had to write the answer itself, every time, differently.

```basic
load intake

ledger = intake.open({file}"/data/.intake.json",
                     { identity: "content", ready: "renamed" })

for each f in intake.arrived(ledger, {dir}"/data", "**/*.xlsx")
    rows = read_vendor(f.path)
    ledger = intake.taken(ledger, f, { rows: count(rows) })
end for

intake.close(ledger)
```

**Two options are required with no default**, because each is correct for one
kind of source and wrong for the others — and being wrong looks exactly like
success. `identity:` says what makes two files the same file: `"path"`,
`"stamp"` (path, size and modified time, which a listing already carries, so it
costs nothing) or `"content"` (sha256, which loads the whole file — just over
twice the file in resident memory, so it is refused above `max_hash:` and
refused outright at *open* time on a build without libcrypto, rather than
failing at the first file hours into a run). `ready:` says when a file has
finished arriving: `"renamed"`, `"sentinel"` (take `x` once `x.done` appears),
or `{ stable_for: 30 seconds }` — which is **a probability and not a
guarantee**, and the reference says so: measured, a file's size held still
across consecutive samples *three times* while it was still being written.

`intake.taken` **returns the ledger**, like `accounting.post` and
`lending.apply`, because a record is a value — a mutate-in-place API here would
silently do nothing, and nothing means every file is imported again next run.
Durability is per file: `taken` appends one line to a journal beside the
snapshot and `open` replays it through `for each line in f`, so the recovery
path is the streaming read that shipped in this same release. Measured against
the snapshot-rewrite design it replaced, at a 20,000-entry ledger: **322 ms
against 2041 ms, and 13 KB written against 266 MB.**

### `intake.archive` and `intake.purge`

```basic
ledger = intake.archive(ledger, f, { to: {dir}"/data/archive", keep: 180 days })

r = intake.purge(ledger)                      ' reports; deletes nothing
r = intake.purge(ledger, { dry_run: false })  ' and this deletes
ledger = r.ledger
```

**Archive mirrors the tree the file came from**, so `2026/Q1/vendor.xlsx` lands
under `2026/Q1` — which is what the `relative` field is for, two files in
different quarters having the same `name`. Within one filesystem it is a single
rename, **asserted by inode** rather than by a stopwatch, because an
optimisation nothing measures can quietly stop happening. Across filesystems it
copies, **checks the byte count**, and only then deletes, so a copy that
reported success and wrote short leaves the original where it was. `move` is
deliberately not used: its cross-device fallback is copy-then-unlink with no
check between them.

Nothing here `fsync`s, so this is **not** a durability claim — the same caveat
`atomic_replace` already carries. What is promised is narrower and testable: the
archive exists with the source's byte count before the original is removed.

An **existing target is refused**, naming both paths, because `copy` overwrites
in silence and under `identity: "content"` a corrected re-drop has the same
relative path as the file it corrects. `{ on_collision: "replace" }` says
otherwise. And `keep:` must have a **fixed length**, so `180 days` is accepted
and `6 months` is refused — months and years vary, and a retention stored as
seconds cannot carry one.

**`purge` reports and deletes nothing by default.** Deleting data is the one
operation here that cannot be undone, so `dry_run` is true unless you say
otherwise, and both runs return the same shape: `{ dry_run, considered, due,
purged, bytes, items, ledger }`. Two rules it will not break — nothing is
deleted that the ledger does not record as **archived**, however old it is; and
the **entry outlives the file**, marked purged with its `meta` dropped, because
an entry removed with its file makes that file newly arrived the next time a
counterparty re-drops it. `{ as_of: datetime }` asks what a purge would do at
another moment.

**Three things were wrong and running it found them**, each now carried by a
tier: `purge` returned the report alone, so a real purge deleted the files and
handed the caller nothing to rebind (the report carries the new ledger now, and
`close` replays the journal before compacting, so dropping it is wasteful rather
than destructive); and `keep: 6 months` **archived the file and then refused**,
because the months check lived in a conversion that ran last — a refusal after
an irreversible act is not a refusal. That conversion was also computing 180
days through **local time**, which across a DST boundary is an hour short; the
suite pins `TZ=UTC`, where the wrong arithmetic gives the right answer, so that
claim has a tier which states the timezone.

### `read` on a directory aborted the interpreter

`read`, `read_lines`, `lines`, `chars` and `bytes` on a path that is a directory
ended the process with **SIGABRT and a core dump**. On Linux `fopen` on a
directory succeeds, `ftell` answers `LONG_MAX`, and the allocation of that
fails. The crash took block-buffered stdout with it, so a program printing its
own progress printed *nothing*, and the failure read as line 1 of the file.
They refuse by name now — `could not read file: <path> (Is a directory)` —
which is what `file_size` on the same path has always done. `for each line in f`
was never affected.

**And `persist.read_status` raised on the same path**, in the one function whose
whole contract is that it reports missing, corrupt or loaded as a **value**:
`exists` answers true for a directory, so the existence check passed and the
read raised underneath it. An unreadable store is `corrupt` with the reason in
its message now. Both were found by an `intake` tier that put a directory where
a ledger file should be — the first thing a program does with a path a user
supplied.

### A library's own dependencies go inside its `library` block

`docs/reference.md` said *"`load` is a declaration, and either position
works"*. That is true of a `program` block and false of a library, and the
failure mode is the worst available: measured, a library whose `load` sits at
the top level **works** for a caller that loads the same dependency and
**fails** for one that does not — so the author tests it from a program that
loads both and ships something that fails for somebody else. The reference now
states the rule with that measurement, and notes that the diagnostic names the
wrong file: `'dep' does not define 'answer'` when `dep` defines it perfectly and
the mistake is one line in the *other* file.

### Also in this release

**`list`, `files` and `folders` take a plain string path** as well as a `{dir}`
reference, so the `d {dir}= p` line in front of a listing is no longer needed.

**`read_lines` was truncating a line at an interior NUL** while `read(f)` on the
same file returned every byte — two routes to one question disagreeing. Lines
are counted bytes now.

**`break` out of a named `for each` leaked its iterable**, 112 bytes per
occurrence. Found by reading the loop before adding a file to it.

---

## 0.9.0 — 2026-10-14

**Read this first.** Two things here change what a program gets, and one of them
is reachable from the network.

**A deeply nested JSON body could crash the interpreter on a small stack.** If
you run a gBASIC server in a container or on a hardened host — anywhere
`ulimit -s` is around 2 MB rather than the usual 8 — a single 20 KB request body
could kill it. Fixed, and the limit is now derived from the stack rather than
guessed. Nothing changes at the 8 MB default.

**Exactness now reaches past the operators.** `mod(9007199254740993, 2)`
answered `0`; `min`, `max`, `sum`, `median`, `abs`, `floor`, `ceil`, `round` and
`pow` all dropped a digit above 2^53; `sort` could not order two exact integers
at all; and `decode(encode(x))` lost the value. All fixed. Below 2^53 nothing
moves, so an ordinary program sees no difference.

**And this is a MINOR release rather than a patch for one reason**: `gtkui.mount`
takes a backend argument now. That is the only breaking change, it affects 8 call
sites in this repository and none outside it, and the rest of the release would
have qualified as a patch under the rule 0.6.1 set — *nothing is added, nothing
is removed, and no message changes*. A library was added and a signature moved,
so the label follows.

### `gtkui` works over any backend; GTK is one of them

The declarative reconciler no longer knows what a widget is. `stdlib/gtkui.bas`
reconciles a record tree and `stdlib/gtkui_gtk.bas` — new — is the GTK 4 backend.
A backend is a record of twelve function values, and **only `mount` changed
shape**:

```basic
load gtkui
load gtkui_gtk
h = gtkui.mount(gtkui_gtk.backend(), window, desc)   ' was gtkui.mount(window, desc)
```

`update`, `unmount`, `root` and `lookup` are untouched — the handle carries the
backend. Of the 58 `gtkui.*` call sites in the tree, 8 are `mount`.

**Why**, from `docs/gui_addressability_design.md` §0.3: a second backend is
foreseeable, and backend independence is the one thing the old shape could not
offer. **The container kinds are now the seam's vocabulary** — `box`, `single`,
`paned`, `leaf` — and which GTK types answer to each is the backend's business,
so the reconciler never sees a GTK type name.

**The reconciler also has no `load` of its own now, and that is the half that
makes this real rather than tidy.** `load` is a declaration and cannot be
conditional, so while `gtkui.bas` carried `load gi` it could not run at all
without GObject-Introspection, whatever backend you gave it — `tests/run_gtkui.sh`
skipped in full, including the tier that needs no widgets. That tier runs
unconditionally now, verified on a build made without GIR.

### A deeply nested JSON body could crash the interpreter on a small stack

**Read this if you deploy in a container or on a hardened host.** The JSON
parser's nesting limit was a flat 10 000 levels, chosen against an 8 MB stack.
A nesting limit is really a *stack* limit wearing a count — about 240 bytes per
level — so on a **2 MB** stack the deepest document that parses is around 8 500,
and a 9 999-deep one **segfaulted before the limit could refuse it**: exactly the
crash the limit exists to prevent.

It was reachable from the network. A request body is decoded as the request
record is built, for every request with a body, whether or not the handler ever
reads `req.json` — so a 20 KB `POST` of `[[[…]]]` killed a gBASIC server running
at `ulimit -s 2048`, and at the default `workers: 1` the listener did not come
back. Demonstrated, with an 8 MB control answering `200` to the same request.

The limit is now **derived from the stack**: `min(10 000, ulimit -s × 2)`. At the
8 MB default that is 10 000, so **nothing a program sees changes on an ordinary
machine**; below about 2.5 MB the limit drops instead of the process, and
`decode` raises and `try_decode` reports, as they were always meant to.

Two notes for the record. The same diagnosis was already in the tree — the
Windows build forces an 8 MB stack with a linker flag precisely because Windows
reserves 1 MB and this cap crashed there — and it was never re-asked for Linux,
where the stack belongs to the operator rather than the build. And the test that
guarded the cap could not see this: it fed 100 000 levels, ten times the cap, so
it could fail only if the cap were *removed*, never if the cap were *too high for
the machine*.

### Two silent-wrong-answer fixes from the friction ledger

**`has_builtin("warning")` answered `false` while `warning` ran.** A program that
checked before calling took its fallback path for a function the binary has. It
was the last of four names measured as denied-but-callable on the 0.7.0 archive;
the other three were fixed in 0.8.0 and this one needed a different route,
because `warning` is deliberately a *soft* name — a variable may shadow it and
`r.warning` must parse — so it is answered for without the parser learning it.

**`notation` lost 3 of a datetime's 6 precisions.** Writing a year-precision
value produced a document that **raised** when read back, and hour- and
minute-precision values came back **silently** at second precision — so a program
that stored an appointment to the minute read a different value, with no
diagnostic anywhere. All six round-trip now.

### Exactness reaches past the operators

`pow(2, 53) + 1` answers **9007199254740993**. It answered `9007199254740992`
in every release up to and including 0.8.0 — with exit 0 and no diagnostic — and
it is the first line of `docs/exact_number_design.md`, so the design's own
headline example was the thing still broken.

**Twelve answers change, and each one only above 2^53**, which is why this can
land in a patch release: below that limit an exact and an inexact integer are
indistinguishable in every rendering, so the only outputs that move are the ones
that were wrong.

| | before | now |
|---|---|---|
| `mod(9007199254740993, 2)` | `0` | `1` |
| `min`, `max`, `median`, `percentile`, `quantile` | a rounded view of the value | **the element you put in** |
| `sum` | collapsed past 2^53 | the fold of `+`, agreeing with it |
| `abs`, `floor`, `ceil`, `round`, `sign` | collapsed | the identity on an integer |
| `pow` with a non-negative integer exponent | double arithmetic | exact by repeated multiplication |
| `len`, `count`, `byte_count`, a found index, `epoch` | inexact | exact — they are integers by nature |
| `sort([9007199254740993, 9007199254740992])` | **unsorted** | sorted |
| `decode(encode(x))` | lost the value above 2^53 | is `x` |

`mod` is the sharp one: `0` is not lost precision but a **wrong answer**, the
exact odd value having become an even double before `mod` saw it — and a parity
test is the commonest thing anyone asks `mod`.

**`decode` was the third string-to-number door.** `number("…")` and `{number}`
became exact in 0.7.1, with the lesson written down that *a rule re-established
at two call sites is one a third site silently leaves out* — and `decode` was the
third site. So `encode` wrote every digit and `decode` read back a double: a
program could write a value to a file and not read it back. The sharpest evidence
that this was a defect is that `stdlib/notation.bas` — pure gBASIC, parsing its
numbers with `number("…")` — round-tripped the same value correctly the whole
time. A JSON HTTP body reads exactly too, which is a separate parser branch.

**`serialize` still does not carry exactness** and that is the one open
increment: "exact binary round-trip" means every *type* survives, not every
*digit*, and closing it needs a `SER_VERSION` bump.

`sort` is the one nothing had filed. Its comparator compared doubles, so two
exact integers that round to the same double **tied** and a stable sort left them
as it found them — while `a > b` on the same pair answered correctly. Two routes
to one question disagreeing; there is one comparison now and both go through it.

**What stays inexact, by the rule rather than by omission:** anything that
divides — `/`, `mean`, an even `median`, an interpolated `percentile` — and the
roots and logarithms. The rule in one sentence: *a function that picks a value
preserves exactness; one that calculates is exact when both operands are exact
and the answer is an integer the runtime holds; an inexact operand never yields
an exact answer.*

Overflow still degrades rather than refusing, with warning **2112**, now also
from `sum`, `pow` and `abs` (of int64's minimum, which has no exact magnitude).
`on warning stop` turns any of them into a failure.

**One new diagnostic on a previously silent path**, measured and recorded because
it is the only way this reaches a program working below 2^53: arithmetic on a
*decoded* huge integer can now warn where it used to be silent —
`decode("9000000000000000000") * 2` prints `1.8e+19` either way, and now says
that the answer went approximate. The value does not change; the silence does.
It is the same warning the equivalent literal has produced since 0.6.0, so what
changed is that the two spellings agree.

---

## 0.8.0 — 2026-10-12

**Read this first.** This release is mostly about the **downloads** rather than
the language, and the headline is that they carry far more than they did.
`0.7.0`'s archives shipped a standard library the binary beside them could not
run: of 65 libraries, **13 could not be `load`ed on `-full` and 21 on lean**.
Both numbers are now **6 and 14**, and `xlsx`, `xml`, `sqlite`, compression and
password hashing are in **both** archives.

**Three things change answers a program was already getting**, and all three
were wrong before:

- **`has_builtin` now answers for the build it is in.** On the published `0.7.0`
  artifacts it affirmed `sha256`, `password_hash` and `compress` on builds that
  cannot run any of them — so a program that checked first and then called
  crashed on the branch it had checked for. Twenty names move with the build now.
  It also *denied* three it could run (`pbkdf2_sha256`, `pbkdf2_sha512`,
  `scrypt`), which were never in the registry at all.
- **`number("…")` and `{number}` are exact on decimal integer text.**
  `number("9007199254740992") + 1` answered `…992`; it answers `…993`.
  **Below 2^53 nothing observable changes** — exact and inexact integers render
  identically — so the only outputs that move are ones that were wrong.
- **`ldap` tells a TLS failure from an outage by asking the network**, not by
  reading libldap's diagnostic text. That text belongs to whichever TLS library
  the distribution built OpenLDAP against, so the module's central claim was true
  on a developer's machine and false on Ubuntu 24.04's GnuTLS build.

**One diagnostic changed its text**, and it is the one to re-capture if you quote
messages verbatim: on a build without zlib, `compress` said
**`unknown function: compress`** and now says
**`compression requires zlib; rebuild with it installed`**. `zlib` was the one
optional builtin family whose *name test* sat inside its `#if`, so the function
vanished from the dispatch rather than refusing. `tools/since-release.sh` reports
no changed diagnostics for this release, correctly — it sees only messages a
golden pins, and no golden can pin a message that needs a zlib-less build to
appear.

**Why this is `0.8.0` and not a patch.** `0.6.1` set the standard for a patch
here — *"nothing is added, nothing is removed, and no message changes"* — and
this release adds a standard library, adds three builtins to the registry, adds
four capabilities to both downloads, and changes a message.

### Added

- **`rules` — typed business rules as data** (`stdlib/rules.bas`,
  `docs/gbasic-rules-library-proposal.md`). First increment, built as a vertical
  slice rather than a layer: the record schemas and the stack-versus-condensed
  agreement property, which the proposal sequenced first and fifth, are both
  here, because a schema chosen before a real rule has been encoded through it is
  a guess. Not built, and said so: the textual authoring layer, live variable
  bindings, persistence, and the controlled-English templates.
- **`xlsx`, `xml` and compression in both downloads.** libxml2 and zlib are
  linked **statically** from a pinned, checksum-verified source tarball, so
  `DT_NEEDED` stays `libc`/`libm` on the lean tier and `libz.so.1` *left* the
  full tier's link set. The exclusion had been reasoned from *dynamic* linking —
  libxml2's soname is `.so.2` across most of the range and `.so.16` from 2.14 —
  and never re-asked for the static case.
- **`sqlite` in both downloads**, from the pinned 3.54.0 amalgamation, verified
  against the SHA3-256 sqlite.org publishes. It *removes* a `DT_NEEDED` entry, so
  the full tier links **two fewer** shared libraries than `0.7.0` while gaining
  xml and xlsx. Compile options are matched against the distribution build being
  replaced rather than chosen, because the module hands a program arbitrary SQL;
  FTS5, R-Tree, maths and JSON all work. Takes `dbframe` and `screener` onto the
  lean tier.
- **`password_hash`, `password_verify` and `password_hash_cost` in both
  downloads**, from the vendored yescrypt (`third_party/yescrypt`, BSD-2) that
  the Windows build already used. They were in *neither* `0.7.0` archive, for a
  reason that was never about password hashing: libxcrypt's soname is `.so.1` on
  the Debian family and `.so.2` on the RHEL family. **One behavioural
  difference**: the vendored backend reads `$y$` and `$7$` and **refuses the
  legacy `crypt(3)` schemes by name** rather than answering `false`, so migrating
  an existing `$6$`/`$2b$`/`$1$` user table means re-hashing on next login. A
  `false` there would say the *password* was wrong and lock a real user out
  silently.
- **`share/doc/gbasic/THIRD-PARTY-NOTICES.txt` in both downloads.** Static
  linking makes a download a redistribution of libxml2 (MIT) and yescrypt
  (BSD-2), both of which require their notice to travel with the binary. The
  release build generates it from the sources it compiled and refuses to publish
  an archive missing one.

### Changed

- The lean tarball is **2.1 MB** where `0.7.0`'s was 828 KB, and the full tarball
  likewise 2.1 MB. That is the price of the four capabilities above; the glibc
  floor is unchanged at 2.34, under the 2.35 the tier promises.
- `docs/exact_number_design.md` closes its open question on `BIGINT` columns as
  **no**: they stay text. Nothing is lost converting one now, but identifiers are
  not numbers, `type()` stability matters, and measured, returning a number would
  flip `row.id = "9007199254740993"` from true to **false**.

### Fixed

- **`has_builtin` lied on published artifacts** — see *Read this first*.
- **`number("…")` was not a source of exactness** although the design named it as
  the remedy for an exponent literal — see *Read this first*.
- **`ldap`'s `tls_failed`** — see *Read this first*.
- **The reserved-word list in `docs/reference.md` was wrong in both
  directions**, reported by the books session: it listed `end` and `next` as
  words that cannot be names and then said they can.
- **CI was green on two things it was not checking**: a readiness guard that
  waited for half of what it claimed, and a "lean build" that was not lean.
  `run_ldap.sh`'s skip probe had never once fired — under `pipefail` a build
  refusal makes `gbasic` exit 1, so the condition could not become true, and on a
  build without libldap the suite reported 10 failures against a correct build.
  The same shape was then found in `run_web_tls.sh`.

### Documentation

- `docs/dependency_linking_design.md` is new: how a download reaches its optional
  libraries, with the measurements. It also corrects
  `docs/windows_port_plan.md` §4, which called static linking *"the strongest
  single argument for a Windows build existing"* — the premise was sound and the
  conclusion did not follow, nothing about static linking being Windows-specific.
- **README claimed macOS and Windows were untested** in the same release that
  ships a signed Windows installer. macOS is still not supported, and the
  exploration found **three** blockers rather than the one that was reported —
  the gate cannot complete there, because macOS has no `SOCK_SEQPACKET` on
  `AF_UNIX` and the `SOCK_DGRAM` fallback has no end-of-file, so an actor whose
  peer exits blocks its reader.
- `tests/run_exact.sh` had no entry in `CLAUDE.md` or `AGENTS.md`. The gate ran
  it by glob discovery, as designed; the list a contributor reads to learn what
  exists had nothing on core numeric exactness.

### Still open, and named rather than implied

`pow`, `mod` and the counting builtins are not yet exact, so the exact-number
design's own headline example, `pow(2, 53) + 1`, is **not** fixed — and
`mod(9007199254740993, 2)` answers `0`, which is a wrong answer rather than lost
precision. `serialize` and the actor wire do not carry exactness. `libcurl` and
`libcrypto` are still dynamic, so the two download tiers still exist; GUI needs a
distribution package rather than a tarball, and that is the answer rather than a
gap.

---

## 0.7.0 — 2026-10-09

**Read this first.** Two things in this release reach past new features.

**gBASIC runs on Windows.** This is the first tag containing the port — 0.6.0 was
deliberately tagged before it landed so the release and the platform could be
told apart, and 0.6.1 is a patch on 0.6.0 that does not contain it either. There
is a signed installer.

**And one fix changes answers a correct program was already getting**: the
difference of two datetimes consulted the machine's timezone. If anything you
have written quotes a day count, an age or a deadline, re-check it — details
under *Fixed*, and the short version is that a program run outside UTC could be
a day out, which in one of our own libraries put a loan in the wrong
delinquency bucket.

### The Windows port

- **`gbasic.exe`**, built statically against Schannel and libcrypto, with ODBC,
  sqlite, xml and xlsx; no LGPL code in the binary, and third-party notices
  generated from what the linker actually used.
- **Actors over `AF_UNIX` streams** with a length prefix, handles as paths.
- **`password_hash` over a vendored yescrypt**, since libxcrypt is not available.
- **A signed MSIX** with winget manifests, release signing via Azure Artifact
  Signing.
- **A VS Code extension**: a grammar generated from the lexer and held to it by a
  suite, and live errors from `gbasic-lsp`.
- **Three suites** (165 → 168): `run_windows_suite` (which runs
  `tests/windows/*.bas` on **every** platform — and that is how the
  `process.wait` defect below was found, on the platform it was not written for),
  `run_capabilities` and `run_editor_grammar`, plus `run_vscode_extension`, which
  skips until `npm ci` has been run.

**Known, and needing a Windows machine to verify:** the `_WIN32` branch of
`process_wait_until` does `Sleep(slice); elapsed_ms += slice` and so skips the
clock-based accounting 0.6.1 added. `Sleep` really does sleep, so the error is in
the generous direction rather than the early one, but the pump's own time is
uncounted and the two platforms account differently.

### Fixed — and the first one CHANGES ANSWERS

**The difference of two datetimes consulted the machine's timezone, and must
not have.** A gBASIC `datetime` is CIVIL and carries no zone — which is why
`epoch(dt, zone)` exists and takes one — but `datetime - datetime` went through
`mktime` with `tm_isdst = -1`, local time, so an interval spanning a daylight
saving transition came out an hour short or long **depending on where the
program ran**:

```
dates.between({date}"2026-02-01", {date}"2026-04-02", "days")
  America/New_York: 59.958333        UTC: 60
```

This was a **wrong answer in a finance library, not a rounding curiosity**:
`stdlib/credit.bas`'s delinquency ladder tests `days >= 60`, so in a US timezone
a loan sixty days past due was bucketed `dpd_30` — one grade too healthy,
silently, and differently in different offices. `examples/credit_cookbook/02_delinquency.out`
moves for exactly that reason, and the new answer is the right one.

**Anything quoting a day count, an age or a deadline has to re-check it**, and a
passage that was written on a machine in UTC was already correct. The arithmetic
is `timegm`-based now, which also fixes a second defect for free: `gb_mktime`
refuses every instant before 1970 on Windows, so subtracting two 1950s dates
raised there and answered here. `epoch()` the builtin is **untouched** — that one
means "this civil time, in the zone you name", which is genuinely
zone-dependent. Only the civil *difference* moved.

New: `tests/run_dates.sh`, which runs the same assertions under six timezones
and requires identical answers, plus `tests/dates/civil_difference_test.bas`.

**Three test-harness defects, each of which made a green line mean nothing.**
None changes the interpreter; all three are recorded because the shape recurs:

- **`run_ldap`'s skip probe could never fire.** Written as
  `if ./gbasic probe.bas 2>&1 | grep -q "not available in this build"`, and
  under that suite's own `pipefail` a build refusal makes `gbasic` exit 1 — so
  the pipeline reported failure **even when `grep` matched**. Measured on a
  build made without libldap: the skip did not fire and 10 of 11 checks FAILED,
  a red gate describing a correct build. Sweeping for the shape afterwards found
  it a **second** time, in `run_web_tls`'s libssl skip, where the probe fixture
  raises by design — so the outer test was always true and the inner always
  false, and a build without libssl *failed* instead of skipping. Both ask
  `tests/build_has.sh` now, which captures into a variable.
- **`run_sort_records` invoked `run_nlq`**, so a suite about `sort` went red over
  ODBC. It asserts `nlq._by_score`'s ordering directly.
- **`run_discovery`, `run_estate` and two tiers of `run_nlq` cannot run without
  ODBC in the build**, because `stdlib/discovery.bas` opens with `load odbc` and
  `load` is a declaration that cannot be conditional. They skip now, naming what
  did not run; `run_nlq` is gated per tier, since eleven of its thirteen read a
  committed catalog and need nothing. **Removing that shrink needs `load` to stop
  raising for a module compiled out, which is a language-visible decision and is
  not taken here.**

**CI's "all optional modules" job had never installed unixODBC or libldap**, so
the one job whose name promises every module had two of them off — which is why
none of the above showed up as a skip. It installs both now (and the SQLite3 ODBC
driver, so the hermetic ODBC tiers stop skipping), tries the LDAP package under
both names since 24.04 and newer disagree, and **asserts** every module is really
in the built binary rather than only printing what `pkg-config` found.

---

## 0.6.1 — 2026-10-08

**Read this first.** A patch release, and it is **one fix**: nothing is added,
nothing is removed, and no message changes. If you call `process.wait` with a
timeout, read on; otherwise 0.6.1 is 0.6.0.

**It deliberately does NOT contain the Windows port**, which is on `master` and
belongs to its own release. 0.6.0 was tagged before the port landed so the two
could be told apart, and bundling a platform into a patch number would undo that.

### Fixed

- **`process.wait(handle, timeout)` returned early on a child that was still
  producing output.** The wait loop polled with a 20 ms tick and then charged the
  full tick against the budget however long `poll` had actually blocked — and
  `poll` returns immediately when a pipe has data, so a child writing
  continuously cost microseconds of real time and 20 ms of budget per iteration.
  A **sixty-second** timeout therefore expired in a few milliseconds. Measured: a
  child writing 2 MB to each of stdout and stderr came back in 0.02 s with
  568,000 bytes of 2,000,000 and `running: true` — and because `running: true` is
  this call's own contract for "the wait expired", the caller saw a plausible
  timeout and partial output, with the unread bytes gone from its side of the
  pipe. The loop measures the clock now. The **untimed** form was always correct,
  which is why nothing here caught it: the only Linux fixture that waits on a
  child uses that form, and nothing on this platform waited *with* a timeout on a
  busy child. Found by the Windows port's own cross-platform fixture; present
  since `process.wait` was written.

---

## 0.6.0 — 2026-10-07

**Read this first.** This release is about **working with data in bulk**, and it
is the first since 0.3.0 that **changes answers rather than only messages**. Six
things break or move; everything else adds. If you quote a diagnostic or pin a
golden, the last section lists what to re-capture.

### What breaks or moves

1. **`mode` answers a LIST.** It used to return one value chosen by **source
   order**, which meant `mode([1,1,2,2])` was `1` and `mode([2,2,1,1])` was `2` —
   the same multiset, two answers. Worse, on continuous data (money, measurements,
   any real price list) every value is unique, so it returned the **first element**
   and always looked like an answer. Now: every tied value as a list, `unknown`
   when nothing repeats, and text accepted. `first(mode(x))` if you want one.
2. **An absence sorts LAST.** `sort([3, unknown, 1])` was `[unknown, 1, 3]` and is
   now `[1, 3, unknown]`. There is no universal convention — `ORDER BY x ASC` puts
   NULLs last in PostgreSQL and Oracle and first in MySQL and SQLite — so gBASIC
   had to choose, and `frame.sort_by` had already chosen last. The two absences now
   compare **equal**, so a stable sort keeps the order they arrived in rather than
   giving them an invented one.
3. **An aggregate over a list with holes answers instead of refusing**, and warns
   (**2111**). `sum([10, unknown, 7])` was a runtime error and is now `17`. A
   program that used `on error` to *detect* holes will no longer see one; use
   `count(present(x)) != count(x)`.
4. **`excluding` and `intersecting` are reserved words.** A variable, parameter or
   function of either name is now a parse error. Record **fields** are unaffected —
   `r.excluding` and `{ excluding: 1 }` still work.
5. **A large integer prints its own digits.** `9007199254740992 + 1` answered
   `9007199254740992` and now answers and prints `9007199254740993`. A golden
   showing an integer above 2^53 moves — to the correct value.
6. **A queued watcher body acts for whoever made the write.** A body that ran
   *deferred* read `principal()` out of whatever scope was in force when the queue
   drained, so an audit line could attribute one person's write to another, in
   silence. It now reports the writer.

### Working with data in bulk

- **Projection: `rows.amount`** is the array of that field from every element.
  Measured first: of 813 `for each` loops in this tree, 22 are a sum over the loop
  variable and **every one** of them sums a *field* — so `sum`, `mean`, `count`,
  `min` and `max` already existed and simply could not be pointed at data. A
  missing field is `unknown` for that element and the element is **kept**, so a
  projection is always the same length as the array. A projection is a **value,
  not a place**: the five mutating builtins refuse it by name.
- **The aggregates reach `money`.** `sum`, `mean`, `min`, `max` and `sort` all
  refused a money array, which in a release about business data would have been a
  capability that misses invoices. Mixed currencies are refused in the same words
  `+` uses.
- **`min`/`max` order anything `sort` orders** — text, dates, money and durations,
  not just numbers. What has an order is taken from the `<` **operator** rather
  than decided separately, so the two cannot disagree.
- **`sort(rows, { by: … })`** sorts records: one field, several fields in order, and
  `descending` as either a boolean or **a list of the field names that descend** —
  because "score descending, id ascending" is a real report and a boolean cannot
  say it. **Stable**, which is a portability requirement: `qsort` is not, and its
  tie order differs between libcs. There is no comparator-function form, by
  decision.
- **`a excluding b` / `a intersecting b`** — set difference and intersection as
  infix word operators, which cost **zero** grammar conflicts (measured; that is
  what chose them over a function form). Filters over the left side, so its order
  and duplicates survive.
- **`last(a)`** and **`slice(a, at [, count])`**, the latter with `byte_slice`'s
  own 0-based conventions, clamped past the end.
- **`present(a)`** — the list without its absences. It gives SQL's `COUNT(col)` a
  spelling (`count(present(x))`) and is the 2111 warning's opt-out, needing no
  special case to be one.
- **`unique` takes records and arrays.** It had required *orderability* in order to
  decide *equality*, which are two different questions.

### Exact integers

`number` is still the only numeric kind; **exactness is a property of a number**
(Scheme's model, Lua 5.3's), so `type()` still answers `number` and there is no
promotion matrix. A decimal or hex integer literal that fits a 64-bit integer is
exact, and `+`, `-`, `*` and unary minus of two exact operands stay exact.
Comparison is **mathematical**: `9007199254740993 = 9007199254740992.0` is
`false`. Overflow **degrades** with warning **2112** rather than refusing, because
nothing that ran should stop running.

Inexact by decision, each stated rather than omitted: a fraction, an **exponent**
literal (`1e16` — the notation says *approximately this magnitude*), any **mixed**
expression, **division**, and `pow`/`mod`, which are a later increment — so
`pow(2, 53) + 1` is **not** yet exact.

What prompted it was internal: `BIGINT` and `DECIMAL` columns come back from
`odbc` and `pg` as **strings** precisely so their digits survive, so gBASIC
refused to lose precision crossing a driver and lost it in its own arithmetic.

### Callbacks that carry state

- **`bound(fn, context)`** — a function value carrying one named value, copied at
  bind time and passed as the **last** argument. Not a closure: no environment, no
  reference cycles, `encode` totality untouched.
- **A GTK signal handler and a gi event-source callback carry it.** `gi.connect`,
  `gi.timeout`, `gi.idle`, `gi.watch_fd` and `gi.watch_mailbox` used to refuse a
  bound function rather than drop its context silently. The context belongs to the
  **connection**, so one object can carry two handlers of one function differing
  only in what they were bound with. `webserver.on_request` still refuses one.
- **`key(a, b, …)`** — one string that cannot collide, for a composite record key.
  It exists because concatenation with a separator is wrong two ways nothing
  reports, and one of those was a **live defect**: in `insight`, the cells
  `("North|East", "A")` and `("North", "East|A")` produced the identical key, so a
  decomposition over eight distinct cells reported seven — corrupting both the
  statistic and the search width it was judged against.

### Diagnostics

- **A traceback beneath the error**, naming each frame with its file and the
  library that owns it. The rule is what it does *not* show: a library frame is
  suppressed when the error is already reported inside that library.
- **Every warning reaches `--json-diagnostics` as JSON.** Pre-existing for all
  eleven warning codes: a program that warned put a **non-JSON line into a JSON
  stream**, which is the stream gBASIC Studio consumes. The text form is
  unchanged.
- **New warnings:** `2111` (an aggregate skipped absent values, or found every
  value absent) and `2112` (exact arithmetic left the range held exactly).
- **Messages name their subject** in several places: `sum expects a numeric array`
  now says *which element*, and a value's kind reads as `an array` / `money`
  rather than `a array` / `a money`.

### Also

- `frame.sort_by` and `frame.dedupe` are built on core `sort` and `unique`;
  `sort_by` **no longer raises** on a column holding `nothing`, which a frame from
  JSON, a database or `read_csv` legitimately has. `fundamentals` and `nlq` lost
  their hand-written sorts; `discovery`, `nlq` and `stats` lost seven loops.
- `valid_date_parts` removed — zero callers.
- **Seven suites added** (158 → 165): `run_key`, `run_bound`, `run_projection`,
  `run_sort_records`, `run_set_ops`, `run_absence`, `run_exact` — and a third
  valgrind policy, `vg_run_leaks_only`, for a program that pumps a GLib main loop,
  because neither `run_gi` nor `run_datagrid` had a valgrind tier at all.

### If you quote a diagnostic or pin a golden

Re-capture these: `tests/negative_this_outside_method.err`,
`tests/negative_this_read_only.err` and `tests/negative_watch_named_scope.err`
each gained a traceback frame. These goldens moved for behaviour:
`examples/array_sort_test.out` (absence order), `examples/parse_test.out`
(`mode`), `tests/error_model/trace.out` (the traceback).

---

## 0.5.1 — 2026-10-04

**Read this first.** A patch release, and every change is a **diagnostic** — no
behaviour moves, nothing that ran stops running. Three messages a reader
arriving from QBasic meets first now name what to write instead, and two of them
had been giving advice that could not help.

**Three diagnostics a reader arriving from QBasic meets first:**

- **`<>` says what to write instead.** It is not-equal in QBasic and VB, so it
  is not a typo — it is what the reader learned — and it lexed as `<` then `>`
  and reported `syntax error, unexpected OP_GT`, naming the **second half** of
  the operator and never mentioning `!=`. Now:
  `'<>' is not an operator; not-equal is != -- a != b`.
- **`let` and `rem` are refused by name**, and the old messages were worse than
  terse — they **misdirected**. Both parse as the beginning of a *call*, so
  bison reported `expecting LPAREN`, telling a beginner to add a parenthesis,
  which is the one change that cannot help. Now `` `let` is not a gBASIC
  statement; assign directly (x = 1) `` and `` `rem` is not a gBASIC comment; a
  comment starts with ' and runs to the end of the line ``.
- **Neither word is reserved**, and must not be: `let` stays a legal name for
  your own function, which is the rule `sub` already set. The source is asked
  on the error path instead, read-only and after the parse is over — and `(` is
  the discriminator, so a syntax error *inside* a call you really wrote keeps
  bison's own sentence.

`dim`, `MOD` and `&` already named a remedy and these three did not, which is
what made it an inconsistency rather than a policy — the same shape as nine
module dispatchers each holding their own copy of one format. **Reported by the
book session as an aside** while revising the chapter that had complained the
`^`/`%` refusals "name neither the character you typed nor the thing to type
instead": 0.5.0 names both, so the complaint was deleted, and writing the
replacement surfaced that `<>` had no sentence. Sweeping the rest of what a
QBasic reader types found the other two. `docs/ai/UNLEARN.md` had all three
right all along, so the page was correct and only the binary was unhelpful.

---

## 0.5.0 — 2026-10-03

**Read this first.** One change **refuses input that used to be accepted and
was silently wrong** — a date that does not exist — and two more refuse things
that were being quietly *ignored*. One changes a result (`chars`). **Diagnostics
say something different in four families**: the twelve reworded ones (one
sentence, the **nine** module dispatchers that each held their own copy of it,
and the two actor frame-limit messages), plus every refusal of an impossible
date, which now names the calendar rule instead of claiming the text is not
ISO-like — so anything quoting a message verbatim has to re-capture it. The
language additions are a **date layout notation** used for both rendering and
parsing, **modifier chaining** with `;`, and **every modifier shape working
inline**.

**It fixes a date that did not exist:**

- **A day is checked against its month.** `valid_date_parts` validated the day
  as `1..31` from the day the type was written, so **`{date}"2026-02-30"` was
  accepted** — and `+ 1 day` then answered `2026-03-03`, because the epoch
  conversion normalises 30 February to 2 March. A date that does not exist
  silently became a *different real date two days later*, with nothing raised,
  in the type whose job is business arithmetic. It reached `{date}`,
  `{datetime}` and every ISO parse. Found while building the layout reader,
  which needed the predicate to be true. The leap rule is now complete: 2024 and
  2000 are leap years, **1900 is not**. Nothing in the tree depended on the old
  permissiveness.

  **And the refusal names the calendar rule it broke**, which the first cut of
  this did not — it shipped with the message that was already at the raise site,
  so `{date}"2026-02-30"` answered *expects an ISO-like date string*. That is
  **false**: being ISO-like is the one thing about `2026-02-30` that is not
  wrong, and it was the identical sentence a string that genuinely is not a date
  got, so the author was sent to inspect a shape with nothing wrong with it.
  Each rule now has its own sentence, because each has a different remedy:

  ```
  `2026-02-30`  is not a real date -- February 2026 has 28 days
  `1900-02-29`  is not a real date -- 1900 was not a leap year, so February 1900 has 28 days
  `2026-13-01`  is not a real date -- a month is 1 to 12, not 13
  `25:00:00`    is not a real time -- an hour is 0 to 23, not 25
  ```

  The leap case gets a sentence of its own because *February 1900 has 28 days*
  invites the reply "no it does not" from anyone who knows the four-year rule
  and not the hundred-year one — and the 29th of a non-leap February is the
  commonest impossible date in real data. **A string that is genuinely not a
  date still gets the old generic message**, which is the control: *name the
  cause* is otherwise satisfied by blaming the calendar for everything that will
  not parse. The layout paths are included — `Sunday, 7 March 2026` reports
  *7 March 2026 was a Saturday, not a Sunday* rather than claiming the text does
  not fit a layout it fits exactly — and with several layouts declared the
  reading is named, since *a month is 1 to 12, not 30* reads like nonsense to an
  author who never wrote a month 30. `notation` inherits all of it with no
  change of its own, the fix being at the modifier rather than at each caller.

**It changes a result:**

- **`chars(f)` counts CODEPOINTS, not bytes.** It shared a branch with `bytes`
  under a `TODO` in the source, so the two verbs returned the identical number
  on every file — right for ASCII and wrong for everything else. A 12-character
  file holding one accented letter reported 13 and now reports 12. `chars(f)`
  now agrees with `len(read(f))`, which was correct all along. **A program that
  compensated for the old number will now be off**; one that trusted the name
  is now right.

- **`fundamentals` no longer builds a grouping key out of an absence.** EDGAR
  omits the fiscal period on some facts — measured 59 of 4,096 rows in
  `fundamentals_derived_test` — and `fp` reached the composite keys at `_dedup`
  and `_pk` through string concatenation, so a period key read
  `2023-12-31|nothing`. It grouped correctly *by accident*, every absent `fp`
  rendering the same way, and **no golden moved**, which is what says the
  grouping was already right and only its basis was unstated. `fp` is now
  defaulted to `""` the way the neighbouring `start` already was, so a row with
  no fiscal period reports **`""` where it used to report `unknown`** — the one
  visible consequence, and it is in the direction the field was already being
  used. Found by instrumenting `+` to count absence coercions tree-wide.

**It accepts input it used to refuse:**

- **A `datetime` reads ISO 8601's `T` separator and zone designator.**
  `2026-03-07T14:05:09Z` is what a web API hands you and it was refused. `Z`,
  `+HH:MM`, `+HHMM` and `+HH` are accepted with their `-` forms. **An offset is
  honoured by converting to UTC**, because the type is civil and carries no zone
  while the text denotes an instant — so `+02:00` moves the digits back two
  hours and `Z` is a no-op. A zone with no time, an impossible offset and a bare
  sign are refused, and a bare date is untouched (`2026-03-07` ends in `-07`).

**It adds language:**

- **A date layout, written the way it reads**: `{string "YYYY-MM-DD hh:mm:ss"}d`
  rather than `%Y-%m-%d %H:%M:%S`. Until now there was **no** output formatting
  at all — `string(dt)` gave ISO and everything else was built by hand from the
  dot fields. It is an **argument to `{string}`**, not a new verb, because every
  modifier is named for what it produces and `{string}` already turned a value
  into text.

  **Date parts are uppercase, time parts lowercase**, which resolves the
  collision every other scheme fumbles — `MM` is the month, `mm` is the minutes.
  **One or two letters is a number, three a short name, four a long name**, the
  same for `M` and `D`: `MMM` is Mar, `MMMM` March, `DDD` Sat, `DDDD` Saturday.
  The **12-hour clock is implicit** — `hh` is 24-hour unless the layout carries
  `am` or `pm`, and the case you write is the case you get.

  **A letter run that is not a token is refused by name**, so prose goes outside
  the layout. That is what makes the notation safe rather than merely short: if
  prose passed through, `"Business hours: hh:mm"` would render the `ss` in
  *Business* as seconds — measured, 4,536 of 104,334 English words contain `ss`,
  about one in twenty-three. A list of layouts is also refused, since there is
  no second way to render one value.

- **A modifier clause chains with `;`**, applied left to right:
  `clean {trimmed; upper}= raw`. The comma could not be used — it is already the
  argument separator (`{between "a", "b"}`) and arity cannot disambiguate it. A
  `;` inside an argument is content, not a separator.
- **Every modifier shape now works inline**, not just a one-word name: an
  argument (`{split ","}line`), a multi-word name (`{end of month}invoice`) and
  a chain (`{trimmed; upper}raw`) are all expressions now, where the first two
  were parse errors and the assignment clause was their only spelling. The
  clause form is **not** redundant and the division of labour is unchanged —
  *clause when the value is being stored, inline when it is being used* —
  because the two apply to different things: the clause takes the **whole**
  right-hand side while inline binds like unary minus, so
  `b {number}= "10" + "5"` is the **number** 105 and
  `h = {number}"10" + "5"` is the **string** `"105"`. A compound assignment
  (`n {number}+= "5"`) has no inline spelling at all.
- **`{date "DD/MM/YYYY"}` reads text through the same layout notation**, and
  takes a **list** when one shape is not enough:
  `{date "YYYY-MM-DD", "DD/MM/YYYY", "D MMM YYYY"}cell`. `{date}`, `{datetime}`
  and `{time}` all take layouts; with no argument they stay ISO-only.

  **The order is the declaration**, which is what makes first-match-wins honest
  rather than a race — `03/07/2026` is 7 March or 3 July depending on the
  report, and the order says which. **A layout matches only if it also yields a
  valid date**, so a list disambiguates itself where the data allows:
  `03/15/2026` skips a `DD/MM` candidate rather than inventing month 15. **A day
  name is checked**, so `"Sunday, 7 March 2026"` is refused — that day is a
  Saturday. A two-digit year takes the POSIX pivot (`00`–`68` this century).
  When nothing fits, the message names the text and every layout tried.
- **Any modifier now works as a comparison lens**, alone or chained:
  `if name {trimmed; caseless}= typed then`. A comparison lens is a
  *normalisation of both operands*, so this replaces
  `trim(lower(a)) = trim(lower(b))`. Previously `caseless` was the only
  comparison lens and `a {trimmed}= b` was refused outright. A lens that
  *answers* the comparison (`caseless`, or one declared `for compare`) must be
  the last stage. **A stage must be a pure function of its input**, because it
  is applied to each operand separately — a stage that answers differently each
  call makes **equal values compare unequal**, and nothing can detect it.
  **A lens is not free**: a comparison runs each stage once per operand, so a
  three-stage chain is **six** invocations of your code where the assignment
  form is three. The order is **stage-major** (`A(left) A(right) B(left)
  B(right)`), chosen so the two calls to one stage are adjacent — a stage that
  reads a clock or a counter sees both operands as nearly together as possible.
  It is unobservable from a correct program, which is why it is pinned.
- **A modifier name may no longer contain `;`.** Measured: nothing in `stdlib`,
  `examples` or `tests` declared one, so the affected set is believed empty.
- **`{ … }` in expression position is read as a modifier when it cannot be a
  record.** The lexer decides on one token past the leading identifier: a record
  always has `:`, `=` or `(` there and a modifier never does, and an inline
  modifier may not span a newline. Every record literal shape is unaffected —
  asserted both directions in `tests/run_inline_modifier.sh`, which derives the
  follow-set from `record_field_list` in `src/parser.y` rather than carrying its
  own copy, so a new record form fails the check instead of being silently
  reclassified.

**Diagnostics that say something different** — anything quoting one verbatim has
to re-capture it:

- **`undefined function: NAME`** replaces `invalid function call: NAME` for a
  name nothing defines, and names `has_builtin` as the way to ask first. It says
  *in scope at this call* rather than "nothing defines that name", because in
  script mode a function declared below its call is not yet registered and the
  blunter sentence would be false there. The three *hinted* variants (a name a
  loaded library defines, an ambiguous one, a replaced alias) are unchanged.
- **The same for all nine module dispatchers** — `webclient`, `http`, `timer`,
  `webserver`, `sqlite`, `odbc`, `pg`, `gi`, `money`: `undefined function:
  odbc.vacuum -- the 'odbc' module does not define 'vacuum'`. Only
  `negative_odbc_unknown_verb.err` pins one of these, so `since-release.sh`
  reports one change where there are nine.
- **The actor frame limit names both numbers**: `send: message is 200037 bytes
  and one frame on this channel holds at most 106496`. The ceiling comes from
  `SO_SNDBUF` and is a property of the machine, so there was no constant to look
  up. `spawn` gets the same pair.
- **A chain names the stage nobody recognised**: `assign modifier not found:
  nosuch (stage 2 of this clause)`. A one-stage clause is unchanged.

**It refuses things it used to accept quietly:**

- **An unrecognised `dates` spec field.** `{ weekdayz: [...] }` was ignored,
  which made it the *empty spec* that every day satisfies — so `select` answered
  tomorrow and `matches` answered true for everything. Refused by name, in all
  three verbs and recursively into `when:`. `dates.calendar` gets the same rule
  over its own four fields.
- **`notation.to_text` on a live value.** A function value was written as
  `"<function greet>"` and read back as that *string*, raising nothing at either
  end, so a record holding a callback came back with a string where the function
  was.

**New diagnostic:**

- **Warning `2110`** — a `receive()` with no timeout, in a watcher body that
  fired at *registration*, when every actor the program spawned has exited.
  Nothing remains to send, the event loop has not started, and the program stops
  with no diagnostic at all. It is a warning rather than a raise because a
  handle can travel over `SCM_RIGHTS`, so a grandchild could still hold one.

**Faster, with no visible change:**

- **`bytes(f)` is answered by `stat`** on a regular file instead of reading it.
  A 500 MB file went from allocating half a gigabyte to 0.00s at 13 MB RSS. A
  FIFO or anything in `/proc` keeps the read path and the answer it already
  gave.

**Decisions recorded, with no behaviour change:**

- **A `constructor` does not re-fire at nested levels.** Policies recurse,
  constructors do not: a policy is a datum, a constructor is arbitrary code with
  side effects that has already run once at literal-evaluation time.
  `motor (copy): new engine` and `motor (copy): engine` derive *identically*.
- **No warning for coercing an absence into a string.** `"Total owed: " + owed`
  gives `Total owed: nothing`, which is real and reaches an invoice — but
  measured across every program in the tree the coercion happens at ten places
  and **eight are the idiom for showing that something is absent**. Use
  `default(owed, "n/a")`; the reference now says so beside it.

**For anyone quoting the reference** — four corrections, each verified against
the binary before the page was edited:

- **`mid(s, i, 1)` is not O(i), and a per-character scan is not quadratic.**
  PLAT-STRIDX removed both costs and the page was never updated, so it went on
  telling readers to avoid what had become fast — and a reader who believes
  `mid` is O(i) rewrites a linear loop into something worse. Measured: `mid` is
  **flat** in the index (ratio 1.09 across a 4x string where O(i) would be ~4)
  and a scan is **linear** (0.058 / 0.114 / 0.229 / 0.461 across 2x steps). The
  quoted timings were never in dispute and are kept; it is the *reason* that was
  wrong, and the likeliest real cause — accumulating with `+` inside the scan —
  is separately measured and genuinely quadratic, so the page points there now.
  The advice itself is unchanged.
- **Three of the four lines in the "Modifier use" block did not run.**
  `{caseless}` is a comparison lens and raises as one; `rounded` named a
  modifier that exists nowhere. Replaced with three that run.
- **`spawn` arguments are parameters, not a first message.** The old sentence
  described the transport rather than the program: a child gets them as
  parameters, a following `receive(1 seconds)` answers `nothing`, and arity is
  checked, so a zero-parameter entry refuses outright.
- **`type` answers for 27 kinds; the page listed 7.** The full list is now
  there and a tripwire derives it from `builtin_type_name` in `src/eval.c`, both
  directions, so it cannot drift again. Added with it: `error.trace`'s `line` is
  the **call site**, not the raise site, and the strict conversions are
  deliberately stricter than the operators — `1 = true` is true and `1 > false`
  orders, while `number(true)` and `boolean(1)` raise.

**For anyone running the test tree:**

- **The two recorder fixtures are opt-in** (`GBASIC_RECORD_FIXTURES=1`). They
  make live, paid model calls and overwrite committed recordings; nothing
  enforced that before.
- **`run_all.sh` fails a suite that prints `FAIL` and exits 0.** `run_core.sh`
  did exactly that for nine days, so the gate reported OK over a failing check.

---

## 0.4.0 — 2026-10-02

**Read this first.** Two changes BREAK working programs, one changes a result
quietly, and **eight diagnostics say something different** — so anything that
quotes a message verbatim has to re-capture it.

**It breaks:**

- **A modifier no longer reaches you through an intermediate library.** `load
  finance` used to supply `{end of month}` without loading `dates`; it now
  refuses. Add the `load`, or write `{dates.end of month}`. The error names the
  library and the line to add.
- **`on warning stop` can no longer be softened by a library you loaded.** A
  program that asked for fatal warnings and got advisory ones now gets fatal
  ones, so it may exit non-zero where it used to exit 0. That is the fix, not a
  regression.

**It changes a result:**

- **A nested instance inside an array is now re-derived, not copied.**
  `motors (copy): [new engine]` gave every instance the same inner serial; each
  now gets its own. A record field already behaved this way — the array was the
  half left undone.
- **`has_builtin` answers `true` for `mod`, `concat` and `merge`.** A program
  using the documented degradation idiom now takes the real call instead of its
  fallback.

**It closes a security hole:** a path with an interior NUL was truncated rather
than refused, so `{file}`, `{dir}`, `make_dir` and `copy` could operate on a
different file than the one a program validated. See **Security** below.

**It stops rejecting something:**

- **An unknown string escape is a warning, not an error.** `"\$([0-9,]+)"`
  parses, keeps both characters, and warns. Every regex example in
  `docs/text_design.md` can now be typed as written. `on warning stop` does
  **not** escalate it — see below.

**Diagnostics that changed what they say** (re-capture if you quote them):
`7 mod 3`, `7 \ 2`, `2 ^ 3`, `7 % 3`, `"a" & "b"`, `a$`/`a%`/`a!`/`a#`/`a&`,
`assign modifier not found`, and **note 2102 no longer fires for libraries
gBASIC ships** — `load frame`, `load grid`, `load insiders` and six others
printed a note at 0.3.0 and are silent now.

---

### Security — a path may not contain an interior NUL

`f {file}= "evil.sh" + chr(0) + "harmless.txt"` built a reference to **`evil.sh`**,
and `write` created it. A program that validated the string it was handed
operated on a different file — the NUL-injection shape. Reported by the
gBASIC-books session, who found one site; sweeping found four:

| | before |
|---|---|
| `{file}` | built `evil.sh`, which `write` then created |
| `{dir}` | `"etc" + chr(0) + "x"` reached `/etc` and listed 119 entries |
| `make_dir` | `"d1" + chr(0) + "zz"` created `d1` |
| `copy` destination | `"out" + chr(0) + "x"` created `out` |

`real_path` and `file_type` already refused, with the right message and the right
reason beside it — *"it would then be checked as one path and opened as
another"* — so the policy was decided and simply had not been applied. The guard
now sits where an untrusted string first becomes a path.

### Added — what a QBasic programmer types first, answered with a call that exists

`dim` has been refused *with advice* since the beginning. Everything beside it
got `unexpected token`, or advice about something else. Measured against 0.3.0, a
reader's first ten lines:

| they write | 0.3.0 | now |
|---|---|---|
| `7 mod 3` | `unknown duration unit 'mod'` + seven units | `the remainder is mod(a, b)` |
| `7 \ 2` | `unexpected token` | `integer division is floor(a / b)` |
| `2 ^ 3` | `unexpected token` | `exponentiation is pow(a, b)` |
| `7 % 3` | `unexpected token` | `the remainder is mod(a, b)` |
| `"a" & "b"` | `unexpected token` | `'&' does not join text; use +` |
| `a$ = "x"` | advice about `p(USD)= 19.99` | `'$' is a type sigil; gBASIC has none` |

`$` is split by **position**: `$19.99` is still answered as a money guess and
`a$` as a sigil. `shl`/`shr` deliberately keep the duration message, because
gBASIC has no shift builtin and a hint must name something that exists — which
the suite enforces by scraping every remedy out of the messages and running it.

### Added — `gbasic --capabilities`

What this interpreter can touch, one name and its labels per line, so a
capability scanner derives the surface instead of hardcoding it. Thirty-eight
entries across `process`, `net`, `db`, `fs:read`/`fs:write`, `display`, `actors`
and `ffi`. First increment of `docs/library_trust_design.md`.

### Added — vendored dependencies resolve by convention

`load producer` now finds `libs/producer/producer.bas`, searched after a file
beside the loader and **before** the stdlib, so a committed `libs/` is a
reproducible build rather than a suggestion. It is a convention lookup, not a
directory scan: a library's own dependencies are siblings at the same depth, so
no scan could tell a public library from a private copy. See
`docs/library_distribution_design.md`.

### Fixed — `has_builtin` denied three builtins that work

`mod`, `concat` and `merge` are dispatched inside `eval_call` and were never
registered, so the probe answered `false` for all three while all three worked —
inverting the one thing it is for, since the reference's own idiom takes the
fallback on a release that *has* `mod`. Reported by the gBASIC-books session.
`run_docs_gate.sh` now derives the list from the reference's own "Core Builtin
Functions" section: 117 names, exactly those three missing.

### Fixed — note 2102 was advice for a library's author, delivered to its reader

A reader who writes `load dates` can do nothing about `dates.merge` sharing a
name with a builtin. The note is now scoped to libraries sitting **beside the
program being run**, so a reader's own shadowing library still warns and the
stdlib is silent.

### Fixed — a GUI widget field that is not a field is refused

`gui_validate_widget_tree` ignored unknown fields, so `actoin:` was accepted in
silence. Measuring first found that `spacing` **is** implemented and used seven
times in `examples/gui` while absent from the list the validator checked — so the
obvious version of this fix would have broken committed examples.

### Fixed — the ledger's last two `OPEN` entries were both false

"No modulo" (`mod(a, b)` exists, **floored** — unlike QBasic's `MOD`, which
truncates) and "`on error resume next` cannot catch a raise inside a library
function" (retired by PLAT-ERR in 0.2.x). Both had been cited as design
justification.

### Platform groundwork

`include/platform.h` plus `platform_posix.c`/`platform_win32.c` extract the three
Linux-specific mechanisms (`/proc/self/exe`, `socketpair`, `PR_SET_PDEATHSIG`)
and a socket seam. The harness runs where the tools are BSD. A Windows
cross-compile ratchet measures the real cost: eight objects compile unmodified
and `eval.c`'s surface is sixteen constants. **The event loop is not a blocker**
— its poll set contains zero process pipes, counted rather than assumed.

### Documentation

Two new designs — `library_distribution_design.md` (identity is **origin +
version**; private vendored copies, so there is no resolution step at all) and
`library_trust_design.md` (capabilities are a proof because loading a library
executes nothing, a string cannot become a callable, and there is no FFI beyond
`gi`; AI writes tests, never verdicts). `gui_addressability_design.md` §0.3
decides the addressable layer. Headers for the two stdlib libraries that had
none, one of which — `gui.bas` — turns out to be five lines and deliberately
empty.

### Known limitation

**A parse-time diagnostic cannot be escalated.** `on warning stop` is scoped over
call frames, and an unknown string escape in an ordinary literal is decided
before any statement runs, so there is no frame to consult. The modifier form
(`{split "\d"}`) is unescaped at run time and *can* be escalated (code 2109).
Both halves are pinned in `tests/run_string_escapes.sh`.


### Fixed — the release script disagreed with itself about what it ships

`tools/build-release-tarball.sh`'s header listed **libxml2** in the `full` tier
while `TIER_PACKAGES` and `EXPECTED_NEEDED` both excluded it, and a paragraph
forty lines below said outright that the tier *loses* `xml` and `xlsx`. One file,
two answers, about the contents of a published artifact.

The exclusion is the correct one and the soname table in that same file is the
reason: libxml2 is `.so.2` for most of the supported range and `.so.16` from
libxml2 2.14, so a tarball linking it would fail to start somewhere. The site's
download page already said the right thing — spreadsheets, XML and
`password_hash` are in **neither** tier — so the wrong sentence was the one in
the script.

Found while verifying 0.3.0's artifacts rather than by reading: the `full`
tier's own assertion prints the libraries it links, and libxml2 was not among
them.

## 0.3.0 — 2026-09-27

**The release the beginner's book is pinned to.** Thirty-two commits of
dogfooding, most of it aimed at the first hour: the prompt, and what a
diagnostic says when a beginner gets something wrong.

A **minor** bump rather than a patch, because the surface moved. Two pieces of
new syntax — inline type modifiers (`read({file}path)`) and scientific-notation
literals — plus `sleep` answering nothing, `exit` leaving the prompt, and one
licence where there were two.

**Eleven of the entries below change what a message says**, and about seven are
in a beginner's path: the reserved-word syntax error, the index and field
messages, first-raise-wins, file-operation failures, `load NAME`, the two
diagnostics that named the wrong thing, and warnings now carrying their code.
Anything quoting a diagnostic verbatim against 0.2.2 needs re-capturing — that
is the dominant cost of moving to this release, and it is a rebaseline rather
than a rewrite.

**Two things the book was waiting for are in it.** The download now has a
**second tier** carrying sqlite3, zlib, libxml2, libcrypto/libssl and libcurl,
so the database and internet chapters can be followed from the tarball instead
of from a C compiler (DOGFOOD 44). And the prompt keeps what you did — a session
that typed an array and three `append`s used to report `saved 1 line`, which is
Chapter 5's territory exactly (DOGFOOD 22).


### Changed — one licence, and the CLA goes with it

**gBASIC is Apache-2.0, all of it.** The ten AGPL-3.0-or-later libraries — the
spreadsheet-to-database pipeline (`grid`, `consolidate`, `dbframe`) and the
EDGAR securities suite (`edgar`, `fundamentals`, `forensics`, `insiders`,
`ownership`, `mdna`, `screener`) — are Apache-2.0 now, and the commercial
licence offered beside them is withdrawn. `LICENSE.AGPL-3.0` is deleted.

**The reason is the direction the obligation ran.** gBASIC libraries *are*
source, and `load grid` combines that source into the caller's program with no
LGPL-style linking exception — so a business cleaning a spreadsheet with `grid`
inside a web application owed its **entire application** under the AGPL, and
nothing at the `load` site said so. `LICENSING.md`'s old dependency rule (no
Apache file may depend on an AGPL one) was the easy half and was kept
correctly; the hazard ran from the user's program *into* the library, which is
the one direction only the user can see and no gate here could check.

**Code contributions are open, and inbound=outbound.** The CLA existed for
exactly one purpose — sublicensing the AGPL files commercially — and
`CONTRIBUTING.md` had blocked every code contribution pending it. With nothing
left to sublicense the CLA has no job, so a contribution is offered under the
licence the file already carries, the Rust/Kubernetes/Go convention.

**THE GATE DID NOT SHRINK, WHICH IS THE PART THAT NEEDED THOUGHT.** Two
`run_docs_gate.sh` tiers enforced the split both ways, and deleting them would
have traded a checked claim for a sentence on a page. They are converted, and
the load-bearing half is new: the old reverse check asked whether the AGPL list
really declared AGPL, and its replacement asks that **nothing declares anything
but Apache-2.0**, naming the offender. A single-licence tree is a claim that a
vendored file, a paste or a contribution carrying its own header can silently
falsify, so it is checked rather than asserted. The map tier keeps both
directions and its count, which is now measured against the **files** rather
than against the list, or it would only be the list agreeing with itself.

**Rebaseline, listed:** four `.err` goldens. Removing a 22-line header and
writing a 2-line one moves every line in those files by **20** — measured, not
computed, and the arithmetic that looks obvious gives 22.
`negative_edgar_unset_identify` (170→150), `negative_edgar_document_miss` and
`negative_edgar_offline_miss` (177→157), `negative_ownership_stake_unstructured`
(245→225). The messages are unchanged and all four are distinct, so the digits
identify nothing — which is the argument `stdlib/llm.bas` already answered with
a `.nolineno` sidecar, and is worth doing here the next time this trap fires.

`LICENSING.md` is rewritten rather than deleted: every source file in the tree
says "See LICENSE and LICENSING.md", so the page has hundreds of referrers.


### Fixed — three reported from the gBASIC Studio bench

**Warning 2107 said something false.** Writing through a handle held in a `for
each` element — `e.entry.text = "filled in"` where `e.entry` is a `Gtk.Entry` —
printed *"the write is discarded"*, and the entry really was filled in. The
element is a copy; a handle inside it refers to the same object either way. The
rule now stops judging past one hop from the loop variable, because what
separates that case from `e.inner.x = 1` on a nested record is the *kind* of the
value at the first hop, which a source-position scan cannot know. The true
positive this gives up is asserted as a cost, so re-widening it is a visible
trade.

**`gi.new` of a widget before GTK is initialized raised instead of crashing.**
It used to segfault — exit 139, core dumped, taking buffered stdout with it, so
a program with `print` tracing produced no output at all and the failure read as
happening at line 1. The predicate was measured over thirteen types rather than
guessed: six non-widget Gtk types construct happily, all seven widgets crashed,
so the test is ancestry from `GtkWidget`. Initialization is asked of GTK itself,
because `Gtk.Application` initialises the toolkit inside `activate` where the
bridge never sees it — a flag of our own would have refused what Studio does on
every run.

**A `gi` string argument containing a NUL is refused rather than truncated.**
`gi.invoke("GLib.Uri.escape_string", "a" + chr(0) + "b", …)` returned one byte.
A GObject string argument is a NUL-terminated C string by construction, so there
is no length to pass and nothing to repair; this is XML's answer rather than
SQLite's. The message is raised at the conversion so it beats the caller's
generic *"unsupported argument type for method"*, which was false — the type is
supported, the value is not.

### Fixed — every HTTP body door, in both directions

A request or response body containing a NUL was silently shortened on **every**
write path: `webclient.post`, `webclient.request`, `http.start` and the
webserver's own responses each measured the body with `strlen` and then sent
exactly that many bytes, so the count and the payload agreed with each other
while both were wrong.

The read paths gave three different answers to one question, and one of them was
already right: `http.read` returned the bytes counted, over the same libcurl and
the same buffer that `webclient` refused them on. So this is SQLite's case
rather than PostgreSQL's — the byte can travel, and the disagreement was ours.
Both refusals are gone:

- **`webclient` can now fetch binary.** It used to raise `binary responses are
  not supported`, so an image, a PDF or a zip was out of reach.
- **A request body carrying a NUL is no longer 415.** *Unsupported Media Type*
  told a client to change its `Content-Type`, which could not help; an upload is
  bytes, and Content-Length already says how many.

**`%00` in a form field or a query parameter also lost the byte**, which is the
realistic route: `a=x%00y` reached the handler as one byte, so a handler
validating `req.form.name` was checking a string the client had not sent. Two
names differing only after a NUL collapsed into one field, the second
overwriting the first. Both are fixed, name and value.

`json` is now offered only when a body contains no NUL, on both readers. The
decoder walks a C string and then checks it reached the end — a test an interior
NUL satisfies — so a valid prefix followed by arbitrary bytes would have been
reported as a whole valid document.

Two design documents said these limits were deliberate Phase 1 choices; both are
marked retired rather than quietly edited.

### Fixed — a spreadsheet cell lost an interior NUL; `xml.parse` blamed the tag

Having asked the databases, the same question went to every other door a string
leaves gBASIC through. `encode`/`decode`, `serialize`/`deserialize`,
`json_encode` and the actor wire all carry the byte already. Two did not, and
both are XML underneath.

`xlsx.set` → `save` → `open` → `cell` gave back **one byte of three**, in
silence — which is the worst place available for a quiet shortening, since
nothing downstream can tell a truncated cell from a short one. This is
PostgreSQL's answer rather than SQLite's, and the difference is a fact about the
format: xlsx is XML in a zip, XML 1.0's `Char` production excludes `#x0`, so
there is nowhere for the byte to go and nothing to repair. It is refused at
`set`, before the file is written, and the message names what to do instead
(`hex_encode`, or strip it).

`xml.parse` already refused, and blamed the wrong thing: libxml2 stops at the
byte and reported `Premature end of data in tag r line 1`, which says where it
stopped rather than what is wrong with the document, and gives the author
nothing to act on. It now says the document contains an interior NUL, which XML
forbids. `xml.parse_html` is deliberately untouched — HTML's own rules for the
byte differ and are unmeasured here.

### Fixed — a database parameter lost an interior NUL, silently and in both directions

gBASIC strings are counted, so `"a" + chr(0) + "b"` is three bytes everywhere
in the language — but binding it stored **one**, measured by asking the database
rather than our own reader. `sqlite` threw the length away twice: `copy_string`
plus `sqlite3_bind_text`'s `-1` on the way in, and `value_string` on the way
back. Both are fixed and each was proven independently.

`pg` now **refuses** rather than truncating: PostgreSQL's `text` cannot hold the
byte at all, and libpq ignores `paramLengths` for text-format parameters, so
there is no route by which the value could arrive whole. `odbc` needed no
change — its bind carries a length indicator and its reader was already counted;
reading such a value back through the SQLite3 ODBC driver returns one byte, and
that is the driver, now recorded with the other measured ODBC portability facts.

### Changed — `sleep` answers nothing, `exit` leaves the prompt, warnings carry their code

`sleep(n)` returned `n`, which is not an answer — the caller already has it —
and it cost two things: the prompt printed a number nobody asked for, and the
resident program's act/answer rule read the line as a question and left it out.
`seed(n)` answers `nothing` for the same reason — the two were a matched pair,
and `seed` no longer needs the explicit "this acts" note that kept its line in
the resident program, because a call answering `nothing` is already kept.
Measured: 53 bare-statement uses of `sleep` discard the value and one file read
it (`examples/sleep_test.bas`, rewritten); every one of the 24 mentions of
`seed` is a bare statement or a refusal fixture.

**`exit` now leaves the prompt**, like `quit` and `bye`; `exit(3)` still sets
the status and a variable called `exit` still works. The message it used to get
was false in general, not just for `exit` — any builtin used where a value
belongs reported `undefined variable`, about a name the language knows. It now
says `'len' is a built-in function, not a variable; call it, as in len(...)`.

**A printed warning ends with its code** — `… at prog.bas:4:5 [2107]` — so the
table in `docs/ai/ERRORS.md` can be reached from a message. At the end
specifically, so `warning: <message>` stays the prefix: the two shell checks
that match on a warning's text are untouched, and one expected string in
`run_pre_registration.sh` moved.

### Changed — two diagnostics that named the wrong thing (DOGFOOD 24, 31)

`answer{caseless}= "yes"` alone on a line reported `assign modifier not found:
caseless`, naming a namespace the author never asked for. It now says
`caseless is a comparison lens, not an assignment modifier; it works where a
value is read, as in "if x{caseless}= y then"`. The grammar is unchanged.

`sub greet()` reported an error on the line *below* it, and at the prompt it
swallowed whatever you typed next. It was never about `sub`: the **server
block** is parsed by a generic `IDENT IDENT ( … )` production with zero reserved
words, so any two identifiers followed by `()` open one — `def`, `procedure`
and `foo bar()` behave identically. The parser now notes a bad head and reports
it *at the head* if the body then fails to parse, while a block whose body
parses is still left to the load-time checker that has always reported this.
One shared wording; zero new grammar conflicts. `sub` is not reserved (it is a
variable in three stdlib libraries); the "a subroutine is a `function`" remedy
is attached to the word.

### Fixed — a `lock` silently disarmed Ctrl-C (DOGFOOD 47)

The lock cleanup installed its own SIGINT/SIGTERM/SIGHUP handlers with
`signal()`, which *replaces* whatever is there — and both signals already had an
owner: the prompt's Ctrl-C and the worker pool's drain. Measured at the prompt,
with a lock taken Ctrl-C **killed the session** (status 130) and took the
unsaved resident program with it; without one it reports `interrupted` and
leaves everything intact.

The handler is removed rather than reordered, because it was never needed:
`flock` is released by the kernel when the process dies, and
`tests/run_lock_signal.sh` is green without it. `atexit` stays for the ordinary
exit. `run_repl.sh` now guards the property.

### Changed — `llm` hashes ~25x faster, with the same hash (DOGFOOD 40)

`_fnv1a` called a hand-written `_xor32` per character — a 32-iteration
interpreted loop doing what the `bxor` builtin does in one call. Measured A/B:
20 hashes of a 360-character string go 0.751s → 0.029s, and 20 `ask_json` calls
through a stub transport go 0.085s → 0.0039s each.

The hash is unchanged — the committed replay fixtures are named by it, so `bxor`
was checked bit-identical over 6,048 pairs and the published FNV-1a vectors
pinned in the suite did not move. `finio_watch` and `nlq` carried the same
hand-rolled copy and now use the builtin too; `run_namespace.sh` refuses a
stdlib file that defines one.

### Fixed — eight documentation gaps, and a check so the `encode` rule is enforced (DOGFOOD 16, 17, 18, 26, 30, 33, 38, 39)

Three needed no change — `round(x)`, `--add-loads`, `recover`'s numbering and
the prompt's typo position had all been fixed and the ledger had not caught up.

The rest: the prompt's **Interrupting** section now says that everything the
loop had done is still there (measured — `n` sat at 343027 where the Ctrl-C
landed); the **array escape hatch** is documented beside the record version it
mirrors, with the boundary stated as *mutation versus assignment, not arrays
versus records*; the **`-Werror`** comparison for top-level `on warning stop` is
withdrawn, because a frame between `main` and the warning that sets its own mode
wins — it is a default, not a guarantee; and **`webclient_design.md`** no longer
specifies three behaviours the module does not have (`get(url, headers)`,
`post(url, body, headers)`, automatic JSON encoding of record bodies).

`reference.md` said in bold "use `json_encode`, **not** `encode`, for anything
leaving gBASIC" and then used `encode` fifteen lines later — and the reported
two occurrences were not the family; two more sat in `webserver_design.md` and
one in `plat-web-lowering-study.md`. `run_docs_gate.sh` now refuses any document
that builds a response body with `encode`.

### Fixed — `rows_affected` described the wrong statement (DOGFOOD 36)

`sqlite3_changes()` is defined for INSERT, UPDATE and DELETE and holds its
previous value otherwise, so a `create table` run after an update that touched
three rows answered `{"command":"CREATE","rows_affected":3}`. `sqlite` and
`odbc` now answer `nothing` where a count means nothing, which is what `pg` has
always answered — one field, three modules, one answer. A DELETE that matched
no rows is still a genuine `0`.

### Changed — a file operation says why it failed (DOGFOOD 35)

`could not write file: saves/brain.json` covered a missing parent, a parent
that is an ordinary file, and a directory the process may not write to. The
reason from `errno` is appended now — `(No such file or directory)`,
`(Not a directory)`, `(Permission denied)` — across read, write, delete,
`list_files` and overwrite, joining `make_dir` and `atomic_replace`, which
already reported theirs.

### Changed — a SQLite refusal names the function you called (DOGFOOD 37)

`sqlite.exec(db, "a; b")` was refused with `SQLite query expects exactly one
statement`, naming a function the program had not called. It names the caller
now, and the remedy: `sqlite.exec expects exactly one statement; run them one
at a time`.

### Fixed — five pages that said something false, and four checks so they cannot again (DOGFOOD 23, 29, 45, 46, 28)

`UNLEARN.md` said `{ "a": 1 }` is a parse error (it has worked since
2026-08-12); `reference.md` said declarations *inside* a `program` block hoist
(what hoists is the file's top level); `LICENSING.md` said "16 of the 26
standard libraries" (measured from the SPDX headers: **55 Apache, 10 AGPL, 65
total**); `docs/ai/ERRORS.md`'s warning table stopped at 2104 while 2105–2108
shipped.

**`docs/README.md` was the worst of them**, and worse than filed: three status
words its own legend does not define, and two of the three rows contradicted
their own documents — `plat-web-design-draft.md` was listed `Draft` while its
first line says "BUILT — every phase shipped", and `discovery_design.md` was
listed `Design` a fortnight after `stdlib/discovery.bas` shipped with a suite.

`run_docs_gate.sh` gains four tripwires, each comparing a page against the thing
it summarises rather than against memory: **licensing** (both lists against
every SPDX header, both directions, counts included, and a file declaring no
header at all is itself a failure), **doc status** (every status word against
the legend), and **warning codes** (the table against what `src/eval.c` emits,
both directions).

### Changed — a database error names the statement that failed (DOGFOOD 41)

`SQLite prepare failed: no such column: player` said nothing about which of the
five statements going through a `one(db, sql)` helper was running, and the
position it carried was the helper. The statement is appended now, collapsed to
one line and truncated: `... -- in "select count(distinct player) as total from
games"`. Done for `sqlite`, `pg` and `odbc` together, through one formatter, so
the three cannot drift; a failure that is not *about* a statement — connecting,
a catalog call — adds nothing.

`pg` also stopped emitting **four lines of stderr for one error**: PostgreSQL's
text carries its own `LINE n:` context and a caret on separate lines, and only
the trailing newlines were being trimmed. And its note is added only when libpq
reports no statement position, since with one PostgreSQL has already echoed the
line.

### Fixed — `load NAME` blamed an unrelated file (DOGFOOD 42)

The search walks the directory's `.bas` files looking for a `library` block
with that name, and a file it could not parse aborted the walk and became the
message — so with any half-written program in the directory, `load money`
answered `could not parse library file: ./broken.bas`. A file that does not
parse does not define the library being looked for; it is skipped, quietly, and
the walk goes on. A file the caller **named** still fails loudly.

### Changed — a syntax error names the reserved word (DOGFOOD 43)

`on = 0` reported `unexpected OP_EQ, expecting IDENT or ERROR_VALUE` — the one
token on that line that is not the problem. Three shapes are recognised and
each says the word in the spelling the author typed: `function f(a, each)`,
`on = 0`, and statement-initial `each = 5` / `to = 1` / `step = 3`. The rules
are narrow deliberately: a note that fired on every syntax error near a keyword
would be wrong more often than right. One golden moved —
`negative_until_as_name`, which exists to say exactly this.

`invalid money operation` also names its operands and a remedy now: `cannot use
'+' between money and a plain number; money needs a currency -- write
{EUR}"0.00" rather than 0`, with the author's own currency.

### Fixed — a raise could be destroyed and replaced by the call it broke (DOGFOOD 34)

`decode(read(f))` on a missing file reported `decode expects a string`. The
read's raise was thrown away, `decode` was handed a `nothing`, and it complained
about the symptom it had just been given — naming the only call in the line that
was not at fault. Measured across five argument positions, two reported the
missing file and three reported the outer builtin, and **nothing in the source
said which you would get**.

**The first raise now wins while one is unwinding** — PLAT-ERR's third
anti-silence rule, beside rule 1 (a second raise may not *shadow* a pending one)
and rule 2 (a pending one may not *vanish* with the frame). Fixed in
`runtime_error_raise` rather than by adding the missing check to each builtin: a
rule re-established at two hundred call sites is one a new builtin silently
leaves out, which is how these three came to differ from the two beside them.
Raises after an absorption are untouched, so a handler that raises something new
still says what it means.

### Changed — the index and field messages name what they got, and point at it (DOGFOOD 32, 27)

`indexing expects array[number] or record[string]` served every way of getting
there and contained neither the word `nothing` nor `unknown` — the two values a
reader most often has in hand, since `find_by` misses with `nothing`, a missing
record key reads back as `unknown`, and `is_unknown` answers for only one of
them. The message now says what it **got**, in the arithmetic family's own
words, and which form applies is decided by the subject rather than restated as
a menu: `indexing an array expected number but got nothing`,
`indexing a record expected string but got number`,
`indexing expected array or record but got string; use mid for part of a string`.

**And it points at the failing expression rather than the statement.** `x = a[5]`,
`print(a[5])` and `print("x " + string(a[5]))` used to report columns 1, 1 and
the `+`; all three point at the `[` now, and the field family at the `.`.
Operators were already right and stay so — `1 / 0` points at the `/`. Five
negative goldens rebaselined, listed: `negative_array_string_key`,
`negative_index_nothing`, `negative_index_unknown`,
`negative_noncontainer_dynamic_lookup`, `negative_record_numeric_key`.

### Fixed — the prompt kept only half of what you did (DOGFOOD 22)

`reference.md` has always said a line that **acts** is kept in the resident
program and a line that **merely answers** is not, and the discriminator
implemented read only the answer half. `append(nodes, x)` and `write(f, text)`
act *and* answer, so the array grew, the file was written, and neither line was
in `list`, in `save`, or in what `run` replayed. A session that typed
`nodes = []` and three `append`s saved **one** line, said `saved 1 line`, and
`run` gave back an empty array. Nothing warned at any point; the reference's
own worked example of a kept call, `write(f, "hello")`, was exactly the case
that vanished — and that example was also wrong about `write` returning
`nothing`, which it never did.

"Merely" is now a question the **evaluator** answers rather than one the shape
of the line is asked, because nothing in `name(args)` tells `sq(3)` from
`append(xs, 3)`. Following the run rather than the text buys the two cases a
call-depth rule would get wrong: a function of yours that writes a file is kept
even though it answers, and one that builds its answer in a local `out = []` —
which is most of this stdlib — is **not** kept, even though it called `append`
to do it. Only mutation of a name the session still holds afterwards counts;
`append(g, x)` reaching past a function's own frame does.

Two places take a coarser answer, each defaulting the way whose mistake is
visible. Anything in the **file** family that is not plainly a question is kept
(`read`, `exists`, `file_size` and their neighbours are the exceptions), and a
call into a **built-in module** is kept whether it read or wrote, since nothing
at the call site says which and a per-verb table would rot silently. `?`
declares a line a question and is the spelling for the other answer.

### Fixed — a multi-line string was legal in a file and unreachable at the prompt (DOGFOOD 21)

A string literal may run across several lines, and the prompt refused to wait
for the rest of one: `rules = "Think of an animal,` answered `unterminated
string` and threw the line away, while `print("hello"` put up `...` and waited.
The prompt was line-oriented for one token and not the other, because the
refusal comes from the **lexer**, one stage before the parser would have asked
for more input. It waits now. The blank-line escape is the same one blocks and
brackets have, and the cost is stated: a blank line inside a multi-line string
submits the chunk rather than becoming a paragraph break.

### Fixed — the prompt echoed type-ahead and then threw it away (DOGFOOD 25)

Between the Enter that ends one line and the prompt that begins the next,
gBASIC is in cooked mode and the terminal is echoing — so a line typed while a
command was still running appeared on the screen exactly as a line that had
been taken, and `raw_on`'s `TCSAFLUSH` discarded it as the next prompt was
drawn. It never ran, nothing was said, and the prompt came back clean. The echo
is the whole problem: a prompt that ignored type-ahead in silence would be
merely unhelpful. `TCSADRAIN` keeps the bytes, which is what a shell and every
other prompt do. `raw_off` keeps `TCSAFLUSH` deliberately — bytes typed at the
**editor** reaching a program that is about to read in cooked mode is a
different question, and it loses nothing the user watched being accepted.

### Added — `gi` can call a class's static functions

`gi.invoke("Namespace.Type.function", ...)` resolves a static on an object,
interface, struct, union or enum: `Gdk.Display.get_default`,
`Gtk.StyleContext.add_provider_for_display`, the `GLib`/`Gio` statics. The
bridge resolved only namespace-level entries before, because
`gi_repository_find_by_name` takes one name and `Display.get_default` is two —
so a large slice of GTK was unreachable, and gBASIC Studio installs a CSS
provider **per widget** for want of the display-wide call (DOGFOOD 19).

Ancestors are deliberately not searched: a static belongs to the class that
declares it, and resolving `Gtk.Button.something` to a function on `Gtk.Widget`
would answer a question nobody asked. A **method** is refused with a pointer to
`gi.call`, and a **constructor** with a pointer to `gi.new` — a constructor
hands back a reference whose ownership this path has never had to answer for,
and guessing there is a leak or a double free rather than a wrong value.

The refusals name which half of a three-part name is wrong, because a misspelled
type and a misspelled function want different fixes. A name that resolves to
something real which cannot carry functions — a constant, a callback — says so
rather than reporting a type that plainly exists as unknown; that case was found
by a perturbation, not by reading.

### Added — a second release tarball, for readers who need a database or a network

`tools/build-release-tarball.sh` now takes `TIER`. `lean` is the default and is
**unchanged** — libc, libm, extract and run, no dependency a reader has to
satisfy or even read about. `TIER=full` publishes
`gbasic-<v>-linux-x86_64-full.tar.gz` beside it, with `sqlite`, `webclient`,
`http`, `smtp` and the libcrypto builtins working: the database, internet and AI
chapters of the beginner book, none of which could be followed with the
published download (DOGFOOD 44). 824 KB against lean's 796 KB.

**The library set is narrow because it was measured.** Of the nine libraries a
full build wants, seven carry the same soname on every distribution in the
supported range and two do not — `libxcrypt` (`.so.1` on the Debian family,
`.so.2` on the RHEL family) and `libxml2` (`.so.2`, but `.so.16` since 2.14,
already on Ubuntu 26.04). A `DT_NEEDED` on the wrong spelling means the binary
does not start *at all*, so both are disabled explicitly rather than merely left
uninstalled; `xml`, `xlsx` and `password_hash` still need a source build, and
the download page says so.

The script now **asserts the link set by name** instead of counting it. The old
`ldd | wc -l < 20` passed a binary that had picked up `libcrypt` without being
asked — installing `pkg-config` enables every probe in the Makefile, and a
dependency nobody chose is one nobody thinks to check.

Also fixed there: a backtick inside a comment inside the container script was
**command substitution the host ran**, so every release build silently executed
`cp` with no arguments and put its error in the build log, where it read like a
packaging failure.

### Fixed — gBASIC would not compile against the libcurl of the platform it ships for

Three call sites used `CURLOPT_PROTOCOLS_STR` and `CURLOPT_REDIR_PROTOCOLS_STR`,
which arrived in **libcurl 7.85.0**. `ubuntu:22.04` ships **7.81.0** — and that
image is not an arbitrary old distribution, it is the base
`tools/build-release-tarball.sh` builds in, chosen for its glibc floor. So on
the one platform the download targets, `make` failed with five errors.

**The direction of the failure is the part that matters.** An optional
dependency that is *missing* degrades to a clean runtime error — that is the
whole `HAVE_*` convention. One that is *present but older* took the entire
binary down, every unrelated feature with it. It went unnoticed because the
tarball deliberately builds lean and never links libcurl, so the configuration
that could not be built was also the one nobody was building. This machine has
8.18.0.

Fixed with a version shim whose **fallback keeps the restriction** rather than
dropping the option: narrowing the protocol set is a security setting — without
it a redirect can move a request onto `file://` — and deleting the line is the
cheapest way to make a compile error go away.

`tests/run_libcurl_floor.sh` guards it by comparing every libcurl identifier the
sources use against a generated list of what exists at the floor, so it catches
the *next* post-floor symbol rather than these five. The real container build is
there too, under `LIBCURL_FLOOR_BUILD=1`.

### Fixed — a `lock` no longer masks death by signal

The lock cleanup handler released the locks and then ended the process with
`_exit(128 + signo)` — the shell's *rendering* of death by a signal, not the
thing itself. A supervisor reading the real wait status saw
`WIFSIGNALED=false, exit_code=143` where an unlocked program gives
`WIFSIGNALED=true, signal=15`, so it could not tell a child that was **killed**
from one that **chose** to exit 143. The handler is installed for the life of
the process, so releasing the lock did not restore it.

It now restores the default disposition and re-raises, so the process really
dies by the signal.

**The obvious version of that fix silently does nothing**, and a perturbation
proves it: a signal is blocked while its own handler runs, so `SIG_DFL` plus
`raise` merely marks it pending and the following `_exit` still wins. It has to
be **unblocked** first.

Why it survived: bash reports `143` in `$?` for both cases, so no shell-level
check could see it. `tests/run_lock_signal.sh` uses `waitpid` directly.

Measured while testing it: the handler's cleanup is **redundant** — `flock` is
released by the kernel when the process dies, and the suite still passes with
the handler deleted. Its only observable effect had been the wrong exit status.
Recorded in `DOGFOOD.md` rather than acted on.

### Added — scientific notation, and the silent trap behind its absence

`1e20`, `6.02e23`, `1.5e-3` and `2E10` are number literals. At least one digit
must follow the `e` and its optional sign, so `1e` is still the number 1 beside
an identifier and nothing that parsed before stops parsing.

**The absence was not merely a missing feature.** `1e20` lexed as the number 1
beside the identifier `e20`, which the grammar reads as a **duration** — and an
unknown duration unit did not refuse. It printed an **unlocated** line straight
to stderr, **bypassing the diagnostics sink** (so `--json-diagnostics` emitted a
non-JSON line into a JSON stream), then answered **`0 seconds`** and **exited
0**. `1 fortnight` was a duration of zero that nothing downstream could detect.

That is the bare-line / plausible-value / successful-exit signature
`tests/run_silent_traps.sh` was built for, in a third place it had never
reached. An unknown duration unit is a **located parse error** now, so nothing
runs, and the message names the seven units that exist.

`tests/run_exponent_literal.sh`. `number("1e20")` still works; the extremes in
`tests/numfmt_test.bas` deliberately stay on that route so the text path stays
exercised.

### Added — `make_dir(path, { parents: true })`, and `exists` on a directory

`stdlib/persist.bas` carried a 24-line `ensure_dir` that split a path and
walked it segment by segment. The walk was not a matter of taste: `make_dir`
had no parents mode, and `exists` would not take a directory reference, so each
level had to be guarded through a **file** reference to a path that is not a
file. It is one call now.

```basic
make_dir("/var/lib/app/cache", { parents: true })
d {dir}= "/var/lib/app/cache"
print exists(d)
```

A component of the path taken by something that is **not** a directory is
refused, naming it, rather than reported as a success whose next write fails
somewhere else. An unknown option is refused by name.

**`make_dir` was deliberately not made idempotent**, which is the obvious
repair and the wrong one: `mkdir` is atomic, so "did I create it" is how a
program takes a lock across processes without one. An existing directory stays
an error, and a tier races two processes for the same name to prove exactly one
may win. Same argument `accounting` made for refusing a second close rather
than making closing idempotent.

`exists` also answers by **`stat`** rather than by `fopen`, which was answering
a different question — *can I open this* — and agreeing with the right one only
by accident of glibc. A file that exists and is not readable was reported
**absent**. `tests/run_dir_builtins.sh`.

### Added — inline type modifiers: `read({file}path)`

A **one-word** assignment modifier may now be written as a prefix on an
expression, wherever an expression is allowed:

```basic
print bytes({file}"/etc/hostname")
total = {USD}19.99
due = { when: {date}"2026-01-31" }
```

Until now a modifier could only be applied by an **assignment**, so a value
wanted once had to be given a name and a line to be given it on. Measured
across `stdlib`, `examples` and `tests`: 1,034 one-word assignment clauses, of
which **510 bind a name that is read exactly once** — a value named only so
that it could be passed.

It is the **same modifier and the same implementation** as the clause form, so
`{USD}x` and `x {USD}= ...` cannot disagree about what `{USD}` means. The
clause form is unchanged and stays the right spelling when a value is being
*stored*.

It binds like unary minus, tighter than any binary operator:
`{number}"12" + 1` is 13, not 121.

**Recognised in the lexer, not the grammar**, which is why it costs nothing:
`{a}` and `{a: 1}` differ at their *third* token and LALR(1) cannot see that
far from the brace, so a grammar rule costs a shift/reduce conflict against a
project standard of zero. The lexer may look as far ahead as it likes.

The price is stated rather than hidden: a modifier that takes **arguments**
(`{split ","}`) or has a **multi-word** name (`{end of month}`) has no inline
form and still needs the assignment clause — admitting those in expression
position costs 19 shift/reduce conflicts, measured. A library-qualified name
is one word and does work inline.

Nothing changes meaning: `{IDENT}` in expression position was a parse error
before this. `tests/run_inline_modifier.sh`.

### Added — `finio_rates`: benchmark rates from the institutions that publish them

SOFR, EFFR and OBFR from the New York Fed; US Treasury average interest rates
from FiscalData. Four sources, **no API key**.

In the `finio` family because provenance is the subject rather than parsing: a
bank that priced a loan off SOFR on a Tuesday must be able to say, years later,
which published value it used and where it came from. Every observation carries
a `finio.location` naming the element it was read from.

**A rate is kept as the publisher's own decimal text**, with the number beside
it. The feeds disagree, measured: Treasury sends `"3.788"` as a *string*, the NY
Fed sends `3.85` as a *float*, and one recorded Treasury value is `3.490` —
which a double renders `3.49`. A basis point is 0.0001; on a hundred million of
notional that is ten thousand dollars. `value` is for arithmetic, `rate` is for
reproducing what was published.

**The revision field is three-valued.** `true`/`false` where the publisher
reports revisions, `unknown` where it does not — *"this publisher does not say"*
and *"this value was not revised"* are different claims.

`on_date` gives the rate **effective** on a date: the latest on or before it,
never the oldest the series happens to hold. The rule `money.rate_on` already
follows for FX, and for the same reason — a report run for March must see
March's rate.

**Keyless is a promise with a tripwire.** FRED's 800,000 series are excellent
and need a key, so they are deliberately absent: a source needing an account
stops working when somebody's key expires, in a library whose point is that a
number can be reproduced years later.

Replayed from committed recordings, so the gate never reaches a central bank.


### Added — `ocr`: reading text out of an image

Pure gBASIC over the `tesseract` CLI. A native module would need libtesseract at
build time and the lean release tarball carries no optional modules, so it would
be **absent from the download a reader gets**; this works anywhere tesseract is
installed. Every measurement behind the design came out of the CLI's own TSV.

**It does not return a string.** `read_page` answers words, each with a box and
a confidence. Plain OCR of a columnar report recognises every word at 90–96%
and *reorders* them into separate blocks, so an account number and its amount
end up twelve lines apart — nothing missing, the association destroyed, the text
still reading like a document. `ocr.grid` puts the rows back together, and what
comes out is a **print-image report**, which `ari` parses and `ari_discover`
infers a specification from. Asserted: a page that began as a PNG profiles as
`3 row(s) <IDENTIFIER> <TEXT> <TEXT> <NUMBER> <NUMBER> <MONEY>`.

**Orientation is settled first**, because it is the dominant real failure — of
seven hand-held photographs five were a quarter turn or more out, and a 90°
error reads as *87° of skew at 30% confidence*. `--psm 1` applies the rotation
itself, but the boxes come back in the original frame, so the library transforms
them; without that, `grid` lays out a sideways page and manufactures the very
defect it exists to prevent.

**A missing language is refused by name**, because that failure says nothing:
reading Korean with English data returns 39–82 words at 30–45% confidence rather
than an error or an empty page. Installing it took the same pages from 3 to 117
high-confidence words.

**`grid` refuses past 3° of skew.** Beyond it the layout does not break, it
*misattributes* — a well-formed row carrying another row's money at the same
confidence as a clean page.

Nothing is corrected: every plausible correction turns a visible misread into an
invisible one.


### Added — `ari_advisor`: the optional LLM advisor, which never adopts a name

`ari_discover` Phase 4 (design §11). Proposes better field names from a bounded,
masked evidence package; a person adopts them.

**This corrects §11.** That section says every LLM suggestion is *"translated
into a deterministic candidate, executed by ARI, and scored"*. True of a **rule**
— coverage and collisions judge it. **False of a name**: `posted` and
`posted_date` parse the same corpus to the same rows with the same coverage and
the same collisions, so running ARI cannot prefer either. A uniform "everything
is validated" promise has a hole exactly where the advisor is most useful, since
naming is the one thing Phases 0–3 cannot do without a heading to read.

So a name is **proposed and never adopted** — it sits beside the field carrying
who suggested it, and `adopt(proposal, name)` takes one at a time. There is
deliberately no `adopt_all`.

**A separate library**, because `llm` needs libcurl and a program that discovers
a report specification should not carry an HTTP client it never calls.

**The advisor never sees the report.** The package is built from the *proposal*,
so a value the engine did not conclude cannot travel; the row family goes as its
signature and count rather than whole, since the record carries every line
number its members were found on. Masking is structural — `1,250.00` →
`9,999.99` — because the shape is the evidence and `[redacted]` would be private
and useless.

**Advice is refused for a proposal the engine refused.** The engine already
answers `ok: false` over the null corpus, so today an advisor would be handed no
fields — but that is an accident, not a rule, and it stops holding the moment
the engine reports low confidence instead of refusing. A model asked to name the
columns of a rejected specification will name them fluently, and those names
would be the most convincing part of a result already thrown out.

26 checks on recorded replay — no network, no key.


### Changed — `finio_camt` locations carry a line and a byte range

The adapter that reported the missing XML position now uses it. A camt location
was a path and an occurrence; it is a path, an occurrence, a line and a byte
range, and the range cuts the element out of the source:

```
BkToCstmrStmt/Stmt/Ntry/Amt[3] (line 71)
  → <Amt Ccy="USD">1250.00</Amt>
```

**The path did not become redundant.** A byte range does not survive the
document being reformatted, and an XML document is reformatted by everything
that touches it; a path and occurrence survive any structure-preserving change.
They answer different questions — *which* element, and *where it sat in the
bytes we were given* — so the location carries both.

An absent field still gets no position: inventing a range for an element that
is not there would point a reader at whatever bytes happen to be nearby.

**A correction to `DOGFOOD` entry −3's own claim.** It listed `finio_ofx`'s
private tag scanner as a cost of the missing position. It is not: OFX 1.x omits
closing tags, so handing it to `xml.parse` would mean *inventing text*, and a
byte offset into a document this library invented is not provenance. That
argument is untouched — the scanner stays, and it walks the original bytes
already.


### Added — an XML node can say which bytes it came from

`positions: true` now also gives every element a **`byte_start`/`byte_end`**
half-open range spanning the element's whole source, opening tag to closing tag:

```basic
t = xml.find(doc, "total")
print byte_slice(text, t.byte_start, t.byte_end - t.byte_start)
' <total ccy="EUR">1250.00</total>
```

**Collected by a second pass, not by replacing the tree walk.** Building records
straight from SAX callbacks measured 4× faster and was the first plan; what
stopped it is that the conversion's *text* handling is the subtle part — merged
text and CDATA runs, conditionally dropped whitespace, skipped comments — and
every way of getting that wrong yields a plausible document the goldens accept.
So the tested walk is untouched and a SAX pass runs beside it purely for
offsets. Both visit elements in document order (verified, not assumed), so the
Nth range belongs to the Nth element. The cost is another parse, paid only when
positions are asked for.

**They are bytes, and the names say so.** `mid` and `len` are codepoint-indexed:
on this module's own fixture 540 codepoints are 549 bytes, and `mid` returns a
slice straddling the next element. `byte_slice` is the matching tool, and a name
carrying its unit is what makes the mismatch visible — the defect
`ari_discover`'s design records `finio` Phase 0 shipping.

Two leaks found by valgrind that every functional test passed over, both in this
new code: libxml2's own SAX handler orphaned by replacing the pointer and
nulling it (256 bytes a parse), and the tree the default handlers build and
nobody frees (465 bytes). The second was hidden by the first.

With this, `DOGFOOD.md`'s "Open — worth fixing" list is **empty**.


### Fixed — the streaming reader's `line` was the parser's cursor, not the node's

`xml.read` events carry a `line`. It reported
`xmlTextReaderGetParserLineNumber` — where libxml2's **input buffer** has
reached, not where the node is. On a small document that is the same number for
every event (the whole file is buffered before the first node is handed back:
all twelve events of an 8-line fixture said `line=9`), and on a 6.3 MB file it
ran ahead — element #2 reported line 22 when it was on line 3.

So it was meaningless on small input, approximate on large, and never exact — a
**plausible wrong number**, with nothing to tell a caller. It now reads the
current node's own line, which is exact.

**The golden was defending it.** `examples/xml_reader_test.bas` carried a
comment explaining the behaviour as expected and steering readers off the field:
*"buffered small docs report the last line… depths/kinds/names are the
per-element signal."* Somebody met this, understood it, and wrote it down as a
property of XML.

**What an `end` event reports** is now stated rather than left to be discovered:
the line the element *started* on, not where its closing tag sits — `end book`
says 2 for a `<book>` on line 2 whose `</book>` is on line 4. It names the
element, not the token, and the difference is invisible on a one-line element.

Also corrects a reference claim this falsified — an `xml` location's `line` was
documented as optional *"since the streaming reader has one and the DOM parser
does not"*, which stopped being true two commits earlier.


### Added — an XML node can say which line it came from

`xml.parse(text, { positions: true })` and `xml.parse_file(path, { … })` give
every element record a `line`. **Opt-in**, so an existing parse is unchanged and
`keys(node)` does not grow — the reason is measured rather than stylistic:
`finio` Phase 0 found always-on per-value provenance cost **294×** the source
*and* answered more slowly, so a position every caller pays for and few read is
the wrong default.

**`XML_PARSE_BIG_LINES` is not optional.** libxml2 stores a node's line in a
16-bit field without it, so `xmlGetLineNo` clamps at 65535 — measured: element
#70000 reports line 65535 by default and 70002 with the flag. It fails by
returning a *plausible number*, which is the worst way a position can fail, and
70,000-line XML is ordinary. The fixture generates a document past the boundary
for that reason; a smaller one passes on a build with the flag removed.

The second argument dispatches on kind. It has always been a `keep_space`
boolean, and **a record is truthy** — so reading an options record with
`value_truthy` would have silently meant `keep_space`, returning no positions
and no complaint. A record is options; anything else keeps the old meaning.
An unknown option is refused by name.

There is **no byte offset**: the DOM has none to give.


### Fixed — the release tarball was not reproducible

Two builds of the same commit in the same container produced different bytes,
so the checksum on the download page attested to **one particular run of the
build script** rather than to a tag — and nobody could confirm the archive they
fetched came from the version it names.

Three sources of drift, all of them clocks or orderings rather than content:
file mtimes from the copy into the container, the order `tar` walks a directory,
and the timestamp `gzip` stamps into its own header. Fixed with `--mtime`
(honouring `SOURCE_DATE_EPOCH`), `--sort=name` and `gzip -n` — the same
reasoning the `xlsx` writer already applies to ZIP mod-times, where a clock
makes byte comparison useless.

`REPRO_CHECK=1` builds twice and requires byte-identical output. Opt-in, because
it doubles the build; proven red by removing `--mtime`.


---

## 0.2.2 — 2026-09-20

A published artifact is immutable, so the `load` warning fix below gets its own
version rather than new bytes under 0.2.1's name and checksum.

### Fixed — `load` warned that the library it had just used was not used

A library found *below* the loading file is reported as passed over — right when
a stray copy really is being shadowed, and **false** for anyone running an
extracted release, where the file the directory scan finds below the working
directory is the very file exe-relative resolution used.

The dedup compared path **strings**: one route spells it
`./share/gbasic/stdlib/dates.bas` and the other absolutely, so `strcmp` called
one file two. It fired on **every `load`**, including from inside the extracted
directory — the ordinary case — and told the reader the library they had just
used was not used.

**A regression from the relocatable-stdlib change**: before it, that directory
was never a resolution source, so the two routes could not collide. Paths are
now compared canonically, falling back to `strcmp` when one will not resolve.

The control is what makes this a fix and not a deletion: a stray copy genuinely
passed over is still reported, and so is the shadowing case where one sits
beside the loader and another below.


---

## 0.2.1 — 2026-09-20

**gBASIC now builds on Ubuntu 22.04 LTS.** It did not, and had not since before
0.1.0 — nobody had tried.

### Fixed — `src/eval.c` never included `<stdarg.h>`

It uses `va_list`, `va_start` and `va_end` nine times. On a recent toolchain the
header arrives transitively and the build is clean; on **gcc 11** it does not,
so `va_start` became an implicit function call and the build failed at *link*:

```
/usr/bin/ld: libgbasic.a(eval.o): in function `warn_fmt':
  src/eval.c:3462: undefined reference to `va_start'
```

Audited across the tree — `eval.c` is the only file affected; `frontend.c`
already included it.

**Why nothing caught it.** A 145-suite gate, a three-configuration CI matrix and
a lean-build packaging suite all missed it, because **none of them varies
toolchain age**. The matrix varies which optional libraries are present, which
is a different axis entirely, and its oldest leg is Ubuntu 24.04 (gcc 13) —
still new enough to mask this. The defect is invisible from any machine in that
set, which is exactly the shape of the 2026-08-15 failure that caused CI to
exist in the first place.

**What it buys.** Built on 22.04, the binary's glibc floor is **2.34** rather
than 2.38 — so one artifact covers RHEL/Rocky/Alma 9 (2.34), Ubuntu 22.04 LTS
(2.35), Debian 12 (2.36) and everything newer. The binary built on this
development machine reached none of the first three.


---

## 0.2.0 — 2026-09-19

**The minor version moves because the language surface did.** Semantic
versioning puts a breaking change below 1.0.0 in the minor position, and this
release carries five of them. A patch number would have renamed the rules under
anyone already writing gBASIC.

**What changed under existing programs** — each of these moves behaviour rather
than extending it, and each has its entry below:

- **A function from another library must now be qualified.** An unqualified name
  reaches exactly two things: the library whose code is running, and the root
  program's own functions. Measured first — of 177 distinct `library.function`
  pairs that root programs reached, exactly one name was defined by more than
  one library, so the old backward scan was almost never *choosing* between
  candidates; it was resolving a unique name by a rule that could have chosen
  wrongly by load order. Migration was ~400 call sites in this tree, and the
  error names the library and spells the qualified call.
- **Defining the same function twice in one scope is refused.** It used to be
  silent: the second registration overwrote the first, so the program ran the
  definition the author is less likely to be looking at. Nothing in this tree
  had a duplicate — the gate was green before any fixture changed.
- **`not` binds looser than comparison.** `not a = b` meant `(not a) = b` and
  answered `false`. Measured: 3,760 uses of `not` in this tree, **zero** in the
  affected shape. `- not x` is now a parse error.
- **A string is never equal to a number, and ordering across kinds refuses.**
  `0 = "stop"` was `true`, `1 > "stop"` answered, and two `file` values compared
  equal to each other and to `0`. A missing case in a uniform chain, not a
  coercion anyone designed. One real defect in this tree's own tests was found
  by it, and `0 = false` — 1,472 measured uses — is deliberately kept.
- **`load` is a declaration.** Written at the top level or inside the `program`
  block, it registers before anything runs, by one pass the parent and a spawned
  actor share.

**What is new.** An AI stack that runs end to end — `llm` with a canonical
part-based transcript and keyed replay, `tools`, `agent`, `mcp` in both
directions, `retrieval` over pgvector, and `with principal` for the identity a
body acts on behalf of. Non-blocking `http` and a `timer`, both delivered by the
event loop. `discovery` and `estate` — what a database estate says about itself,
including column lineage across hops. `finio`, the financial adapter framework,
verified against real files from a real institution. `nlq`, scored against an
independently computed answer key. Plus `notation`, `otp`, and `credit`,
`scoring`, `deposits` and `lending` in the finance stack.

**What is experimental within it** — these carry the word; the release as a
whole does not:

- **`reasoning` / `insight` / `decision` / `automation`** — a design laboratory.
  The architecture is closed end to end, and the default significance threshold
  is **measurably anti-conservative** (0.09–0.14 against a requested 0.05 on
  lognormal data). Family-wise correction covers one search; a monthly process
  runs twelve families and pays for one, measured at 0.725 that an ordinary year
  raises a finding, 0.175 once `repetitions: 12` is declared — neither is 0.05.
  Every measurement behind it is on generated data.
- **`gui`** (GTK 3) — a proof of concept, superseded by `gi` and the GTK 4
  libraries built on it.
- **GUI testing is manual.** It needs a display, so the display-gated tiers do
  not run in CI.

**What is not here.** WebSockets and chunked request bodies in the WebServer.
Optimisation (`MAXIMIZE … SUBJECT TO`). A `business.bas` facade over the
reasoning layers, deferred until their boundaries have been tested. Reject
inference, monotonic binning and adverse-action reason codes in `scoring`.
`xml.parse` gives a node no position, so a schema error cannot be located —
known, and deliberately left for the next release rather than rushed into this
one.

**Platform.** Linux. CI builds and runs the suite on Ubuntu 24.04 LTS and
current Ubuntu, on x86-64. **riscv64** is a supported target and the suite runs
there on Ubuntu 24.04, with the valgrind tiers skipping because valgrind has no
riscv64 port. No macOS or Windows support is claimed — neither is tested.

**The gate.** 144 suites, discovered by glob rather than listed.

---

### Added — a binary finds the stdlib that shipped with it

`GBASIC_DEFAULT_STDLIB` is baked in at compile time as an **absolute** path, so
a copy of the tree unpacked anywhere else resolved no library at all and every
`load` failed. That is what made a downloadable build an *installer* rather than
something a reader can extract and run — found while scoping the release
tarball, not reported by anyone, because nobody had yet tried to move one.

`gb_exe_relative_stdlib()` derives `<prefix>/share/gbasic/stdlib` from
`/proc/self/exe`, matching the layout `make install` already produces, so an
extracted tree and an installed one are the same shape and this is **one rule**
rather than a list of places to look.

**The order is deliberate:** `GBASIC_PATH` still wins — it is the development
override and how this whole tree invokes its own tests — then the binary's own
stdlib, then the compiled-in path. A relocated copy must prefer the libraries it
shipped with, or extracting 0.2.0 beside an installed 0.1.0 silently runs the
older stdlib.

Asserted in `tests/run_relocatable.sh`, whose load-bearing tier is a
**difference**: the planted library exists nowhere else, and the *original*
binary must fail on the same program. One answer without the other proves
nothing — and that is not hypothetical, since gBASIC is installed at the
compiled-in prefix on the machine this was written on.


### Changed — `not` binds looser than comparison

`not a = b` meant `(not a) = b` and answered `false`. Nothing said so, and
nothing could: **both readings produce an ordinary boolean**, so the wrong one
is a value rather than an error. Every BASIC in the family puts `not` below
comparison; gBASIC had it at the unary level beside `-x`.

One new grammar level (`not_expression`, between comparison and `and`); bison
still reports zero conflicts.

**Measured before changing it:** 3,760 uses of `not` across `stdlib`,
`examples` and `tests`, and **zero** are `not X = Y` in code position. Nothing
depended on the old reading, which is why it survived — the shape that would
have exposed it is the shape nobody wrote, because anyone who tried it got a
wrong answer and rearranged the expression.

**A documented consequence:** `- not x` is now a parse error. It was legal;
nothing in the tree writes it, and it is asserted so the removal stays
deliberate.

`docs/reference.md`'s precedence table moves with the grammar and is now read
back by a tripwire — it was *accurate* before this change and would otherwise
have become wrong in the other direction.

### Fixed — a refused condition was reported and then ignored

Six value kinds refuse to be a condition — `unknown`, whose whole meaning is
that we do not know, and the five live connection handles. Refusing is right:
reading an absent value as `false` makes a missing answer indistinguishable
from a negative one.

**It raised and returned 0, and nobody looked.** Every caller checked for a
raise *before* calling `value_truthy` and never after, so the refusal was
reported and then discarded. All four properties were wrong together:

| | before |
|---|---|
| `if unknown then` | reported the error, **ran the else branch**, carried on past `end if` |
| `while unknown` | reported it and continued past the loop |
| `do until unknown` | **hung** — a condition that can never become true is an infinite loop (5.18 million iterations in three seconds) |
| all three | uncatchable; `on error goto next` never saw any of it |

The fix is structural rather than three more checks: `raised` is an
out-parameter, so the compiler asks — which immediately found **two more sites**
in `src/modules/xml.c` that reading had not.

### Fixed — four defects a beginner meets in the first hour

Three of the four were **worse than the report that raised them**, because each
was filed from the symptom.

**`? x = 5` at the prompt silently assigned.** Reported as "prints nothing".
Measured, it set `x` to 5 — `x = 5` is a perfectly good *assignment*, so the
ordinary path took it, acted, and answered nothing. A question is never
recorded, so the session and the resident program then **disagree** and `run`
rebuilds a different `x`. `?` now *declares* the line a question: the question
reading is tried first and falls through to the statement reading only where
there is no expression form, so `? print "hi"` still prints and `?` never costs
a line that would otherwise have worked.

**`--add-loads` had silently become a no-op.** Reported as "did not add
`load sqlite`; it may handle only `.bas` libraries". Measured, it added
**nothing at all** — not for `sqlite`, not for a `.bas` library either. It only
ever looked at *unqualified* calls, and the language moved underneath it: the
scope rules made a call into another library qualified **by requirement**, so
the shape the tool understands is the shape a correct program can no longer
contain. It did not fail — it returned the source unchanged, which reads
exactly like *"you already have every load you need"*. A tool that is silently
a no-op is worse than one that is missing.

**`round(x)` refused one argument** — the form every other BASIC has and the
first thing a reader tries. `floor`, `ceil`, `abs` and `sqrt` all take one
argument beside it; nothing chose to make the commonest call of the family the
one that fails. `places` defaults to 0; zero and three arguments are still
refused.

Plus nine documentation gaps, re-measured against the binary first — **two were
not what the report said**. The real `llm.local` defect was genuine and is fixed
in three places: `base_url` is an *origin* and `_endpoint` appends the path, so
the documented `localhost:11434/v1` really would have produced `/v1/v1/…`.

### Fixed — a question reports its errors where you typed them

New front-end entry point **`gb_parse_at(source, path, first_line, …)`**;
`gb_parse` wraps it passing 1, so none of the eleven existing callers changed.

A question with no statement reading is run by wrapping it as
`print (\n<text>\n)`, which reported **one line low** — `age > 12` said
`<prompt>:2:5` for a one-line entry, naming a line that does not exist. The
parser is the only place this can be answered: the offsets are stamped onto AST
nodes as they are built, and *both* parse-time and runtime diagnostics read them
from there. No wrapper can fix it either, since `print (` is seven characters
against the author's one.

Two things this found that reading had not. The claim that **"the column is
exact" was wrong** — `?` was *stripped*, shifting every column one left; it is
blanked now. And the first fix **moved the defect rather than removing it**:
most runtime errors report the *enclosing statement's* position and the
wrapper's `print` is that statement, so `? age` went `2:5` → `0:1`. Measured
across eight error shapes, **seven of eight named line 0**; the one that read
correctly was `1/0`, because a binary operator carries its own position — and
that was the example the fix had been verified on.

### Added — `nlq`: a question, over an estate nobody can hold in their head

First increment: **retrieval and grounding, with no model and no SQL**, plus the
refusals. Its defect is never a crash — it is a syntactically valid query that
answers a *different* question and returns an ordinary-looking number, so the
design is built around making that sayable.

Scored against `estateforge`'s independently computed answer key, which needs
neither a model nor a database and so can be a gate:

| estate | objects | attempted | right |
|---|---|---|---|
| demo | 127 | 19 | 18 |
| enterprise | 517 | 19 | 16 |

End to end — a real 4B model's SQL executed against a live estate — 7 of 10 on
PostgreSQL and 8 of 12 on SQLite.

Three steps an application drives, **none of which performs I/O**: `nlq.plan`,
`nlq.interpret`, `nlq.settle`. A question costs seventeen to sixty seconds of
model time plus whatever the query turns out to be, and a library's job is to
let an application be graceful about that rather than be graceful on its behalf.
A plan survives `encode` so a deferring application can store it, and carries a
cache **key** — `nlq` facilitates a cache and does not own one.

Everything it will not invent is **declared**: synonyms, value vocabulary,
format exemplars, derivation, and the terms an estate does not model. Two of
those were measured rather than reasoned — supplying a column's values turns
`status = 'open'` into `'ACTIVE'`, and one exemplar turns `contract_ref = '1'`
into `'0000000001'`.

R1 and R6 **refuse**; R2 and a tied cut **disclose**, because whether two
derivations disagree cannot be known without running both and that is the
application's call. R2 as a blocker refused 8 of 16 questions before that was
understood.

### Added — `timer`: periodic work on the event loop

There was no way to do it at all. Every source the loop polls is request-,
reply- or transfer-driven, so nothing fired because *time passed* and periodic
work had one spelling — `sleep` in a loop — which on the event loop means the
handler never returns and its worker never comes back.

Ticks are **coalesced, never caught up**: a burst on the event loop is an
unbounded queue whose symptom is a hang rather than a failure. What is dropped
is reported, in `skipped`. `CLOCK_MONOTONIC`, because a wall-clock timer stalls
on an NTP step back and fires every interval it crossed on a step forward, both
silently.

### Fixed — a server with a watched auxiliary source never exited on SIGTERM

A live timer, an outstanding `http` transfer or a watched `inbox` kept the event
loop alive after the server had drained, so the process never exited. A worker
told to drain has to exit — the whole of the pool's rolling reload rests on it.
**Pre-existing**: measured, a watched `inbox.messages` did the same and had since
that source was written. Fixed for all three at once.

### Added — `finio` Phase 0: the financial adapter value model

The value model and the format registry, **no adapter** — which is the phase.
What it fixes is the shape everything above it is built on, and the design says
that shape is decided by a measurement rather than a preference.

Measured over 1.1 million source locations from a 9.5 MB file: holding
provenance **per value** costs 2.79 GB and is also the *slowest* to answer, so
it is refused. The framework retains the source and computes locations on
demand — 54 MB, and about two microseconds a query more than the per-record
alternative it replaces.

### Documented — a `stream` handler must return, and a parked stream has a worker

The reference described `emit`/`finish` and never stated that the connection
outlives the handler, so the way to keep a stream alive is to **park the request
and return**. A consumer reasonably concluded that streams hold workers and
worked around it. Also recorded: a parked stream belongs to the worker that
accepted it, so a broadcast reaching every viewer means `workers: 1`.

### Fixed — `estate.ddl`'s dialect map corrupted arithmetic

It rewrote `+` to `||` for PostgreSQL. **`+` is both concatenation and
arithmetic**, so `f.deal_id * 2 + 1` became `f.deal_id * 2 || 1`, which
PostgreSQL refuses (*operator does not exist: integer || integer*). Guarding on
the spaces does not help — the arithmetic has spaces too.

The source is now ANSI (`||`) and the map converts **towards** T-SQL, because
`||` is never arithmetic and so says exactly one thing. Reported by the
estateforge session; **no module body here had arithmetic, so the defect was
latent and every test passed**. One now carries `f.deal_id + 100000`, so the
live PostgreSQL tier refuses the estate outright if the map is turned back.

The SQL Server *procedure* path emitted the raw body, skipping the map — the
mirror of the same defect, in the one branch with no conversion at all.

### Added — `discovery.modules` takes a schema filter

`scan` took catalog/schema/table patterns; `modules` took only `source` and
returned every routine in the database. Measured on a fresh PostgreSQL 17 with
an 11-table estate: **119 rows, 114 of them `vector_*`**, because pgvector lives
in that machine's `template1`. The pattern is **bound, not pasted**. SQLite
**refuses** a filter rather than ignoring it.

### Changed — a scan no longer fetches every system column to discard it

Measured on SQL Server 2025: `%` returns **10,006 columns of which 9,927 are
`sys` and `INFORMATION_SCHEMA`**. **PostgreSQL pays it too** — 2,278 of 2,679
here — because psqlODBC filters *tables* server-side and not columns.

Columns are now fetched one schema at a time, from the schema list the *table*
scan just produced, so nothing it found can be missed. **The table scan's `%` is
untouched**: it is the fix for psqlODBC's search-path defect, and narrowing it
reintroduces a complete-looking answer missing most of the database. Same
answer, measured identical before and after on both databases.

The risk is losing a schema, so the single-`%` form is the oracle. Note
`run_discovery`'s fixture is single-schema and passes on a split keeping only
the first — the check that bites lives in the estate's live tier, which spans
four, with a control asserting it does.

### Added — `notation`: a textual form that keeps every gBASIC type

`notation.to_text(value)` / `notation.from_text(text)` / `try_from_text(text)`,
a pure-gBASIC library.

**The gap the other three serializers leave.** `encode` is readable and refuses
a date, money, a duration or a file; `serialize` keeps every type and is opaque
binary. Neither can be reviewed by eye — and a business record is mostly the
values `encode` refuses.

```
{
  id: 4471,
  issued {date}: "2026-03-15",
  customer: { name: "Ada Lovelace & Co.", account: "ACME-0042" },
  prices {USD}: [ "19.99", "3.459", {JPY}: "500" ],
  total {USD}: "47.06",
  terms {duration}: "30 days",
  paid_at: nothing
}
```

**The type tag goes on the key side**, which is not a preference: both brace
positions already mean something in gBASIC and they differ — before the
separator is `x {date}= "…"`, *this value is of this type*; after the value is a
comparison lens. So `issued {date}: "…"` is the language's own typed assignment
with a colon where the equals goes. Measured, the key-side form also costs **0
grammar conflicts** where the value-side form costs 1.

**A tag on an array is a default its elements may override**, cascading into
nested arrays and stopping at a record — because a record's fields are named and
each can tag itself. The document root is a record or an array.

**Version 1 discards comments**, deliberately: preserving them is an API fork,
not a detail, and the ordinary loop — generate, review, read back — loses
nothing.

**Money comes from `money.text`, not `string`.** `string` rounds to the minor
unit, so a sub-cent price of 3.459 renders 3.46 and an encoder built on it would
round-trip 3.46 to 3.46 — self-consistently wrong. Only comparing against the
original catches that, and the fixture does.

**Every refusal names a line and a column**, and two name the mistake the way a
person would describe it: a missing separator reports `expected ',' or '}'`
rather than sending someone hunting for a brace that is exactly where they left
it, and a trailing comma is named as one and located at **the comma**, not at
the closer that tripped over it.

Three defects the round-trip tier found while it was being written, none
visible by reading: a **nested array's default was computed and then dropped**
(a matrix of dates came back as plain strings); a **re-raise issued while
`on error goto next` was still armed vanished**, because the frame caught its
own raise and every refusal silently stopped refusing; and a **raw NUL
round-trips perfectly**, so nothing forced the escape until the tier asserted
the file contains no raw control byte rather than merely that the value
survives.

### Fixed — a record field name is counted bytes, like every other string

`docs/reference.md` has promised since the type was written that "any byte —
including NUL — is valid content". PLAT-NUL made that true of string *values*
and stopped there; a field **name** was still a C string, and a dynamic key is
the one place a program puts arbitrary bytes into one.

**The damage was not truncation but collapse:**

```basic
r["a" + chr(0) + "b"] = 1
r["a" + chr(0) + "z"] = 2
' before: ONE field, named "a", holding 2
```

Two distinct keys became one, the second silently overwrote the first, and both
subscripts read back the survivor. A record used as a map keyed by anything
binary lost data with nothing raised — and `decode` truncated a **legal** JSON
key containing `\u0000` the same way.

The length rides in front of the pointer, which is the trick this file already
uses twice (the string-value header, the record-field-array header) — so `name`
stays a `char *` and the ~110 sites reading it as one are untouched. A
`size_t name_len` beside it was the obvious alternative and is worse: two
field-construction sites `realloc` their array and set every member by hand, so
a new member would read back as garbage rather than zero.

Fixed across every route a name travels: storage and lookup (including the hash
index, whose hash and compare were both length-blind), `keys`, `has`,
`remove_key`, `merge`, copy-on-write detach, `encode`/`decode`, and **both ends
of the actor boundary** — where the wire format had carried the length all
along, so an actor transmitted the right bytes and truncated them on arrival.

**Where a name reaches something that genuinely cannot hold a NUL it is now
refused rather than truncated.** An HTTP header name and a known option name
were validated with `strcmp`/`strlen`, so `"host\0anything"` compared equal to
`"host"` and was accepted as an option nobody had declared — and the header
line was then built with `snprintf("%s")`, writing only the part before the
NUL. Fixing storage alone would have *moved* the truncation rather than
removing it.

Eleven sites in `src/modules/` were missed by the first sweep and found by a
crash — `free()` on a header-prefixed pointer — which is the standing lesson of
PLAT-NUL applied to itself: a sweep that stops at `src/*.c` is not a sweep.

### Added — `chart`: an ordinal x, formatted axis labels, identifiable marks

The three asks in gdash's chart report, after six phases of using this library
on a real dashboard.

**A categorical x drew nothing, silently.** A text x column reached
`_plottable`, which answers `unknown` for anything that is not a number — so
every point became a gap and the renderer produced a **complete, plausible
chart of an empty result set** from a frame that was full: axes, gridlines,
fourteen text elements, and the "no data" note. `bar` handled the same column
correctly all along, which is what made it a trap rather than a documented
limit: moving one visual from `bar` to `line` lost the data and said nothing.
And "revenue by month", whose x is almost always a period *label*, is the
commonest dashboard chart there is.

`line`, `area` and `scatter` now place a non-numeric x at **the same band
centres `bar` uses**, so a line and a bar of the same frame line up column for
column. A mixed column is refused in both directions. A **repeated category is
allowed here and still refused by `bar`** — a bar would have to invent a sum
for the second row, a line invents nothing, and refusing would block a
categorical scatter. `x_min`/`x_max` on a categorical axis are refused rather
than ignored.

**Axis labels can now agree with the numbers beside them.** `x_prefix` /
`x_suffix` / `x_decimals` / `x_scale` and the `y_` equivalents. `_scale` is
display only and moves no geometry — it is what makes a fraction readable as a
percentage without charting a different number. An explicit `decimals` means
*fixed* places, since `$4,000` from `y_decimals: 2` is a setting that appears
not to work.

**`mark_keys: true`** puts `data-series` and `data-key` on each data mark —
bar rects, pie slices, line and area paths, point circles, heatmap cells,
histogram bars. Attributes are markup, so the core stays static and JS-free.
**A legend swatch is not a data mark and never gets one**: matching on DOM
order is reliable only until a legend adds rects, which is the ambiguity this
removes. Off by default, so every existing golden is byte-identical.

**An unknown option is now refused by name**, with a near-miss hint: `ylabel`
reports "did you mean 'y_label'?". `options()` merged whatever record it was
given, so a misspelling was accepted and did nothing. Every call site in this
tree passes only real keys, so it is a pure tightening; the check runs in
`render` too, so a hand-built spec cannot smuggle a typo past.

Tested as differences rather than as pictures, because the defect this starts
from *was* a plausible picture: the same series over a numeric x and a
categorical x must draw the same number of marks, and a line's markers must sit
on the bar's band centres. gdash's own test asserted `contains(svg, "<svg")`,
which an empty frame satisfies. Ten perturbations proven red.

### Added — the ODBC suppression file is now backed by a committed probe

`tests/odbc_driver_probe.c`, and a tier in `run_odbc.sh` that keeps
`tests/odbc.supp` honest in both directions.

`discovery` made the four ODBC **catalog** calls the first time anything did,
and MariaDB's driver reads an uninitialised value on every one of them. The
file's own rule is that a suppression is reproduced from plain C, with no
gBASIC in the stack, *before* it is written — but until now that isolation was
done by hand and thrown away, so the claim was true when made, unverifiable
afterwards, and unrepeatable on the next driver version.

A suppression file rots two ways and the ordinary valgrind tier sees neither:
it can stop **matching** (a driver upgrade moves the frames, and every suite
sharing the file goes red for something that is not a gBASIC defect), or it can
start matching **too much**.

**The load-bearing half is the second, and it is a control.** The probe's
`--dirty` mode hands `SQLTables` an unwritten stack buffer — a caller's defect,
deliberately — and it must **still be reported** with the suppressions in
force. Measured, and better than expected: a caller's uninitialised data
surfaces at `strlen (vg_replace_strmem.c)`, valgrind's own interceptor
*outside* the driver, so an `at: obj:*/odbc/libmaodbc.so` anchor cannot match
it. A blanket entry is proven red against exactly that.

The "still matches" half **says when it has nothing to match** rather than
passing vacuously, since on a clean driver it asserts nothing.

Three defects in the probe itself, each measured rather than reasoned:
`drop table if exists` is refused by FreeTDS; a **failed statement poisons a
FreeTDS connection**, so speculative cleanup runs on a connection of its own;
and **`SQL_NO_DATA` is success for DDL**, which FreeTDS returns — treating it
as failure is what produced "create table failed with no diagnostic", no
diagnostic because there was no error. Verified on all four drivers, twice each.

### Fixed — `run_valgrind_policy`'s tripwire had a blind spot

Its regex required `valgrind` to follow only `if` and environment assignments
**from column one**, so the first draft of the tier above — `vgp() { valgrind
... ; }` — went straight past it. It anchors at any command position now, and
requires an argument-looking token after the word, because `printf 'SKIP
(valgrind unavailable)'` appears in a dozen suites and a tripwire that fires on
prose is one somebody turns off.

### Added — `discovery.lineage`: where THIS column came from, across hops

`discovery.statements`, `discovery.derivations` and `discovery.lineage`.

`trace` and `impact` answer at the level of **objects**: this procedure reads
that table. That is one level too coarse for the question people ask. Against
the estate, four hops back from a report:

```
warehouse.rpt_volume_net.total_volume  <- [warehouse.fact_volume.avail_after_pvr]
      via rpt_volume_net        : sum(avail_after_pvr)
warehouse.fact_volume.avail_after_pvr  <- [stg_deal.gross_vol_mmbtu, stg_deal.pvr_pct]
      via p_build_fact          : s.gross_vol_mmbtu * (1 - s.pvr_pct)
warehouse.fact_volume.avail_after_pvr  <- [warehouse.fact_volume.gross_vol_mmbtu]
      via p_restate_fact        : gross_vol_mmbtu * 0.97
warehouse.stg_deal.gross_vol_mmbtu     <- [trading.deal.gross_vol_mmbtu]
      via p_load_stg_deal       : d.gross_vol_mmbtu
origins: trading.deal.gross_vol_mmbtu, trading.deal.pvr_pct
```

**A procedure body is not one statement**, and that is where the ETL lives.
Splitting one is not a solved problem — T-SQL makes the semicolon optional — so
the rule is about verbs at bracket depth zero, with four exceptions each of
which was a wrong answer before it was an exception (a MERGE arm, a MERGE owning
its arms, the select that feeds a write, and a CTE).

**Pairing an output column with what fills it is the whole difficulty** for an
INSERT: the names are on one side of the statement and the expressions on the
other. It is positional, and the two shapes that cannot be paired — a count
mismatch, and no column list at all — are reported rather than guessed. Both
yield a perfectly ordinary set of expressions *with the wrong names attached*
if paired anyway. `lineage`, which has a catalog, settles the ordinal case by
the same rule the database applies; each derivation records **how** it paired
(`positional`, `assignment`, `select`, `ordinal`, `refused`) as a field rather
than as prose a caller would have to sniff for.

**A `#temp` table is a hop, not a dead end.** `select ... into #tmp` then
`insert ... select ... from #tmp` is how a great deal of real ETL is written,
and a temp table is never in a catalog. The statement that fills it is what
says which columns it has; the resolution is confined to the module that wrote
it; the id carries `::` so it cannot be mistaken for a catalog id; and
`intermediates` names every local object a walk went through.

`lineage` will not guess (an ambiguous source is `unresolved`, by name), does
not assume one writer per column, and does not assume the graph is acyclic. A
**view is the writer of itself**, which is the only reason a report's number can
be traced past the view it was read from. A column filled **from a constant** is
a step with an empty source list — a different fact from having no writer, and
one of the commonest reasons a number is wrong and nobody can see why.

The estate declares the answer (`spec().column_lineage`, `lineage_origins`),
written by hand when it was designed; `lineage` derives it from the module
bodies alone. `estate.catalog(spec, source)` lets that comparison run with no
database at all.

### Fixed — two defects in the SQL reader, both found by trying to *resolve*

- **A numeric literal was read as a column name.** Digits are legal inside an
  identifier, so `0.97` arrived as the three tokens `0` `.` `97`. `_sources_in`
  had been reporting `1` as a source column of `x * (1 - y)` since it was
  written — harmless until it became an entry in the `unresolved` list, which
  is the one field a caller has to be able to trust.
- **`cast(x as int)` truncated the expression** and named the output column
  `int`; only a depth-zero `as` is an alias.

An UPDATE and a MERGE now report their target as a **read as well as a write**:
`set x = y * 0.97 where status = 'A'` takes both `y` and `status` from the target
itself, and reported as a write alone a restatement looks like a module with no
inputs. A DELETE is deliberately unchanged.

### Changed — the SQL reader is tested without a database

`tests/discovery_sql_test.bas` runs **before** the ODBC driver gate. The parser
was previously exercised only from inside the catalog fixture, so on a machine
with no driver the whole of it was skipped along with a connection it did not
need.

### Added — `discovery.explain`: why two same-named columns disagree

`discovery.projection`, `discovery.predicates` and `discovery.explain` — the
increment that answers the question the library exists for. Two reports both
show a number called `total_volume`, they differ, and today that costs someone
a day of manual research. Both are correct; what is wanted is where the
derivations parted.

Against the estate:

```
shared ancestor: warehouse.fact_volume
  - the expression differs: sum ( gross_vol_mmbtu ) versus sum ( avail_after_pvr )
  - only the second narrows on -- where: status = 'ACTIVE'
```

**The estate records the same answer in prose, written when it was designed;
the explanation is derived from the SQL alone.** Agreement between two
independently written statements is the oracle, and both fixtures assert it.

**The predicate is part of the lineage, not metadata about it** — a `where`
clause is the reason two numbers differ, so `where`, `having` and join `on` are
all captured.

Three decisions: **string literals keep their contents** (never read as object
names, but in a predicate the literal *is* the explanation — `status =
'ACTIVE'` answers the question and `status = '...'` does not); **`select *` is
reported, never expanded**, since expanding it needs a shape the function was
not given; and **differences only, with the control that two identical
derivations report none** — a tool that always finds a reason is
indistinguishable from one that guesses.

Three perturbations proven red. One made the fixture crash on an index rather
than report its mismatch, hiding the assertion that had already named the
problem; it is guarded now.

### Added — `estate`: a fabricated business estate whose truth is written down

`stdlib/estate.bas`, `tests/run_estate.sh`. Structure and code, not rows —
rows are what *inference* needs, and inference is not built.

**R1 is the property everything rests on: one declaration produces both the
database and the truth.** A relationship declared `enforced` becomes a
constraint; one declared otherwise leaves no trace while still appearing in the
answer key. A hand-written key drifts the first time either side changes, and a
fixture whose answer key is wrong **teaches the tool to be wrong and then
certifies it**.

The vocabulary is **real**, taken from the Enron corpus rather than invented —
`counterparty`, `enron_entity`, `gross_vol_mmbtu`, `pvr_pct`, `ctp` — because
an author's naming imagination is one of the two blind spots the design admits
to.

**The offline tier needs no database**, which keeps the gate from going quiet:
the estate *declares* what each module reads and writes, and
`discovery.references` *derives* it from the SQL without seeing the
declaration. Agreement between two independently written statements is
evidence; a golden of either alone is a transcript.

**The live tier found four defects in `discovery` within minutes**, none of
which any hermetic test could have shown:

- a view reading **another view** could not be resolved at all — only base
  tables were kept as resolution targets, so views-on-views simply did not work;
- keeping views then swept in every `sys.*` and `INFORMATION_SCHEMA.*` object:
  **23 → 656**, of which 17 were the business estate;
- **FreeTDS refuses `odbc.columns` with no table pattern**;
- **psqlODBC with no *schema* pattern silently returns only the `search_path`** —
  an estate in `trading`/`finance`/`warehouse` came back as 17 `public` tables
  **with no error**. The worst of the four, because a complete-looking answer
  missing most of the database is exactly what this library exists not to
  produce.

Traced end to end on PostgreSQL and SQL Server: four hops, three schemas,
fanning out at the end —

```
trading.deal → p_load_stg_deal → stg_deal → p_build_fact → fact_volume
                                              ├→ p_post_gl → finance.gl_entry
                                              ├→ rpt_volume_gross
                                              └→ rpt_volume_net
```

A false positive in the fixture's own first draft, worth recording: the
unenforced-relationship check matched `references trading.counterparty(id)`
anywhere in the DDL — but the *enforced* `contract.counterparty_id` emits that
same text, so an unenforced relationship was reported as constrained. It checks
the source side, inside that table's own create statement, now.

### Added — `discovery`: table-level lineage through views and procedures

`discovery.modules`, `discovery.references`, `discovery.trace`,
`discovery.impact`, plus `odbc.info`. Verified against **all four** databases,
46 checks each.

**Parse the SQL; do not trust dependency metadata.** Reported from a working
Python implementation against SQL Server, where the metadata approach failed
repeatedly and changed between versions — corroborated by
`sys.sql_dependencies` having been deprecated for exactly that. Source text, by
contrast, is retrievable everywhere.

**Parsing and resolution are separate phases**, because references are often
unqualified. `references` produces names as written; `trace` binds them using
the catalog and the module's **owning schema** — measured on SQL Server as
`[own schema, dbo]`, and visible in the output: a procedure in `alt` reading
bare `res_probe` binds to `alt.res_probe` when both exist, and to `dbo` when
only that does.

**It is not a SQL parser and does not need to be.** It needs not to be fooled:
a `from` inside a comment or a string literal is not a table, a CTE name is not
a table, a subquery is not a table, and `delete from t` is a write. Seven
perturbations proven red, each caught by the case written for it.

**`gaps` is the load-bearing output.** Dynamic SQL is not a parse failure to
guess past — it is a hop that cannot be read. A tracer that drops it silently
produces a lineage graph that is *confidently incomplete*, which is worse than
one naming its own holes.

**A bug found by testing, worth recording because it is the failure mode in
miniature:** MERGE's `when matched then update set d.x = s.x` emitted a written
table called **`set`**. A phantom object in a lineage graph is reported with
exactly the same confidence as a real one. A keyword is now never a name.

**And a driver limitation invisible until a whole-schema scan was attempted:**
FreeTDS refuses `odbc.columns` with no table pattern, where the other three
honour ODBC's "absent means any" — so that path was broken on one database and
green on three. `scan` passes an explicit `"%"`.

### Added — `discovery`: what a database estate says about itself

`stdlib/discovery.bas`, `tests/run_discovery.sh`, `docs/discovery_design.md`.
The first increment: **declared facts only**.

**That is the design, not a stopping point.** An inferred relationship is the
result of a search, and a search over a 500-table estate is roughly 50 million
candidate pairs — at that width coincidences are a certainty rather than a
risk, since every `status` overlaps every other `status` and every surrogate
key is 1..N. Recipe 1's finding, one domain over. Inference arrives with a null
model or not at all, and a tripwire tier fails if it arrives without one.

**Every identity rule was measured against four drivers, not reasoned about.** A
column's identity is `(source, catalog, schema, table, column)` with **both**
qualifiers optional, because the qualifier is in `TABLE_CAT` on MariaDB,
`TABLE_SCHEM` on PostgreSQL and SQL Server, and neither on SQLite — an id built
as `schema.table` yields `.orders` on MariaDB, silently, in a library whose
whole job is identifying columns. `source` leads because one organisation
commonly runs several databases at once and two `orders` tables must not
collide.

Nullability is recorded from the numeric `NULLABLE` and explicitly **not
trusted** for inference: `IS_NULLABLE` is empty on PostgreSQL and SQLite
reports a primary key as nullable.

The fixture runs against **all four** — SQLite, MariaDB, PostgreSQL, SQL Server
— 26/26 on each, which is why the identity rules are claims rather than
guesses. Its expected values differ per database, so a golden could only ever
have pinned one of them.

**A weak assertion caught by perturbation, and worth recording.** The
ordinal-order tier did not bite: removing the sort entirely left every live
check passing, because the driver returns columns in ordinal order and `keys()`
returns them in insertion order, so the two agree by accident. It now asserts
the *contract* against a hand-built catalog whose columns are inserted
backwards. Three perturbations proven red.

### Fixed — psqlODBC reports booleans as text, and `"0"` is true in gBASIC

Found by running the ODBC suite against **four real drivers** — SQLite,
MariaDB 11.8, PostgreSQL 17 and SQL Server — after the catalog surface landed.

Left to itself, psqlODBC reports a `boolean` column as `SQL_VARCHAR` rather
than `SQL_BIT`, so it arrives as the string `"1"` or `"0"`. That is not a type
surprise but **a wrong answer in the permissive direction**: `"0"` is a
non-empty string, gBASIC makes any non-empty string true, and `if row.is_active`
is therefore taken for a row the database says is inactive. Nothing raises.
MariaDB and SQL Server both report `bit` as `SQL_BIT` and are unaffected, which
is precisely why a suite that had never met PostgreSQL could not see it.

`odbc.connect` now warns at connect time, the same treatment FreeTDS's
`ClientCharset` already gets and for the same reason: the failure is silent, so
there is no error to attach a hint to. A warning rather than a refusal, and
rather than special-casing `TYPE_NAME = "bool"` in the reader — the driver said
varchar and we returned a string faithfully, so the fix belongs in the
connection string the operator controls. Asserted as a difference with two
controls: silent once `BoolsAsChar=0` is set, and silent on the three drivers
that get it right.

**Also fixed: the suite could not run against PostgreSQL at all.**
`odbc_test.bas` declared `datetime` and `bit` columns — the portable spelling
for SQL Server, MariaDB and SQLite, chosen because on SQL Server `timestamp`
means *rowversion*. PostgreSQL has no `datetime`, and its `bit` is a bit-string
rather than a boolean. The runner now supplies both spellings; defaults leave
every existing invocation unchanged.

**Measured facts now recorded in the reference**, all of which a multi-source
tool must carry: the qualifier is in `TABLE_CAT` on MariaDB and `TABLE_SCHEM`
on PostgreSQL/SQL Server and neither on SQLite; the same `varchar(20)` reports
`DATA_TYPE` 12 on three drivers and -9 on MariaDB (and both PostgreSQL drivers
agree on 12, so it is not an ANSI/Unicode split); `IS_NULLABLE` is empty on
PostgreSQL; and SQLite reports a primary key as nullable, which is wrong.

Suite results: SQLite 42, MariaDB 41, PostgreSQL 42, SQL Server 43 — 0 failed.
The catalog fixture passes 23/23 on all four.

### Added — `odbc` catalog: what the database says about itself

`odbc.tables`, `odbc.columns`, `odbc.primary_keys`, `odbc.foreign_keys` over
`SQLTables`/`SQLColumns`/`SQLPrimaryKeys`/`SQLForeignKeys`. The first
groundwork for the discovery library.

**Read through the driver manager, not `information_schema`**, and that choice
is the whole point. `information_schema` is a dialect matrix — Postgres, SQL
Server and MySQL each spell parts of it differently and SQLite has none of it —
while ODBC normalises these four calls across every database with a driver,
which is the argument this module was built on. **One organisation often runs
several databases at once**, so a catalog read that works against only one of
them cannot describe the estate at all.

They reuse `odbc_rows_from_statement`, so every type and exactness rule already
governing a query result governs these too — a catalog row is an ordinary
record.

**The column names are the driver's, not ours.** ODBC specifies them
(`TABLE_SCHEM`, without the A), so the raw names *are* the portable interface;
renaming here would add a mapping that can drift while discarding a driver's
extra columns. Friendly names belong to the library above, the same split
`ldap` and `smtp` follow.

**An absent option means "any", not "empty"** — ODBC distinguishes a NULL
pattern from `""`, and conflating them returns nothing on a database that
qualifies its objects.

A defect the fixture caught in the first draft, and it is the "reports the
wrong cause" class: `odbc_connection_from_value` already raises "odbc
connection is closed", and the new code raised "expects an odbc connection"
over the top of it — false, about a value that *is* one. Now it lets the true
message stand.

Two perturbations proven red. The load-bearing one is the **filter**: with
`table` ignored, `cat_orders`' columns are all still present, just with every
other table's mixed in — a result that still looks exactly like a catalog. Only
asserting that a different table gives *different* columns catches it.

**Verified hermetically only, and that is weak evidence** — SQLite is
dynamically typed and its driver cannot reveal what a real server reports.
`GBASIC_ODBC_CONNECTION` runs the same fixture against SQL Server or MySQL,
which is where this earns its keep; that run has not happened yet.

### Added — warning `2107`: a write to a `for each` element that nothing reads

The loop variable is a copy, so `item.x = 1` with nothing reading `item`
afterwards is discarded when the iteration ends — **silently**, which is the one
failure in this language that produced no diagnostic at all.

**The discriminator is not the assignment, it is whether the value is read
again**, and that is the whole design. Writing to the element is legitimate and
ordinary: `row = normalise(row)` then `print row.name`, or `row.label =
tag(row)` then `send(row)`. A syntactic "you assigned to a loop variable" rule
flags both — which is exactly the shape that got the blind-shadow warning built,
measured at 287 false positives across 103 files, and reverted. A write nothing
reads cannot affect anything under any semantics, so only that is reported.

**Measured before building:** 3 writes to a for-each variable exist across
`stdlib`, `examples` and `tests`; the rule fires on exactly 1 — the fixture that
demonstrates the discard — and the correct write-back idiom stays silent
*without being special-cased*, because `list[i] = item` reads `item`.
**Re-measured after building** by running every example and test: **0 false
positives**.

Deliberately conservative, erring towards silence: it compares source positions
rather than doing dataflow, so a read on any later line suppresses it, a
`goto`/`gosub`/label in the body suppresses it (source order stops implying
execution order), and an unmodelled construct suppresses it. A missed dead write
costs nothing; a false one costs the channel's credibility.

Affordable only because the index form shipped the same day: the message names a
remedy that exists rather than describing one. The fixture's own control carries
`on warning ignore`, which doubles as the test that the opt-out is real — a
diagnostic whose own suite cannot silence it is one that would have to be
weakened instead.

Two perturbations proven red: the read check removed (all four legitimate
controls go red at once) and the warning disabled.

### Added — `for each item, i in list`

The element **and** its position, 0-based. `tests/run_for_each_index.sh`.

**The semantics did not change, and deliberately.** gBASIC has no references,
so a loop body cannot write through the element variable — `item.x = 1` mutates
a copy and is silently discarded. The question was whether to add references.
The answer is no, for three reasons that are load-bearing rather than
theoretical: an actor is `fork`+`exec`, so a reference cannot cross `spawn` and
the whole worker-pool architecture depends on values shipping; `encode`
totality is what lets an `agent` run sit in a store between HTTP requests, and
references admit cycles, which kills that property; and no library in this tree
currently has to reason about aliasing. Copy-on-write already means passing is
O(1), so the value model is not costing performance either.

**Measured before building anything:** assigning to a `for each` variable
appears **exactly once** across `stdlib`, `examples` and `tests`, in
`examples/array_cow_test.bas` — the fixture that asserts the semantics. So the
fix is to make the *correct* idiom cheap rather than to make the incorrect one
work: `list[i] = item` is an lvalue **path**, and paths write in place.

**Writing to the array while walking it is safe**, and that is what makes a
single-pass rewrite expressible. Iteration is over a snapshot — the array
expression is evaluated once and a write detaches the variable's store through
copy-on-write — so the walk sees the entry values and appending inside the loop
does not extend it. Stronger than Python, where mutating during iteration skips
elements, or JavaScript, where it can loop forever.

Both spellings take the index (`for each x, i in` and `for x, i in`). The
element and the index may not share a name — neither binding is wrong alone, so
nothing would raise; the index would simply overwrite the element and the body
would read a number where it expected a record. Refused at parse time.

**Bison still reports zero conflicts**, measured before and after. That is not
decoration: this project rejected `IDENT expression` as a statement form over 4
measured conflicts, and `IDENT COMMA IDENT` in a `for` head is exactly the
shape that could have collided with the counted loop.

Four perturbations proven red, each caught by the tier written for it — the
index never bound, the duplicate-name refusal removed, the write-back dropped,
and `index_name` never freed (which is PLAT-OPTPARAM's lesson: an unfreed
parser field turned 22 suites red on their own valgrind tiers).

### Added — `otp`: one-time passwords as a second factor

`stdlib/otp.bas`, `tests/run_otp.sh`, `docs/otp_design.md`. RFC 4226 (HOTP) and
RFC 6238 (TOTP), with `hmac_sha1` and `base32_encode`/`base32_decode` beneath
them.

**gBASIC owns the factor rather than delegating it.** Handing the second factor
to an identity provider is right for an organisation that has one, and not
every organisation does — a capability that only works for Active Directory
shops is not a platform capability. The identity *source* stays a separate
decision: `ldap` can supply the first factor, or a password table, or nothing.

TOTP first because it needs **no delivery channel** — no gateway to pay for, no
carrier to trust, nothing to be down at the moment somebody needs to log in.
Deliberately not built: **SMS** (SIM-swap; NIST-deprecated) and **WebAuthn**,
which is the only phishing-resistant option and needs ECDSA P-256 verification
and a CBOR decoder, neither of which this tree has.

**None of the defects this prevents are cryptographic, and every one ships
looking correct.** Replay is the one made structural: `otp.check` **requires**
the last counter the account accepted and **returns** the one it matched, so a
caller cannot reach the function without saying what was last used — the rule
`reasoning.finding` follows for `search.width`, because the argument easiest to
forget is the one that must not be optional. Skew is bounded at 10 steps, since
each one widens the brute-force window linearly. **Rate limiting is the actual
break** — six digits is 10⁶ — and it is the caller's, because a library cannot
hold per-account state across requests; the design says so plainly rather than
leaving it to be inferred.

**The oracle is external and published.** RFC 4226 Appendix D and RFC 6238
Appendix B, computed independently before the library existed and agreeing with
the printed tables — so the fixture asserts what the RFCs say, not what we
emitted, which matters because every defect here produces a plausible six-digit
number that no golden could be reviewed against. The vectors carry their own
trap and it is exercised: the SHA256 and SHA512 seeds are **longer** than
SHA1's (32 and 64 bytes against 20), and reusing the SHA1 seed for all three
gives wrong answers whose correction gets applied to the code instead of the
seed. The `t=20000000000` row is not decoration either — the counter reaches
666666666, past what careless 32-bit packing would hold.

Four perturbations proven red, each caught by the tier written for it: the
replay guard removed, skew ignored, the seed reused across algorithms, and
base32 accepting an out-of-alphabet character.

`base32_decode` answers **`unknown`** for input that is not base32, never `""`
— the two are different answers. It accepts lower case and whitespace on
purpose: a secret is transcribed by hand and displayed in spaced groups, so
refusing that noise turns a usability problem into a lockout.

### Added — `mcp` consuming: gBASIC as an MCP client

`mcp.connect` / `tools_of` / `call` / `disconnect`, over both transports
(`docs/mcp_design.md` §6, `tests/run_mcp.sh`). Publishing hands a toolset to
somebody else's agent; this lets ours call somebody else's tools.

**The declaration is checked against the server at connect time.** A spec's
`expect` list names the tools the caller relies on, and connecting to a server
that does not advertise one fails *there* — not at the first call, hours later,
inside whatever the agent happened to be doing. A malformed spec is refused
before anything is launched, so a load-time mistake and a connect-time
disagreement stay distinct diagnostics.

**A remote result is the same shape as a local one** — `mcp.call` returns the
tool-result part `tools.dispatch` returns, so nothing downstream can tell a
remote tool from a local one. A protocol error from the far end becomes an error
*result*, because from the caller's side "that call did not work" is one outcome
however the server phrased it; the message says which it was.

Tested **gBASIC consuming gBASIC** over both transports, 20 checks. That needs
nothing external and exercises the whole round trip, and it cannot see a
protocol disagreement both halves share — stated in the design rather than
papered over.

**`via: { mcp: ... }` in a tool entry is deliberately not built**, and that is a
decision rather than a deferral: it would make `tools` load `mcp`, so every
program holding a toolset would carry the client whether or not it consumed
anything. The same thing is two lines in the application.

### Added — `process.write`, `process.close_stdin`, `stdin: "pipe"`

`process.start` handed back a live child you could only *listen* to, which is
enough for a command and not enough for a conversation — and a stdio MCP
transport is a conversation. Opt-in, because the default is inheritance and
inheritance is what a shelled-out command usually wants; the default is
unchanged.

The write pipe is **blocking**, unlike the read pipes: a partial write leaves
the caller holding half a message with no framing to resynchronise on, and every
caller would otherwise write the same retry loop. A child that has closed its
stdin or exited is reported as a **short write, not a raise** — for a
conversation that is an ordinary outcome, and `process.poll` can say why.
`tests/native_platform/plat_proc_stdin.bas`, 13 checks including that the
default still inherits — and that **a NUL is content**, since PLAT-NUL's
standing lesson is that a truncation defect found in one place is evidence
about every place that reads a string, and this is a new one.

### Added — a top-level statement beside a `program` block now warns

Warning `2106`, source `dead code`, once at the first such statement.

When a program block exists the top level is read only for *declarations*; an
ordinary statement out there does not run, and nothing said so. Building the AI
stack this was hit three times in one day, the worst being a top-level
`watch(inbox.messages)`, which registered nothing — so every worker reply went
undelivered and every conversation hung, with the symptom pointing nowhere near
the cause.

Measured before shipping: of 420 files in this tree with a program block, **four**
have a top-level statement, and one of those exists to assert exactly this
behaviour. A warning rather than a refusal because the program still runs
exactly as it did, and `watch` in particular cannot simply be hoisted with the
declarations — a watcher fires on registration and would run its body before
anything it reads was assigned.

### Fixed — two documentation allowlist entries that had quietly come true

`tests/run_stdlib_docs.sh` exempts a handful of names that are written as calls
while deliberately not existing, each with a reason. `llm.embed` and
`fake.plant` had both **shipped** while their entries still read "not shipped"
and "not built" — false statements in the file whose job is catching false
statements, printed as ok lines on every green run, guarding nothing.

Struck, and the suite now has a **negative control on its own allowlist**: an
entry naming a function that the stdlib defines fails, telling you to strike it.
Proven red.

### Added — Steward: the reference application's first slice

Step 8 of the AI reference proposal, and the **skeleton** its Part 3 item 13
asked for before more phase documents were written.
`examples/steward/steward.bas`, `tests/run_steward.sh`.

One route per thing a user does, a conversation held as a value between HTTP
requests, model calls and tool calls dispatched to the same worker pool, and an
approval that arrives minutes later on a different request. It answers from
recorded fixtures, so it runs with no network and no API key.

**One pool for both kinds of work**, which the skeleton settled and the design
had not: a model call is simply another thing that blocks, and the pool exists
for things that block. The non-streaming case therefore needs no `llm.start`/
`poll`/`read` at all. `tools.serve` handles only tool calls, so the worker loop
is written in the application — over the same `tools.dispatch`, so dispatching
still has one definition even though the loop does not.

**Both defects it found were invisible to every layer's own suite**, which is
the argument for building it:

- `if req.headers["x-user"] = ""` **let an unauthenticated request through**. A
  missing record key reads back as `unknown`, and `unknown = ""` is false, so
  the application answered 202 to a request carrying no identity at all and
  created a run for nobody. Nothing raised. That is the shape of a real
  authentication bypass, and the suite's AUTH tier exists for it.
- **A top-level `watch` registers nothing when a `program` block exists**, and
  says nothing about it — so every pool reply went undelivered and every
  conversation sat in `calling_model` forever. It cannot simply be hoisted the
  way `load` is: a watcher fires on registration, so hoisting would run its body
  before anything it reads is assigned. What is missing is the diagnostic.

Both are recorded in `DOGFOOD.md`.

The load-bearing tier is **two runs suspended at once** while the server keeps
serving a third to completion — which only works because the run is text in a
store between steps, `encode` on the way in and `decode` on the way out, on the
ordinary path rather than in a unit test. Three perturbations proven red,
including the exact bug that was made.

Also: `raw` is now excluded from `llm`'s canonical request. It holds the
provider block a part was parsed from — a transport echo, not content — and
including it made turn two's replay key depend on turn one's exact response
bytes, so a fixture could only ever be recorded as a chain.

### Added — `retrieval`: the permission filter and the ranking are one query

Step 7 of the AI reference proposal (`docs/retrieval_design.md`), with
`llm.embed` alongside.

**The defect this exists to prevent** is the obvious implementation: rank first,
then drop what the caller may not see. It fails in a way that looks like an
ordinary empty result — a user with narrow permissions asks a question, the
globally nearest chunks all belong to someone else, every one is dropped, and
they are told nothing matched. Nothing errors, and their own best matches were
never considered.

Putting the ACL predicate in the `WHERE` makes the database narrow first and
rank what remains. Asserted as a **difference** against a real pgvector: a
corpus where the three nearest chunks are ones the asking user may not see, and
they still get their own top-2 — with the control that a user who *may* see them
gets those three instead. Without the control, "the narrow user got two rows" is
equally satisfied by an ACL that does nothing.

`search` calls `query_text` rather than building the same SQL again, and that is
not tidiness: written as two separate string builds, a perturbation that changed
only `search` left the structural tier passing. Two representations of one query
drift.

`store` is keyed by **content hash**, which is what makes an indexer resumable —
a crash mid-run costs the batch in flight and nothing else. Identifiers are
validated and **refused rather than escaped**, the rule `dbframe` follows.

The suite has an offline tier that always runs, because an entirely skippable
suite is one that can go quiet; the live tiers need `GBASIC_POSTGRES_TEST=1` and
a `PGDATABASE` with pgvector. Four perturbations proven red, including the leak:
with the predicate defeated, *"a caller with no overlapping group sees nothing at
all: got 5, want 0"*.

**`llm.embed`.** Batch is the primitive. It refuses rather than guesses twice —
an embedding model is a different model from a chat model, and Anthropic has no
embeddings endpoint. And **the order is what goes silently wrong**: the API
returns rows carrying an `index` and does not promise they arrive sorted, so
read positionally every chunk is paired with another chunk's vector, the store
fills, and retrieval returns the wrong documents forever. Vectors are placed by
index, and the suite feeds a shuffled response.

### Added — `mcp`: publishing a toolset over the Model Context Protocol

Step 6 of the AI reference proposal (`docs/mcp_design.md`). Publishing only;
consuming is a separate increment.

**Two transports, one dispatcher.** `mcp.handle` turns a JSON-RPC request into a
reply and does no I/O, so the stdio loop and an HTTP `server` block are thin
wrappers over it — which means the protocol is testable with neither present,
and the transports are tested only for what a transport can get wrong. The suite
requires the same request to give a **byte-identical** reply over both, which is
not implied by both merely working.

**Run stdio under `--line-buffered`.** A desktop client launches the server as a
subprocess and waits on its stdout; block-buffered, the reply sits in the pipe
buffer while the server waits for the client's next request. That is a deadlock,
not slowness, and the suite **demonstrates** it — the same session driven twice,
every request timing out without the flag. The tier also fails if any request
*is* answered, since that would mean the transport was never buffer-bound and
the tier had been proving nothing.

**A failed tool is not a protocol error.** A tool that raises, reports a miss or
gets bad arguments comes back as a *result* with `isError` — the model asked for
something reasonable and can react. A method that does not exist, or unparseable
JSON, is a *JSON-RPC error*: the client is malformed and cannot fix that by
retrying. Collapsing the two either way produces a well-formed reply that means
the wrong thing, so both are asserted.

**The mapped principal is the leak surface.** A read-only tool published over
MCP is answered as whatever principal the configuration names, so a `principal`
may only be declared alongside a `max_groups` ceiling and the server refuses to
start when it is exceeded. A ceiling with no principal to bound is refused too.
Serving with no principal at all is legal and is the *narrowest* state — the
same argument `ldap` made for refusing referral chasing.

Four perturbations proven red.

### Added — `agent`: a conversation is a value, and the loop is a pure step

Step 5 of the AI reference proposal (`docs/agent_design.md`).

The naive design is a loop — send the transcript, take the reply, dispatch any
tool call, re-send. The **approval gate** makes that unwritable: when the model
asks to do something that changes the world a person has to say yes, they may
take a minute, the wait spans HTTP requests, and the server is single-threaded.
Nothing may block. So a conversation in progress is a record and
`agent.apply(run, event)` is a pure function returning the new run plus the
*actions* its caller must perform.

**Two structural facts came from `encode` rather than from the design.** A
toolset cannot be in the run — it holds function values — so the run keeps
`tools.schema(ts)`, ordinary records which carry `mutates`, exactly what the
approval decision needs. And `expires_at` is a **number**, because `encode`
refuses a datetime too. Both are the rule §1.8 already stated for the live
model handle, reached from the same place: a run that cannot be stored is not a
run.

The load-bearing tier is **storage**: a run must survive `encode`/`decode` and
behave identically, asserted as a difference between the original and the
revived run — "it encodes" alone is satisfied by a run that encodes and then
steps differently.

**A declined call is an answer, not an error.** It appends a tool-result part
marked `is_error`, naming who declined, so the model is told in the transcript
and can say so or propose something else.

Purity is asserted **structurally**, by reading the function's body, because a
behavioural test cannot notice a clock read that happens to return the same
value twice — and the perturbation proving it is a single added `epoch(now())`,
caught by that tier and no other. One thing came free: a gBASIC record is a
value, so `apply` cannot mutate its caller's run even by accident.

Named `apply` rather than `step` because `step` is a keyword (`for i = 1 to 10
step 2`) — the same wall `new` and `stop` put up elsewhere — and because
`lending.apply` and `credit.apply` already mean "fold an event into a state".

### Added — `llm`: a canonical transcript, and replay keyed by request

Step 4 of the AI reference proposal. Two additions, both required before an
agent loop can exist, and both testable entirely offline.

**A message is not `{role, content}`.** After a tool call the assistant turn
carries text *and* tool-call parts, and providers shape those differently —
Anthropic nests blocks inside a user turn, OpenAI gives a tool result its own
`tool` role and puts the arguments in a JSON *string*. Until now the transcript
**was** the provider's shape, so a conversation built for one could not be
replayed against the other. The canonical shape is `{role, parts}` with
`llm.text`, `llm.tool_call` and `llm.tool_result`; `llm.to_wire` translates and
`llm.from_response` parses back. Every part keeps `raw`, the provider block it
came from, because an assistant turn must be echoed verbatim for tool-call ids
to line up. A provider-shaped message passes through untouched, so existing
programs keep working.

The suite asserts that **one transcript produces two different wire shapes** —
a translator emitting one shape for both satisfies every check that names a
single provider, and one of the two providers would then reject it.

**Keyed replay.** `llm.offline(m, dir)` returns one fixed file for *every*
request: enough for a single turn, and unable to replay a conversation, since
every turn gets the same answer. That is asserted as the control rather than
claimed — the same two turns through `offline` get the same answer, and through
`replay` get their own.

The key is a canonical rendering with **sorted keys**, so it does not depend on
the order a caller built a record in, and it is computed from the *canonical*
request rather than the wire body, so a conversation recorded against one
provider replays against the other.

Both failures the design names are fixed and asserted as differences.
`llm.with_volatile(m, ["system"])` answers the first — a system prompt carrying
today's date otherwise never matches — with the control that a change *outside*
the volatile path still does not match, so it is the declaration doing the work
rather than the hash ignoring things. And the occurrence index is the **retry
attempt**, which answers the second: a retried request replays the *second*
recording, or retry logic is untestable. The retry loop already counted
attempts, so this needed no state outside the call.

**The hash is only a file name** — 32-bit FNV-1a, written in the library because
`crypto` needs libcrypto and this library's whole test story is dependency-free.
A collision would silently serve another request's answer, so each fixture
records the canonical text it was made from and replay refuses a mismatch.

Five perturbations proven red. **Rebaselined**: five `negative_llm_*.err`
goldens, all line-number shifts from inserting code into `stdlib/llm.bas`, no
behavioural change.

### Added — `web.configure`: deployment settings for a declared server

A `server` block's head options are literals, so a worker count could not come
from configuration. Reported from a real application.

**The head stays literal, and for the real reason rather than the stated one.**
The refusal said "so the block stays statically checkable". Measured: of the
seven head options **none** has its value read by a parse-time check — only the
*site* option `host` does, to refuse two sites claiming one name. The binding
reason is *when*: `server_register` is in the pre-registration set, so a block
is materialised before anything runs and `workers: n` would read an unassigned
`n`. So the fix is a second door, not a looser head.

`web.configure(sv, settings)` returns **another declaration**, which is why it
is not an argument to `serve`: `web.routes`, `web.dispatch` and the outline all
keep working on the configured value, and configuring twice composes. Which
options it admits is derived rather than chosen — an option may be overridden
exactly when no parse-time check depends on its value, which is all seven head
options and not `host`.

**A correction to how this was first described.** The record could already be
written directly (`app.options.port = ...`), and the reference documented it, so
the gap was never "there is no way". But that path validates **nothing**:
`app.options.workesr = 4` is accepted in silence, creates a field nothing reads,
and leaves the server on the declared value. The suite asserts both halves,
because "configure refuses a typo" alone is satisfied by a function nobody
needs.

**And the refusal named a remedy that did not exist.** It said computed
configuration "belongs to `webserver.listen`" — true for `port`, `address`,
`timeout`, `cert` and `key`, and **false for `workers`**, the one option a
deployment hit first: `webserver.listen` binds one socket and has no worker
count at all. One message served both option tables, which is how it came to be
wrong for exactly one of them; head and site now give different, accurate
remedies, asserted as a difference.

A worker count is validated where it is **used**, so a literal `workers: 0` in
the head meets the same rule as a configured one; it previously served
single-process without a word.

The admitted options now live in two places — `head_options[]` in
`src/frontend.c` and `web.head_options()` in `stdlib/web.bas` — which is the
drift hazard `tools` exists to prevent one library over. A tripwire tier reads
both and requires them identical.

### Added — `tools`: one declaration of what a model may call

`stdlib/tools.bas` (`docs/tools_design.md`). The **extraction** of what
`llm.bas` already does, and it exists because three things about that shape do
not survive contact with an agent.

**The schema and the validator were two hand-written things.** `llm.tool` takes
a JSON-Schema record *and* a function, and nothing checked they agree — the
schema could tell the model `id` is required while the function read
`customer_id`. Now `params` is the declaration, `tools.schema` derives what the
model is told and `tools.dispatch` validates against the same thing. The suite
drives dispatch **from** the published schema, so a `required` the model is
shown must be one dispatch refuses without, and a type it names must be one
dispatch rejects a wrong value for.

**A raising tool killed the run.** `llm.bas` documents that a tool "must not
raise", which was true when it was written — a raise could not be caught at
all. PLAT-ERR changed that and the rule outlived it; measured, a raising tool
still ends the whole program on that path. `tools.dispatch` runs the body under
`on error` and returns *any* failure as a result the model can read, and the
fixture asserts the second half: **the next call still works**.

**Effects are declared and published, not gated.** `reads` and `mutates` are
required — "this tool changes nothing" is a claim somebody should have to make
— and readable without opening the body. Whether a mutation needs approval is a
decision, and decisions belong to whoever is accountable for them.

Unknown fields are refused **by name**, on an entry and on a parameter: a
misspelled `describe` is otherwise indistinguishable from a deliberate omission.

### Added — `watch(inbox.messages)`: an actor reply delivered by the event loop

`receive()` blocks, which is fatal in a handler: the watcher *is* the event
loop, so a pool whose replies are collected with `receive` has moved the tool
body off the loop and then made the loop wait for it. The interpreter's one
inbox now joins the loop's `poll` set — smaller than the http case, because one
readable event on a SOCK_SEQPACKET socket is exactly one whole frame, which is
what the GI bridge's mailbox source has relied on since it was written.

A mailbox has no completion, unlike a transfer, so the program says when it is
done: `unwatch` ends the delivery and the loop exits. `receive()` inside a
watcher warns, in the same words as `http.wait`.

Together these make the whole chain run: a request handler starts a tool call
and returns, the body runs in a pre-spawned worker, and the reply arrives as an
event for a request that arrived earlier. Both handlers demonstrably return
before either answer appears.

### Fixed — the root mailbox was never closed

`ensure_root_mailbox` opens a socketpair the root actor owns for its whole life
and nothing released it, so **every program that called `self()` or `spawn`
ended with two descriptors open**. Not a new defect — an untouched
`examples/spawn_handle_passing_test.bas` reports the same two. It survived
because no suite had ever run valgrind over an actor program until
`tests/run_inbox.sh`. The lesson is about coverage rather than the leak: a tier
present in 36 suites still measures nothing about a shape none of them exercise.

### Added — `with principal`: the identity on whose behalf a body acts

`with principal(p) ... end with` and `principal()`. Step 2 of the AI reference
proposal, and general beyond it: any program that acts for somebody needs a
place to say who, and every layer below needs to be able to ask.

**No word is reserved and the grammar did not change.** It rides the
`with lock(...)` production, whose opener is recognised by position, so
`principal` stays an ordinary identifier — a variable, a field and a parameter
may all be called it. Measured: **zero new bison conflicts**, which is not
decoration in a project that rejected `IDENT expression` as a statement form
over four measured ones.

`principal()` answers **`nothing`**, never an empty record, when no block is
open: "nobody said" and "acting for a principal that carries no fields" are
different claims, and an enforcement point must be able to refuse the first.
The block takes a record and refuses anything else, naming the kind; the fields
are the application's, since a deployment with tenants and one without do not
carry the same identity.

Dynamically scoped, so a function three levels down sees the caller's answer
without any signature carrying it. Nesting shadows and leaving restores —
including on a `return`, a `goto` or a raise, so a scope never outlives the work
it was opened for.

**Two places it deliberately does not reach**, both asserted as differences
because either half alone is satisfied by something broken. An actor does not
inherit it — `spawn` is fork and exec, so the isolation falls out of the process
model — while a worker handed the record explicitly does act under it. And a
handler fired by the event loop inherits nothing even when the listener was
created inside a block, because the loop runs after `main`; a request is acted
on for whoever *sent* it, and the same handler establishing a principal from the
request works.

### Fixed — a watched transfer was cancelled when the program rebound its variable

Dropping the last reference to an `http` handle cancels the transfer. In
*waited* mode that is right — nobody could read the answer again. In *watched*
mode it is wrong: the event loop will deliver the completion and the event
carries the handle back, so the loop is an interested party.

Without a reference of its own, the natural deferred handler lost transfers
**silently**. `h = http.start(...)` inside a request watcher rebinds one global,
so the second request cancelled the first. Measured: two concurrent requests,
both handlers ran, **one answer ever arrived**, and nothing was reported. The
loop now takes a reference when a watcher on `http.events` is live and releases
it once `done` has been delivered.

### Fixed — `unique` had its own definition of equality

`unique([0, false])` returned **both** elements, and `contains` then reported
each of them present: an array `unique` had just called duplicate-free holding
what `contains` calls a duplicate. It had a separate switch requiring both kinds
to match, so it disagreed with every other route on the language's one real
coercion. What counts as a duplicate is not `unique`'s to decide differently
from `=`; it delegates now.

Found by a sweep after the third PLAT-EQ fix, on the standing rule that a defect
found in one place is evidence about every place that does the same thing.
`tests/equality_routes_test.bas` (95 checks) now asks the same question through
`=`, `contains`, `find`, `remove_value`, `consider` and `unique` and requires one
answer, with the expected answer stated by the fixture so it cannot pass by
having every route agree on the wrong one.

**And one claim was too strong.** `CLAUDE.md` said the operator and change
detection "cannot disagree". They must, on number-versus-boolean: `1 = true`,
yet a variable holding `1` that is assigned `true` **has** changed, and a silent
watcher would leave the program holding a boolean while reporting nothing. The
watcher answers a different question. Corrected in place, with the one point of
divergence and a control asserted.

### Added — `http`: requests that do not block the program

`webclient` performs one request and returns when it has finished. `http` is
the same request over libcurl's **multi** interface, so a request is a handle
that makes progress while the program does something else — the six verbs
`process` gives a child, meaning the same things: `start`, `poll`, `read`,
`wait`, `stop`, `release`. Measured, four 400 ms requests take **515 ms
together against 1,717 ms one at a time**.

**Transport is not HTTP, and the field names say so.** `transport_ok` says the
bytes arrived; `status` says what the server thought of the request. A 500 is a
transfer that **succeeded** and carries status 500; a refused connection has no
status at all. A field called `success` beside a status code gets read as "the
request worked", once, quietly — so the suite asserts the pair as a difference,
and a perturbation conflating them is caught by exactly one check.

**Readiness is delivered, not waited on.** A handle is *waited* or *watched*,
never both: `start` registers nothing, a watcher on `http.events` puts libcurl's
descriptors into the event loop's existing `poll()` — the same one the webserver
runs — and `wait` *claims* a handle so the loop does not also report it. The
loop now runs after `main` while there is anything to deliver, a live server
**or** a watched handle, where a program holding only handles used to exit. An
event carries the handle itself, so a watcher needs no table to map an id back
to a transfer.

`timeout` has no default, unlike `webclient`'s 30 seconds: a handle is the shape
a stream arrives in, and a stream meant to stay open must not be killed by a
default nobody wrote. A 30-second connect timeout always applies.

### Fixed — a raise inside a watcher was reported nowhere

A `watch(server.requests)` body that raised ended the run with **exit 1 and
nothing on stderr** — no message, no location, no way to tell a failed program
from a finished one. The fatal report runs when `main` returns, and a watcher
fires after that. Pre-existing since the watcher path was written; found
building the second caller of it. Both queues are asserted, because a fix proven
only on the new one would say nothing about the old.

### Fixed — every value kind without a comparison branch was equal to every other

```
{file}"/etc/hostname" = {file}"/etc/passwd"   ->  TRUE
{dir}"/etc" = {dir}"/tmp"                     ->  TRUE
two separately started child processes        ->  TRUE
a file = a directory = the number 0           ->  TRUE
a file > a directory                          ->  ANSWERED
```

PLAT-EQ routed arrays and records away from `eval_comparison`'s numeric
fallthrough in August; the scalar half routed strings away from it the day
before this. **Neither closed the door.** It stayed an open catch-all, and
`value_number_or_zero` returns 0.0 for every kind that is not a number or a
boolean — so every kind with no branch of its own was still inside, `file` and
`dir` among them, which are ordinary program values and not exotic handles.

**Found by adding a thirteenth kind.** The new `http` module's own fixture
asserts that two transfers are two handles, and it failed. That is the argument
for closing the fallthrough rather than adding a fourteenth branch: a new value
kind opted into the coercion silently, and did.

**Measured before changing it**, whole gate instrumented: exactly **eight**
comparisons reach the fallthrough with a non-numeric kind — 4 http, 3 workbook,
1 actor — and all eight are identity comparisons that `value_storage_equal`,
the function watchers already use to decide whether a value changed, answers
correctly. Nothing depended on the coercion, which is why it survived. Equality
now routes there and ordering refuses, naming both kinds.
`0 = false` is unchanged at 1,472 measured uses, and is the control.

### Fixed — a string is never equal to a number, and ordering across kinds refuses

`0 = "stop"` was **true**. So were `0 = ""` and `0 = "abc"`, while `1 = "1"`
was false and `1 > "stop"` *answered*. Every string became `0` at the end of
`eval_comparison`'s chain, where `value_number_or_zero` returns 0.0 for any
kind that is not a number or a boolean — so only the number zero equalled a
string, which is not a coercion anyone designed.

**It was a missing case in a uniform chain.** Every rich kind has two
branches: `array && array` beside `array || array`, and the same for record,
function, watcher, regex, gobject, gboxed, money, datetime, duration and
nothing/unknown. Eleven pairs. String had the `both` branch and no `mixed`
one. The fix is the twelfth, written in the shape of the other eleven:
equality answers, ordering raises naming both kinds. This is PLAT-EQ's defect
exactly — it routed compounds away from that fallthrough in August and left
the scalars in it.

**Measured before fixing**, the whole gate instrumented: 1,500 mixed-kind
comparisons reach the fallthrough. **1,472 are number-versus-boolean** — a
real coercion (`0 = false`), kept unchanged, and now the control that catches
an over-correction. The other **28 are number-versus-string at two sites, and
one was already wrong**: `run_xlsx.sh` counts corrupted cells with
`c.value = "#VALUE!"`, and a cell holding the number `0` compared equal to that
string and would have been counted as corrupt. It passes today only because no
cell in the fixture is zero.

Found measuring an actor pool for the AI reference proposal: a worker whose
stop sentinel was `"stop"` exited on the message `0`, and the parent hung in
`receive()` forever. The shape to watch for is `x = 0` as a test on something
that might be text — `if input("n: ") = 0` was true for any non-numeric answer.

`tests/equality_scalar_test.bas`, 26 checks, in PLAT-EQ's suite. Three
perturbations red: the fix reverted, the fix over-applied to number/boolean,
and the ordering refusal dropped. No golden moved.

### Added — `pg` reads and writes native Postgres arrays

A result column of any built-in array type arrives as a gBASIC array —
twenty-two types, each element converted by its own type under the bare
column's rules (`int8[]` and `numeric[]` elements are strings for exactness,
`NULL` is `nothing`, a 2-D array is nested arrays). An array parameter is
rendered as a Postgres literal when the statement wants an array and as JSON
when it wants JSON.

**The statement decides, because nothing else can.** `[["staff","lending"]]`
is `{"staff","lending"}` for `acl && $1` and `["staff","lending"]` for
`$1::jsonb`, and the wire text differs. So a call that passes an array
prepares and *describes* the statement first, and each array parameter is
rendered by the type Postgres inferred for its position. Every call that
worked before still works — `jsonb` columns still get JSON, an untyped `$1`
is still JSON text, records are always JSON — and the array contexts start
working, with no syntax for the caller to restate a type already written
into the SQL. Cost: 1.3× a trivial local query, only when an array is passed.

`tests/postgres_arrays.bas`, 50 checks, **with Postgres as the oracle**: an
array parameter is read back through `array_length`/`unnest`/`array_dims`, so
what is asserted is what the server parsed rather than what our reader makes
of our writer — a round trip alone passes on a matched pair of bugs. Proven
red on the pair that matters: with the backslash unescaped, `back\slash`
arrives as `backslash`, a plausible string that only the oracle and the round
trip can see. Also proven red on arrays-as-JSON-regardless (the old
behaviour) and on a bare `NULL` element read as text. Valgrind clean.

This is the item the entry below documented as a limitation, on the same
afternoon: the negative control in that suite went red the moment arrays
landed, which is how the reference paragraph got rewritten instead of
rotting. The AI reference proposal's retrieval query, `acl && $1` over a
`text[]`, now runs verbatim.

### Documented — what `pg` does with a set-valued column, measured

Postgres's native array types are **unsupported in both directions**: a
`text[]` or `float8[]` result column raises, and an array parameter is sent as
JSON text, which Postgres refuses as `malformed array literal`. This was true
since the module was written and appeared in no document and no suite. It is
in `docs/reference.md` now, beside the alternative that works on the module as
it is: a `jsonb` column takes the JSON a parameter already is ("any of these"
is a join over `jsonb_array_elements_text`), and a pgvector column arrives as
text that `decode` reads and `encode` sends back for a `<->` search.

`tests/postgres_arrays.bas` holds the reference to that, and its two "raises"
checks are a **negative control** that goes red when native arrays are
implemented — the signal to rewrite the paragraph, not the test.

Found checking the AI reference proposal
(`docs/gbasic_ai_reference_and_primitives.md`) against the tree, and worth
recording for how it went: the first reading concluded native arrays blocked
the design and put them first in the build order; running the workaround
against a real PostgreSQL 17.10 reversed that within the hour. The design's
retrieval query fails as sketched and runs with a `jsonb`/`vector` schema —
which is the schema a pgvector-backed store would use anyway.

`tools/setup_postgres_dev.sh` provisions the role and two databases for the
opt-in suites (peer auth; no `pg_hba.conf` edits; idempotent). Running them for
the first time on this machine found `run_gbasic_site_postgres.sh` **red since
PLAT-WARN shipped**: `record_post_event` returned a boolean nobody read, and
the unused-result warning failed the suite's clean-stderr check. It returns
`nothing` now. Both opt-in suites pass.

### Changed — `load` is a declaration, and the warning about it is gone

Write `load` at the top level or inside the `program` block; both are registered
before anything runs. Until now a top-level `load` never ran when a program block
existed — `load` was an executable statement and those statements are not walked
— and it warned so.

**The warning was true about the parent process and blind to a spawned actor.**
An actor is fork+exec: the child re-parses the source and runs the entry
function, never entering the `program` block. Parent and child ran *separate*
registration passes over *different* sets, and their blind spots were exactly
complementary:

| | top-level `load` | `load` inside `program` |
|---|---|---|
| parent | never ran → **warned** | ran, as a statement |
| child | ran | **never seen** |

So whichever position an author picked, one of the two processes was missing the
import — and following the warning's advice ("move it inside `program`") made the
worker die on its first qualified call while the parent waited in `receive()`.
The symptom was a **hang**, pointing nowhere near the `load`.

They now run **one shared pass**, which is the actual fix; making `load`
position-blind falls out of it. `tests/run_pre_registration.sh` pins that they
share it, structurally — the property is *there is only one pass*, and no single
program can demonstrate that, since a behavioural test proves only that two
passes agree about the case it exercises.

Three measured things make hoisting safe rather than a guess. Importing runs no
user code: `library_import_from_block` handles `USE`, `FUNCTION` and `MODIFIER`
and ignores every other statement kind, so a `library` block registers names and
executes nothing. Hoisting is idempotent: a program-body `load` is hoisted *and*
still reached as a statement, and the second import returns early at the
`used_pairs` guard. And it is **direct children only** — `load` is an ordinary
statement, so `if false then load nosuchlib` parses today
(`examples/inline_if_test.bas`) and must keep importing nothing.

One behaviour change worth naming: a top-level `load pg` on a build without
libpq used to be dead and now raises at startup. That is fail-fast rather than
`invalid function call` later, but it is a change.

The pre-registration set gains `AST_STMT_USE`, so **gBASIC Studio's STU-4B
declaration-hoisting rule must gain `load`** — the tripwire says so by name.

Four perturbations proven red. The fourth is the one worth recording: the first
version of the actor fixture used `alias_host` and `alias_dep`, and `alias_host`
*loads* `alias_dep` — so the child received the block-position library
transitively, removing that hoist changed nothing, and the tier passed against a
deliberately broken build. Each position now has a library nothing else reaches.
Red-proofing also found that the warning-model tier failed *silently* under
`set -e`, since the fixture exits nonzero when it regresses; it names itself now.

### Changed — documentation: gBASIC is no longer described as experimental

The word carried an implication the tree stopped earning: 107 test suites, 40
standard libraries, thirteen cookbooks whose every code and output block is
executed and compared byte for byte, and an `xlsx` engine measured against
15,871 real workbooks. `0.1.0` is **early** and pre-1.0 — the surface may still
move — and that is what the README, tutorial and reference now say.

**Two things keep the word, and now keep it alone**: the
business-automation-reasoning libraries (`reasoning`, `insight`, `decision`,
`automation`), which are a design laboratory whose every measurement is on
generated data, and the GTK 3 `gui` module, a proof of concept superseded by
`gi`.

The sweep also found rot the existing tripwires could not see and closed it:

- The README claimed `run_all.sh` discovers **75 suites** against a tree holding
  **107** — understating the gate by a third. The roster tripwire beside it
  reads only the standard-library section, so nothing could see it.
- Six of the thirteen cookbooks — money, finance, accounting, lending, deposits
  and credit — were named in the standard-library section and **missing from
  the documentation section**, which is where a reader actually looks.
- `run_docs_gate.sh` now counts both from the tree: the suite count and the
  cookbook list, each red-proofed.
- `docs/reference.md` gained the fields a caller could not find: `grid.extract`'s
  whole spec (`header_rows`, `drop_totals`, `drop_matching`, `starts`/`ends`
  and the rest), `insight`'s `max_causes`, `repetitions`, `versus_last_year`
  and `search.detectable`, and the self-describing `agreement_is`,
  `assurance_is` and `amplification_is`.

### Added — `load NAME as ALIAS`

A file may choose the name it calls a library by:

```basic
load statistics_helpers as st
print(st.zscore(2, 1, 1))
```

The alias works wherever the library's own name would — qualified calls,
qualified modifiers, function values — and both spellings of `load` take one
(`load toolkit from "vendor/a/toolkit.bas" as tools_a`).

**The case it exists for** is two libraries whose own declared name is the same.
Before this they could not coexist in one program: the second import failed with
*"function 'describe' is defined twice in library 'toolkit'"* — a message that
names a function neither file defined twice and never mentions that there are
two files. The loading file had nothing it could say about it even when it had
named both by full path.

An alias is an **import identity**, not a lookup-time rename: registration keys
on the effective name, which is what lets one declared name arrive from two
paths at once. A scoped rename would have bought the typing convenience and left
the collision exactly where it was.

**An alias replaces the declared name rather than adding to it.** Two names for
one import is the ambiguity aliasing removes. A call to the replaced name says
which name the library *was* loaded under, since a rename that missed a call
site is the mistake this makes easiest to write. (The alias adds no second name
of its own; a library name is available when *something* loaded the library
under it, so if another library loads `matrix` plainly while your file loads it
`as m`, both resolve. Refusing that would let any library decide which names its
consumers may pick.)

**A library does not know it was renamed** — its own unqualified calls still
reach its own functions, and the libraries *it* loads keep their own names.

**Collisions are refused.** Effective library names are a flat namespace: an
alias may not be another loaded library's name, another alias, or a built-in
module (`sqlite`, `pg`, `gi`, …), and a built-in module may not be aliased,
since those qualifiers are recognized before user functions are resolved. Two
libraries claiming one declared name are now refused by **one message that names
both files and spells the `as` that resolves it**, in place of the duplicate-
function error that used to surface instead.

`tests/run_alias.sh`, four perturbations proven red.

### Changed — a function from another library must now be qualified

An unqualified name resolves in exactly two places: **the library whose code is
running**, and **the root program's own functions**. `load stats` followed by
`ols(...)` is now an error.

The error is written to be the edit — *`invalid function call: ols — library
'stats' defines it, and a function from another library must be qualified.
Write stats.ols(...)`* — and where more than one loaded library defines the
name it offers each rather than choosing.

**What it replaced** was a backward scan over every imported function, newest
registration first. It was a real convenience, and it decided *which library a
call meant* by **load order** — something the author of the call neither
controls nor can see — so adding a `load` at the top of a file could silently
move a call in the middle of it.

Measured before removing it, by instrumenting the resolver and running the whole
suite: 4,311 resolutions went through that scan; **3,931 were one library
reaching another** (`stats.bas` → `matrix`, five names); and of the 177 distinct
`library.function` pairs root programs reached, **exactly one name was defined
by more than one library**. The scan was almost never choosing between
candidates — it was resolving a unique name by a rule that could have chosen
wrongly.

**A library still calls its own functions with no prefix**, and that now holds
in every shape a library takes: in its own file, declared in the *same file* as
the program that loads it, and inside a `modifier` body. The same-file case
**never worked** — the own-first rule was keyed on the source path and a
same-file library has none — and nobody could tell, because the cross-library
scan caught the call on the way past.

Two other things fell out. The `x(mod) = v` clause ambiguity documented in
`docs/ai/UNLEARN.md` **can no longer occur**: `if kind(x) = "record"` with
`kind` from a library used to parse as a modifier clause and fail with
`compare modifier not found: x`, naming your own argument; it is now an error
that names the library. And the library-override warning is **gone**, because
there is no longer an override to warn about; `library_collisions()` still
reports shared names.

Migration: ~400 call sites across the tree, the two statistics cookbooks, and
the `server` block's `serve`/`emit`/`finish`, are all qualified.

### Changed — defining the same function twice in one scope is refused

It was silent: the second definition overwrote the first and the first became
unreachable. Scope is the file for a local definition and the **library** for an
imported one — a local shadowing a library function, two libraries sharing a
name, and a local shadowing a builtin are all still legal. The message names the
line of the definition being lost.

---

## 0.1.0 — 2026-09-05

**The first release.** gBASIC has been developed through eight release
candidates; this is the point at which the ladder stops saying anything a ninth
would say. `0.1.0` is *early* and the version number says so — but it is not a
sketch, and it is not *beta* either, since beta implies feature-complete and
stabilising and parts of this are neither by design.

**What that means concretely.** Until 1.0.0 the language surface may change
between releases. Semantic versioning permits it; this note is here so nobody
has to infer it. Where a change would move a program's behaviour rather than
extend it, the entry below says so.

**What is solid.** The core language and runtime — records, first-class
functions, watchers, shared-nothing actors, frame-scoped error handling, and
typed values for dates, durations and money — are covered by a gate of 105
suites that runs on every change, over a CI matrix of three configurations
(every optional module, none of them, and the previous LTS) built after a real
build failure that a 500-case suite could not see. The platform modules
(SQLite, PostgreSQL, ODBC, XML, xlsx, WebClient, WebServer, Mail, LDAP,
cryptography, process control) each carry their own suite and skip cleanly
when their library is absent; the interpreter always builds. The `xlsx` engine
is measured against 15,871 real Excel workbooks, agreeing on 97.38% of formula
cells. The finance and accounting libraries have cookbooks on a harness that
fails if the page and the code disagree.

**What is experimental within it** — these carry the word, the release as a
whole no longer does:

- **`reasoning` / `insight` / `decision` / `automation`** — a design
  laboratory rather than a toolkit. The architecture is closed end to end and
  is one function or so per layer; the default significance threshold is
  measurably anti-conservative (0.10–0.14 against a requested 0.05 on
  lognormal data); the correction covers one search rather than a campaign;
  and every measurement behind it is on generated data. The caveats are stated
  in the reference and in `docs/automation_reasoning_design.md`.
- **`gui`** (GTK 3) — a proof of concept, superseded by `gi` and the GTK 4
  libraries built on it.
- **GUI testing is manual.** It needs a display, so the display-gated tiers do
  not run in CI.

**What is not here.** WebSockets and chunked request bodies in the WebServer.
Optimisation (`MAXIMIZE … SUBJECT TO`). A `business.bas` facade over the
reasoning layers, deliberately deferred until their boundaries have been
tested. Reject inference, monotonic binning and adverse-action reason codes in
`scoring`.

**Platform.** Linux. CI builds and runs the suite on Ubuntu 24.04 LTS and
current Ubuntu, on x86-64. **riscv64** is also a supported target and the suite
runs there on Ubuntu 24.04, with the valgrind tiers skipping because valgrind
has no riscv64 port. No macOS or Windows support is claimed — neither is
tested, and neither should be assumed to work.

**Everything below** is the development record of the eight release candidates
that became this release, newest first.

---

- **ODBC verified against SQL Server and MariaDB — four fixes.** The module
  shipped with tests against the SQLite3 ODBC driver only. Pointed at MariaDB
  11.8 and SQL Server 2025 — the same fixtures, one connection string apart —
  it turned up three defects **invisible to SQLite**, plus one introduced while
  fixing them.

  **Booleans were bound as the character `"1"`.** A real `BIT` column refuses
  it; MariaDB answered *"Data too long for column"*. Now `SQL_C_BIT`.

  **Booleans were read as text and compared to `'1'`.** MariaDB returns the
  byte `0x01`, so **a column holding `true` read back as `false`** — no error,
  just the wrong answer. Now read as `SQL_C_BIT`.

  **Non-Latin-1 text vanished into SQL Server, silently.** Parameters were
  declared `SQL_VARCHAR`, so FreeTDS routed them through a single-byte charset:
  `é` and an em-dash survived while `日本語` and `☃` arrived as an empty
  string — the CP1252 repertoire exactly. Now `SQL_WVARCHAR`, and
  `SQL_WLONGVARCHAR` past 4000 bytes, because `nvarchar`'s non-max limit is
  4000 characters and the first version of the fix truncated a 5000-character
  value to 4000.

  **`odbc.connect` now warns about a driver that needs `ClientCharset=UTF-8`.**
  That failure has no error to hang a hint on: FreeTDS without it stores UTF-8
  bytes one per character, and it *round-trips* through gBASIC because our
  reader reverses the same mangling — correct to us, mojibake to every other
  client. The warning asks the driver its own name, and a control tier asserts
  it goes silent once the option is supplied.

  `tests/odbc.supp` carries driver-internal valgrind defects, each isolated
  first by reproducing it from plain C with no gBASIC in the stack.

  The standing lesson is in `DOGFOOD.md`: **SQLite is dynamically typed, so a
  suite that runs only against it cannot see a type error at all.** It accepted
  a boolean written as text and a 5000-character value in `varchar(200)`, and
  has no wide character types to exercise.

- **A money cookbook, and the defect it found on its first day.**
  `docs/money_cookbook.md` is nine worked recipes over `money` and `finance`,
  on the same cannot-lie harness as the xlsx and chart cookbooks: the page owns
  neither the code nor the output it shows, and `tests/run_money_cookbook.sh`
  fails while any of them disagree.

  **Writing recipe 7 — an ordinary amortization schedule, not a stress case —
  surfaced a silent wrong answer in `money * scalar`.** A double's shortest
  decimal can need more fractional places than a power of ten fits in `int64`:
  `0.005 * 1.005^12` is `0.0053083890593224915`, nineteen places. The code
  treated any such scalar as negligible and returned `0.00`. It is not
  negligible — in exactly those cases the mantissa is large too, so the value
  is ordinary. Every payment in a 12-month schedule came out zero, while a
  360-month one worked, because its scalar happened to land on eighteen places.

  The unit fixtures had all used short scalars (`2`, `3`, `1.08`, `0.5`), so
  only realistic arithmetic produced one long enough to trip it. That is the
  argument for worked recipes in one example: a page of them exercises shapes a
  unit suite does not think to. Fixed by trimming the insignificant low digits
  rather than discarding the scalar; the regression is pinned in
  `money_arithmetic_test.bas` and red-proofed against the pre-fix source.

  Every figure on the page is independently verified — NPV, IRR and
  declining-balance recomputed in Python, and `pmt` checked against Excel.

- **Allocation, and the time value of money (PLAT-MONEY phase 4).** Two
  additions that finish the money work and answer what a line-of-business
  application actually computes.

  `money.allocate(amount, parts)` splits money into **payable** amounts —
  `[33.34, 33.33, 33.33]` for 100.00 into three — taking either a count or an
  array of whole-number weights. Division and allocation are different problems
  and guard digits only solved the first: `(100.00/3)*3` comes back whole
  because a third of a dollar has somewhere to live, but three *payments*
  cannot each be 33.3333, since an invoice or a payroll line has to be a whole
  number of minor units. Allocation works at the minor unit and distributes the
  remainder one unit at a time, so **the parts sum back exactly** — never three
  of 33.33, which loses a cent, nor three of 33.34, which invents one.

  **`stdlib/finance.bas`** is the time value of money, which gBASIC had never
  had: `pmt`, `pv`, `fv`, `nper`, `npv`, `irr`, an amortization `schedule`, and
  `sln`/`syd`/`ddb` depreciation. The statistics library covers *securities
  analytics*; this is the other half — what a loan payment is, what a lease is
  worth today, whether a project earns its cost of capital.

  Amounts are money and rates are plain numbers **per period**: `0.06 / 12` is
  the caller's arithmetic, because compounding conventions vary by product and
  jurisdiction and a library that guessed would be wrong somewhere without
  saying so. Sign follows the spreadsheet convention, since that is what the
  answer gets checked against.

  The schedule's **final payment is adjusted so the balance lands exactly on
  zero**, which is what lenders do — every payment is whole minor units, those
  roundings accumulate, and one figure throughout would end owing a few cents.
  Asserted arithmetically (principal parts sum to the loan; final balance is
  zero), not as a golden. Expected values are external: `pmt` of 250,000 at
  0.5%/month over 360 is `-1498.88` in Excel and LibreOffice too.

  Two bugs the fixtures caught: `irr` overflowed the money type, because
  bisection visits rates near −100% where the discount factor is ~1e-12 and
  dividing money by it exceeds the range — the rate search now works in plain
  numbers, which is right anyway since a rate is a ratio. And a test of mine
  assumed a single cash flow cannot break even; it can, at −59.8%, so that is
  now a control beside the genuine refusal.

- **Exchange rates, and they are dated (PLAT-MONEY phase 3).** Converting
  without an as-of date produces a number nobody can reproduce: re-run last
  quarter's report and you silently get today's rate, and the figure that comes
  out looks perfectly defensible. That is an audit problem rather than an
  arithmetic one, so the date is required rather than defaulted.

  `money.rate(from, to, rate, as_of)` records one; `money.convert(m, to, on)`
  applies the rate **effective** on a date — the latest whose as-of is on or
  before it, so a report run for March sees March's rate;
  `money.rate_on(from, to, on)` reports the rate *and the date it came from*,
  which is the point of dating them. Registering the same pair and date again
  corrects it.

  **A rate is decimal text, not a number** — FX rates routinely carry eight
  significant figures and a double would round them, the same reasoning that
  drove exact construction in phase 0. Conversion moves between storage scales
  in one integer operation, so USD (two places) to JPY (none) or KWD (three)
  loses nothing.

  **Inversion is refused.** Given USD→EUR, the EUR→USD rate is not its
  reciprocal — the two sides of a quote differ by a spread, and inverting would
  invent money. The refusal names the rate that *does* exist so the author can
  decide. Converting to the same currency is identity and needs no rate, which
  is the control tier: without it, generic code converting a mixed list into
  one reporting currency would fail on the entries already in it.

  Expected values are computed in exact decimal arithmetic outside gBASIC, not
  recorded from a run — a conversion wrong in its last digit is exactly what a
  golden would enshrine.

- **`money` carries its currency, with guard digits (PLAT-MONEY phase 2).**
  `{USD}` was a single hardcoded `strcmp` in the modifier dispatch and cents
  were hardcoded everywhere else, so JPY (no minor unit) and KWD (three) had no
  correct representation at all. `{USD}` is now one table lookup, and **all 178
  ISO 4217 currencies arrived with it**, each with its own minor-unit exponent.

  A money value knows its currency. `USD + EUR` raises, ordering them raises,
  and `USD 19.95 = EUR 19.95` answers **false** — equality is a real question,
  ordering is not one without a rate. Applying a different currency's modifier
  to existing money is refused rather than treated as a re-tag, because
  re-tagging and converting are different operations and picking one silently
  would invent a rate of 1.

  **Storage carries four guard digits below the minor unit**, so intermediates
  survive a multi-step calculation and round once at display: `(100.00/3)*3` is
  `100.00`, where cents gave `99.99`. That closed a gap phase 1 had pinned as
  open. **The cost is range, and it is real**: USD's ceiling fell 10,000×, from
  ~$92 quadrillion to ~$9.22 trillion. It broke the phase 0 and 1 fixtures,
  which is the most concrete demonstration of the trade available.

  `money.register(code, exponent)`, `money.retire(code)` and
  `money.currencies()` extend the table at run time — an internal scrip,
  loyalty points, or a withdrawn currency, since **the built-in table is the
  *current* ISO list** and ITL, DEM and FRF are simply not in it. There is no
  removal: `retire` marks a currency historical (new values refused, existing
  ones still read), because removing one does not unmake the values that exist
  and archived data is what money is for.

  `SER_VERSION` is 2, carrying units, currency **and** exponent so a value is
  self-describing — actors are fork+exec, so a currency registered in the
  parent is not registered in the child. v1 payloads still deserialize,
  rescaled and assumed USD; the test reads a payload the phase-1 binary
  actually wrote.

  **A claim in the design doc turned out to be wrong and is corrected rather
  than quietly dropped.** It justified the migration partly on payloads
  "sitting in files right now" — they cannot be: `read()` truncates at the
  first NUL and `bytes()` returns a file's size, so gBASIC has **no
  binary-safe file read at all** and a serialized value can only travel in
  memory or hex-encoded. Recorded in `DOGFOOD.md` as a missing capability.

  The currency table is generated from the system's `iso-codes` by
  `tools/make_currency_table.py` into a **committed** `src/currency_table.h`,
  so a build never depends on that package — a currency appearing or vanishing
  with the build machine would be a correctness problem, not a packaging one.

- **`money` arithmetic stays in integers (PLAT-MONEY phase 1).** `money * n`
  and `money / n` computed `(double)cents * n` and then `round_to_cents(amount
  / 100.0)` — a divide and a multiply by 100 in floating point, for an
  operation needing neither. It corrupted a value the caller had already got
  right, with no error.

  **The defect does not reproduce at ordinary magnitudes**, which is why it
  survived: below 2^53 units a double has precision to spare, so `x * 3` on a
  few billion dollars is exactly right. Above that it is silently wrong. Every
  expected value in the new fixtures is therefore above 2^53 units and computed
  by integer arithmetic outside gBASIC — against the phase-0 binary,
  `92233720368547.75 * 2` returns `184467440737095.52` where the answer is
  `...095.50`.

  A scalar is now decomposed into `num × 10^-dexp` through the same
  shortest-round-trip decimal that construction uses, then applied as
  `units × mul / den` over a 128-bit intermediate with half-even rounding. An
  **integral** scalar takes the exact path with no rounding decision at all.

  **A fifth defect, found while doing this and not in the original report:
  `+` and `-` were unchecked signed overflow** — undefined behaviour rather
  than a wrap. `int64max + 0.01` returned the most *negative* money value, a
  sign flip. Unreachable until phase 0 made such a value constructible. Both
  now raise.

  `round_to_cents`, which *was* the defect, is deleted, and the suite asserts
  its absence — dead code that still compiles is how a retired construct comes
  back.

  This had to land **before** guard digits (phase 2), not after: guard digits
  multiply the unit count by 10^4, dropping the range where the double path is
  safe from ~$90tn to ~$9bn, which would have moved a defect nobody could reach
  into the range where real money lives.

- **`money` can finally hold an exact value (PLAT-MONEY phase 0).** The
  storage was always right — an exact int64 of cents, so `0.01` accumulated a
  thousand times is exactly `10.00`, which a double cannot do. What was wrong
  was that **nothing could put an exact value in**: `{USD}` took a number,
  already a double by the time the modifier saw it, and refused text outright.
  So `92233720368547.75` became `...76`, silently, and the type's own int64
  range was unreachable through its own constructor. Reported by the gdash
  session, the type's first real consumer; re-verified here against the source.

  `{USD}` is now **reflective** — it takes whatever it is given and does the
  most accurate conversion available. Both routes end in the same exact integer
  parse of decimal text and differ only in what excess precision *means*:
  authored text (`"1.23456789"`) is **refused**, because the author wrote a
  value money cannot hold, while a computed number is **rounded**, because
  `price * 1.08` carries seventeen digits as a matter of course and refusing
  that would make the type unusable for arithmetic.

  A number is rendered to its shortest round-trip decimal (PLAT-NUMFMT) *before*
  parsing, which is what makes an ordinary literal exact without touching the
  parser: the double for `92233720368547.75` renders back to that same text.

  **This dissolved a fourth defect nobody had filed.** Rounding at the `.5`
  boundary was not well defined — `0.125` gave `0.13` while `0.145` gave `0.14`,
  which looks like banker's rounding and was not: `round_to_cents` was
  half-away-from-zero applied to a *double*, and `0.145` as a double is
  `0.14499999999999999001`. The rule depended on the binary representation of
  the literal rather than the text the author wrote. Parsing decimal text leaves
  no binary representation to be ambiguous about, so ties now resolve
  **half-even** every time: `0.125` → `0.12`, `0.155` → `0.16`.

  Two bugs found by the fixtures rather than by reading, both from int64's
  **asymmetric range** (the most negative value is one greater in magnitude than
  the most positive): the first parser built the magnitude signed and negated at
  the end, refusing `-92233720368547758.08`, a value the type can hold; and the
  renderer printed it as `--92233720368547758.-8`, because negating `LLONG_MIN`
  overflows. That second one was pre-existing and simply unreachable until
  exact construction made the value constructible.

  Red-proofed against the pre-change binary on the number path, where the
  difference is a wrong *answer* rather than a crash: same source, `...76` vs
  `...75` and `0.13` vs `0.12`. Zero goldens moved.

  Phases 1–4 (integer-preserving `*` and `/`, currency identity with guard
  digits, dated FX, and a `finance` library) are specified in
  `docs/money_design.md`. Note the ordering there is a **constraint**: guard
  digits cut the range where the double path is safe by 10,000×, from $90tn to
  $9bn, so the arithmetic fix must land first.

- **ODBC: one module, every database with a driver.** gBASIC could reach
  PostgreSQL and SQLite and nothing else. The gap was not four missing
  modules, it was one — SQL Server, Oracle and DB2 have no free, packaged C
  client, so shipping a native module for each would mean shipping (or
  requiring) a proprietary library per backend. ODBC moves that to where it
  belongs: the *operator* installs the driver, and `odbc` speaks to whatever
  they installed. `load odbc`, then `connect`/`close`/`query`/`exec`/
  `begin`/`commit`/`rollback`, spelled exactly as `sqlite`'s and `pg`'s are so
  the three are interchangeable, plus `odbc.drivers()` and `odbc.sources()` so
  a program can tell "no driver of that name is installed" from "the server
  refused you".

  **`BIGINT`, `DECIMAL` and `NUMERIC` come back as STRINGS.** A gBASIC number
  is a double: `DECIMAL(19,4)` narrowed to one loses the cents it exists to
  protect, and any integer past 2^53 comes back off by one — silently, as a
  value nobody would look at twice. `pg` already answers oids 20 and 1700 this
  way; `odbc` follows it. Money *parameters* bind as exact decimal text for
  the same reason, so the write side does not reintroduce the loss the read
  side avoids.

  Parameters are bound through `SQLBindParameter`, never interpolated. The
  suite proves that by **executing** the claim rather than asserting it — and
  proves the proof non-vacuous, which matters more than it sounds: the obvious
  payload (`'); drop table x;--`) passes against a module that pastes every
  parameter, because the SQLite3 ODBC driver refuses multiple statements
  anyway. Measured, not assumed. So the load-bearing payload is a tautology
  that subverts a *single* statement, run both ways: pasted it matches every
  row, bound it matches only the row whose value really is that text.

  Text parameters carry their real byte length rather than `SQL_NTS`. Bound
  the obvious way, a gBASIC string holding an interior NUL was handed to the
  driver as `strlen()` and the prefix went silently to the database — no
  error, no short write. The tier that pins it asserts from the *database's*
  side (`hex()` over the stored bytes), so a reader that guesses cannot
  satisfy it, and it records honestly that the round trip still does not
  recover the value: the SQLite3 driver returns text `strlen`-truncated, which
  is the driver's limit, not ours.

  `docs/odbc_cookbook.md` is the task-oriented tour, on the same cannot-lie
  harness as the xlsx and chart cookbooks: the page owns neither the code nor
  the output it shows, `tests/run_odbc_cookbook.sh` fails while any of them
  disagree, and its CODE and OUTPUT tiers were proven red in isolation. It
  states plainly, at the top, that the module has been exercised against the
  SQLite3 driver only.

  `tests/run_odbc.sh` is hermetic by default over the SQLite3 ODBC driver — a
  real driver-manager round trip, not a stub — and the same fixtures run
  against SQL Server or MySQL by setting `GBASIC_ODBC_CONNECTION`. Fixtures
  are self-checking rather than golden, because the failure this module exists
  to prevent is an ordinary-looking number wrong in its last digits and a
  golden would record the damaged value as expected. Red-proofed on the
  exactness and duplicate-column tiers; valgrind caught the one real defect
  (a cleanup walk over an array the parameter-count refusal never allocated),
  which produced no wrong value, only a segfault.

- **The variable form of the builtin collision warns too.** Precedence is
  builtin → user function → function-valued variable, and the last step was
  silent: `first = my_fn` then `first(xs)` ran the **builtin** `first` and
  returned an element of `xs` — a plausible value from the wrong function, no
  error, nothing to see. The library form has warned for a long time; the
  variable form had nothing.

  **It warns at the CALL, not at the assignment.** `list = [1, 2]` is a
  perfectly good variable and only *calling* it is the mistake, so warning on
  assignment would have fired constantly on innocent code — which is how a
  warning channel dies. Firing on the call cannot false-positive on the common
  case. Verified silent on all four harmless shapes: a builtin-named variable
  holding a non-function, an ordinary builtin call while one exists, a function
  value under a non-builtin name, and a record field (`r.first(2)` is not a
  bare name, so it cannot collide). Once per call site, since the trap lives in
  loops and handlers.

  `tests/warning_model/builtin_shadow_value.bas` *claims* the warning rather
  than observing that stderr was non-empty, so it asserts **which** warning
  fired. Red-proofed.

- **`lib.fn` is a function value.** It worked only in call position:
  `lib.fn(x)` ran, `f = lib.fn` raised `undefined variable: lib`. So passing a
  library function as a callback had no direct form, and the workaround — a
  record carrying state and function together, invoked as a method — drags
  otherwise-private wiring into the caller purely for reachability.

  The machinery was already complete: a bare name has evaluated to a function
  value since first-class functions landed, and `value_function` has carried a
  library all along. The qualified spelling simply never reached it. Field
  evaluation now falls back to resolving `receiver.field` as a library function
  when the receiver is **not** a variable — the same shape the soft names
  `warning` and `error` use one branch above — so a variable named `heartbeat`
  still shadows the library. It adds a fallback and takes nothing.

  Also fixed the diagnostic, which blamed the receiver for the field's mistake:
  a loaded library with no such function said `undefined variable: heartbeat`,
  sending the reader to look for a variable they never wrote. Now
  `library 'heartbeat' has no function 'nosuch'`, matching what the call
  position always said.

  Two adjacent limits found while testing and deliberately left: `table[0](7)`
  does not parse (bind it first; a field call is fine), and a variable holding a
  function value cannot be called if its name matches a builtin — the same
  collision hazard fixed for library functions above, in its variable form.

- **The builtin-collision warning was consulting the wrong list.** A library
  function whose name matches a builtin is a silent trap: an *unqualified* call
  reaches the **builtin**, and whatever fails next carries the builtin's own
  message, naming neither the library nor the collision. The `override` warning
  is the only thing standing between an author and that — and it did not know
  about eleven reachable builtins.

  `builtins.c` holds two lists: the 166 registered names, and `dispatch_only`
  for the file and directory families (`exists`, `read`, `write`, `bytes`,
  `lines`, `chars`, `lock`, `unlock`, `list`, `files`, `folders`) that `eval.c`
  dispatches at top level without registering. Those eleven are every bit as
  callable, and shadowing one warned **nothing**: a library defining `exists`
  then failed with `exists expects a file reference` — the builtin's message,
  from a call the author believed was theirs.

  The check now uses `gbasic_has_builtin`, the same predicate `has_builtin()`
  answers with, so one maintenance rule covers both lists.

  Pinned by a new tier in `run_warning_model.sh` that does not check a list —
  it **asks the interpreter** which names it considers builtins and requires
  each to be un-shadowable in silence, accepting either a warning or a parse
  refusal (a keyword like `watchers` cannot be a function name at all, which is
  stronger). 177 names covered, so a twelfth entry in either list is covered
  the day it lands. Red-proofed: reverting the predicate names all eleven.

  Prompted by a session that hit this with `audit.record` and was saved by the
  warning — `record` happening to be in the list that was checked.

- **`exit(code)` — a program can set its own exit status.** There was no way
  at all: a gBASIC program could report 0, or 1 by failing, and nothing else.
  That put its most externally-visible contract out of reach, since anything
  branching on a tool's result — a scheduler, CI, a shell — reads `$?`; the
  workaround was printing a sentinel line for a wrapper script to exit with,
  which moves the contract into the shell.

  It unwinds through `runtime_stopped`, the path `stop` already uses, so every
  frame, watcher and lock tears down exactly as before — `exit` is `stop` that
  also names a status. **0–255, and wider is refused rather than truncated**,
  because the kernel keeps only the low byte and `exit(256)` would report
  success from a program that meant to fail.

  The first implementation set the right status and **did not stop** — the
  statement after `exit` still ran. `runtime_stopped` was only consulted on
  paths that already produced a stop result, and a bare call is not one. The
  check now sits once in `eval_stmt_list`, so it holds for every statement kind.

- **`now(zone)` and `epoch(dt, zone)` — UTC is reachable, and correct.**
  Reported from another session building on gBASIC, reproduced here, and worse
  than reported.

  `to_zone(now(), "UTC")` is a **no-op**: `to_zone` reads its input as *already
  UTC* and renders it in the target, so a local value comes back unchanged —
  measured at 06:56 local while UTC was 10:56, a four-hour error wearing a UTC
  label. And the two halves of the API take their zone from different places:
  `number(dt)` / `epoch(dt)` read a datetime as **local**, so the *documented*
  route to UTC — `from_zone(now(), yourzone)` — yields a value whose epoch is
  wrong by the offset. Verified 14400 seconds out. An audit trail built that
  way stores timestamps hours in the future and nothing reports it.

  **Fixed by addition, not by changing either contract** — both are
  self-consistent, and moving either would silently change every existing
  program's answers. What was missing was any way to say which zone a value is
  *in*: `now(zone)` gives the current civil time in a named zone, and
  `epoch(dt, zone)` places a civil value on the timeline as civil-in-that-zone.
  `epoch(dt)` keeps the local reading. `epoch()`, `epoch(now())` and
  `epoch(now("UTC"), "UTC")` now agree to the second and match `date +%s`.

  Tested in `run_core.sh`, whose remit is checks a golden cannot express: the
  assertions are against the **system clock**, because only the world can tell
  a conversion from a no-op. `Asia/Tokyo` is the non-local zone, since it has
  no DST and so cannot pass by accident half the year. Both tiers red-proofed.

- **`run_core.sh` could not report a failure.** Under `set -e` a failing
  assertion aborted the script before `check` ran, so a real regression
  truncated the suite and the summary line never printed. Found because a
  deliberately broken binary produced no `FAIL` output at all. Errexit is off;
  the exit status comes from the fail counter, which is what a test suite's
  status should mean.

- **GUI documentation: a tutorial and a cookbook, neither of which can lie.**
  `docs/gui_tutorial.md` is the guided version; `docs/gui_cookbook.md` is eight
  recipes on the same harness as the xlsx/chart/datetime cookbooks —
  `tests/run_gui_cookbook.sh`, 24 checks, all three tiers red-proofed in
  isolation. It skips honestly without a display or the GTK 4 typelib.

  **What makes a GUI cookbook checkable at all:** `gtk.init()` needs a display
  but *showing* a window does not, so every recipe builds real widgets and
  interrogates them with nothing on screen — the technique `run_gtkui.sh` and
  `run_datagrid.sh` already use.

  **The order is evidence-led, and it is not the order I first proposed.**
  gBASIC Studio — the largest application written in gBASIC — uses `gtk` + `gi`
  imperatively: 86 `gtk.` calls, 72 `gi.`, and **zero** `gtkui`, despite its own
  plan naming the reconciler. So the tutorial teaches `gtk` constructors and
  `gi.connect` first, presents `gtkui` for changing keyed lists rather than as
  the front door, and treats `gi.new` as the ordinary escape hatch it is.

  The centrepiece is recipe 2: **state in a callback must live in a record.**
  gBASIC has no closures, GUI code is nothing but callbacks, and an outer scalar
  assigned inside a handler silently becomes a function-local — a counter stuck
  at 1, a loop that never quits. Hit while writing the recipe, which is why it
  is second and has its own tutorial section.

  Writing the recipes by running them produced four corrections to what I had
  assumed: `gi.new` takes flat name/value pairs rather than a record; every
  `datagrid` update returns the new handle and must be reassigned (the
  unused-result warning is what says so); a missing `gtkui` key is `nothing`,
  not `unknown`; and `gtk.scrolled(x).get_child()` is a `GtkViewport`, not `x`.

- **`gtk.connect` is now the alias it was documented to be.** It called
  `gi.connect` without **returning** the handler id, so anything wired through
  it could never be disconnected — `gi.disconnect` needs that id and the only
  copy was discarded. Found by a cookbook recipe asserting that the two calls
  behave the same.

- **`tests/run_packaging.sh` — the shipping path is now tested, not just
  demonstrated.** The packaging work was verified by hand and nothing re-ran
  it; a build script that has produced a working service exactly once, on the
  machine where it was written, is a hypothesis. Six tiers, no root needed
  (`build-deb.sh` takes a `RUNTIME` override so the package can be built
  rooted somewhere writable and actually run): BUILD (and that the lean build
  really is lean — under 20 shared libraries against ~48 full), STRUCTURE
  (control, conffiles, a world-traversable package root), SUBSTITUTE (no
  `@RUNTIME@` survives), RUN (the service starts, `/health` answers, a POST is
  stored and read back), QUIET (no warning on startup), and SHADOW — which
  asserts **both halves** of the library hazard: a stray `stats.bas` under an
  app really does beat the shipped one, *and* loading by absolute path is
  immune. A defence nobody proves is a comment.

  **It caught a real bug on its first run.** The example printed
  `listening on 8399` and listened on `8099`: a `server` block's head takes
  literals only, so the configured port was read and silently ignored. The
  service looked correct in its own log and answered on the wrong port.

  **And then the suite exposed a defect in itself.** It used a FIXED port, so
  a previous run's process still holding that port answered `/health` while
  its database had already been deleted — the suite was talking to a stranger
  and reporting a 500 that had nothing to do with the package. It now binds
  `port: 0` and reads the assigned port back from the service's own startup
  line, which is the lesson `run_web_pool` already recorded, and waits for the
  process to actually exit rather than assuming `kill` is synchronous. Three
  consecutive runs pass; before the fix, every second run failed.

- **A `server` block can take a computed option after all.** The fix for the
  above is worth stating because the reference implied the opposite
  ("computed configuration belongs to `webserver.listen`"): the declaration
  binds a plain record and `serve` reads `options` off it, so
  `app.options.port = number(conf.port)` before `serve(app)` applies a
  run-time value **and keeps the declarative block**. Verified end to end —
  the overridden port answers and the declared one does not. Report the port
  from the live record (`h.port`), never from the configuration, because with
  `port: 0` the kernel chooses. Documented in `reference.md` and
  `shipping_applications.md`.

- **`run_docs_gate.sh` now sees `packaging/` paths.** Its reference regex
  matched only `examples/` and `tests/`, so the new COOKBOOK entry pointed at
  a file the gate could not check — the exact hole that gate exists to close.

- Packaging and `else if` reached the docs that were still silent on them:
  `README.md` (feature list and a Shipping section) and `docs/ai/COOKBOOK.md`
  (a Shipping group, the `else if` entry, and the two rules a shipped app must
  follow — absolute-path loads and binding `serve`).

- **`else if`.** A condition chain closed by a **single** `end if`:

  ```basic
  if esc = "n" then
      out = out + "\n"
  else if esc = "t" then
      out = out + "\t"
  else
      out = out + esc
  end if
  ```

  gBASIC had none, and nothing said so — `docs/reference.md` used one in its
  path-containment **security** example, excused by a `fragment` marker
  claiming the block was "an API shape" when it was a program teaching a
  construct that did not parse. The alternative the language already had,
  `consider true` with an `if` per branch, appeared in **zero** files anywhere
  in the tree, which is why 50 sites in `stdlib` are nested staircases.

  **0 new grammar conflicts**, measured, for the block and inline forms both.
  It desugars to the nested form rather than adding an AST node, so `--ast`
  shows the nesting that is really there and the evaluator is untouched; the
  tail *recurses* instead of nesting a whole `if_statement`, which is what
  makes one `end if` close the whole chain rather than one per rung. Rungs may
  be inline or blocks and the two mix; a trailing `else` is optional; chains
  nest inside chains.

  **The old nested form is untouched** — this is an addition, not a migration,
  and none of those 50 sites were rewritten. `consider` remains the better tool
  when every branch tests the same subject, because it names the subject once;
  `examples/else_if_test.bas` pins that alongside the 18 chain cases.

- **`serve` is documented as bound, not bare.** `serve(myapp)` unassigned was
  promised to work, and does — but it discards a non-`nothing` return, so the
  `unused-result` warning fired on **every service start** and landed in an
  operator's journal. Checked before changing anything: all ten call sites in
  the tree already assign it, and they assign it because they *use* it —
  `h.port` is how you learn the port after binding `port: 0`. So the return is
  load-bearing (returning `nothing` would be wrong) and the documented bare
  form was a shape nothing in the tree uses. Fixed in the documentation rather
  than by exempting a name or inventing a discard marker.

- **A gBASIC application can be shipped as a `.deb`.** `packaging/build-deb.sh`
  turns an application directory into an installable package;
  `packaging/example-app` is a working loopback service that proves the path,
  and `docs/shipping_applications.md` is the guide. Built, extracted and RUN
  end to end: health endpoint, a POST, the value read back.

  **The model is a vendored runtime with system libraries.** The package
  carries its own interpreter and stdlib under `/usr/lib/<app>/` and does not
  depend on a system `gbasic`. gBASIC's optional modules are compile-time
  gated, so a server build drops GTK, GObject-introspection, PostgreSQL,
  libxml2 and libcurl — measured, **48 shared libraries to 10**, 1.7 MB to
  1.1 MB — while `libssl`, `libcrypto`, `libsqlite3` and `zlib` stay the
  distribution's, patched by the distribution. That is why "one static binary"
  is the wrong answer for a security product: an auditor can see there is no
  frozen OpenSSL inside. No Makefile change was needed; the `*_AVAILABLE=0`
  overrides already worked.

  **Documented for the first time: how `load NAME` actually resolves, and the
  hazard in it.** A bare `load` searches the source file's own directory
  **recursively, and first** — ahead of `GBASIC_PATH` and the compiled-in
  stdlib. A three-line fake `stats.bas` buried three directories under an
  application silently replaced the real one and returned a wrong number, and
  the warning emitted says the *correct* library was "ignored". Two defences
  are stated and both are used by the example: load stdlib libraries by
  absolute path via an `@RUNTIME@` token the packager substitutes (and fails
  the build if any survives), and keep the application directory root-owned
  and containing only the application. Native modules — `sqlite`, `pg`,
  `webclient`, `webserver`, `xml`, `gui`, `gi` — are compiled in and exempt.

- **`--tokens` printed `UNKNOWN` for `do` and `until`.** They were the only two
  token kinds missing from `token_type_name`, in an interface `docs/TOKENS.md`
  calls the source of truth for external syntax highlighters. Both named; no
  "not handled in switch" warnings remain for tokens.

- **gBASIC has no `else if`, and now says so.** `docs/reference.md` used one in
  its **path-containment security example**, excused by a `fragment` marker
  claiming the block was "an API shape" when it was a program teaching a
  construct that does not parse. The idiom is `consider true` with an `if` per
  branch — which appeared in **zero** files, documentation or code, anywhere in
  the tree. Now documented in the reference and taught in the tutorial, and the
  example is a real, checked block rather than an exempted one.

- **Every public stdlib function is documented, and a gate keeps it that way.**
  64 were not, across 14 libraries, and nothing could tell. The design documents
  explain *why* each library exists and the cookbooks show recipes; neither is a
  per-function reference, so a function could ship, be tested, be correct, and
  be undiscoverable. `matrix` was the extreme — eight public functions, the
  primitives every regression in `stats` is built on, and **zero** mentions in
  any document. `stats` had 32 undocumented distribution functions.

  New: `docs/statistics_design.md` §8b, an API reference for the distribution
  families (pdf/pmf, cdf, quantile for ten continuous and three discrete) and
  for `matrix`. Every signature in it was checked against the source rather than
  written from memory. It also states two things that would otherwise surprise:
  gamma and exponential take a **rate** while Weibull takes a **scale**, and the
  discrete quantiles spell one of their two `p` arguments differently because
  the probability being inverted and the distribution's own success probability
  collide.

  `tests/run_stdlib_docs.sh` now fails when a public function is undocumented.
  "Public" is the only thing gBASIC enforces — a name without a leading
  underscore — so a helper that should not be called is not an exception, it is
  a function that wants renaming, and doing that is the other way to pass.

  **The second tier caught three documentation bugs that would fail if copied:**
  `chart.new(...)` in a `chart_design.md` example, in the same document whose
  next paragraph explains a library *cannot define* `new` (it is `chart.spec`);
  `dates.from_zone` / `to_zone` / `zone_offset` in `datetime_design.md`, which
  are **core builtins**, not `dates` calls; and `stats.mean(...)` in
  `text_design.md`, where `mean` is a builtin. All four verified failing before
  the fix. Three remaining named-but-absent mentions are allowlisted with a
  stated reason each, because an allowlist without one is where a real defect
  goes to be forgotten.

- **`dates.dayname` is O(1) instead of O(days).** It walked one day at a time
  from a hardcoded Monday — 45 ms for a date twenty thousand days out, behind a
  name that reads as constant time. It predated `d.dayname`, a core field on
  every date value, and now delegates to it. Same answers, and the two
  day-name-stepping helpers went with the loop. Found while documenting it:
  writing down what a function does is a good way to notice it should not exist.

  Rebaseline: six `negative_dates_*.err` goldens, all by the same 53 lines and
  none by a single character of message — they pin `stdlib/dates.bas` LINE
  NUMBERS, the hazard `CLAUDE.md` already records for `chart`. Removing two
  helper functions moved every diagnostic below them.

- **BREAKING: the post-test loop is `do … until c`.** `loop` is gone from the
  syntax, and the continue-condition form `do … loop while c` is removed.

  ```basic
  do                          do
      tries += 1     →            tries += 1
  loop until tries >= 3       until tries >= 3
  ```

  Two objections to `loop` turned out to be one answer. It *reads* redundant —
  and it was, on the `until` side. But it was **load-bearing on the `while`
  side**, and not removably so: `do … while c` cannot be distinguished from a
  body whose next statement is a nested `while c … end while`, because both
  readings are complete programs and the `end while` that separates them can be
  arbitrarily far ahead. Measured at **32 reduce/reduce conflicts**, and —
  the part worth recording — *dropping the `until` form does not help*, because
  the ambiguity is with the nested statement, not with the other terminator.

  So `loop` could only be deleted by keeping `until` and dropping `while`.
  Which is fine, because the `while` form was always redundant: it means
  `until not c`, and `!<`/`!>` cover the single-comparison case without a `not`
  (`loop while j < 3` is now `until j !< 3`). For a compound condition, negate
  the whole thing rather than applying De Morgan by hand. Evidence it was not
  wanted: outside its own test, `loop while` had **zero** uses in the tree, and
  `loop until` had one.

  **The keyword ledger, verified against the binary rather than counted by
  hand:** 47 keywords → **46**. `loop` stops being a keyword in *any* position
  and is an ordinary identifier again (it is a label in `stdlib/dates.bas`).
  `until` goes the other way: `do … until c` makes it statement-initial, so it
  can no longer be a variable — it collided with `until[0] = 5` and
  `until{USD} = 9.95` on the `[`/`{` lookahead, which is exactly where the two
  shift/reduce conflicts landed when this was measured. Words usable as
  ordinary names go from four to two: `end` and `next`.

  Zero grammar conflicts. The `until` flag is removed from the AST node rather
  than left always-true, because dead machinery that still parses is how a
  retired construct comes back.

  Rebaselined: `examples/do_loop_test`, `loop_syntax_test`,
  `keyword_stability_test`. New negatives pin both retirements —
  `negative_until_as_name`, `negative_do_loop_until`.

- **Two loose ends closed, and the second was found by measuring rather than
  reading.**

  **`dim` is refused as a statement, and only there.** It was refused in
  `yylex` at token delivery, so the refusal fired in every position rather than
  the one it was written for: `{ dim: 7 }` and `r.dim` were both rejected with
  "`dim` is not a gBASIC statement" at a column where no statement is possible.
  Every other keyword is a legal field name — `dim` was the sole exception and
  nothing chose that. The token is delivered now and the grammar decides, which
  is the difference between asking *what* the word was and asking *where* it
  appeared. Zero new grammar conflicts, measured. The message is byte-identical
  and stated in **both** statement positions, because a `dim` inside a
  `consider` body used to get the advice too and losing it there would be a
  regression dressed as a fix.

  **The directory family was still failing silently.** `DOGFOOD.md`'s `round`
  entry named an undone follow-up — sweep the remaining builtins for the same
  "coerces where its siblings refuse" shape. Done by *probing all 176 builtins*
  with wrong-typed arguments in the first and second positions rather than by
  reading for the pattern. The coercion class came back **clean**: `round` was
  genuinely the sole outlier. But the probe surfaced a different and worse
  one — `list`, `files` and `folders` each carried two bare `fprintf` refusals
  (wrong arity, non-directory argument) that returned `nothing` with **exit
  code 0** and nothing catchable by `on error`. That is exactly the signature
  `tests/run_silent_traps.sh` exists for; the 2026-08-23 sweep promoted
  `goto`/`gosub` and out-of-range reads and missed this family. All three now
  raise: located, fatal, catchable. They were the only three left, which the
  sweep makes a measurement rather than a hope.

  **Two hardcoded test counts made real.** `run_parse_exit.sh` printed a
  literal `7` and `run_silent_traps.sh` a literal `12` — the latter was
  *already wrong*, running 13 cases while claiming 12. A gate that reports a
  number it does not measure can shrink without saying so.

- **Documentation sweep (2026-08-26)** — the statistics field expansion and
  `market` existed only in `reference.md` and this file. Now in the two
  task-first stats cookbooks (event studies, causal inference and price history
  in econometrics & finance; survival/Cox, meta-analysis and factor analysis in
  social & behavioral), in `README.md`'s feature surface, in `docs/ai/COOKBOOK.md`,
  and in `docs/project_state.md`. Every new recipe is executed by
  `examples/cookbook_econ_test.bas` / `examples/cookbook_social_test.bas`.

  **Reserved words are documented for the first time.** There was no list in any
  document — they were named one at a time, scattered across pages. Measured
  against the binary rather than read: 47 keywords, of which 43 cannot be a
  variable name and exactly four (`end`, `loop`, `next`, `until`) can; `server`,
  `warning`, `default`, `resume` and `from` are not reserved. `reference.md`'s
  old list was explicitly partial and omitted eleven.

  **Three stale claims retired**, each contradicting shipped behaviour: "a raise
  cannot be caught" in `reference.md` (frame-scoped `on error` shipped in
  PLAT-ERR, and the sentence cited `docs/ai/ERRORS.md`, which already said so);
  "records are an association list with linear field lookup" in
  `project_state.md` (hash-indexed since PLAT-RECIDX); and the same phrasing in
  `xlsx_design.md`, kept as history but dated so it cannot be read as current.

  Audited by execution, not by reading — the lesson of the three reading sweeps
  that each missed 163 lines of `#` comments. Every function named in both stats
  cookbooks exists, and every documented `record.field` exists on the record its
  function actually returns, checked across both cookbooks and `reference.md`.
  That audit found four wrong field names, all in the new text: `agg.p_value`
  (it is `agg.p`) and `km.std_errors` / `km.ci_low` / `km.ci_high` (they are
  `se` / `lower` / `upper`).

  Also fixed: `tests/run_doc_examples.sh` was briefly pointed at both stats
  cookbooks, which caught a reserved-word bug in the new `market` recipe (`to`
  as a variable) before backing out — those pages are API catalogues whose
  field-listing lines are not valid gBASIC, and gating them would take 61
  exemption markers or a rewrite that damages them. Recorded rather than
  papered over.

- **Causal inference in `stats`** — `did` and `pre_trends`
  (difference-in-differences) and `iv_2sls` (instrumental variables), with
  cluster-robust (CR1) and HC0–HC3 covariance available to both.

  **Both estimators can be right in the coefficient and wrong in the standard
  error**, which is the reason the suite is shaped the way it is: nothing about
  the output looks off, and a golden would record the wrong standard error as
  the expected value and defend it forever.

  2SLS run as two ordinary regressions — fit *x* on *z*, then *y* on *x̂* —
  produces the identical point estimate and measures its residuals against
  *x̂*. The model's residuals are `y - X*beta`, against the original *x*. The
  fixture performs the naive version alongside and pins that the coefficients
  agree to ten digits while the errors do not: on two datasets differing only
  in the sign of the confounding, the naive error is 1.78× too large and 2.7×
  too small. It is not conservative.

  A DiD on serially correlated panel data understates its own uncertainty
  (Bertrand, Duflo & Mullainathan 2004). In the test panel — thirty units,
  twenty periods, a persistent post-period shift per unit — the conventional
  error is 3.2× too small and reports *p* < 0.001 where clustering reports
  *p* > 0.10, on an estimate identical to twelve digits.

  So almost every numeric claim is derived a **second way inside the fixture**
  rather than recorded: the DiD estimate against the four cell means; CR1
  against `ols_robust`'s HC1, which it must equal exactly when every cluster
  holds one observation; the 2SLS estimate against the Wald ratio (four means,
  no matrix algebra); its standard error against σ²/Σ(x̂−x̄̂)²; the first-stage
  F against t² from an ordinary `ols`; Sargan's J against *n*·R²; Wu-Hausman's
  and the pre-trend F against two residual sums of squares.

  Eleven red proofs; two came back green and drove real coverage. Both were
  the same blind spot: the main IV fixture has no exogenous controls, so
  restricting the wrong block in `_f_drop` — for the first-stage F and again
  for Wu-Hausman — was a no-op there. Only a fixture *with* a control can tell
  a test of the excluded instruments from a joint test over everything.

  `pre_trends` reports what it is. Parallel trends cannot be tested — it is a
  claim about what the treated group *would* have done — so a large *p*-value
  is the absence of evidence against it over however many pre-periods exist,
  and the returned `note` says that in words. One fixture check deliberately
  asserts the *opposite* of the easy lesson: dropping an exogenous control
  orthogonal to the instrument does not bias 2SLS, it only widens the interval.

  Also fixed, in seven runners: a `diff … | head -N` under `set -euo pipefail`
  aborts the script, so a failing suite reported only its first failure and
  skipped every remaining tier.

- **Exploratory factor analysis in `stats`** — `factor_analysis`, principal-axis
  factoring with iterated communalities and a varimax rotation implemented
  without trigonometry (gBASIC has none; the quarter-angle comes from two
  half-angle identities and a square root).

  **It is not PCA.** PCA explains total variance, factor analysis explains
  common variance, and the whole difference is 1s versus communalities on the
  diagonal. On half-noise data that is 0.60 against 0.40 — using PCA where a
  latent construct is meant overstates what the factors explain by half.
  Rotation cannot improve fit, and Heywood cases are reported rather than
  clamped.

- **Survival analysis in `stats`** — `kaplan_meier` (with Greenwood standard
  errors and bands), `survival_at`, `logrank`. Verified against the *published*
  results of the Freireich 1963 leukaemia trial rather than against itself:
  median remission 23 weeks versus 8 on placebo, S(10) = 0.7529, S(23) =
  0.4482, log-rank χ² = 16.79.

  **Censoring is the subject.** Both ways of avoiding it are wrong and neither
  announces itself — on that same trial, dropping censored subjects gives a
  median of 10 and counting them as events gives 16, where the answer is 23.
  The event indicator is therefore required, not inferred. A median that the
  curve never reaches is `unknown`, not the largest observed time.

  **`cox_ph`** completes it: the proportional-hazards model, fitted through the
  partial likelihood so the baseline hazard cancels, reproducing the published
  fit of that same trial to four decimals (β = 1.5092, HR = 4.523, SE = 0.4096,
  p = 0.00023). `hr_per` reports the ratio over a stated interval, because a
  hazard ratio is per unit and a covariate in dollars otherwise reads as no
  effect.

- **Meta-analysis in `stats`** — `meta_analysis`, `smd_variance`,
  `eggers_test`. Fixed-effect and random-effects (DerSimonian–Laird) pooling,
  always reported beside Cochran's Q, I² and τ², because a pooled estimate over
  wildly heterogeneous studies is a precise summary of nothing.

  **Ratio measures pool on the log scale.** An odds, risk or hazard ratio is
  multiplicative: 0.5 and 2.0 are the same effect in opposite directions, so
  the true pooled effect is *none*, yet averaged as plain numbers they give
  1.25 — a 25% apparent harm. Nothing can detect the mistake from the values,
  so `scale: "ratio"` is explicit and back-transforms the estimate and its
  interval.

- **Event studies in `stats`** — `event_window`, `abnormal_returns` and
  `event_study`. The method that turns an EDGAR filing date into a testable
  claim: estimate a normal-return model (market, market-adjusted or mean)
  before an event, take the residuals across the event window as abnormal
  returns, cumulate to CAR, and aggregate across events to CAAR with a t-test.

  Four traps are refused rather than left to the caller, each of which yields a
  plausible *number* rather than an error: windows count **trading days**, not
  calendar days; an event on a day the market was shut moves to the next
  trading day and reports that it moved; an estimation window overlapping its
  own event window is refused (look-ahead); and a CAAR over unequal windows is
  refused. A fifth — **contaminated estimation windows**, where clustered
  events sit inside each other's baselines — is *reported* rather than refused,
  since clustering is sometimes unavoidable; on a constructed pair whose true
  CAAR is exactly 0.025 it produces 0.02455, close enough to read as noise.

- **`market` — daily price history** (`stdlib/market.bas`). The finance stack
  was complete except for its input: `stats.simple_returns`, `sharpe_ratio`,
  `max_drawdown`, `value_at_risk`, `capm` and
  `forensics.altman_classic(facts, prices)` all take prices as an *argument*,
  and nothing produced them — EDGAR serves filings, not quotes. `market.daily`
  returns `{ok, frame, adjusted, message}`, and the frame is the shape both
  consumers already want (`forensics` indexes by column; `frame["close"]` is
  the flat array `stats` takes). Providers are pluggable — Stooq needs no key,
  Tiingo is adjusted — behind the `offline`/`with_transport` seams `llm` and
  `edgar` use, so tests never reach the network.

  Two guarantees, because both failures produce a plausible *number* rather
  than an error: rows are always sorted **ascending by date** (a reversed
  series yields negated returns, which looks like ordinary market data), and
  **`adjusted` reports what the provider supplies** rather than being assumed
  (returns across a split from unadjusted prices read as a −50% day).

  **An adjusted provider's adjustment applies to every price column**, not just
  the close. Tiingo serves `adjOpen`/`adjHigh`/`adjLow`/`adjVolume` beside
  `adjClose`; taking the adjusted close while leaving the rest raw puts the
  columns on different scales either side of a split or dividend. Measured
  against six months of real AAPL data, that produced a close **below its own
  low on 89 of 124 rows** — and no single number looks wrong, which is why it
  survived until the live wire format was read.

  **Provider reality, checked live rather than assumed:** Tiingo is **verified
  working** (2026-08-26, real free-tier key). Keyless daily equity data has
  largely gone. Stooq answers any HTTP client with a JavaScript
  anti-bot challenge (HTTP 200, an HTML body, no data, regardless of
  user-agent) and Yahoo's chart endpoint returned 429. A keyed provider is the
  reliable path. `daily` names a challenge page and a rate limit for what they
  are, instead of reporting "no rows" and sending you to look for a bad symbol.

- **Fixed: `round` coerced where every other numeric builtin refuses.** It ran
  its arguments through a zero-defaulting conversion, so `round(record, 2)`,
  `round(array, 2)` and `round("3.14", 2)` all answered **0** — silently. Every
  neighbour (`sqrt`, `abs`, `floor`, `ceil`, `exp`, `log`, `log10`, `erf`,
  `erfc`, `lgamma`, `sign`, `pow`) raises `<fn> expects a number` and refuses
  numeric strings and booleans too; measured across all twelve, `round` was the
  sole outlier, which makes it a bug rather than a policy. Found by dogfooding:
  `round(stats.max_drawdown(prices), 6)` printed `0`, reading as "this series
  never fell" — `max_drawdown` returns a record. Now raises
  `round expects a number` / `round places must be a number`; four pinned
  negatives; no test in the tree depended on the coercion.


- **Compound assignment — `+=`, `-=`, `*=`, `/=`.** `x op= e` means exactly
  `x = x op e`, so it inherits every type rule and every refusal the operator
  already has: it works on numbers, strings, `date + duration`, money and
  durations, through record fields and array indexes, and `list += [1]` raises
  precisely as `list = list + [1]` does. With a modifier the modifier applies to
  the folded result (`name{upper} += "cd"` on `"ab"` gives `"ABCD"`).
  Statement-level only — there is no `y = (x += 1)`.

- **`for` loops may close with `next`.** `next`, `next <name>` and `end for` are
  the same statement; all existing `end for` code is untouched. A named
  terminator must name the loop it closes — classic BASIC let `next x` close an
  inner `y` loop by implicitly closing both, so a one-letter typo silently
  restructured the program, and that is refused here at load time. Costs no
  reserved word: `next` remains usable as an ordinary variable, as do `loop`
  and `until`.

- **`break` and `continue` may name a loop.** `continue x` abandons the inner
  loop and takes the next iteration of the loop over `x`; `break x` leaves it
  entirely. The name is a loop variable, so a named flow passes straight
  through any `while` or `do` in between. Naming a loop that does not enclose
  the statement is a located runtime error (`break: no enclosing loop named
  'zzz'`) — previously a break reaching the top level set a nonzero exit and
  printed **nothing**, a silent path that was unreachable before named flows
  existed and is now closed.

- **`default(value, fallback)`** — the value, unless there isn't one. Returns
  `fallback` when `value` is `unknown` *or* `nothing`, because the two commonest
  producers of an absent result split across them (`env` yields `unknown` when
  unset, `find` yields `nothing` on a miss). Tests presence, not truthiness:
  `false`, `0` and `""` are values and come back unchanged.

## 0.1.0-rc8 — 2026-08-25

**The DOGFOOD ledger's "worth fixing" list is now empty.** The last four items,
closed together.

One **breaking** change: `crypto.json_encode` is removed (see below). Everything
else is additive.

### Password-based key derivation

`pbkdf2_sha256(password, salt, iterations, length)`, `pbkdf2_sha512(...)` and
`scrypt(password, salt, n, r, p, length)` — RFC 8018 and RFC 7914, returning raw
key bytes ready for `aes_gcm_encrypt`. `crypto` had hashing, HMAC and AEAD but no
KDF, so a **passphrase** could not safely become a key, and gBASIC Studio
declined to offer passphrase-protected secrets rather than ship a single-round
hash that looks like one.

Verified against INDEPENDENT implementations — python3 `hashlib.pbkdf2_hmac`, and
RFC 7914 §12 — never against gBASIC itself. A KDF that agrees only with itself
proves nothing: a shared bug still round-trips, and the derived key is simply
weak.

Two decisions worth knowing. **An empty salt is refused**, though RFC 8018
permits one: it turns a KDF into a plain iterated hash and nothing about the
result looks different. **The cost parameters are not floored**, because RFC 6070
and RFC 7914 publish vectors with deliberately tiny costs and a floor would make
the implementation untestable against the vectors that prove it right — so the
recommended values are in `docs/reference.md` where a reader sees them.

### `xlsx.try_open`

`xlsx.try_open(path)` → `{ok, workbook, message}`, the `try_decode` shape. One
malformed workbook used to end an entire corpus scan, which is why the
15,871-workbook Enron scan ran one process per file.

`open` and `try_open` share **one** code path. A `try_` twin that accepts a file
its raising sibling rejects — or reports a different reason for the same file —
invites you to trust a verdict the real function does not share. A non-path
*argument* still raises from both: that is a bug in the caller, not a bad
workbook.

### Removed: `crypto.json_encode`

Use the core `json_encode` — which is what an unqualified call already reached.
Once `json_encode` became a builtin, the library's flat copy was unreachable
except when spelled `crypto.json_encode`, and the runtime warned on every
`load crypto` that it was being shadowed. `jwt_encode` now preflights with
`json_encodable` and calls the builtin, so a claim JSON cannot represent is
refused rather than quietly signed as `null`.

`crypto.json_decode` **stays**, and not for symmetry: it reads attacker-supplied
token payloads and accepts RFC 8259 only, where `try_decode` deliberately speaks
the permissive gBASIC dialect.

### Fixed: `crypto.json_decode` raised on malformed input

Its contract is `unknown` for anything out of domain, and on attacker-supplied
input a raise is a denial of service rather than a rejection. Value dispatch fell
through to a number for every character that is not `"`, `t`, `f` or `n`, so
`{"a":inf}` reached `number("")` and ended the program. It now scans RFC 8259's
number grammar, which also refuses `+1`, `1.2.3`, `1e`, `01` and a magnitude no
double can hold. 32 hostile payloads are pinned in
`examples/crypto_json_hostile_test.bas`.

### Documentation

The three ledger doc-gaps — typed-value construction, the
library-dependency-inside-the-block rule, and `gtk.application`'s single-instance
default — are written into `docs/reference.md`, along with `list` / `list_files`
and the recursive-walk idiom, none of which were documented at all.

The first turned out to be the small part of a bigger problem: the **Modifiers**
section was stale from rc6 in three ways. It described the paren spelling as
merely deprecated, said parenthesized *assignment* modifiers were not deprecated
(they were removed), and said modifiers do not apply to call results (they do).
Every claim there is now checked against a running program.

## 0.1.0-rc7 — 2026-08-24

Additive: no compatibility break. Four fixes, three of them from the DOGFOOD
ledger, and each closes a failure that was **silent** — a wrong answer, a
truncated program, or a file that could not be read back, with nothing on stderr
and nothing in the exit code to say so.

### Fixed: a child no longer outlives a killed interpreter

`docs/reference.md` promises in bold that nothing the interpreter starts
outlives it, and that promise was kept by a teardown pass at the end of the
program — which does not run when the interpreter is `SIGKILL`ed. The DOGFOOD
ledger recorded the consequence: four gBASIC children found sleeping two days
after the runs that started them, three with their working directory already
deleted.

Every child now arms a **parent-death signal** in the kernel between fork and
exec, so it receives `SIGTERM` the moment the interpreter dies, however it dies.
Spawned actors have always done this; `process.start` and `process.run` children
never did.

**Behaviour change:** `process.start` was never a documented way to launch a
process that outlives the program, and it is now definitively not one. A child
that should survive belongs to a service manager. (A child that ignores
`SIGTERM` still survives, as with `process.stop`; a set-user-ID executable loses
the armed signal at `exec`.)

Also fixed by the same change: a spawned actor exited immediately at startup
when the interpreter itself was pid 1 — a container entry point — because the
race check it used, `getppid() == 1`, cannot tell "my parent is gone" from "my
parent is init". Arming before the exec compares against the spawner's recorded
pid instead. `tests/run_process_lifetime.sh`.

### Fixed: `encode`/`decode` round-trips non-finite numbers

The `encode`/`decode` dialect has one promise — an exact gBASIC-to-gBASIC round
trip — and it did not hold for the values IEEE arithmetic produces. `encode`
wrote bare `inf` / `nan`; its own `decode` refused them. A program could write a
file it could not read back, with no diagnostic on either side, and ordinary
overflow reaches that state quietly: `number("1e308") * 10` is infinity.

`decode` now accepts the four spellings `encode` emits (`inf`, `-inf`, `nan`,
`-nan`), which are the same text `print` and `string` show and the same values
`serialize`/`deserialize` already round-tripped. `encode`'s output is byte-for-
byte unchanged.

**The wire parser is untouched and stays strict.** A JSON request or response
body still cannot carry `inf`, `nan`, `nothing` or `unknown` — RFC 8259 has no
syntax for them, and `json_encode` / `json_encodable` still refuse non-finite
values. `tests/webserver_client.py` posts each of them to a live server to prove
it.

(`-inf` decoded correctly the whole time, by accident: `strtod` parses it and a
leading `-` entered the number branch. One spelling of four working is what made
this a bug rather than a policy.)

### Fixed: a reported parse error no longer exits 0

A token the grammar has no place for — `dim x`, or any byte the lexer cannot
read — was signalled to the parser as **end of file**, and the parser cannot
tell a synthetic EOF from a real one. Inside a `program` block that produced a
syntax error, so the defect was invisible there. At **top level** it did not:
the grammar allows a program to end, so the file was accepted as whatever
preceded the bad token. The statements before it ran, everything after it
silently disappeared, and the process **exited 0**.

Both halves are fixed. Every token diagnostic now goes through the diagnostics
sink — located, and carried by `--json-diagnostics`, which previously received
a bare non-JSON line in the middle of a JSON stream — and a parse that reported
a diagnostic fails even when the parser accepted.

`dim` keeps its reserved status for exactly one purpose: it is now a located
parse error that says to assign instead, which is what a reader arriving from
QBasic needs to be told. `tests/run_parse_exit.sh`.

### `mod`, `concat` and `merge`

Three of the oldest DOGFOOD ledger items, closed together.

- **`mod(a, b)`** — the remainder, **floored**: the result takes the sign of
  the divisor, so `mod(-7, 3)` is `2`. **This differs from QBasic's `MOD`**,
  which truncates, and the divergence is deliberate. gBASIC has had no modulo,
  so the documented workaround was `a - floor(a/b)*b` — which is floored — and
  the libraries written against that advice depend on it;
  `stdlib/forensics.bas`'s civil-date algorithm is correct for negative years
  only under floored semantics. Shipping truncated would have silently
  disagreed with every workaround the builtin replaces. `mod(a, 0)` raises.

- **`concat(a, b, …)`** — one new array with the elements of each, in order.
  Variadic; sources untouched.

- **`merge(a, b, …)`** — one new record with the fields of each, **later
  winning** on a duplicate key, so `merge(defaults, overrides)` reads the way
  it looks. Shallow; sources untouched. This is the answer to composing onto a
  library's return value, which previously required binding and field-assigning
  in three lines.

All three are **builtins**. The infix `%`, array `+` and record `+` remain
separate decisions: `%` is lexer work, and whether `+` on a container
concatenates or adds element-wise should not be settled as a side effect of
adding a convenience.

## 0.1.0-rc6 — 2026-08-24

Two syntax changes, both aimed at the same thing: the language was spending
ambiguity and vocabulary it did not need to spend.

### Breaking: modifier clauses are written in braces

- **`x{USD} = 19.95`**, not `x(USD)= 19.95`. Every modifier position moves:
  assignment, comparison, library-qualified (`name{text.caseless}`), and with
  arguments (`s{join ", "}`). The brace form already existed for comparisons;
  this finishes it and retires the paren spelling.

- **Why.** `name(caseless) = "joe"` and `kind(x) = "record"` were the same
  tokens in the same order, so the parser had to GUESS which was a clause and
  which was a call — ninety lines of lookahead whose own comment admitted the
  identifier-argument case could not be closed at token delivery
  (`docs/gbasic_clause_recognition.md` §9). It did not fail cleanly: it parsed,
  ran, and died with `compare modifier not found: x`, naming the caller's own
  argument as a missing modifier. A brace cannot open a call, so there is
  nothing to guess. The guesser and the `MOD_LPAREN`/`MOD_CONTENT` tokens are
  deleted, and `(` means a call or grouping and nothing else.

- **Also fixed by the move:** a modifier on a call result
  (`getname(){caseless} = "joe"`) was refused by the paren form and is
  meaningful in the brace form, matching the lens-on-any-operand rule that
  always applied to literals. `tests/negative_function_result_modifier.*`
  retired.

- **Migration:** 699 clauses across both repositories, driven by the closed set
  of modifier NAMES rather than by punctuation — an ordinary call comparison
  must not be touched. `tests/run_brace_modifiers.sh`.

### Keywords may be field names after a dot

- `r = { end: 1, on: 2 }` and now `r.end`, `r.on`. A field name is a closed
  context, so a keyword there is unambiguous. Until now the language could
  build a field the dot form could not read, which had forced four renames in
  shipped designs.

## 0.1.0-rc5 — 2026-08-24

Everything since **rc2**. The rc3 and rc4 tags were cut without CHANGELOG
sections, so their content is folded in here rather than reconstructed from
memory; `git log v0.1.0-rc2..v0.1.0-rc4` is the authority on which of the
entries below shipped when.

The theme of rc5 itself is **failures that were not saying so**: the error model
was rebuilt so a function can catch one, a warning channel was added so advice
can be suppressed or made fatal, and four failures that reported without a
diagnostic became raises.

### Silent failures promoted to raises

- **An out-of-range array read** now raises (`error.source` `"indexing"`),
  matching the assignment path, which always did. It used to print an
  **unlocated** line, yield `nothing`, and leave the exit code at 0 — and since
  `nothing` is a legitimate value, callers could not tell the failure from a
  real one and CI saw success.

- **`goto` / `gosub` to a label that does not exist** now raises
  (`"invalid control flow"`). It used to print and then abandon the rest of the
  function, so a typo'd label silently truncated it.

- **The `date`, `datetime`, `time`, `file` and `dir` modifiers** now raise when
  they cannot construct a value (`error.source` `"datetime"` or `"modifier"`),
  matching `USD`, which raised four lines away in the same dispatch function.
  They used to print and assign `nothing` — so `d(date) = user_input` silently
  produced a `nothing` that flowed onward. `docs/text_design.md` and
  `stdlib/ari.bas` had both *claimed* these raised for months; the claim was
  measured, found false, and made true rather than weakened.

- **A raise inside a watcher body** now stops the drain instead of being
  dropped. Previously the watcher never fired, draining continued, and the
  program produced results built on a watcher that had not run — with the
  diagnostic surfacing only at exit.

All are now located, fatal by default, and catchable with `on error goto next`
— which a printed line never was. `tests/run_silent_traps.sh`.

### The warning channel

- **`on warning print | ignore | goto next | stop`** — a second diagnostic
  channel for advice, read with `if warning then` and `warning.message` exactly
  as errors are. `on warning stop` is the `-Werror` of a language with no build
  step: put it in `main` and every warning becomes a raise. `on warning ignore`
  is the opt-out that makes aggressive diagnostics possible at all.

- **Two deliberate differences from errors.** The anti-silence rules do NOT
  apply — an unacknowledged warning dies with its frame, because advice that
  must be acknowledged is not advice. And mode lookup is **dynamic**, outward to
  the nearest explicit setting, rather than frame-local: *a failure is the
  callee's business; the noise budget is the caller's.*

- **`warning` is not a reserved word.** It is a soft name, resolved only when no
  variable of that name is in scope, so `warning = 1`, `r.warning` and
  `{ warning: … }` keep working. Raise one with `warning("msg")` or
  `warning({ message: "…", extra: x })`. Note a typo'd variable called
  `warning` therefore reads `false` rather than raising.

- **New diagnostic: `unused-result`.** Discarding a non-`nothing` return from a
  gBASIC-defined function now warns. A function cannot change its caller, so
  every update API returns the new value and calling one for effect does
  nothing — the mechanism that let a worker pool supervise nobody through a
  tagged release. Builtins are exempt (`append` mutates in place by design) and
  `return nothing`, the void convention, is exempt by value. Turning it on
  found three real sites in the standard library.

### Breaking: `on error` is frame-scoped, and `on error resume next` is gone

- **`on error` now governs only the frame that executed it** — one function
  invocation, or the top level. A function you call starts in the default state
  whatever you armed, and your arming dies with your frame. The consequence is
  the point: **a function can catch a raise and return a clean fallback**, which
  the old process-global mode provably could not do (the caller's statement was
  abandoned by a generation check regardless of what the callee returned, and
  `error.clear()` did not rescue it).

  ```basic
  function safe_div(a, b)
      on error goto next
      q = a / b
      if error then
          return -1          ' the caller never knows
      end if
      return q
  end function
  ```

- **`on error resume next` is removed**; `resume` is an ordinary identifier
  again. Migrate to `on error goto next` — the checks you already wrote keep
  working, under semantics that no longer poison the caller. `on error goto
  <label>` and `on error stop` are unchanged in spelling, frame-scoped in
  meaning. Net keyword count: −1.

- **Two rules make deferred checking safe.** A second raise arriving while one
  is still unacknowledged *escapes* the frame rather than shadowing the first;
  and returning — or ending the program — with an unacknowledged error re-raises
  at the call site. Together, no raise can vanish: forgetting a check produces
  noise, never silence.

- **Bare `error` acknowledges; `error.field` does not.** `if error then` is true
  exactly once per raise (so no stale-state trap), and `e = error` acknowledges
  and snapshots in one move, while `error.message` and friends read without
  claiming — which is what lets the block body describe what it caught.

- **Structured raises and traces.** `error { message: "...", balance: b }` raises
  with the extra fields on `error.details`, so a library can ship error *data*
  instead of a string to match on. `error e` re-raises a snapshot, preserving its
  original location and `error.trace` — an array of `{name, path, line, column}`,
  innermost first.

- The fatal stderr line is **byte-identical** to before, which is why all 333
  negative-suite cases pass this change unmodified. Design:
  `docs/error_model_design.md`; proof: `tests/run_error_model.sh` (17 cases) and
  `examples/on_error_goto_next_test.bas`.

- **`real_path(p)` and `file_type(p)`** — two filesystem questions gBASIC could
  not ask. `real_path` returns the canonical absolute path with `.`, `..` and
  every symlink resolved by the kernel, or `unknown` when the path does not
  exist; a path containing an interior NUL is refused rather than truncated.
  `file_type` returns `"file"`, `"folder"` or `"other"` (or `unknown`), and is
  the only way to ask whether a path is a directory **without raising** —
  `file_size` on a directory raises, and a raise cannot be caught, so code
  holding an untrusted path had no safe way to ask. Together they are what a
  containment check needs: a "starts with the root" test on the path a client
  sent can be walked out of with `..` and cannot see a symlink at all; the same
  test on the resolved path cannot.

- **`web.static(relative, root)`** — serve one file from under a root, with
  canonicalize-then-check: the path is resolved first and containment tested on
  the answer, on a separator boundary so a root of `pub` does not match
  `pub-secret`. A path resolving outside the root is 403 even when the file is
  really there; a directory is 404 rather than a listing; unknown extensions
  are served as `application/octet-stream` rather than guessed at. The body is
  read whole, so this is for pages and assets, not large downloads.

- **`web` — a route table as data** (`stdlib/web.bas`, `docs/web_routing.md`).
  Routes are `{ method, path, handler }` records validated when the table is
  built, so an unknown verb, a malformed pattern, an uncallable handler or two
  routes that can never be told apart raise at startup rather than becoming a
  404 at 3am. `{id}` captures one segment and `{rest...}` the remainder, both
  reaching the handler as `req.params`. Matching is decided by specificity —
  static beats `{id}` beats `{rest...}` — so `/products/new` wins over
  `/products/{id}` however the table is ordered. `web.dispatch` returns a
  response record the WebServer takes verbatim, answering 404 for an unknown
  path and **405 with an `allow` header** for a known path and the wrong verb.
  `web.resolve` is the same matching with no handler called, and `web.paths`
  reports the table as sorted `"METHOD /path"` lines.

- **`webserver.listen` can bind an address** — `webserver.listen(8080,
  { address: "0.0.0.0" })`. Omitting the option still binds `127.0.0.1`, so a
  server stays private until its author publishes it deliberately. `address`
  takes a numeric IPv4 or IPv6 address; a hostname is refused rather than
  resolved (no name lookup at bind time), and an unknown option field is
  refused by name rather than ignored. The returned record gains `address`,
  reported by the socket itself the way `port` already is. A dual-stack
  listener (`"::"`) reports IPv4 peers in `request.remote_ip` as ordinary
  dotted quads rather than `::ffff:`-mapped, so address comparisons behave the
  same on either kind of listener.

- **Named, first-class watchers** — `watch recalc(a, b) … end watch` registers
  the watcher and binds `recalc` to a watcher value: `unwatch recalc` turns it
  off (a quiet no-op on an already-off handle), `watchers()` returns the live
  handles, `.name`/`.targets` identify one, and re-declaring a bound name
  **replaces** the old registration so setup code is safe to re-run. Handles
  compare by identity (`=`/`!=` only) and are refused by `encode` and actor
  `send`; named declarations are top-level only. The anonymous `watch(...)`
  form is unchanged. `unwatch` is a new reserved word.

---

## 0.1.0-rc2 — 2026-08-20

Five days after rc1: the datetime/duration redesign in full, two loop
constructs, and an xlsx correctness campaign measured against 15,871 real
Enron workbooks. Still a release **candidate** — the CLA question is open and
0.1.0 final waits on it.

### Language

- **Counted `for`** — `for i = a to b [step c] … end for`. The counter keeps
  its last value after the loop (this differs from QBasic).
- **Post-test loops** — `do … loop until <expr>` and `do … loop while <expr>`.
  `loop` and `until` remain usable as variable names and as `goto` labels.
- Modifier verbs accept the base spelling alongside the participle:
  `(upper)=`, `(lower)=`, `(trim)=` now work like `(uppered)=` and kin.
- `p = $19.99` now fails with a teaching error — money is a modifier
  (`p(USD)= 19.99`), not a literal, and the message says so.
- A runtime error inside a `load`ed library now names that library and the
  line inside it, instead of pointing at the caller's `load` line.

### Datetime and duration (the redesign — breaking changes)

The whole layer was redesigned; `docs/datetime_design.md` is the contract and
`docs/datetime_cookbook.md` (12 executable, suite-enforced recipes) the tour.

- **Month arithmetic uses the accountant's rule**: `jan31 + 1 month` is
  Feb 28, not Mar 3 — years/months clamp the day, then exact parts apply.
  Round-trips deliberately do not hold at month-end.
- **Durations are a (months, seconds) pair, never blurred**: `1 month =
  30 days` is now *false* (it was true — and simultaneously true for
  31 days). Ordering month-bearing durations against exact ones refuses.
  Signed durations; `datetime − datetime` yields a signed exact duration;
  `×`/`÷` with canonical results.
- **Dot extraction** — `d.year`, `d.month`, `d.day`, `d.weekday` (ISO:
  Monday=1…Sunday=7), `d.time` (exact duration since midnight), and kin.
  Reading a field finer than the value's declared precision yields `unknown`.
- **Business calendars as data** (`stdlib/dates.bas`) — `dates.calendar(spec)`
  with `weekend:`, `holidays:` (user-supplied data by design; gBASIC ships no
  national packs), `hours:`, `observe: "nearest"|"forward"` for observed
  holidays; `is_business_day`, `next/previous_business_day`,
  `add_business_days`, `business_days_between`, `dates.merge` (mutual
  working days obey the conjunction law), `dates.between`.
- **Recurrence as data** — `dates.matches(d, rule)`, `dates.select(rule,
  range)`, `dates.series(rule, bounds)`: `nth:`/`weekday:`/`day:`/`month:`/
  `when:`/`except:`/`roll:` vocabulary ("every third Thursday", "first
  Tuesday after the 15th", RRULE BYDAY/BYSETPOS/BYMONTH shapes). A miss is
  `unknown`; a malformed rule raises.
- **Business-hours arithmetic** — `add_business_hours` (an SLA clock that
  pauses overnight, over weekends and holidays), `business_hours_between`,
  `is_business_time`, with the round-trip law tested.
- **Timezones at the edges** — `to_zone`/`from_zone`/`zone_offset`/
  `zone_resolve` over IANA names; UTC timeline, civil calendar. DST policy
  matches Temporal's "compatible"; unknown zones are refused rather than
  silently UTC; all-day values are refused (no instant).
- **Scheduling** (`stdlib/schedule.bas`) — `slots` (a physician-style
  appointment grid) and `layout` (sessions packed into business days,
  bumping over breaks; the oversized are reported by name in `unplaced:`).

### xlsx

Measured against the full 15,871-workbook Enron corpus, cells with formulas
judged against Excel's own cached results: **disagreeing cells fell from
461,578 to 64,227 and fully-agreeing workbooks rose from 91.1% to 95.7%**
(`docs/xlsx_design.md` §13.Z–§13.AE record every step and its measurement).

- **Defined names** — `<definedNames>` resolve by lexer-level splice,
  including sheet-qualified scope (`Sheet!name`) and local-over-global
  shadowing; names for ranges flatten correctly in argument positions.
- **Implicit intersection** — a range in a scalar slot takes its element on
  the formula's own row/column, per Excel's pre-dynamic-array rule.
- **Coercion fixed to Excel's rules** — the empty *string* does not coerce
  to a number (`""+1` is `#VALUE!`) while the empty *cell* is 0; text dates
  in `DD-MMM-YYYY` coerce (English month names, deliberately locale-narrow).
- **Lookup/criteria empty-cell rules** — an empty-cell lookup key and an
  empty-cell criteria are 0 (`VLOOKUP`/`HLOOKUP`/`MATCH`, the IF-criteria
  family); the empty *string* stays text in both places.
- **Deleted-reference literals** — `Sheet!#REF!` in formula text evaluates
  to `#REF!` instead of failing to tokenize.
- **SUMIF-family error handling** — errors on non-matching rows are skipped;
  a matched cell's error still propagates. Empty arguments (`SUM(1,,2)`,
  trailing commas) contribute empty, not `#VALUE!`.
- **Honest refusals, priced by name** — CSE array formulas (`t="array"`),
  external-workbook references *and* external-workbook defined names
  (`[1]!Name`) are reported unavailable rather than answered plausibly wrong;
  recalc never overwrites a cached value it cannot recompute.
- Corpus instruments committed: `tools/xlsx_corpus_*.sh` (check / report /
  blockers / disagree), frozen-binary + per-worker-file methodology.

### Documentation

- `docs/datetime_cookbook.md` — 12 recipes, executable and suite-enforced
  like the xlsx cookbook.
- A first-twenty-minutes on-ramp for newcomers (tutorial + UNLEARN "names
  that nearly work").
- `docs/xlsx_design.md` §13.Z–AE — the corpus campaign, each fix measured.

---

## 0.1.0-rc1 — 2026-08-15

The first tagged release. gBASIC has been developed since 2026-05-02 (366
commits) without a prior tag, so this entry describes the shipped surface by
subsystem rather than diffing against a previous version.

A release **candidate** rather than 0.1.0: three defects that prevented the
project from building at all on current Ubuntu were found and fixed on the day
this was cut (see *Portability* below), and none of them were caught by the test
suite. That is a statement about how little exposure the build has had outside
one developer machine, and an rc gives the packaging configurations a chance to
be exercised by someone else first.

### Language and runtime

- Tree-walking interpreter for a BASIC-family language, in C11 with no required
  third-party dependencies. `gbasic` lexes, parses and evaluates `.bas`/`.gb`.
- Values: numbers, strings (binary-safe, UTF-8 aware), booleans, arrays,
  records, dates/times, durations, money, files, functions, regexes, plus
  `unknown` and `nothing` as distinct absences.
- Records and arrays are shared, refcounted and copy-on-write, preserving value
  semantics without copying on every read.
- Modifiers (`(...)=` clauses), watchers, `consider` blocks, locks, structured
  errors, `on error resume next`.
- **Policy-Based Inheritance (PBI)** — `copy`/`link`/`reset`/`exclude` field
  policies with `new` derivation.
- **First-class functions** — function values, methods via `this`, dotted-def
  attachment, `constructor`. (Closures are *not* implemented.)
- **Multiprocessing** — shared-nothing actors over fork+exec, `spawn`/`send`/
  `receive`/`self`, selective receive with timeout, handle passing over
  `SCM_RIGHTS`, and `monitor`/`demonitor` death notification.
- **Unicode** — codepoint operations, byte builtins, `\u{}` escapes.
- **Regex as a value kind**, overloading `contains`/`replace`/`split`, with
  `match`/`match_all` for the cases a literal API cannot express.
- Bitwise builtins (`band`/`bor`/`bxor`/`bnot`/`shl`/`shr`/`rotl`/`rotr`).

### Language additions since 0.1.0-rc1

- **Counted `for`** — `for i = a to b [step c] … end for`. gBASIC previously had
  only `while` and `for each`, so every counted loop was a hand-rolled counter;
  that idiom appeared 22 times in shipped code, including the standard library.
  `to` is inclusive, `step` defaults to 1 and may be negative or fractional,
  bounds are evaluated once at entry, and `step 0` raises rather than hanging.
- **Post-test loop** — `do … loop until c` and `do … loop while c`, for the
  "run at least once, then decide" shape `while` cannot express. There is no
  pre-test `do while … loop`, because `while` already is one, and no
  `repeat … until`, because `repeat` is a string builtin. `loop` and `until`
  never begin a statement and so remain usable as variable names and as labels;
  `do` does, and is reserved like `while` and `for`.

### Datetime and duration arithmetic (docs/datetime_design.md §4)

The floor of the datetime redesign, and three genuine bug fixes:

- **`Jan 31 + 1 month` is now `Feb 28`**, not `Mar 3` — the accountant's rule:
  years and months are added first, the day is clamped to the resulting month,
  then exact parts (weeks/days/hours/minutes/seconds) are added as elapsed
  time. The old behaviour added "the number of days in the starting month",
  which is right everywhere except month-end — where invoices live.
- **Duration comparison worked in no direction and now works in every one.**
  Durations fell through to numeric coercion (the PLAT-EQ defect, fixed for
  arrays and records, missed for durations), so every equality was true and
  every ordering false — `(1 month) = (30 days)` *and* `= (31 days)` were both
  true. Now: equality compares (months, seconds) pairs (`1 year = 12 months`,
  `1 week = 7 days`, `1 month = 30 days` is **false**); ordering is a total
  order on exact durations, and ordering a month-bearing duration is refused —
  a month has no fixed length.
- **The missing arithmetic exists**: `datetime − datetime` → signed exact
  duration; `duration ± duration`; `duration × n` and `/ n` (months scale only
  by integers; seconds round to the whole second). Results are canonical:
  `(45 minutes) * 4` is `3 hours`.

### Datetime component extraction (docs/datetime_design.md §3)

`d.year`, `d.month`, `d.day`, `d.hour`, `d.minute`, `d.second`, `d.weekday`
(ISO Monday=1…Sunday=7), `d.dayname`, `d.day_of_year`, `d.precision`, and
`d.time` (an exact duration since midnight). A field finer than the value's
precision reads as `unknown`; an unknown field *name* raises. Durations answer
their stored components and `total_seconds`, which is refused for
month-bearing durations. Previously there was no way to get 2026 out of a
datetime as a number short of slicing its string.

### Business calendars (docs/datetime_design.md §5, `stdlib/dates.bas`)

Calendars are data — `dates.calendar({ weekend:, holidays:, hours: })`, passed
explicitly to `is_business_day`, `next`/`previous_business_day`,
`add_business_days`, and `business_days_between` (counted over `(a, b]`,
signed, convention stated because half-open intervals are where calendar bugs
live). Holidays are normalised to day precision at construction, so a holiday
supplied as a full timestamp still blocks the day. `dates.merge(cals)` unions
constraints — weekend ∪, holidays ∪, hours intersected — with the tested law
`is_business_day(d, merge([a,b])) = is_business_day(d,a) and
is_business_day(d,b)`, which is why finding mutual meeting days needs no new
search machinery. `dates.between(a, b, "days"|"months"|"years")` answers the
calendar difference, consistent with clamping by construction (Jan 31 → Feb 28
is 1 month, exactly as Jan 31 + 1 month is Feb 28). An empty calendar makes
lookups fail fast rather than hang.

### Date selectors (docs/datetime_design.md §7, `stdlib/dates.bas`)

One spec-record vocabulary, three verbs: `dates.matches(d, spec, cal)`,
`dates.select(spec, anchor, cal)` (the one day, or `unknown` on a miss),
`dates.series(spec, bounds, cal)`. "Third Thursday of the month", "first
Tuesday after the 15th", "first business day before a deadline", "every third
Thursday at 14:00 all year", "payroll every 2 weeks rolled off holidays" are
all one-liners, and every series element satisfies `matches` with the same
rule — the two verbs verify each other in the tests. Strictness lives in the
anchor names (`after` vs `on_or_after`); roll conventions include the finance
`modified` rule; monthly stepping is multiplicative from the start, so
Jan 31 → Feb 28 → **Mar 31**, not Feb-28-forever. The series sub-rule is
`when:` and bounds are `{from:, through:|count:}` — `on` and `to` are keywords
that cannot follow a dot.

### Scheduling (`stdlib/schedule.bas`)

`schedule.slots(day, spec, cal)` cuts a working day into appointment slots
(the physician grid); `schedule.layout(plan, days, cal)` packs ordered
sessions into business days around immovable breaks — sessions keep their
order, one that misses the day end moves **whole** to the next day, and one
that fits nowhere is reported in `unplaced:` rather than dropped. With this,
every planned v1 layer of the datetime redesign is built.

### Two ergonomic debts cleared

- The string modifiers accept both spellings: `(upper)=` beside `(uppered)=`,
  likewise `lower`/`lowered` and `trim`/`trimmed`. The near-miss
  (`assign modifier not found: upper`) was the most-hit trap in UNLEARN; the
  modifier namespace is separate from builtins, so `(upper)=` and the function
  `upper()` never collide.
- `p = $19.99` now fails with a teaching error — `'$' is not a money literal;
  write p(USD)= 19.99` — instead of `unexpected token`. Sigils privilege one
  currency and change over time; money stays a modifier from a plain number.

### Observed holidays and month constraints (`stdlib/dates.bas`)

`dates.calendar({ …, observe: "nearest" | "forward" })` moves a weekend
holiday's day off to a working day — nearest free weekday with ties forward
(the US federal rule; July 4 2026 is a Saturday, observed Friday July 3), or
always forward (the UK substitute-day style). Chained weekend holidays take
consecutive weekdays. Computed once at construction, so every downstream verb
inherits it. Specs also gain `month:` (a number or list — RRULE's BYMONTH),
so "the 15th of January and July" is one rule.

### Business-hours arithmetic (`stdlib/dates.bas`)

`add_business_hours` (signed), `business_hours_between` (signed), and
`is_business_time` — working time that pauses overnight, across weekends and
holidays. The clock starts at the next open; a deadline exhausting exactly at
close is due at close (rolling would silently extend an SLA); the window is
half-open; only exact durations are accepted. The round-trip law
`between(a, add(a, n)) = n` is tested over mixed durations.

### Timezones (docs/datetime_design.md §9)

`to_zone` / `from_zone` / `zone_offset` / `zone_resolve`, core builtins in the
epoch family over the system IANA database. UTC for the timeline, civil time
for the calendar, zone names at the edges — no zone field on datetimes, no new
kind. DST edges are named, never guessed: the compatible default (ambiguous →
earlier, gap → shifted forward) with `zone_resolve` exposing both instants.
Unknown zones and all-day values are refused — glibc's silent UTC fallback on
a bad `TZ` is exactly the plausible-wrong-answer class this design refuses.
Safe with actors (processes, not threads); `TZ` is saved and restored around
every call.

### Recurrence extension

`when:` without `nth:` in a series emits **every** matching day in the period
— `{ every: "week", when: { weekday: ["monday","wednesday","friday"] } }` is
the Mon/Wed/Fri standup as one rule. This closes the main expressiveness gap
against iCalendar RRULE's `BYDAY` lists; gBASIC's `nth`-over-candidates
already covered `BYSETPOS`. The timezone *position* is now recorded in the
design doc's §9: UTC for the timeline, civil time for the calendar, zone
names at the edges — intentions stored as rule + zone, never as future UTC
instants.

### Documentation (datetime)

`docs/datetime_cookbook.md` — 10 recipes covering the whole datetime surface
(precision, extraction, duration algebra, deadlines and ages, business
calendars, date expressions, recurring schedules, mutual calendars, convention
layout, appointment slots), enforced by `tests/run_datetime_cookbook.sh` with
the same cannot-drift harness as the xlsx cookbook (one shared sync tool). The
tutorial and reference gained the arithmetic rules and the calendar/selector
surface, and the keyword-after-dot trap is recorded in UNLEARN.

### Platform

- `--tokens`, `--ast`, `--add-loads`, `--json-diagnostics`, `--line-buffered`.
- `print to error` — the program's route to standard error.
- `try_decode(text)` — JSON decode that reports failure as a value rather than
  raising, sharing the parser with `decode` so both accept the same dialect.
- `source_outline(text)` — in-process structural outline over a reentrant parser.
- `process.*` — run a child, or start one and poll/read/wait/stop it.
- Filesystem metadata and `atomic_replace`.
- `gbasic-lsp`, a language server (built by `make dev`, not by `make`).

### Performance

Three per-element access patterns that were quadratic are now linear, each by
adding an index behind an unchanged API:

- **Strings** — reading a string variable no longer deep-copies; `len`/`mid`/
  `left`/`right` memoize the codepoint count and keep a sparse index, so
  backward scans are no longer quadratic.
- **Arrays** — shared refcounted storage with copy-on-write.
- **Records** — a hash index from name to slot for records above a size
  threshold, plus the same copy-on-write sharing.

Repeated string concatenation with `+` remains quadratic and is deliberately
used as the negative control in the complexity test tiers.

### Correctness fixes worth calling out

- `print` and `string()` now share **one** renderer. `print` previously emitted
  `[?, ?]` for a string array and the literal `{record}` for a record — a record
  could not be displayed at all. Display is now total and never raises.
- Numbers render as the **shortest decimal that reads back identically**, bare
  or nested. `265550.75` used to print as `265551`.
- `=` on arrays and records is deep and structural. Both sides previously fell
  through to a numeric coercion where any two compound values compared equal,
  which silently affected `contains`, `find`, `remove_value` and `consider`.

### Spreadsheet pipeline (xlsx)

Requires zlib and libxml2.

- Reads and writes `.xlsx` through a hand-written ZIP container and a part tree
  that **discards nothing**, so an existing workbook can be edited and saved
  with every unmodelled part preserved byte-for-byte. Saves are deterministic.
- A formula evaluator validated against Excel's own cached values via
  `xlsx.check`, dependency-ordered recalculation across sheets, shared formulas,
  cross-sheet and external references, and the text/math/lookup/clock families.
- Measured against a 15,871-workbook corpus of real Excel files: **97.38%
  cell-level agreement**, zero read errors, 91.1% of workbooks with no
  disagreement at all.
- Layered libraries above it: `grid` (a messy sheet into clean frames),
  `consolidate` (many differently-shaped sources into one frame), `dbframe`
  (a frame into a SQLite table), and `xlsx.to_sql` / `xlsx.apply` (a column
  formula compiled to SQL or applied vectorised over a frame).

### Statistics

`stdlib/stats.bas` and friends, in pure gBASIC: distributions, matrix toolkit,
OLS, seedable RNG and resampling, data frames, inferential tests, GLMs,
clustering and PCA, time series through ARIMA/GARCH on a shared MLE optimizer,
power analysis, robust standard errors, mediation/moderation, and econometric
diagnostics. Field cookbooks for the social/behavioral and econometrics/finance
clusters.

### EDGAR suite

`stdlib/edgar.bas` plus `fundamentals`, `forensics`, `insiders`, `ownership`,
`mdna`, `screener` and `llm`. Built against real SEC data captured under an
authorized identity (see `examples/fixtures/edgar/MANIFEST.md`). All 33 work
packages in `docs/edgar_suite_development_plan.md` are complete.

Deliberately **not** included: the network forms of `report_13f` and 13D/G
full-text search, grants/exercises, and full-market acceptance against bulk
data. No test performs network access.

### GUI

- `gi` — a generic GObject-Introspection bridge (GTK 4 path), plus `gtk.bas`,
  `sourceeditor`, `gtkui` (a declarative reconciler) and `datagrid`.
- `gui` — the older GTK 3 record-driven module, still an experimental proof of
  concept. Prefer `gi` for new work; the two cannot share a process.

### Other modules

`sqlite`, `pg` (PostgreSQL), `webclient`, `webserver`, `xml` (tree and
streaming), and libcrypto-backed crypto builtins with `stdlib/crypto.bas`.

### License

gBASIC is **dual-licensed**. `LICENSING.md` is the map, and every file declares
its own license with an SPDX identifier.

- **Apache-2.0** (`LICENSE`, verbatim, md5 `3b83ef96387f14655fc854ddc3c6bd57`) —
  the language, the interpreter, every C module compiled into it *including the
  whole xlsx engine*, and 14 of the 24 standard libraries.
- **AGPL-3.0-or-later** (`LICENSE.AGPL-3.0`, verbatim from gnu.org, md5
  `eb1e647870add0502f8f010b19de32af`) — the spreadsheet-to-database pipeline
  (`grid`, `consolidate`, `dbframe`) and the EDGAR securities-analysis suite
  (`edgar`, `fundamentals`, `forensics`, `insiders`, `ownership`, `mdna`,
  `screener`). A commercial license for these is available.

Writing gBASIC programs, or embedding the interpreter, is Apache-2.0 and
unrestricted. The xlsx *engine* is Apache because it compiles into the binary
and could not carry a different license without making the whole interpreter
AGPL; what is AGPL is the layer built on top of it.

No Apache-licensed file depends on an AGPL one — the dependency graph was
checked, and the AGPL libraries are leaves. The docs gate enforces that every
stdlib library declares a license and that it matches `LICENSING.md`.

The repository previously carried no license at all, which meant default
copyright applied and nobody had permission to use it. `make install` places
both license texts, `NOTICE` and `LICENSING.md` under `$PREFIX/share/doc/gbasic`.

### Packaging

- **`make install PREFIX=...` installed a binary that looked somewhere else.**
  The stdlib path is compiled in (`GBASIC_DEFAULT_STDLIB`), but make cannot see a
  changed `-D`, so `make && make install PREFIX=$HOME/.local` — the sequence the
  Makefile itself recommends — installed an already-built binary still pointing
  at `/usr/local`. Nothing errored; `load` simply failed later, or silently
  resolved against a different gBASIC's stdlib. A stamp now invalidates the two
  objects that carry the path, and only those.
- `make install-lsp` installs `gbasic-lsp`, which previously had no supported
  route to a `PATH`. Kept separate from `make install` so a plain install stays
  lean; `make uninstall` removes both, plus the doc directory.

### Portability

- **riscv64** is a supported target; the suite runs on Ubuntu 24.04 riscv64.
- Fixed: `gi_repository_dup_default` does not exist in girepository-2.0 before
  ~2.88 (absent in 2.80.0 and 2.84.1). The build enabled `HAVE_GIR` on
  `pkg-config --exists` with no version floor and then failed to **link**,
  taking the whole binary with it, on Ubuntu 24.04 LTS and 25.04. Now uses
  `gi_repository_new()`.
- Fixed: libxml2's structured-error handler gained a `const` in 2.12.0. Against
  2.9.14 that is a warning under GCC 13 and an **error** under GCC 14, so
  Ubuntu 25.04 could not compile. The signature is now selected on
  `LIBXML_VERSION`.
- Fixed: the GTK 3 `gui` module had not compiled since 2026-07-23, still using
  the array layout that copy-on-write replaced.
- Fixed: `tools/check-deps.sh` named two packages that do not exist on
  Debian/Ubuntu (`libxcrypt-dev`, and `libgirepository1.0-dev` for a
  `girepository-2.0` module). Because `--install` issues a single `apt-get`,
  one bad name meant nothing was installed.
- The example and negative suites now **skip** cases whose module is compiled
  out instead of failing them. A build with no optional dependencies previously
  failed 34 of 182 examples for behaving exactly as documented.

### Documentation

`docs/README.md` indexes every document and marks each **Shipped**, **Proposal**,
**Partial** or **Record**, so a design for unbuilt work cannot be mistaken for a
description of working behaviour. `tests/run_docs_gate.sh` fails if a document is
missing from the index or if the index links to something that does not exist.

Six stale status lines were corrected — `xml`, `pbi`, `ari`, `statistics`,
`edgar` and `llm` all claimed unbuilt what ships with passing goldens. The xml
one had caused a working module to be filed as a release blocker.

`docs/xlsx_cookbook.md` is a 12-recipe tutorial for the spreadsheet library,
covering all fifteen `xlsx.*` calls and the `grid`/`consolidate`/`dbframe`
layers above them. Every code block and every output block on the page is
checked byte-for-byte against a real file in `examples/xlsx_cookbook/` and its
recorded output, so the page cannot drift from the product:
`tools/sync_xlsx_cookbook.sh` copies both in, and `tests/run_xlsx_cookbook.sh`
fails while any of them disagree — including the case a run-only suite would
wave through, where a comment-only edit leaves the output identical.

`CONTRIBUTING.md` covers building, running the suites, and the house rules —
and states plainly that code contributions are not being merged yet, pending a
Contributor License Agreement.

### Testing

CI (`.github/workflows/ci.yml`) builds three configurations on every push: all
optional modules enabled, none enabled, and install-to-a-prefix-then-run-from-it.
Each is a configuration that was genuinely broken and invisible from a developer
machine — which is the failure class tests cannot reach, since a `#if` guard and
a `pkg-config --exists` check are both blind to the configuration they did not
select.

216 example goldens, 303 negative cases and 45 suite runners. Goldens are
compared byte-for-byte. Optional-dependency suites skip cleanly when their
library is absent.

### Known limits

- Not stable. The language surface may change before 1.0.0.
- No closures, no exponent literals (`1e20` lexes as a duration — use
  `number("1e20")`), and repeated string `+` is quadratic.
- `valgrind` has no riscv64 port, so the memory tiers can only skip there;
  ASan/UBSan work but report use-after-free with degraded diagnostics.
- GUI suites need a display and skip without one.
- `use`/`--add-uses` is legacy; prefer `load`/`--add-loads`.
- Many documents in `docs/` are design proposals, not descriptions of shipped
  behavior. Check the status line at the top of each.
