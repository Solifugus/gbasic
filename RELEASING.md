# Releasing gBASIC

Most of a release is already checked by something. This page is the **order**,
and for each step it names the gate that enforces it — so the prose never
becomes the authority. Where a step is genuinely manual, it says so.


## Before you start: what changed, and what a book has to revisit

`./tools/since-release.sh [tag]` reports the MECHANICAL half — which pinned
diagnostics and goldens moved since the last tag, split into *modified* (a
passage quoting one is now wrong) and *added* (something new to teach), plus the
docs pages touched and the commit subjects.

**It is a floor on what changed, never a ceiling**, and the reason is worth
knowing before trusting it: it sees only diagnostics a GOLDEN pins. Measured on
`v0.4.0..HEAD`, one `.err` moved while the same commit reworded the sentence
NINE module dispatchers emit — none of those nine is pinned, so none appeared.

So `CHANGELOG.md`'s **Unreleased** section stays hand-written and is kept current
as work lands rather than reconstructed at release time. "This breaks working
programs" is a judgement, and the curated note is the one a reader sees; the tool
exists to make writing it cheap, not to replace it.

## 1. Green gate

```sh
./tests/run_all.sh
```

Every suite, discovered by glob. A suite that **skipped entirely** is reported
separately from one that passed, because a green line that ran no assertions is
how a gate shrinks.

If another session is working in this tree — they often are — check
`git status` and confirm any failure is theirs before reading it as yours. Set a
failure aside and re-run the suite to prove it.

## 2. Close the changelog and bump the version

`## Unreleased` becomes `## <version> — <date>`. Lead with what a **reader of
the release** needs, not a list: what broke, what moved, and which of the
entries below change what a diagnostic *says*, since anything quoting a message
verbatim has to re-capture it.

The version is stated in **seven** places and guarded **four** ways. Bump all
seven; the gates catch a miss:

| Place | Guarded by |
|---|---|
| `src/main.c` (`printf("gBASIC …")`) | the source of truth for the three below |
| `README.md` (the `--version` code block) | `run_examples.sh` compares `--version` to it |
| `examples/gbasic_site/site.bas` | `run_docs_gate.sh` derives the wanted version from `src/main.c` |
| `examples/gbasic_site/site_postgres.bas` | same, and checked separately — the prototype and the deployed app can drift |
| `src/gbasic.manifest` (`assemblyIdentity version`) | `run_windows_suite.sh` compares it to `--version`, with the Win32 fourth component appended |
| `README.md` (the prose line) | — |
| `CLAUDE.md` | — |

A half-bumped tree cannot ship. That is the point of four independent checks.

**Also re-check every `(*since X.Y.Z*)` label added since the last tag.** They
are written while an increment is landing, which is before anybody has decided
what the next version is called, and nothing guards them: four said `0.9.1`
when 0.10.0 shipped, because the work that produced them had assumed a patch and
the rule above makes a release that ADDS something a minor. `git diff
<last-tag>..HEAD -- docs/reference.md | grep -n 'since '` is the whole check.
(A marker the release replaces mechanically — the device the cookbook syncs
already use — would remove the step rather than remind anybody of it; that is
not built.)

**The manifest was the SEVENTH and this table said six until 2026-10-08.** The
Windows port added `src/gbasic.manifest` and, to its credit, the guard for it in
the same breath — which is what caught the miss: bumping the documented six left
the manifest at `0.6.0.0` and `run_windows_suite.sh` failed with
`says 0.6.0.0 but gbasic --version says 0.6.1`. A Win32 assembly version has
**four** components, so the check appends `.0` rather than comparing the strings,
and the bump is `X.Y.Z.0`.

**One version string in that list is NOT the release and must not move with
it.** `book_version()` in `examples/gbasic_site/site.bas` is the release **the
paperback was written against** — the page's own prose promises that archive
stays downloadable, and the checksum is printed on paper where it cannot be
corrected afterwards. The docs gate's check reads `version: "…"` and therefore
does not see it, which is deliberate; what that means in practice is that a
blanket `sed -i s/0.4.0/0.5.0/g` over the tree would pass every gate and break a
printed promise. **Bump the six by name, never by sweep** — the same correction
this file already carries for the blanket `rm` in step 7, and for the same
reason: the convenient command and the promise disagree, and the command wins.

`site.bas` holds **two** version strings for that reason: the release
(`version:`, guarded) and the book's pin (`book_version()`, which only changes
when a new edition is pinned, and that is not a release decision).

## 3. Commit, then tag

```sh
git tag -a vX.Y.Z -m "gBASIC X.Y.Z — <one line>"
```

## 4. Build both tiers **from a clean worktree of the tag**

Not from the working tree. `tools/build-release-tarball.sh` mounts `$PWD` and
does `cp -r /src` with **no dirty-tree check**, and other sessions work in this
repo — on 2026-09-27 an uncommitted one-line fix was live in the tree at build
time and would have shipped in a published artifact.

```sh
git worktree add --detach /tmp/rel vX.Y.Z
cd /tmp/rel
TIER=lean ./tools/build-release-tarball.sh
TIER=full ./tools/build-release-tarball.sh
```

Needs podman or docker: the binary's glibc floor is whatever it was **built**
against, and a development box is always the newest thing in the room. Each tier
asserts its own floor, its exact library set, that it runs, and that it finds its
stdlib after being moved. The build refuses rather than shipping an artifact
whose floor has risen.

~~`xlsx`, `xml` and `password_hash` are in **neither** tier, deliberately —
libxml2 and libxcrypt are the two libraries whose soname differs across
distributions.~~

**Struck at 0.8.0: all three are in BOTH tiers now.** The soname argument was
right and applied only to *dynamic* linking. libxml2, zlib and sqlite are linked
statically from pinned, checksum-verified sources, and `password_hash` uses the
vendored yescrypt — so the varying soname is never consulted. What each tier
*does* still exclude is libpq, unixODBC, OpenLDAP and GObject-Introspection, and
the lean tier additionally libcurl, libssl and libcrypto. See
`docs/dependency_linking_design.md`.

Each tier now also asserts, on the artifact rather than in a suite, that
**`has_builtin` agrees with what the binary can actually do** — the one check
`run_capabilities.sh` says it cannot make, because this machine builds
everything and the defect it guards only exists in a build with the dependency
absent.

## 5. Verify by running the artifact, not by reading the log

Extract it and do the thing a reader would do. Reading the build log is what
misses a script whose own header claims a library the tier excludes.

```sh
tar xzf gbasic-X.Y.Z-linux-x86_64-full.tar.gz
cd gbasic-X.Y.Z-linux-x86_64-full
env -u GBASIC_PATH bin/gbasic --version
# then a real program: a sqlite insert and query, an http fetch
```

## 6. Push

```sh
git push origin master && git push origin vX.Y.Z
```

## 7. Publish to the website — **manual, and not in this repo**

The live page is `content/projects/gbasic.md` in the **tedderland** checkout, not
`examples/gbasic_site/site.bas` here (that one is a prototype and is not what
serves). Stage the artifacts and deploy from there:

**A PUBLISHED RELEASE A BOOK IS BASED ON IS NEVER REMOVED** (decided
2026-10-02). This step used to begin `rm -f downloads/gbasic/gbasic-*`, "the
current release only" — which would have deleted the archive the page's own prose
promises: *"the book was written against gBASIC 0.3.0 and prints that archive's
checksum on paper, so 0.3.0 stays downloadable here for as long as the edition is
in print."* The instruction and the promise contradicted each other, and the
instruction would have won.

The page now declares the roles in its front matter, and the checker enforces
both directions:

```
version: 0.4.0        the current release — every check is asked of this tag
pinned:  0.3.0        archives that must stay downloadable
```

```sh
cd ../tedderland
# Remove ONLY artifacts for versions that are neither current nor pinned.
# NEVER a blanket rm: a pinned release must stay downloadable, and the checker
# refuses the deploy when one is missing.
cp ../gbasic/dist/gbasic-X.Y.Z-linux-x86_64*.tar.gz* downloads/gbasic/
$EDITOR content/projects/gbasic.md   # set `version:`, add the previous one to `pinned:`
git add -A && git commit -m "gBASIC X.Y.Z"
./deploy.sh --dry-run                               # read what it would change
./deploy.sh                                         # rsync --delete to the live host
```

`deploy.sh` runs `./check-gbasic-release.sh`, which **refuses** while the page is
dishonest about the release it names. It checks the page against **the tag**, not
against this tree — a published page describes a release and is therefore
*supposed* to lag development. So it requires that the page **declare** its
current version and any pinned ones, that every version it names be one of those
(a stale or typo'd version is still caught, which is what the old "exactly one"
rule was really protecting), that each be **tagged** (nothing advertises a release
that does not exist), that each pinned archive still be **staged** (the promise
runs both ways — that is the check that would have caught the blanket `rm`), and
then asks of the current tag: does every link into the repo resolve,
does every licence the page names appear in the SPDX headers, are the artifacts
it offers actually staged, and do its library counts match — the last measured by
loading every library with the staged binary itself.

That check exists because this repo's four doc-truth gates all stop at its
boundary, and a licence change once left the public page stating rights nobody
had. Checking against HEAD was the first attempt and was wrong: it refused a page
that was perfectly correct about 0.3.0 the moment development moved on, and since
`deploy.sh` rebuilds and rsyncs the **whole site**, that refusal would have
blocked a deploy of any of the other thirty projects while complaining about
gBASIC.

Old artifacts are **removed, not kept**: a superseded tarball that stays live is
precisely the file nobody should still be getting.

**`pinned:` MEANS A PROMISE EXISTS, NOT "RECENT"** — and this needed saying
because I got it wrong on 2026-10-03, the same day the rest of this section was
written. Staging 0.5.0, I added **0.4.0** to `pinned:` on the reasoning that a
superseded archive somebody may already be pointing at is not the file to delete
on the day it is superseded. Defensible, and not the policy above; worse, it was
**circular** — adding 0.4.0 to `pinned:` made that line the only place the page
named it, which then satisfied the checker's rule that every version named be
current-or-pinned. The pin justified itself.

The test is whether **something outside this repo promises the archive**. Today
exactly one thing does: the paperback prints 0.3.0's checksum on paper, where it
cannot be corrected. A release that was merely current last week promises
nothing. On that rule the list does not grow — which is the state the sentence
above exists to protect, since on the other rule it grows by one every release
forever.

Reverted at 0.5.1 (`pinned: 0.3.0` alone, 0.4.0's and 0.5.0's artifacts
removed). **If a grace period is wanted, it is a rule with a stated length that
belongs here and in the checker — not a judgement made per release in a commit
message.**

## 8. The GitHub release

Written out properly after 1.0.0, where this step was one line reading "a
GitHub Release page, if wanted" and everything below had to be improvised. It
is not optional: since 0.7.0 the GitHub release is where the artifacts a reader
downloads actually live, and the website links them.

**The one distinction that governs everything here:**

| | |
|---|---|
| **the tag** | immutable in practice. Once pushed and fetched by anyone, moving it is a lie about history. Get this right. |
| **the page and its assets** | editable forever — title, notes, files added, replaced or removed. Nothing here needs to be perfect first time. |

So: take care over the tag, and treat the page as amendable.

### 8.1 Which kind of release this is

Three kinds, and every version-bearing thing in the project derives from which
one it is. Nothing below is a judgement call — each column is produced by a
script from the version string.

| | candidate | stable | maintenance |
|---|---|---|---|
| version | `1.1.0-rc2` | `1.1.0` | `1.0.1` |
| deb / rpm | `1.1.0~rc2-1` — the **tilde** sorts BELOW the release | `1.1.0-1` | `1.0.1-1` |
| MSIX / package number | `1.1.0.2` | `1.1.0.99` | `1.0.1.99` |
| `gh release create` | `--prerelease` | `--latest` | `--latest` |
| the website's `version:` | unchanged — a candidate is not what the page offers | moves to it | moves to it |
| superseded artifacts | kept while the candidate is current | see step 7's `pinned:` rule | same |

`tools/msix-version.sh` is the one place the four-number mapping lives; ask it
rather than working it out:

```sh
tools/msix-version.sh 1.1.0-rc2   # 1.1.0.2
tools/msix-version.sh 1.1.0       # 1.1.0.99
```

**Why `.99`.** Four numbers cannot carry a `+revision`, so `rcN` takes `.N` and
a release takes `.99`, which sorts above every candidate of that version. It
also means a **rebuilt candidate collides with itself**: a second build of
`rc2` is still `1.1.0.2`, and Windows refuses it with `0x80073D19`. Remove the
installed one first, or bump the candidate.

A maintenance release is procedurally a stable release. The only differences
are social: its changelog section says what it fixes rather than what it adds,
and the version it supersedes usually becomes `pinned:` on the website rather
than being removed.

### 8.2 The tag, and keeping it

Created and signed in step 3, pushed in step 6. Before anything else here,
prove both ends agree:

```sh
git tag -v vX.Y.Z                                  # "Good signature"
test "$(git rev-parse vX.Y.Z)" = "$(git ls-remote --tags origin vX.Y.Z | cut -f1)" \
    && echo "tag objects match"
```

**Superseded candidate tags are kept, not deleted.** `v1.0.0-rc4` through
`v1.0.0-rc6` are still published, because a finding reported against one has to
remain placeable and because each records what it was qualified against.

### 8.3 The artifact inventory

Thirteen files for a release that ships Windows, which 1.0.0 was the first to
do. Check them off; the release went out once with nine because nothing was
counting:

| | file |
|---|---|
| Linux, portable | `gbasic-X.Y.Z-linux-x86_64.tar.gz` |
| Linux, portable, full tier | `gbasic-X.Y.Z-linux-x86_64-full.tar.gz` |
| Ubuntu 24.04 | `gbasic_X.Y.Z-1_amd64.deb` + `gbasic-build_…` |
| Debian 13 | `gbasic_X.Y.Z-1_amd64.deb` + `gbasic-build_…` |
| Fedora 42 | `gbasic-X.Y.Z-1.x86_64.rpm` + `gbasic-build-…` |
| AlmaLinux 10 | `gbasic-X.Y.Z-1.x86_64.rpm` + `gbasic-build-…` |
| Windows, installer | `gbasic-X.Y.Z-x64.msix` |
| Windows, build tools | `gbasic-build-tools-X.Y.Z-x64.msix` |
| Windows, portable | `gbasic-X.Y.Z-windows-x64.zip` |
| (not an asset — see 8.8) | `gbasic-X.Y.Z.appinstaller` |

**Both tarball tiers ship.** The lean one carries no libcrypto, libssl or
libcurl, so with it alone the database, internet and AI chapters of the
beginner book cannot be followed at all (DOGFOOD 44). `TIER=full
tools/build-release-tarball.sh` builds the second; step 4 builds the first.

### 8.4 Distribution-qualified filenames

**A release's assets are one flat list.** Both the Ubuntu and the Debian build
are called `gbasic_X.Y.Z-1_amd64.deb`, and the second upload collides with the
first. Copy to qualified names, and keep `dist/`'s own layout untouched:

| asset | from |
|---|---|
| `gbasic_X.Y.Z-1_ubuntu24.04_amd64.deb` | `ubuntu-24.04/gbasic_X.Y.Z-1_amd64.deb` |
| `gbasic_X.Y.Z-1_debian13_amd64.deb` | `debian-13/gbasic_X.Y.Z-1_amd64.deb` |
| `gbasic-X.Y.Z-1.fc42.x86_64.rpm` | `fedora-42/gbasic-X.Y.Z-1.x86_64.rpm` |
| `gbasic-X.Y.Z-1.el10.x86_64.rpm` | `almalinux-10/gbasic-X.Y.Z-1.x86_64.rpm` |

(and the same four for `gbasic-build`). Renaming is safe — a package's version
lives in its metadata, not its filename, which is why step 5 asks `dpkg-deb -f`
and `rpm -qp` rather than reading the name. **Then prove the bytes survived the
copy** by re-hashing each renamed file against the value recorded in step 5.

### 8.5 SHA-256 beside every asset

The convention since 0.10.0: one `.sha256` per artifact, holding the asset's
own name so `sha256sum -c` works where it lands.

```sh
cd <the qualified-name staging directory>
for f in *; do case "$f" in *.sha256) ;; *) sha256sum "$f" > "$f.sha256" ;; esac; done
sha256sum -c *.sha256          # every line must say OK
```

### 8.6 Windows: signing is console work

**Three artifacts, two of which must be signed, and none of it can be done over
SSH.** The signing credential is bound to an interactive logon — measured three
ways: `az account get-access-token` fails DPAPI decryption, even
`New-SelfSignedCertificate` returns `NTE_PERM`, and `Add-AppxPackage` returns
`0x80070005`. `az account show` is **not** a test of the first; it reads a
cached profile and makes no network call.

At the build VM's console, in an MSYS2 CLANG64 shell:

```sh
export PATH="$PATH:/c/Program Files/Microsoft SDKs/Azure/CLI2/wbin"   # MSYS2's
                        # login profile replaces PATH, so az is missing from it
cd /c/Users/matth/development/gbclang
git fetch --tags && git checkout vX.Y.Z      # or `git fetch <bundle>` if the
                                             # tag is not yet published
az login                                     # only if the token is stale
MSIX_SIGN=azure tools/build-msix.sh               # main package + the zip
MSIX_PACKAGE=tools MSIX_SIGN=azure tools/build-msix.sh   # the add-on
```

**`build-msix.sh` builds ONE package a run.** 1.0.0-rc5 shipped a main package
at `1.0.0.5` beside an add-on still at `1.0.0.3` because the second invocation
was forgotten — and the add-on stages `libgbasic.a`, the runtime a built
program links against, so that pair would have linked rc3's runtime behind an
rc5 interpreter with nothing raising a word.

Then ask each artifact what it is, rather than reading its name:

```sh
unzip -p gbasic-X.Y.Z-x64.msix AppxManifest.xml | grep -o 'Version="[0-9.]*"' | head -1
powershell -NoProfile -Command "(Get-AuthenticodeSignature '<path>').Status"
unzip -o gbasic-X.Y.Z-x64.msix -d /tmp/pkg && /tmp/pkg/bin/gbasic.exe --version
unzip -l gbasic-build-tools-X.Y.Z-x64.msix | grep libgbasic   # dated TODAY
```

The manifest `Version` is derived from the binary's own `--version` at build
time, so `X.Y.Z.99` is itself evidence the build ran against a release tree.

### 8.7 Draft first, publish when the set is complete

```sh
gh release create vX.Y.Z --draft --verify-tag \
    --title "gBASIC X.Y.Z" --notes-file notes.md  <assets>
# ... upload anything that arrives later, check the page, then:
gh release edit vX.Y.Z --draft=false --latest
```

`--verify-tag` **aborts if the tag is not already on the remote** — without it,
a typo'd tag name is created for you against the default branch. A draft is
also the only way to be safe if immutable releases is ever enabled (8.10).

Browser equivalents, for each of the above: Releases → *Draft a new release* →
choose the existing tag from the dropdown (never *create new tag*) → title,
body, drag the files in → *Save draft*, then *Publish release*. Same result; the
CLI is preferable only because it is repeatable and leaves a record of what was
run.

### 8.8 The website and the App Installer come after

`tools/build-appinstaller.sh` generates `gbasic-X.Y.Z.appinstaller`, which
installs both Windows packages in one step (§9 of
`docs/aot_windows_design.md`). It needs both `.msix` files to exist first:

```sh
GBASIC_RELEASE=1 tools/build-appinstaller.sh
```

**It is NOT a GitHub release asset.** Its URIs come from
`packaging/distribution.conf` — the single place that address is written —
and point at `https://gbasic.tedderland.com/releases/…`. Until the website
hosts the two `.msix` files at exactly those URLs, the file is inert and
anyone who downloads it gets a failure. Publishing an asset that cannot work is
worse than publishing none. It goes up with the site, in step 7.

Step 7 is also what moves the website to this release: its `version:` front
matter, its download links, and `./check-gbasic-release.sh`, which **reads this
tree** and so needs no version typed into it. Note what that checker cannot do:
it compares the page against the version THE PAGE claims, so a page left on an
old release agrees with itself perfectly. It will not tell you the site is
stale.

### 8.9 Verify what a reader gets, not what you built

Every check before this one was asked of a file on the build machine. This one
is asked of the published release:

```sh
gh release download vX.Y.Z --dir /tmp/dl \
    --pattern "gbasic-X.Y.Z-linux-x86_64.tar.gz" \
    --pattern "gbasic-X.Y.Z-linux-x86_64.tar.gz.sha256"
cd /tmp/dl && sha256sum -c *.sha256
tar xzf gbasic-X.Y.Z-linux-x86_64.tar.gz
gbasic-X.Y.Z-linux-x86_64/bin/gbasic --version    # X.Y.Z with NO +revision
```

A `+revision` suffix means a snapshot near the tag rather than the tag, which
is what a correctly-signed package of a three-week-old tree looked like once.
Run `gh release download` from inside a checkout (or pass `-R OWNER/REPO`); it
needs the repository context, and `-D/--dir` is where the files go.

### 8.10 Corrections, and the one thing that cannot be corrected

| | |
|---|---|
| notes wrong or now false | `gh release edit vX.Y.Z --notes-file notes.md` |
| an asset missing | `gh release upload vX.Y.Z <file> <file>.sha256` |
| an asset wrong | `gh release upload vX.Y.Z <file> --clobber`, or `gh release delete-asset vX.Y.Z <name>` |
| not meant to be latest | `gh release edit vX.Y.Z --prerelease`, or `--latest` on the one that is |
| **the tag points at the wrong commit** | **nothing.** Cut the next version. Do not move a published tag |

1.0.0 needed three of these: the `-full` tarball was missing, the notes
promised Windows packages that did not exist yet, and the notes later had to
name them. All three were ordinary.

### 8.11 Immutable releases

A repository or organisation setting, **off by default and not enabled here**.
With it on, a published release's assets and its Git tag cannot be changed or
deleted, the tag cannot be reused even if the repository is recreated, and an
attestation records the tag, commit and assets. Title, notes and the
latest/prerelease flags stay editable.

What it would change about this procedure: 8.7's draft stops being a
convenience and becomes mandatory, because protections take effect at
publication and 8.10's `upload`, `--clobber` and `delete-asset` all stop
working on a published release. The `gh release verify` and
`gh release verify-asset` subcommands that check immutability need a newer CLI
than the 2.46.0 this machine has — its `gh release` offers only create, list,
delete, delete-asset, download, edit, upload and view.

## 9. Manual tail

- Tell any downstream session that pins a release (the book pins one, and runs
  its examples against the **tarball's** binary rather than `PATH`, or the pin is
  decorative).
