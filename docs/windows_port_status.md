# Windows port: what is measured, what is built, what is next

**Status: Record. THE PORT SHIPPED IN 0.7.0** (merged 2026-10-08, tagged
2026-10-09): a signed MSIX and a statically linked `gbasic.exe`. This page
opened "gBASIC is **Linux-only** today — `README.md` says so" for as long as it
took somebody to ask whether the documentation was current, which is the rot
every gate in this tree exists to prevent, in a page whose own subject is what
is built and what is next.

What has NOT changed is the guarantee: CI builds Ubuntu 22.04/24.04/current on
x86-64 **and nothing else**, so the Windows build is made and tested by hand.
That is a weaker claim than the Linux one and is worth stating wherever Windows
support is, rather than letting a reader infer the same footing.

Everything below was run. The commands are named so the next session can
re-measure rather than trust this page.

---

## 1. The number, and how to get it

```sh
./tools/cross-build-windows.sh
```

**123 errors on the baseline toolchain, MSYS2 UCRT64 gcc 16** (re-baselined
2026-10-02, see §9; it was 82 on Ubuntu's mingw gcc 13, and BOTH numbers are
correct for their compiler). It is a **ratchet**: the count lives in
`tools/cross-build-windows.baseline` with the toolchain it was measured on, and
the script fails if the count rises — or if it is run with a different
toolchain, since counts from two compilers say nothing about each other. It is
NOT wired into `run_all.sh` and is opt-in. Run it from an "MSYS2 UCRT64" shell.

It generates shim headers into a temp directory and throws them away. Some are
honest (`poll.h` → `WSAPoll`), some are deliberate lies (`termios.h`, `regex.h`)
whose only job is to let the compiler get far enough to count real errors.

## 2. What is already built

**`include/platform.h`** (139 lines) with `src/platform_posix.c` (127) and
`src/platform_win32.c` (136). Three Linux-specific mechanisms are behind it,
plus a socket seam:

| | POSIX | Windows |
|---|---|---|
| `gb_exe_path` | `/proc/self/exe` | `GetModuleFileNameW` (wide, then UTF-8) |
| `gb_arm_parent_death` | `PR_SET_PDEATHSIG` | Job Object, `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` |
| `gb_channel_socketpair` | `socketpair(SOCK_SEQPACKET)` | **returns 0 — refuses** |
| `gb_net_init`, `gb_sock_close`, `gb_sock_set_blocking` | no-ops / `close` / `fcntl` | `WSAStartup` / `closesocket` / `ioctlsocket` |

`platform_win32.c` is syntax-checked against a real `windows.h` and has **never
run**. Treat every line of it as unverified.

`tests/portable.sh` makes the harness run where the tools are BSD rather than
GNU; on Linux it defines nothing, and `GB_PORTABLE_FORCE` exercises the
fallbacks.

## 3. What the 82 errors are

- **16 constants in `eval.c`** — the bulk of it, and mechanical.
- `nfds_t`, `struct sigaction`, `mkdir` arity, `WNOHANG`.
- **`%z` in printf at 15 sites (18 warnings)**, which MSVCRT does not take. A
  wrong `Content-Length` is one of these, so it is a correctness bug rather than
  a warning to silence.
- A bundled ERE engine is needed: `regex.h` is one of the deliberate lies.
- A console line editor: `src/lineedit.c` is POSIX termios.

## 4. THE CORRECTION THAT MATTERS MOST

An earlier version of this scoping said the event loop mixes pipes with sockets
and therefore needs IOCP or `WSAEventSelect` plus threads — weeks of work, and
the stated Tier 1 blocker.

**Measured, that is false.** The main loop's pollfd set is the listening socket,
accepted clients, libcurl's transfer fds, and the mailbox only when actors are
in use. **Zero process pipes** — the grep over the region that builds it returns
0. So **`WSAPoll` serves the loop and it needs no redesign.**

The pipes are elsewhere: `process.run` and `process.poll` each poll a child's
stdout/stderr in their own call. Those need a Windows mechanism — overlapped I/O
or `PeekNamedPipe` — but that is **two functions, not an architecture.**

That correction is in `include/platform.h` and in the script's own output, and it
is the reason Tier 1 is a list rather than a research project.

## 5. What the ratchet CANNOT see, and says so

**A socket is not a file descriptor on Windows.** `read`/`write`/`close` on one
compile cleanly and fail at **runtime**, so no error count will ever notice. The
webserver already uses `recv`/`send` and the seam for the rest is `gb_sock_*`,
but every new socket call site is a chance to forget. This is the defect class
to watch, and it cannot be caught by compiling.

## 6. Tier 1, and what is deliberately out

**In:** the 16 constants, the socket seam, `WSAPoll` for the loop, a bundled
ERE, the console line editor, the 15 `%z` sites, pipe polling in two functions.

**Out of Tier 1, deliberately:** actors. `gb_channel_socketpair` **refuses**
rather than faking a channel, because `AF_UNIX`/`SOCK_SEQPACKET` has no Windows
equivalent that preserves message boundaries and fd passing, and a silently
different channel is worse than an absent one. `spawn` should raise a clear
refusal on Windows until Tier 2. **(Done 2026-10-03, §22: a length-prefixed
AF_UNIX stream, handles as paths. `gb_channel_socketpair` still refuses; the
Windows transport does not use a pair.)**

## 7. Two things to decide before writing much

1. **WSL or native?** Native is substantially more work; WSL makes the Linux
   build the Windows story and costs the user a setup step. Matthew has a Windows
   VM and was installing WSL on it. This page assumes native, because that is
   what the ratchet measures.
2. **Which libraries ship?** The release tiers are built for glibc and asserted
   against sonames (`tools/build-release-tarball.sh`). A Windows tarball needs
   its own tier definition and its own floor assertion. ~~and `xlsx`/`xml`/
   `password_hash` are excluded from BOTH Linux tiers already because libxml2 and
   libxcrypt sonames differ across distributions.~~ **Struck 2026-10-11: all
   three are in both Linux tiers now.** The soname argument was sound and
   applied to *dynamic* linking only; libxml2 and zlib are linked statically
   and `password_hash` uses the vendored yescrypt — in both cases the technique
   this port chose first, re-asked for Linux. See
   `docs/dependency_linking_design.md`.

## 8. House rules that apply here especially

- **Measure, don't assume.** §4 exists because the first scoping of this port was
  wrong about the single most expensive item, and reading more carefully would
  not have fixed it — only counting did.
- **A check that cannot fail is indistinguishable from one that passes.** §5 is
  the honest statement of what this ratchet does not cover.
- The ratchet count going DOWN is progress and the script says so; update
  `tools/cross-build-windows.baseline` in the same commit that earns the gain.

## 9. First session on a Windows machine (2026-10-02)

Windows 11 Pro 10.0.26200, x64. Toolchains: MSYS2 UCRT64 (gcc 16.2.0, make
4.4.1, bison 3.8.2) natively, and Ubuntu's mingw gcc 13-win32 under WSL.

**The toolchain decision: MSYS2 UCRT64.** The goal is a Windows download that
works as broadly as possible with nothing else installed. UCRT is the C runtime
built into Windows 10 and 11 (and delivered by Windows Update before that), so
a UCRT binary with libgcc linked statically needs no runtime shipped beside it.
MSVCRT is the legacy runtime Ubuntu's cross-compiler targets. The Makefile, the
`tools/*.sh` scripts and pkg-config all work unchanged under MSYS2, and it
packages zlib, libxml2, sqlite3 and libcurl for M3–M5.

**Why the count went 82 → 123, measured on the same tree:**

| | Ubuntu mingw gcc 13 (MSVCRT) | MSYS2 gcc 16 (UCRT) |
|---|---|---|
| errors | 82 | 123 |
| errors with `-fpermissive` | — | 80 |
| `%z` warnings (15 sites) | 18 | **0** |

gcc 14 made implicit declarations, incompatible pointer types and int-conversion
ERRORS by default; that is 43 of the 123 (39 + 3 + 1). They are real port work
(each is a POSIX function or type Windows lacks), merely reported at a different
severity. UCRT's printf accepts `%z`, so §3's fifteen `%z` sites are a defect
only for an MSVCRT build — still worth fixing if MSVCRT is ever targeted, but
not a Tier 1 blocker on this toolchain.

**Three defects in the ratchet itself, all fixed in the script:**
- WSL had mingw but not `make`; make failed with "command not found", the log
  held no `error:` line, and the script reported **"improved 82 -> 0" and
  PASSED**. A run that compiles nothing now FAILS. Proven both ways.
- `make clean` without `PLATFORM_OBJ` left `platform_win32.o` behind, so a
  later broken run could count a stale object as compiled. The script now
  removes objects itself.
- Every run deleted the COMMITTED `src/parser.tab.c`/`.h` via `make clean`; they
  are now kept aside and restored.
- (And under MSYS2's locale gcc quotes with `'` rather than `‘’`, so the
  "distinct causes" list printed EMPTY. Both are matched now.)

**ODBC, §4 of the plan — measured with a standalone C probe, not through gBASIC:**
- All **24** ODBC functions `src/eval.c` calls (inside `#if HAVE_ODBC`; the
  module is in eval.c, not `src/modules/`) **link against Windows' own
  `odbc32`** from the standard `<sql.h>`/`<sqlext.h>`. No unixODBC-specific
  call or header is used.
- The probe RAN: an ODBC 3 environment allocated as eval.c does, and
  `SQLDrivers` listed **3 drivers** (SQL Server, ODBC Driver 17 and 18 for
  SQL Server). `SQLLEN`/`SQLULEN` are 8 bytes, matching 64-bit unixODBC.
- **The 64-bit driver manager has NO Access driver on this machine.** Every
  Access/Excel/dBase/Text driver present is the 32-bit Jet driver. So §4's
  "SQL Server, Access and Excel-as-a-data-source" holds for SQL Server out of
  the box; Access/Excel need Microsoft's Access Database Engine (ACE)
  redistributable installed, or a 32-bit build.
- NOT verified: a real connection, a query, or a round trip. And eval.c uses
  the ANSI (`A`) entry points, which on Windows pass text through the system
  code page rather than UTF-8 — non-ASCII text could be mangled both ways.
  Candidate remedies are a UTF-8 `activeCodePage` application manifest or the
  `W` entry points; neither has been tried.

**Found by reading the code while porting it (none yet measured on Windows):**
- **Time zones.** `zone_push` sets `TZ` to an IANA name and checks
  `/usr/share/zoneinfo/<zone>`. Windows has no zoneinfo directory and its CRT's
  `TZ` takes a different syntax (`EST5EDT`), so every named-zone operation will
  fail or silently use the wrong offset. Candidates: Windows' ICU (`icu.dll`,
  Windows 10 1903+, carries IANA zones) or a bundled tz database. Unresolved;
  the `gb_setenv` seam compiles it, it does not make it correct.
- **`--line-buffered`.** Windows' `setvbuf` treats `_IOLBF` as FULL buffering,
  so the flag would silently do nothing — the MCP stdio deadlock. Needs an
  explicit flush per completed line. Recorded in `include/platform.h`.
- **stdin.** stdout/stderr go to binary mode at startup (`gb_stdio_binary`);
  stdin is left in text mode until something reading it on Windows is measured.

## 10. gbasic.exe builds natively and RUNS (2026-10-02)

From an "MSYS2 UCRT64" shell, `make` builds `gbasic.exe` (lean: every optional
module off). It is statically linked against libgcc/winpthread, so it imports
only Windows' own DLLs — the UCRT (`api-ms-win-crt-*`), KERNEL32, ADVAPI32 and
WS2_32 — and needs nothing installed beside it. The ratchet is at **0**, which
now means "the Windows build compiles clean" and must stay there.

**Measured on Windows 11, natively (not under MSYS2):**
- `tests/windows/smoke.bas`: **20 checks, 0 mismatches** — values, money,
  dates, durations, files, CRLF reading, the interior-NUL path refusal, and
  `process.run`.
- `tests/windows/process_run.bas` (new, cross-platform): **33 checks, 0
  mismatches** — argument quoting (13 hostile arguments round-trip exactly,
  including `C:\Program Files\`), stdout/stderr separately, exit codes, 2 MB on
  both streams at once without deadlock, `env` merge, `cwd`, a timeout that
  ends a 30 s child in ~1 s, and launch failure raised and as a record.
- stdout is LF-only: 0 CR bytes in the smoke run's output (binary mode).

**Proven red, not only green:** with the quoter's trailing-backslash doubling
removed, the ARGV tier first STAYED GREEN — `trailing\` needs no quoting, so it
never exercised the rule. Adding `has space\` and `C:\Program Files\` made the
perturbation fail, and the way it failed is the reason the tier exists: the
broken quoter made one argument SWALLOW THE NEXT, with nothing raised.

**How each POSIX mechanism maps (see include/platform.h and
include/posix_compat.h):**

| | Windows body | status |
|---|---|---|
| `process.run` | `CreateProcessW`, pipes drained on two threads, a Job Object (KILL_ON_JOB_CLOSE) for the timeout and for "nothing outlives the interpreter", an explicit inherited-handle list | **works**, 33 checks |
| `lock` | `LockFileEx` over the whole file | compiles; NOT yet exercised on Windows |
| `real_path`, library "beside the program" | `GetFinalPathNameByHandleW` (resolves links, requires existence) | compiles; NOT yet exercised; answers use `\` and a drive letter |
| close-on-exec | `SetHandleInformation` | compiles |
| prompt Ctrl-C | `signal()` with a re-arming trampoline | compiles; console behaviour NOT measured |
| prompt line editing | none: plain line input, history file kept | works as a plain prompt |
| `process.start/poll/read/wait/stop`, `process.which` | **refused by name** | next |
| `spawn` (actors), `webserver.listen` | **refused by name** | out of Tier 1 |
| regex | PCRE2, static (BSD-3), since 2026-11-03; TRE through libsystre before | NOT yet built or run on Windows: docs/regex_pcre2_design.md |

**What a Windows process.run cannot match, and says so:** there are no signals
(`signal` is always 0; a timed-out child reports `exit_code` -1), and
CreateProcess searches the program's own directory and the current directory
before PATH and appends only `.exe` — a `.bat`/`.cmd` needs `cmd /c`.

**Linux unchanged, checked as a difference** in WSL Ubuntu 26.04 (gcc 15.2):
HEAD and HEAD plus these changes built side by side with identical warnings,
eighteen suites run on both, logs identical bar line numbers, temp names,
timings, one non-deterministic child count and the order of one stderr line.
**Both `.bas` suites above also pass on Linux** (20 and 33 checks), so one file
asserts one behaviour on both platforms. Pre-existing failures on BOTH trees in
that environment, not investigated: run_repl's Ctrl-C tiers (5 to 10 checks,
varying run to run — timing-sensitive on a 2-core machine), run_library_depth
(the chart-library check), run_examples (gui_fields_test), run_negative (a real
server block), run_xlsx (fixtures it cannot read there).

## 11. The Linux suites, run against gbasic.exe (2026-10-02)

MSYS2 ships bash, so on a DEVELOPMENT machine the tree's own bash suites can
drive the native binary unchanged (`./gbasic` resolves to `gbasic.exe`). That is
the same test definitions Linux runs, which is far stronger than new Windows-only
tests. (An end user's machine has no bash; that is what tests/windows/ is for.)
A plain `make` in an "MSYS2 UCRT64" shell now builds the lean static binary:
optional modules are no longer auto-detected on Windows (see the Makefile).

**run_examples' whole list, keep-going:** 181 of 235 pass on Windows. Every
remaining failure is accounted for: 21 SKIP (xlsx/xml/password modules off by
design), 12 actors (Tier 2; each now says "not available on Windows"), 2 named
time zones, and 3 that fail on Linux in WSL too (crypto_kdf, env_builtin,
gui_fields). On Linux the same list gives IDENTICAL status before and after
every change in this section.

**Thirty-four suites run on Windows.** Twenty-three pass outright, among them
the error and warning models, money (146 checks), regex, numfmt, render,
continuation, keyword fields, for-each-index, stridx/arridx/recidx (their
COMPLEXITY tiers included), exponent literal, brace modifiers, parse-exit,
fake, lending, deposits, credit, scoring, chart, notation, insight, decision,
automation, try_decode, outline, persist, library_scope, dir_builtins. The
rest fail only on: actors or process.start (alias, optparams, scope,
equality_kinds, stderr); a module off by design that the suite thinks is
present because MSYS2 has the library installed (string_nul's sqlite door,
accounting's SQLite tier, finio's XML tier); POSIX-only fixtures (/bin/sh,
/etc/hostname, /dev/null, a Python signal probe, `/tmp/...` written INTO a
program, which a native binary cannot open); named time zones; and the two
library_depth failures Linux-in-WSL has too.

**WHAT RUNNING THEM FOUND, each fixed and proven:**
- **`with lock(f)` lost the write inside it, silently.** Windows locks are
  MANDATORY: locking the whole file blocked the program's own write. gb_flock
  now locks one byte at 2^62, past any content, which is flock's advisory
  meaning. examples/lock_test.gb passes.
- **`write`/`append` reported success for bytes that never arrived -- ON LINUX
  TOO.** fclose's result was ignored, and the bytes reach the file in fclose.
  Measured on Linux: writing to /dev/full returned TRUE with exit 0. It now
  raises "could not write file". New tier in tests/run_silent_traps.sh, PROVEN
  RED on the old binary; it asserts the REASON ("No space left on device"), so
  where the binary cannot reach a real /dev/full it says SKIP instead of passing
  on an open failure -- which is what it first did under MSYS2.
- **Non-ASCII file names and arguments were mangled.** "greek_pi_π.txt" was
  created as "greek_pi_Ï€.txt". Fixed for every narrow-string call at once by
  the activeCodePage=UTF-8 manifest (src/gbasic.manifest, Windows 10 1903+).
  process_run.bas's code-page tier PROVEN RED without it (café -> caf�).
  An XML comment with two hyphens in it made the manifest invalid and the
  binary refused to START; the manifest says so now.
- **atomic_replace failed on every real call**: Windows' rename refuses an
  existing target. gb_rename_replace uses MoveFileExW(REPLACE_EXISTING),
  keeping EXDEV for a cross-volume move. nap_fs_test passes; persist too.
- **secure_token / random_bytes failed**: no /dev/urandom. gb_secure_random
  uses BCryptGenRandom.
- **real_path answered `C:\...`**, so file_name(real_path(p)) returned the whole
  path. It answers `C:/...` now; Windows accepts `/` everywhere.
- **make_dir with parents failed on every absolute path**: the walk began with
  mkdir("C:"). It now starts after the root (drive or UNC) and accepts `\`.
- **NaN printed differently**: glibc "-nan", UCRT "nan". The formatter spells
  non-finite numbers itself, in glibc's words, so no Linux output moved.
- **A deep JSON document CRASHED the interpreter** (STATUS_STACK_OVERFLOW):
  Windows' 1 MB main stack is exhausted before the parser's 10,000-level cap
  can refuse it. The binary now reserves 8 MB, the Linux default.
- **TRE has no REG_STARTEND**, so Windows runs regex's FALLBACK path -- the
  one a musl build once got wrong. run_regex's fallback tier passes, and its
  flag matrix passes against TRE.

**Not mine to fix here, flagged instead:** tests/run_core.sh prints
"FAIL sleep(0) returns 0" ON LINUX and still exits 0 -- a stale assertion
(sleep now answers `nothing` by design) behind a gate that does not fail.

## 12. process.start and the live-child verbs (2026-10-02)

`process.start`, `poll`, `read`, `wait`, `stop`, `write`, `close_stdin` and
`release` work on Windows. **tests/windows/process_start.bas: 37 checks, 0
mismatches** on Windows; it is cross-platform like process_run.bas, with
gBASIC itself as the child.

**How:** process.run and process.start share ONE launch (`win_launch` in
src/platform_win32.c: quoting, environment, handle list, job), so they cannot
disagree. The child's pipes are handed back as C-runtime fds, so eval.c's
read/write/close on them are unchanged; four things got Windows bodies:

| POSIX | Windows |
|---|---|
| non-blocking read | `PeekNamedPipe`, then read only what is there |
| `waitpid(WNOHANG)` | `WaitForSingleObject(process, 0)` |
| `poll` over the pipes | a 20 ms pump tick (anonymous pipes cannot be polled) |
| SIGTERM / SIGKILL to the group | `CTRL_BREAK` to the child's own process group / `TerminateJobObject` |

A child this interpreter ENDS reports `exit_code` -1 and `success` false, the
Windows form of "killed by a signal" (`signal` is always 0: there are none).
`listen_fds` is refused by name on Windows.

**PROVEN RED, and the first attempt was not:** with the forced stop disabled,
every stop tier STAYED GREEN -- a gBASIC child dies on the polite CTRL_BREAK,
so `force_after` was never needed. No gBASIC program can refuse the polite
stop, so a Windows-only tier uses `ping`, which answers Ctrl+Break by printing
its statistics and carrying on: it asserts the polite stop does NOT kill it
and `force_after` then does, promptly. With force disabled that tier fails
("and promptly": the stop waited out all 30 pings). On POSIX the same property
is run_process.sh's SIGTERM-ignoring child.

**A released child dies with the interpreter**: after the suite (which
releases a running `sleep 30` child), no gbasic.exe remains -- the job is kept
and KILL_ON_JOB_CLOSE ends it at exit. Measured by process count, not yet a
committed tier.

**`--line-buffered` now works on Windows**, where setvbuf's `_IOLBF` is FULL
buffering: process_start.bas measured a child's first line staying in its
buffer until exit. On Windows the flag makes stdout UNBUFFERED (at least as
prompt; more writes, paid only when asked for). run_stream's mid-run,
partial-line, 20 000-line volume, JSON and opt-in tiers pass on Windows.
run_equality now passes completely (it compares two child handles).

## 13. process.which (2026-10-02)

`process.which(name)` works on Windows, and the whole `process.*` family is now
available there (bar `listen_fds`). Its contract is POSIX's -- "the path
execvp would run" -- whose point is that asking first never disagrees with
running. So the Windows answer is the path **CreateProcess** would run, by
CreateProcess's own documented search (the program's directory, the current
directory, System32, the 16-bit System directory, the Windows directory, then
each `;`-separated PATH entry, quotes stripped), appending ".exe" only when the
name has no extension.

**Deliberately NOT PATHEXT.** It is the tempting choice and the wrong one:
CreateProcess ignores PATHEXT, so a `which` that found `tool.bat` through it
would answer "installed" for a command process.run then cannot launch. A `.bat`
or `.cmd` is reached by naming it, or through `cmd /c`.

**The oracle, in tests/windows/process_run.bas and true on either platform
whatever is installed:** for each probe (cmd, ping, sh, ls, hostname, whoami,
and a name that exists nowhere), `which` finds it EXACTLY WHEN process.run can
launch it -- with a control that at least one probe was found, since an
always-unknown `which` satisfies the agreement on a machine where every probe
fails. PROVEN RED: with the ".exe" rule removed, four probes disagree and the
control fires. 46/46 on Windows.

## 14. Named time zones (2026-10-02)

`now(zone)`, `to_zone`, `from_zone`, `zone_offset` and `zone_resolve` work on
Windows with IANA names, through the ICU that ships with Windows 10 1903 and
later (System32\icu.dll: the full IANA database, kept current by Windows
Update; the same 1903 floor the UTF-8 manifest sets). It is LOADED, not linked,
so a Windows without it still runs gBASIC and only refuses zones -- with a
sentence saying the zone DATABASE is missing, not that the name is misspelled.

**One question, asked of ICU: a zone's offset at an instant.** Instant-to-civil
is the instant plus that offset. Civil-to-instant takes the offsets a day
before and a day after and keeps each candidate whose own offset matches: two
survivors are the repeated fall-back hour, none is the spring-forward gap. The
answers are POSIX's by construction -- ambiguous takes the earlier instant; in
the gap the instant read with the pre-transition offset (02:30 EST, shown as
03:30 EDT). ICU's ucal_open does not fail on an unknown name -- it opens
"Etc/Unknown", which is GMT, glibc's silent fallback again -- so known-ness is
asked separately (ucal_getCanonicalTimeZoneID's is-system flag).

**Measured on Windows:** examples/zone_test.bas (21 checks: EDT/EST, Berlin,
Kolkata's half hour, round trips, the gap, the ambiguous hour) and
datetime_zone_test.bas pass; the datetime cookbook passes 36/36; run_core's
now("Asia/Tokyo") tier passes. PROVEN RED: with the gap choosing the earlier
candidate, "gap shifts FORWARD" fails (01:30 where 03:30 is right).
run_examples' whole list is now **183 of 235** on Windows; what remains is 11
actor examples (Tier 2, each says so) and 3 that fail on Linux-in-WSL too.
(§11 said 12 actor examples; the count is 11.)

Linux keeps its TZ/zoneinfo path; only the two TZ-dance call sites moved into
a helper (`zone_localtime`), unchanged in behaviour.

## 15. Milestone 2: ODBC on Windows (2026-10-03)

**ODBC is built in on Windows by default.** Its driver manager, odbc32.dll,
ships WITH Windows, so linking it costs the download nothing and needs nothing
installed; the drivers are the operator's, as on Linux. gbasic.exe still
imports only Windows' own DLLs (ODBC32 added).

**Run against a real SQL Server** (the local default instance, Windows
authentication, in tempdb) through the native binary, with the tree's own
suites and `GBASIC_ODBC_CONNECTION` / `GBASIC_ESTATE_CONNECTION` /
`GBASIC_ODBC_DRIVER` pointing at it:
- **run_odbc.sh: 39 checks, 0 failed** -- odbc_test's 57 fixture checks
  (BIGINT past 2^53 exact, DECIMAL to the last digit, money through a bound
  parameter, the injection tier, NULL as `nothing`, commit/rollback), the
  13-check refusal fixture, the pinned negatives, the 23-check catalog.
- **run_discovery.sh**: its live tier, 35 checks against the connection.
- **run_estate.sh**: the live tier materialised the estate in tempdb and traced
  it, "13 checks against a real sqlserver".

**NON-ASCII TEXT, ASSERTED BY THE SERVER** (new tests/windows/odbc_unicode.bas,
14 checks; SKIPs without a SQL Server connection). The module uses ODBC's ANSI
entry points, so on Windows text crosses the process code page -- UTF-8 only
because of the manifest. **MEASURED WITHOUT IT: every round trip still read
back EQUAL** while SQL Server stored mojibake ("日本語" as 9 characters, ☃ as
3): the reader undid the writer's mangling, the same silent class FreeTDS
produced on Linux. So the suite asks the server (LEN, UNICODE), not itself.
PROVEN RED: 8 server-side mismatches without the manifest, while the three
read-back checks stayed green -- the reason they cannot be the oracle. 14/14
with it, bound parameters and SQL-text literals alike. The plan's open
question about the ANSI entry points is answered: the manifest settles them.

**One message improved:** Windows' driver manager answers an unknown `Driver=`
with "Data source name not found and no default driver specified" (IM002),
naming nothing, where unixODBC names the driver. odbc.connect now says "no
ODBC driver named 'X' is installed (odbc.drivers() lists those that are)" ahead
of the driver manager's own text -- run_odbc's "refused by name" tier.

**Access, as measured in §9:** a 64-bit gbasic.exe reaches Access/Excel only
with Microsoft's Access Database Engine installed (Windows' own Access driver
is 32-bit). Not tested here.

**Linux, with ODBC compiled in** (WSL Ubuntu with unixODBC and the SQLite ODBC
driver, before = c0e6a1b, after = a4f4f6d): run_odbc.sh 44/44, the ODBC
cookbook 24/24, discovery, estate and the negatives -- all five logs IDENTICAL
before and after. As expected, unixODBC reports an absent driver as 01000 and
already names it, so the new IM002 message never fires there.

## 16. Milestone 3: xml and xlsx on Windows (2026-10-03)

**zlib and libxml2 2.15.4 are built in, STATICALLY**: gbasic.exe (4.7 MB) still
imports only Windows' own DLLs. `LIBXML_STATIC` is required, or libxml2's
headers declare every function dllimport. This is the plan's §4 argument made
real: the Linux tarballs omit xlsx because libxml2's soname varies across
distributions, a problem a static Windows build does not have. *(The
measurement stands; the INFERENCE drawn from it in the plan does not, and §4 is
corrected 2026-10-11 — a static LINUX build does not have that problem either,
measured at `DT_NEEDED` of `libc`/`libm` and ~700 KB. See
`docs/dependency_linking_design.md`.)*

**Measured on Windows:** all 10 xlsx and 8 xml examples pass (run_examples'
list: 203 of 235); run_xlsx passes EVERY tier but one -- the reader discards
nothing (all 11 container entries retained, the unmodelled part byte-identical),
saves are byte-deterministic and validate under an independent `unzip -t`, the
evaluator agrees with every cached value including the LibreOffice-computed
post-2001, text/math and cross-sheet sets, dependency-ordered recalc within and
across sheets, the six in-test fixtures (defined names, intersection, coercion,
residue, arrays, external names), the 40k-row ceiling, every refusal. Also
passing: the xlsx cookbook (30), grid, consolidate, compress (30), finio with
its amount_kind tier now running, the finio cookbook and tutorial, every finio
adapter's main fixture (camt 92, pain.001 37, BAI2 38, NACHA 141, OFX 55), chart's
XML structure tier, ari.

**Two Windows defects running it found, both fixed:**
- **Every date before 1970 failed on Windows.** gmtime_s, localtime_s,
  _mkgmtime and mktime all refuse a negative instant there, so epoch() of a 1950
  datetime RAISED and a pinned 1900 clock read as zero. gb_gmtime/gb_timegm are
  now calendar arithmetic (Hinnant's days-from-civil, exact for every year), and
  gb_localtime/new gb_mktime add the local zone's offset from Windows' ICU --
  which also carries HISTORICAL rules: New York's 1950 daylight time comes out as
  on Linux. A pre-1970 probe (epoch local and UTC, to_zone, from_zone,
  zone_offset, 1969 + 1 second, a 1900 date) now prints the same as Linux line
  for line.
- **TZ=Area/City was silently misread.** Windows' C runtime takes only POSIX
  TZ syntax; an IANA name gave the system's own time with no complaint. Local
  time now honours a TZ that names a zone ICU knows, as Linux does (measured:
  TZ=Australia/Sydney gives UTC+10, TZ=Asia/Tokyo UTC+9). An unknown TZ is
  ignored in favour of the system zone. Ambiguous and skipped local times resolve
  as zone_resolve does.

**Harness facts, not gBASIC defects, all measured:**
- MSYS2 REMOVES `TZ` when it launches a native program, so run_xlsx's Sydney
  tier and run_nap_fs's mtime tier (both set TZ) cannot pass under MSYS2 bash;
  natively the same TZ is honoured. **CORRECTED in §17, both halves:** MSYS2
  removes only a TZ the C runtime cannot parse (`Australia/Sydney` is removed,
  `UTC` arrives), and run_nap_fs was a REAL defect -- file times shifted by TZ.
- A suite that writes a `/tmp/...` path INTO a program fails because a native
  binary cannot resolve it. Running the suites with `TMPDIR` in `C:/...` form
  (which bash and the binary both understand) cures it.
- The finio generators and reference scripts are Python writing in text mode,
  which on Windows emits CRLF: "fixtures drifted" and BAI2's "disagreement" over
  identical text are that.
- `chmod 000` has no effect on Windows (NACHA's unreadable tier, run_core's
  permission tier), and Windows reports a path through a file as "No such file",
  not "Not a directory". (The second is now gBASIC's to answer, and it does --
  §17.)

**Still open, in order:** the suites a partial sweep found failing on a build
refusal (agent, ari_advisor, doc_examples, event_study) and a full sweep for the
rest; M4 (sqlite); M5 (libcurl).

## 17. The full suite sweep (2026-10-03)

**Every `tests/run_*.sh` against gbasic.exe under MSYS2.** The first
sweep: 99 of 158 exited 0. After this round: 157 of 159 (the 159th is the new
run_windows_suite.sh), then 159 of 159 once the two below were dealt with. What remains red is listed at the end,
each with its reason.

**Four Windows defects the sweep found, all fixed:**
- **A program whose only event source is a timer died on its first iteration**
  with "webserver poll failed": WSAPoll refuses an EMPTY set (poll() waits out
  the timeout) and reports through WSAGetLastError, never errno. poll() is a
  wrapper now (include/posix_compat.h). run_timer: 8 failures -> 0.
- **An extracted install resolved NO library.** gb_exe_path answered with
  backslashes, so the stdlib-beside-the-binary rule found no separator to walk
  back from -- the one thing an installer must not get wrong. Forward slashes
  now, as gb_realpath. run_relocatable passes every tier but the actor one.
- **file_mtime was shifted by TZ.** The C runtime COMPUTES st_mtime, through the
  system zone and back through TZ, so TZ=UTC on a UTC-5 machine read a file
  stamped 2020-01-01T00:00Z as 1577818800 -- five hours early -- while gBASIC's
  own local time honoured TZ. New gb_file_mtime reads the UTC FILETIME from a
  handle. Measured: epoch 1577836800 under TZ unset, UTC and Asia/Tokyo.
- **The session cache, and the history file, were written with CRLF** (open()
  defaults to text mode on Windows). GB_O_BINARY at both opens; run_repl's
  cache tier went red on it and green after.

**And one message made right:** a write or read through a path whose parent is
a plain FILE said "No such file or directory" -- Windows reports both as path
not found -- where DOGFOOD 35's whole point is that the two need different
fixes. An ENOENT whose nearest existing ancestor is not a directory is now
reported as "Not a directory" (path_open_errno; unchanged on POSIX).

**One build defect:** eval.o, main.o, repl.o, actor.o and lineedit.o did not
depend on include/platform.h (nor eval.o on posix_compat.h), so editing either
header REBUILT NOTHING -- found when the poll fix produced an identical binary.
It affects Linux equally.

**Gates that could not tell "absent" from "broken" -- the bulk of the sweep.**
tests/build_has.sh now answers, by asking the binary, for: gi; the libcrypto
builtins; and three PLATFORM capabilities -- `actors`, `listen` (a probe that
never binds) and `signals`/`lineedit` (absent on Windows). About forty suites
gate on it, whole-suite where the subject is the capability and per tier where
other tiers still run; every skip names what is missing and why. Two of the
pre-existing inline probes (run_http, run_smtp) could NEVER skip, for reasons
that have nothing to do with Windows: `./gbasic probe | grep -q` under pipefail
takes gbasic's exit 1, and a probe written to a fixed /tmp path is unreadable
by a native binary.

**MEASURED ON LINUX, AND THIS IS THE STRONGER RESULT:** the WSL tree is a LEAN
build (no libcurl, libcrypto, sqlite, pg, GI), and before this round 19 suites
FAILED there for exactly the reasons Windows did -- run_examples stopped at
gui_fields, run_negative, run_library_depth, run_native_workbench, every
llm-loading suite. After it, all 19 pass or skip by name, and no suite moved
the other way (57 suites compared base against new; pass counts identical
wherever base was green, run_repl's 137 included).

**Harness defects fixed on both platforms** (each was green only on a machine
with gBASIC INSTALLED, or only by accident):
- run_library_depth built GBASIC_PATH as `$PWD/../../../stdlib` with PWD already
  inside mktemp -- `/stdlib`, which exists nowhere; run_examples' gui_fields and
  run_negative's server-block control loaded stdlib libraries with no
  GBASIC_PATH at all.
- run_web_routes' coverage floor now falls by the MEASURED size of a tier
  skipped by name (2 and 11), and by nothing else.
- run_process_lifetime passed for the WRONG REASON under MSYS2: its `kill -9`
  ends a native process's descendants itself, so the tiers stayed green against
  a build with the Job Object's kill-on-close REMOVED. It kills with a bare
  TerminateProcess now; that perturbation goes red, the real build green.
- tests/windows/*.bas were the Windows gate and NOTHING RAN THEM.
  tests/run_windows_suite.sh discovers them by glob, on every platform; with the
  local SQL Server it passes odbc_unicode (14), process_run (46),
  process_start (37) and smoke (20).
- run_process's fixtures are POSIX by design (#! helpers, /tmp, `which sh`);
  where the binary cannot exec a #! script they are skipped BY NAME and
  run_windows_suite covers process.* instead. Its env tier measured MSYS2's sh
  (which re-creates HOME), not gBASIC: a native child proves the unset works,
  and the fixture now unsets a variable the runner exports, with a control.
- run_repl drove live sessions through a FIFO, and a native program reads
  NOTHING from an MSYS2 FIFO; it uses a coprocess (a pipe) now. The cache tiers
  -- a killed session leaves its program, `recover` restores it as entries --
  pass on Windows as a result, and on Linux with the same 137 checks.
- Python's text mode (CRLF) in four fixture generators, run_doc_examples'
  manifest and the BAI2 oracle; `grep $'\r'` under MSYS2 (which strips CR).

**Corrected harness facts (§16 was wrong on both):** MSYS2 removes a TZ only
when the C runtime cannot parse it -- TZ=UTC reaches the binary,
TZ=Australia/Sydney does not (tests/tz_seen.bas lets a suite ask). And /proc
under MSYS2 is Cygwin's emulation, which cannot see a native process, so
gb_have_proc answers no there.

**UNVERIFIED on Windows, and said so rather than claimed:**
- Ctrl-C at a Windows prompt interrupting a runaway loop: the tier sends POSIX
  signals down a FIFO, neither of which reaches a native console program.
- web.static containment against Windows symlinks and junctions: native
  symlinks need Developer Mode, and MSYS2's `ln -s` makes a copy, so the tier
  has no premise here (moot until the listener exists).
- The line editor does not exist on Windows (raw_on declines; the prompt reads
  plain lines) -- a known gap, its tiers skipped by name.

**Still red under MSYS2:** nothing. The re-sweep left two, and neither is
a Windows defect: run_docs_gate counted 159 suites against the 158 README.md
and site.bas stated (this round added one; updated), and run_stridx's ASCII
forward-scan shape case measured 15x across a 4x step ONCE -- re-run three
times it measured 1.97x, 2.26x and 2.11x against its 8x gate, so that was a
timing outlier on a busy machine, recorded here rather than called green.

**Still open, in order:** M4 (sqlite); M5 (libcurl, which brings webclient,
http, smtp and every llm-loading suite back); actors (a length-prefixed stream
channel -- §6); the listener; the Windows line editor.
## 18. Milestone 4: sqlite on Windows (2026-10-03)

**sqlite 3.53.4 is built in, STATICALLY** (`-lsqlite3 -lz`; its header declares
no dllimport, so no _STATIC define the way libxml2 needs one). gbasic.exe is
6.4 MB and still imports only Windows' own DLLs (objdump: the UCRT api-ms-win-
crt set, KERNEL32, ADVAPI32, bcrypt, ODBC32, WS2_32). The library was already in
MSYS2 as a Python dependency; nothing was installed.

**Measured on Windows, all exit 0:** run_sqlite (every tier, the integration
fixture and its ten pinned refusals, the statement-note tier), run_dbframe (the
whole xlsx -> grid -> consolidate -> sqlite pipeline, the injection tier),
run_compile (the formula compiler's interpreter/SQL/frame three-way oracle),
run_string_nul (its sqlite door now runs: an interior NUL survives both ways,
asked of the database), run_accounting, the xlsx cookbook (36, recipes 11-12 no
longer skipped), run_doc_examples (its sqlite block now runs), run_negative,
run_capabilities, run_platform. run_examples: 219 passed, up from 216, with no
sqlite skip left -- and the WebClient skips rose 7 -> 13, because the edgar and
screener examples now get past sqlite to their next dependency, which is M5.

The skips run_discovery and run_odbc_cookbook still report are the SQLite ODBC
DRIVER (a separate installable those M2 tiers use), not this module.

Linux is untouched by construction: the change is inside the Makefile's
Windows-only block. Ratchet still 0.

**Next:** M5 (libcurl -- webclient, http, smtp and everything that loads
`llm`), then actors, the listener, and the Windows line editor.
## 19. No LGPL code in gbasic.exe (2026-10-03)

**Found while scoping M5, and true since M3:** the static gbasic.exe contained
two LGPL-2.1+ libraries -- libiconv (pulled in by libxml2's encoding.o and by
libintl) and gettext's libintl (92 symbols, pulled in by TRE's regerror.o for
translated regex messages). LGPL permits static linking only if every release
lets users relink against a modified library, an obligation an installer would
carry forever. **Removed (Matthew's ruling).** Everything else linked is
permissive: OpenSSL is not linked (it is since §21, Apache-2.0), libxml2 MIT, sqlite public domain, zlib,
TRE BSD-2, libsystre BSD-2.

`nm -u` says exactly what was used: libxml2 takes libiconv_open, libiconv and
libiconv_close; TRE takes libintl_gettext. src/platform_win32.c now supplies
those four -- gettext returns its argument (what TRE got with no catalogue
anyway), and iconv converts one character at a time over the Windows code
pages, honouring the contract: a partial character is EINVAL, no room E2BIG,
invalid or unmappable EILSEQ, and an encoding that is stateful or has
four-byte characters is refused at open. MSYS2 no longer packages win-iconv,
so this is gBASIC's own code, not a substitute library.

**tests/windows/xml_encodings.bas** (run by run_windows_suite on every
platform) checks Shift_JIS, windows-1252, KOI8-R, GBK, Big5 and EUC-KR against
codepoints taken from the encoding STANDARDS, not from either implementation:
14 of 14 on Linux (glibc iconv), on the old Windows binary (libiconv) and on the
new one. Two perturbations go red -- iconv refusing everything, and a partial
character swallowed instead of handed back -- and the second needed the tier
rebuilt first: MEASURED, xml.parse converts an in-memory document in ONE call,
so a long document through it never splits a character and the swallowing
converter passed. The tier streams a ~200 KB file through xml.reader instead.

After: the link line has no -liconv or -lintl, nm finds none of either
library's internals, and run_regex, run_xlsx, the camt and pain.001 adapters,
the xlsx cookbook, grid, chart, run_examples and run_negative all exit 0.
## 20. Milestone 5: libcurl on Windows, over Schannel (2026-10-03)

**libcurl 8.22.0, built by tools/build-curl-windows.sh**: pinned version and
SHA-256 (cross-checked against MSYS2's own recipe for the same release, which
records the identical hash), configure-only (the release tarball ships its
configure, so no autotools), static, TLS = **Schannel**. Protocols HTTP(S) and
SMTP(S) -- plus WS/WSS, which curl enables by default at no dependency cost;
`file:` is off. Dependencies: zlib and Windows' own libraries -- no OpenSSL, no
LGPL. The Makefile switches libcurl on exactly when
~/gbasic-deps/curl-schannel/lib/libcurl.a exists, so a machine that has not run
the script still builds, with webclient/http/smtp refusing cleanly.

gbasic.exe: 6.0 MB, importing only Windows DLLs (adds CRYPT32, IPHLPAPI,
Secur32). Smaller than at M4 because §19 removed the LGPL libraries.

**TLS TRUST IS THE WINDOWS STORE, measured:** a real https:// fetch returns 200
with the chain verified; a certificate for the WRONG NAME is refused
(SEC_E_WRONG_PRINCIPAL) and a SELF-SIGNED one is refused (SEC_E_UNTRUSTED_ROOT).
Nothing in gBASIC sets a CA path (only ldap has the option, and ldap is off),
so Schannel's default trust is what applies.

**Measured on Windows, all exit 0:** run_webclient; run_http (SEMANTICS 31,
CONCURRENCY 1824ms sequential vs 639ms concurrent, DELIVERY, NO_WATCH, IGNORED,
RAISE/http, WARN); run_smtp (11: wire framing and dot-stuffing, auth, reject,
TLS and STARTTLS with verification ON by default, and a STARTTLS downgrade
refused); run_mcp (17 over the stdio transport -- what a desktop MCP client
uses); run_agent (45), run_llm_transcript, run_market (44 fixture assertions),
run_event_study, run_json_strict, run_nlq (112), run_tools, run_ari_advisor,
run_libcurl_floor, run_doc_examples, run_examples, run_negative.
Still skipped by name: the tiers that need a LISTENER (http's RAISE/server and
DEFERRED, mcp's HTTP transport, steward) -- that is the listener milestone.

**Harness defects fixed, several not Windows-specific:**
- A native Windows python ends its output `\r\n`: run_http's fixture-server
  port became "12345\r" and every URL built from it was malformed.
- tests/mcp/client.py used select() on a pipe (Windows accepts only sockets:
  WinError 10093) and text mode (a blank line arrived as "\r"); it uses a reader
  thread and bytes now, unchanged in meaning.
- run_mcp passed MCP_URL="" when no server was up, and the fixture's
  is_string() is true for an empty string -- so on ANY machine without a server
  it connected to an empty URL. Set only when there is one.
- run_http's and run_ari_advisor's valgrind tiers never asked vg_available, so
  they FAILED on any machine without valgrind; hidden until now because both
  suites skipped whole on builds without libcurl.
- run_smtp's certificate step: MSYS2 rewrote `-subj /CN=...` into a path for the
  native openssl (MSYS2_ARG_CONV_EXCL on that one call).

**NOT VERIFIED ON LINUX:** the WSL tree is a lean build without libcurl, so the
suites changed here skip there whole -- in particular tests/mcp/client.py's
rewrite has run on Windows only.

## 21. Crypto builtins and password hashing (2026-10-03)

**The choice, measured first (Matthew's ruling: static libcrypto).** The two
options were OpenSSL's libcrypto, linked statically, and Windows' own CNG
(bcrypt.dll):

- **libcrypto** was measured with a trial build, using MSYS2's
  `openssl 3.6.5` archive (nothing downloaded). It linked first time, and every
  run_crypto case plus run_otp passed. The cost is SIZE: stripped, gbasic.exe
  goes from 4.5 MB to 9.3 MB, because OpenSSL 3 pulls in its provider layer for
  the thirteen builtins we use.
- **CNG** was not built. Per Microsoft's documented algorithm list it has
  SHA-1/256/512, MD5, HMAC, AES-GCM and PBKDF2, but no Ed25519 and no scrypt.
  That would mean a second implementation of every builtin plus two vendored
  libraries, all kept in agreement with Linux.

A slimmer, pinned OpenSSL build (like curl's) may recover much of the 5 MB.
That has not been measured. libssl stays off: it serves only the webserver's
TLS, which needs the listener.

**password_hash / password_verify: vendored yescrypt (Matthew's ruling).**
Linux uses libxcrypt, which is LGPL and therefore excluded by §19. OpenSSL has
no yescrypt. Openwall's yescrypt 1.1.0 is vendored unmodified in
third_party/yescrypt (BSD-2; provenance and SHA-256 in its README). Every
vendored file is byte-identical between openwall.com and the GitHub tag. It is
built only where libxcrypt is absent (`HAVE_YESCRYPT`). ~~so Linux is
unchanged.~~ **Struck 2026-10-11: both Linux release tiers build it too**, for
an unrelated reason it answers anyway — libxcrypt's soname is `.so.1` on the
Debian family and `.so.2` on the RHEL family, so the downloads had no
`password_hash` at all. A from-source Linux build on a machine with libxcrypt
is still unchanged. This ruling therefore turned out to decide the Linux
downloads as well as Windows, which nobody noticed for eight days.
Both backends sit behind one pair of helpers in src/eval.c, so each call site
has a single path. Its `SHA256_*` symbols are renamed `libcperciva_*` and do not
collide with OpenSSL's in the same static link.

A hash is DATA, so the two backends must agree. The vendored path writes exactly
libxcrypt's default: `$y$j9T$` (N=4096, r=32, p=1) over 16 salt bytes.
**tests/windows/password_interop.bas** (17 checks) carries one hash made by
each backend, and was checked from OUTSIDE gBASIC with perl's crypt() over the
system libxcrypt. Results:

- Windows: 17/17.
- Linux on libxcrypt: 17/17. This is libxcrypt verifying the vendored output.
- Linux built with `make YESCRYPT_VENDORED=1 LIBXCRYPT_AVAILABLE=0`: 17/17, with
  no libcrypt linked.

Three perturbations go red: a different cost, the `$6$` refusal removed, and the
NUL refusal removed.

Two decisions:

- The vendored backend cannot read `$6$`/`$2b$` hashes. For a WELL-FORMED hash
  of another scheme it RAISES, naming the scheme. Answering false would tell the
  caller the password was wrong and lock a real user out with nothing said.
  Anything that is not a crypt hash at all (an empty column, garbage) still
  answers false, as libxcrypt does.
- **Found and fixed on BOTH platforms:** crypt(3) takes a C string, so a
  password containing NUL was hashed only up to the NUL. "a\0xyz" hashed as "a"
  and then verified for "a\0anything". Both functions now refuse such a password
  (the PLAT-NUL rule for a door that cannot hold the byte).

gbasic.exe is now 11.9 MB unstripped and still imports only Windows DLLs.

**The full sweep (tests/run_all.sh, Windows), 159 suites:**

- First pass: 118 passed, 11 failed, 28 skipped whole (each by name), 2 manual.
- 9 of the 11 failures were the RUN, not the code. The sweep was started without
  `TMPDIR` set to a Windows path (§17's sweep set it), so gbasic.exe was handed
  `/tmp/...` paths it cannot resolve. Rerun with it, all 9 exit 0.
- The other two were real, both harness, and both caused by this change:
  - run_docs_gate requires every `HAVE_*` the Makefile probes to appear in the
    README's dependency table. HAVE_YESCRYPT is vendored, so the libxcrypt row
    now names it.
  - run_regex's fallback tier rebuilds a copy of the tree, and the copy left out
    third_party/, which the Windows build now compiles.
- Final: 129 pass, 28 skip by name, 2 manual. run_docs_gate, run_regex and
  run_windows_suite also exit 0 on Linux with this change applied.

**NOT VERIFIED ON LINUX:** the libcrypto change itself. The WSL tree has no
OpenSSL development files, so run_crypto and run_otp skip there, as before.
The change touches only the Makefile's Windows block.

## 22. Actors on Windows (2026-10-03)

`spawn`, `send`, `receive`, `self()`, monitors, handle passing and
`watch(inbox.messages)` now work on Windows. §6 refused them because the
transport's three properties come from one Linux socket type. Each is rebuilt
in src/actor.c rather than approximated:

| Property | Linux | Windows |
|---|---|---|
| one send is one whole message | SOCK_SEQPACKET | `[u32 length][u32 handle count]` prefix, reassembled per connection |
| senders never interleave | the kernel queues datagrams | the inbox is an AF_UNIX LISTENER and each sending PROCESS has its own connection, so no connection has two writers |
| a handle can travel in a message | the descriptor, via SCM_RIGHTS | the inbox's PATH, attached to the frame; the receiver connects itself |

There is no DuplicateHandle, because a path needs nothing duplicated. All the
handles one process holds to one inbox share one connection, which keeps what
one process sends to one actor in sending order, as on Linux. An inbox lives in
the user's own temporary directory (`gbasic-actor-<pid>-<n>-<random>.sock`),
which other users cannot open, and is deleted when it closes.

**Measured before writing it** (a C probe against Windows 11 26200):

- a client may connect before the listener accepts;
- a non-blocking send was accepted WHOLE or refused with nothing written, up to
  8 MiB. A partial send is still handled by finishing the frame, because
  nothing documents that property;
- an actor that EXITS or IS KILLED shows POLLHUP on every connection to it,
  which is the monitor signal;
- a send to a closed peer REPORTS SUCCESS once, so a send checks for the
  hang-up first;
- the socket FILE outlives its process, so the parent deletes a killed child's.

**What differs, and is reported rather than hidden:**

- The largest message is a fixed 4 MiB (Linux: about 104 KiB, derived from
  SO_SNDBUF). Both exceed the 64 KiB floor the reference promises.
- A monitor's death reason cannot tell `killed` from `error`. A Windows process
  has an exit code and nothing records whether it was terminated, so both are
  `error`. `normal` is exact.
- A child is a process handle in a Job Object with KILL_ON_JOB_CLOSE, in its own
  process group (CREATE_NEW_PROCESS_GROUP, as Linux uses setpgid). Teardown
  ends each child's job, the form of Linux's SIGTERM to the actor group.

**tests/windows/actor_transport.bas** (12 checks on Windows, 11 on Linux) attacks what
was rebuilt rather than the features the examples already cover:

- four senders at once, with self-describing payloads of 2–24 KB, so a split,
  spliced or reordered frame cannot pass;
- a handle passed at RUNTIME to an actor that never saw its target;
- 1 MiB carried whole (Windows) or refused by size (Linux);
- 16 MiB refused on both;
- a send to an actor that has gone must raise.

Three perturbations of src/actor.c were run, and two went red. "Frames
delivered newest first" passed, and that is the transport rather than a blind
test: the inbox reads a new frame only when its queue is empty, so it never
holds two to reorder. The SENDING-ORDER check has NOT been proven red by a
clean perturbation; the one attempted also broke spawn's startup. Order holds
by construction, because each sender writes one stream.

- No hang-up check before a send: red ("a send to it raises").
- A received handle bound to the wrong inbox: red (6 checks).

**Found by the actor tiers, which had always skipped on Windows:**

- **A real bug:** `load lib from "C:/…"` was treated as RELATIVE and joined
  onto the loading file's directory (`C:/x/C:/Users/…`). Absolute means a
  drive path or a rooted path on Windows now (`path_is_absolute`, src/eval.c).
- **Three harness gaps:**
  - run_alias wrote MSYS2's `/c/…` `$PWD` into a program (now `cygpath -m`).
  - run_repl's "no cache can be written" used `/proc/…`, which MSYS2 rewrites
    to a directory Windows will create (now a directory under a regular file).
  - run_inbox's warn tier needs a LISTENER (now skipped by name without one).

**Results.**

- Windows, tests/run_all.sh: **130 passed, 0 failed, 27 skipped by name, 2
  manual.** §21 was 129/28. Every actor tier that had skipped now runs. What
  is left skips for the listener (next), for modules not built here
  (postgres, ldap, gi), or for no valgrind.
- run_examples runs all 11 actor examples (245 pass).
- Linux (WSL), 14 suites on HEAD and on HEAD+patch: all exit 0, and compiler
  warnings are identical (20 and 20). run_inbox's valgrind tier is clean on
  the patched tree.

On Linux, run_repl failed on UNPATCHED HEAD in one run, because files it had
just made in WSL's `/tmp` disappeared mid-run. With a private TMPDIR both trees
pass 147/147. That is recorded as the machine, not the code.

**Not verified:**

- A Windows actor that is KILLED by something outside gBASIC. Its exit code is
  `error`, by design, and that path was not exercised.
- A temporary directory long enough to overflow AF_UNIX's 108 bytes. The
  refusal names ENAMETOOLONG, but no such directory was tried.

## 23. The installer: an MSIX prototype (2026-10-04)

**Why MSIX (Matthew's choice).** One package reaches all three channels:

- the **Microsoft Store**, which signs and hosts it (individual registration is
  now free);
- **winget**;
- the **gBASIC website**.

The last two need it signed by a certificate machines already trust: Azure
Trusted Signing or a purchased certificate. That is not decided yet.

**What exists.**

- `tools/build-msix.sh` stages `make install`'s layout (bin\gbasic.exe beside
  share\gbasic\stdlib), plus LICENSE, NOTICE, LICENSING.md and each
  third_party licence.
- `packaging/msix/make-assets.ps1` draws placeholder logos at build time.
- `packaging/msix/AppxManifest.xml.in` is filled in, and the result is packed
  with the Windows SDK 10.0.26100 `makeappx` and signed with `signtool`.
- **The manifest is a console program:**
  - `desktop4:Subsystem="console"`, so it runs in the typing terminal;
  - a `uap5` execution alias, so `gbasic` works anywhere with no PATH edit;
  - `AppListEntry="none"`, so it stays off the Start menu;
  - `runFullTrust`, because gbasic reads the user's files and starts
    processes.
- **The package:** 4.6 MB, version 0.4.0.0, minimum Windows 10 1903 (the floor
  §14 already set).
- **The test certificate:** without a real certificate the build signs with a
  SELF-SIGNED one, made by `packaging/msix/make-test-cert.ps1` in the user's
  own store. It installs only where someone chose to trust it; Matthew
  imported it into LocalMachine\TrustedPeople. The `.pfx` is under the
  git-ignored `build/`.
- **An MSYS2 trap:** it rewrites makeappx's `/o /d /p` switches as if they were
  paths, so the script sets `MSYS2_ARG_CONV_EXCL` for the SDK tools.

**Installed and checked through the alias** (`packaging/msix/check-installed.ps1`,
8 checks, all ok):

- the alias resolves into WindowsApps;
- the console works;
- the stdlib is found with no GBASIC_PATH;
- **`spawn` re-execs the binary from WindowsApps** — the risk named before
  building, and it works;
- actor_transport passes inside the package;
- process.run starts `cmd`;
- `spawn` works at the prompt with no HOME;
- a file written lands where the program asked.

**Packaged state is REDIRECTED** (measured): the REPL's session cache, written
to `%LOCALAPPDATA%\gbasic`, lands in
`%LOCALAPPDATA%\Packages\gBASIC.gbasic_<id>\LocalCache\Local\gbasic`. That is
correct and invisible to the program; docs/reference.md now says where it is.

**Found and fixed while doing it:**

- **The prompt had no session cache on Windows at all.** It came from HOME,
  which PowerShell and cmd do not set, so there was no crash recovery and no
  `spawn` at the prompt. Windows now uses `%LOCALAPPDATA%\gbasic`, ahead of
  HOME, so Git Bash and PowerShell share one. History moves beside it.
- **A UTF-8 byte-order mark was a lexer error at 1:1.** Notepad's "UTF-8 with
  BOM", PowerShell 5.1's `Set-Content -Encoding utf8`, and PowerShell piping
  into a native program all write one, so a valid program was refused for a
  byte nobody can see. The lexer skips a leading mark (offsets stay true file
  offsets), and so does the prompt's input, because it reads commands before
  any lexing. `examples/utf8_bom_test.bas` (a file that starts with the mark)
  and two run_repl checks cover it. Both fixes, removed alone, turn their own
  check red.

**Results.**

- Windows run_all: 129 passed, 1 failed, 27 skipped by name, 2 manual.
- The failure was run_arridx's NEGATIVE CONTROL: a quadratic loop that must
  exceed an 8x gate measured 7.5x while a Linux suite ran beside it in WSL.
  Rerun alone it measured 15.1x and 21.6x, and every shape tier passed
  throughout. The sweep was not rerun whole.
- Linux, 14 lexer/prompt suites plus the LSP suite on HEAD and HEAD+patch: all
  exit 0. The only file in the tree that begins with a mark is the new example.

**Not done:**

- real signing;
- Store submission;
- the winget manifest;
- designed artwork;
- an `.appinstaller` file for the website's auto-update;
- the notices file that brings every licence together;
- the `.msix` lacks curl/libxml2/sqlite/zlib/TRE licence texts. They are
  linked statically and their notices must ship. `licenses/` has gBASIC's own
  and yescrypt's only.
## 24. Release signing: Azure Artifact Signing (2026-10-05)

**Matthew's choice, after comparing it with a purchased certificate.** The
Basic plan is $9.99/month for 5,000 signatures. There is no hardware token, and
the identity check is for an individual in the US.

**Set up in the Azure portal by Matthew:**
- signing account `gbasicsigning` (East US, Basic);
- an Individual / Public identity validation, now Completed;
- certificate profile `gbasicrelease` (Public Trust).

The certificate subject, and therefore the MSIX Publisher, is
`CN=Matthew Tedder, O=Matthew Tedder, L=Fayetteville, S=ny, C=US`. The
lowercase `ny` is what the billing address said at validation; changing it
means validating again.

**Tooling, installed with Matthew's approval:**
- the Azure CLI (winget);
- the .NET 8 runtime 8.0.31 (winget), which the plug-in needs;
- Microsoft's signtool plug-in, `Microsoft.ArtifactSigning.Client` 1.0.128.
  `tools/fetch-signing-client.sh` unpacks it into the git-ignored `build/`,
  PINNED by SHA-256.

**`MSIX_SIGN=azure tools/build-msix.sh`:**
- reads `packaging/msix/release-signing.env` (account, profile, Publisher;
  nothing secret);
- writes the plug-in's metadata with every credential source EXCEPT the Azure
  CLI excluded, so a release is signed only as whoever ran `az login`;
- signs `gbasic.exe` and then the package, both timestamped by Microsoft;
- then READS THE SUBJECT BACK from the signed package, and fails unless it
  equals the manifest Publisher and the signature is Valid.

The plug-in finds `az` on PATH; `az` is
`C:\Program Files\Microsoft SDKs\Azure\CLI2\wbin`.

**Measured:**
- Signing takes about 2 s per file.
- The package and the exe are Valid. The chain runs to Microsoft Identity
  Verification Root CA 2020, which Windows trusts by default, so installing
  needs no TrustedPeople import. The timestamp is from Microsoft Public RSA Time
  Stamping Authority.
- Installed: `packaging/msix/check-installed.ps1` passes 8/8 on the signed
  package.
- A manifest Publisher that differs from the certificate is REFUSED by signtool
  itself, which says only "SignerSign() failed ... 0x8007000b". The build now
  names the likely cause.

**Not verified:**
- The signed package was installed on a machine that still trusts the test
  certificate, so this does not by itself prove a clean machine installs it.
  The chain says one will.
- SmartScreen's reaction to a download has not been observed.

## 25. Third-party notices for gbasic.exe (2026-10-06)

The Windows binary links its libraries STATICALLY. So it is a redistribution of
each of them, and each permissive licence asks that its notice travel with it.
Until now the package carried only gBASIC's own LICENSE/NOTICE and yescrypt's
README.

**What is in the binary was MEASURED, not read off the Makefile.** A relink with
`-Wl,--trace` lists every archive the linker took code from:

- curl 8.22.0 (the pinned Schannel build);
- OpenSSL libcrypto 3.6.5;
- libxml2 2.15.4;
- SQLite 3.53.4;
- zlib 1.3.2;
- TRE 0.9.0 with libsystre 1.0.2;
- yescrypt 1.1.0 (vendored, inside libgbasic.a);
- the mingw-w64 crt and winpthreads 14.0.0;
- GCC's libgcc 16.2.0.

Everything else is a Windows system DLL by import library: no notice. It agreed
with the Makefile; there was no surprise.

**`tools/make-notices.sh`** writes `THIRD-PARTY-NOTICES.txt` from that trace.

- Each archive is mapped to its owner: pacman for MSYS2 packages, the pinned
  build for curl, and libgbasic.a's members for yescrypt.
- Every owner must have a line in `packaging/windows/notices.manifest`, which
  says where its licence text lives.
- Versions come from what is installed.
- curl's text comes from its pinned tarball, checked against the pinned
  SHA-256.
- yescrypt has no licence file, so its text is the deduplicated headers of the
  sources the build compiles.

**Results:**

- **Perturbed:** removing zlib's or yescrypt's manifest line FAILS the
  generator, naming the component. A library added to the build without its
  notice is therefore a build error.
- **Packaged:** `tools/build-msix.sh` runs it into `licenses/`, replacing the
  old copy loop. The Azure-signed package carries it (44 KB, 11 components),
  installs, and passes check-installed 8/8.
- **Documented:** LICENSING.md now says what the Windows binary contains and
  where the notices are.

**Not done:** gbasic itself cannot print the notices yet. A packaged app's
install folder is not browsable, so a `--licenses` flag would make them
reachable from the command line.

## 26. VS Code: live errors from gbasic-lsp, shipped in the MSIX (2026-10-06)

**The extension** (`editors/vscode/gbasic`, now 0.2.0) was syntax-only. It now
starts `gbasic-lsp` and shows the server's diagnostics as you type.

- `src/extension.ts` finds the server through the `gbasic.lsp.path` setting,
  then on PATH. An MSIX alias is a zero-byte reparse point that stat() cannot
  follow, so existence is asked with lstat().
- Without a server it still highlights and says so once, with a link to the
  setting.
- The client is Microsoft's `vscode-languageclient` 10.1.2, bundled by esbuild
  into `dist/extension.js`. It needs VS Code 1.91 or later.

**Tooling, installed with Matthew's approval:**
- Node.js LTS 24.19.0 and VS Code (winget);
- the extension's dev dependencies, in its git-ignored `node_modules`, pinned
  by `package-lock.json`.

npm's install-script policy held back the postinstall scripts of esbuild and
@vscode/vsce-sign. Nothing needed them: the build, the test and `vsce package`
all work without.

**The server could not have worked on Windows (fixed in ed684a3):**
- It read and wrote JSON-RPC in TEXT mode, so every `\r\n` header went out as
  `\r\r\n`.
- `gb_stdin_binary()` now joins `gb_stdio_binary()`, and `gbasic-lsp` calls
  both.
- tests/lsp/run_lsp.sh passes on Windows and Linux.

**In the package:**
- `tools/build-msix.sh` builds, strips and Azure-signs `gbasic-lsp.exe` beside
  `gbasic.exe`.
- The manifest gives it a second Application, because an alias belongs to one:
  `gbasic-lsp` is on PATH, but it is not in the Start menu.
- `tools/make-notices.sh` now traces BOTH links, and maps any object under
  `third_party/<name>/` to `<name>`. So the server's cJSON 1.7.18 (MIT) is in
  the notices: 12 components. Removing its manifest line fails the build.

**Measured:**
- **In a real VS Code:** `tests/run_vscode_extension.sh` uses
  @vscode/test-electron's own VS Code with every other extension disabled.
  Opening a file with a syntax error gives a diagnostic from `gbasic` at 1:5,
  and fixing the UNSAVED buffer clears it. Pointing the client at another
  language makes it time out, so the test can fail.
- **Against the INSTALLED package**, with `GBASIC_TEST_INSTALLED=1`, so the
  server is the MSIX alias and not the repo build: same result. That is the
  whole chain a user has: VS Code, extension, PATH, alias, the signed packaged
  server, diagnostics.
- **check-installed.ps1:** 10/10. New: the alias resolves, and the server
  answers a framed initialize/didOpen with the error. The frames are fed from a
  file through cmd. Fed through a .NET pipe from Windows PowerShell 5.1, even
  the repo build saw nothing, while the same server answers over Node's pipes.
  That is PowerShell's plumbing, and it was not chased further.
- **Packaging:** `npm run package` builds `gbasic-0.2.0.vsix`: 11 files,
  116 KB.

**Not done:**
- publishing (step 2 of the plan): it needs Matthew's Marketplace publisher
  and an Azure DevOps token;
- `make install` does not install `gbasic-lsp`;
- the Kate definition still has hand-copied lists;
- the server reports parse errors only.

---

## 27. ASKED, NOT MEASURED: the file-metadata increment (requested 2026-10-16)

Every other section here records what a Windows session RAN. This one is the
other direction — what the Linux session wrote and **cannot** test, written down
before anybody runs it so the answers can be checked against the claims rather
than reconciled afterwards. Matthew offered a Windows session for exactly this.

**Run this TWICE — once ordinarily, once elevated:**

```
gbasic tests\windows\scratch_metadata.bas
```

Both runs are needed and they measure different things. **Unelevated** is the
only one that can confirm `symlink` NAMES the privilege rather than reporting a
bare "permission denied" — and if the privilege is not held, the three symlink
checks and the directory-reparse-point prediction measure nothing, which the
file says in its own output rather than passing quietly. **Elevated** (or with
Developer Mode on) is the only run that exercises them at all.

It is self-checking, like the rest of `tests/windows/`, and it does two jobs.
The `ok` lines assert what must be **identical on both platforms** and a
`MISMATCH` names both sides. The `REPORT` lines print what is **expected to
diverge** — those are the measurements, and pasting them back is the whole ask.

### What has never executed

| function | what it does on Windows | never run |
|---|---|---|
| `gb_make_temp_file` / `_dir` | `GetTempPathW` + `gb_secure_random` + `CREATE_NEW`, retried | ✔ |
| `gb_permissions` | `_wstat64` mode, `_waccess`, `executable` = unknown | ✔ |
| `gb_chmod` | owner write bit → `FILE_ATTRIBUTE_READONLY`, rest reported dropped | ✔ |
| `gb_set_mtime` | `SetFileTime` on a `FILE_WRITE_ATTRIBUTES` handle | ✔ |
| `gb_symlink` | `CreateSymbolicLinkW`, naming the privilege when refused | ✔ |
| `remove_tree`'s walk | `opendir`/`readdir`/`unlink`/`rmdir` in `src/eval.c` | ✔ |

### THE QUESTION THAT MAY REMOVE WORK RATHER THAN ADD IT

`temp_file` gets mode **0600** from `mkstemp` on POSIX — the reason a program
can hold a secret in one, this language having no `chmod` until today. The
Windows body cannot promise a mode, and `include/platform.h` and
`docs/reference.md` both say so.

**But that may be the wrong hedge.** `GetTempPathW` normally answers
`C:\Users\<user>\AppData\Local\Temp`, which is already per-user, so the file may
be private **by inheritance**:

```
icacls <the path temp_file printed>
```

- If that shows only the owner, SYSTEM and Administrators, **the promise is
  already kept** and what is needed is one sentence of documentation, not a
  DACL. Say so and the ACL question closes.

  > **ANSWERED, AND THIS BRANCH IS DEAD** — see §28 and §29. A default profile
  > does inherit a private ACL, but the first machine measured already carried
  > an **explicit alien ACE** on `%TEMP%` from a migrated profile, and under a
  > redirected `TEMP` the file grants `INTERACTIVE`, `SERVICE` and `BATCH`
  > modify while `permissions` reports `0666`. An inherited ACL is only as
  > private as whatever has been done to `%TEMP%`, so it is not a promise this
  > language can make. The fix is an explicit owner-only DACL **at creation**.
- If it shows `Users`, `Authenticated Users` or `Everyone`, ACL support has a
  real reason, and the honest minimum is `chmod(f, "0600")` building an explicit
  DACL with `SetNamedSecurityInfoW` granting the owner alone.

Also worth running under a **redirected** `TMP`/`TEMP` (a shared or root
directory), since an operator can point them anywhere and the inheritance
argument then does not hold.

### TWO DEFECTS PREDICTED IN `remove_tree`, both unreachable from Linux

The walk is POSIX calls that MinGW provides, so it compiles. It is expected to
be **wrong twice**, and the fixture provokes both:

1. **A read-only file.** Windows `unlink`/`_unlink` fails with `EACCES` on
   `FILE_ATTRIBUTE_READONLY`, so a tree holding one should stop part-way with
   `remove_tree: could not remove <path> (Permission denied)`. That diagnostic
   is correct and the behaviour is not: `rm -rf`'s Windows equivalents clear the
   attribute first. If confirmed, the fix is clear-and-retry-once, and it
   belongs in the platform layer rather than in the walk.
2. **A directory junction or directory symlink inside the tree.**
   `gb_is_symlink` answers 1 for any reparse point — deliberately, it is the
   glob's cycle guard — and the walk then calls `unlink(child)`, which cannot
   remove a directory reparse point; `RemoveDirectoryW` is needed. Failing is
   the GOOD outcome here; the bad one is descending into it, which would remove
   the target's contents. `C:\Users\All Users` is a junction by default, so this
   is ordinary rather than exotic.

Both are cases where **failing loudly is acceptable and succeeding wrongly is
not**, so the fixture asserts that the link's target survives and reports what
the call answered.

### WHAT THE DIVERGENCES ARE CLAIMED TO BE

The ruling is that differences be **minimal and named** rather than refused or
papered over. Each row below is a claim this increment makes; a Windows run
either confirms it or turns it into a defect:

| claim | how to falsify it |
|---|---|
| `temp_file`/`temp_dir` are unique and CREATED, as on POSIX | two calls, two paths, both `exists` |
| only the **mode** diverges | the `icacls` question above |
| `is_symlink` and `set_mtime` are identical | the `ok` lines; both are asserted, not reported |
| `symlink` names the **privilege** when it is not held | run unelevated with Developer Mode off |
| `permissions.executable` is `unknown`, never `false` | asserted |
| `permissions.mode` is `_wstat`'s synthesis (`0444` read-only, else `0666`) | REPORT line, against `icacls` |
| `chmod` applies the owner write bit and **warns** about the rest | REPORT line plus stderr; warning **2114** |

Warning 2114 is **unreachable on POSIX**, where every bit is honoured, so on
Linux it is carried by a source tripwire in `tests/run_metadata.sh` and by no
behavioural tier. Windows is the only place it can be observed at all — and if
it does **not** fire there, something is wrong with the `dropped` out-parameter
rather than with the warning.

### THE LINUX BASELINE, so the comparison needs nothing else

Run on Linux at the commit that added this section, as an ordinary user. Every
`ok` line passed and 24 checks ran; these are the eleven `REPORT` lines:

```
REPORT the system temporary directory: /tmp
REPORT temp file mode: 0600
REPORT temp dir mode: 0700
REPORT temp file path (run icacls on this): /tmp/gbwin-x5U1x1/stage-jqQk2d
REPORT executable (unknown on Windows, a boolean on POSIX): false
REPORT mode after chmod(f, "0600"): 0600
REPORT mode after chmod(f, "0400"): 0400
REPORT writable after chmod 0400: false
REPORT remove_tree over a read-only file: true
REPORT the tree is gone: true
REPORT remove_tree over a directory link: true
```

The last three are the ones to watch. On POSIX a read-only FILE is removed
happily — it is the DIRECTORY's write permission that governs — and a symlink
to a directory is unlinked without being followed, so all three answer `true`
and the target's content survives. Both Windows predictions above say those are
where it parts company.

`executable: false` rather than a mode question: the file is 0644 there, and
Windows should answer `unknown` instead, which is asserted in the fixture's
sibling suite rather than reported.

### Anything else Windows is needed for

Beyond this increment, and unchanged from §7 of `windows_port_plan.md`: **the
four path splitters**. `file_name`, `directory_name`, `extension` and `stem`
scan for `/` and nothing else, so `file_name("C:\\data\\x.csv")` answers the
whole string. That needs a **decision** rather than a measurement — whether a
backslash is a separator everywhere, or only on Windows, and what that does to
byte-exact goldens — and it is the largest user-visible gap left.

## 28. §27 ANSWERED, from a Windows run (2026-10-17)

Windows 11 Pro 10.0.26200, MSYS2 UCRT64 build of `5f51a42` (0.10.0 plus four
commits), run as an ordinary user with **Developer Mode off**, then once elevated (at the
end). Everything below was run, not reasoned, unless it says otherwise.

### The fixture, unelevated

`tests\windows\scratch_metadata.bas` ran **15 checks, 0 mismatches**, and
printed `BROKEN: only 15 checks ran`: the symlink-dependent checks could not
run without the privilege, as §27 said. Two things about the fixture itself:

- **`BROKEN` exits 0**, so `run_windows_suite.sh` reports the file as
  `PASS (15)`. The floor is printed, not enforced.
- **It cannot clean up after itself on Windows.** Its final `remove_tree(work)`
  meets the read-only file that prediction 1 plants, so every run leaves a
  `gbwin-*` directory in `%TEMP%`. That goes away when prediction 1 is fixed.

The REPORT lines, run from PowerShell so `TEMP` is the real per-user one
(under MSYS bash it is `C:\msys64\tmp`):

```
REPORT the system temporary directory: .
REPORT temp file mode: 0666
REPORT temp dir mode: 0777
REPORT temp file path (run icacls on this): C:\Users\matth\AppData\Local\Temp\gbwin-19a65ecb27b505df\stage-65e4cddb03249aa0
REPORT executable (unknown on Windows, a boolean on POSIX): unknown
REPORT mode after chmod(f, "0600"): 0666
REPORT mode after chmod(f, "0400"): 0444
REPORT writable after chmod 0400: false
REPORT symlink refused: ... Windows requires the SeCreateSymbolicLinkPrivilege, which means Developer Mode or an elevated process
REPORT remove_tree over a read-only file REFUSED: remove_tree: could not remove ...\tree/readonly.txt (Permission denied)
REPORT the tree is gone: false
```

plus `could not create the directory link, so this case was NOT measured` and
the same for the dangling link. Warning **2114 fired twice**, for `0600` and
`0644`, so the `dropped` out-parameter works.

**`the system temporary directory: .` is a defect, not a temp directory.** The
fixture computes it as `directory_name(work)`, and `directory_name` splits only
on `/`. See "the path splitters bite the new API" below.

### The claims table

| claim | result |
|---|---|
| `temp_file`/`temp_dir` unique and CREATED | **confirmed** (the `ok` lines) |
| only the mode diverges | **false**: the path does too, see below |
| `is_symlink`, `set_mtime` identical | **confirmed**, `is_symlink` in the elevated run; but see the dangling-link defect there |
| `symlink` names the privilege | **confirmed**, `SeCreateSymbolicLinkPrivilege` by name |
| `executable` is `unknown`, never `false` | **confirmed** |
| mode is `_wstat`'s synthesis (`0444` / `0666`) | **confirmed**; `0777` for a directory |
| `chmod` applies the owner write bit and warns | **confirmed**, warning 2114 both times |

### THE icacls QUESTION: inheritance holds on a default profile, and fails twice

`icacls` on the fixture's workspace, under the real `%TEMP%`:

```
...\Temp\gbwin-19a65ecb27b505df S-1-5-21-1250913521-2328658486-1253217251-363904532:(I)(OI)(CI)(RX,W)
                                NT AUTHORITY\SYSTEM:(I)(OI)(CI)(F)
                                BUILTIN\Administrators:(I)(OI)(CI)(F)
                                LAPHOPPER\matth:(I)(OI)(CI)(F)
```

No `Users`, `Authenticated Users` or `Everyone`, so on a **default** profile a
temp file is private by inheritance, as §27 hoped. **But this machine carries an
extra grant.** The first SID is an EXPLICIT (not inherited) ACE on `%TEMP%`
itself; it does not resolve, and its domain prefix is not this machine's
(`S-1-5-21-3214489156-...`). It belongs to an account that no longer exists
here, plausibly from a migrated profile, and every temp file inherits it. So an
inherited ACL is only as private as whatever has been done to `%TEMP%`, and the
first machine measured already has something done to it.

**Under a redirected `TEMP` the promise is broken outright.** With `TEMP` and
`TMP` pointed at `C:\Users\Public\gbtemp-probe`, a `temp_file()` with
`"secret"` written to it:

```
C:\Users\Public\gbtemp-probe\gbasic-978748dced76d2b7 BUILTIN\Administrators:(I)(F)
                                                     LAPHOPPER\matth:(I)(F)
                                                     NT AUTHORITY\SYSTEM:(I)(F)
                                                     NT AUTHORITY\INTERACTIVE:(I)(M,DC)
                                                     NT AUTHORITY\SERVICE:(I)(M,DC)
                                                     NT AUTHORITY\BATCH:(I)(M,DC)
```

**Any interactively signed-in user can read and modify it**, as can services
and batch jobs, while `permissions` reports `0666`. By §27's own criterion that
is the "ACL support has a real reason" branch. The honest minimum is an explicit
owner-only DACL **at creation** (a `SECURITY_ATTRIBUTES` passed to
`CreateFileW`/`CreateDirectoryW`), not a sentence of documentation. Creating it
with the DACL, rather than `chmod`-ing afterwards, closes the window in which
the file exists with the inherited ACL.

### Prediction 1 (read-only file): CONFIRMED

`remove_tree: could not remove ...\tree/readonly.txt (Permission denied)`, and
the tree is still there. Loud and wrong, as predicted: clear the attribute and
retry once, in the platform layer.

### Prediction 2 (directory link): CONFIRMED in the elevated run, at the end

### THREE THINGS §27 DID NOT PREDICT (a fourth is in the elevated run)

**1. `read_at` and `overwrite` refused every file over 2 GB. FIXED in
`3c527fd`.** Both capped their arguments at `LONG_MAX` and positioned with
`fseek`/`ftell`, and `long` is 32 bits on Windows. On a 3 GB sparse file
`read_at(f, 0, 4)` raised `(Invalid argument)`, at ZERO, because both ask the
file's size first. Fixed with `gb_fseek`/`gb_ftell`/`GB_OFF_MAX` in the platform
layer (`_fseeki64`/`_ftelli64` on Windows; the unchanged calls on POSIX). A tier
in `run_windows_suite.sh` runs on every platform over a sparse 3 GB file: red
without the fix on Windows, green with it, green on Linux (WSL), where
`run_read_at` and `run_file_stream` also pass. The two whole-file readers have
the same `ftell` and were left alone on purpose: they hand the size back through
a `long *` and load the whole file into memory, which is a different problem
from seeking.

**2. The path splitters bite the new API itself.** On Windows `temp_file` and
`temp_dir` build their path with a backslash, and `file_name`/`directory_name`
split only on `/`, so the increment disagrees with itself.
`file_name(temp_file({prefix: "vendor-"}))` answers the whole path (so
`starts_with(..., "vendor-")` is false), and `directory_name` of a temp file
made `in:` a directory answers that directory's PARENT. Those are three of
`run_scratch`'s four semantic mismatches, and the fixture's `.` above. This is
§27's path-splitter decision arriving early: either the temp functions join with
`/` (which Windows accepts), or the splitters learn `\`.

**3. `remove_tree` stops at MAX_PATH, not at its depth bound.** `run_scratch`'s
300-deep tree failed about 260 characters in with `Directory not empty`: the
narrow CRT calls cannot see deeper entries, so the 256-level bound never fired.
It removed nothing below and failed loudly, which is the acceptable direction,
but the message names the wrong cause.

### The new suites on Windows, triaged

Passed: `run_path_split`, `run_dir_builtins`, `run_platform`,
`run_windows_suite`, `run_silent_traps`, `run_exact`.

Failed, and what each failure actually measured:

| suite | real defect | harness that cannot run on Windows |
|---|---|---|
| `run_read_at` | the 2 GB cap (now fixed) | the memory tier uses `/usr/bin/time` |
| `run_scratch` | path splitters ×3; MAX_PATH | symlink tiers use MSYS `ln -s`, **which copies**; the mode tier asserts 0600/0700 |
| `run_metadata` | none | `stat -c`, `mkfifo`, POSIX mode asserts; the fixture **raises** on the refused `symlink` instead of skipping |
| `run_glob` | none | every failure rests on `chmod 000` (no effect) or `ln -s` (copies) |
| `run_intake` | none | `ln -s` fails outright under MSYS |
| `run_file_stream` | none | the CONTROL uses `/usr/bin/time` |
| `run_try_decode`, `run_limitations` | none | `ulimit -s` (the Windows stack is the linker's) |

So the harness failures measured nothing about Windows in either direction. Two
are worth fixing first because they hide real coverage: **MSYS `ln -s` copies by
default** (`MSYS=winsymlinks:nativestrict` makes real links where the privilege
exists), and `metadata_test.bas` should report a refused `symlink` the way
`scratch_metadata.bas` does, rather than raise.

### The elevated run (same day, administrator PowerShell)

**24 checks, 3 mismatches.** Every symlink check passes: `symlink creates
one`, `...and it IS one`, `reading through it gives the target's bytes`,
`deleting the link leaves the target`.

**Prediction 2 (directory link): CONFIRMED, in the good direction.**

```
REPORT remove_tree over a directory link REFUSED: remove_tree: could not remove ...\tree2/dir_link (Permission denied)
ok   the link's target and its content survived
```

The walk did not descend into the link. It called `unlink` on a directory
reparse point and failed loudly, which is the acceptable outcome §27 named;
`RemoveDirectoryW` on the link is what would make it succeed.

**A DEFECT §27 DID NOT PREDICT: a dangling link reads as an existing file.**

```
ok   a dangling link is a symlink
MISMATCH ...and exists() denies it: got true, want false
MISMATCH file_type says unknown: got file, want unknown
MISMATCH the listing agrees: got file, want unknown
```

`is_symlink` is right, and everything that asks *what is at this path* answers
about the **link** rather than its target, so a link to nothing passes
`exists()`. The likely mechanism, NOT verified: Windows `_wstat64` does not
follow a symlink the way POSIX `stat` does, so it reports on the reparse point
itself. If that is right, it is not only the dangling case: `file_type`,
`file_size` and `permissions` of a LIVE link would describe the link and not
its target. That needs the privilege to measure (the fix is `CreateFileW`
without `FILE_FLAG_OPEN_REPARSE_POINT`, then `GetFileInformationByHandle`, in
the platform layer). `exists()` answering true for a target that does not exist
is the sharper half, since a program checks `exists()` before it reads.

The workspace was again left behind (the read-only file), this time holding a
directory link. It was removed with `rmdir /s /q`, which does not follow links.

---

## 29. §28 ANSWERED FROM THE LINUX SIDE, and what goes back (2026-10-17)

§28 reported seven things. Four were mine to fix and are fixed; three are
`src/platform_win32.c` and go back, because nothing here can run them.

`read_at`/`overwrite` past 2 GB (§28's own fix, `3c527fd`) is **merged to
master and re-verified on real Linux**, not only under WSL: the 3 GB sparse-file
tier passes, `run_read_at` passes, no golden moved.

### THE SEPARATOR DECISION, which §28 forced early

§27 listed the four path splitters as *"a decision rather than a measurement"*
and §28 showed the increment disagreeing with itself: `temp_file` built its path
with a backslash while the splitters scanned for `/` only, so
`file_name(temp_file({prefix: "vendor-"}))` answered the whole path and
`directory_name` of a file made `in:` a directory answered that directory's
**parent**.

**The rule is not a translation and must not become one.** Measured 2026-10-17:
`\` is a **legal filename character** on Linux (`touch "we\ird.txt"` succeeds on
ext4), so normalising at the door would corrupt real files. Python is the
nearest precedent and does **not** translate either — `os.path` *is* `ntpath` on
Windows, a second implementation that reads both separators, while
`posixpath.basename("weird\\name.txt")` keeps the backslash. Two
implementations chosen by platform.

And this tree had **already decided it three times** without applying it in the
splitters: `path_is_absolute`, `last_path_separator` and `path_is_sep` each read
both separators under `#ifdef _WIN32`, and `path_is_sep` carries the argument
verbatim — *"Windows accepts both, and a path reaches gBASIC either way (typed,
or from the shell); on POSIX a backslash is an ordinary filename character and
must not split a name."* `gb_realpath` and `gb_exe_path` normalise to `/` on the
way out of a Windows API for the same reason. So:

- **gBASIC speaks `/`, and the platform layer normalises at the boundary.**
  `gb_make_temp_file`/`gb_make_temp_dir` now join with `/`, which is
  conformance to an existing rule rather than a new decision — Windows accepts
  `/` everywhere a path is handed back to it.
- **A path arriving from OUTSIDE gBASIC is read with either separator, on
  Windows only.** `file_name`, `directory_name`, `extension`, `stem` and
  `join_path` read `path_is_sep` now; `join_path` still *writes* `/`.
- **Nothing changes on POSIX**, which is what `tests/path_split_test.bas`
  asserts: a backslash does not split a name, does not end a directory and
  survives `join_path`, with the control that a forward slash still does split.
  The Windows half is **reported** by `tests/windows/scratch_metadata.bas`
  rather than guessed at, and the invariant that holds on both platforms —
  a prefix reaches the NAME, and `directory_name` of a file made `in: d` is
  `d` — is asserted there.

### The fixture defects §28 found, fixed

- **`BROKEN` exited 0**, so `run_windows_suite` reported `PASS (15)` over a file
  that had just called itself broken. The runner's contract is that the LAST
  line is `mismatches: 0`, and the fixture printed `BROKEN` and then the tally.
  `BROKEN` is the last line now, and **the floor knows why it is low**: without
  the symlink privilege five checks legitimately cannot run, so a fixed floor
  would either fail a correct run or pass a broken one.
- **It could not clean up after itself**, because its own prediction-1
  provocation leaves a read-only file that `remove_tree` will not remove. It
  clears the attribute and retries now — which is also the fix prediction 1
  asks of the platform layer, done by hand so the tier can keep provoking the
  defect without accumulating a `gbwin-*` directory per run.
- **`metadata_test.bas` raised on a refused `symlink`** where the sibling
  fixture reported. It skips by name now, so on a machine without the privilege
  it measures the other 50 checks instead of nothing.

### `ln -s` IS NOT A PORTABLE WAY TO GET A SYMLINK, and the premise is the fix

§28's sharpest harness finding: **MSYS `ln -s` copies by default**, so
`run_scratch`'s symlink tier built three *copies* on Windows and **passed
vacuously** — deleting a copy leaves the original alone, which is exactly what
that tier concludes.

`MSYS=winsymlinks:nativestrict` would fix that invocation, and it is the wrong
fix: making the links with gBASIC's own `symlink()` **inherits the same
hazard**, since a `symlink` that copied would pass just as well. What removes
the hazard is not which tool makes the link but **asking whether it worked**.
So those tiers now build their links with `symlink()` *and* assert
`is_symlink()` on each one before anything is removed, and a failed premise is a
**failure** rather than a skip — the tier would otherwise report that
`remove_tree` does not follow links having never been given one. Proven by
perturbing `symlink` into a hard link: the tier names which link is not a link.

`run_intake`'s vanished-file tier moved for a sharper reason: `ln -s` **fails
outright** under MSYS for a dangling target, and a copy of a nonexistent file
cannot be made at all, so that tier had no premise on Windows and would have
reported that a withdrawn file was not announced.

`run_web_routes`'s containment tier needed nothing: it already asks
`[[ -L ... ]]` and skips by name with its floor lowered. `run_glob` is left
alone deliberately — §28 is right that its failures rest on `chmod 000` having
no effect, which is a fact about Windows ACLs rather than about the suite.

### WHAT GOES BACK, in priority order

All five are `src/platform_win32.c`, all unverifiable from Linux.

1. **`exists()` on a dangling link answers `true`** (§28, elevated run). The
   sharpest, because a program checks `exists()` before it reads, and the
   mechanism §28 suspects would also make `file_type`, `file_size` and
   `permissions` of a **live** link describe the link rather than its target.
   `CreateFileW` *without* `FILE_FLAG_OPEN_REPARSE_POINT`, then
   `GetFileInformationByHandle`.
2. **An owner-only DACL at creation** for `temp_file`/`temp_dir`, via
   `SECURITY_ATTRIBUTES` on `CreateFileW`/`CreateDirectoryW` — not a `chmod`
   afterwards, which leaves a window where the file exists with the inherited
   ACL. §27's documentation branch is struck above.
3. **`remove_tree`: clear `FILE_ATTRIBUTE_READONLY` and retry once.** Prediction
   1, confirmed. The fixture now does this by hand to clean up, which is the
   shape the platform fix should take.
4. **`remove_tree`: `RemoveDirectoryW` for a directory reparse point.**
   Prediction 2, confirmed in the good direction — it refused rather than
   descending, and the target survived.
5. **MAX_PATH**, which currently reports `Directory not empty` for a tree the
   256-level bound never got to judge. Wide calls or the `\\?\` prefix.

Nothing in 1–5 can be red-proofed from here, so each should arrive with the
measurement that showed it, the way §28 did.

## 30. §29's five items, FIXED on Windows (2026-10-17)

All five are done, each in its own commit with a tier in
`tests/run_windows_suite.sh` that was **red without the fix and green with it**
on Windows. Every new platform function is the old call on POSIX, and Linux was
checked as a DIFFERENCE: the same fourteen suites built at `439e87f` and at
`e72d65c` in WSL gave **identical results suite by suite** (`run_examples` and
`run_intake` fail on both sides there, for WSL's leaner build).

The tiers use **directory junctions**, which need no privilege, so they run on
any Windows machine rather than skipping without Developer Mode.

| §29 item | commit | what it was | the fix |
|---|---|---|---|
| 1. dangling link "exists" | `b33426a` | MEASURED with a C probe: Windows' C-runtime `stat` answers rc=0 on a **dangling junction**, while opening the same path (which follows) fails | `gb_stat`: a reparse point is resolved with `gb_realpath` and its target stat'ed; no target is ENOENT. The 16 `stat` calls in `src/eval.c` go through it |
| 2. owner-only temp | `14d0836` | §28's measurement, plus one the red half of the tier found: `C:\msys64\tmp` grants **Authenticated Users Modify** by default, so from an MSYS shell every temp file was writable by any signed-in user | created **with** a protected DACL granting the current user alone, in the `CreateFileW`/`CreateDirectoryW` call; the directory's grant is inheritable, so what is written inside is owner-only too. Creation **fails** if the descriptor cannot be built |
| 3. read-only file | `a7667c3` | §28 prediction 1 | `gb_remove_file`: clear `FILE_ATTRIBUTE_READONLY` and retry once, restoring it if the retry fails |
| 3b. read-only **folder** | `a7667c3` | NOT in §29 — measured while fixing 3: `rmdir` refuses one too, and Windows sets the attribute on any folder with a customised icon | `gb_remove_dir`, the same helper |
| 4. directory link | `a7667c3` | §28 prediction 2 | `gb_remove_link`: `RemoveDirectoryW` for a directory reparse point, `DeleteFileW` for a file link; never followed. The tier asserts the target's **content** survives |
| 5. MAX_PATH | `e72d65c` | **sharper than §28 said.** This machine has `longPathAware` in the manifest AND `LongPathsEnabled=1`, and at 351 characters `make_dir`, `exists`, `write` and `read` all worked — but MinGW's `readdir` returned an **empty listing with no error**. So `list()` called a folder holding a file empty, and `remove_tree` failed at `rmdir` | `gb_opendir`/`gb_readdir`/`gb_closedir`: `FindFirstFileExW` over the `\\?\` form of the full path, so it works whether or not long paths are enabled. All six readers use it (library search, `remove_tree`, `list_files`, the glob walk behind `list()`/`files()`, `main.c`'s provider scan, the REPL's session-cache scan). `run_scratch`'s 256-level depth bound now fires on Windows |

The `owner_only_attributes` DACL is `D:P(A;;FA;;;<user SID>)` for a file and
`D:P(A;OICI;FA;;;<user SID>)` for a directory. Measured after, under the real
`%TEMP%` and under `C:\Users\Public`: the file, the directory and a file written
inside the directory each carry exactly **one** ACE, the user's — and the grant
to a deleted account on this machine's `%TEMP%` no longer reaches them.
`permissions(f).mode` still reports `0666`, because it reads attributes, not the
ACL; `docs/reference.md` now says that instead of saying the promise cannot be
kept.

### One more, found on the way: `read` on a directory said "Permission denied"

`0e13c88`. Opening a directory fails on Windows with `EACCES`, where POSIX opens
it and the caller reports `EISDIR`. `path_open_errno`, which already corrected
Windows' `ENOENT` into `ENOTDIR`, now turns an `EACCES` on a path that IS a
directory into `EISDIR`. Fixes `negative_read_directory` and `run_intake`'s
directory tier on Windows.

**That let `run_negative` run further on Windows than it ever had**, since it
stops at its first failure: 139 cases had never been reached here. The next
one, `negative_remove_tree_file`, named `/etc/hostname`, which Windows does not
have, so it answered "No such file or directory" and never reached the refusal
it pins. It now names the test file itself — a **deliberate rebaseline** of its
`.err`. `run_negative` now passes **end to end on Windows** (362 cases; the rest
skip for libraries this build lacks) and on Linux.

### What is NOT verified

- **File symlinks**, as opposed to junctions. `gb_stat` and `gb_remove_link`
  have file-symlink branches (`DeleteFileW`) that only an elevated or Developer
  Mode run can exercise. Junctions cover the directory branch and the
  "follow-or-ENOENT" logic, which is shared.
- **A non-default `TEMP` on another volume or a network share** for the DACL.

### Back to the Linux side

1. **`run_path_split` fails on Windows by design.** It asserts on every
   platform that a backslash does not split a name, which §29 made untrue on
   Windows on purpose. It needs the platform guard `scratch_metadata.bas`
   already has.
2. The rest of the Windows harness gaps §28 listed are unchanged: `chmod 000`,
   `stat -c`, `mkfifo`, `/usr/bin/time` and `ulimit -s` measure nothing here.

> **BOTH ANSWERED 2026-10-17.** (1) `path_split_test.bas` asks `platform()`,
> which is a builtin now — `gb_platform_name()` had existed since the port with
> `include/platform.h` saying it was for "the tests that need to say why a tier
> does not apply", and nothing exposed it — and it asserts BOTH halves of the
> separator rule rather than skipping one. (2) The harness gaps are closed by
> `tests/premise.sh`: the four sites that had missed the guard now probe the
> machine and **skip naming what went unmeasured**, with the treatment decided
> by which way a broken premise fails — `run_scratch` must FAIL (a copy
> satisfies its conclusion) and `run_glob` must SKIP (a copy makes it report a
> false failure about gBASIC). Everything else §28 listed was already guarded,
> including `run_repl`'s whole interrupt tier behind `has_cap signals`.

## 31. net and the G-SQL owner do not build for Windows (2026-11-05)

Asked by Transward (`transward/docs/gbasic-requests-for-revision.md` §5, §6):
does the Windows port cover the webserver, actors, process, SQLite/G-SQL,
crypto and net? **For net and for G-SQL's owner and client, no.** The baseline
of 0 errors in `tools/cross-build-windows.baseline` was recorded on 2026-10-02,
before the G-SQL owner (2026-10-29) and the net module (2026-11-04) existed,
and nobody has built for Windows since.

**The probe had stopped measuring, and said nothing.** From the PCRE2 change
(2026-11-03), `eval.c` stopped at its first include, `pcre2.h`, on any cross
toolchain without PCRE2. A fatal error is not an `error:` line, so the count
silently left out `eval.c` and every module it includes, and the total fell from
the real surface to the G-SQL files beside it. It now lists every file that
stops at a fatal error, calls the total a floor, and fails `--ratchet`. It also
borrows the host's `pcre2.h` where the toolchain has none (declarations only, and
the probe never links) and gains an honest `netinet/tcp.h` (Winsock's
`ws2tcpip.h`). With those, Ubuntu's mingw gcc 13 measures 44 errors:

| file | errors | causes |
|---|---|---|
| `src/modules/net.c` | 17 | Unix sockets (`sockaddr_un`), `SOCK_CLOEXEC`, `SHUT_WR`, `MSG_TRUNC`, `recvmsg`/`iovec` for datagrams |
| `src/gsql/owner.c` | 18 | Unix sockets, `fcntl` (`FD_CLOEXEC`, `O_NONBLOCK`), `sigaction`/`SIGPIPE`/`SIGALRM`, `nfds_t`, `mkdir` arity |
| `src/gsql/client.c` | 7 | the same, and `WNOHANG` (it starts the owner) |
| `src/gsql/lsm.c` | 2 | `TIME_UTC` (MSVCRT; UCRT has it) |

These are compile errors, so they are a floor. §5's warning applies: a socket
is not a file descriptor on Windows, and `close`/`fcntl` on one compile and
fail at run time. Porting net and the owner is its own increment, on a Windows
machine. Windows 10 (1803) and later have `AF_UNIX` (`afunix.h`), so the
owner's socket need not change kind. How the client starts the owner (its
`WNOHANG` says it waits on a child) was not read for this note. The crypto
added the same week
(`src/modules/crypto_ssh.c`, `src/vendor/bcrypt_pbkdf.c`) is not in this count,
because the probe builds without libcrypto. It is portable C over OpenSSL, and
is unmeasured on Windows.

## 32. net, G-SQL and the webserver on Windows (2026-11-10)

§31 answered "no" for net and for G-SQL's owner and client. This section is the
increment that ports them, plus `webserver.listen`, which had been refused by
name since Tier 1. Each was measured on a native MSYS2 UCRT64 build on
Windows 11 and, for every file changed, rebuilt and run on Linux (Ubuntu 26.04
under WSL) to check that the POSIX paths did not move.

### The build after master

Merging master brought three compile breaks: `eval.c` now includes `lexer.h`
before the system headers, and winnt.h declares an enumerator called
`TokenType` (renamed for the length of those headers in `posix_compat.h`);
crypto_ssh uses `memmem`, which the UCRT lacks; process limits added a
`setrlimit` block, now behind `_WIN32` (limits are refused there first).

### net

One body for both platforms: a block at the top of `src/modules/net.c` wraps
every socket call in a function with the POSIX shape (an int descriptor, -1
and errno) and is `#undef`'d at the end of the file. What differs, each found
by `run_net.sh` rather than by reading:

- `SO_ERROR` and `WSAGetLastError` hold WSA codes, so they are mapped; without
  that a refused connect reported `failed` instead of `refused`.
- **`SO_REUSEADDR` on Windows lets a second socket bind a port another is
  listening on**, so the `address_in_use` check answered instead of refusing.
  Windows uses `SO_EXCLUSIVEADDRUSE` there (and so does the webserver now).
- `IPV6_V6ONLY` defaults to on, so `::` did not reach IPv4; it is set off,
  matching Linux.
- `SIO_UDP_CONNRESET` is off, or an ICMP unreachable for an earlier `send_to`
  arrives as a reset on the next receive.
- A truncated datagram is `WSAEMSGSIZE`, and the size that was sent cannot be
  known. So the receive buffer is a full 64 KiB on Windows and net.c makes the
  cut, which means `size` is the sent size, as on Linux.
- The resolver thread's wake is a loopback socket pair, since WSAPoll takes
  sockets only.
- Peer credentials come from `SIO_AF_UNIX_GETPEERPID`, which gives the pid.
  There is no uid; the fixture asserts it is unknown rather than skipping it.

`run_net.sh` passes natively. Its TLS, Qt, `/proc` and valgrind tiers skip,
each saying why. The harness now strips Python's CRLF and asks for Linux by
name before reading `/proc`, because MSYS2 has a `/proc` of its own that knows
nothing of a native process.

### G-SQL

**The real I/O layer** (`src/gsql/io.c`) replaced the `ENOSYS` stub:

| POSIX call | Windows call |
|---|---|
| fsync, fdatasync | `FlushFileBuffers`, through `ReOpenFile` for a read-only handle |
| rename over an open target | `FileRenameInfoEx` with POSIX semantics, falling back to `MoveFileEx` |
| unlink of an open file | `FileDispositionInfoEx`, POSIX semantics |
| directory sync | `FlushFileBuffers` on the directory handle |
| flock | `LockFileEx` on one byte at `0x7fff0000_00000000`, far past any data |
| a mode-0700 directory | an owner-only protected DACL |

Windows byte-range locks are mandatory, so a lock over the data would block
reads through every other handle. A second lock through the same handle is a
no-op, as flock's is. `run_gsql_io.sh` holds the real layer to the simulator:
four parity seeds of ~3,700 checks each agree.

**The lease** names a Windows machine by `MachineGuid` and its host by
`GetComputerNameEx`. Before this every Windows machine was the same `host:`,
and two machines sharing a database would take each other's lease. There is
no boot id, so as outside Linux the fast path is never taken.

**The owner and client** share `src/gsql/gsql_sock.h`, where every POSIX
helper is exactly the call it replaces:
- The wake is a loopback socket pair. A console break or close stops the owner
  cleanly, and a thread enforces the stop deadline that `SIGALRM` gives POSIX.
- The directory trust check asks the ACL the uid and mode questions: the owner
  must be this user (or Administrators when the user is in that group), and no
  other account outside SYSTEM and Administrators may write. The remedy names
  `icacls`.
- Identity is the volume serial and file index.
- The runtime fallback is `%LOCALAPPDATA%/gbasic-run`, checked strictly.
- **The client starts the owner directly**, with `DETACHED_PROCESS`, its own
  process group and `CREATE_BREAKAWAY_FROM_JOB` where the job allows it. Only
  the ready pipe and NUL are inherited. POSIX needs an intermediate and
  `setsid` because of zombies, and Windows has none.
- Absolute paths for `BACKUP TO` and `DUMP TO` accept a drive or UNC path
  (`gsql_path_absolute`). Before this `gsql.backup` turned `C:\...` into
  `cwd/C:\...`.

**A crash restart waited out the whole lease.** The lease's fast path, "a
restart after a crash on this machine", needs a boot id, and Windows had none.
So every owner started after a killed one waited out the dead owner's lease,
which is longer than a client waits for an owner to say it is ready.
`run_gsql_module`'s `lost` tier showed this: the request after the crash
failed, and the one after that worked. Windows' `BootId` (a boot counter in
the registry) is the boot id now. If fast startup leaves it unchanged, that
is still safe, because the fast path also needs this machine's lock to be
free and no holder survives a reboot.

### webserver.listen

The refusal is gone. The webserver already went through the socket seam for
close and blocking mode. What it still needed:
- `gb_sock_would_block()`: after a failed `recv` it tested `errno`, which
  Winsock never sets, so a client could be dropped for a stale value.
- `SO_EXCLUSIVEADDRUSE`, as `net` uses.
- `gb_sock_close` on listen's error paths.
- `gb_net_init` BEFORE `getaddrinfo`. Before Winsock starts, `getaddrinfo`
  fails, and every listen was reported as "address must be numeric".
- A file served by `webserver.send_file` and `web.static` opened `O_BINARY`.
  In text mode it stopped at the first `^Z` byte and dropped the CRs (curl
  reported a partial file).

**The worker pool is still refused, by name.** `workers:` above 1 needs a
listener inherited by the workers (`process.start`'s `listen_fds`, refused on
Windows). Draining needs a SIGTERM to the worker. So these tiers fail on
Windows with that refusal's sentence: `run_web_pool`, `run_web_configure`'s
live tier, `run_web_server_block`'s `block_drain`, `run_web_handler_errors`'
`crash_pool`, and `run_web_stream`'s `stream_drain`. The Windows form,
`WSADuplicateSocket` into each worker and a named event for the drain, is the
next increment (**done in §33**, without the named event: Ctrl-Break was
already the polite stop). `run_web_hardening` needs `nc`, which MSYS2 does not have.

### Harness

On Windows the Python oracles wrote CRLF and cp1252. Eighteen writers in
`tests/**/*.py` now say `newline="\n", encoding="utf-8"`. `csv/roundtrip.py`
decodes gBASIC's output as UTF-8. `premise_rss_meter` answers no under MSYS2,
whose `/usr/bin/time` measures its own wrapper (a control read 6020 -> 6024
kB). `run_gsql_module` finds, tests and kills owners through Windows when it
runs under MSYS2. Before this, a missing `pgrep` made its leftovers tier pass
vacuously. The sweep tier names Windows pids (`/proc/PID/winpid`). The G-SQL C
harnesses `store_test` and `xsort_test` say that the descriptor-cap tier
measured nothing, since Windows has no per-process limit to lower.

**MSYS2's `timeout` does not stop a native grandchild.** When `run_gsql_store`
hit the suite's 30-minute bound, the two `crash_store` processes ran on.

### Results, native Windows 11 (MSYS2 UCRT64)

| suite | result |
|---|---|
| `run_net` | passes (TLS, Qt, `/proc`, valgrind skip with reasons) |
| `run_gsql_io` | passes; four parity seeds against the simulator |
| `run_gsql_key`, `run_gsql_table`, `run_gsql_module` | pass (`privatetmp` and valgrind skip) |
| `run_gsql_cookbook` | 54/54 |
| `run_gsql_store` | build, store, version and format tiers pass; the crash gate did not finish in 30 minutes |
| `run_gsql_owner`, `run_gsql_sql` | NOT RUN: their C harnesses fork and link `platform_posix.c` |
| `run_webserver`, `run_web_bind`, `run_web_form`, `run_web_routes`, `run_websocket` | pass |
| `run_web_stream` | passes except `stream_drain` (the pool) |
| `run_csv`, `run_text_encoding`, `run_portable` | pass |

### What is NOT verified

- **The store crash gate on Windows.** It is CPU-bound in the simulator, and
  over 30 minutes it did not finish what takes about two on Linux. Slow is not
  wrong, and nothing has shown which this is.
- **The owner and SQL suites' C harnesses on Windows.** The SQL layer is
  exercised there only through `run_gsql_module` and the cookbook.
- **The owner's console-close stop and its deadline thread**, which no tier
  sends.
- **A database on a network share**, and with it the runtime-directory
  fallback, which only a filesystem refusing AF_UNIX reaches.
- **The ACL trust check: two branches measured by hand, none in a suite.** A
  directory made under `C:\` inherits Modify for Authenticated Users and is
  refused, naming `icacls`. After the `icacls` line the message gives, the
  same directory is accepted. Ownership by another user was not tried.

---

## 33. The worker pool, process.start's streams and limits, and TLS (2026-11-12)

§32 left the worker pool refused by name. This increment ports the pool,
`process.start`'s `stdout:`/`stderr:` and `limits:`, and TLS for the
webserver and `net`. Everything was measured on a native MSYS2 UCRT64 build
on Windows 11. Linux (Ubuntu 26.04 in WSL) was rebuilt from the same tree
twice: once lean, and once against libssl-dev unpacked without root, so that
the shared TLS change below ran on Linux too.

### The build after master

Merging master (six commits) brought no C changes that touch Windows. It still
needs `OS=Windows_NT` in the environment. Without it the Makefile takes the
POSIX branch, compiles `platform_posix.c` (no `poll.h`), and probes libssl
through pkg-config. `ssl.h` then reaches winsock2.h before `posix_compat.h`
renames winnt.h's `TokenType`. The OpenSSL includes in `eval.c` now come after
`posix_compat.h`, so that order holds in either build.

### The pool

**Listeners go to workers by handle inheritance.** `process.start`'s
`listen_fds:` was refused on Windows. Now each socket is made inheritable for
the length of one launch only, and added to the launch's explicit
`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`. Its handle value is the same in the
child. The rest of the time a listener is not inheritable.
`webserver_register` called `gb_set_cloexec` on the socket. That function
takes a C-runtime fd, so on Windows it looked the socket's value up as an fd.
It is `gb_sock_set_inherit` now.

**LISTEN_PID cannot exist on Windows.** The environment is fixed at
CreateProcess, before the child's pid is known. So the supervisor names
itself in `LISTEN_PARENT`, and `webserver.inherited()` adopts only when that
is its real parent (`gb_parent_pid`, from a Toolhelp snapshot). A grandchild
that inherited the variables has another parent and adopts nothing, which is
the case LISTEN_PID is there for. The handle values are in `LISTEN_SOCKETS`
and the count is in `LISTEN_FDS`. All three are consumed on adoption.

**A worker must start Winsock before asking about its socket.** The first run
failed with `socket 376 is not a listening socket`: `getsockopt(SO_ACCEPTCONN)`
answers nothing before `WSAStartup`. This is §32's `getaddrinfo` trap again.

**Drain is Ctrl-Break.** `process.stop` already sends `CTRL_BREAK_EVENT` to the
child's process group. The C runtime raises that as `SIGBREAK`, and the
webserver now treats `SIGBREAK` as its drain, as it treats SIGTERM on POSIX.
The named event that §32 proposed was not needed.

WSADuplicateSocket was weighed and not used. It needs the child's pid, so the
protocol info would have to reach a suspended child by a pipe or file. Handle
inheritance is documented to fail only behind a non-IFS LSP, and those have
been deprecated since Windows 8. If one is installed, the worker's
`SO_ACCEPTCONN` check raises and names the socket; it does not serve nothing
quietly.

### process.start's streams and limits

- **`stdout:`/`stderr:`** `"inherit"`, `"null"` (`NUL`) and a file are taken.
  The child gets an inheritable copy, and the parent's own fd is opened
  non-inheritable.
- **A file is opened append-only at the handle** (`FILE_APPEND_DATA` without
  `FILE_WRITE_DATA`, in `gb_open_append`). The C runtime's `O_APPEND` is the
  runtime seeking before each of its own writes. A child given a copy of that
  handle wrote at offset 0: the golden read `err` then `ady here`. With the
  append-only handle, two children in turn both append.
  - **A Cygwin or MSYS2 program cannot write to an append-only handle.** MSYS
    `sh` exits 1, and adding attribute access to the handle did not change
    that. A shared file pointer would work for it, but would silently overwrite
    anything another writer appended. So the append-only handle stays, and the
    reference says so. `plat_proc_streams` (whose children are MSYS `sh`) is
    skipped on Windows with that reason, and `tests/windows/process_start.bas`
    holds the streams with gBASIC itself as the child.
- **`limits: { memory }`** is the job's `JOB_OBJECT_LIMIT_PROCESS_MEMORY`, set
  while the child is suspended. It is committed memory, the nearest analogue
  of RLIMIT_DATA. If the system refuses the job, the launch fails rather than
  running the child unlimited. The control was measured: the same child holds
  400 MB without the limit, and under a 200 MB limit fails with
  `repeat: memory allocation failed`, exit 1, peak 7.98 MB.
- **`peak_memory`** is `PeakWorkingSetSize` (the analogue of `ru_maxrss`), read
  at reap.

### TLS

**libssl is on, statically.** It is the same MSYS2 openssl package as
libcrypto, with the same licence. It had been left off because "it serves
only the webserver's TLS, which needs a listener this port does not have
yet". Clients still use curl over SCHANNEL. The debug binary grew from
14.9 MB to 16.1 MB; the stripped size was not measured.

- **The webserver**: `run_web_tls` passes on Windows, including SNI, the pool
  terminating TLS on the supervisor's socket, and client certificates.
- **net**, two Windows differences:
  - **libssl's socket BIO leaves failures in `WSAGetLastError`, not errno.** A
    queued system error carries the WSA code. `net_tls_errno` maps both, and
    the error is cleared wherever errno already was. Without this a reset
    reached the program as `failed`.
  - **Windows discards received, unread bytes when a reset lands.** A server
    that refuses a client certificate sends its alert and closes. The client's
    next write draws the reset, and the alert has gone by then, so Linux's
    `tls_failed: certificate required` is `reset` on Windows. Reading ahead
    before each write did not catch it and broke the `pending` tier, so it was
    reverted. `tls_client.bas` asserts `reset` there on Windows and says why.
- **close_notify behind a slow reader was dropped (a general defect).**
  `net_close_fd`'s `SSL_shutdown` does not wait. When a closing connection's
  queue had drained into a full kernel buffer, the shutdown was refused for
  want of room and never retried, so the peer saw a truncation (tls_peer's
  `drip`: `UNEXPECTED_EOF_WHILE_READING`). Windows' smaller send buffer
  exposed it. A graceful close now writes close_notify when there is room,
  asking the loop for POLLOUT until then. Linux with libssl passes `run_net`
  (valgrind included), `run_web_tls` and `run_websocket`.

### Harness

- **MSYS2 rewrote `openssl req -subj "/CN=..."`** into `C:/msys64/CN=...`, so
  every certificate-making tier failed before testing anything.
  `tests/portable.sh` exports `MSYS2_ARG_CONV_EXCL` for `/CN=` and `/O=`.
- **`self_pid`**: MSYS's `$$` is its own number. Under MSYS2 the runner reads
  the Windows pid of the process that was exec-ed from `/proc/PID/winpid`,
  while the fixture waits on a gate.
- **`block_tls` raced on any build without libssl, on Linux too.** The runner
  checked the server's stderr just after starting it in the background, so a
  lean build failed with "no port announced", and that message was swallowed
  inside a `$(...)`. `build_has tls` now decides the skip before the server
  starts, and `wait_port` reports to stderr.
- MSYS's `cmd` is a script running `$COMSPEC`. A shell that does not have
  `COMSPEC` set runs nothing, and the junction tiers of `run_windows_suite`
  failed for that reason alone.

### Results

Windows 11, native MSYS2 UCRT64 build:

| suite | result |
|---|---|
| `run_web_pool`, `run_web_configure`, `run_web_server_block` (block_pool, block_drain, block_tls), `run_web_handler_errors` (crash_pool), `run_web_stream` (stream_drain) | pass |
| `run_web_tls` | passes; `mtls_wss` skips (no Python websockets) |
| `run_net` | passes with TLS; Qt, `/proc`, keepalive and valgrind skip with reasons |
| `run_process` | passes; `plat_proc_streams` skipped as above; `memory_limit` skips (no `/proc/self/limits`) |
| `run_windows_suite` | passes; `process_start.bas` has 49 checks, 11 of them new |
| `run_webserver`, `run_web_bind`, `run_web_form`, `run_web_routes`, `run_websocket`, `run_smtp`, `run_http`, `run_webclient`, `run_crypto`, `run_principal` | pass |

Linux (WSL), lean build: `run_net`, `run_web_pool`, `run_process` (with its
`memory_limit` tier), `run_web_server_block`, `run_portable`, `run_make_deps`,
`run_webserver` and `run_web_stream` pass. With libssl: `run_net`,
`run_web_tls`, `run_websocket`, `run_web_server_block`, `run_web_pool` and
`run_crypto` pass.

### What is NOT verified

- **A supervisor with no console**: measured and FIXED in §36 (a stop event
  beside Ctrl-Break).
- **Socket inheritance behind a non-IFS LSP.** It is claimed to fail loudly;
  no LSP was installed to show it. Left unverified on purpose: installing one
  changes the machine's network stack.
- **The websocket and wss tiers against Python's websockets** on Linux
  (WSL has no websockets package). On Windows they pass (§35).
- **The stripped binary's size**: measured in §36, 12,183,552 bytes.

## 34. G-SQL's SQL harnesses on Windows, and a manifest swap NTFS refuses (2026-11-13)

### The owner and stall harnesses run on Windows

`run_gsql_sql`'s `owner` and `stall` tiers had never run on Windows. They
link `src/platform_posix.c`, `fork`, and `waitpid` the owner.

- `tests/gsql/test_proc.h` (new) is what the two harnesses need from a
  process. `owner_end(pid)` ends an owner the planned way: SIGTERM on POSIX;
  on Windows, the owner's linger, after which its exit code is read through a
  process handle. An owner still running at the 20 s bound is killed, so a
  failure leaves nothing behind.
- `sql_stall_test.c`'s long reader runs on a thread on Windows (POSIX keeps
  the `fork`).
- `run_gsql_sql.sh` links `platform_win32.c` and Windows' libraries for
  `owner_test`, and looks for `gb_gsql_owner_main` in `gbasic.exe`. It finds
  leftover owners through `Win32_Process`, since MSYS's `pgrep` cannot see a
  native process (as `run_gsql_module` already did).

**A vacuous check on POSIX, fixed in passing.** An owner is NOT its client's
child on POSIX either: the client forks an intermediate that calls `setsid`
and forks the owner (`src/gsql/client.c`). `sql_owner_test.c`'s
`waitpid(owner)` therefore failed with ECHILD, and the
`WIFEXITED(st) && WEXITSTATUS(st) == 0` it then tested read an uninitialised
`st`. "The owner stopped cleanly on SIGTERM" passed by accident and measured
nothing. `owner_end` now sends SIGTERM and waits for the process to be gone.
The first Linux run of the corrected check failed until it stopped treating
the owner as a child.

### Results

| where | suite | result |
|---|---|---|
| Windows | `run_gsql_sql` | all checks passed, 553 s; `owner` 35 checks, `stall` 8 checks |
| Windows | `run_gsql_module` | all checks passed, 151 s |
| Linux (WSL) | `run_gsql_sql` | all checks passed |
| Windows | `run_gsql_store` | rc 0, 1,134 s; the crash gate's nine modes, 0 violations |
| Linux (WSL), same machine | `run_gsql_store` | rc 0, 1,114 s |

The crash gate's time is the machine (two logical processors), not Windows.
The same tier takes the same time under Linux on it.

### FIXED: NTFS refuses the manifest swap, and the store failed

The engine writes a new manifest to `db.tmp` and renames it over `db`
(`manifest_write`, `src/gsql/lsm.c`). On Windows that rename is
`SetFileInformationByHandle(FileRenameInfoEx, REPLACE_IF_EXISTS |
POSIX_SEMANTICS)`, with `MoveFileEx` as the fallback (`src/gsql/io.c`).

`store_test lsm 9 real DIR` failed intermittently: about 1 run in 10 with
eight other store_tests running beside it, sometimes alone. Once it began, the
first failure was followed by `commit answered IO` for every later commit,
because the store fails and stops after an I/O error, as it should. The
harness then walked a cursor that had never opened and crashed. It now checks
`cursor_open` and reports the failure (`store_test.c`, the bulk tree).

Traced through a copy of `io.c` (the source was not left changed), this is
what was measured:

- Every failure is the swap `db.tmp -> db`, refused with ERROR_ACCESS_DENIED
  by both routes. The NTSTATUS (`RtlGetLastNtStatus`) is 0xC0000022,
  STATUS_ACCESS_DENIED, from the rename itself; opening the source succeeded.
- No user process has either file open: the Restart Manager finds none.
  `NtQueryInformationFile(FileProcessIdsUsingFileInformation)` on `db` names
  one process: **PID 4, System**. That is a kernel reference, such as a file
  object kept for a section, or a filter driver's open. Nothing in user mode
  can close it.
- `db` still opens for DELETE with every share flag, its attributes are
  plain (0x20), and a POSIX delete of it SUCCEEDS. NTFS lets the held file be
  removed, but not replaced.
- **It is not transient.** A bounded retry (1 to 100 ms backoff, about 2 s
  in all, as Go's `robustio` and npm's `graceful-fs` do) waited out the full
  bound on every refusal, and 26 of 40 loaded rounds still failed. Polled
  afterwards, the System reference was still there **60 s later**, and the
  rename was still refused. The retry was reverted. It cures nothing and
  would add a 2 s stall to each refusal.
- In a run that has started failing, **each new manifest is held in turn**.
  Renaming the held `db` aside (`db -> db.aside`, no replace) succeeded,
  `db.tmp -> db` then succeeded, and `db.aside` could be removed. The next
  swap found the new `db` held by System again. Rounds that pass show no
  refusal at all: it is a state a run enters, not a race on each swap.
- Who takes the reference is NOT identified. `MsMpEng` (Defender) and the
  search indexer are running and WSL is not. Naming the filter would need
  administrator tools (`fltmc`, Process Explorer's kernel handles), which were
  not used, and no exclusion or setting was changed.

**Consequence.** On a stock Windows 11 machine, a G-SQL database can reach a
state where every commit that writes a manifest (flush, compaction) fails
and the store stops. That is a fail-stop, not corruption: nothing committed
is lost, and the crash gate's invariants are untouched. But the database
cannot be written until it is reopened, and possibly not even then.

**The fix (2026-11-13, at Matthew's go-ahead): a two-step replace.** When
renaming `db.tmp` over `db` answers `EACCES`, `manifest_aside`
(`src/gsql/lsm.c`) does this:

1. Removes any stale `db.prev`.
2. Renames `db` to `db.prev`, and flushes the directory.
3. Renames `db.tmp` to `db`.
4. `manifest_write` then flushes the directory, and only after that removes
   `db.prev`.

Done blindly, this loses the store: a crash between steps 2 and 3 leaves no
`db`, and an open that finds no manifest calls `create_db`. So
`lsm_open_base` has a recovery rule: **no `db` but a `db.prev` means put
`db.prev` back** and make that durable before anything else. `name_kind`
did not need to change. `gs_db_owned` already accepts `db.prev`, since every
`db.` name is the store's, and the open's sweep removes it once `db` exists.
On a filesystem that never refuses, nothing changes. The design is recorded
in `docs/gsql_storage_design.md` §3.4.

The simulated layer can now refuse too. `gsql_io_sim_refuse_replace(1)`
makes every rename onto an existing name answer `EACCES`, and `crash_store`
turns it on with `GS_CRASH_REFUSE_REPLACE=1`. `run_gsql_store.sh` has two
new crash specs that use it, `refuse power` and `refuse process`, so every
manifest write in those runs takes the two-step path and is crashed at every
step.

| run | result |
|---|---|
| control: restore disabled, every replace refused (WSL) | power: 145 violations in 18,269 crashes; process: 45 in 15,248. Each one is "recovered the state after 0 commits", the empty store. |
| the fix, every replace refused (WSL, probe) | power 56,159 crashes, process 28,390, 0 violations |
| Linux (WSL), `run_gsql_store` | all checks passed. `refuse power` 56,159 crashes and `refuse process` 56,002, 0 violations; the other nine specs unchanged |
| Windows, `run_gsql_store` | all checks passed, with the same counts |
| Windows, real NTFS, `store_test lsm 9 real` with 8 loaded store_tests beside it, 40 rounds (`lsm.c` copied to print when the two-step path runs) | **0 of 40 rounds failed**. 30 rounds were refused at least once, 61 refusals in all, and every one was installed by the two-step replace. |

That last row is the measurement that matters: the refusal is far more
common under load than the earlier failure rate suggested (it was then
about 1 round in 10 failing), and the store now carries on through it.

This touches the engine the RISC-V and s390 ports share. On their
filesystems the new path is taken only if a replace is refused, but their
gates gain the two `refuse` crash specs (about 112,000 more crashes, so more
time under `GATE_TIME_SCALE`).

### What is NOT verified

- A real power loss in the middle of the two-step replace on NTFS. Only the
  simulator's crash images and the real loop's normal runs were measured.
- Which kernel component holds the manifest, and whether a Defender
  exclusion for the database directory would make it go away (not tried: a
  security setting).
- Whether a database outside `C:\gbt` (on another volume, or on a Dev Drive,
  where Defender runs in performance mode) is affected.
- `run_gsql_owner` (`owner_test.c`) on Windows. It still forks in twelve
  places and passes its `ready_fd` as a number where Windows passes a handle.
  It is not ported.

## 35. The websocket and web tiers that waited on tools (2026-11-13)

Matthew installed two MSYS2 packages: `mingw-w64-ucrt-x86_64-python-websockets`
(17.1) and `openbsd-netcat`. With them, §33's two remaining tool gaps were
measured, using a `gbasic.exe` rebuilt from the tree after commit 6ed14960.

| suite | result on Windows |
|---|---|
| `run_websocket` | all checks passed, 40 s. 21 checks, including the client against Python's websockets servers and wss. Only valgrind skipped (not installed). |
| `run_web_hardening` | all cases passed, 20 s |
| `run_web_tls` | all cases passed, 31 s. `mtls_wss`, skipped in §33, now passes. |

**One defect, in the runner, not the interpreter.** The first
`run_websocket` run failed the client tier with `number conversion failed:
invalid numeric string` at `stdlib/websocket.bas:82`. The runner reads the
three port numbers from a line printed by `python3`. Native Windows Python
ends that line with CRLF, and `read` left the CR on the last field. The wss
port therefore reached `ws_client.bas` as `"NNNNN\r"`, and `number()`
refused it, as it should. `tests/run_websocket.sh` now pipes the line
through `tr -d '\r'`.

This closes §33's items for the websocket tiers and `run_web_hardening`.
The Linux side of the websocket tiers was not rerun here: the change is a
`tr` on the runner's input, and WSL has no websockets package installed.

## 36. The owner suite on Windows, three Windows defects it found, and a pool with no console (2026-11-13)

### The stripped binary

`gbasic.exe` built from the tree at 4866e943, with libssl: **16,084,496
bytes, and 12,183,552 stripped** (11.6 MiB). It still imports only Windows'
own DLLs (`objdump -p`): KERNEL32, ADVAPI32, USER32, WS2_32, bcrypt, CRYPT32,
IPHLPAPI, ODBC32, Secur32 and the UCRT's `api-ms-win-crt-*`.

### run_gsql_owner runs on Windows

`tests/gsql/owner_test.c` forked in seven places, read `/proc`, and sent
SIGTERM, SIGKILL, SIGSTOP and SIGCONT. It now runs on both platforms by one
mechanism (its "processes, pipes and sockets" section):

- **A child is a role.** `tp_child(role, args, keep, drop)` forks on POSIX.
  On Windows the test runs itself again as `owner_test child ROLE N H1..HN
  ARGS...`, with exactly the pipe handles that role needs inheritable
  (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`). Both run the same `child_main` body,
  so neither platform tests code the other does not run. The roles are race,
  starter, opener, stuck, commit, contend, watcher, churn, busygone,
  scribbler, and the owner itself (the relay's real owner, and the lone one).
- **Signals.** SIGKILL is `TerminateProcess`. SIGSTOP and SIGCONT are
  `NtSuspendProcess` and `NtResumeProcess`, so the lease tier's theft check
  runs. `kill(pid, 0)` and `/proc/PID/stat` become `OpenProcess` and a wait.
- **SIGTERM has no Windows form**, because the owner is detached. Each place
  says so: handoff checks the planned stop as the owner's linger, which must
  replay nothing just the same, and cost lets the owner linger out.
  - **A stuck owner has no planned stop on Windows.** An owner spinning in a
    statement never reaches its linger, and nothing but `TerminateProcess`
    ends it. The deadline check is POSIX-only, and the tier prints a NOTE.
- **Unix-only checks are skipped with a NOTE**, not passed: a mode of `0770`
  and `0750`, the `XDG_RUNTIME_DIR` checks, a symlink to the database (error
  1314 without Developer Mode), and a hard link to another database's socket.
- `run_gsql_owner.sh` links `platform_win32.c` and Windows' libraries. It
  finds leftover owners through `Win32_Process`, by the work directory in
  either spelling, and ends them with `taskkill`.

Linux is unchanged in what it measures. It passed every tier under ASan and
UBSan once ported. In one later run its group tier gave a ratio of 2.5,
against a floor of 3.0. Five runs each of the committed harness and the
ported one, interleaved, gave 3.27 to 4.56 and 4.29 to 5.54. The 2.5 is this
two-core machine, not the port.

### Three Windows defects it found, fixed

**1. The runtime directory under `%LOCALAPPDATA%` could not hold a socket.**
The owner binds there when a database's own filesystem holds no sockets.
Measured here:

| where | the socket, bound, then renamed into place |
|---|---|
| `%LOCALAPPDATA%\gbasic-run`, `%LOCALAPPDATA%\gbasic-probe` | refused, error 1920 (`ERROR_CANT_ACCESS_FILE`) |
| `%APPDATA%\gbasic-probe` (Roaming) | refused, 1920 |
| `%LOCALAPPDATA%\Temp\gbasic-probe` | works |
| `%USERPROFILE%\gbasic-probe`, a directory under `development` | works |

The file could be bound but never opened afterwards, not even with
`FILE_FLAG_OPEN_REPARSE_POINT`. So it could not be renamed into place, and it
could not be removed in place either: `Remove-Item` failed with the same error.
The pattern, direct children of `AppData\Local` and `AppData\Roaming` but not
`Temp`, is the file system redirection Windows applies for packaged apps. The
filter was not named (`fltmc` needs an administrator).

The directory also inherited `%LOCALAPPDATA%`'s ACL, which here carries an
AppContainer capability SID (`S-1-15-3-...`) with full control, because it
was made with a NULL security descriptor. Its own trust check then rightly
refused it as "open to other users".

Fixed in `gsql_socket_fallback` (`src/gsql/owner.c`):

- The runtime directory is now `%TEMP%\gbasic-run` (`GetTempPathA`), still
  checked by the ACL.
- It is made with `gsql_io_mkdir`, which gives a protected DACL for this user
  alone, as mode 0700 does.
- An MSIX-installed gbasic has its `%LOCALAPPDATA%` redirected into its own
  package (docs/reference.md), so its owner and an unpackaged client would not
  have looked in the same place. `%TEMP%` is not redirected.
- The stuck directory from today's runs was removed by moving it under
  `%TEMP%` first, where its files could be opened. That is the recovery for
  anyone else who has one.

**2. A database path too long for a socket address was refused on Windows.**
Linux binds such a path through `/proc/self/fd/N/` on a handle to its
directory, and FreeBSD through `bindat`. Windows, like macOS, has neither and
answered `ENAMETOOLONG`. The owner now treats that like a filesystem with no
sockets and binds in the runtime directory, whose name is short and where
every client already looks second (`listen_on`). Linux is unchanged, since
its handle route still binds.

**3. Windows sleeps last a whole timer tick, 15.6 ms.**
- **The group tier:** the test's 5 ms "NAS sync" (`nanosleep`) was a 15.6 ms
  one, and a single client made 56 commits/s instead of about 190. The test
  now waits with a high-resolution waitable timer and makes 118 to 122.
- **The client (product code):** its 2 ms pauses while reading an owner's
  ready line were 15.6 ms (`Sleep(2)`, `src/gsql/client.c`). A client that
  started an owner reached it late, which at linger 0 is long enough for
  another client to use and close that owner and see it go. `pause_ms` now
  uses the same high-resolution timer, and so does the owner's 5 ms
  lock-wait poll (`src/gsql/owner.c`).

### Results

| where | `run_gsql_owner` |
|---|---|
| Windows | 15 of 16 tiers pass, 181 s; **churn fails** (below) |
| Linux (WSL) | all tiers pass |

On Windows paths makes 17 checks, against 26 on Linux, and lifetime 20
against 22: the difference is the checks skipped with a NOTE.

### OPEN: churn on Windows

Eight clients each open, ping and close 100 times at linger 0, and every
open must be served within 2 s. On Windows a few opens in 800 take longer:

- Run alone five times after the fixes: 1 to 7 opens over 2 s each run, the
  slowest 2.1 to 4.9 s.
- Twice before the fixes: 4 and 26 opens over 2 s, the slowest 3.8 and 5.9 s.

Every open was served, and none reported an error.

A traced client (`src/gsql/client.c` copied and timed per phase, outside the
tree) showed what the slow opens are made of. Each is a chain of 4 to 8
attempts:

1. The client starts an owner.
2. The owner says ready, or busy.
3. Another client takes that owner and closes it, and at linger 0 it goes.
4. The client's connect is refused, and it starts again.

No attempt waited on an owner that had gone; that 10 s wait was gdash's
G20-15, the defect this tier exists to catch. Each attempt cost 200 to
400 ms under this load, while an owner started alone is ready in 55 to 75 ms.
The time is in starting processes concurrently on two cores, not in any wait
the code makes.

Not tried: shortening an owner's start (process creation, DLL loading,
Defender scanning each start, the store's open); and a bound expressed in
owner starts, which the trace did not support. The tier is left failing,
with this record, not loosened. The default linger is 3 s, where this does
not arise; gdash ran at linger 0.

### A pool whose supervisor has no console

`process.stop`'s polite form is Ctrl-Break, which reaches only a process
sharing the sender's console. A supervisor run as a service or a scheduled
task has none. Measured with a launcher that starts gbasic with
`DETACHED_PROCESS` (`C:\gbt\nocon.c`, outside the tree), running
`tests/web_pool`'s four programs against their goldens:

| program | with a console | no console, before | no console, after |
|---|---|---|---|
| `pool_basic` | 1 to 2 s, matches | 103 s, matches (each drain waited `force_after`'s 30 s, then forced) | 6 s, matches |
| `pool_rolling` | 3 s, matches | killed at the 120 s bound | 11 s, matches |
| `pool_drain` | 2 s, matches | worker `code=-1`: forced, not drained | 3 s, matches (`code=0`) |
| `inherit_none` | matches | matches | matches |

**The fix** takes §32's named-event idea, with an inherited handle instead
of a name:

- `gb_child_start` gives each child an event, inheritable only for the
  launch, as the listening sockets are, and names it in `GBASIC_STOP_EVENT`.
- `gb_child_stop` signals the event as well as sending Ctrl-Break.
- A gbasic process calls `gb_stop_event_watch` first thing in `main`. It
  consumes the variable and watches the event on a thread. When the event is
  signalled, the thread does what Ctrl-Break does: the program's `SIGBREAK`
  handler (the webserver's drain) if it has one, otherwise
  `ExitProcess(STATUS_CONTROL_C_EXIT)`, the console's own default. Whichever
  arrives first, the outcome is the same.

A child that is not gbasic and has no console hears neither, as before.

Still green on Windows after the change: `run_web_pool` (pool_drain and
drain_app), `run_process_lifetime`, `run_process`, and `run_windows_suite`.
The last holds the Windows stop tiers in `tests/windows/process_start.bas`,
including `ping` refusing the polite stop.

Without a console each worker gets one of its own, and the runs above are
slower than with one (6 s against 1 s). That was measured, not explained.

### What is NOT verified

- A real Windows service: the launcher gives no console, but it is not the
  service control manager, a session 0 process, or a service account.
- Socket inheritance behind a non-IFS LSP (§33), on purpose.

### The full sweep after these changes (2026-11-14)

`tests/run_all.sh` on Windows, the tree above uncommitted: **163 passed, 44
failed, 26 skipped by name, 2 manual**, 233 suites in 10,561 s. The last
whole sweep (§35's predecessors) ran 159 suites; most of the 74 since came
in with merges from master and had never run on Windows.

`run_gsql_sql` passed. `run_gsql_module` failed `lost` and `lifetime`, alone
as well as in the sweep, and **so did the same suite built from 4866e943 in a
separate worktree**, so these two changes did not cause it. In `lifetime` the
owner went when the program that started it exited while a second program
still used it (the second failed `[LOST]` here, and timed out at 4866e943),
and the runner did not find the owner by its command line in either. It
passed whole at §34's measurement.

**Both were the runner, fixed in `tests/run_gsql_module.sh`:**

- **`lifetime`.** The runner waits for "ready" and then "first" in the two
  programs' stdout, which goes to a file and is block-buffered. Neither line
  appeared until its program exited, so each 200-turn loop ran to its end.
  Under MSYS2, where every `grep` and `sleep` starts a process, a loop took
  36 s (traced with timestamps on stderr: the starter was ready at +1 s, the
  gate touched at +73 s). The starter's `timeout 60` killed it while it
  waited, and killing it took its owner down with it, so the second program
  saw `[LOST]`. Run without `timeout`, the same two programs passed. The two
  runs now pass `--line-buffered`. The owner did not go early on a normal
  exit.
- **`lost`.** gbasic.exe is given the work directory as Windows spells it,
  and the owner's command line holds `C:/msys64/tmp/...`, while
  `find_owners` looked for `--gsql-owner /tmp/...`. It now accepts either
  spelling (`cygpath -m`). The unfound fixture and owner had been left
  running, since MSYS's `kill -9` does not reach a native process: four
  pairs after these runs, ended by hand.

Why §34 passed was not established. A faster machine at the time would have
put the two loops under 60 s, but that was not measured. After the fix:
`run_gsql_module` passes on Windows (161 s; `privatetmp` and valgrind skip)
and on Linux (WSL).

The other failures, read from their first FAIL lines only, not each
investigated:

- **Paths.** A runner hands `/tmp/...` to gbasic.exe or Python, which read
  it as `C:\tmp` (or the reverse): `xlsx`, `book_gaps`, `smtp`, `string_nul`,
  `xml_sign`, `zip`, `sqlite`, `exact_decimal`, `relocatable`, `csv`.
- **Symlinks** need Developer Mode (error 1314): `intake`, `scratch`,
  `alias`, `path_split`, `metadata` (also FIFOs).
- **Unix facilities**: `/proc` (`core`), `os.statvfs` (`disk_space`), IANA
  zones through `TZ` (`dates`, `utc_clock`), a broken pipe's status
  (`stderr`), Python's non-blocking stdin (`stdin_lines`), stack size
  (`try_decode`), SIGTERM giving 143 (`gbasic_site`).
- **No Qt in this build**, where the suite runs a fixture instead of
  skipping: `qt_ask`, `qt_context`, `qt_cookbook`, `qt_examples`, `qt_icon`,
  `qt_panes`, `qt_wheel`.
- **Timing under the sweep's load**: `gsql_owner`'s `churn` (above) and
  `busygone` (2,347 ms, passing alone), `file_stream`'s control, `net`'s TLS
  drip, `mcp` and `tools` (a second client).
- Not yet classified: `repl`, `bag_smoke`, `doc_examples` (2 stale
  exemptions), `library_scope` (`retrieval` refused: no PostgreSQL),
  `limitations`, `nap_fs`, `read_at`, `source_comments`.

## 37. Qt on Windows (2026-11-14)

MSYS2's `mingw-w64-ucrt-x86_64-qt6-base` 6.11.2 and `qt6-svg`, with
`python-pillow` for the pixel tiers. KSyntaxHighlighting is not installed.

### The build

- **Opt-in, by the environment: `WINDOWS_QT=1 make`.** Without it the Windows
  build has no Qt, as before, and gbasic.exe needs nothing beside it. An
  environment switch rather than only `make QT_AVAILABLE=1`, because every Qt
  suite runs `make` itself: the first sweep's plain `make` rebuilt gbasic.exe
  without Qt, and every suite skipped while reporting success.
- **Qt is the one dynamic library** (LGPL-3). `-static` becomes `-Wl,-Bstatic`
  for everything else and `-Wl,-Bdynamic` for Qt. libstdc++, libgcc and
  winpthread go dynamic too, since Qt's own DLLs need them and one C++ runtime
  is safer than two. Such a gbasic.exe imports Qt6Core, Qt6Gui, Qt6Widgets,
  Qt6Svg, libstdc++-6, libgcc_s_seh-1 and libwinpthread-1 beside Windows' own
  DLLs: 21,163,300 bytes unstripped. It needs Qt's DLLs and plugins beside it
  to run outside MSYS2 (`windeployqt`), which is NOT done or measured.
- The Makefile looked for `moc`, which is `moc.exe` here.
- `<windows.h>` defines `near` as an empty macro, and `qt.c` names variables
  `near`; it is undefined there.

### The display question without fork

`gb_qt_can_display` asks Qt in a forked child, because Qt cannot report a
missing display without aborting. On Windows the child is the same
executable run again with `GBASIC_QT_PROBE=1` in its own environment block,
inheriting only a handle to NUL. The backend's static initializer sees the
variable, constructs a QGuiApplication and exits, before `main`.

- **First version: an argument (`--qt-probe`) read by gbasic's `main`.** A test
  probe linking the backend (tests/qt/*_probe.cpp) is not gbasic, so it ran
  itself as a probe, which ran itself, until each suite's 60 s bound.
- **Qt6Gui.dll says "no Qt platform plugin could be initialized" with
  MessageBoxW**, past any message handler. The box appeared on the desktop
  from a hidden process, once per test, and the child and its parent waited
  on it for ever. Found by the user, not by a suite. The child now holds a
  WH_CBT hook on its thread and exits with "no" when a dialog-class window
  (`#32770`) is about to be created; a fatal message that is only printed is
  caught by a message handler, and Windows' crash dialogs are off. After it:
  no usable platform answers false in 0.7 s; offscreen and the desktop answer
  true.

### A use-after-free in `gb_qt_blocks_set`, on every platform

When a block's content changed, the old block was deleted but its pointer
stayed in `m_blocks`. The cursor moves that follow make the document lay
itself out, and `extraFor` read every block in `m_blocks`, the freed one
included. `tests/qt/blocks_probe.cpp` segfaulted in 21 runs of 30 on Windows
(backtrace: `extraFor` <- `blockBoundingRect` <- `gb_qt_blocks_set`); glibc's
heap had hidden it on Linux. A replaced block now leaves `m_blocks` before it
is freed, and the leftovers are freed only after `m_blocks` holds the new
set. After it: 0 crashes in 30 runs, 20 checks, and `run_qt_notebook` passed
three times running. Not run under valgrind or on Linux with Qt (WSL has no
Qt).

### The harness

- **No display.** Linux suites unset DISPLAY and its relatives, but Windows
  always has a desktop, so the window opened anyway. `gb_no_display`
  (tests/build_has.sh) is now the one way to run without one. On Windows it
  names a platform plugin that does not exist, which is what makes Qt fail to
  start. It does not reproduce a real session without a desktop (a service in
  session 0).
- **pgrep and pkill do not exist in MSYS2**, and the suites tolerate a missing
  one by design. So `run_qt_dialog`'s fixture, holding a modal dialog,
  outlived the suite and locked gbasic.exe against the next build, and the
  check that it had gone passed without looking. tests/portable.sh supplies
  both on Windows (`-f PATTERN` only), through Win32_Process and taskkill.
- **`run_qt_dialog`'s control lost a race.** The fixture raised its dialog
  0.4 s after publishing its port, and the suite's polling for the port under
  MSYS2 took longer, so "the server answers with no dialog up" asked while one
  was up. The fixture now raises it once it has answered the first `/ping`.

### Results

Every Qt suite, Windows, offscreen: **all 28 `run_qt_*` suites pass bar
`run_qt_loop`**, plus `run_window`, `run_gui_parse`, `run_handle_methods`,
`run_capabilities` and `run_library_tiers`. The cookbook ran 75 recipe checks,
and every example in examples/qt ran in check mode and degraded with a
sentence with no display. `run_qt_notebook` failed once on the crash above,
before the fix.

Skipped, each saying so:

- `run_qt_loop`: its probe (tests/qt/qt_loop.cpp) is POSIX (fork and poll), and
  the script looks for moc only in Linux paths. The loop question it asks is
  NOT measured on Windows. The modal and dialog suites measure the arrangement
  the backend ships: gBASIC's sources served while Qt holds the thread.
- Everything needing KSyntaxHighlighting (colouring, the cookbook's
  `09_code_editor`).
- valgrind (none on Windows).

### What is NOT verified

- A Qt gbasic.exe run outside MSYS2, with Qt's DLLs deployed beside it.
- gBASIC Studio on Windows.
- Linux with these changes and Qt. WSL here has no Qt; the Linux paths of
  `gb_no_display` and the fixture are unchanged in what they do, and the
  backend's Windows code is under `_WIN32`. The `gb_qt_blocks_set` fix is on
  every platform and was not run on Linux.
- On Linux without Qt, `run_qt_examples` fails on `theme.bas` (exit 1), at
  HEAD as well; not investigated.
## 38. Measured again before the Windows release work (2026-12-08)

**Read with §32-§37:** the counts below are of `master` WITHOUT this branch's
port (the windows-port branch, §32-§37, had not been merged and no note said
so); they were taken the day it was found and merged. Most of what is "left"
here is what §32-§37 did.

`./tools/cross-build-windows.sh` with Ubuntu's mingw gcc 13 (MSVCRT): **67
errors** on 0a3c0162 plus this change. Two corrections first, each of which
had inflated the count:

- **The probe dropped every `HAVE_*`.** It passes `CFLAGS` on make's command
  line, which replaces the Makefile's `CFLAGS += -DHAVE_X=0|1`; `#if HAVE_X`
  read 0 either way, but code using one as a value (`--modules`' table) was
  "undeclared". The probe now defines each switch the Makefile defines (every
  optional module 0, `GBASIC_GSQL=1`, `GBASIC_TERM=0`). 116 → 102.
- **`near` and `far` are macros in `minwindef.h`**, defined to nothing, so the
  tree's did-you-mean variable `const char *near = gb_nearest_word(...)` lost
  its name: all 30 of `ui.c`'s errors and more of `eval.c`'s.
  `include/posix_compat.h` undefines both after `winsock2.h`. 102 → 67.

The probe also **builds in a copy of the tree now** (the tracked files and any
new unignored ones, under its temp directory). It ran `make` in the checkout
and its scrub deleted `src/*.o`, `./gbasic` and `libgbasic.a`, which, run
during a gate, pulled the binary out from under the suites (2026-12-08).
`CROSS_LOG=FILE` keeps the compiler's log.

What remains, by file:

| file | errors | causes |
|---|---|---|
| `src/gsql/owner.c` | 28 | Unix sockets (`sockaddr_un`), `fcntl` (`F_GETFL`/`F_SETFL`/`F_SETFD`, `FD_CLOEXEC`, `O_NONBLOCK`), `SIGKILL`/`SIGPIPE`/`SIGALRM`, `nfds_t`, `_SC_NPROCESSORS_ONLN`, `mkdir`'s arity |
| `src/modules/net.c` | 17 | `sockaddr_un`, `SOCK_CLOEXEC`, `SHUT_WR`, `MSG_TRUNC`, `recvmsg`/`iovec` for datagrams |
| `src/eval.c` | 14 | `TokenType` is also an enumerator of winnt.h's `TOKEN_INFORMATION_CLASS`, so `TokenType ahead = ...` in `--check`'s scan does not parse (the `near` kind of collision); `process.start`'s `limits: { memory }` sets `RLIMIT_DATA`/`RLIMIT_CORE` in the forked child, POSIX code with no guard |
| `src/gsql/client.c` | 4 | `WNOHANG`, `MSG_NOSIGNAL`, `F_SETFD` |
| `src/gsql/lsm.c` | 2 | `TIME_UTC` (MSVCRT; UCRT has it) |

**Later the same day, 67 → 53:** `eval.c` compiles. The lexer's enum has a tag,
`enum GbTokenType`, which eval.c's two `--check` scans write, since a tag is
out of the enumerator's reach; and `process_launch`'s `setrlimit` block is
POSIX-only behind `#ifndef _WIN32`, Windows refusing `limits:` before any
launch as it already did. Left: `owner.c` 28, `net.c` 17, `client.c` 4,
`lsm.c` 2 (`TIME_UTC`, MSVCRT's alone: UCRT, the Windows build's, has it).

Still a compile, not a link and not a run: §5 and the sockets-are-not-fds
caveat stand. The baseline file records MSYS2's gcc 16 (UCRT), which this
machine does not have, so the ratchet compares nothing here.

## 39. The merge, built and run on Windows (2026-12-08, night)

`windows-port` merged with a month of `master` (§32-§37 met the 1.0 sweep, the
compiler, `--build`, forked readers, process.exec, the terminal backend):
branch `windows-merge`. Native MSYS2 UCRT64 gcc 16.2 on the win11 VM: **builds
with no warning**; modules built: gsql, sqlite, odbc, xml, xlsx, zip, tls,
crypto, password_hash (libcurl, Qt, LLVM, libpq and LDAP not installed in that
MSYS2 yet, so webclient/http/smtp, ui, compile, pg and ldap are left out).

What master's month needed on Windows, each now in the branch:
- forked readers are POSIX-only: `reader_start` answers 0 ("the owner answers
  it"), `reader_main`/`reader_note` exist only on POSIX, `waitpid` and each
  `SIGKILL` guarded; run_gsql_owner's readers tier skips there;
- `--build` runs its compiler with `_spawnvp`; the profiler waits with `Sleep`;
  `environ` is declared only where stdlib.h does not; delete uses `stat`;
- process.run's `input:` (refused on Windows) is a delete-on-close temporary
  file the child inherits as its stdin;
- `gsql.dump` replaces its file with `gb_rename_replace` (Windows' `rename`
  refuses an existing name);
- a zone refusal's buffer fits its Windows sentence (gcc 16 warned);
- in the tests: `.ok` for process.run's renamed field, the second owner's
  client closed first (it ends by its linger), the wait tier skipping where
  python has no fcntl.

Measured on the VM at `GATE_TIME_SCALE=2` (it is slower than this machine:
churn's 800 opens had 2 past the 2 s bound at 1, none at 2):
run_windows_suite, run_process, run_gsql_sql, run_gsql_module, run_websocket,
run_web_pool **pass**; run_gsql_owner passes but for **paths** (2 mismatches:
a database reached through a symlink is refused as "can be written by other
users", and so did not reach the same owner -- the runtime directory's ACL
check against what MSYS's `ln -s` made); run_net passes but for **tls client
drip**. Both open; neither measured further tonight.

## 40. `--build` on Windows: one .exe (2026-12-09)

MSYS2 UCRT64 with LLVM 22.1.8 (pacman), libcurl over Schannel
(tools/build-curl-windows.sh) and Qt 6.11 (`WINDOWS_QT=1`): gbasic.exe builds
with no warning and every module but pg and ldap. LLVM is opened with
LoadLibrary (src/jit.c), so the JIT (`GBASIC_COMPILE=all`) and `--build` both
work natively.

**Qt only when used** (Matthew's ruling the same day): a program that declares
no window and calls nothing `ui.` links `libgbasic-noqt.a` and every library
statically. Measured: `plain.bas` built to **one 22 MB .exe whose imports are
Windows' own DLLs only** (KERNEL32, USER32, ADVAPI32, WS2_32, bcrypt, CRYPT32,
Secur32, IPHLPAPI, ODBC32 and the UCRT's api-ms-win-crt-*), run from a bare
cmd.exe with only C:\Windows\System32 on the path: `plain windows`, exit 0.
A program that opens a window links the full runtime and needs Qt's DLLs (and
MSYS2's libgcc/libstdc++/winpthread, which Qt's own need) beside it: copying
them there at `--build` is not done yet. Nor is the build tools' optional MSIX
package (docs/aot_windows_design.md §5): `--build` here used MSYS2's gcc and LLVM.

## 41. A window program carried, and run_aot on Windows (2026-12-09, night)

**A window program goes wherever it goes.** `--build` of a program that opens
a window reads its .exe's import tables (ordinary and delay-loaded) and copies
each DLL that is not Windows' own beside it, then the DLLs those import, from
beside gbasic.exe (an installed one) or a folder on PATH (MSYS2's bin); Qt's
plugins go in the folders Qt looks in beside an application
(platforms\qwindows.dll, the modern Windows style, svg/jpeg/gif/ico image
formats, the svg icon engine), from beside gbasic.exe or the plugin folder
gbasic was built against (`qtpaths6 --plugin-dir`). Measured: 35 files; the
program, run with PATH holding only C:\Windows\System32 and C:\Windows, opened
its window and printed (run_aot's qt tier). Qt printed
`SetProcessDpiAwarenessContext() failed: Access is denied` on stderr there and
for gbasic.exe itself; the manifests set no DPI awareness, so it is taken to be
the SSH session's (no desktop), NOT yet seen at the VM's own desktop.

**The package does the same.** tools/build-msix.sh, when gbasic.exe imports
Qt, stages the same closure and plugins in bin\ (39 MB packed, 95 MB staged),
where `--build` then finds them. tools/make-notices.sh covers the closure too:
Qt and 18 libraries Qt needs (ICU, HarfBuzz, FreeType, GLib, libintl,
libiconv, ...) are now in packaging/windows/notices.manifest, 31 components
in all. The staged gbasic.exe ran a window program with only Windows' folders
on PATH. Signing the test package failed over SSH (the self-signed
certificate's import into the user's store, 0x80090010): to be run at the
desktop.

**A built program re-run as itself.** Spawn and a G-SQL owner run the program
again with argv[0] `gbasic-internal` (include/gb_aot.h); on Windows that first
word was taken for the file to run, so a built program's actor never started
(and spawned again, 4,400 lines of refusals) and its G-SQL owner "could not be
run (error 2)". The file run is now named apart from argv[0]
(`win_launch_ex`'s `app`, CreateProcessA's lpApplicationName in the G-SQL
client).

**A built program reads UTF-8.** gbasic.exe's manifest sets the UTF-8 code
page, but a built program carried none: writing `π.txt` made `Ï€.txt`, where
gbasic.exe running the same program made the right name. Every program
`--build` makes now links gbasic-program.res.o (src/program.manifest, installed
beside libgbasic.a); run_aot's manifest tier, with removing it as the control.

**run_aot on Windows, natively: PASS** (every tier but valgrind; the glibc
fmod check skipped as not Windows' question). Its own fixes: the .exe suffix
and C:/ paths, libgbasic-noqt.a made FIRST (every tier before qt linked a
stale one, which hid the G-SQL fix above -- true on Linux too), and the
licenses tier checking the package's layout (`--licenses` now also reads
`..\licenses\THIRD-PARTY-NOTICES.txt`, where the MSIX puts it).

**At the desktop (Matthew, 2026-12-10):** the window program opened and
printed `closed` with no other line, so the DPI-awareness warning above is the
SSH session's. The package installed (0.12.0.0) and `gbasic --version` said
Good BASIC; installing over SSH is refused (0x80070005), so installs are the
desktop's.

## 42. The build tools: CLANG64, an optional package, `--build` from an install (2026-12-10)

**The toolchain is MSYS2's CLANG64** (docs/aot_windows_design.md §7): clang,
lld, libc++, the mingw-w64 runtime and UCRT, with Qt, LLVM and the static
libraries built by it, every piece the build tools carry under a permissive
licence. gbasic.exe builds there with no warning and the UCRT64 build's
modules; run_aot, run_windows_suite, run_process and run_gsql_module pass.

**The build tools are an MSIX optional package, gBASIC.BuildTools**
(Matthew's ruling (b), 2026-12-08), made by `MSIX_PACKAGE=tools
tools/build-msix.sh`: tools/build-msix-tools.sh stages what two traced builds
read (45 files: the mingw-w64 runtime, compiler-rt, libunwind, Windows' import
libraries, the static libraries, gBASIC's runtime; a window adds libc++ and
Qt's import libraries), clang.exe and ld.lld.exe with their DLLs (LLVM's), and
clang's headers, then builds both programs with the stage ALONE (PATH only
Windows' folders) and runs them. 295 MB staged, **93 MB packed**; gBASIC's own
package is 39 MB. Notices: the eight LLVM-project packages (Apache-2.0 WITH
LLVM-exception) and libffi (MIT) added; no GPL code in either package.

**gbasic.exe finds them** (`gb_build_tools_dir`: GBASIC_BUILD_TOOLS, else
GetCurrentPackageInfo(PACKAGE_FILTER_OPTIONAL) naming gBASIC.BuildTools): the
compiler, the runtime, a link library named by its build-machine path, and
LLVM's DLL (looked for beside gbasic.exe and in the tools before the build
machine's path, by a backslashed path, since LOAD_WITH_ALTERED_SEARCH_PATH is
undefined for '/': error 126 until then).

**From the installed packages, at the desktop (Matthew, 2026-12-10):**
`gbasic --build C:\Users\matth\hello_window.bas -o hello` in a plain cmd.exe
made hello.exe (26 MB, 26 DLLs and plugins beside it), which opened its window.
The first try failed: `_spawnvp` joins arguments UNQUOTED, and the tools under
C:\Program Files\WindowsApps reached clang as `C:/Program` and `Files/...`.
Each argument is now quoted as the C runtime splits them; run_aot's manifest
tier builds in a folder with a space (failing on the unfixed build, the
control). Defender flagged neither the installed gbasic.exe nor the program.

**Defender and the dev build:** the unsigned CLANG64 gbasic.exe in the tree
was quarantined as `Trojan:Win32/Bearfoos.B!ml` while run_gsql_module had it
start its G-SQL owner; that folder is excluded on the VM (Matthew's choice).
About twenty programs run_aot built elsewhere were not flagged.

**Also found:** main.o kept the --build link lists it was compiled with
(`.aotlink-stamp` now, every platform); `--build` assumed the output ended in
.exe, which the linker adds only to a name with no extension.

**Left for Windows 1.0:** the remaining Windows suites under CLANG64; the G-SQL
paths and TLS drip tiers; `--build` without the tools saying how to get them;
release signing (Azure) of both packages.

## 43. The whole suite on Windows: a capability census (2026-12-11)

**Every suite run on Windows, one at a time, under CLANG64 at 1d827849**
(`GATE_TIME_SCALE=2`, the VM being slower than the host). This is the first
time gBASIC's whole suite has been run there, so it is the first number of its
kind, and it is a number about THE SUITE as much as about Windows.

| pass | fail | excluded | total |
|---|---|---|---|
| 222 | 62 | 6 | 290 |
| **233** | **51** | 6 | 290 |

The second row is after the day's fixes below. The six excluded are
`run_all` (the runner), the two `MANUAL` suites and the three opt-in ones
(`run_aot_clean`, `run_postgres`, `run_gbasic_site_postgres`).

**What cleared 11 suites was two lines, not a dozen edits.** 247 of the 289
suites take their scratch directory from `mktemp -d`, which on MSYS answers
`/tmp/tmp.XXXXXX` -- a path only MSYS knows, being its own mount of
`C:\msys64\tmp`. A suite then WRITES THAT PATH INTO A FIXTURE'S SOURCE, where
no tool can convert it, and `gbasic.exe`, a native Windows program with no
mount table, cannot find the file. It surfaced as "permissions could not read
/tmp/...", "SQLite connection failed: unable to open database file",
"xlsx.open: cannot read ...", and in `run_exact_decimal` as **"an exact
integer parameter lost a digit"**, which was nothing of the sort. MSYS's own
tools read the `C:/...` form too, so `tests/portable.sh` points `TMPDIR` at it
and `mktemp -d` answers a path both sides understand. Beside it,
`PYTHONUTF8=1`, because Python reads text in the locale's encoding and on
Windows that is a code page: `tests/make_deps_check.py` died on every object
AND ON ITS OWN TWO CONTROLS, so the suite whose whole job is to catch a stale
object was, on Windows, catching nothing.

Cleared by those two: run_csv, run_exact_decimal, run_nap_fs, run_string_nul,
run_xlsx, run_shapes, run_repl, run_source_sections (git installed in MSYS2
too -- the gate needs it for its own stamps), run_alias, run_make_deps and
**run_net**, which closes "tls client drip", one of the two items section 39
left open.

### 43.1 What is fully available on Windows

Measured, not assumed: the interpreter, the compiler and `--build` (section
40-42), G-SQL's storage, SQL, table, owner and module layers, sqlite, ODBC,
xml, xlsx, zip, webclient, http, smtp's wire, tls, crypto, password_hash, Qt
and the `ui` module, the REPL and its line editor, actors, the web server and
its worker pool, exact numbers and decimals, money, vectors, columns, frames,
shapes, regex, the profiler's counting, `--doc`, `--explain`, `--check`,
`--licenses`, and the whole of `run_aot`. 233 suites' worth.

Three asked of the platform directly, because a suite's complaint suggested
otherwise and was wrong:

- **Named time zones work.** `zone_offset(now(), "Asia/Kolkata")` answers
  `5 hours 30 minutes` and `"America/New_York"` `-5 hours`. What does NOT work
  is `TZ` in the environment overriding the system zone -- with
  `TZ=Asia/Kolkata` the `local` zone still answers `-5 hours`. That is how
  run_dates and run_utc_clock vary the zone, so they fail; the CAPABILITY is
  whole.
- **A temporary file is private.** `permissions()` reports `0666` because
  `_wstat` synthesises the mode, but `icacls` on what `temp_file` made says
  `laphopper\matth:(F)` and NOTHING else, where an ordinary file in the same
  folder grants `BUILTIN\Users:(RX)` and `Authenticated Users:(M)`.
  `gb_make_temp_file` creates it with an owner-only DACL
  (`D:P(A;;FA;;;<SID>)`). run_scratch asserts the mode bits, so it fails
  while the property it is about holds.
- **`--doc` answers.** run_self_doc's coverage tier passes (267 builtins,
  every one with an entry) and `--doc abs` and `--doc gsql.query` print their
  entries; only its python oracle disagrees.

### 43.2 Genuine handicaps

- **No terminal.** `GBASIC_TERM=0` on Windows: `--modules` says
  `term  left out  a POSIX system (the Windows console is not yet built)`,
  `term.can("screen")` answers false and `term.open()` refuses by name --
  "the Windows console is the next increment (docs/tui_design.md section 7)".
  So `docs/tui_design.md`'s whole surface, and the terminal `ui` backend, are
  absent. The console APIs are the equivalent and the work is scoped already.
- **No `--kernel`.** `src/kernel.c`'s Windows `kernel_main` prints "not
  available on Windows yet" and returns 2. It is pipes, `poll`, pthreads and
  signals; the pipes and threads have Windows forms (and winpthread is
  already linked under CLANG64), so this is implementable, not impossible.
  **It is what gBASIC Studio's live notebook session speaks.**
- **No `process.exec`.** Raises "not available on Windows yet". Windows has no
  exec that keeps the pid, which is the property run_process_exec measures, so
  the verb cannot be given its POSIX meaning there.
- **No forked G-SQL readers.** `fork` is the mechanism; the owner answers
  every read instead, so correctness is unaffected and only read parallelism
  is lost.
- **`chmod` sets only the read-only bit**, and `permissions().executable`,
  `.owner`, `.owner_name`, `.group` are `unknown` -- honest answers for a
  model Windows does not have. `owner_name` is the one of these with a clean
  Windows answer (`GetSecurityInfo` + `LookupAccountSid`).
- **A broken stdout does not end the program.** `gbasic prog.bas | head -2`
  runs the program to completion on Windows (measured: exit 0) where SIGPIPE
  ends it on POSIX.
- **No memory checker.** Every valgrind tier skips, saying so. Dr. Memory is
  the nearest equivalent and nothing in the tree speaks to it.
- **No KSyntaxHighlighting** (`-DHAVE_KSYNTAX=0`), so a Qt `source` widget has
  no highlighting; and **no libpq or OpenLDAP**, so `pg`, `ldap` and
  `stdlib/retrieval.bas` are out of the build.

### 43.3 The one gBASIC bug the sweep found

**A G-SQL database cannot be opened through a symlinked path on Windows.**
`gsql_socket_path` asks `gs_dir_trust(db)` whether anybody else could put a
socket in the database directory, and on a symlink it answers 2 -- "can be
written by other users" -- so the open is refused MISUSE.

Measured with a C probe calling gBASIC's own two calls on a directory and on a
symlink to it (`MSYS=winsymlinks:nativestrict`, so the link is real):

```
<the real directory>        identity: vol 866555cc index 0019000000014b7c
                            trust: owner <us>, 1 ACE (ours)           -> verdict 0
<a symlink to it>           identity: vol 866555cc index 0019000000014b7c
                            trust: owner <us>, 5 ACEs, S-1-5-11 mask 0x001301bf -> verdict 2
```

`CreateFileA` FOLLOWS the reparse point -- the file index is identical, so
`gs_dir_identity` is right -- but `GetNamedSecurityInfoA` does NOT: it returned
the link's own descriptor, inherited from the parent folder, with
`Authenticated Users` holding write access. On POSIX the same check reads
`stat()`, which follows the link, which is why only Windows fails.

The fix is to ask the handle rather than the name: `GetSecurityInfo` on the
handle `gs_dir_identity` already opens, or resolve first with
`GetFinalPathNameByHandleW` (`gb_realpath` already uses it). Small, and no
behaviour changes on POSIX. **Not made yet: it is a change to product
behaviour and Matthew sees the evidence first.**

### 43.4 Harness faults, and the classes they fall into

Five were fixed today: the `TMPDIR` and `PYTHONUTF8` lines above,
`make_deps_check.py` reading sources as bytes, run_alias's symlink tier behind
`premise_real_symlink` (which tests/premise.sh defined and NO suite used), and
run_portable's shim list, which four tiers wrote out by hand and which
therefore called MSYS2's pgrep shim a defect on the one platform it was
written for.

The classes left:

- **A `file:line:column:` prefix stripped by colon** breaks on `C:/...`, so a
  message that matches exactly is reported as a mismatch. run_vectors'
  "got" and "want" are character-identical after the prefix.
  run_qbasic_diagnostics, run_conditional and probably run_time_given are the
  same shape.
- **A premise Windows cannot build, reported as a failure rather than a skip**:
  an RSS meter (`/proc/self/status`, so run_file_stream's control "cannot tell
  flat from proportional"), `ulimit` (exit 127 in run_limitations,
  run_same_value, run_try_decode), a FIFO, `/proc`, `/dev/shm`, a pty
  (python's `pty` module is POSIX-only: run_gsql_shell, run_stdin_lines,
  run_kernel's driver), `os.statvfs` (run_disk_space's oracle), and pid 1
  (run_resolve's fixture calls `process.alive(1)`, so 18 becomes 15).
- **A path written as MSYS spells it** where gBASIC reports Windows'
  (run_relocatable wants `/c/Users/...`, gets `C:/Users/...`), and the 15
  suites that do not source `tests/portable.sh` and so miss the `TMPDIR` line
  when run standalone (run_smtp and run_sqlite failed exactly that way).
- **A tier whose premise command fails under `set -e`, so the suite ends with
  NO FAIL line at all** -- run_glob, run_webclient and run_bag_smoke each stop
  mid-tier printing nothing. The tree treats a silent red as worse than a red.
- **Windows' own limits on the harness**: the command line is 32,767
  characters, so run_source_comments' corpus tier dies with "Argument list too
  long"; and a directory that is a live process's cwd cannot be deleted, which
  is run_doc_examples' "Device or resource busy".
- **Fixture filenames built out of tier titles** (run_ui_vocabulary): "Qt's
  name for an option is refused, naming the word.bas" cannot be created.
- A shell syntax error that only triggers there (run_web_swagger, line 132).

### 43.5 Still unknown, and what to ask next

Each of these was looked at and not settled; the next step is named.

| suite | what was seen | next |
|---|---|---|
| run_tools | `webserver response id does not match a pending request` inside the pooled server, twice | run_web_pool passes, so compare the two arrangements |
| run_mcp | streamable: "two workers served the one session: got 1, want 2" | whether one worker took both requests, or the session is not shared |
| run_check | the 5 expected `undefined function` lines missing, though `--check` prints all 5 with the right lines and columns | the suite's extraction into calls.got |
| run_xml_sign | openssl "Could not open file or uri" for a pem it had just written; `not_before` equals `not_after` | whether the certificate generation failed first |
| run_zip | `could not read .../w/case_2/m_2`, while write_test.bas passes 19 checks | the fixture's own member paths |
| run_path_split | exit 127, and `same_path by hand` differing in one case | the missing tool, then that one case |
| run_profile | "json names" and "signal" | signals are POSIX; json names is not obviously so |
| run_library_depth | one file under two GBASIC_PATH spellings was not one match | path identity on Windows |
| run_ui_notebook, run_ui_source | floors unmet; `-DHAVE_KSYNTAX=0` explains the source editor's | split the highlighting tiers from the rest |
| run_read_at, run_book_gaps, run_glob | a FAIL with no tier line, or a silent stop | find the first failing command |

### 43.6 What would make Windows first-class

In order: the trust-check fix (small); `--kernel` (moderate, and Studio needs
it); the terminal (large, scoped as increment 2); a broken stdout ending the
program (small); `owner_name` (small). Then the harness classes above, which
are most of the 51 and none of which are about gBASIC.

## 44. §43's census acted on: two product changes and eight harness classes (2026-12-11, night)

Matthew's go-ahead for the two product changes §43 held back, and then the
harness work. Every claim below is a measurement made on the win11 VM under
CLANG64 with a probe written for it; where a measurement CORRECTED §43, the
correction is named.

### 44.1 A G-SQL database opens through a symlink to its directory

The fix is the one §43.3 proposed: `gs_dir_trust` reads the security
descriptor through the handle `gs_dir_identity` already opens, not by name.

The control is what makes it evidence. A probe computed this function's
verdict BOTH ways on one pair of directories -- a database directory
`temp_dir` had made owner-only, and a symlink to it in MSYS's `/tmp`, which
grants Authenticated Users:

```
...\gbasic-4765b18295ebcfc4   by name:   verdict 0      by handle: verdict 0
...\linkdir                   by name:   verdict 2  <-  by handle: verdict 0
```

Verdict 2 is the refusal. A G-SQL database in that directory then answered
`rows=1` through the link as it does by its real path.

**The first attempt at the control measured nothing**, which is worth
recording: a link made beside an ordinary `mkdir` directory under the user
profile answers verdict 0 BOTH ways, because the link and the target inherit
the same ACEs. The fault needs the pair -- the database's own directory not
writable by others and the link's parent writable -- so run_gsql_module's new
`linked` tier builds exactly that pair with `temp_dir`, and skips where
`ln -s` makes no link.

### 44.2 A broken stdout ends the program

`gbasic prog | head -3` did all 20,000 iterations on Windows and then its own
work after the loop. It now ends with status 13 -- SIGPIPE's number, since no
Windows process can die by a signal -- and the four cases measured together:

```
stdout cut:  rc=13  the statement after the loop did NOT run
stderr cut:  rc=0   the program went on and printed `out`   (unchanged)
to a file:   rc=0   20000 lines, the work after the loop done
| head -3:   three lines, then it stops
```

**The condition is measured, not translated.** A probe writing to a pipe whose
read end the launcher had closed reports `errno EINVAL (22)` -- NOT EPIPE --
and `GetLastError ERROR_NO_DATA (232)`, at the `fwrite` unbuffered and at the
flush buffered. EINVAL is too general a code to end a program on and
GetLastError is clobbered by any call in between, so the test is "stdout's
error flag is set and stdout is a pipe": a write to a pipe does not fail while
its reader lives, because a full pipe blocks.

### 44.3 Who owns a file

`permissions(f).owner_name`, `group_name` and `process.self().user` answer
now, from the security descriptor through `LookupAccountSid`:
`LAPHOPPER\matth`. The IDS STAY UNKNOWN and deliberately -- an account there
is a SID, not a number -- which is the rule `executable` already follows.

`process.self().user` takes this process's token through the SAME call rather
than `GetUserNameW`, which answers the bare `matth` where the descriptor says
the qualified name: two spellings of one account would break the thing a
program actually asks, whether the file in front of it is its own.
run_book_gaps holds all three to PowerShell's `Get-Acl`.

### 44.4 The premise probes, and the one that was vacuous

`premise_stack_limit` asked whether `( ulimit -s N )` SUCCEEDED. MSYS2's bash
answers 0 to `ulimit -s 65536` and `ulimit -s` still reads 2032 afterwards; a
child bash reads 2032 too, and a gBASIC fixture recursed exactly as deep at
2 MB as at 8 MB. So the probe said yes on the one platform it exists for, and
four suites went past it and failed for the wrong reason (run_limitations and
run_same_value with exit 127, run_try_decode with the cap not biting). It
reads the limit back now, and takes the size the tier is about.

Two probes added, each for a premise Windows cannot build at all:
`premise_pty` (python3's `pty` is POSIX-only and absent there, so repl_pty.py,
term/drive.py, ui_tui's live tiers and the G-SQL shell's prompts cannot be
driven -- ConPTY is Windows' own answer and nothing here speaks it yet) and
`premise_statvfs` (absent too, and disk_space()'s oracle cannot be the call
under test).

And run_portable's own tripwire was too loose: it wanted `premise.sh` to
appear SOMEWHERE in a suite that calls a probe, and a comment satisfied it --
a line written in this very session passed the check while the file sourced
nothing, and the guard died with "premise_rss_meter: command not found", which
`if !` reads as "cannot". It wants the `.`/`source` command now, and found
run_gsql_shell in the same state immediately.

### 44.5 §43.4's classes, closed

- **The colon class.** Eight strippers in seven suites cut `file:line:column: `
  with `[^:]*`, which stops at a drive letter. Each takes a colon as part of
  the path when a separator follows it -- a drive spelling and nothing else,
  since a message's own `: ` is followed by a space.
- **TMPDIR, which was the real cause of more than it looked.** Sixty-four
  suites did not source portable.sh, so run standalone they handed the
  interpreter MSYS's `/tmp/...`, which a native gbasic.exe cannot open.
  **This CORRECTS §43.4's last bullet**: run_ui_vocabulary's two failures were
  not filenames built out of tier titles -- the fixture path was
  `/tmp/tmp.xp54vkRahv/....bas: No such file or directory`, a path gBASIC
  could not open, with the title merely in it.
- **run_relocatable's one path**: gBASIC names a path as Windows spells it and
  `pwd` as MSYS does, so two spellings of one path read as a mismatch.
  Converted with cygpath, the same seam portable.sh uses.
- **A command line has a length.** run_source_comments' corpus tier passed
  1,883 paths -- about 56,000 characters -- where Windows allows 32,767. Now
  through `xargs -s 30000`: 1,883 files, 71,823 checks, as before.
- **A live process's cwd cannot be deleted on Windows.** run_doc_examples
  deleted and remade one scratch directory per page; it takes a fresh one per
  page now, and the tree goes at EXIT where nothing is waiting on it.
- **A bash parse error that is real, and not where it looked.** `grep -qi
  "^content-length: $(wc -c <$f)"$'\r'"\?$"` is "unexpected EOF while looking
  for matching `)'" under MSYS2's bash 5.3.20 -- reproduced on its own line,
  on both greps of that shape. The length goes in a variable and `tr` takes
  the CR off. No other site in tests/ or tools/ mixes the two forms in one
  word.
- **run_scratch asked for mode bits where there are none.** `stat -c %a` reads
  what `_wstat` synthesises (0644/0755), and the tier read that as "a secret
  written to it is readable". It is not: gBASIC writes the privacy as an
  owner-only DACL. The tier asserts THAT now, and it is the stronger check --
  every entry in the access list must name this account, SYSTEM or the
  Administrators, each of which can reach any file anyway, and nothing else.
- **A pid space is a fact about the machine.** tests/resolve/builtins.bas
  called `process.alive(1)`; pid 1 is init on Linux and nothing on Windows, so
  the total was 15 where the suite wanted 18. It asks about its own pid now,
  read once outside the loop so the loop still makes one native call a pass.

### 44.6 What is still open

The silent-stop class is diagnosed but not closed: a trace on the VM shows
run_glob ending inside its symlink tier (`./gbasic link.bas odd` returning
non-zero, `set -e` ending the suite with no line printed) and run_webclient
ending just after its downgrade tier's `mktemp` -- which was an MSYS `/tmp`
path, so 44.5's TMPDIR class may already have closed it. Both need the fresh
sweep's stderr. The §43.5 unknowns are unchanged pending that sweep, except
that run_book_gaps' and run_resolve's entries are answered above.

Worth considering after this: every suite that runs under `set -e` reports
WHERE it stopped. The gate already reports the suite as FAIL(1), so detection
is not the gap -- diagnosis is, and today it cost hours.

## 45. `--kernel` on Windows, and two defects found by reading for it (2026-12-11, night)

### 45.1 `--kernel` is no longer refused

It printed "not available on Windows yet" and returned 2, which is what
§43.2 recorded as the second genuine handicap and what Studio's live session
needs. docs/kernel_design.md §5 is the account; in short, everything in the
protocol is portable and four mechanisms were not: asking a pipe what it
holds (`PeekNamedPipe`), waiting on one (a peek and a 1 ms nap, since WSAPoll
takes sockets only), a stream that collects bytes in memory (`tmpfile`, there
being no `open_memstream`), and a child's inherited output (`SetStdHandle`
after each `dup2`, because `dup2` moves a C-runtime descriptor and a child
inherits the process's STD HANDLES).

**The wake channel is a loopback socket pair on both platforms**, and that is
the decision the port turned on: between chunks the kernel hands the event
loop a descriptor to watch, the loop waits in `poll`, and on Windows that is
`WSAPoll`, which does not poll a pipe at all. `src/modules/net.c` had already
met this for the resolver's wake and answered it the same way.

**One mechanism is weaker there, and `sleep` is not.** On POSIX the interrupt
sets the session's flag and then sends `SIGUSR2` to make a SLEEPING call return
at once; Windows has no such signal. A chunk that is running stops at its next
statement as it does on POSIX, and `sleep` stops at once too since 2026-12-12
-- it goes in 50 ms slices there and looks at the flag between them, keeping
`elapsed >= requested` because each slice subtracts what it asked for rather
than what it took. What is still weaker is a read or a wait blocked inside a
module, which an interrupt reaches when that call returns. The `interrupt`
reply is accurate in every case, because it waits on the chunk's own
bookkeeping.

**Ctrl-Break is the interrupt there, ruled 2026-12-12** ("CTRL-BREAK on windows
sounds fine"). There is no SIGINT to send from outside -- `CTRL_C_EVENT`
reaches every process sharing a console, a test driver included -- while
`CTRL_BREAK_EVENT` goes to one process group and arrives as SIGBREAK. The
kernel claims SIGBREAK **as each chunk starts** rather than once at start-up,
because a `server` block installs its drain on the same signal and
`gb_on_signal` holds one handler per signal: installed once, a cell that
started a server would take the key from every later cell in silence. So the
running chunk always owns it, and between chunks the server's drain does, which
is the only thing running then. run_kernel's driver sends each platform's own
signal and measures the same behaviour on both (docs/kernel_design.md §5).

`tests/run_platform.sh` now syntax-checks `src/kernel.c` against real
`windows.h` with the cross-compiler, as it has long done for
`src/platform_win32.c`: the Windows half is in no build on a Linux machine,
so without that tier it would rot until somebody tried the port.

### 45.2 The profiler wrote a path an editor could not open

`--profile=FILE.json` answers each row's file twice: as the report shows it,
and absolute, for an editor to open. "Absolute" was `path[0] == '/'`, so on
Windows `C:/Users/m/p.bas` was read as RELATIVE and the working directory was
written in front of it:

```
"path": "C:/Users/m/C:/Users/m/p.bas"
```

`path_is_absolute` is the question, and it has known `C:/`, `C:\` and a UNC
share since the path builtins were written. This is §43.5's run_profile "json
names" row, answered.

### 45.3 A glob pattern that is absolute in Windows' spelling matched nothing

Found by reading, not by a failing test, and worth more than the test it now
has. `glob_split_pattern` refuses a pattern beginning with `/`, saying so, and
its own comment explains why: in ETL a pattern usually arrives from
configuration, and "matched nothing" is indistinguishable from a quiet day.
`C:/data/*.csv` was not refused. It split into the segments `C:`, `data` and
`*.csv`, and the walk looked for a directory literally named `C:` under the one
it was given -- so `files(d, "C:/data/*.csv")` on Windows answered an empty
list, quietly, which is the exact outcome that refusal exists to prevent.

It asks `path_is_absolute` now and the message names both forms. run_glob
pins it by asking the INTERPRETER whether that spelling is absolute here
(`is_absolute_path("C:/data")`) rather than asking `uname`, because on POSIX
`C:` is an ordinary directory name and the same pattern is a legal relative
one -- so the refusal is required exactly where the spelling means what it
says.

**Still open, and a decision rather than a defect**: a pattern is split on `/`
only, so `data\*.csv` on Windows is one literal segment and matches nothing,
quietly. Accepting `\` as a separator there would be friendlier; refusing it
would at least be loud. Both change what the language takes, so neither was
done.

## 46. Where Windows stands after the night's work (2026-12-11)

§43.6 listed five things that would make Windows first-class. Four are done:
the trust-check fix (§44.1), a broken stdout ending the program (§44.2),
`owner_name` (§44.3) and `--kernel` (§45.1). **The terminal is the one left,
and Matthew ruled on 2026-12-12 that it ships in 1.0** ("I would like term") --
so it is work, not a documented absence. It is also the one piece that needs a
session at the VM's desktop rather than over SSH, because a console backend has
to be driven in a real console to be seen. The plan is docs/tui_design.md §7.1
(the brief, written 2026-11-20) and §7.2, which re-checks that brief against
today's tree and answers the open question it ends on -- the event loop's wait
on a console handle -- with the shape `--kernel` measured on Windows the day
before: a reader thread and a loopback socket pair, so nothing in the loop
changes.

What a Windows gBASIC user still cannot do, as of tonight:

1. Use the `term` module -- a full-screen terminal program. `term.can()`
   answers false and `term.open` refuses, naming it. The `ui` module's
   terminal backend rests on the same layer, so a `window` drawn in cells is
   out too; Qt windows work. **Ruled 2026-12-12: this ships in 1.0**
   (tui_design §7.2), so it is the one item on this list with a date against
   it rather than a decision.
2. `process.exec` -- become another program in place. The Windows equivalent
   is not an exec at all; it is CreateProcess plus a wait, which changes the
   pid and so changes what a supervisor sees.
3. Have G-SQL fork readers for a parallel scan. Reads are served by the owner
   in slices, which is correct and slower.
4. Set mode bits with `chmod`: only the read-only attribute moves, and the
   call says what it dropped. Privacy IS available -- a temp file and a temp
   directory get an owner-only DACL -- and `permissions()` answers the owner
   and group by name (§44.3), but never a numeric id, because an account there
   is a SID.
5. Measure memory with valgrind or anything like it, so no memory claim is
   checked on Windows.
6. Use `pg`, `ldap` or KSyntaxHighlighting, which are not in the Windows
   build: no PostgreSQL module, no directory bind, and a `source` part with no
   highlighter.
7. Interrupt a kernel chunk that is SLEEPING at the instant it is asked
   (§45.1); it stops when the sleep ends.

What is left to do, in order, for Windows to be a first-class 1.0 platform:

1. The fresh sweep that includes tonight's fixes, and whatever it still shows.
   §43.5's unknowns are the list to close: run_tools and run_mcp (a pooled
   server's response ids), run_xml_sign (a certificate the suite writes and
   openssl then cannot open -- the `<(...)` process substitution is the first
   thing to measure), run_ui_notebook and run_ui_source (a build with no
   KSyntaxHighlighting), and the silent stops in run_glob and run_webclient,
   which the gate now names (§45's commit) even when a suite prints nothing.
2. The terminal increment, at the desktop.
3. The `.appinstaller` installed and tested at the desktop, and both packages
   signed.
4. Then the decisions that are Matthew's and not mine: whether `process.exec`
   gets a Windows form or is documented as a platform difference; whether a
   glob pattern may use `\` as its separator; whether `pg`, `ldap` and the
   highlighter belong in the Windows build; and whether Windows needs a
   memory-checking story at all before 1.0. (Ctrl-Break as the kernel's
   interrupt was ruled yes on 2026-12-12 and is built.)

## 47. The packages installed and tested at the desktop (2026-12-12)

A Claude session at the VM's desktop did what SSH cannot: MSIX installs are
refused over SSH (`0x80070005`), so §42's install was Matthew's by hand and the
`.appinstaller` path had never been exercised at all. Its report is
`C:\Users\matth\msix-test\msix-report.md` on the VM. What it measured:

- `packaging/msix/check-installed.ps1` against the existing install: **11 ok, 0
  failures** (the installed `gbasic` alias, a library load, an actor,
  `process.run`, the LSP over a framed request, a write).
- `tools/build-appinstaller.sh` with no `APPINSTALLER_BASE`, which is the local
  form written for exactly this test: 1,225 bytes, its own read-back checks
  passing.
- **Both packages removed, then installed from the `.appinstaller`**:
  succeeded in 13 s, and it brought in BOTH `gBASIC.gbasic` and
  `gBASIC.BuildTools`, with the main package listing the tools among its
  dependencies. `check-installed.ps1` again: 0 failures.
- `gbasic --build` **from the installed packages**, with `GBASIC_PATH` and
  `GBASIC_BUILD_TOOLS` unset, in a folder whose name holds a space: a console
  program (finance, money, an actor) built in ~3 s and ran; `examples/ui/
  orders.bas` built in ~2 s with 33 Qt DLLs and plugins placed beside it (37
  files, 127 MB), passed `orders.exe check`, and at the desktop put up its
  window and closed with status 0.

That is the shipping path working end to end for the first time, from a package
file to a built GUI executable.

### 47.1 Removing the build tools removes gBASIC — and the finding is incomplete

`Remove-AppxPackage gBASIC.BuildTools...` took the main package with it, twice
(event 855's `removePackageList` naming both). The report concluded that a user
who wants the 93 MB back cannot drop only the tools.

**Read against Microsoft's own documentation, that conclusion does not follow
yet, and the next measurement is named.** "Optional packages and related set
authoring" says a related set is NOT what `uap3:MainPackageDependency` makes:

> "A related set consists of a main package and an optional package that are
> tightly coupled via metadata that is specified in the .appxbundle or
> .msixbundle file of the main package."

gBASIC ships plain `.msix` files with no bundle and no `Bundle.Mapping.txt`, so
these two are a main package and an optional package and **not** a related set.
And the documented ways to remove an optional package are neither of the ones
tried:

> "Users can go into their Settings app and remove the optional packages.
> Similarly, developers can use the RemoveOptionalPackageAsync to remove a list
> of optional packages."

`Remove-AppxPackage` on an optional package is not described there at all. So
what has been measured is that the UNDOCUMENTED route takes both; **Settings >
Apps and `RemoveOptionalPackagesAsync` are untested**, and either may do what a
user wants. Whether the answer then needs a packaging change or a sentence in
the install notes is Matthew's call; the measurement comes first.

### 47.2 `--build` without the tools: the message exists and was SUPPRESSED

With the main package alone, `--build` said:

```
--build: cc: No such file or directory
hello.bas: not built: compiling its image failed
```

§42 listed "`--build` without the tools saying how to get them" as open, and the
report read this as that item still being open. It is not: the sentence was
written for Matthew's ruling (b) of 2026-12-08 and is in `src/main.c`,

> `--build needs gBASIC's build tools, which are not installed: install the
> "gBASIC build tools" package (gbasic-build-tools-<version>-x64.msix) beside
> gBASIC, or name a compiler in CC`

printed only when all three of these hold: the spawn failed with `ENOENT`, `CC`
is empty, and `gb_build_tools_dir()` answers 0. So something made one of them
false, and **a suppressed diagnostic is a worse defect than a missing one**,
because the code looks right.

One of the two ways that can happen was visible from here and is fixed:
`gb_build_tools_dir` answered 1 for a `GBASIC_BUILD_TOOLS` naming a directory
that is not there, which both sends `--build` after a compiler that cannot
exist and replaces the helpful sentence with the generic one. A named directory
that is not there is now none, as the header always promised.

The other way is `CC` being set in that shell. That needs the two values from
the session that saw it — `echo "[$CC]"` and `echo "[$GBASIC_BUILD_TOOLS]"` in
the shell where the main package stood alone — and until then this is not
closed.

### 47.3 The App Installer dialog, as a user meets it

Read through UI Automation with both packages uninstalled, then Matthew clicked
Install (2026-12-12, 13:00:59; the Add finished 13 s later, both packages
installed, `check-installed.ps1` 0 failures, `--build` working from cmd):

```
Install gBASIC (Good BASIC)?
Publisher: gBASIC Test Build
Version: 0.12.0.0
Source: ...\gbasic-0.12.0-x64.msix
Capabilities:
  * Uses all system resources
The following app(s) will also be installed:
  gBASIC build tools
  Publisher: gBASIC Test Build
By installing, you agree that this app will automatically check for and install updates.
[Install] [Cancel]  About
```

Every line of that traces to something we wrote, and two of them are decisions
rather than facts:

- **"Uses all system resources"** is how Windows renders `runFullTrust`, which
  a desktop-bridge console program must declare. Expected, and not negotiable
  for an interpreter that runs other programs.
- **"The following app(s) will also be installed: gBASIC build tools"** comes
  from `<OptionalPackages>` in the `.appinstaller`, **and the dialog offers no
  box to leave it out**. So by this route the 93 MB optional package is not
  optional: it is announced, and installed. Taken with 47.1 -- where the one
  removal route tried took the main package with it -- "optional" currently
  means "always installed, and removable only by a route nobody has measured".

  **Ruled 2026-12-12 (Matthew): keep both.** The `.appinstaller` is the
  everything-works front door and `--build` works the moment it finishes. That
  makes the LEAN PATH the thing that must be documented, since it is the only
  way to 39 MB: the plain `gbasic-<version>-x64.msix` installed on its own,
  measured working, with the tools package added later if ever -- which
  `--build` itself names. README's platform paragraph and
  docs/aot_windows_design.md §9 now say so.
- **"By installing, you agree that this app will automatically check for and
  install updates"** comes from `<UpdateSettings><OnLaunch
  HoursBetweenUpdateChecks="24"/>`. On a local-path install it buys nothing
  (`Get-AppxPackageAutoUpdateSettings` printed nothing, there being no https
  base to check); on a release it is the mechanism that keeps an installed
  gBASIC current. The consent sentence is the price of having it at all.

### 47.4 What is still not measured

- ~~Whether the build tools can be removed on their own~~ **MEASURED
  2026-12-12, and the answer is no: uninstalling the build tools from
  Settings > Apps uninstalls gBASIC too**, exactly as `Remove-AppxPackage`
  did. So both routes a user has take the main package with them, and the
  93 MB the front door installs can be given back only by uninstalling
  everything and reinstalling the plain `.msix` alone. **This was the
  unmeasured risk named in the "keep both" ruling of the same day, and it has
  come back the unfavourable way**, so the ruling rests on a fact it did not
  have. Matthew's to revisit.

  One experiment could still change it, and it is cheap: install the main
  package ALONE and add the tools afterwards with `Add-AppxPackage` (route C,
  already measured as working), then remove the tools from Settings. The
  install from the `.appinstaller` reports the tools among the MAIN package's
  `Dependencies`, so the coupling may be something that route registers rather
  than a property of an optional package -- in which case "optional" means
  something after all, by the separate-install path, and the documentation can
  say which path keeps the choice.
- **Why `--build`'s helpful message was suppressed** in the one case that saw
  it (47.2): `echo "[$CC]"` and `echo "[$GBASIC_BUILD_TOOLS]"` in the shell
  where the main package stood alone. One of the two possible causes is fixed;
  this would say whether it was the one.

No https base, no Azure release signing, and no `.gbas` file association: all
three are Matthew's decisions, and the manifest deliberately declares no file
type today.

## 48. The three suites the terminal session flagged, measured (2026-12-13)

It reported run_net, run_doc_examples and run_core as "probably unrelated to
this work, but I didn't run them on unchanged code". All three reproduce on
pushed master with none of its patches, so it was right. Two are fixed; the
third is localised and open.

### 48.1 run_core asked the SHELL a question about the PROGRAM

`[ -r /proc/version ]` is true in an MSYS2 shell, which gives its own
processes a `/proc`, while the native `gbasic.exe` cannot open the file at all
-- so the tier ran and failed saying gBASIC could not read it, which is a fact
about the shell's `/proc` and not about reading a file whose `st_size` is 0.
The guard runs its probe through `./gbasic` now.

**This is the third time the same mistake has been found in a week**, after
`premise_stack_limit`'s two drafts (§44.4, and the read-back correction of
2026-12-12). The rule it keeps teaching: **a premise must be demonstrated by
the thing that will do the work** -- not by the shell, and not by the command's
exit status.

### 48.2 An example in the reference could not run where gBASIC runs

`docs/reference.md`'s inline-modifier section read `/etc/hostname`. That is not
a harness problem: run_doc_examples' run tier failed on Windows, and so would
any reader who copied the line. It writes its own file and measures that now,
which shows the modifier twice and needs nothing of the machine.

### 48.3 `tls client drip`: all 10 MiB arrive and the close_notify does not

Measured, and the measurement was worth making before theorising. Three runs
on Windows: the drip tier fails **every** time, while the client-certificate
check ("got reset, want tls_failed") failed **once in three** -- so they are
two different things, a defect and a race, and only the first is deterministic.

The oracle was made to say how far it got, because an exception escaping
`check_drip` could not tell "all 10 MiB and then no close_notify" from
"stopped after 9", which are different defects. With that:

```
FAIL drip: 10485760 of 10485760 bytes arrived, then the connection ended with
     no close_notify (SSLEOFError)
```

So the writable-driven write path is correct to the last byte; **only the
final `close_notify` is missing**, and only there -- the `flood` tier, which
writes the same 10 MiB in ONE call, ends with a close_notify on Windows.

What is already in place, and reads correctly:

- `net_tls_close_notify` exists for exactly this case, and its comment names
  it: "behind a slow reader the kernel's buffer is still full when the queue
  has drained into it: the shutdown was refused for want of room, never
  retried, and the peer saw a truncation instead of an end (tls_peer's drip on
  Windows, whose send buffer is smaller)". It sets `tls_notify_wait` and
  answers 0.
- The loop asks for `POLLOUT` while `tls_notify_wait` is set
  (`net_collect_fds`).
- The retry site is `s->closing && s->out.len == 0 && s->open` in the service
  walk, re-evaluated every iteration.
- A closing socket still counts as live (`net_socket_live` tests `s->open`),
  so the loop does not end under it.

So the parts are all there and the dynamics are wrong, which reading cannot
settle. **Instrumented on Windows** (a trace under `GBASIC_NET_TRACE`, since
removed), and it answered two of the three questions at once:

```
[trace] retry site reached (closing, out empty, open)
[trace] close_notify: SSL_shutdown -> 0, error 5 (want_write=0)
```

and `asking POLLOUT for a close_notify that is waiting` appears **zero** times.
So the retry site IS reached, `SSL_shutdown` is called exactly once for that
connection, it answers **0**, and the deferral path has never once run -- which
also means §33's "asking the loop for POLLOUT until then" has never executed on
any platform.

**A hypothesis tried and DISPROVED, recorded so nobody spends the hour again.**
OpenSSL documents 0 as "the shutdown is not yet finished; call SSL_shutdown()
again", so calling again on 0 looked like the fix. Built and run three times on
Windows: **the drip tier fails identically**, every byte delivered and no
close_notify. And on reflection the original code is right on its own terms --
0 means our alert was sent and the peer's has not arrived, and a graceful close
here deliberately does not wait for theirs -- so the change was reverted rather
than left as churn in the networking code.

**A second hypothesis tried and DISPROVED.** `shutdown(SHUT_WR)` before
`closesocket`, after the alert is written -- the documented way to say "nothing
more will be sent, flush what is queued and finish", where `closesocket` alone
may drop the tail. Built and run three times on Windows: **identical failure**,
every byte delivered and no close_notify. Reverted.

**A FOURTH HYPOTHESIS TRIED AND DISPROVED (2026-12-16).** Windows discarding a
queued send when the process ends: the drip closes at the very end with the
kernel buffer congested behind a slow reader, which is exactly what `flood` --
the tier that DOES get its close_notify -- never does, so process exit was the
one thing distinguishing them. The fixture was made to hold the process three
seconds past `c.close()`. **The drip tier fails identically**, every byte
arriving and no close_notify. So the alert is not lost to exit timing, and
`SO_LINGER` is not the fix.

What that leaves is a contradiction worth stating for whoever takes this next.
TCP is ordered, so an alert written to the socket before the FIN must arrive
before the FIN -- and the peer reports reading the FIN with no alert
(`SSLEOFError`). Every byte of payload arrives, the process is still alive, and
`SSL_shutdown` answers 0, which OpenSSL documents as "the close_notify was
sent". Those cannot all be true. Either the alert never reached the socket
despite that return, or it reached a buffer that was not flushed into the
stream. The next step is therefore to watch the WIRE rather than the API --
the bytes on the connection, not what libssl says about them -- because every
hypothesis tried so far has been about the API's account of itself, and four
of them have been wrong.

**And a third eliminated by reading**: the alert does not sit in a memory BIO
that nobody pumps. `net_tls_attach` uses `SSL_set_fd`, so libssl writes
straight to the socket, and the payload proves that path works.

So, as it stands: libssl reports the alert written (`SSL_shutdown` answers 0
once, at the retry site), it writes to the same descriptor the 10 MiB went
through, every one of those bytes arrives, `shutdown` before the close does not
help, and the peer still sees a truncation. Three explanations are gone and the
defect is unmoved.

**The next instrument, named precisely so the next session does not repeat the
above.** Right after that `SSL_shutdown` returns 0, log three things together:
`ERR_error_string(ERR_get_error(), ...)`, `WSAGetLastError()`, and whether a
plain one-byte `send()` on that descriptor succeeds at that moment. The trace
already written showed `SSL_get_error(ssl, 0)` answering 5
(`SSL_ERROR_SYSCALL`), which the documentation says is not meaningful for a
return of 0 -- but `SSL_ERROR_SYSCALL` with 0 has historically meant "an EOF was
observed", and if that is what libssl thinks, the alert was never written at all
and the whole reading above is wrong at its first step. That is the thing to
settle, and it is one build away.

**Reproducing it on Linux would be worth more than another round trip**: the
difference is a send buffer small enough that the alert queues behind the
payload, and Windows' is smaller. A knob to shrink `SO_SNDBUF` on a gBASIC
socket would put this whole investigation under valgrind and strace, where it
belongs. gBASIC exposes none today.

The racy client-certificate check is deliberately NOT being widened to accept
`reset`: an assertion loosened to fit a flake is how a real regression gets
through later. What it is about -- whether a fatal alert or an RST reaches the
client first when a handshake is refused -- wants its own measurement.

## 49. The first pull-based sweep, and what its 29 failures were (2026-12-14)

The VM now has GitHub access of its own (one key, named rather than copied: an
account key already registered, reached through `core.sshCommand`), so the
sweep `git fetch` + `git reset --hard origin/master` instead of applying a diff
generated and copied by hand. There is no longer a step where the VM could be
testing something other than what is pushed, and the first line of its log says
which commit it is on and whether the tree is clean.

**The measurement, at `7dd1e371`, `GATE_TIME_SCALE=2`, clean pull and a build
with no warnings: 255 passed, 29 failed, of 284 suites.** That is the real
post-`term` number, and it replaces a list the terminal session had already
invalidated.

Of the 29, **seventeen were the harness**: the suite failed, or stopped with
nothing printed, for a reason that was about the machine and not about gBASIC.
All seventeen are fixed. Twelve remain, and they are listed at the end because
they are questions rather than defects-of-ours-to-fix-today.

### 49.1 A class: python3 on Windows writes CRLF

Measured, not assumed: `python3 -I -c 'print("abs\tLINE")'` gives
`L I N E \r \n` through a pipe and into a file alike. `read -r` keeps that CR,
and command substitution keeps it on every line but the last.

Two suites failed for it, and **both read as serious product defects that were
not there**:

- `run_self_doc` reported that `--doc` prints no entry line for any of 266
  builtins, and has no entry at all for 120 module verbs. Asked by hand on the
  VM, before anything was changed: `--doc abs` and `--doc gsql.query` answer in
  full, and `src/doc_index.h` is 315 KB there. The oracle compared
  `"$line\r"` with `grep -qxF`, which asks for an exact line; the module tier
  passed `--doc "gsql.backup<CR>"`.
- `run_check` reported five `--check` diagnostics MISSING. Every one of the
  thirteen lines differed by its CR, `diff` made one hunk of 13 against 13, and
  `head -8` of that showed the `---`, the `+++`, the `@@` and the first five
  removed lines. **A diagnosis that shows one side of a diff is worse than
  none**; the excerpt is wider now.

There are about forty other sites in `tests/` that capture python3's stdout
without stripping CR. They did not fail this sweep, which means only that their
comparisons tolerate it -- not that they are right. A tree-wide pass is worth
scoping; the tripwire that would catch it is not obvious, since whether a CR
matters depends on what the comparison is.

### 49.2 Nine premises the machine cannot build

Each failed where it should have skipped and said so, which is the shape
`tests/premise.sh` exists to stop.

| Suite | What was asked | What was wrong |
| --- | --- | --- |
| `run_metadata` | mode bits | eight checks asserted a mode's VALUE; `_wstat` synthesises one (0444 read-only, else 0666) and `chmod` applies only the owner write bit. The fixture asks the file now, and where the mode is a synthesis it asserts the write bit -- the half `chmod` really applies -- and `executable` is asserted to be `unknown`, which is the documented answer (§27, §28, §44.3) |
| `run_path_split`, `run_glob` | a real symlink | where `ln -s` copies, `link.bas` is a second COPY whose folder holds no `conf/spec.txt`, so the tier reported that `program_file` does not follow a link |
| `run_intake` | a second filesystem | said FAIL where its own comment three lines above said SKIP. It asks `run_nap_fs`'s question now -- a DIFFERENT DEVICE, not "is it tmpfs", which a bind mount would have passed while measuring a same-filesystem move |
| `run_vectors` | a peak-RSS meter | `command -v python3` said yes and the tier used python's `resource`, which is POSIX-only; it asks the meter it uses now, which is not the question `premise_rss_meter` answers |
| `run_watch_scope` | 100 ms of work | **it failed for the machine being FAST**: 20,000 calls took 75 ms, under the floor a ratio needs. The size is found rather than pinned now (it was pinned once already, on 2026-11-20, for the same reason) |
| `run_process_exec` | `execve` | all eight tiers failed quoting the same refusal back. `build_has` has an `exec` probe now, naming a command that cannot exist so nothing is ever replaced |
| `run_gsql_readers` | `fork` | five failures all saying "no reader was forked" about a design decision (`reader_start` answers 0; the owner serves every read, sliced) |
| `run_install_script` | a POSIX install | its subject does not exist here: the Windows install is the MSIX. Skipped whole, because its install tier relinks `./gbasic` for a scratch prefix |
| `run_profile` (json) | a file named `a "q" <0x01>ü.bas` | NTFS forbids `"` and every control character, so the `cp` did not happen, nothing was profiled, and the checker failed on a .json that was never written |

### 49.3 Six more, each its own fact about the machine

- **`run_read_at` passed every line it printed and exited 1.** MSYS2 ships its
  own `/usr/bin/strace` -- a different tool, tracing Cygwin DLL calls rather
  than system calls -- and it answers 0 to `strace -o /dev/null true`, so the
  gate opened and the real `-f -e trace=openat,fsync` invocation was refused,
  ending the suite under `set -e`. **The probe takes the flags the tier needs
  now**, which is §48.1's rule again: a premise must be demonstrated by the
  thing that will do the work.
- **`run_source_comments`: a fix for one Windows limit failed on another.**
  §44.5 set `xargs -s 30000` for the 32,767-character command line; MSYS2's
  xargs refuses that number ("should be <= 25377"). With no `-s`, xargs batches
  to the limit IT knows about, which is the question `-s` was guessing at.
- **`run_library_scope`:** a library whose own `load` names a module this binary
  lacks is refused at its first line, and the tier read that as the library
  being broken (`stdlib/retrieval.bas` loads `pg`). Not about Windows: `make
  LIBPQ_AVAILABLE=0` does it here.
- **`run_time_given`** pinned libcurl's connect wording, which differs by
  backend: Schannel says `127.0.0.1:1` where this one says `127.0.0.1 port 1`.
  Normalised, as the millisecond count and "Couldn't"/"Could not" already were.
- **`run_ui_find`, and four siblings latently:** warning 2115 has TWO wordings
  -- "built without KSyntaxHighlighting" and "asked for the `X` syntax
  definition and none is installed" -- and the filter had one.
- **`run_xml_sign` hid why it failed.** Three generation steps sent openssl's
  stderr to `/dev/null`, so a certificate that was never written became a
  failure four steps later, reported in openssl's words about URI schemes
  (a true sentence about nothing: with the file absent, openssl falls back to a
  store loader and reads `C:` as a URI scheme). Every step names itself now.
  And the P-256 parameters came from `ec:<(openssl ecparam ...)` -- a
  `/dev/fd/63` path a native Windows openssl cannot open at all.
- **`run_glob` and `run_path_split` both stopped with nothing printed**, which
  §44.6 could diagnose only by tracing the run. Two of run_glob's ten `gbasic`
  invocations lacked the `|| true` the other eight carry; `env -i` in
  run_path_split's datadir tier takes PATH with it, leaving `gbasic.exe` unable
  to find its DLLs (exit 127, and `FAIL(127)` was the only clue). **Detection
  was never the gap. Diagnosis was**, and §44.6 said so a session early.

### 49.4 The twelve that remain, and what each is

Three are platform semantics that want a ruling, not a patch:

1. **`run_dates`, `run_utc_clock`: `TZ` does not move the system zone.** UTC,
   Asia/Kolkata and America/New_York all report the same offset there. §14 is
   not wrong -- NAMED zones work through ICU -- but the SYSTEM zone comes from
   Windows' own setting and the environment variable is ignored. The suites run
   one program under five `TZ` settings, which is a premise Windows cannot
   build; the probe that would tell the two causes apart (named zones work,
   `TZ` has no effect) is writable and not yet written.
2. **`run_gbasic_site`: SIGTERM gives exit 143 where the suite wants 0.** No
   Windows process can die by a signal, so a graceful shutdown on a termination
   request is a product question: does a gBASIC server on Windows get one?
3. **`run_book_gaps`' command line** is answered above -- fixed by asserting
   both ways -- but the underlying gap stands: `process.info().command` is read
   from `/proc/<pid>/cmdline` under `#ifdef __linux__`, so Windows, macOS and
   the BSDs all answer `unknown`. Whether Windows should learn to answer it
   (`NtQueryInformationProcess`) is Matthew's call.

Four are candidate defects, each with a specific symptom:

4. **`run_tools`, `run_mcp`: `webserver response id does not match a pending
   request`**, and "two workers served the one session" got 1 where 2 was
   wanted. Both are the worker pool, and both look real.
5. **`run_web_tls`: a client certificate the CA signed is REFUSED** over
   Schannel (`mtls_require`). The neighbouring negative tiers pass, so it is
   not the whole mTLS path.
6. **`run_ui_source`** exits 1 where it should warn, and the warning does not
   name the part.
7. **`run_ui_notebook`**: one column off by one in the hover tier (`column 3:
   got 4, want 3`), which on Qt may be font metrics rather than a defect -- the
   fixture positions a pointer by pixel.

And five are known or unexamined: `run_net`'s drip (§48.3, instrument named),
`run_ui_tui` (368 s and the largest, unread), and the remainder of
`run_ui_find`/`run_ui_notebook`/`run_profile`'s Windows halves, which this
session's fixes should settle or re-report at the next sweep.

**Nothing in §49 was pushed on 2026-12-14**: the day's allowance went to the
five commits of that morning. The fixes are committed and gated, waiting.


## 50. Matthew's rulings on the seven open platform questions (2026-12-15)

The seven questions §46 and §49.4 left to him were brought as one batch with a
recommendation and a consequence each. He ruled on all seven. **The overarching
principle he stated, and the one to measure every later choice against: a
gBASIC business application should behave identically across supported
platforms wherever the LANGUAGE has control over that behaviour. A genuine
operating-system limitation is an acceptable platform difference provided it is
clearly documented.** And the priority: getting the permanent language
contracts right now, because adding capability later is cheap and changing
settled semantics after people have built on them is not.

Two of the seven were cheaper than §46 implied, and that was measured before he
was asked: MSYS2 packages all three "missing" modules for CLANG64
(postgresql 18.6-4, openldap 2.6.12-1, syntax-highlighting 6.30.0-1) and the
CLANG64 toolchain ships ASan runtimes (`libclang_rt.asan_dynamic-x86_64.dll.a`).

### 50.1 `process.exec` -- the refusal stays (approved as recommended)

Process-replacement semantics are preserved and NOT simulated with
CreateProcess plus a wait. The suite's load-bearing assertion is that the pid a
launcher started is the command's; CreateProcess changes it, so a supervisor, a
job object or anything watching that pid would see a different process. A
Windows "form" would keep the name and break the promise, and no test would
catch it. Remove "yet" from the diagnostic and document the `process.run`
-then-exit alternative INCLUDING its different process identity.

### 50.2 Glob separators -- accept both on Windows (my recommendation REVERSED)

I recommended refusing `\`; he ruled accept it, and the reasoning is the
general philosophy: **gBASIC should be forgiving wherever programmer intent is
unambiguous.** Windows forbids `\` in a filename and the matcher has no
backslash escape, so a `\` in a pattern there cannot mean anything else.

- `/` and `\` are both pattern separators on Windows.
- Windows separators are normalised BEFORE the existing matcher sees them, so
  the matcher itself is unchanged.
- POSIX behaviour is untouched: a literal backslash in a filename stays
  literal, because there it genuinely can be one.
- `/` is the canonical portable separator in documentation, books and examples.
- Regression tests for `/`, for `\` and for mixed separators.

This replaces the silent-empty-array failure, which was the real defect: a
pattern matching nothing is normal ("a normal Tuesday", the matcher's own
design note), so a Windows path pasted into a pattern was indistinguishable
from an ordinary empty result.

**The escaping question he asked to have raised, answered: there is a potential
conflict and it is already closed, at no cost.** A future backslash escape
(`\*` meaning a literal asterisk) WOULD collide permanently -- the same
pattern would mean different things on the two platforms for good. It is moot
because gBASIC's glob ALREADY has an escape and it is the bracket class, which
works identically everywhere. Measured 2026-12-15 on files named `star*file`,
`qm?file` and `[brack`: `*[*]*`, `*[?]*` and `*[[]*` each match exactly their
one file. So the contract to record now, while it is free, is that **the
bracket class is gBASIC's escape and `\` is never an escape in a glob
pattern.** With that written down the separator ruling forecloses nothing.

### 50.3 pg, ldap and the highlighter -- all three (approved, LDAP firmed up)

All three ship. PostgreSQL and syntax highlighting are release requirements;
LDAP is strongly desired for Active Directory in Windows business environments
and **is not to be dropped for modest package size** -- report the actual
dependency and distribution cost before ever recommending its exclusion. The
native build-and-run test stays a requirement for each.

**And an architectural constraint he added, which is the part to be careful
about:** keep the distinction between Studio, the development toolchain and a
DEPLOYED APPLICATION. A standalone application should ideally carry only the
dependencies it really needs, and syntax highlighting and editor dependencies
belong to Studio. Fine-grained dependency packaging may improve after 1.0, but
nothing now may make that unnecessarily hard later -- so the Qt-only-when-used
shape ruled on 2026-12-09 is the pattern to follow, not to undermine.

#### How they are reached, which that constraint decides (2026-12-16)

Shipping them was ruled; HOW the binary reaches them was not, and the obvious
route turns out to be the one §50.3 forbids. MSYS2 builds libpq and OpenLDAP as
DLLs only, so a link-time `-lpq` must sit after `-Wl,-Bdynamic`, with Qt. That
much is merely a link line. The consequence is not: `AOT_LDLIBS_NOQT` -- the
link `--build` uses for a program that opens no window -- strips Qt and adds
`-static`, and with `-lpq` on it there is no `libpq.a` to resolve, while
striking `-lpq` off leaves every built program with undefined `PQ*` symbols,
since `libgbasic.a`'s `eval.o` carries the pg module whether a program calls it
or not. **Every program `gbasic --build` makes would need six DLLs beside it,
batch jobs and servers included** -- precisely the "standalone application
carries only what it really needs" that this ruling protects, undone for every
application rather than improved after 1.0.

So they are **opened, not linked**: `LoadLibrary`/`dlopen` on first use, which
is what `docs/dependency_linking_design.md` already specified for these two
libraries ("libpq | dlopen", "OpenLDAP | dlopen") and what `src/jit.c` already
does for LLVM at ninety functions, taking each signature from the real header
with `__typeof__(&f)` so no prototype is written twice. libpq needs 39
functions, OpenLDAP 19. gbasic.exe stays standalone, a built program stays
standalone, the DLLs ship in the package so PostgreSQL works out of the box,
and a program that never calls `pg` carries nothing -- Qt-only-when-used,
applied to a database. The third state this creates, a build WITH pg support
whose DLL is absent at run time, refuses with its own sentence rather than the
compiled-out one.

### 50.4 Memory checking -- ASan on Windows, leaks stay Linux's (approved)

Windows ASan for the applicable C tiers, UBSan wherever supported and
practical. The aim is comparable CONFIDENCE across platforms, not identical
tools. Document precisely what is and is not checked on each platform; Linux
leak detection stays a release requirement. LeakSanitizer is not supported on
Windows, so the honest line replacing §46's "no memory claim is checked on
Windows" is: invalid accesses are checked where the tier is C, and leaks are
not checked on Windows at all.

**He also asked for something neither valgrind nor ASan gives: a SUSTAINED
WORKLOAD test, the web server above all** -- repeated allocation and
destruction of strings, arrays, records, database results and request contexts,
asserting that memory consumption STABILISES after warm-up. That catches
resource retention a leak checker cannot see, because nothing is leaked in the
allocator's sense; it is held.

### 50.5 Graceful termination -- approved, with a broader objective

The web server must have a supported orderly shutdown before 1.0. Beyond that
he wants the design to accommodate a **common, platform-independent shutdown
request**: a gBASIC application should eventually be able to learn that an
orderly shutdown was asked for without knowing the operating system's
signalling. Something conceptually equivalent to `process.stopping()` --
**review the existing language facilities before proposing any new public
API.** The design must account for POSIX SIGTERM, Windows console Ctrl-Break,
Windows console close events AND THEIR DEADLINES, the Windows Service Control
Manager's stop request, and forced termination where cleanup cannot be
guaranteed. Native Windows service hosting may be deferred if it is substantial
scope, but the architecture must accommodate it. Kernel interrupt semantics are
preserved; shutdown is bounded where required; **exit status 0 means successful
orderly termination, and a failed or incomplete shutdown must stay
distinguishable from it.**

### 50.6 `process.info(pid).command` -- guarantee self, best effort otherwise

Guaranteed for the CURRENT process on every supported platform. For another
process the existing contract stands: the command when available, `unknown`
when inaccessible or unsupported. **Linux functionality is NOT to be reduced to
achieve parity** -- which corrects the shape of my recommendation, since I had
framed narrowing as the goal rather than as the fallback. Windows has a
documented route through WMI's `Win32_Process.CommandLine` for other processes;
it is worth considering later, and neither WMI nor undocumented PEB access is
to be introduced before 1.0. Self is the immediate objective.

### 50.7 `TZ` and local time -- ICU, with an explicit precedence

Consistent zone handling through ICU on every supported platform, because
silently incorrect times in a business language carry into financial
processing, scheduling, reporting and integration. The precedence, highest
first:

1. an explicit zone given to the operation;
2. an application-level override, if supported;
3. the `TZ` environment variable;
4. the operating system's configured zone.

**Level 2 is vacant today and the recommendation is to leave it vacant for
1.0** (measured 2026-12-15: there is no `set_zone`, no application default and
no `GBASIC_TZ`). Adding one is new public API, which his own instruction under
§50.5 says to avoid until the existing facilities have been reviewed; the
precedence is therefore documented as 1 -> 3 -> 4 with level 2 RESERVED, so the
contract's shape is kept without inventing a verb.

IANA identifiers must work consistently across platforms, and an invalid
identifier -- **including ICU's unknown-zone fallback** -- must be detected
explicitly and must never silently produce a valid-looking but wrong time. For
an EXPLICIT zone that already holds, measured the same day: `zone_offset(now(),
"Not/AZone")` raises "unknown timezone 'Not/AZone' (expected an IANA name like
America/New_York, or UTC)" and exits 1. The new path is `TZ` itself, where the
rule has yet to be applied.

Regression tests required: positive and negative offsets; half-hour and
quarter-hour offsets; daylight-saving transitions BOTH ways; ambiguous and
nonexistent local times; invalid identifiers; `TZ` unset; and equal results
across platforms on equivalent zone data. Existing POSIX-style `TZ`
specifications are to be reviewed and documented so this introduces no
regression -- which is exactly where today's Windows behaviour hides, since
MSVCRT parses `UTC` but silently falls back to the system zone for an IANA
name, making `America/New_York` pass BY COINCIDENCE on a machine already at
-5 while `Asia/Kolkata` was quietly wrong (§49.4's measurement).

**Measured on 2026-12-16, and the Windows half of the contract already holds.**
Launched by `cmd.exe`, with no Cygwin shell in between, the same `gbasic.exe`
answers:

| `TZ` | `zone_offset(dt)` |
| --- | --- |
| `Asia/Kolkata` | `5 hours 30 minutes` |
| `Pacific/Chatham` | `13 hours 45 minutes` |
| `America/St_Johns` | `-2 hours -30 minutes` |
| `Not/AZone` | refused, in the wording above |

So level 3 beats level 4 on Windows, the half-hour and quarter-hour cases work
in both signs, and the invalid-identifier rule holds. `gb_localtime` resolves a
named `TZ` through ICU (`local_zone_name`, src/platform_win32.c) and has done
since the port; nothing in the product needed changing.

**What was wrong was the harness, and it was wrong in the green direction.** An
MSYS2 shell DELETES a slash-bearing `TZ` on the way to a native program --
measured by asking `gbasic.exe` itself, which received nothing for
`TZ=Asia/Kolkata` while `TZ=EST5EDT`, `TZ=HELLO` and `GBTEST=Asia/Kolkata` all
arrived intact. Cygwin owns `TZ`, honours a named zone for its own processes
(`TZ=Asia/Kolkata date` is 5:30 ahead of `TZ=UTC date`, and
`/usr/share/zoneinfo` is present, owned by `tzcode`), and strips it for a child
whose C runtime would misread an IANA name. `MSYS2_ENV_CONV_EXCL` does not
change it, that being the path-conversion switch and this not being one. With
`TZ` gone the zone tiers read the MACHINE's own zone, so `America/New_York`
passed on a machine already at -4 while `Asia/Kolkata` failed. `premise_tz_env`
(tests/premise.sh) now asks the doer, and run_utc_clock and run_dates say
precisely what was not measured.

**Still owed:** the Windows rows of the cross-platform matrix are gathered by
hand, through `cmd.exe`, rather than by the suites. Closing that needs a native
launcher in the harness -- a generated `.cmd` that sets `TZ` and invokes
`gbasic.exe` -- which brings its own argument, path and line-ending surface and
is therefore kept as separate work rather than folded into these tiers.

### 50.8 The release criteria, as he set them

**Required before 1.0:** deterministic time zone behaviour; the silent Windows
glob failure resolved; PostgreSQL on Windows; fully functional syntax
highlighting in Studio; graceful shutdown of supported web server
configurations; Windows memory safety testing where supported; clean
installation and independent runtime deployment.

**Strongly desired before 1.0:** LDAP; guaranteed self-command information;
sustained server workload testing; complete documentation of platform
differences.

**Acceptable to defer:** native Windows service hosting (unless already
promised); other-process command retrieval on Windows; Windows leak-detection
parity; fine-grained automated dependency packaging; general platform
capability discovery.

Implementation proceeds in whatever sequence minimises redundant builds and VM
sweeps. Where one of these conflicts with a documented language contract, with
an earlier architectural decision, or turns out to carry a significant
unanticipated complication, that specific issue goes back to him with a
recommendation rather than being resolved here.

## 51 The sweep at the pushed commit, and what it found (2026-12-16)

The full sweep at `207731c3` ran all 290 suites: **273 PASS, 11 FAIL, 0
timeouts, 6 excluded** -- down from 29 failures in sweep6. Eighteen of the
original twenty-nine are green, and the seventeen harness fixes of §49 held on
the real platform.

The eleven, and what each turned out to be:

| Suite | What it was |
| --- | --- |
| `run_glob` | A relative symlink target's forward slash. **Fixed and verified.** |
| `run_utc_clock` | An MSYS2 shell deletes a slash-bearing `TZ`. **Fixed and verified** (§50.7). |
| `run_dates` | The same, plus a CRLF oracle. **Fixed and verified.** |
| `run_gbasic_site` | The stop was a signal Cygwin cannot deliver, and a CRLF client behind it. **Fixed.** |
| `run_tools` | A response for a departed client ended the listener. **Fixed.** |
| `run_mcp` | The departed-client defect, and a second, separate matter below. |
| `run_web_tls` | `mtls_require`: a CA-signed client is refused. Open. |
| `run_net` | The drip tier's `close_notify` (§48.3). Open. |
| `run_ui_source` | KSyntaxHighlighting is not installed. Open, pending §50.3's module install. |
| `run_ui_notebook` | The same. Open, pending §50.3. |
| `run_ui_tui` | 375 s, unread. Open. |

### 51.1 Two findings that were not about Windows

**A response for a client that has gone ended the listener**, on every
platform. Ids come from `next_request_id` in order, so a response naming an id
below it named a real request whose client has since left -- which is ordinary
web traffic, a person pressing Stop -- while an id at or above it was never
issued. Only the second is a program mistake. The first raised, with no source
position, from the queue pump, and the server died.

On Linux a client awaiting a response is polled with `events = 0` and the close
is never seen, so only the 504 deadline reaches it; on Windows WSAPoll reports
POLLHUP for that same slot, so every disconnect reaches it. Windows exposes
routinely what Linux hides. `run_web_handler_errors` gained a `departed` tier,
confirmed red on a build without the fix.

**And a recurring harness class worth naming:** a python3 helper whose stdout a
suite compares writes CRLF on Windows, because Python's stdout is text mode.
Three measured instances in two days -- `tests/path_normal_oracle.py`,
`run_dates`' `days_between` oracle, and `tests/gbasic_site_client.py`, whose
diff showed eleven lines that looked IDENTICAL and compared unequal. Each is
fixed by naming both halves of the text I/O (`encoding=` and `newline=`), the
other half being the ANSI code page. Sixty-seven test helpers print without
naming theirs; they are NOT being edited on suspicion, because most are either
parsed loosely or not run here, and the sweep is the instrument that finds the
ones that bite.

### 51.2 The worker pool is concurrent on Windows; the mcp tier's proxy is not

`run_mcp`'s streamable tier called up to 500 times waiting for two different
workers to answer within one session, and on Windows all 500 went to the same
one. That reads like "the second worker never accepts", which would mean
`workers: N` buys no concurrency there -- a 1.0 matter, not a test matter. It is
not what is happening. `run_web_pool` cannot settle it either way, because
`pool_basic` only checks that two workers STARTED, never that more than one
serves.

**Measured with the pool worker's own gate-blocked `/slow` route**: park a
request in one worker, then ask for a fast one.

| | a second request, while the first is parked |
| --- | --- |
| Linux | answered in 14 ms |
| win11 | answered in 140 ms |

Both workers accept on both platforms. What differs is the distribution of
SERIAL calls: Windows hands each connection to whichever acceptor is ready, and
across 500 fast calls in a row that is always the same one. The operating
system never promised otherwise, so the tier was asserting something it could
not require, and failing on a correct build.

The fixture now reports one worker as UNMEASURED rather than wrong, saying so in
those words; every other check in it is unchanged, and a worker-local session
table is still caught wherever two workers do answer.

**Owed: a deterministic form of the claim.** The claim is that a session is a
signed id with no server-side table, checked by whichever worker gets the
request. Killing the serving worker is out -- its identity in that fixture is
`sh`'s `$PPID`, not a pid Windows can be told to end -- and aiming a parked
request at a NAMED worker needs coordination the client cannot do alone. The
shape that fits is a restart: the same signed session, presented to a server
process that has never seen it, must still be accepted. That is the no-table
claim itself and needs no distribution at all.

### 51.3 A path packed into a colon lost its drive letter (2026-12-16)

`run_ldap` had never run on Windows before this day -- `ldap` was never built
there -- and its first run reported *"the plain mock directory started"* with an
EMPTY stderr printed beneath it as the cause. That is the shape of a mock killed
before it could speak, so that is what I went looking for, and it is not what
happened. Run by hand the mock answered `ready 53691` in under a second,
foreground and backgrounded; `openssl req` made its certificate, because
`tests/portable.sh` already excludes `/CN=` from MSYS2's argument conversion.

The suite packed two values into one string and took them apart with a
delimiter the second one contains:

```sh
for pair in "plain:$scratch/p.err" "ldaps:$scratch/s.err"; do
    which="${pair%%:*}"; log="${pair##*:}"
```

On Windows `$scratch` is `C:/msys64/tmp/tmp.XXXX` -- portable.sh spells TMPDIR
the way the PLATFORM does, so the native python3 and openssl can open it -- so
the string holds TWO colons. `${pair##*:}` strips the longest prefix ending in
one, which is `plain:C:`, and `grep` was handed `/msys64/tmp/.../p.err` **with
the drive letter eaten**. It read a file that does not exist, concluded the mock
had not started, and then printed that same missing file as the evidence. The
silence in the report was the suite reading the wrong path, not the mock being
quiet.

Swept for the shape: twelve suites unpack with `${x##*:}`, and eleven pack
literal file names, function names or line numbers, which hold no colon.
`run_xml_sign`'s `"ec:$tmp/p256.params"` has one but hands it to openssl, whose
own syntax that is, and never unpacks it in the shell. This was the only
instance. **A path may not be packed into a delimiter it is allowed to
contain**, and on Windows that includes the colon.

Worth recording for how it was found, too: two probes of mine agreed the thing
was broken and were both wrong about why. One rebuilt the suite's openssl call
by hand, without sourcing portable.sh, and "found" a `/CN=` mangling the suite
is immune to -- a failure invented by the reconstruction. The other asked the
mock directly and found it healthy, which was true and explained nothing. The
answer came from `bash -x` on the suite itself, which printed the mangled path
in one line. When a reconstruction and the original disagree, the original is
the thing to instrument.

## 52. The sweep's five failures, four of them closed (2026-12-17)

Sweep at `fa004303`: **264 PASS, 5 FAIL, 19 skipped entirely, 2 manual
excluded**. Four distinct causes, none of them the same as another, and three
of the four were the harness measuring something other than what it claimed.

| Suite | Cause | State |
| --- | --- | --- |
| `run_ui_cookbook` | a golden describing Qt applied to a terminal | fixed, Windows PASS 66/5, identical to Linux |
| `run_portable` | its own control assumed a filename has no colon | fixed, Windows PASS |
| `run_web_sustained` | a native process cannot be read by its Windows pid through /proc | fixed, Windows PASS |
| `run_intake` | a ratio of whole runs carries a fixed cost on both sides | fixed, 9.0x on Windows |
| `run_net` | §52.5 below | **open, and moved** |

### 52.1 A pid does not mean one thing on both platforms

`premise_live_rss` asked whether `/proc/$$/status` carries a `VmRSS:` line:
**can this shell be metered.** Under MSYS2 it can, bash being a Cygwin process
with a /proc of its own, so `run_web_sustained` ran -- and then could not read a
single sample, because the thing it meters is not the shell. The server is a
native `.exe` and the pid it reports of ITSELF (`process.self().pid`, which the
runner must go by since `$!` is `timeout`'s) is the **Windows** pid, which
Cygwin's /proc has no entry for. An empty reading has only one other meaning,
so the suite reported *"the server died during the load"* -- a defect in
gBASIC's web server, and not one.

Measured, all three of the same process at the same moment:

| asked of | answer |
| --- | --- |
| `/proc/424921/status` (its Cygwin pid) | `VmRSS: 16640 kB` |
| `tasklist /FI "PID eq 4624"` (its Windows pid) | `16,620 K` |
| `ps -W` | `424921 ... 4624`, the mapping between them |

So `premise_rss_kb` gained the second meter and reads whichever pid it is
given; tasklist's Mem Usage column is the working set, the quantity `VmRSS`
names, and the two agree to 20 kB. `/FI` needs `MSYS2_ARG_CONV_EXCL` or it
arrives as `C:/msys64/FI` and tasklist refuses the call by name.

**And the suite now asks its own premise of the thing it will measure**: one
reading of THIS server before any load, so a meter that cannot see it says so
and skips. Twelfth instance of a probe asking something adjacent to what the
tier needs.

Windows, with it: **0% growth** over the window (17877 -> 18004 kB) against the
deliberate leak's **64%** (49684 -> 81791 kB). The control is the point, and it
reports.

### 52.2 A ratio of whole runs is a ratio with a fixed cost on both sides

`run_intake`'s shape tier divides the time to take 120 files by journal into the
time to take them by rewriting the whole snapshot each time. Both runs start an
interpreter, parse a 20,000-entry snapshot and walk a directory first -- and
that cost sat in the denominator unexamined, so the ratio was partly a property
of the machine. Windows measured 723ms and 3282ms, **4.5x against a gate of 5**,
and the tier said *"the reason for the journal has gone"* about a platform where
starting a process and parsing 20,000 entries cost several times what they cost
on Linux.

A third strategy in the same program, `none`, walks the same files and takes
neither, so the shared cost is a number the tier knows and takes off both
sides.

| | journal | rewrite | taking neither | the durability work |
| --- | --- | --- | --- | --- |
| Linux | 221ms | 2169ms | 74ms | 147 vs 2095 -- **14.2x** |
| win11 | 693ms | 3352ms | 363ms | 330 vs 2989 -- **9.0x** |

Both are now about the journal rather than about the machine, and all three
figures are printed so a machine whose fixed cost has moved is visible rather
than inferred.

### 52.3 A backend's own fact beats the platform's

Yesterday's platform golden for cookbook recipe 09 was applied LAST in the
lookup, so it won outright -- and on Windows the recipe then ran its TERMINAL
pass against a file describing Qt:

```
one-width font: source=false  memo=false   <- .windows.out  (Qt, offscreen)
one-width font: source=true   memo=true    <- .tui.out      (a terminal, anywhere)
```

The `windows` golden records that Qt's offscreen plugin has no font database
and resolves the generic `monospace` family to Arial. The `tui` golden beside it
records that every cell in a terminal has one width, which is true in every
terminal there has ever been and has nothing to do with Windows. **The two axes
are independent**, which is the whole reason this went wrong, so the lookup is
now most-specific-first -- `<recipe>.<backend>.<platform>.out`, then
`<recipe>.<backend>.out`, then `<recipe>.<platform>.out`, then the one the page
quotes -- and a backend beats a platform. Windows: **66 pass, 5 skip**, the same
as Linux.

### 52.4 The zone matrix is gathered by the suites now, not by hand

§50.7 left this owed: `TZ` reaches a native gbasic.exe correctly, but only when
launched from cmd.exe, and those rows were typed into this document by hand
because an MSYS2 shell DELETES a slash-bearing `TZ` and `premise_tz_env`
therefore answered no.

A probe that can only answer yes or no leaves the whole surface unmeasured when
it answers no. `gb_tz` (tests/portable.sh) sets the zone on the far side of the
boundary instead -- a `.cmd` that sets `TZ` and then invokes the binary, which
is the route a person at a command prompt uses -- and `gb_tz_route` says which
way it got there: `direct`, `launcher`, or `none`, which is now the only answer
that means nothing can be measured. run_utc_clock and run_dates ask the route
and print it.

The POSIX explicit-path control (`TZ=:/etc/localtime`) stays on the direct route
alone and says why: the launcher reaches a NATIVE program, where no such path
exists, so the control would measure the absence rather than the rule.

### 52.5 §48.3 closed: the close_notify was a coin toss, and the trace was the tell

Five hypotheses had been disproved over four days and §48.3 stated the
contradiction they left: every byte of payload arrives, `SSL_shutdown` answers
0 -- which OpenSSL documents as the alert sent -- and the peer reads a FIN with
no alert. Its own next step was *"watch the WIRE rather than the API, because
every hypothesis tried so far has been about the API's account of itself"*.

**A sixth hypothesis went first, and it was §48.3's own.** It proposed that the
difference was a send buffer small enough that the alert queues behind the
payload, and that shrinking `SO_SNDBUF` would reproduce the whole thing on the
machine with strace and valgrind. A test-only knob was added and the drip tier
run at 8192, 4096 and 2048 bytes: **it passes on Linux at every one of them.**
The sender's buffer is not the lever.

**The wire.** A plaintext relay between the peer and the server, teeing every
byte, in strict lock-step both ways so the peer's slowness still reaches the
server as backpressure. A TLS 1.3 close_notify is an encrypted alert: content
type `0x17` carrying 19 bytes, so the question is whether the last record is 19
bytes long.

| | last records (type, length) | drip |
| --- | --- | --- |
| Linux, relay | `(23,16401) (23,16401) (23,16401) (23,16401) (23,19)` | PASS |
| win11, relay, default window | the same, ending `(23,19)` | PASS |
| win11, relay, `SO_RCVBUF` 4096 **read back from the socket** | `… (23,16401) (23,16401)` | **FAIL** |

So the alert never reaches the wire, which settles the contradiction: it is not
a buffer that went unflushed, it was never written. (The window was read back
rather than assumed, because an earlier run of the same control passed -- a
`setsockopt` the system was free to clamp would have made a control that proves
nothing look like one that proves something.)

**And then the instrument changed the answer, which is itself the answer.** One
server per run and one tier per server, so no trace line can belong to another
connection -- the one thing the trace of 2026-12-13 could not rule out, both
tiers having run in the same process:

| the same binary | drip |
| --- | --- |
| `GBASIC_NET_TRACE=1` (an fprintf in `net_tls_close_notify`) | PASS 3 of 3 |
| the variable unset | FAIL 2 of 3 |

An `fprintf` is not a fix and a graceful close that turns on one is a RACE. The
alert is 19 bytes with nowhere to go: the payload has drained out of gBASIC's
own queue into the kernel's and the kernel's is still full behind a reader
taking 4 KiB at a time, so whether this one write is refused is a matter of
microseconds. It also explains every earlier observation at once -- the `flood`
tier writes once and drains sooner, Linux's buffers are larger, holding the
process past `c.close()` changes nothing because the alert was never given to
the socket, and `SSL_shutdown` answering 0 was the PASSING shape all along: the
2026-12-13 trace recorded a line that belonged to the flood connection.

**Two things were wrong.** A refused alert was only ever deferred to the next
POLLOUT, which on this path need not arrive before the descriptor goes; it now
gets a bounded wait of its own (100 ms, small because this runs inside the event
loop and other sockets wait on it), with the deferral kept behind it. And there
were TWO DOORS: `net_close_fd` called `SSL_shutdown` itself and ignored the
answer, so a refused alert was simply lost there -- and on Linux that is the
door this tier actually goes through, measured the same day. Both doors are now
one.

| | close_notify delivered |
| --- | --- |
| win11, stock build | **0 of 6** |
| win11, with the fix | **6 of 6** |
| win11, `run_net tls` | **PASS, 33 checks -- the first time that half has passed there** |

Linux is unmoved: `run_net` whole, 49 TLS checks, plus run_websocket,
run_web_tls, run_web_pool and run_http.

**One cost, stated rather than discovered later.** The bounded wait runs inside
the event loop, so a program closing several congested TLS connections at once
pays it once per connection in series -- at most 100 ms each, and only where
the kernel's send buffer is full at that instant, which is the condition the
wait exists for. A socket whose peer has gone does not pay it at all:
`SSL_shutdown` answers `SSL_ERROR_SYSCALL` there, not `WANT_WRITE`, and the
loop breaks on the first turn. A listener or datagram socket has no `ssl` and
skips the block entirely. If a server is ever measured stalling on a mass
close, the deferral behind the wait is the thing to lean on instead.

**The lesson worth keeping is the method, not the defect.** Four hypotheses
were wrong because each was a story about what the API reported; the wire
settled in one run what reading had not settled in four days. And when an
instrument changes the outcome, stop looking for a logic error -- it has
already told you the answer is timing.

### 52.6 The mTLS refusal: measured, then said truthfully

§48.3 left one thing deliberately unresolved: *"The racy client-certificate
check is deliberately NOT being widened to accept `reset`: an assertion
loosened to fit a flake is how a real regression gets through later. What it is
about -- whether a fatal alert or an RST reaches the client first when a
handshake is refused -- wants its own measurement."*

With the drip fixed this became the only thing that could still turn `run_net`
red on Windows, so the measurement was made: the suite's OWN fixture, a fresh
peer each run, nothing new written in gBASIC, so the thing counted is the thing
the gate runs.

| | the alert won (`tls_failed`, named) | the reset won | a third outcome | accepted |
| --- | --- | --- | --- | --- |
| win11, 12 runs | **7** | **5** | 0 | **0** |
| Linux, 4 runs (the control) | 4 | 0 | 0 | 0 |

So it is not a rare flake and it is not a defect. A TLS 1.3 server refuses a
client certificate AFTER the client's handshake has finished, so its alert and
the reset it causes race -- and §33 measured, over a year ago, that Windows
discards received, unread bytes when a reset lands. **The fixture already said
so one line below, for the late case.** The non-late case is the same fact, and
the check was asserting an ordering the platform does not promise.

What is asserted now is what is true in all twelve: the connection is REFUSED,
and the message names whichever of the two the timing produced. The outcome
that would make this a real defect -- the exchange being ACCEPTED without a
client certificate -- is still caught, because `ANSWERED` is neither of the
two. The check count is unchanged, so the tier's floor still does its own job.

This is not an assertion loosened to fit a flake. It is an assertion that was
describing one platform's timing and now describes the contract: a server that
requires a client certificate does not serve a client without one, and says
which.

#### 52.6.1 It was TWO checks, and one green run would not have said so

The fix above was incomplete, and the thing that found it was refusing to
believe one green run. `run_net` was re-run **three times** on the patched tree
-- *because the thing fixed in it was a race, and one green run of a race says
very little* -- and the first of the three failed, one line further down the
same fixture:

```
MISMATCH a client certificate from another issuer: got reset (string), want tls_failed (string)
```

Same mechanism, same reason: a TLS 1.3 server judges the certificate's ISSUER
after the client's handshake has finished too, so the alert and the reset race
there exactly as they do when no certificate is sent at all. Having measured
the one case and widened it, I left its sibling asserting the ordering I had
just shown the platform does not promise. Runs 2 and 3 were both green, so
either of the two single runs I would otherwise have made would have reported
this closed.

Counted the same way -- the suite's own fixture, a fresh peer each run:

| | the alert won (`tls_failed`) | the reset won | a third outcome | accepted |
| --- | --- | --- | --- | --- |
| win11, 12 runs | **9** | **3** | 0 | **0** |
| Linux, 4 runs (the control) | 4 | 0 | 0 | 0 |

Both checks now assert refusal-by-either on Windows and keep the stricter
wording on Linux, one check on each platform path, so the tier's count is
unchanged. Two neighbours in `run_web_tls`' client-certificate tier were
checked and need nothing: they assert only that the body is `REFUSED`, never
which refusal arrived. The other `tls_failed` assertions in the tree are local
verdicts reached before or without a received alert -- a CA file that does not
load, a key that is not the certificate's, a server refusing a plaintext
client -- and cannot race.

## 53. Local package signing needs a session, not a fix (2026-12-18)

E2 said the MSIX **test** certificate could not be exported, so local package
signing was broken. Verifying it from this session was not possible, and
finding that out took four rounds, every one of which blamed something else
first.

**The measurements, in the order they narrowed it:**

| what was asked | answer |
| --- | --- |
| `New-SelfSignedCertificate`, CNG (the script's own call) | `NTE_PERM` 0x80090010, access denied |
| the same with the legacy CSP | `ERROR_ACCESS_DENIED` 0x80070005 |
| an **in-memory** `RSA.Create(2048)` in that same session | **works** |
| `openssl req` + `pkcs12`, three encodings | all three made, the pfx loads with its private key |
| `signtool sign /f`, each of the three | all three: *"No certificates were found that met all the given criteria"* |
| `Import-PfxCertificate` | returns 0 certificates, and imports nothing |
| the certificate found in the store afterwards | `HasPrivateKey` **true**, and `Remove-Item` says *"Keyset does not exist"* |
| `GetRSAPrivateKey` on it | *"Invalid provider type specified"* |

**Corrected 2026-12-19.** The two rows above were read at the time as a
PARTIAL import of the openssl certificate -- something of mine landing without
its key. It was not mine at all: that certificate is `00BA296B...`, issued
**2026-10-04**, the test certificate from the original MSIX work, which has sat
in `CurrentUser\My` since. `Import-PfxCertificate` returning zero was the whole
truth -- nothing of mine was imported -- and what I then inspected was October's
certificate, whose key is in a container this session cannot open. Its
*"Invalid provider type specified"* is a CSP-era key seen from a session with no
access to it, not an artefact of openssl's encoding. The conclusion is
unchanged and is in fact cleaner: over OpenSSH a key can be neither created nor
imported, so there was never a pfx-encoding problem to chase.

One cause accounts for all of it: **a non-interactive OpenSSH logon cannot
create a key container.** The in-memory key proves it is the store and not the
crypto; `HasPrivateKey` answering true for a key that does not exist is why the
earlier rounds looked like a pfx-encoding problem. `signtool /f` must put the
key in a container, so no local signature can be made OR verified from such a
session, by any route -- including the openssl one, which was tried precisely
because it avoids `New-SelfSignedCertificate`.

So E2 is not engineering work. It wants five minutes in an interactive session
on the VM, and it moves to the administrative list.

### 53.1 Two defects found on the way, both fixed

**The cert script named the wrong cause.** `New-SelfSignedCertificate`'s refusal
is a NON-TERMINATING error, so `$cert` stayed `$null`, the export then failed
for that reason, and the `catch` clause reported *"cannot export its private
key"* -- with an empty thumbprint -- before throwing a `NullReferenceException`
and a parameter-binding error behind it. Three errors, none of them the one
that happened, and the only one a reader would trust was false.
`$ErrorActionPreference = 'Stop'` makes the first raise win, which is this
tree's own rule for everything else.

**`tools/build-msix.sh` told the reader to use the wrong toolchain.** Its header
still said *"MSYS2 UCRT64"*; the toolchain has been **CLANG64** since
2026-12-10 (§42, docs/aot_windows_design.md §7) because the build tools need
clang. Following the header fails at `src/eval.c:70: libpq-fe.h: No such file
or directory` -- a stale instruction in the script that builds the shipped
package, which nothing in the gate or the sweep would have caught, since
`run_packaging.sh` does not touch MSIX at all.

### 53.2 And three of my own instruments were wrong before the system was

Recorded because the pattern is the point, not the embarrassment:

* `openssl req -subj "/CN=gBASIC Test Build"` -- **`/CN=...` is a POSIX path to
  MSYS2**, which handed openssl `C:/msys64/CN=gBASIC Test Build`. The tree
  already knew: `tests/portable.sh:176` exports `MSYS2_ARG_CONV_EXCL="/CN=;/O="`
  for exactly this, which is why the TLS suites' certificates work. Sixth tool
  in that family.
* `out="$(signtool ... | tr -d '\r')"` takes **tr's** exit status, so a probe
  reported every pfx variant SIGNED while the verifier said `NotSigned` on all
  three. A success test that cannot fail is not a test.
* a reuse check compared two thumbprints and printed *"reused: yes ()"* --
  both were **empty**. Same shape as a ratio whose denominator carries a shared
  fixed cost: it passes by having nothing to compare.


### 53.3 And the RELEASE certificate has the same cause, which §53 denied (2026-12-19)

§53 concluded that local signing needs an interactive session and said release
signing was unaffected, being Azure's. **That distinction was wrong**, and the
test that seemed to prove it was no test at all.

Matthew ran `az login` in PowerShell at the desktop. Over SSH, as the same user:

```
$ az.cmd account show --query user.name -o tsv
matthewct@gmail.com
```

On that evidence the whole build was launched unattended -- and it got as far as
`Submitting digest for signing...` before:

```
Azure.Identity.CredentialUnavailableException: AzureCliCredential authentication
failed: Please run 'az login' to set up account
Error information: "Error: SignerSign() failed." (-2147467259/0x80004005)
```

`az login` *had* been run. Asking the right question says why:

```
$ az.cmd account get-access-token --scope https://codesigning.azure.net/.default
ERROR: An attempt was made to reference a token that does not exist..
Error code: -2147023888
```

`-2147023888` is `0x80070520`, **`ERROR_NO_SUCH_LOGON_SESSION`**. The refresh
token is held by the Windows token broker against the interactive logon that
made it; a key-based SSH logon has no such session and cannot reference it. It
is **the same mechanism as §53's key container** -- not a different one. What is
tied to an interactive logon is unreachable without one, whatever the secret is.

**`az account show` PROVES NOTHING ABOUT A CREDENTIAL.** It reads the cached
profile under `%USERPROFILE%\.azure` and makes no network call, so it answers
cheerfully for an account that cannot obtain a token. That is why it read as a
green light. The instrument to use is `get-access-token` **for the scope that
will be used**, which is the only form that exercises the refresh token.

The same error shape as §53.2's three bad instruments, and the same shape as a
ratio whose denominator carries a shared fixed cost: a check that cannot fail.

**What this leaves:** the build and the packaging are unattended (make, makeappx
and a 93 MB package all completed here); only the signature wants a session. So
either the two `tools/build-msix.sh` runs happen in the same interactive session
as the login, or signing uses a SERVICE PRINCIPAL -- credentials passed directly,
belonging to no session, which is the documented CI path and the only route to
unattended release signing.

## 54. The clean machine: A4 and A5 answered (2026-12-23)

**A4 asked whether the signed package installs on a machine that has never
trusted the test certificate**, which `win11` structurally cannot answer: it
imported that certificate on 2026-10-04 and has carried Qt, LLVM, MSYS2 and
months of development builds since. **A5 asked what SmartScreen does to the
download**, which nothing could answer until there was a real URL to download
from (§A1, closed 2026-12-20).

**The instrument.** A second VM, `win-clean`: Windows 11 26H2 Enterprise
Evaluation (build 26300), installed from Microsoft's evaluation ISO with a LOCAL
account, 4 vCPU / 8 GB / 64 GB, q35 with OVMF Secure Boot (`loader secure='yes'`,
`smm state='on'`) and an emulated TPM 2.0 -- Windows 11's own requirements met
rather than worked around. Nothing of ours has ever been on it: no test
certificate, no development build, no guest tools.

A SNAPSHOT NAMED `pristine` IS THE POINT, not the install. A clean machine is
clean once; installing a candidate on it spends it. Reverting restores the
machine AND rewinds the 90-day evaluation clock, so one snapshot answers A4 for
every release instead of one.

**Both answers, measured by Matthew at the console 2026-12-23:** downloading
`gbasic-1.0.0.appinstaller` in Edge from
`https://gbasic.tedderland.com/releases/` and installing it **produced no
SmartScreen warning of any kind, and never asked about a certificate.** The
Azure Artifact Signing chain is trusted by a stock Windows with nothing
imported, which §24 predicted from the chain and nothing had observed.

### 54.1 Windows encrypts every disk, which killed two channels in a row

The VM has no guest tools on purpose, so there is no clipboard. Three attempts
to get a file off it failed, and the last two share one cause:

1. `virt-cat` could not open the qcow2 at all -- `/var/lib/libvirt/images` is
   root-owned and this user has no passwordless sudo.
2. With sudo, libguestfs asked for a **passphrase for /dev/sda3**: Windows 11
   Enterprise had enabled **BitLocker on the system volume** during an ordinary
   install with a local account. The host cannot read the guest's filesystem,
   today or ever, without the recovery key.
3. So a 256 MB raw image was formatted FAT32 with `mformat` and attached as a
   second SATA disk, to be read back with `mtools` and no privileges at all.
   Windows mounted it, Matthew wrote the file to it -- and `mdir` then reported
   `Bad media types ee/f8`. The partition table was intact; the FILESYSTEM was
   gone, replaced by one whose boot sector reads **`-FVE-FS-`**. BitLocker again,
   this time on a data disk we had just created.

**So no host-side disk channel works on this build**, which is worth knowing
about the platform independently of testing it. The channel is Windows' own
**OpenSSH Server** (an inbox capability: no third-party software, no certificate
store change, nothing that touches what A4 and A5 measure).

**Installed and not yet reachable:** `Add-WindowsCapability` installed it and
`sshd` runs, but port 22 is **filtered** -- the capability did not create the
`OpenSSH-Server-In-TCP` firewall rule. One command at the console finishes it:

```powershell
New-NetFirewallRule -Name sshd -DisplayName "OpenSSH Server (sshd)" -Enabled True -Direction Inbound -Protocol TCP -Action Allow -LocalPort 22
```

**Still owed:** `check-installed.ps1` reported **`failures: 3`** on this machine
and the detail is inside the encrypted volume, uncollected. That the package
INSTALLS cleanly (above) and that it WORKS correctly once installed are separate
questions, and only the first is answered. The three are the first evidence from
a machine with no development history, which is exactly why they are worth
having.

### 54.2 `spawn` does not work in the installed package, and the length check looks at the wrong path

`check-installed.ps1` reported **`failures: 3`** on the clean machine. All three
are one defect:

```
FAIL spawn re-execs the packaged binary and the child answers
FAIL the actor transport suite passes inside the package
FAIL spawn works at the prompt with no HOME
        actor: could not create mailbox (Input/output error)
```

**MEASURED, not inferred.** The same program, the same installed package, two
values of `TEMP`:

| `TEMP` | the path that is really bound | result |
| --- | --- | --- |
| the default | 91 chars (redirected) | `Input/output error` |
| `C:\gbtmp` (plain, short) | 8 chars | **`hi from child`** |
| a plain path padded to 91 chars | 91 chars | `Filename too long` |

The third row is what separates the two candidate causes, and it names the real
one. **It is the path length, hidden behind MSIX's filesystem redirection.** A
packaged process reads `%TEMP%` as `C:\Users\<user>\AppData\Local\Temp` -- 37
characters, which `mailbox_new_path` measures and accepts against AF_UNIX's
108-byte `sun_path` -- while every write to it is redirected to
`...\Packages\gBASIC.gbasic_<hash>\LocalCache\Local\Temp`, which is **91**. With
the socket name's 38 characters that is 129, and `bind` fails. gBASIC's own
length check, which exists for exactly this and says so in its comment, is
**validating a path that is not the path the kernel binds**.

**So the error is EIO rather than the ENAMETOOLONG it should be**, and a reader
gets "Input/output error" for a name that is too long -- the check cannot see
what it needs to see.

**§24's "`check-installed.ps1` passes 8/8 on the signed package" (2026-10-05)
cannot be reconciled with this and should not be relied on.** The Windows
AF_UNIX transport landed 2026-10-03 and the script, spawn checks included, was
written 2026-10-04 -- both BEFORE that measurement -- and the socket name's
format has not changed since. On `win11` the user is `matth`, four characters
shorter, giving 87 + 38 = 125: also over 108. By arithmetic those checks should
have failed there too. Either they did not run or the figure is wrong; nothing
here can tell which, because reproducing it needs the rc2 package installed on
`win11`, and an MSIX install over ssh is refused (0x80070005).

**THE FOURTH TIME IN THIS PROJECT A GREEN MEASUREMENT MEASURED NOTHING**, after
`az account show`, the group-commit throughput ratio, and a release page whose
every word was right while its download button offered the previous version.

### 54.3 The fix: the inbox chooses its directory (2026-12-23)

Available for the socket name under a package is 108 - 91 - 1 = **16
characters**, against 38 today, so shortening the name alone is not a fix: it
would work for this username and fail for a longer one, which is the fragility
that produced this inconsistency in the first place.

The directory has to change. Only `%USERPROFILE%\AppData` and a few other
locations are virtualised, so a short path OUTSIDE AppData is not redirected --
`%USERPROFILE%\.gbasic\` is 19-27 characters and leaves 80 for the name.
`GetCurrentPackageFullName` distinguishes a packaged process from an ordinary
one (it answers APPMODEL_ERROR_NO_PACKAGE when unpackaged), so the choice can be
made deliberately rather than by retrying after a failure.

Two things are owed either way, and the second regardless of the first:

1. the mailbox must be bound somewhere a packaged app's writes are not
   redirected;
2. **the failure must name the path it tried.** Even with the directory fixed,
   the length check still measures a path that may not be the one bound, and
   "Input/output error" for a too-long name is a diagnostic that sends the
   reader somewhere else entirely.

**Written and measured on win11 (unpackaged), 2026-12-23.** `mailbox_dir()`
composes `%USERPROFILE%\.gbasic\`, creates it (treating "already there" as
success, as `make_dir` does) and falls back to `%TEMP%` only where there is no
profile at all. **Unconditional, not branching on whether the process is
packaged**, so one code path serves both and testing it unpackaged tests what a
package runs -- a branch would have left the packaged case as the only untested
route, which is exactly how the GUI-less package happened two days earlier.

Measured, built clean with no warnings:

| check | before | after |
| --- | --- | --- |
| actors, ordinary `%TEMP%` | works | `hi from child` |
| actors, `%TEMP%` padded to 91 characters | `Filename too long` | **`hi from child`** |
| where the socket is, asked of a running mailbox | `%TEMP%` | `~/.gbasic/gbasic-actor-4400-1-0eb15774dbf2.sock` |
| the same with `%TEMP%` long | -- | still in `.gbasic`, so it is the code's choice |
| `tests/windows/actor_transport.bas` | -- | `mismatches: 0` |
| run_inbox, run_tools, run_agent | -- | PASS |

THE THIRD ROW IS A POSITIVE CONTROL AND IT WAS ADDED AFTER A WEAKER ONE. The
first run only checked that `.gbasic` held no leftover `.sock` -- which an empty
directory satisfies whether the socket was created and cleaned up or never
created at all. A gBASIC program that opens its own mailbox and then lists the
directory answers it; the fourth row is that control's own control.

**CONFIRMED IN A PACKAGED INSTALL, 2026-12-24.** The measurements above are
unpackaged and show only the mechanism. The package built from 3cf9f424
(`1.0.0-rc2+3cf9f424`, both signatures Valid) was installed on `win-clean` --
the same machine, the same user, the same redirected LocalCache that measured
`failures: 3` -- and `check-installed.ps1` answers **`failures: 0`**, with the
three that failed now green:

```
ok  spawn re-execs the packaged binary and the child answers
ok  the actor transport suite passes inside the package
ok  spawn works at the prompt with no HOME
```

The run still prints `note the session cache is redirected to
...\LocalCache\Local\gbasic`, so the virtualisation has not gone away; the
mailbox simply no longer lives inside it.

### 54.4 One build of a version cannot replace another (2026-12-24)

Installing that package over the published one was REFUSED:

```
0x80073D19 ... the provided package has the same identity as an already-installed
package but the contents are different. Increment the version number of the
package to be installed, or remove the old package for every user on the system
```

**Every candidate builds as MSIX version `1.0.0.0`.** `tools/build-msix.sh`
strips the pre-release suffix deliberately -- makeappx rejects `1.0.0-rc1.0` as
not a version -- and leaves the fourth number at `.0`, so rc1, rc2 and the
eventual 1.0.0 all carry the same four numbers. Windows compares identity by
those numbers, so one build of a version can never replace another.

Two consequences, and the second was not foreseen when the first was recorded on
2026-12-18: a user who installs a candidate is never offered the release,
because App Installer sees no version increase; and **testing successive builds
costs a remove-and-reinstall every time**, which is how this was found.
`Remove-AppxPackage` works over ssh; `Add-AppxPackage` does not (§54.1), so each
cycle needs someone at the console.

This argues for the fourth number carrying the candidate rather than staying
`.0` -- a decision for Matthew, and the opposite of the advice given on
2026-12-20, which treated the fourth number as unavailable because MSIX versions
compare numerically and a candidate must sort BELOW its release. It still must:
`1.0.0.1` for rc1 would outrank `1.0.0.0`. What works is for the RELEASE to take
the higher number -- candidates at `1.0.0.0`, `1.0.0.1`, and 1.0.0 itself at
something above them -- which costs a convention nobody reading the version
would guess, and is why it is a ruling rather than a fix.

## 55. The portable zip, and the fourth number (2026-12-24)

**Until now the MSIX was the only Windows download**, so a machine without the
Microsoft Store could not install gBASIC at all: App Installer is what handles
`.msix` and `.appinstaller`, and Windows 11 Enterprise LTSC ships without the
Store, as do many locked-down corporate images. Linux has had an
extract-and-run tarball since 0.2.0. The question that found this was Matthew
asking what LTSC was, while choosing an ISO for the clean machine (§54).

`tools/build-msix.sh` now also emits `gbasic-<version>-windows-x64.zip`, **from
the same stage it packs**, taken after the licences are written and before the
manifest and Assets -- so the archive holds `bin`, `share` and `licenses` and
nothing only a package needs. Built there rather than by a script of its own
because the hard part is already solved there: which Qt DLLs to carry, read from
the binary's own import table, and the `platforms/qwindows.dll` without which no
window opens. A second script would repeat that and drift from it.

**Measured: extracted to a plain directory, nothing installed, no GBASIC_PATH**

```
gBASIC (Good BASIC) 1.0.0-rc2+0a44765a
stdlib money          share/gbasic/stdlib found beside the binary
actors work           §54.3's fix, unpackaged
(nothing left out)    all 17 modules
ui true               the Qt DLLs and the platform plugin travelled
```

`ui true` is the one that was not obvious: a portable Qt application on Windows
needs its platform plugin found relative to the executable, and it is.

### 55.1 The fourth number carries the candidate

Matthew's ruling, 2026-12-24, after §54.4: `rcN` packages as `x.y.z.N` and the
release as `x.y.z.99`. A candidate must sort BELOW its release, which is why the
obvious reading -- release at `.0` -- is backwards, and was the advice given on
2026-12-20. `.99` reads as final, needs no lookahead, and leaves room for 98
candidates; `rc99` is refused because it would collide with it, and a
pre-release spelling other than `-rcN` is refused rather than guessed at, since
a guessed number sorts wrong silently.

**What it does not fix:** two BUILDS of one candidate still collide, because
nothing in four numbers can carry `+0a44765a`. A rebuilt rc3 is still `1.0.0.3`
and still needs the installed one removed first. The convention fixes
candidate-to-candidate and candidate-to-release, not rebuild-to-rebuild.

Checked eight ways by driving the mapping with injected versions: `1.0.0` to
`.99`, `rc1`/`rc2`/`rc98` to `.1`/`.2`/`.98`, a `+rev` ignored, and `rc99` and
`-beta1` both refused.

**And those eight checks were run by hand, once, which is how two of them stayed
wrong** (2026-12-25, RC3 finding 19). A `case` glob of `[0-9]*` is *a digit
followed by anything*, so `1.0.0-rc3a` passed the guard written to refuse it and
produced the version `1.0.0.3a`, and `rc0` mapped to `.0` — the number `rc1` and
`rc2` were already published under. Neither was reachable from the gate:
`tools/build-msix.sh` wants an MSYS2 CLANG64 shell, a Windows SDK, a rebuild and
a tag before it reaches the mapping, so the rule could not be run anywhere the
suites run.

The mapping is now **`tools/msix-version.sh`**, one argument in and four numbers
out, called by `build-msix.sh` and held by `tests/run_packaging.sh`'s MSIXVER
tier — fifteen cases that run on any machine, including the order itself
(`sort -V` must put every candidate below the release). Every pattern now
rejects what it must rather than accepting what it recognises: a version that is
not three dot-separated numbers is refused, and a candidate number is matched as
`[1-9]` or `[1-9][0-9]` rather than compared numerically, because `[ 3a -ge 99 ]`
fails with an error and that error was being swallowed by a `2>/dev/null`.

## 56. A3, surveyed: which licence covers what in KSyntaxHighlighting (2026-12-24)

A3 asked whether KSyntaxHighlighting's GPL and MIT files, sitting beside its
LGPL ones, change what must ship. It was carried as a question for a lawyer. **It
is partly a question of fact, and the fact half is now answered**, by surveying
the 6.30.0 source against the DLL that actually ships.

KDE Frameworks are REUSE-compliant: every file carries an SPDX identifier, so
this needed no legal opinion, only reading. Four files in the whole tree are
GPL:

| file | licence | what it is |
| --- | --- | --- |
| `autotests/input/Kconfig` | GPL-2.0-only | test input |
| `autotests/folding/Kconfig.fold` | GPL-2.0-only | test data |
| `data/syntax/bnf.xml` | GPL-3.0-or-later | syntax definition |
| `data/syntax/j.xml` | GPL-3.0-or-later | syntax definition |

**THE INCOMPATIBLE ONE DOES NOT SHIP.** GPL-2.0-only is the licence that would
actually be a problem beside Apache-2.0, and it covers two files of test data:
not built, not installed, absent from everything gBASIC distributes.

**The two GPL-3.0-or-later definitions DO ship**, because `data/CMakeLists.txt`
has a `QRC_SYNTAX` switch -- ON embeds the definitions in the library as a Qt
resource, OFF installs them as separate data files -- and MSYS2 builds with it
ON. Confirmed in the shipped binary rather than inferred from the switch:
`strings -e l` on `libKF6SyntaxHighlighting.dll` finds the UTF-16 resource names
`bnf.xml`, `abnf.xml` and `index.katesyntax`. A plain ASCII `strings` finds
none of them, which is why the first look said zero -- Qt stores resource names
as UTF-16, so the instrument has to be told.

**What changed in the package:** the notice named only the library's licence.
It now names both, and `packaging/windows/licences/KSyntaxHighlighting.txt`
carries both texts with a preamble saying which covers what.

**What is left for a lawyer** is now precise: what, if anything, does embedding
two GPL-3.0-or-later *data* files in a dynamically linked library require of an
Apache-2.0 program that redistributes that library? Not an open question about a
source tree.

**And there is a cheap way out if the answer is unwelcome**, already proven on
another platform: build Windows without KSyntaxHighlighting, as AlmaLinux 10 now
does (§54, `KSYNTAX_AVAILABLE=0`). The terminal keeps its highlighting --
src/ksyntax.c is KDE's rules in plain C with no library -- and the Qt editor
loses its colours, which is already the shipped state on Ubuntu 24.04 and
AlmaLinux 10. The question disappears with the DLL.

### 56.1 Matthew's ruling (2026-12-24): keep it for 1.0, unify after

**Dropping the DLL was the wrong answer and the reason is Studio.** The Qt
`source` widget is what gBASIC Studio edits in, and the argument offered for
dropping it -- that Windows would then merely match Ubuntu 24.04 -- treated a
DEFECT AS A PRECEDENT. The live consequence of the current build matrix is that
**Studio has no syntax highlighting on Ubuntu 24.04**, the most common Linux
desktop, because Ubuntu ships KF5 only; nor on AlmaLinux 10 since §54's ruling.
Extending that to the platform where an IDE matters most is not a fix.

**For 1.0: ship as it now stands.** The conservative reading is already adopted
-- the notice names both licences, both texts travel, the library goes out
unmodified as a replaceable DLL, and the written offer covers its Corresponding
Source. That is what the LGPL asks and what a notice-and-source obligation for
the embedded GPL-3 data would ask. A3 does not block the tag on that basis; the
remaining question is narrow and can be answered at leisure.

**For 1.0.x, before Studio bundles: give the Qt widget src/ksyntax.c too.** This
is the real fix and its value is not mainly legal -- it gives Studio
highlighting on EVERY platform, including the Ubuntu desktop where it is broken
today. One implementation instead of two, no 2 MB DLL in the package, only our
own editors/kate/gbasic.xml shipped rather than KDE's definitions, and A3 moot
for good. The expensive part exists: src/ksyntax.c is held to the library line
by line over 451 definitions and 30 themes by run_ui_tui's `syntax` tier.

The work is a QSyntaxHighlighter that calls the C highlighter per block instead
of KSyntaxHighlighting's: `qt_backend.cpp` touches HAVE_KSYNTAX in eight places,
and it wants run_ui_source and run_ui_notebook passing on the new path. Bounded,
and deliberately not landed days before a freeze.
