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

*Evidence on `a7d76fb8`:* lane 1 287 passed / 0 failed; lane 2 287 passed / 0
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

*Evidence on `a7d76fb8`:*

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

**Two items filed and deliberately not built:**

- A `flush()` builtin, or a line-buffered announcement. A program cannot flush
  its own stdout, so a built supervisor's `PORT n` line sits in a buffer while
  it serves (DOGFOOD, 2026-12-25). It cost a test draft; it is not a release
  blocker.
- A diagnostic for an inline `if` whose `else` is taken while an enclosing `if`
  is open (DOGFOOD). A judgement about public diagnostics on the eve of a
  release.

**And one test-quality item not taken:** the gate's serial lane runs first, so
every suite asserting an absolute bound is sampled at the machine's least idle
moment when lanes run back to back. `run_profile`'s instance is fixed by making
its assertion relative; the lane ordering is untouched, by Matthew's
instruction, and is the general form of the same hazard.
