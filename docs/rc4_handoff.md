# 1.0.0-rc4: handoff to the three qualifying sessions

**Status: RECORD** (instructions, not a description of behaviour). Written
2026-12-25. Three sessions qualify this candidate and they must all target
**the same one**: a session that tests a different tree has measured a build
nobody is going to ship.

## The candidate, which every section below means

**The candidate is `v1.0.0-rc6` since 2026-12-26.** rc4 could not be packaged
on Windows at all; rc5 packaged, installed, ran and spawned, and then could not
`--build` from the installed package. Each superseded row is kept so that a
report naming an older candidate can still be placed.

| | rc6 (the candidate) | rc5 | rc4 |
|---|---|---|---|
| tag | `v1.0.0-rc6` | `v1.0.0-rc5` | `v1.0.0-rc4` |
| commit | `5a1c5d77b17308eba353173a5013075d5ab82ad7` | `6d0cdb3b2…` | `65cb64ba5…` |
| `--version` says | `gBASIC (Good BASIC) 1.0.0-rc6` with **no `+revision` suffix** | `…-rc5` | `…-rc4` |
| MSIX/package version | `1.0.0.6` | `1.0.0.5` | `1.0.0.4` |

Across all three, `src/`, `stdlib/` and `include/` differ only by the
scratch-directory fix (`d6f7d13b`, Windows `--build` only) and the version
literals, so **a finding against any of them is a finding against rc6** and
nothing already reported needs retesting for the change of candidate.

**A `+revision` suffix means you are not on the tag.** `GBASIC_REVISION` is
empty exactly when `git describe --tags --exact-match HEAD` succeeds, so
`1.0.0-rc6+5a1c5d77` is a snapshot of something near the candidate and not the
candidate. Check this before you report anything.

Each section is self-contained. Read your own and ignore the others.

---

## A. The clean Windows installation session

**What you are answering:** does the Windows package install and work on a
machine that has never held a gBASIC build? This is the gate rc3 was cut for,
and **rc3's result does not carry over** — `src/main.c`'s source-reader split
and `src/eval.c`'s conversion guards are on every platform's path, so the
binary you are testing is not the one that passed before.

### Build it

In an **MSYS2 CLANG64** shell (not MINGW64, not a plain MSYS shell), in the
`gbclang` checkout, on the tag:

```sh
git fetch --tags && git checkout v1.0.0-rc4
./gbasic.exe --version        # must print 1.0.0-rc4 with NO +suffix
tools/build-msix.sh           # also emits the portable .zip
```

The script sets `WINDOWS_QT=1` itself and will refuse: a shell that is not
CLANG64, a binary with modules left out, and a tree that is not the tag it
claims to package. Those three guards each exist because of a real mistake —
do not override them with `MSIX_ALLOW_PARTIAL` or `MSIX_ALLOW_UNTAGGED` for a
release build.

**Check the version metadata before installing anything:** the manifest must
carry `Version="1.0.0.4"`. `.3` means you built rc3; `.0` means the version
convention regressed.

### Traps that cost time on rc3

- **The wrong tree.** There is an old `windows-port` checkout at
  `C:\Users\matth\development\gbasic`. The one that builds is **`gbclang`**.
  A perfectly valid, correctly signed package of a three-week-old tree is what
  that mistake produces, and nothing downstream can see it.
- **`&&` is not a statement separator in PowerShell 5.1.** Run commands one at
  a time, or use `;`.
- **`Add-AppxPackage` needs an interactive logon** and fails over key-based
  SSH with `0x80070005`; `Remove-AppxPackage` works over SSH. So: remove over
  SSH if you like, install at the console.
- **A rebuilt candidate collides with itself.** Four version numbers cannot
  carry `+revision`, so a second build of rc4 is still `1.0.0.4` and Windows
  refuses it with `0x80073D19`. Remove the installed one first.

### What must be done AT A CONSOLE, and why (measured 2026-12-25)

**None of the signing or installing can be driven over SSH.** Three separate
failures, each a credential or key bound to the interactive logon:

| step | over key-based SSH |
|---|---|
| `az account get-access-token --scope https://codesigning.azure.net/.default` | `Decryption failed: [WinError -2146893813] Key not valid for use in specified state` — DPAPI will not decrypt the token cache |
| `New-SelfSignedCertificate` (even a TEST cert) | `Access denied. 0x80090010 (NTE_PERM)` — key container bound to the logon |
| `Add-AppxPackage` | `0x80070005`. `Remove-AppxPackage` *does* work over SSH |

`az account show` is **not** a test of the first: it reads a cached profile and
makes no network call. Only the scoped token request is.

What this leaves: the portable `.zip` builds headlessly and the MSIX does not,
at any signature level. So the sequence below is **console work on the build
VM, then console work on `win-clean`** — and it is written to be typed, because
`win-clean` has no clipboard channel (rc3's session was hand-typed).

#### On the build VM, at the console

```sh
# an MSYS2 CLANG64 shell
cd /c/Users/matth/development/gbclang
git fetch --tags && git checkout <the candidate tag>
./gbasic.exe --version          # the tag, with NO +suffix
az login                        # interactive; this is what SSH cannot do
MSIX_SIGN=azure tools/build-msix.sh
```

Expect both artifacts: `build/msix/gbasic-<version>-x64.msix` and
`build/msix/gbasic-<version>-windows-x64.zip`. Record both SHA-256 sums. A zip
built twice never matches by hash (archives embed timestamps) — compare the
BYTE SIZE, which is stable.

Before going further: the manifest must carry `Version="1.0.0.N"` for candidate
`rcN`. `tools/build-msix.sh` with `MSIX_DRY_RUN=1 MSIX_DRY_REPORTED=<version>`
prints every name it will use without building anything, and needs no SDK.

#### On `win-clean`, at the console, from the `pristine` snapshot

Keep the typing short — serve the package over the LAN rather than retyping
paths. Then, in order:

```powershell
Add-AppxPackage -Path <the .msix>
gbasic --version
```

1. **Install** — no SmartScreen warning, no certificate prompt.
2. **Version** — prints the candidate, no `+suffix`.
3. **Execution** — a program that prints something.
4. **Spawning, FROM THE INSTALLED PACKAGE.** This is the one that cannot be
   substituted: spawn works unpackaged on every build, and failed *only* inside
   the MSIX on rc3, because a packaged app's `%TEMP%` writes are redirected and
   gBASIC measured one path while the kernel bound another. Run a program that
   spawns an actor and reads a reply back.
5. **AOT** — `gbasic --build prog.gbas -o prog`, then run `prog.exe`.
6. **Standalone deployment** — move that `.exe` to a folder with no gBASIC tree
   and no `GBASIC_PATH`, and run it there.
7. **Uninstall** — `Remove-AppxPackage` (this part does work over SSH, if you
   would rather do it from here afterwards), then confirm `gbasic` is gone from
   `PATH`.

**A rebuilt candidate collides with itself**: four version numbers cannot carry
a revision, so a second build of `rcN` is still `1.0.0.N` and Windows refuses it
with `0x80073D19`. Remove the installed one first.

Items 3, 5 and 6 have already passed **unpackaged** on the build VM for rc4
(`ran 42`, `1 of 1 bodies compiled`, `built 42` away from the tree, and a built
program that spawns: `worker got: 7`). Repeating them from the installed package
is what adds information, because the package is the thing that was broken
before.

### What must be true



Install from the `pristine` snapshot of the `win-clean` VM — a machine that
has never held a gBASIC build — and report each of these as a fact, not an
inference:

1. The package installs with **no SmartScreen warning** and **no certificate
   prompt**. (Both were true on rc3; they are properties of the signature, so
   they should hold.)
2. **`spawn` works from the installed package.** This is rc3's own finding and
   the reason that candidate existed: a packaged app's `%TEMP%` writes are
   redirected, and gBASIC was measuring one path while the kernel bound
   another. Run a program that spawns an actor and gets a reply.
3. The headless portion of the suite reports **0 failures**.
4. `gbasic --version` from the installed package prints `1.0.0-rc6`, with no
   `+revision` suffix.
5. **`gbasic --build` makes an executable from the installed package**, and it
   runs away from any gBASIC tree. rc5 could not: its scratch directory was a
   hardcoded `/tmp`, which on Windows means `C:\tmp`.

Report what you ran and what it printed. If something is not measured, say so
rather than inferring it from something adjacent.

---

## B. The independent bug-hunting session

**Read `docs/bug_hunt_brief.md` first** — the standing brief: why you exist,
the evidence standard, the tree rules, what is already well covered, where to
look, and how to report. It does not change for this candidate.

**What is different about this pass.** rc3 carried nineteen defects that 287
suites across two lanes did not catch; they are in `RC3_FINDINGS.md` at the
repository root and all nineteen are **fixed**. Your question is not the same
as last time:

> Nineteen fixes landed in one day, in old code. Did any of them break a
> neighbour the suites never asked about?

So the code to read first is the code that **changed**, listed here so you do
not have to derive it:

| area | what changed |
|---|---|
| source readers | a zero byte in a file is refused at every reader (`gb_source_bytes_ok`); `read_file` split from `read_source` in `src/main.c`; the library loader and `--check`'s call pass |
| text conversions | nine doors refuse a NUL (`text_nul_refused`): `number`, `money.of`, `{USD}`, `{date}`, `{time}`, `{datetime}`, `{duration}`, and the `x:number` / `x:money(USD)` locks |
| currency identity | a code the reader does not hold is now **registered** from the payload during `deserialize`; `currency_register_new` is shared with `money.register` |
| duration algebra | an integer factor is done in integers; the double path kept for a fractional one |
| JSON | strict whitespace, UTF-8 validation of the whole document, and `DecodeParser` carries a length |
| CSV | a header naming no columns is refused |
| xlsx | `xlsx_num_shape` and `xlsx_shared_index`; the evaluator's snapshot makes an unreadable cell an error cell |
| worker pool | `process.self().built`; `stdlib/web.bas` builds the worker command per form and asks for line buffering through the environment |
| packaging | `tools/msix-version.sh` is new; the Linux dev-dependency query takes the build's own switches |

**Do not re-report the nineteen.** They have tests. If one of them is *not*
actually fixed, that is a finding of the first order — say so with the
reproduction.

**Two places a fix could plausibly have gone wrong**, offered as leads and not
as conclusions: the currency registration mutates a process-global table
during a *read*, and `lock_convert` now refuses before conversions that used
to be attempted.

Classify every finding by the scheme in section D.

---

## C. The books session

**What you are answering:** does the books' material still hold against this
candidate?

`CHANGELOG.md`'s `1.0.0-rc4` section is written for exactly this purpose —
its first part, *what changes for a program that runs today*, lists seven
**deliberate new refusals**. Each one is a place where a program that ran
before now stops, on purpose, because it was being answered wrongly in
silence. Any example in the books that demonstrates one of them needs its
output recaptured.

The book-visible changes, shortest form:

- A zero byte in a source file, or in text being converted to a value, is
  refused. `number("1.25" + chr(0) + "9")` used to answer `1.25`.
- `decode`/`try_decode` no longer end a document at a NUL.
- `json_decode` refuses a form feed or vertical tab after a value, and refuses
  a document that is not valid UTF-8.
- Scaling a duration is refused whenever it would leave part of a second, **at
  any magnitude** — `(1000000001 seconds) / 2` used to answer.
- A CSV header that names no columns is refused.
- A spreadsheet cell whose stored value is not a number reads as `unknown`,
  and in a formula it is an error cell.
- `notation` now reads back every duration it writes: weeks, months and years
  round-trip, `24 hours` stays 24 hours rather than becoming `1 day`, and a
  dangling token is refused instead of dropped.

Also new and worth a mention if a chapter covers actors or `--build`: money
keeps its currency across a file or an actor message, and `web.serve`'s
`workers:` pool now starts under `--build`.

Report whether any chapter's claims are now wrong, with the page and the
claim. A pinned diagnostic that moved is a report; so is an example whose
output changed.

---

## D. How to classify what you find

Every session uses the same four, and **the classification is part of the
report**. Matthew decides what is deferred; the point of the scheme is that a
finding arrives with its severity argued rather than assumed.

| class | what it means | the test for it |
|---|---|---|
| **Blocker** | must be fixed before 1.0.0 | A **wrong answer with no diagnostic**; data loss; a documented feature that does not work at all; a package that cannot be installed. rc3's money-currency and source-truncation findings were both this. |
| **1.0.x** | ships in a patch release | A real defect that is narrow, avoidable, or produces a *visible* failure rather than a silent wrong answer — and whose fix carries more risk now than the defect does. |
| **1.1** | deferred by the freeze | A missing feature, an improvement, a new builtin, a grammar change. The grammar freezes at 1.0; this class is not a judgement on value. |
| **Documented** | accepted as a limit | Recorded in `/DOGFOOD.md` with its workaround, and probed by `tests/run_limitations.sh` so the suite goes red if it is ever fixed. |

**The line that matters is silence, not severity of consequence.** A crash is
loud and a programmer will find it; an answer that is plausible and wrong is
what this project treats as worst, because nothing downstream can tell. If
you are unsure between **Blocker** and **1.0.x**, ask whether a correct
program could produce a wrong result and never know.

Two findings are already classified and are examples of the lower classes: a
program cannot flush its own standard output (**1.1**, filed in DOGFOOD, cost
a test draft), and an inline `if` whose `else` is taken while an enclosing
`if` is open gives a diagnostic five lines late (**1.0.x** at best — the
workaround is one line and the judgement is about public diagnostics on the
eve of a release).
