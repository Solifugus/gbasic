# 1.0.0-rc4: what qualifies it

**Status: RECORD** (a checklist with results, not a description of behaviour).
Written 2026-12-25 at Matthew's request, after nineteen defects an independent
bug hunt found in rc3 were fixed in one day. Nothing here is a release
decision: rc4 is not tagged, 1.0.0 is not bumped, and neither happens without
Matthew's approval.

**Why rc4 exists.** rc3 was cut, published, and then found to carry nineteen
defects — fourteen of them in the language or the standard library, two of
which answered wrongly in silence (money changing currency, a file running
only its first statement). The fixes landed in `a7d76fb8`. Nineteen fixes in
one day is a lot of new code in old places, and **a release must not be the
first build anyone exercises** — which is exactly the gap rc3 was cut to close
and then fell into. So rc4 is cut and qualified, and 1.0.0 is a version bump
and nothing else.

---

## The candidate, and what was built from it

| | |
|---|---|
| tag | `v1.0.0-rc4`, signed (ED25519, `SHA256:fAQUW9w+gYUloux0PfuAzEdUlqISnE8R0iiqcg87I6k`) |
| commit | `65cb64ba55a0f7bf919953344459e7c42bbad8f4` |
| `--version` | `gBASIC (Good BASIC) 1.0.0-rc4`, **no `+revision`** — a suffix means a snapshot near the tag, not the tag |
| MSIX / package number | `1.0.0.4` (`tools/msix-version.sh`), which sorts above rc3's `.3` and below the release's `.99` |

Built from a **clean worktree of the tag**, not from the working tree: other
sessions work in this checkout, and a release built from it is a release built
from whatever those sessions were part way through.

### Artifacts and their checksums

```
eab4f18146f457a6496d86adf153541118f4dce42eb925b32f0c5deb00c8d5ec  gbasic-1.0.0-rc4-linux-x86_64.tar.gz
5b76461d9211efb6559b4a7b5260707c46fc29dd81c57888c0db4f3615271dfc  ubuntu-24.04/gbasic_1.0.0~rc4-1_amd64.deb
1029e8023f50c2acc6c1868452da17dcc9491b3e7bd23634897b766ffb48436d  ubuntu-24.04/gbasic-build_1.0.0~rc4-1_amd64.deb
6a026a135d31baa83216679f8568d6338643923e324aa3ba128c31fcd217f8d8  debian-13/gbasic_1.0.0~rc4-1_amd64.deb
e9dfc11c5141ef3d1b80d2898d277e127cb34f0b171c0fcaf2f73ace632ac41f  debian-13/gbasic-build_1.0.0~rc4-1_amd64.deb
dd30f5e1057d16db1adf6646cf6bff3f0286e6249d1628e818ba9c150c605b0b  fedora-42/gbasic-1.0.0~rc4-1.x86_64.rpm
819f57002e3813ad559be788add346cc23487cc77f252650a59006a26c26d2d4  fedora-42/gbasic-build-1.0.0~rc4-1.x86_64.rpm
2c7ca6025372c3f460c4f0efb7aec0d5ce7de2b118d894b9594fc441d5d2b93c  almalinux-10/gbasic-1.0.0~rc4-1.x86_64.rpm
b65ea8186da0cccf48f014139e6310d46089c92a5491f4badcb96a00c40a7d8c  almalinux-10/gbasic-build-1.0.0~rc4-1.x86_64.rpm
```

**The Windows artifacts are not in that list and cannot be**: the MSIX and the
portable `.zip` are built on Windows, by the session in
`docs/rc4_handoff.md` §A, which records their checksums when it reports.

### Version metadata, asked of each artifact rather than of its filename

- The tarball's binary answers `gBASIC (Good BASIC) 1.0.0-rc4`.
- Every `.deb` carries `Version: 1.0.0~rc4-1` (`dpkg-deb -f`).
- Every `.rpm` carries `1.0.0~rc4-1` — asked inside a container, because this
  host has no `rpm` and an empty answer from a missing tool reads exactly like
  an empty field in the package.
- The **tilde** is why rc4 sorts below `1.0.0`; `rpm` refuses a hyphen in a
  Version structurally, which is answered in the build container.

## The six gates

Each must pass **against the rc4 tag's own build**, not against a later tree.
Where a gate has already run against the post-fix commit, that is recorded as
evidence rather than as the gate being met: a gate is met when it runs on the
candidate.

| # | Gate | What it answers | State |
|---|---|---|---|
| 1 | Both gate lanes | Does every suite pass, interpreted and compiled? | **met on `65cb64ba`** |
| 2 | All four Linux package targets | Does each distribution's package install **and the add-on with it**? | **met on `65cb64ba`** |
| 3 | Clean Windows installation | Does the package install and run on a machine that has never seen gBASIC? | **FAILED — the package cannot be built** |
| 4 | AOT standalone execution | Does `--build` make something that runs away from the tree? | **met** (containers, post-fix tree) |
| 5 | Independent bug hunting | Did fixing nineteen defects introduce any? | **not run** |
| 6 | Book examples | Does the books session's material still hold? | **not run** |

---

### 1. Both gate lanes

`./tests/run_all.sh`, then `GBASIC_COMPILE=all ./tests/run_all.sh`, each clean
and unfiltered on a clean tree, under
`systemd-inhibit --what=sleep:handle-lid-switch`, with no VM running and
nothing else building. `tools/push_ready.sh` reports whether both stamped HEAD.

**Passes when** both lanes report 0 failed and the skip list is only the two
opt-in Postgres suites.

*Evidence on the candidate `65cb64ba`:* lane 1 287 passed / 0 failed, stamped
20:24; lane 2 287 passed / 0 failed, stamped 21:00; 2 skipped entirely, both
the opt-in Postgres suites, which is exactly the pass condition above.
`.git/gbasic-gate-lane1` and `-lane2` both name `65cb64ba55`, and each lane
runs its own `make` on a tree it has checked is clean, so neither inherited a
build from anything before it.

*Earlier, on `a7d76fb8`:* lane 1 287 passed / 0 failed; lane 2 287 passed / 0
failed. Lane 2 needed a second run: `run_profile`'s sampled attribution check
read 27.3% against a floor of 30 having measured nothing wrong, because the
serial lane runs FIRST and so sampled two minutes after lane 1's 80-minute
parallel run ended. That assertion is a ratio now (`018347e0`), proven to
detect reversed attribution by a real source perturbation.

### 2. All four Linux package targets

`LINUX_PACKAGE_TEST=1 ./tests/run_linux_package.sh` — each target built in a
fresh container of its own release and **installed into a second one**, which
is the only answer to whether the dependencies read from the binary are
complete. Since 2026-12-25 each target also installs `gbasic-build` and runs
`--build` with it, which nothing did before: RC3 finding 18 was an add-on that
could not be installed at all on AlmaLinux while the runtime package installed
and worked.

**Passes when** all four reach `TRIED OK`, and each target's
`gbasic-build brings:` line names the KF6 syntax-highlighting development
package **if and only if** that target builds with the highlighter.

*Evidence on the candidate `65cb64ba`,* from the clean worktree of the tag
(`scratchpad/rc4tree`): the nine artifacts were built 21:03-21:17 and each
target's container installed and tried its own two packages 21:07-21:18, so
**the packages tested are the packages checksummed above** rather than a
second build of the same source. The checksums were recomputed from those
files during the audit below and all nine match.


| target | highlighter | requires the KF6 dev package | add-on installed, `--build` ran |
|---|---|---|---|
| ubuntu-24.04 | no | no | `built 42` |
| debian-13 | yes | `libkf6syntaxhighlighting-dev` | `built 42` |
| fedora-42 | yes | `kf6-syntax-highlighting-devel` | `built 42` |
| almalinux-10 | no | no — this was the finding | `built 42` |

Each `built 42` is a program compiled by `gbasic --build` **inside the stock
image**, using the add-on's own compiler and LLVM, and run. All four reported
the same seventeen modules built.

The first run of this gate passed on all four and printed the wrong evidence:
the loop deleted each target's log on success and the add-on line matched the
build phase's `LLVM for --build:` rather than the install-and-try's. The
verification was sound either way — `TRIED OK` comes after the add-on step, and
that step aborts the container script if the install or the build fails — but
nothing recorded it, which for a baseline is the same as not having one. The
logs are kept now (`LINUX_PACKAGE_LOGS`) and the line is anchored.

### 3. Clean Windows installation

**The gate rc3 was cut for, and the one whose result does not carry over.**
`src/main.c`'s reader split and `src/eval.c`'s conversion guards are on every
platform's path, so the rc3 verification describes a different binary.

Needs: the MSIX and the portable `.zip` built from the rc4 tag in an MSYS2
CLANG64 shell (`tools/build-msix.sh`, whose guards refuse a shell without Qt,
a binary missing modules, and a tree that is not the tag), then installed on
the `win-clean` VM from its `pristine` snapshot.

**Passes when**, on a machine that has never held a gBASIC build: the package
installs with no SmartScreen warning and no certificate prompt; `spawn` works
from the installed package (rc3's own finding); and the test suite's headless
portion reports 0 failures. The version packages as `1.0.0.4`
(`tools/msix-version.sh`), which must sort below the release's `.99`.

### What happened, 2026-12-25

**rc4 cannot produce a Windows artifact at all.** `tools/build-msix.sh` aborts
at line 221 with `pre: unbound variable`: extracting the version mapping into
`tools/msix-version.sh` that morning removed the block defining
`pre="${reported%%+*}"`, and the portable `.zip`'s name still used it. Under
`set -euo pipefail` that is fatal, before either artifact is made.

**Classified: Blocker** — a package that cannot be built is the "does not work
at all" case. It blocks the WINDOWS ARTIFACTS only; the language and the Linux
artifacts are unaffected and are gated on this commit.

*How it got through.* `build-msix.sh` needs an MSYS2 CLANG64 shell and a
Windows SDK, so nothing on the gate runs it -- which is the very reason the
mapping was extracted into a script that could be tested. The extraction added
fifteen cases for the part that moved and broke the part that stayed, in the
same commit. `run_packaging`'s MSIXVER tier passes and is blind to it.

*Confirmed as the only breakage without touching the candidate*: supplying
`pre` from the environment satisfies `set -u` and the script then produced
`build/msix/gbasic-1.0.0-rc4-windows-x64.zip`, 40,964,651 bytes,
`sha256 03a9332fc8697a81ca31987beaa0a42ab402246baeb329419412287c57cc9229`.
That zip is evidence the fix is one line; it is **not a releasable artifact**,
since the script that makes it is broken as committed.

*And then verified properly.* The first attempt to confirm the CORRECTED script
built the zip without a workaround **did not run** -- `cmd` split the command on
an unescaped `|` and `bash` never saw the build -- while leaving the earlier
workaround zip on disk, same size, same hash, looking exactly like a pass. Only
the hash matching the previous build gave it away. Redone with the artifact
deleted first and the deletion asserted: `pre` unset, `deleted_first=YES`,
`unbound variable` count 0, and `built build/msix/gbasic-1.0.0-rc4-windows-x64.zip
(40964651 bytes)` -- the same byte size, a different hash, because a zip embeds
timestamps and two builds of identical content never match. The run then stops
at signing, which is the limitation below rather than a defect.

### What WAS measured on Windows, and what was not

Measured on the build VM, on the tag (`65cb64ba`, tracked tree clean,
`--version` reporting `1.0.0-rc4` with no `+revision`):

| | |
|---|---|
| build from the tag | clean; 17 modules, **none left out** |
| normal execution | `ran 42` |
| process spawning | `child got: 42` -- **unpackaged** |
| AOT compilation | 1 of 1 bodies compiled |
| standalone deployment | moved away, no tree, no `GBASIC_PATH`: `built 42` |
| a **built** program that spawns, away from the tree | `worker got: 7` |
| ten changed-area suites | `run_silent_traps`, `run_string_nul`, `run_serialize`, `run_notation`, `run_csv`, `run_json_strict`, `run_try_decode`, `run_money`, `run_core`, `run_aot` -- all PASS |

`run_serialize` matters most of those: the currency fix depends on an actor
child's registry starting empty, and a Windows actor is spawn+exec rather than
fork+exec.

**NOT measured, and no inference is offered for any of it:**

- **The packaged install and uninstall.** `Add-AppxPackage` needs an
  interactive logon (`0x80070005` over key-based SSH); `win-clean` has no SSH
  route at all, and enabling one needs console access. The host-side disk
  channel does not exist either: Enterprise BitLocker encrypts the data disk and
  `win-clean-scratch.img` reads as all zeros.
- **`spawn` from the installed package**, which is the question rc3 existed to
  answer and is NOT answered by the unpackaged pass above: spawn worked
  unpackaged on rc3 too, and failed only inside the MSIX, where `%TEMP%` writes
  are redirected.
- **No SmartScreen warning, no certificate prompt.** Properties of a release
  signature, and no signature can be made over SSH -- see the limitation below.

### Signing is not possible in this headless environment (a limitation, not a defect)

Recorded so it is not rediscovered. Over key-based SSH, on the build VM:

| step | failure |
|---|---|
| Azure release signing | `az account get-access-token --scope https://codesigning.azure.net/.default` -> `Decryption failed: [WinError -2146893813] Key not valid for use in specified state` (DPAPI will not decrypt the token cache without the interactive logon) |
| a self-signed TEST certificate | `New-SelfSignedCertificate` -> `Access denied. 0x80090010 (NTE_PERM)` -- a key container bound to the interactive logon |
| installing any package | `Add-AppxPackage` -> `0x80070005`; `Remove-AppxPackage` works |

`az account show` is **not** a test of this: it reads a cached profile and
makes no network call. The scoped token request is the test.

So the portable `.zip` can be built headlessly and the MSIX cannot, at any
signature level. Unattended signing is deferred, not pursued.

### 4. AOT standalone execution

`./tests/run_aot.sh` covers it in the tree, including the `carried` tier
(sources deleted, `GBASIC_PATH` unset) and, since 2026-12-25, the `pool` tier
— RC3 findings 16 and 17, where `web.serve`'s `workers:` pool could not start
at all under `--build`.

What the tree cannot answer is a built program on a machine with nothing
installed. `AOT_CONTAINER_TEST=1 ./tests/run_aot_clean.sh` is that gate: built
in a fresh `ubuntu:24.04`, run in a **second** fresh container with nothing
installed, no network, not root, and `ldd` naming only libc, libm and PCRE2.

**Passes when** `run_aot.sh` is clean in both lanes (gate 1 covers it) **and**
`run_aot_clean.sh` passes. *Both now hold:* four programs built in a fresh
`ubuntu:24.04` and run in a second container with nothing installed, no network
and not root, with `ldd` naming only `libc`, `libm` and `libpcre2-8`. The
older-system rows are notes rather than failures by design — a program built on
24.04 does not start on debian:12 or ubuntu:22.04 (`GLIBC_2.38`), which is why
the release tarball is built in `ubuntu:22.04` and carries a 2.34 floor.

### 5. Independent bug hunting

The same arrangement that produced `RC3_FINDINGS.md`: a session with no stake
in the fixes, working from the published candidate, reporting each finding with
a reproduction that runs.

**Passes when** it reports nothing that blocks, or what it reports is fixed and
this list starts again. `docs/bug_hunt_brief.md` is the brief.

**Why this gate is not optional for rc4 specifically:** nineteen fixes touched
the money reader, every text conversion door, the duration algebra, the CSV
header, the spreadsheet cell reader, the JSON reader, the source readers and
the worker pool. The suites say the fixes work; they cannot say the fixes did
not break a neighbour the suites never asked about. That is what an
independent pass is for, and rc3 is the demonstration that this project's
gate — 287 suites, two lanes — does not catch everything.

### 6. Book examples

The books session confirms its material against the candidate, as it did for
rc2 and rc3.

**Passes when** that session reports. Several of this batch's changes are
visible to a reader — `CHANGELOG.md`'s Unreleased section lists the seven
deliberate new refusals — and a book that demonstrates one of them needs its
output recaptured.

---

## What does not qualify rc4

**The feature freeze holds.** Nothing in this batch added a feature; the one
additive surface is `process.self().built`, which exists because a launcher
could not otherwise tell an interpreter from a built executable, and the worker
pool was broken without it. Enhancements wait for 1.1, including the two design
drafts parked in `docs/`.

**Three items filed and deliberately not built:**

- A `flush()` builtin, or a line-buffered announcement. A program cannot flush
  its own stdout, so a built supervisor's `PORT n` line sits in a buffer while
  it serves (DOGFOOD, 2026-12-25). It cost a test draft; it is not a release
  blocker.
- A diagnostic for an inline `if` whose `else` is taken while an enclosing `if`
  is open (DOGFOOD). A judgement about public diagnostics on the eve of a
  release.
- **A build environment of its own for every destructive suite** — the
  post-1.0 engineering improvement the audit below asks for. The suites marked
  `# GATE-LANE: exclusive` rebuild THIS tree: `run_packaging` does `make clean`
  and a LEAN rebuild, `run_platform` switches each optional dependency off,
  `run_examples` does `make clean && make`. `tests/run_all.sh` contains the
  damage by running them last and restoring with `make`, which is enough for a
  gate lane and nothing else: run one by hand and the next measurement is of a
  different binary. The fix is for each to build in a copy — a scratch
  directory or a container — so that no suite can change the binary another
  suite or a person is about to measure, and so the restoring `make` (today
  `|| true`, so a failed restore is silent) stops being load-bearing. Not a
  1.0 change: it touches the gate, and the gate is the thing qualifying the
  release.

**And one test-quality item not taken:** the gate's serial lane runs first, so
every suite asserting an absolute bound is sampled at the machine's least idle
moment when lanes run back to back. `run_profile`'s instance is fixed by making
its assertion relative; the lane ordering is untouched, by Matthew's
instruction, and is the general form of the same hazard.

---

## The evidence audit, 2026-12-25

Asked for by Matthew after **four measurements were lost in one day**, each to
output shaping or quoting rather than to anything the code did, and **each
producing something that looked like success**: `tail` eating an exit status,
`grep` eating a suite's verdict, `rpm`'s empty fields read as empty package
metadata, and `cmd` eating a whole Windows build while the previous artifact
sat on disk with the same size and hash. A gate's green line is worth exactly
what its measurement is worth, so every claim above is classified here, and
only the claims whose evidence was insufficient were repeated.

| # | Claim | Class | What the evidence is |
|---|---|---|---|
| 1 | Both gate lanes on the candidate | **PASS** | `.git/gbasic-gate-lane{1,2}` both name `65cb64ba55`; 287 passed / 0 failed each, 2 opt-in Postgres suites skipped. A stamp is written only on a clean tree, and each lane runs its own `make` first |
| 2 | Four Linux targets built and installed into second containers | **PASS** | Per-target logs retained (`LINUX_PACKAGE_LOGS`), all four `TRIED OK`, each with the add-on installed and `--build` run: `built 42` |
| 3 | The nine artifact checksums | **PASS** (repeated) | All nine recomputed from `rc4tree/dist` during this audit; all nine match the list above |
| 4 | Package version metadata and tilde ordering | **PASS** | Asked of each artifact, not of its filename; `rpm` asked **inside a container**, which is the remedy for failure three |
| 5 | AOT standalone execution in clean containers | **PASS** (repeated) | Had run at 19:48 on `ff48eeeb`, one commit *before* the tag. The diff to the candidate is three version-string literals and nothing else (`git diff ff48eeeb 65cb64ba -- src/main.c`), but a gate is met when it runs on the candidate — so it was run again on the candidate's own source: four programs built in a fresh `ubuntu:24.04`, run in a second container with nothing installed, no network, not root, `ldd` naming only libc, libm and libpcre2-8 |
| 6 | Windows build from the tag, normal execution, AOT compile, standalone deployment, unpackaged spawn, a built program that spawns, ten changed-area suites | **PASS** | On the build VM's own full build: `BUILD_RC=0`, every `HAVE_*` on (yescrypt in place of libxcrypt, as Windows builds are), `--version` `1.0.0-rc4` with no `+revision` |
| 7 | The Windows package builds from the tag **as committed** | **FAIL** | `pre: unbound variable`; the blocker above. Corrected in `d0999a5d`, which is held |
| 8 | The corrected script builds the portable `.zip` with no workaround | **PASS** (repeated) | This is failure four. Retaken with the artifact deleted first and the deletion asserted: `pre_in_env=[UNSET]`, `deleted_first=YES`, `unbound variable` count 0, 40,964,651 bytes, a new hash |
| 9 | Packaged install, packaged `spawn`, uninstall, no SmartScreen warning, no certificate prompt | **UNVERIFIED** | Needs an interactive console. The unpackaged spawn pass is **not** evidence for the packaged one — rc3 passed unpackaged and failed inside the MSIX. No inference offered |
| 10 | MSIX signing at any level | **UNVERIFIED — not possible in this environment** | Three distinct interactive-logon failures, recorded above; deferred, not pursued |
| 11 | Independent bug hunting | **UNVERIFIED — not run** | Gate 5. rc4 is published for it |
| 12 | Book examples | **UNVERIFIED — not run** | Gate 6 |
| 13 | `run_profile`'s attribution assertion detects wrong attribution | **PASS** | A real source perturbation, plus 25 interleaved runs of HEAD against rc3. This is failure two: the first reading was taken through `grep` and retaken whole |
| 14 | rc5's packaging guard fails against the defect and passes after the fix | **PASS** | 5 of 44 checks fail and the suite exits 1 with the deletion reintroduced; 44 pass with it restored |
| 15 | **rc5 (`d0999a5d`) itself** | **UNVERIFIED — ungated** | No lane has run on it. Both lanes must pass on the rc5 candidate before it is tagged, with the Windows VMs shut down |

### Test-environment contamination

The question asked was whether a suite's lean rebuild invalidated a later
qualification result. Traced, rather than assumed:

- **Inside a lane, no.** `tests/run_all.sh` builds once up front and fails the
  run if that build fails, runs every rebuilding suite last in its exclusive
  lane, and restores the tree with `make` afterwards. Everything a lane
  measures is measured before the lean rebuild happens.
- **Every gate's evidence came from a build no destructive suite could
  reach:** a lane that built first (gate 1), a container (gates 2 and 4), the
  clean worktree of the tag (the artifacts), or the Windows VM's own checkout
  (gate 3). None of it was taken from this tree after a standalone
  `run_packaging`.
- **One result was contaminated, and it was not rc4 evidence.** Running
  `run_packaging` by hand for the rc5 demonstrations left a LEAN binary, and
  `run_docs_gate` then reported `has_builtin("password_hash")` false — a
  documentation defect that was not one. It concerns `d0999a5d`, which is
  ungated anyway (row 15), and it was re-run after a plain `make`.
- **The restoring `make` works; the mistake was measuring before it.** The
  binary left by `make` after the lean rebuild answers `--capabilities`
  (48 rows) and `has_builtin` **identically** to one from `make clean && make`,
  so `.buildswitch-stamp` did its job. `make -q` reports work pending either
  way, because the stamp's rule is `FORCE`, so it is not a staleness test.

### The build this tree now holds

Restored and asked, not assumed: `make clean && make`, exit 0, **zero
warnings**, 17 modules built and none left out, `--version`
`1.0.0-rc4+d0999a5d` (the `+revision` correctly marking a snapshot past the
tag). `tests/run_capabilities.sh` 78 checks / 0 mismatches, including its
control that a `--modules` with every answer flipped is caught, and
`tests/run_docs_gate.sh` clean.

**The published `v1.0.0-rc4` tag is untouched by all of this.**

---

## 1.0.0-rc5, and what carries over from rc4

rc5 exists for one reason: **rc4 cannot produce a Windows artifact**, and a
candidate that cannot be packaged cannot be installed on a clean machine, which
is the gate rc3 was cut for. rc5 is rc4 plus the one-line packaging correction,
the dry-run guard over the region nothing could run, and this audit.

**What changed, exactly.** Between the two tags, `src/`, `stdlib/` and
`include/` differ only in the three version literals of `src/main.c`:

```sh
git diff v1.0.0-rc4 v1.0.0-rc5 -- src stdlib include
```

Everything else is `tools/build-msix.sh`, `tests/run_packaging.sh` and
documentation. **Nothing a program can observe is different**, which is what
makes the carry-over below legitimate rather than convenient.

| Gate | rc5 |
|---|---|
| 1. Both gate lanes | **re-run on the rc5 candidate.** A gate is met when it runs on the candidate, and `tests/run_packaging.sh` is one of the 287 suites and is a suite rc5 changed |
| 2. Four Linux package targets | **carried from rc4.** `tools/build-linux-package.sh` is untouched by rc5 and the packaged binary is built from identical source; the four targets' artifacts are rebuilt for 1.0.0 rather than for a candidate whose purpose is the Windows path |
| 3. Clean Windows installation | **the gate rc5 exists for.** The corrected script is proven to build the portable `.zip` with no workaround; the MSIX, its signature and the clean-VM install need an interactive console |
| 4. AOT standalone execution | **carried from rc4**, where it was re-run on the candidate's own source during the audit above |
| 5. Independent bug hunting | nothing has been reported against rc4. The hunt's findings stay valid across rc5, which changes no language surface |
| 6. Book examples | nothing has been reported against rc4 |

**The published `v1.0.0-rc4` tag stays as it is.** rc5 is a new tag, not a
rewritten one, and rc4's record above is not edited to describe it.

### rc5's Windows artifacts, 2026-12-26

Both gate lanes passed on `6d0cdb3b` — 287 passed / 0 failed each, 2 opt-in
Postgres suites skipped — and `tools/push_ready.sh` reported READY, which is
what the tag was cut on.

**The portable `.zip` builds from the tag with no environment workaround**, the
thing rc4 could not do:

| | |
|---|---|
| checkout | `git describe --tags --exact-match` = `v1.0.0-rc5`, tracked tree clean |
| no workaround | `PRE_IN_ENV=[UNSET]`, `unbound variable` count **0** |
| not a stale file | the old artifact deleted first and the deletion asserted (`DELETED_FIRST=YES`) |
| artifact | `build/msix/gbasic-1.0.0-rc5-windows-x64.zip`, 40,964,651 bytes, 128 files |
| sha256 | `bae57f037e7efa798005ae39f102288764aa48c3a99fdde42fae80d38b14e00e` |

The byte size is **identical to rc4's zip**, because `rc4` and `rc5` are the
same length and the archive's contents are otherwise the same; the hash
differs. A size that matches is exactly what masked a build that never ran on
2026-12-25, so the artifact was asked what it is rather than inferred from its
name: the packaged `bin/gbasic.exe` answers `gBASIC (Good BASIC) 1.0.0-rc5`,
`--modules` 17 built and **none left out**, with Qt's five DLLs beside it.

One figure elsewhere in this session's notes is a measurement of the wrong
thing and is corrected here: a `make` run by hand on the build VM reported `ui`
left out. On Windows the Makefile sets `QT_AVAILABLE := 0` unless `WINDOWS_QT=1`
is in the environment — deliberately, since every Qt suite runs `make` itself
and a plain one silently dropped Qt (Makefile, 2026-11-14). `build-msix.sh`
exports it and builds for itself, and refuses to package a binary with anything
left out, which is the build the figures above come from.

**Still needing an interactive console, and not inferred from any of the
above:** the signed MSIX (three distinct logon-bound failures, recorded under
gate 3), and the clean-VM install, packaged `spawn`, and uninstall.

### The signed MSIX, 2026-12-26 09:07 (at the build VM's console)

Matthew signed it interactively — `az login` then `MSIX_SIGN=azure
tools/build-msix.sh`, exit 0 — which is the step no SSH session can perform.
Asked of the artifact rather than read off its name or its build log:

| | |
|---|---|
| file | `build/msix/gbasic-1.0.0-x64.msix` (the MSIX is named from the release version; the zip carries the candidate's) |
| size | 41,936,545 bytes |
| sha256 | `e14ed1548e0eedab6444e94e84595c6539f6dc4d83cd51c7e3fa9552353eb35d`, recomputed after transfer to the Linux host and equal |
| package identity | `Name="gBASIC.gbasic"`, `Version="1.0.0.5"` — the candidate's number, which sorts above rc4's `.4` and below the release's `.99` |
| publisher | `CN=Matthew Tedder, O=Matthew Tedder, L=Fayetteville, S=ny, C=US`; `PublisherDisplayName` Matthew Tedder |
| signature | `Get-AuthenticodeSignature`: **Valid**, "Signature verified.", issuer `CN=Microsoft ID Verified CS EOC CA 04` |
| timestamp | `CN=Microsoft Public RSA Time Stamping Authority` |
| the packaged binary itself | `bin/gbasic.exe` answers `gBASIC (Good BASIC) 1.0.0-rc5`; `--modules` 17 built, **none left out** |

The signing certificate's `NotAfter` is **2026-12-27**, the day after it was
issued. That is Azure Trusted Signing working as designed — the certificate is
short-lived and the signature outlives it because it is countersigned by
Microsoft's timestamp authority, which is why `build-msix.sh` passes `/tr`.
Nothing expires on the 27th except the ability to sign with that certificate.

**The portable `.zip` was rebuilt by that same run and the earlier hash is
superseded.** In `azure` mode the script also signs `gbasic.exe` and
`gbasic-lsp.exe` themselves, "for anywhere they travel without the package
around them", and the zip is packed afterwards — so the shipping zip is 654
bytes larger than the unsigned-exe one recorded above:

| | |
|---|---|
| file | `build/msix/gbasic-1.0.0-rc5-windows-x64.zip`, 40,965,305 bytes |
| sha256 | `4ab7af41547c3008a41ca817187a2223b807e585c16121ac6539c5dac70e5fff`, identical on the VM and after transfer |

### A finding: the Windows add-on was not rebuilt, and it carries the runtime

`tools/build-msix.sh` builds **one** package a run; the build-tools add-on is a
second invocation (`MSIX_PACKAGE=tools`). So after the signing run the artifact
set on disk was `gbasic` at `1.0.0.5` beside `gbasic-build-tools` at
**`1.0.0.3`** — built 2026-12-25 during rc3 and never rebuilt.

This is not cosmetic. `tools/build-msix-tools.sh` stages `libgbasic.a` and
`libgbasic-noqt.a` into the add-on: **the add-on ships the runtime a built
program links against.** Installing that pair and running `gbasic --build`
would link rc3's runtime behind an rc5 interpreter, and the AOT result would be
a measurement of neither candidate. `BuildTools.xml.in`'s
`uap3:MainPackageDependency` binds by name and publisher with no `MinVersion`,
so Windows would raise nothing.

The add-on is therefore rebuilt and signed before the clean-VM session, not
after it. The same applies to 1.0.0: its artifact set is two Windows packages,
both at `1.0.0.99`.

### The clean-VM session, prepared 2026-12-26

`win-clean` is reverted to its `pristine` snapshot (2026-12-22) and left shut
off until the disc is final. The package and everything the checks need go in
on **read-only media** — an ISO on the VM's empty `sdb` drive — because
`win-clean` has no SSH route and no clipboard, and rc3's session was typed by
hand. Media is not contamination: it is how anyone installs.

The disc carries the two signed packages, `checks.gbas` (execution, and `spawn`
from the installed package), `aotcheck.gbas`, a `run-checks.ps1` that prints
each step's raw output and exit code and judges nothing, and a `READ-ME-FIRST`
with the three commands and the uninstall. Both programs were run on Linux
first, so a console session cannot be spent on a syntax error.

**What the clean machine cannot answer:** the handoff's "the suite's headless
portion reports 0 failures" needs the source tree, which a clean machine by
definition has not got. That item is answered on the build VM instead — ten
changed-area suites, recorded under gate 3 above — and is not claimed here.

### The add-on, rebuilt and signed, 2026-12-26 09:37

| | |
|---|---|
| file | `build/msix/gbasic-build-tools-1.0.0-x64.msix`, 94,551,895 bytes, 359 files |
| sha256 | `f5bf36c040951a82851305dbd419494bda3013f567cb4a7113cb2c035072f1b0`, equal after transfer |
| identity | `Name="gBASIC.BuildTools"`, **`Version="1.0.0.5"`** — the number is derived from the binary's own `--version` at build time, so `1.0.0.5` is itself evidence the build ran against an rc5 tree |
| publisher | `CN=Matthew Tedder, …` |
| signature | **Valid**, "Signature verified.", `Microsoft ID Verified CS EOC CA 04`, Microsoft timestamp authority |
| the runtime it ships | `lib/gbasic/libgbasic.a` (22,343,410 bytes) and `libgbasic-noqt.a` (13,753,530), both stamped 2026-12-26 09:37 — **rebuilt with the candidate**, which is the whole point of rebuilding it |

### The disc, and getting the numbers back without retyping them

`win-clean` is running from `pristine`, with
`/home/solifugus/ISOs/gbasic-rc5-test-b.iso` on its `sdb` drive. The disc holds
both signed packages, the two programs, `run-checks.ps1` and a README, and its
own `SHA256SUMS.txt`; extracted back out of the finished image, all five files
verify against that manifest, so what is on the disc is what was signed.

`run-checks.ps1` writes a PowerShell transcript and **sends it to the Linux
host** (`192.168.122.1:8099`, the VM's own NAT network) instead of leaving it to
be read off a screen. Hand transcription is a measurement step like any other,
and this session has already lost four measurements to steps that looked
harmless; rc3's console session was typed by hand. Nothing is installed on the
clean machine to make that possible — one `Invoke-WebRequest` to the host, over
the network the VM already had.

### The clean-VM session, run 1 — a mixed result, and the instrument was wrong

09:46, from the `pristine` snapshot of `win-clean` (`DESKTOP-RL8CKIG`, Windows
10.0.26300, PowerShell 5.1.26100.10248). Classified as the evidence allows:

| | |
|---|---|
| **install from a machine that never held gBASIC** | **PASS** — `Add-AppxPackage` succeeded; `Get-AppxPackage` reports `gBASIC.gbasic` `1.0.0.5`, publisher `CN=Matthew Tedder, …` |
| **no SmartScreen warning, no certificate prompt** | **PASS** — Matthew, watching the install: "did not show any smartscreen warning or a certificate prompt or anything like that". This one has no other possible witness: no transcript records what a screen did or did not put in front of a person, which is why it was asked rather than assumed |
| the installed package answers | **PASS** — `gbasic --version` → `gBASIC (Good BASIC) 1.0.0-rc5`, `rc=0`, resolved through `…\AppData\Local\Microsoft\WindowsApps\gbasic.exe`, which is the package's own execution alias |
| `--modules` | **PARTIAL** — `rc=0`, but only the last nine of seventeen rows reached the transcript |
| **execution and packaged `spawn`** | **UNVERIFIED** — `rc=0` and **no output at all**. Nothing is concluded from that: an exit code beside no output is not evidence either way |
| AOT, the built executable, standalone | **NOT MEASURED** — `gbasic --build` returned `rc=1` and produced no `aotcheck.exe`, because **the build-tools add-on was never installed**: step 2 lists only `gBASIC.gbasic` |

**The instrument was the problem, and it is the fifth lost measurement of this
release.** PowerShell 5.1's `Start-Transcript` does not reliably record a
*native* command's stdout — it recorded `--version`, truncated `--modules` to
its tail, and recorded nothing from the program that matters, while faithfully
recording every exit code. A green exit code beside an empty capture is exactly
the shape the rule added to `CLAUDE.md` and `AGENTS.md` this morning warns
about, and it was walked into anyway, one layer further out than before: the
check ran, the capture did not.

Run 2 therefore captures every command through the PowerShell pipeline
(`& $cmd @argv 2>&1 | Out-String`, written back out as pipeline data, which the
transcript does record), asks `gbasic` for `--line-buffered`, installs the
add-on itself and says what that returned, and prints the file listing after
`--build` so "no executable" cannot be confused with "no output". The pattern
is proven against a real `gbasic.exe` on the build VM before the clean machine
is asked to run it, because a second wasted session costs more than the probe.

**What run 1 does establish and run 2 cannot:** the install onto a machine that
had never held a gBASIC build. That happened once, from `pristine`, and
succeeded. Run 2 adds the add-on to a machine that now carries the main
package, which is the documented install order anyway.

### The instrument, tested before it is used again

The capture pattern was run against a real `gbasic.exe` on the build VM, and it
records what the transcript lost — all seventeen `--modules` rows and both of
the program's lines:

```
== program ==
   | execution: ran 42
   | spawn: worker got: 7
   rc=0
```

Its own first attempt measured nothing and said so loudly, which is the
difference between a probe and a guess: run from PowerShell rather than an
MSYS2 shell, the dev-tree `gbasic.exe` has no `/clang64/bin` on `PATH`, cannot
find Qt's DLLs and dies at startup — `rc=-1073740612` for `--version`,
`--modules` and the program alike. An installed package ships its DLLs beside
the binary, so this is a property of the build VM's dev tree and not of
anything shipped; `PATH` was corrected and the pattern then captured
everything.

**And it is the first evidence for rc5's own Windows binary**, unpackaged, from
the tag: 17 modules with Qt, `execution: ran 42`, and
**`spawn: worker got: 7`**. rc4's equivalent pass now has rc5's beside it. It
is still not the packaged answer — rc3 passed unpackaged and failed inside the
MSIX — which is what run 2 is for.

### The clean-VM session, run 2 — the question rc3 existed to answer is answered

10:45, same machine, the capture pattern that was proven first.

| | |
|---|---|
| execution from the installed package | **PASS** — `execution: ran 42` |
| **`spawn` FROM THE INSTALLED PACKAGE** | **PASS** — `spawn: worker got: 7`, `rc=0` |
| `--modules` from the installed package | **PASS** — all seventeen rows, `ui built Qt 6` among them |
| `--version` | **PASS** — `1.0.0-rc5`, resolved through the package's `WindowsApps` alias |
| the build-tools add-on | **NOT INSTALLED**, with `Add-AppxPackage` reporting no error |
| AOT, the built executable, standalone | **FAILED** — see below |

**`spawn` is the one that mattered.** It is rc3's own finding — a packaged
app's `%TEMP%` writes are redirected, and gBASIC was measuring one path while
the kernel bound another — and it is why rc3, rc4 and rc5 exist at all. It
works from the installed MSIX.

### Release blocker: `--build` from the installed package had no scratch directory

```
gbasic --build aotcheck.gbas -o aotcheck
   | gbasic.exe : aotcheck.gbas: not built: no scratch directory
   rc=1
```

`src/main.c` held `static char build_dir[] = "/tmp/gbasic-build-XXXXXX"` and
called `mkdtemp` on it. On Windows that path means `C:\tmp`, which an install
has no reason to have, **so every `--build` from a packaged gBASIC refused** —
and nothing in this project could have seen it: Linux always has `/tmp`, and
the build VM happened to have a `C:\tmp` (created 09:30 today), which is why
`--build` passed there this morning.

The sharpest detail is in `include/platform.h`'s own words. `gb_make_temp_dir`
is documented as the seam that asks "GetTempPathW on Windows, TMPDIR then /tmp
on POSIX — **the same source `mailbox_new_path` already uses for actor
sockets**". That is exactly why the same package could `spawn` and could not
build: `spawn` went through the seam and `--build` hardcoded a path around it.

**Fixed** by asking the seam, with the buffer sized to leave room for the names
built from it so the build still prints no warnings. **Guarded** by a `scratch`
tier in `tests/run_aot.sh` that asserts the property both ways, since the old
code did not prefer `/tmp` — it never asked at all:

| | |
|---|---|
| with the defect reintroduced | the differential check **FAILS**: "TMPDIR pointing nowhere still BUILT, so the scratch directory is not the platform's" |
| with the fix | three checks pass, and `run_aot.sh` is green end to end (40 ok) |

It also un-suppressed a diagnostic. §47.2 of `docs/windows_port_status.md`
records a sentence written for exactly this situation — "`--build` needs
gBASIC's build tools, which are not installed…" — and calls a suppressed
diagnostic worse than a missing one. The scratch refusal happens *before* the
compiler is looked for, so that sentence could never be reached from a packaged
install.

### Still open: the add-on would not install, and said nothing

`Add-AppxPackage -Path D:\gbasic-build-tools-1.0.0-x64.msix` returned without
error and `Get-AppxPackage -Name gBASIC.BuildTools` then reported it absent, in
the same script, two lines apart. No conclusion is offered. What is known from
`docs/windows_port_status.md` §47.1 is that these two are a main package and an
optional package and **not** a related set, since gBASIC ships plain `.msix`
files with no bundle — so the documented standalone install ought to work, and
`--build` from an install was measured working on 2026-12-10.

The next session asks the deployment log rather than guessing: `-Verbose` on
the install, `Get-AppxPackage` filtered by name rather than matched exactly,
`Add-AppxPackage -Path <main> -OptionalPackagePath <tools>` as the second
attempt, and `Get-AppxLog` if both fail.

---

## 1.0.0-rc6: both lanes, and what still needs a console

| | |
|---|---|
| tag | `v1.0.0-rc6`, signed (ED25519, `SHA256:fAQUW9w+gYUloux0PfuAzEdUlqISnE8R0iiqcg87I6k`) |
| commit | `5a1c5d77b17308eba353173a5013075d5ab82ad7` |
| package number | `1.0.0.6` |

**Gate 1 on this commit: both lanes 287 passed / 0 failed**, 2 opt-in Postgres
suites skipped, both stamped on `5a1c5d77b1`, `push_ready.sh` READY. The new
`scratch` tier of `run_aot.sh` ran in both lanes.

**Carried from rc5**, whose source differs only by `d6f7d13b` and three version
literals: the four Linux package targets installed into second containers, AOT
in clean containers, the nine Linux artifact checksums (rc5's own artifacts,
not rebuilt for a candidate whose purpose is Windows), and every language
result including rc5's own clean-machine passes for install, execution, `spawn`
and the seventeen modules.

**Needs a console, and is not inferred from anything above:** the signed MSIX
and add-on for this candidate, and a clean-machine run that reaches
`--build` — the thing rc6 exists to fix and which no session has yet measured
from an installed package. `win-clean` is back at its `pristine` snapshot, so
rc6's install will again be a first-ever install rather than an upgrade.

### rc6 on the clean machine, 13:16 — `--build` works from an installed package

From `win-clean`'s `pristine` snapshot again, so this was a first-ever install
and not an upgrade. Every command captured through the pipeline.

| | |
|---|---|
| install, main package | **PASS** — `gBASIC.gbasic 1.0.0.6`, `C:\Program Files\WindowsApps\gBASIC.gbasic_1.0.0.6_x64__k6g5nvxez8q90` |
| install, build-tools add-on | **PASS** — `Operation completed for: D:\gbasic-build-tools-1.0.0-x64.msix` |
| `--version` | **PASS** — `gBASIC (Good BASIC) 1.0.0-rc6`, through the package's `WindowsApps` alias |
| `--modules` | **PASS** — seventeen rows, `ui built Qt 6` among them |
| execution | **PASS** — `execution: ran 42` |
| **`spawn` from the installed package** | **PASS** — `spawn: worker got: 7` |
| **`--build` from the installed package** | **PASS** — `built aotcheck: 1 of 1 bodies compiled, 0 functions the program never names left interpreted`, `rc=0`, leaving `aotcheck.exe` 21,480,448 bytes |
| the built executable | **PASS** — `built 42` |
| **standalone: no tree, no `GBASIC_PATH`** | **PASS** — `built 42` |

`--build`'s line arrives decorated as a PowerShell `NativeCommandError` because
gBASIC writes it to stderr; `rc=0` and the executable on disk are what the
result rests on.

**This is what rc6 exists for.** rc5 could not build at all from an installed
package, and no candidate before it had ever been asked.

### The add-on "not installing" was a query error of mine, not a defect

rc5's open item is closed, and closed against this project's own
documentation. `Get-AppxPackage` returns **main** packages unless asked
otherwise, and the build tools are an *optional* package — so the listing that
reported `gBASIC.BuildTools NOT INSTALLED` was never going to show it, on rc5
or rc6. `docs/aot_windows_design.md` §8 says where the truth is: gbasic.exe
finds the add-on through `GetCurrentPackageInfo` with
**`PACKAGE_FILTER_OPTIONAL`**, and that is how `build_cc`, `build_runtime` and
`jit_load` reach the compiler, the runtime and LLVM.

So the evidence that the add-on is installed is that **`--build` worked**,
which cannot happen without it: `CC` is empty and `GBASIC_BUILD_TOOLS` is
empty (§47.2's two values, printed at last, both unset), so nothing but the
optional package could have supplied clang and `libgbasic.a`.

Two parameters I guessed at did not exist and cost nothing, because attempt 1
had already succeeded: `Add-AppxPackage -OptionalPackagePath` and
`Get-AppxLog -Tail`. Recorded because a reader of the report sees them fail.

**That makes rc5's AOT failure cleanly attributable.** It was the scratch
directory and nothing else — not a missing add-on, which was present then too.

### Uninstall, and gate 3's standing

Matthew ran the removal — the add-on through `-PackageTypeFilter Optional`,
which is the same trap as the listing above — and reports that
`gbasic --version` then **gave an error**. The command being gone is the
result: nothing of the package is left on `PATH`.

Gate 3 for rc6, in full:

| | |
|---|---|
| the package can be built from the tag | PASS |
| signed, identity `1.0.0.6`, publisher and timestamp verified | PASS (both packages) |
| installs on a machine that never held gBASIC | PASS |
| no SmartScreen warning, no certificate prompt | PASS on rc5's signature; **rc6's awaits the same observation** |
| the installed package's version and modules | PASS |
| **`spawn` from the installed package** | PASS |
| **`--build` from the installed package, and the executable away from any tree** | PASS |
| uninstall leaves nothing behind | PASS |
