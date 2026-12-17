# Orderly shutdown, and what a program may know about it

Status: **review and proposal**, 2026-12-15. Written because Matthew ruled on
2026-12-15 (docs/windows_port_status.md §50.5) that the web server must have a
supported orderly shutdown before 1.0, that the design should accommodate a
common platform-independent shutdown request -- "something conceptually
equivalent to `process.stopping()`" -- and, first, that the **existing language
facilities are to be reviewed before any additional public API is proposed.**

This note is that review. Its first finding is that most of the mechanism
already exists, including on Windows, and that §46's list of what a Windows
user cannot do was wrong about this one.

## 1. What is already built

**The sender.** `process.stop(handle[, {force_after: seconds}])` is the polite
stop, escalating to a kill after the grace period (`src/eval.c:37046`). On
POSIX the polite form is SIGTERM.

**The Windows polite form, two roads.** `process.stop`'s polite form there is
CTRL_BREAK, which the C runtime raises as SIGBREAK -- but Ctrl-Break reaches
only a process sharing the sender's console, so under a supervisor with none (a
service, a scheduled task) every drain waited out `force_after` and was killed.
That was measured during the port (§36) and fixed: `gb_child_start` hands each
child a named event in `GBASIC_STOP_EVENT`, `gb_child_stop` signals it, and
`gb_stop_event_watch` -- called at start-up from `src/main.c:2309` -- watches it
on a thread. When it fires it does what Ctrl-Break does: runs the program's
SIGBREAK handler if it has one, otherwise ends the process as the console
would. Either road arriving first comes to the same thing, and the variable is
consumed so a grandchild does not watch its parent's event
(`include/platform.h`, `gb_stop_event_watch`).

**The receiver, for a server.** The webserver module installs one handler for
SIGTERM and, where it exists, SIGBREAK (`webserver_install_term_handler`,
`src/eval.c:26382`). The handler only sets `webserver_term_requested`; the
event loop acts on it, so every structure stays signal-safe. It is installed
without `SA_RESTART` on purpose, so the pending `poll()` returns and the flag
is seen now rather than at the next request. `aux_loop_sources_active()`
already consults that flag, so a watched inbox, an outstanding http transfer or
a live timer stops keeping the loop alive once a stop has been asked for.

**So: a gBASIC web server on Windows already drains on a supported stop**, with
or without a console. §46 item 2 and the §49.4 entry that reads "SIGTERM gives
exit 143 where a graceful 0 is wanted" are both about something else.

## 2. What the 143 actually is

`tests/run_gbasic_site.sh` stops the server with the shell's `kill -TERM`
(line 89). Cygwin cannot deliver a signal to a process that is not a Cygwin
process, and `gbasic.exe` is native, so MSYS2's `kill` terminates it outright;
the shell reports 128+15 = 143. **Nothing in that path touches either supported
mechanism.** The suite is asserting that an unsupported stop is graceful, which
it is not and should not be.

The harness fix is to stop the server the way a gBASIC program would -- a small
launcher using `process.start` and `process.stop`, which exercises exactly the
road a supervisor uses -- and to keep `kill -TERM` as the POSIX case it already
measures. That is harness work, not a product change, and it belongs with the
other Windows harness fixes rather than with this design.

## 3. What is genuinely missing

1. **A SERVER can already ask; nothing else can.** This note first said the
   flag was private to the module. **That was wrong, and the correction
   narrows the whole question**: `webserver.stopping()` has existed for some
   time -- "true once SIGTERM asked this process to stop serving", the
   supervisor loop's exit condition (`src/eval.c:29735`,
   `webserver_eval_stopping`; docs/reference.md's `process.info` paragraph).
   So the facility Matthew asked for exists, under a module-specific name, and
   it works because **serving is itself the opt-in**: a program that binds a
   server has the handler installed as a consequence of serving.

   What is missing is the same answer for a program that is NOT a server -- a
   batch job, an actor, a `program` block with its own loop -- which has no way
   to finish the record it is on and exit in order. That is a smaller and
   cheaper gap than "no language-level shutdown at all", and it is the only
   part of §50.5 that needs anything new.
2. **A Windows Service Control Manager stop** arrives at a service control
   handler, not as a console event, so a gBASIC program hosted as a service
   would not see it. Matthew ruled native service hosting may be deferred if it
   is substantial scope, provided the architecture accommodates it. It does:
   the stop-event road is already a named kernel event that any wrapper can
   signal, so a future service host sets that event and every existing drain
   path runs unchanged. **No design change is needed now; that is the point.**
3. **Forced termination** cannot be made orderly and is not meant to be.
   `taskkill /F`, SIGKILL and the console's final deadline all end the process
   with work possibly unfinished, which is why exit status has to distinguish
   them (§5).

## 4. The proposal: one name, and it is a watch source

**`watch(process.stopping)`**, not a bare predicate -- and with
`webserver.stopping()` kept exactly as it is, since programs depend on it and
§2 of the compatibility document governs it.

The reasoning is the opt-in hazard, which is the whole difficulty, and which
`webserver.stopping()` sidesteps rather than solves: serving installs the
handler, so a server never faces the question. A general program does. Today a
plain program dies on SIGTERM by the default disposition. A predicate that
merely reads a flag needs *something* to have installed a handler, and
installing one makes the program **ignore** SIGTERM unless it checks the flag --
so a predicate alone silently converts "dies when asked" into "ignores being
asked" for every program that calls it once outside a loop. That is a
behavioural regression wearing a convenience.

This is also why `process.stopping()` as a bare predicate is NOT simply
`webserver.stopping()` with a wider name: the webserver's version is safe
because of something the webserver does, and a general one would carry no such
guarantee.

A watch source does not have that problem, because registering it IS the
declaration of responsibility:

- `watch(process.stopping)` installs the handler and says, in the program's own
  text, that this program now handles its own stop.
- `unwatch` restores the default disposition.
- A program that never watches behaves exactly as it does today -- no
  regression, and nothing to document as a change.

It also costs almost nothing to build. The flag exists, the event loop already
consults it, the delivery idiom is the one `watch(inbox.messages)`,
`watch(stdin.lines)` and `watch(term.events)` already use, and a one-shot state
change is precedented by `stdin.closed`. `wait until` composes with it for a
program that wants to block.

**Deliberately NOT proposed for 1.0: a polling `process.stopping()` predicate.**
A batch loop that wants to check between records is a real use, but adding a
verb later is cheap under docs/compatibility_1_0.md §2 and removing one is not,
and the watch form covers the cases in front of us. If the predicate is added,
it should read the same flag and require the watch to be registered, so there
is one opt-in rather than two.

## 5. Exit status

Matthew's rule: 0 means a shutdown completed in order, and a failed or
incomplete one stays distinguishable from it. The cases to keep apart:

| How it ended | Status |
| --- | --- |
| Drained, in-flight work finished | 0 |
| Drain began and the grace period expired | non-zero, and not 0 by accident |
| Forced (SIGKILL, `taskkill /F`, the console's deadline) | whatever the system gives; never 0 |

POSIX and Windows cannot agree on the middle row's number, because no Windows
process can die by a signal -- the same problem `GB_STDOUT_BROKEN_STATUS`
already solved by choosing one number that reads as the same cause under both
(`include/platform.h`). The same treatment applies here, and the number should
be chosen once and documented rather than inherited from whatever the platform
happens to produce.

## 6. A note on how this review went wrong once

The first draft of §3 said no program could learn of a stop, having read the
comment at `src/eval.c:26337` -- "gBASIC has no signal handling at the language
level" -- and stopped there. That comment is true about the LANGUAGE and says
nothing about the module's own verbs, and `webserver.stopping()` was two
screens away in the same file. The review was commissioned precisely to find
what already exists, so finding it late is worth recording: reading one
authoritative comment is not the same as surveying the surface, and the
reference's own `process.info` paragraph named the verb all along.

## 7. Work, in order

1. The harness fix of §2 -- stop the server by the supported road on Windows.
   Harness only; no product change.
2. **DONE 2026-12-16** (approved by Matthew the same day; `tests/run_shutdown.sh`,
   6 checks). `watch(process.stopping)`, `unwatch` restoring the default, and
   the control -- a program that never watches still dies BY SIGTERM, read from
   the real wait status through `tests/lock_signal_probe.py`, because bash
   reports 143 in `$?` for that and for `exit(143)` alike and the suite's first
   draft checked `$?` and called the property proven.

   Three things the building taught that the proposal above did not know:

   - **No delivery at registration.** Every other source hands over a current
     value when watched -- an empty `inbox.messages` the body's
     `while count(...) > 0` steps over. This one has an event and no value, so
     the opening delivery ran the body immediately: a program whose body printed
     and exited did both before `main`'s next statement. Suppressed for this
     source alone.
   - **A watched stop request keeps the loop alive**, by the same rule as a
     watched inbox or a live timer, which is what makes `wait until
     process.stopping` work instead of raising "no event source is left". The
     consequence is deliberate and documented: such a program no longer exits
     merely because `main` returned, and `unwatch` is the way out.
   - **`aux_loop_sources_active` had to gain an exception.** It goes dark the
     moment a stop is requested, so that a worker told to drain exits -- which
     would have silenced the one source whose entire purpose is that moment.
     It now stays alive while this source has its single delivery still owed.

   Not built, and not reachable without one: the Windows stop event with no
   console is the service road of §3.2, and a stop arriving BEFORE the watch is
   registered needs a server to have installed the handler first, since without
   a handler the signal simply kills the process. A fixture for the second was
   written and deleted rather than shipped as a test of a fiction.
3. **DONE 2026-12-16** (Matthew the same day: 124, defined centrally, native
   termination preserved, and an application's own nonzero exit preserved).

   THE ROW THAT DID NOT EXIST. §5's middle row -- "drain began and the grace
   period expired" -- had no code path that could produce it: gBASIC's own drain
   was UNBOUNDED, waiting for in-flight work for as long as that took, and the
   only grace period anywhere was `process.stop`'s `force_after`, which belongs
   to the supervisor and ends the child with the system's forced status. So the
   table described three outcomes and the runtime could produce two. The drain
   is now bounded (`GB_SHUTDOWN_GRACE_DEFAULT`, 30 s, `GBASIC_SHUTDOWN_GRACE`
   to override) and the expiry reports `GB_SHUTDOWN_INCOMPLETE_STATUS`.

   124, AND THE ONE CONFLICT, which is ours and not a user's: inside this
   repository 124 is also what `timeout` reports, which `tests/run_all.sh`
   reads as `FAIL TIMEOUT` and `tests/portable.sh`'s shim returns. That is a
   fact about the harness, so it is handled there -- the tier reads the child's
   status through `process.stop` rather than wrapping the fixture in `timeout`.
   The user-facing reason for 124 (the familiar timeout convention) was not
   worth overriding for an internal one our own scripts can be precise about.

   Measured, all four, on Linux (`tests/run_shutdown.sh`, 10 checks):

   | End | Reported |
   | --- | --- |
   | drained and finished | `exit 0` |
   | grace expired, work unfinished | `exit_code=124 signal=0` -- chosen, not killed |
   | forced | `exit_code=-1 signal=9` -- the system's own, untranslated |
   | `exit(3)` while stopping | `3`, overruling both |

   The grace tier needs a drain that CANNOT finish, which needs a request in
   flight the handler never answers, which needs a client -- so the supervisor
   is a gBASIC program (`tests/shutdown/grace_supervisor.bas`) that starts the
   child, reads its port, puts a `curl` in flight and then stops it. A shell
   cannot do this on Windows, where MSYS2 delivers no signal to a native
   process; `process.stop` can, on both.

   WHAT "PRESERVE NATIVE TERMINATION INFORMATION" MEANS ON EACH PLATFORM, since
   the two differ and the difference is not a defect:

   | Forced how | POSIX | Windows |
   | --- | --- | --- |
   | the system killed it | `exit_code -1, signal 9` | `exit_code -1073741510` (`0xC000013A`, a console control event) -- the system's own, untranslated |
   | `process.stop` forced it | `exit_code -1, signal 9` | `exit_code -1, signal 0` |

   The second row's Windows cell looks like lost information and is not. The
   only native code in that case is the exit code **gBASIC itself passed** to
   TerminateProcess (1, src/platform_win32.c), which carries nothing the system
   decided; `-1` is docs/reference.md's documented meaning for "terminated
   rather than exited" and is strictly more informative than echoing our own
   number back. Reporting 1 would also make a forced kill indistinguishable
   from a child that chose `exit(1)`, which is the distinction a supervisor
   most needs. Where the system DOES have something to say -- the first row --
   it already comes through untouched, which the suite measures.

   What is NOT distinguishable on Windows is the mechanism: POSIX names the
   signal, Windows has no field for it. That belongs in the platform-differences
   document (§50.8's "complete documentation of platform differences"), not in a
   change to the contract.
4. Deferred, with the architecture already accommodating it: a Windows service
   host that signals the stop event.
