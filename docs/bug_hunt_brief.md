# A brief for a bug-hunting session

**Status:** Record. Written 2026-12-25 for a separate session — a different
model, deliberately — to look for defects this project's own tests cannot see.
Matthew's idea, from 2026-12-18: *"a different AI model and different session
might find things you would miss."*

## 1. Why you exist

gBASIC has **292 test suites**, and on a good day 287 pass with 0 failures. That
number is the problem as much as the reassurance: the suites were written
alongside the code, mostly by the same session that wrote the code, so they
encode its author's idea of what could go wrong. Three defects found this month
came from outside that loop:

- **G67** — `5.5 hours` silently meant five hours, found by the session writing
  the gBASIC books while writing a chapter, not by any suite.
- **`spawn` broken in the installed MSIX** — found by installing the package on
  a clean Windows VM. No suite runs gBASIC *as a user receives it*.
- **A signed Windows package with no GUI and no HTTP client** — found by asking
  the binary `--modules` rather than trusting the build.

Your job is to be outside that loop on purpose. **You are not here to add
coverage to what is already covered.**

## 2. The evidence standard, which is not negotiable

This repository's working rules are in `CLAUDE.md` and `AGENTS.md`. The ones
that bind you:

- **A finding is a reproduction, not a suspicion.** A report that says "this
  looks wrong" costs Matthew triage and returns nothing. Produce the smallest
  input and the exact commands that fail, and say what you expected instead.
- **Measure, don't assume.** Say what you ran and what it printed.
- **Never mark anything "verified".** Say what you measured and what you did not.
- **A check that cannot fail is not a check.** Before reporting that something
  passes, confirm your probe can fail: perturb the thing and watch it go red.
  Four times in the week before this brief, an instrument here answered a
  different question than the one intended — `az account show` reads a cached
  file and makes no network call; `strings` misses Qt resource names because
  they are UTF-16; output piped through `tail` or `grep` hid the real error
  three separate times.
- **Report what you could not check.** An honest gap is worth more than a
  confident guess.

## 3. Tree rules — read these before you run anything

- **Work in your own `git worktree`.** Two sessions building in one checkout
  produces `./gbasic: Permission denied` and `timeout: failed to execute
  process` — failures that look exactly like product defects and are not.
- **Never push.** Report; Matthew decides what lands.
- **Never run suites while a gate is running** in the main tree
  (`tests/run_all.sh`, about three hours, twice per push). Ask first.
- **The Windows VMs share the physical machine.** `win11` is the build VM;
  `win-clean` is a pristine Windows kept for release testing and has a snapshot
  called `pristine` that must not be spent casually. Ask before starting
  either, and never while a gate runs.
- **Before writing gBASIC**, read `docs/ai/START-HERE.md` and `UNLEARN.md`, then
  `gbasic --rules`. The language diverges from QBasic/VB in ways that fail
  silently; `--check FILE` parses and resolves every call without running.
- **When you work around a gBASIC limitation or surprise**, append to
  `/DOGFOOD.md` before continuing. That log is how the language earns its fixes.

## 4. What is already well covered — do not start here

- **Differential and oracle testing.** 72 suites drive generated input past an
  independent oracle (Python's `decimal`, `sqlite3`, `csv`, `email`, `codecs`,
  `zipfile`, `isodate`, `jsonschema`, `zeep`, `fontTools`, pyte, LibreOffice,
  openssl, ssh-keygen). Correct answers are well established.
- **Memory safety on the happy path.** valgrind tiers across most suites, ASan
  and UBSan over the C tiers on both platforms, helgrind on the kernel.
- **Refusals.** Negative goldens, `tests/refusals`, and the error/warning model
  suites cover a great many *deliberate* rejections.
- **Shapes, cost and complexity.** Shape-ratio tiers assert that indexing,
  string access, frames and vectors are not quadratic; callgrind tiers pin
  instruction counts for hot paths.

## 5. Where to look, in priority order

### 5.1 Malformed input — the open flank

**There is no fuzzing in this tree.** No `LLVMFuzzerTestOneInput`, no AFL, no
property-based crash search — verified 2026-12-25. The suites ask *"does the
right answer come out?"* and *"is this bad input refused with the right
words?"*. Nothing asks *"what does an arbitrary 4 KB do?"*

Every one of these reads input a program did not write, and each has a suite
that tests its correct behaviour and not its robustness:

| surface | reader | suite that exists |
| --- | --- | --- |
| the language itself | `src/lexer.c`, `src/parser.y` | run_negative, run_parse_exit |
| portable value encoding | `serialize` v3 | run_serialize |
| delimited text | `csv` | run_csv |
| JSON | `json_decode`, `try_decode` | run_json_strict, run_try_decode |
| XML | `xml` (libxml2) | — |
| spreadsheets | `xlsx` (zip + XML) | run_xlsx |
| archives | `zip` (zlib) | run_zip |
| mail | `mail.parse` | run_mail_parse |
| PDF | `pdf` (poppler) | run_pdf |
| typed text | `notation` | run_notation |
| regex | PCRE2 wrappers | run_regex |
| **G-SQL on disk** | the LSM store, table layer | run_gsql_io, run_gsql_table |
| **G-SQL on the wire** | the owner's framing | run_gsql_owner |

The last two are the most interesting: a database file and a socket frame are
both attacker-reachable in a deployed system, and both have hand-written
binary parsers.

What would make this real: a libFuzzer or AFL harness per reader, seeded from
the suites' own fixtures, run under ASan. A crash, a hang, or unbounded memory
on any input is a defect regardless of how unlikely the input looks.

### 5.2 gBASIC as a user receives it

No suite runs the **installed** product. `spawn` was broken in the MSIX for
weeks while every suite passed, because the package redirects `%TEMP%` and the
mailbox path went over AF_UNIX's 108-byte limit — invisible to a build tree.

Ask what else differs once installed: the `.deb` and `.rpm` (installed into a
second container by `tools/build-linux-package.sh`, which is a start), the
portable tarballs and the new Windows `.zip`, and `make install` to a prefix.
Paths, permissions, read-only install directories, a user with no `$HOME`, a
service account, a long user name (that last one is what hid the MSIX defect).

### 5.3 A real server database over ODBC

`run_odbc.sh` runs hermetically against the SQLite3 ODBC driver. Every claim the
`odbc` module makes about a **server** — catalog calls, bound parameters across
a network, `odbc.insert`'s all-or-nothing batching, the exact-number rule for
`bigint`/`decimal`, transactions — is unexercised. SQL Server now runs on the
`win11` VM on port 1433 and `GBASIC_ODBC_CONNECTION` exists for exactly this.
Ask Matthew before using it; the books session set it up.

### 5.4 Concurrency beyond one suite

helgrind runs on the kernel. The actor runtime, the G-SQL owner and its forked
readers, and the web worker pool are all concurrency-heavy and lightly raced.
Interleavings, signals arriving mid-operation, a peer dying at the wrong
moment, a reader reaped during a compaction.

### 5.5 The arithmetic of money, time and exactness

Not because it is untested — it is heavily tested — but because it is where a
wrong answer costs a user most, and where a *silent* wrong answer is possible.
G67 was exactly this: a duration literal that parsed, ran, printed something
plausible and was wrong. Look for the shape rather than the instance — places
where a value is accepted, transformed and printed without anything asserting
the transformation.

## 6. How to report

One finding per report, with: the smallest input that shows it; the exact
commands and their output; what you expected and why; whether it affects a
shipped artefact or only the build tree; and what you did **not** check. If you
believe something is a defect but cannot reproduce it, say so in those words.

Findings go to Matthew. He decides what is a defect, what is a decision, and
what lands.
