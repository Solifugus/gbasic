# gBASIC 1.0: release readiness

**Status: RECORD** (an assessment, not a description of behaviour). Written 2026-12-17 at Matthew's request, to separate
what is still engineering from what is administrative and distribution work.
Nothing here is a release decision; 1.0 is not tagged and not published.

The figures are measurements, each with the run that produced it named. Where
something has not been observed it says so rather than inferring from a chain
that ought to hold.

---

## 1. The short answer

**The engineering is done and the distribution is not.** Every one of
Matthew's seven *required before 1.0* criteria (§50.8 of
`windows_port_status.md`) is implemented and exercised by a suite on both
platforms; all four *strongly desired* items are too. What remains on the
engineering side is a gate, a sweep, and one local credential whose fix is
written and not yet run.
What remains on the distribution side is work only Matthew can do or authorise:
a host for the download, a signing session, and three questions that want a
lawyer or an outside machine rather than a compiler.

The sharpest way to say it: **a 1.0 could be built today and could not be
downloaded by anybody.**

---

## 2. Engineering work remaining

| # | Item | Size | Blocks 1.0? |
| --- | --- | --- | --- |
| E1 | ~~`run_net`'s drip tier: a `close_notify` that does not arrive on Windows~~ | **CLOSED 2026-12-17** (§52.5): a race at the close, 0/6 before and 6/6 after | no |
| E2 | The MSIX **test** certificate cannot be exported, so local package signing is broken | **RECLASSIFIED 2026-12-18**: needs an INTERACTIVE session on the VM, not engineering (§53) | No -- release signing is Azure's and works |
| E3 | A clean two-lane gate on the accumulated commits, then the push | 2 x ~80 min | **Yes** |
| E4 | Re-sweep Windows after tonight's fixes | ~2.5 h unattended | **Yes** |
| E5 | `run_web_pool`: a deterministic form of the no-table session claim (§51.2) | small | No -- the claim is covered, the distribution is not |
| E6 | Windows service hosting | substantial | No -- deferred by ruling, architecture accommodates it |

**E1 is closed.** The wire was watched, as §48.3 said it should be, and the
alert was never on it: a 19-byte encrypted alert refused for want of room
behind a reader taking 4 KiB at a time, deferred to a POLLOUT that need not
arrive before the descriptor goes, and lost outright at a second close door
that ignored the refusal. win11: 0 of 6 runs delivered it before, 6 of 6 after,
and `run_net tls` passes there for the first time. §52.5 has the measurements.

**E3 is done** (2026-12-18): both lanes clean on `b2b8c7bd63`, pushed
`4abf3ea8..b2b8c7bd`, six commits, no tag.

**E2 is not engineering work.** Trying to verify it found that a key cannot be
PERSISTED at all over OpenSSH: `New-SelfSignedCertificate` is refused with
`NTE_PERM` under CNG and `ERROR_ACCESS_DENIED` under the legacy CSP,
`Import-PfxCertificate` silently imports nothing, a certificate that does land
reports `HasPrivateKey` true while `Remove-Item` answers *"Keyset does not
exist"*, and `GetRSAPrivateKey` answers *"Invalid provider type specified"* --
one cause behind all of it, since an in-memory RSA key in the same session
succeeds. `signtool /f` must put the key in a container, so **no local
signature can be made or verified from a non-interactive session, by any
route**, including a certificate made with openssl and handed over as
`MSIX_PFX`. The item therefore belongs with the administrative work: it wants
someone at the machine, and it is five minutes there. §53 of
docs/windows_port_status.md records the measurements.

Two real defects were found on the way and are fixed: the cert script named the
WRONG CAUSE when creation failed (a non-terminating error left `$cert` null, so
it reported "cannot export its private key" and then threw twice more), and
`tools/build-msix.sh` still told the reader to use an **UCRT64** shell, which
has not been the toolchain since 2026-12-10 and fails at `libpq-fe.h`.

**Nothing on the engineering list is discovery any more.** E4 is process; E5 and
E6 do not block.

---

## 3. Administrative and distribution work remaining

None of this is code, and most of it cannot be done from here.

| # | Item | Who |
| --- | --- | --- |
| A1 | Hosting and TLS for `gbasic.tedderland.com/releases/` | Matthew |
| A2 | An `az login` **and the signing build itself**, both from an INTERACTIVE session, as the Certificate Profile Signer | Matthew (§53.3) |
| A3 | Whether KSyntaxHighlighting's GPL and MIT files beside its LGPL ones change what must ship | a lawyer |
| A4 | Installing the signed package on a machine that has never trusted the test certificate | an outside machine |
| A5 | What SmartScreen does to the download on first release | observation, after A1 |
| A6 | Studio must declare the `.gbas` `open` verb in its own package | the Studio project |
| A7 | The release notes, the version bump, the tag and the announcement | Matthew's call |

**A1 is the critical path.** `packaging/distribution.conf` names the base and
the `/releases/` directory, and `tools/build-appinstaller.sh` reads it under
`GBASIC_RELEASE=1`, so the artefacts know where they will live; nothing has
ever been served from there. Until it is, A4 and A5 cannot happen either,
because both need a real download.

**A2 IS NOT "RUN ONE COMMAND", measured 2026-12-19 (§53.3).** An `az login` in
one session does not let another session sign: the refresh token is held by the
Windows token broker, bound to the interactive logon, and over SSH
`az account get-access-token` fails with *"An attempt was made to reference a
token that does not exist"*, error `-2147023888` = `0x80070520`
`ERROR_NO_SUCH_LOGON_SESSION`. The signing plug-in's `AzureCliCredential` then
fails with *"Please run 'az login' to set up account"* although `az login` HAD
been run, in PowerShell at the desktop. So the build must run in the same
interactive session as the login, or signing needs a SERVICE PRINCIPAL, whose
secret is supplied directly and belongs to no session -- the documented CI path,
and the only way this becomes unattended.
**THE SAME MECHANISM AS E2, which this page said it was not.** The distinction
drawn here between a key container and the Azure path was wrong: an interactive
logon is what both secrets are tied to, and a non-interactive one has neither.
**`az account show` IS NOT A TEST OF IT** -- it reads a cached profile file and
makes no network call, so it answers for an account whose credential cannot
obtain a token. `az account get-access-token --scope
https://codesigning.azure.net/.default` is the question.

**A2 costs $9.99 a month and is already paid for and validated** (§24): the
account `gbasicsigning`, the profile `gbasicrelease`, an Individual/Public
identity validation completed, and signing measured at about 2 s per file with
the chain running to a root Windows trusts by default. Nothing further is owed
on enrolment, credentials or recurring expense -- the question Matthew asked
before committing to a paid service was answered before the service was bought.

**A3 is the one licensing question left.** The package's own position is
settled: it already ships LGPL-3 Qt with a replace-and-source offer
(`packaging/windows/source-offer.txt`, written this week because it was missing
entirely), and PostgreSQL and OpenLDAP add only permissive licences whose text
is now carried. KSyntaxHighlighting is LGPL as a library, and its source tree
carries GPL and MIT files beside that. The conservative reading costs nothing
to adopt; the question is whether it must be.

---

## 4. The criteria, one at a time

### Required before 1.0

| Criterion | State | The measurement |
| --- | --- | --- |
| Deterministic time zone behaviour | **Done** | `gb_localtime` resolves a named `TZ` through ICU; launched by cmd.exe the binary answers 5h30 for Kolkata, 13h45 for Chatham, -2h30 for St Johns, and refuses `Not/AZone` by name. From 2026-12-17 the suites gather those rows themselves (`gb_tz`), not by hand. Level 2 of the precedence stays RESERVED for 1.0 by ruling. |
| The silent Windows glob failure | **Done** | `run_glob` PASS on Windows; both separators accepted there (§50.2, his reversal of my recommendation). |
| PostgreSQL on Windows | **Done** | `pg` built, opened not linked; the bound functions run (a real connect to a dead port reports libpq's own message) with the unreachable-library control beside it. |
| Fully functional syntax highlighting | **Done** | `src/ksyntax.c` searches Windows' four real locations; `run_ui_source` and `run_ui_notebook` PASS on Windows. |
| Graceful shutdown of supported web server configurations | **Done** | `watch(process.stopping)`, one event for SIGTERM, CTRL_BREAK and a console close. `run_shutdown`: 10 checks Linux, 6 Windows. All four outcomes distinguishable: `exit 0`, `124` on grace expiry, the native forced status, and an application's own `exit(3)` preserved. |
| Windows memory safety testing where supported | **Done** | ASan and UBSan over the five C tiers on both platforms, each measured as the other's control; `docs/memory_safety.md` states what is NOT checked, which on Windows is leaks and the interpreter's own invalid accesses. |
| Clean installation and independent runtime deployment | **Done, with A4 outstanding** | MSIX installs and `check-installed.ps1` passes 8/8 on the signed package; `--build` makes an .exe needing no non-system DLL. The gap is that the install was onto a machine that already trusted the test certificate. |

### Strongly desired before 1.0

| Criterion | State |
| --- | --- |
| LDAP | **Done.** Opened not linked, all 19 functions bound (the nineteenth found by the linker after a regex without digits hid it); `run_ldap` PASS on Windows, its first pass there. |
| Guaranteed self-command information | **Done** (§50.6: guaranteed for self, best effort otherwise). |
| Sustained server workload testing | **Done.** `run_web_sustained`: 2200 requests, 0% growth over the window against a deliberate leak's 52%, the control being the point. Windows measurement in flight tonight. |
| Complete documentation of platform differences | **Done.** `docs/platform_differences.md`, with the rule that a difference not on the page is a defect. |

### Acceptable to defer

Native Windows service hosting; other-process command retrieval on Windows;
Windows leak-detection parity; fine-grained automated dependency packaging;
general platform capability discovery. **All five are still deferred and none
has grown teeth.**

---

## 5. Where the suites stand

| | Linux | Windows |
| --- | --- | --- |
| Last full run | **286 PASS, 0 FAIL**, both lanes, at `df41a0358c` (2026-12-16) | **264 PASS, 5 FAIL**, 19 skipped, at `fa004303` (2026-12-17, 02:10) |

The five Windows failures and what became of them:

| Suite | Cause | State |
| --- | --- | --- |
| `run_ui_cookbook` | Qt's offscreen plugin has no font database, so generic `monospace` resolves to Arial | fixed, platform golden |
| `run_portable` | its own control assumed a filename has no colon in it | fixed |
| `run_web_sustained` | the meter cannot read a native process by its Windows pid | fixed |
| `run_intake` | a ratio of whole runs carries a fixed cost on both sides | fixed |
| `run_net` | a close_notify refused for want of room and never retried | fixed, Windows `run_net tls` PASS |

All five are now closed. The commits are unpushed and the gate is stamped at
the previously pushed commit, so E3 is owed before anything moves.

---

## 6. What would make this a 1.0

In order, and nothing in it is discovery:

1. ~~E1 settled~~ -- done 2026-12-17, the wire watched and the race closed.
2. E4: a Windows sweep with no unexplained failure.
3. E3: a clean two-lane gate, and the push.
4. A1: something serving `https://gbasic.tedderland.com/releases/`.
5. A2: a signed package built against it, A4 and A5 observed on it.
6. A3 answered, and the notices adjusted if the answer says so.
7. Matthew's call on the version, the tag and the announcement.

Steps 1-3 are mine. Steps 4-7 are his.
