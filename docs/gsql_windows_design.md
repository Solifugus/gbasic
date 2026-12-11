# G-SQL on Windows

**Status:** Proposal, 2026-12-08. Nothing here is built. Matthew ruled the same
day that G-SQL is in scope for the Windows 1.0 release ("G-SQL is vital").

This note maps each POSIX dependency of G-SQL's owner, client, lease and I/O
layer to the Windows mechanism that replaces it, so the sessions on a Windows
machine implement and test rather than survey. The engine itself (the LSM
store, tables, the SQL layer, keys, serialize) already cross-compiles: the
probe's 53 remaining errors on 2026-12-08 are in `owner.c`, `client.c`,
`net.c` and two `TIME_UTC` lines (docs/windows_port_status.md §32). A compile
count is the floor, not the surface: §1 lists what compiles and would still
fail at run time.

## 1. What a compile cannot see

Counted in the four files on 2026-12-08 (`owner.c`, `client.c`, `lease.c`,
`io.c`, 3,929 lines):

| call | owner | client | lease | io | on Windows |
|---|---|---|---|---|---|
| `close(` | 32 | 10 | 11 | 6 | `closesocket` for a socket; `close` on one compiles and leaks it |
| `read(`/`write(` | 15 | 4 | 16 | 3 | `recv`/`send` for a socket; on one they fail at run time |
| `fcntl(` | 8 | 1 | 0 | 1 | sockets: `ioctlsocket(FIONBIO)`, no-inherit at creation; files: handle flags |
| `poll(` | 1 | 1 | 0 | 0 | `WSAPoll`, sockets only (posix_compat.h maps it) |
| `fork`/`exec`/`setsid` | 1 | 4 | 0 | 0 | `CreateProcessW` (§3) |
| `waitpid`/`kill` | 4 | 6 | 0 | 0 | process handles, or not needed (§3, §6) |
| signals, `alarm` | 7 | 0 | 0 | 0 | §7 |
| `getuid`, `lstat`, `st_ino` | 6 | 0 | 0 | 0 | §4 |
| `flock` | 0 | 0 | 0 | 1 | `LockFileEx` (§8) |
| `fsync`, `rename` | 1 | 0 | 2 | 9 | §9 |

**The rule for the port:** every socket call goes through the platform
seam that exists for the webserver (`gb_sock_*`, include/platform.h), never
`read`/`write`/`close` on a socket, and a source tripwire in the gate holds
it, as `run_ui_vocabulary` holds `ui.c` off Qt's names.

## 2. The socket stays a Unix socket

Windows 10 1803 and later implement `AF_UNIX` stream sockets (`afunix.h`,
`struct sockaddr_un`, a 108-byte path), which is every Windows 1.0 supports.
So the owner's address keeps its kind and the protocol does not change.
Differences that matter:

- no `SOCK_CLOEXEC`: create with `WSASocketW(..., WSA_FLAG_NO_HANDLE_INHERIT)`;
- no `socketpair`: only the forked readers used one (§6);
- no `SO_PEERCRED`: the owner does not ask who connected; the runtime
  directory's access control is what keeps others out (§4);
- the socket file is unlinked with `DeleteFileW` (`unlink` maps to it).

## 3. Starting the owner

POSIX: the client forks an intermediate that `setsid`s, forks the owner
(`execv` of `gbasic --gsql-owner DB FD MODE`), relays its one ready line and
is reaped, so the owner is nobody's child and outlives the program.

Windows: the client starts the owner directly with `CreateProcessW` of its own
executable (`GetModuleFileNameW`) and the same arguments, with
`DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_BREAKAWAY_FROM_JOB`, so
no console, no Ctrl+C from the program's console, and it outlives a job object
that would kill the program's children. The ready pipe's write end is the one
handle inherited (`STARTUPINFOEX` with `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`),
passed as its number where POSIX passes an fd. Standard handles are NUL, as
`/dev/null` is now. No intermediate is needed: a Windows process leaves no
zombie, and the client reads the ready line under its `wait:` itself. A
built program (`--build`) starts the owner the same way, from its own
executable, as on Linux (`run_aot`'s gsql tier).

## 4. The runtime directory and the socket's name

POSIX: `$XDG_RUNTIME_DIR/gbasic`, else `/tmp/gbasic-UID`, made 0700 and
refused when it is a symlink, another user's, or open to others; the socket
named `gsql-DEV-INO.sock` from the database directory's identity.

Windows:

- **where:** `%LOCALAPPDATA%\gbasic\run`, which is per user and readable by
  that user, SYSTEM and administrators by default ACL;
- **the trust check:** the directory is not a reparse point (the symlink
  case), and its owner SID is the current user's (`GetSecurityInfo`); an ACL
  granting anyone else is refused as a mode open to others is, naming it;
- **the identity:** `GetFileInformationByHandle` on the database directory
  (opened with `FILE_FLAG_BACKUP_SEMANTICS`): the volume serial number and the
  64-bit file index replace `st_dev` and `st_ino`, which Windows' `stat`
  answers as 0;
- the 108-byte limit: `%LOCALAPPDATA%` paths are short enough with the
  `gsql-SERIAL-INDEX.sock` name; past 108 the name is refused as a too-long
  path is now (the `/proc/self/fd` shortening is Linux's alone).

## 5. Non-blocking sockets and the loop

`fcntl(F_SETFL, O_NONBLOCK)` becomes `ioctlsocket(FIONBIO, 1)`;
`F_SETFD/FD_CLOEXEC` disappears into the no-inherit flag at creation.
`poll` is `WSAPoll`, which posix_compat.h already maps and whose two
differences the event loop already handles. The owner polls only sockets
once readers are off (§6), so `WSAPoll` serves all of it.

## 6. Forked readers: off on Windows

Readers (docs/gsql_parallel_readers_design.md) are `fork`ed from the owner
with a `socketpair`, holding the owner's snapshot by sharing its memory. No
Windows mechanism shares a process's memory that way. **On Windows the owner
answers every read itself, sliced, exactly as `GBASIC_GSQL_READERS=0` does
today**, which run_gsql_readers' differential tier already holds to give
byte-identical answers. A reader process that opens the files of a snapshot
is possible later; it is not 1.0's. The readers tiers skip on Windows, saying
so.

## 7. Signals

- `SIGPIPE`: Windows sockets do not raise it; `MSG_NOSIGNAL` is defined 0.
- `SIGALRM`, the stop's deadline ("the stop must be able to end us"): a
  watchdog thread that sleeps the deadline and calls `ExitProcess`, started
  where the alarm is set and cancelled where it is cleared.
- `SIGKILL` to a reader: there are none (§6).
- `SIGTERM`/`SIGINT` to the owner: a detached owner has no console, so it is
  stopped over the protocol or by its linger, as now; `TerminateProcess` is
  the last resort a test may use.

## 8. The lease

The I/O layer takes an exclusive `flock` (`src/gsql/io.c`, non-blocking when
asked), which the lease (docs/gsql_lease_design.md) reads as "nobody here is
running". Windows: `LockFileEx` with `LOCKFILE_EXCLUSIVE_LOCK` (and
`LOCKFILE_FAIL_IMMEDIATELY` for the non-blocking form) on the whole file,
released by `UnlockFileEx` or the handle's close, as `flock` is. Liveness by movement is unchanged. On
an SMB share the lock is the server's, which is what the lease relies on
over NFS too; measured on a share before it is claimed.

## 9. Durable writes

- `fsync(fd)` → `FlushFileBuffers(_get_osfhandle(fd))`;
- `fsync` of a directory → nothing: NTFS journals its metadata, and a
  directory handle cannot be flushed; the I/O layer's crash rules say so for
  Windows rather than claim the POSIX order;
- `rename` over an existing file → `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING
  | MOVEFILE_WRITE_THROUGH)`, atomic on NTFS for a file on one volume;
- a file another process has open cannot be deleted or replaced unless it was
  opened with `FILE_SHARE_DELETE`: every file the store opens is opened with
  it, or compaction's replace fails while a reader holds the old file;
- paths are UTF-8 in gBASIC and wide on Windows: every call here goes through
  the `W` API with a conversion, so a database under a non-ASCII path works.

`run_gsql_io`'s crash harness simulates POSIX rules; on Windows it runs as
is (it does not touch the real file system's ordering), and the claim made
for Windows is NTFS's journal, stated, not measured by it.

## 10. How it is held

- the probe (`tools/cross-build-windows.sh`) reaches 0 errors in `src/gsql/`;
- on Windows, through `tests/run_windows_suite.sh`: run_gsql_module,
  run_gsql_owner (its readers tier skipping, §6), run_gsql_readers'
  differential with readers off, run_gsql_sql, run_gsql_paths,
  run_gsql_shell, the gsql cookbook, and run_aot's gsql tier once `--build`
  exists on Windows;
- a source tripwire: no `read`/`write`/`close` on a socket in `src/gsql/`
  outside the `gb_sock_*` seam;
- a database made on Linux opens on Windows and the reverse (serialize v3 and
  format 1 are little-endian and portable by design; this is the measurement).

## 11. Decided here (implementation, recorded for review)

1. `%LOCALAPPDATA%\gbasic\run` as the runtime directory.
2. No intermediate process; `CreateProcessW` detached, breaking away from jobs.
3. Readers off on Windows for 1.0.
4. A watchdog thread for the stop's deadline.
5. Directory fsync a no-op, stated.
