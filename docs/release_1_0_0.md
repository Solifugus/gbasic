# gBASIC 1.0.0: the release, and what qualifies it

**Status: RECORD** (a checklist with results, not a description of behaviour).
Written 2026-12-26. The candidate history — rc3's nineteen defects, rc4's
unbuildable Windows package, rc5's unbuildable `--build`, and the evidence
audit that followed four lost measurements — is in
[rc4_qualification.md](rc4_qualification.md). This page is the release itself.

**Published 2026-12-26 on Matthew's approval.** `master` and the signed
`v1.0.0` tag are on the remote, and the release at
<https://github.com/Solifugus/gbasic/releases/tag/v1.0.0> carries thirteen
artifacts — two Linux tarballs, four distributions' packages with their add-ons,
and the two signed Windows packages with the portable zip — each with a
`.sha256` beside it.

## The release

| | |
|---|---|
| tag | `v1.0.0`, signed (ED25519, `SHA256:fAQUW9w+gYUloux0PfuAzEdUlqISnE8R0iiqcg87I6k`) |
| commit | `ca8f63818b0a54bedf4b7525b63f7e8a839b5a1e` |
| `--version` | `gBASIC (Good BASIC) 1.0.0`, **no `+revision`** — a suffix means a snapshot near the tag, not the tag |
| MSIX / package number | `1.0.0.99`, which sorts above every candidate's `.N` |
| deb / rpm version | `1.0.0-1` — **no tilde**, which is what distinguishes a release from `1.0.0~rcN-1` |

Built from a **clean worktree of the tag**, because other sessions work in this
checkout and a release built from it is a release built from whatever they were
part way through.

## The artifacts, checksummed from the files themselves

```
313061ff34308dcc9171d648a14cd5de7e762f14fd53ed6da065b56d8d004e4c  gbasic-1.0.0-linux-x86_64.tar.gz
96a8868271546c03ef94c6efaae8713104f3f9cd6ef8e9753c36e6c600bdb68d  gbasic-1.0.0-linux-x86_64-full.tar.gz
112d0bb06aa2219515400baa689d7d9f644da0e05b4045e30d40073d01774f11  ubuntu-24.04/gbasic_1.0.0-1_amd64.deb
09ff1e70f8c2b50ba44bfc6cd198e07e1e217c1db4c53028d5243d18a5f80542  ubuntu-24.04/gbasic-build_1.0.0-1_amd64.deb
34b121306a2d5e658c09dd2adfb7579230378d4a084158d7a96bfe1df8d1d983  debian-13/gbasic_1.0.0-1_amd64.deb
3becec399aa74e41e8658ff8dc30a0cb1e95c583ccaca69f73abab88fa10291e  debian-13/gbasic-build_1.0.0-1_amd64.deb
9e29c6a9dfafc2b4897e4948592bb2c8ef29de8f9affe913f5765606f936a0b7  fedora-42/gbasic-1.0.0-1.x86_64.rpm
017f52667841770aadf5385a6782f935338fd04aa84d5044f0babcd9950bcc3e  fedora-42/gbasic-build-1.0.0-1.x86_64.rpm
64db3ae5bdf6df5ed22377a006716581815b54c7e3733cf6dec1a279635675b7  almalinux-10/gbasic-1.0.0-1.x86_64.rpm
143161df818aa904fb067e0eae5f4cb9cbde0649bf23fb9c840b24060f15627f  almalinux-10/gbasic-build-1.0.0-1.x86_64.rpm
```

The Windows artifacts are built on Windows and are not in that list yet.

### Version metadata, asked of each artifact rather than of its filename

- The tarball's own binary answers `gBASIC (Good BASIC) 1.0.0`.
- Every `.deb` carries `Version: 1.0.0-1` (`dpkg-deb -f`).
- Every `.rpm` carries `1.0.0-1`, **asked inside a container**, because this
  host has no `rpm` and an empty answer from a missing tool reads exactly like
  an empty field in the package.

## The gates

| # | Gate | State |
|---|---|---|
| 1 | Both gate lanes on this commit | **PASS** — 287 passed / 0 failed each, 2 opt-in Postgres suites skipped, both stamped on `ca8f63818b` |
| 2 | All four Linux package targets | **PASS** — each built in a container of its own release and installed into a second one, the `gbasic-build` add-on installed with it and `--build` run inside the stock image: `built 42` four times |
| 3 | Clean Windows installation | **PASS on rc6**, whose source differs from this commit only in the version literals; the 1.0.0 packages themselves are not yet built |
| 4 | AOT standalone execution | **PASS** — in the tree by `run_aot.sh` in both lanes; in a fresh container with nothing installed, no network and not root by `run_aot_clean.sh`, `ldd` naming only libc, libm and PCRE2 |
| 5 | Independent bug hunting | **NOT RUN** against any candidate |
| 6 | Book examples | **NOT RUN** against any candidate |

### 1. Both lanes

`./tests/run_all.sh`, then `GBASIC_COMPILE=all ./tests/run_all.sh`, each clean
and unfiltered on a clean tree, under `systemd-inhibit`, no VM running.
`tools/push_ready.sh` reports READY.

### 2. The four Linux targets

`LINUX_PACKAGE_TEST=1`, run from the clean worktree of the tag, so the packages
qualified are the packages checksummed. Each target's `gbasic-build brings:`
line names the KF6 syntax-highlighting development package **if and only if**
that target builds with the highlighter — AlmaLinux 10 is built without it on
purpose, because RHEL keeps it in CRB/EPEL, which a build container enables and
a stock system has not. That mismatch is RC3 finding 18, and it is the reason
this line is checked rather than assumed.

### 3. Windows

The whole of it was measured on rc6: the package built from the tag, both
packages signed (identity `1.0.0.6`, `Get-AuthenticodeSignature` Valid under
`Microsoft ID Verified CS EOC CA 04`, Microsoft's timestamp authority
countersigning), installed on a machine that had **never held a gBASIC build**
with no SmartScreen warning and no certificate prompt, then `--version`,
seventeen modules, `execution: ran 42`, **`spawn: worker got: 7`**,
**`--build` compiling 1 of 1 bodies**, the built executable printing
`built 42`, and that same executable printing `built 42` again in a folder with
no gBASIC tree and no `GBASIC_PATH` — and finally an uninstall after which
`gbasic --version` errors.

**What is owed for 1.0.0 itself:** the two Windows packages at `1.0.0.99`,
signed, which needs an interactive logon and therefore Matthew at a console.
The install itself does not need repeating on identical source; the artifacts
do need building.

### 4. AOT standalone

`run_aot.sh` in both lanes, including the `scratch` tier added for rc6 — where
`--build` puts its temporary directory, which is the platform's and not a
hardcoded `/tmp`. `AOT_CONTAINER_TEST=1 ./tests/run_aot_clean.sh` built four
programs in a fresh `ubuntu:24.04` and ran them in a **second** fresh container
with nothing installed.

### 5 and 6. The two that were never run

Neither an independent bug hunt nor the books session has been run against rc4,
rc5 or rc6. Both are recorded here as **NOT RUN** rather than as satisfied,
because rc3 is this project's own demonstration that they are not redundant:
nineteen defects, every one of them in code that 287 suites across two lanes
had just passed, two of which answered wrongly in silence. Shipping without
them is a decision that can be made deliberately; it cannot be made by
omission.

## What does not qualify it

The feature freeze held throughout. The only additive surface across the four
candidates is `process.self().built`, which exists because a launcher could not
otherwise tell an interpreter from a built executable, and the worker pool was
broken without it. Three items are filed and deliberately not built, listed in
[rc4_qualification.md](rc4_qualification.md): a `flush()` builtin, a
diagnostic for an inline `if` whose `else` is taken while an enclosing `if` is
open, and a build environment of its own for every destructive test suite.

## Published

| | |
|---|---|
| `master` | `01c719e280f88a02576770ac09939a8e55591b4f` |
| tag | `v1.0.0` → `ff43e6e1403bf263091342418fdaa02689be5354`, remote identical to local |
| release | 18 assets: nine artifacts and a `.sha256` for each |

The assets carry **distribution-qualified names** because a release's assets
are one flat list and `gbasic_1.0.0-1_amd64.deb` is what both the Ubuntu and
the Debian build is called. The bytes are untouched — every renamed asset's
sha256 is the same as the one recorded above:

| asset | from |
|---|---|
| `gbasic_1.0.0-1_ubuntu24.04_amd64.deb` | `ubuntu-24.04/gbasic_1.0.0-1_amd64.deb` |
| `gbasic-build_1.0.0-1_ubuntu24.04_amd64.deb` | `ubuntu-24.04/gbasic-build_1.0.0-1_amd64.deb` |
| `gbasic_1.0.0-1_debian13_amd64.deb` | `debian-13/gbasic_1.0.0-1_amd64.deb` |
| `gbasic-build_1.0.0-1_debian13_amd64.deb` | `debian-13/gbasic-build_1.0.0-1_amd64.deb` |
| `gbasic-1.0.0-1.fc42.x86_64.rpm` | `fedora-42/gbasic-1.0.0-1.x86_64.rpm` |
| `gbasic-build-1.0.0-1.fc42.x86_64.rpm` | `fedora-42/gbasic-build-1.0.0-1.x86_64.rpm` |
| `gbasic-1.0.0-1.el10.x86_64.rpm` | `almalinux-10/gbasic-1.0.0-1.x86_64.rpm` |
| `gbasic-build-1.0.0-1.el10.x86_64.rpm` | `almalinux-10/gbasic-build-1.0.0-1.x86_64.rpm` |
| `gbasic-1.0.0-linux-x86_64.tar.gz` | unchanged |

**Checked as a reader would**, not as the builder: the tarball was downloaded
back from the published release, its `.sha256` verified, extracted, and its
binary asked what it is — `gBASIC (Good BASIC) 1.0.0`, no `+revision`, which
means a build from the tag and not a snapshot near it.

### The `-full` tarball, added 2026-12-26 after it was noticed missing

**The release went out with nine artifacts and should have had ten.** Every
release before it shipped two tarballs — the lean one and a `TIER=full` one
that links libcrypto, libssl and libcurl dynamically — and this one shipped
only the lean. That is not a cosmetic omission: with the lean download the
database, internet and AI chapters of the beginner book cannot be followed at
all (DOGFOOD 44), and the project's public page has offered both since 0.10.0.

It was noticed because Matthew asked whether the website was up to date. The
site's own `check-gbasic-release.sh` could not have caught it — it compares the
page against the version the page claims, and that page still claims rc3 — so
the question found what neither repository's checks were looking for.

| | |
|---|---|
| file | `gbasic-1.0.0-linux-x86_64-full.tar.gz`, 4,165,793 bytes |
| sha256 | `96a8868271546c03ef94c6efaae8713104f3f9cd6ef8e9753c36e6c600bdb68d` |
| built | from the same clean worktree of the tag, in `ubuntu:22.04` |
| glibc floor | 2.34 |
| links | exactly the full tier's set: `libcrypto.so.3 libc.so.6 libcurl.so.4 libm.so.6 libssl.so.3` |
| its own checks | sqlite 3.54.0 answering a query with FTS5, RTREE, maths and JSON; password hashing reading a hash libxcrypt wrote; 67 libraries swept with exactly the 2 the derivation predicts unable to load; `has_builtin` agreeing with what the artifact can do across 47 optional builtins; and it finds its own stdlib after being moved |

**Checked as a reader would:** downloaded back from the release, verified
against its sidecar, extracted, and asked what it is — `gBASIC (Good BASIC)
1.0.0` with **12 modules built**, against the lean tarball's smaller set.

The release now carries 20 assets: ten artifacts and a `.sha256` for each.

## The Windows artifacts, 2026-12-26, and the release's own install

Signed at the build VM's console on the `v1.0.0` tag, which reached that
machine as a **git bundle** rather than from the remote, so the artifacts could
be built before anything was published.

| | |
|---|---|
| `gbasic-1.0.0-x64.msix` | 41,936,577 bytes, `a3d374cc0a8d50c7152f79707b74894bec28afc26f4afa7c88e652982042d376` |
| `gbasic-build-tools-1.0.0-x64.msix` | 94,551,876 bytes, `8d7f2e9edd6cb494a2c6f55d7f9ed8ce737ad8e756df7be20761f5ea54654ca2` |
| `gbasic-1.0.0-windows-x64.zip` | 40,964,262 bytes, `63804a1c34feba8089a52d4a9040ec69df576a09a461e1eac8bef33d33f9ed77` |
| identity, both packages | `Version="1.0.0.99"` |
| signature, both | **Valid**, "Signature verified.", `CN=Microsoft ID Verified CS EOC CA 04`, Microsoft timestamp authority |
| the packaged binary | `gBASIC (Good BASIC) 1.0.0`, 17 modules, **none left out** |
| the runtime the add-on ships | `libgbasic.a` and `libgbasic-noqt.a` stamped with this build |

### The release's own packages, installed on a machine that had never held gBASIC

`win-clean` reverted to `pristine`, the two signed packages handed to it on
read-only media. **This is the release artifact itself, not a candidate's:**

| | |
|---|---|
| main package | `gBASIC.gbasic 1.0.0.99` |
| **add-on** | `gBASIC.BuildTools 1.0.0.99` — **visible at last**, see below |
| **no SmartScreen warning, no certificate prompt** | **Matthew's direct observation**, watching both installs: "No SmartScreen warnings or certificate prompts appeared." Recorded as an observation rather than as a measurement, because no script can see what a dialog did or did not put in front of a person — the release notes make this claim publicly, and this is the only evidence there can be for it |
| `--version` | `gBASIC (Good BASIC) 1.0.0`, no `+revision`, through the package's own alias |
| `--modules` | seventeen rows |
| execution | `execution: ran 42` |
| **`spawn`** | `spawn: worker got: 7` |
| **`--build`** | `1 of 1 bodies compiled`, leaving `aotcheck.exe` 21,480,448 bytes |
| the built executable | `built 42` |
| **standalone, no tree, no `GBASIC_PATH`** | `built 42` |
| `CC`, `GBASIC_BUILD_TOOLS` | both empty — so nothing but the add-on supplied clang and the runtime |

The add-on appearing in that listing is the correction from rc6 taking effect:
the script now asks `Get-AppxPackage -PackageTypeFilter Optional` as well,
because the default returns main packages only. rc5's and rc6's reports both
said `NOT INSTALLED` about a package that was installed and working, and this
is the first run where the listing and the behaviour agree.

### The App Installer file, built and deliberately not published yet

`tools/build-appinstaller.sh` generated `gbasic-1.0.0.appinstaller` (1,302
bytes) from the packages themselves, naming `gBASIC.gbasic 1.0.0.99` with
`gBASIC.BuildTools` as an optional package — §9 of
`docs/aot_windows_design.md`, the one-step install of both.

**Its URIs are the site's**, from `packaging/distribution.conf`, the single
place that address is written: `https://gbasic.tedderland.com/releases/…`. Until
the site hosts the two `.msix` files at exactly those URLs, the file is inert,
and anyone downloading it gets a failure. It is therefore **not** on the GitHub
release: publishing an asset that cannot work is the failure mode this
document's audit section exists for. It goes up when the site does.

It was built at all only because Matthew asked whether the website was up to
date — the same question that found the missing `-full` tarball.
