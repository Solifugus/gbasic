# Platform differences

**Status: Shipped.** Everything here describes behaviour you can run today.

gBASIC's rule, as Matthew set it: *a gBASIC business application should behave
identically across supported platforms wherever the language has control over
that behaviour.* Where an operating system makes that impossible, the
difference is documented here rather than hidden. **If a difference is not on
this page, it is a defect — report it.**

Supported: Linux (x86-64, riscv64), Windows 10/11 (x86-64). macOS is not yet a
port.

## Differences a program can observe

### Stopping a program

| | Linux | Windows |
| --- | --- | --- |
| how an orderly stop is asked for | `SIGTERM` | Ctrl-Break, a console close, or a named stop event |
| what the program sees | `process.stopping` becomes true | the same |
| `process.stop`'s polite form sends | `SIGTERM` | `CTRL_BREAK` |

**The program never learns which.** `watch(process.stopping)` is the whole
interface, and the same source behaves identically on both
(`docs/shutdown_design.md` §4, `tests/run_shutdown.sh`).

What differs is only what an *outside observer* sees of a program that is
forced to die. **No Windows process can die by a signal**, so:

| How it ended | Linux | Windows |
| --- | --- | --- |
| drained and finished | exit `0` | exit `0` |
| grace period expired | exit `124` | exit `124` |
| killed by the system | `signal 9` / `signal 15` | an exit code such as `0xC000013A` (a console control event) |
| ended by `process.stop`'s force | `exit_code -1, signal 9` | `exit_code -1, signal 0` |

The last row is the one real loss: Windows has no field naming the mechanism, so
a forced child reports *that* it was terminated and not *how*. See
`docs/shutdown_design.md` §5.

### Paths and file names

- **Both separators are accepted on Windows.** `glob`, `exists`, `read` and the
  rest take `/` and `\` alike, because a program written on either platform
  should run on both and the intent is unambiguous (§50.2).
- **A symlink's target keeps the separator you gave it** on Windows: the target
  is stored verbatim in the reparse point, where only a backslash resolves, so
  `symlink` rewrites `/` to `\` for you. A Windows symlink is also *typed*
  (file or directory), which `symlink` infers.
- **`temp_dir` and `temp_file`** return a Windows-spelled path on Windows
  (`C:/...`), and a POSIX one elsewhere. A path there can contain a colon,
  which matters if you pack paths into delimited strings.

### Time zones

Every instant is UTC on both. The *local* zone is resolved by a four-level
precedence, identical on both platforms (§50.7): an explicitly named zone, then
`TZ`, then the operating system's zone. Linux reads
`/usr/share/zoneinfo`; Windows asks ICU (`icu.dll`, which ships with Windows 10
1703 and later).

One shell-level trap, not a language difference: **an MSYS2 shell deletes a
`TZ` value containing a `/`** before a native `.exe` sees it. Set `TZ` from
`cmd.exe`, or name the zone in the program.

### Processes

- **`process.exec` is refused on Windows**, permanently, and says why: Windows
  has no execve — nothing can replace a running process in place. Use
  `process.start` and exit (§50.1).
- **`process.info(pid).command`** is guaranteed for the *current* process on
  every platform. For another process it is best effort: the command where the
  system allows it, `unknown` where it does not (§50.6).
- **A request whose client has gone** is reaped sooner on Windows, because
  `WSAPoll` reports `POLLHUP` for a slot Linux polls with `events = 0`. A server
  behaves the same; a *test* that needs a request to stay in flight must keep
  its client attached.

### The GUI

- **Where a syntax-highlighting definition may live** differs, because Qt's
  `GenericDataLocation` does. Linux: `$XDG_DATA_HOME`, then `$XDG_DATA_DIRS`.
  Windows: `%LOCALAPPDATA%`, `%ProgramData%`, the executable's own directory,
  and `data` beside it. Both backends search their platform's locations
  (`src/ksyntax.c`, and KDE's library for Qt). On Windows, Qt's own lookup asks
  the operating system for the known folder and **cannot be redirected by an
  environment variable**; gBASIC's own engine reads the variable, so it can.
- The editor's fixed-width font is the system's: Courier New on Windows,
  whatever fontconfig resolves for `monospace` on Linux. Under Qt's
  **offscreen** platform plugin on Windows there is no font database to match a
  generic family against, and `monospace` resolves to Arial — a headless-testing
  artefact, not what a user sees.

### Optional modules

- **PostgreSQL and LDAP are opened at run time on Windows**, not linked, so
  `gbasic.exe` and every program `gbasic --build` makes stay standalone. If
  `libpq.dll` (or `libldap.dll` and `liblber.dll`) is not beside the executable
  or on the `PATH`, `pg.connect` and `ldap.connect` refuse with a sentence
  naming the file. On Linux they are linked from the distribution's packages.
- `gbasic --modules` says what any given build has.

## Differences in what the TESTS can check

These do not change how a program behaves; they change how much the gate knows.
`docs/memory_safety.md` covers them in full.

- **Leaks are not checked on Windows at all** — neither valgrind nor
  LeakSanitizer runs there. ASan and UBSan do cover the five C tiers.
- A signal cannot be delivered from an MSYS2 shell to a native `.exe`, so
  suites that stop a child on Windows do it through `process.stop`.

## What is deliberately the same

Worth stating, because each took work: exact decimal arithmetic, money, the
date and time model, UTC instants, string bytes and NUL handling, sort order,
three-valued logic, the error and warning models, serialize v3 and G-SQL
format 1 on disk, `--check`, `--doc`, the diagnostics JSON, and every library
in `stdlib`. A data file written on one platform reads identically on the other.
