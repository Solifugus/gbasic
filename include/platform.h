/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
 *
 * platform.h -- the Linux-specific surface of gBASIC, in one place.
 *
 * WHY THIS FILE EXISTS. Before it, there were ZERO platform conditionals in the
 * tree: the only `_MSC_VER` in the repository is inside bison's generated
 * parser. Linux was not a supported target, it was an assumption, spread through
 * a 39,000-line eval.c. Measured against the source, the Linux-specific surface
 * is THREE MECHANISMS -- which is small enough that keeping them in one file is
 * worth more than the file costs, and small enough that a port is a day's work
 * on the mechanisms rather than a month of `#ifdef` archaeology.
 *
 * It is extracted BEFORE either port and with only the Linux bodies written, so
 * the gate proves the extraction changed nothing. That is the whole point of
 * doing it first: a refactor whose correctness rests on a machine nobody here
 * owns is not a refactor, it is a guess.
 *
 * WHAT IS DELIBERATELY NOT HERE. Everything already portable POSIX stays where
 * it is. The event loop uses poll(), not epoll -- usually the thing that blocks
 * a port and already fine. fork+exec, waitpid, fcntl, flock, termios, dirent and
 * the sockets are POSIX and work on macOS unchanged; on Windows almost none of
 * them do, and that is a Tier-2 problem this file is the right shape for rather
 * than the thing it solves today.
 *
 * WHAT A PORT MUST ANSWER. Each function below states the Linux mechanism, the
 * property RELIED ON, and what is unresolved elsewhere. The property matters
 * more than the call: a substitute that provides the call and not the property
 * is how a platform port produces an ordinary-looking wrong answer.
 */
#ifndef GBASIC_PLATFORM_H
#define GBASIC_PLATFORM_H

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>
#include <time.h>
#include <fcntl.h>

/* What separates the directories of a search list such as GBASIC_PATH: `;` on
 * Windows, as PATH there does, since a drive (`C:\lib`) holds a `:`; `:`
 * elsewhere (gBASIC Studio's ask, 2026-11-28). */
#ifdef _WIN32
#define GB_PATH_LIST_SEP ';'
#define GB_PATH_LIST_SEP_TEXT ";"
#else
#define GB_PATH_LIST_SEP ':'
#define GB_PATH_LIST_SEP_TEXT ":"
#endif

/* open()'s binary flag, for every file gBASIC creates with open(2). Windows'
 * open defaults to TEXT mode, so write() turns each "\n" into "\r\n": the
 * session cache came back with a CR on every line (measured, run_repl.sh) where
 * the program typed none. POSIX has no such mode and no such flag, so 0. */
#ifdef O_BINARY
#define GB_O_BINARY O_BINARY
#else
#define GB_O_BINARY 0
#endif

/* The path of the running executable.
 *
 * LINUX: readlink("/proc/self/exe").
 * RELIED ON: the answer cannot change during a run, and it is the REAL binary
 *   even when invoked through a symlink or a relative path -- which is what
 *   makes the released tarball relocatable, asserted by the build
 *   ("it finds its own stdlib after being moved") and by run_relocatable.sh.
 * macOS: _NSGetExecutablePath(), which may return a path needing realpath().
 * Windows: GetModuleFileNameW().
 *
 * Writes a NUL-terminated path into buf. Returns 1 on success, 0 on failure --
 * and a caller must handle 0, because a failure here is not fatal: the stdlib
 * also resolves via GBASIC_PATH and the compiled-in install prefix.
 */
int gb_exe_path(char *buf, size_t size);

/*
 * Windows: the folder holding gBASIC's build tools (docs/aot_windows_design.md
 * §8) -- clang and its libraries under bin\ and lib\, LLVM's DLL, gBASIC's
 * runtime under lib\gbasic\ -- as `$GBASIC_BUILD_TOOLS` names it, else the
 * installed optional package gBASIC.BuildTools when this gbasic runs from its
 * MSIX package. '/' separators, no trailing one. 0 when there is none, and
 * always on POSIX, where the system's compiler is --build's.
 */
int gb_build_tools_dir(char *buf, size_t size);

/* A socket pair for actor mailboxes.
 *
 * LINUX: socketpair(AF_UNIX, SOCK_SEQPACKET).
 * RELIED ON, AND THIS IS THE LOAD-BEARING ONE: message boundaries are preserved,
 *   so ONE READABLE EVENT IS EXACTLY ONE WHOLE FRAME and sendmsg is
 *   all-or-nothing. The GI bridge's mailbox source and the `watch(inbox.messages)`
 *   delivery path both rest on it; without it a reader can see half a message and
 *   nothing says so.
 * macOS: has no SOCK_SEQPACKET on AF_UNIX, and SOCK_DGRAM -- which this file
 *   called "the candidate" until 2026-10-10 -- IS NOT ONE. It preserves
 *   boundaries, which is the framing property, and it DOES NOT HAVE
 *   END-OF-FILE. Measured on Linux, where both types exist, by
 *   tests/channel_peek_probe.c:
 *
 *       SOCK_SEQPACKET   peer closes -> recv returns 0
 *       SOCK_DGRAM       peer closes -> recv BLOCKS FOREVER
 *
 *   src/actor.c reads a zero-length frame as "the peer closed" -- sound only on
 *   a socket with EOF semantics -- so over SOCK_DGRAM an actor whose peer exits
 *   would leave the reader blocked instead of reporting a clean shutdown. A
 *   HANG, not a failure, which is the one outcome a suite cannot tell from slow.
 *   So macOS needs what Windows needed: a STREAM socket with an explicit length
 *   prefix in the channel layer. That is a rework, not a flag.
 * Windows: AF_UNIX is stream-only, so the property cannot be bought from the
 *   socket at all and the channel layer needs an explicit length prefix, which
 *   src/actor.c does not have today.
 *
 * Returns 1 on success, 0 on failure.
 */
int gb_channel_socketpair(int sv[2]);

/* How long is the next whole frame on a channel socket, WITHOUT consuming it.
 *
 * LINUX: recv(fd, NULL, 0, MSG_PEEK | MSG_TRUNC). Linux extends recv so that
 *   MSG_TRUNC as an INPUT flag means "tell me the datagram's real length", which
 *   lets a reader size its buffer exactly with a zero-byte read.
 * EVERYWHERE ELSE: that is a Linux extension, and POSIX defines MSG_TRUNC only
 *   as an OUTPUT flag in msg_flags. macOS defines the constant, so
 *   `recv(fd, NULL, 0, MSG_PEEK | MSG_TRUNC)` COMPILES THERE AND ANSWERS 0 --
 *   and src/actor.c reads 0 as "the peer closed", because a real frame always
 *   carries the serializer's 4-byte header. So every receive would have looked
 *   like a clean shutdown: actors would simply never deliver a message, with
 *   nothing raised and nothing to grep for. The portable form peeks with a real
 *   buffer and grows while msg_flags reports MSG_TRUNC, which asks the same
 *   question using only what POSIX guarantees.
 *
 * Returns the length, 0 if the peer closed, or -1 with errno set (EINTR is the
 * caller's to retry).
 */
ssize_t gb_channel_peek_len(int fd);

/* Arm "this process dies when its parent does", at the kernel level.
 *
 * LINUX: prctl(PR_SET_PDEATHSIG, SIGTERM).
 * THE PROMISE THIS KEEPS is docs/reference.md's, in bold: "nothing this
 *   interpreter started outlives it". A userspace sweep at teardown cannot keep
 *   it, because a SIGKILL never reaches the sweep -- which is how four gBASIC
 *   children were once found still sleeping two days after the runs that started
 *   them. run_process_lifetime.sh tests it from the observable side.
 * macOS: HAS NO EQUIVALENT. kqueue EVFILT_PROC/NOTE_EXIT is the mechanism and it
 *   needs a watcher, so this is A DESIGN DECISION rather than a substitution. On
 *   macOS this is a no-op, so run_process_lifetime.sh SHOULD GO RED there -- the
 *   promise genuinely is not kept yet, and a gate that said otherwise would be
 *   the lie this codebase spends most of its effort avoiding.
 * Windows: a Job Object with JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE.
 *
 * DELIBERATELY NARROW: the caller between fork and exec ALSO re-checks
 * getppid() against the pid it recorded, for the race where the parent died
 * before the arming landed. That check is pure POSIX and stays with its caller
 * -- a platform file holding portable logic is a platform file people stop
 * trusting to be only about platforms.
 *
 * Returns nothing: a forked child three lines from exec can do nothing useful
 * with a failure.
 */
void gb_arm_parent_death(void);

/* ---------------------------------------------------------------------------
 * THE SOCKET SEAM.
 *
 * On POSIX a socket IS a file descriptor and every one of these is a no-op or a
 * one-liner. They exist because on Windows a socket is a SOCKET, not an fd:
 * `close()` on one leaks it, and `fcntl()` does not apply. Neither mistake is
 * visible to a compiler -- both fail at RUNTIME while building cleanly -- so the
 * seam is introduced on POSIX, where the gate can prove it changed nothing, the
 * same way the three mechanisms above were.
 *
 * `WSAPoll` TAKES SOCKETS ONLY, AND THAT TURNS OUT NOT TO BLOCK TIER 1 --
 * a CORRECTION to what this comment said when it was first written, on
 * 2026-09-29, after counting what the loop actually polls instead of assuming.
 *
 *   THE MAIN EVENT LOOP IS ALL SOCKETS: the listening socket, accepted clients,
 *   libcurl's transfer fds, and -- only when actors are in use -- the mailbox.
 *   Measured: the pollfd set it builds contains ZERO process pipes. So WSAPoll
 *   serves it, and the loop needs no redesign for Tier 1.
 *
 *   THE PIPES ARE SOMEWHERE ELSE. `process.run` and `process.poll` each poll a
 *   child's stdout/stderr in their OWN poll call, not in the event loop. Those
 *   two need a Windows mechanism of their own (overlapped I/O, or
 *   PeekNamedPipe), which is work confined to two functions rather than an
 *   architecture.
 *
 *   The first version of this note claimed the loop mixed pipes with sockets and
 *   therefore needed IOCP or WSAEventSelect-plus-threads. That was reasoned from
 *   "the tree polls pipes somewhere" and was wrong. It is recorded rather than
 *   quietly edited, because a scary estimate that nobody re-measures is how a
 *   port gets abandoned before it starts.
 *
 * Each returns 1 on success and 0 on failure.
 */
int gb_net_init(void);                        /* WSAStartup; nothing on POSIX */
int gb_sock_close(int fd);                    /* close vs closesocket */
/* SO_SNDTIMEO and SO_RCVTIMEO, in MILLISECONDS -- which is the portable unit
 * rather than a convenience: Winsock's option value is a DWORD of milliseconds
 * and POSIX's is a `struct timeval`, so the same setsockopt call cannot serve
 * both. Passing a timeval through Winsock's `const char *` parameter is a
 * compile error there, which is how src/modules/ldap.c was found to have never
 * been built on Windows (2026-12-16). */
int gb_sock_set_timeouts(int fd, int milliseconds);
int gb_sock_set_blocking(int fd, int blocking); /* fcntl vs ioctlsocket FIONBIO */
/* Whether a child inherits the socket: FD_CLOEXEC vs HANDLE_FLAG_INHERIT. Not
 * gb_set_cloexec, which takes a C-runtime fd and on Windows would look the
 * socket's value up as one. */
int gb_sock_set_inherit(int fd, int inherit);
/* After a failed recv/send/accept on a non-blocking socket: was it only "not
 * yet"? errno EAGAIN/EWOULDBLOCK on POSIX; WSAEWOULDBLOCK on Windows, where a
 * socket call never sets errno, so testing errno there reads whatever an
 * unrelated call left in it -- and a client was dropped for a stale value. */
int gb_sock_would_block(void);

/* ---------------------------------------------------------------------------
 * PORTABLE C LIBRARY GAPS.
 *
 * Unlike the mechanisms above these are not design questions: each is a POSIX
 * function the Windows C runtime (UCRT) spells differently, with the same
 * meaning. They are here rather than as `#ifdef`s at their call sites because
 * eval.c calls most of them from several places, and one seam is one thing to
 * get right.
 */

/* setenv(name, value, 1) / unsetenv(name). Windows: _putenv_s, where an EMPTY
 * value removes the variable -- so Windows cannot hold an environment variable
 * set to the empty string, and gb_setenv(name, "") there is an unset. Returns 1
 * on success, 0 on failure. */
int gb_setenv(const char *name, const char *value);
int gb_unsetenv(const char *name);

/* localtime_r / gmtime_r: the thread-safe forms, writing into `out`. Return
 * `out`, or NULL on failure, as POSIX does. Windows: localtime_s / gmtime_s,
 * whose argument order is REVERSED and which return an errno rather than the
 * pointer -- the kind of difference a bare macro would get wrong silently. */
struct tm;
struct tm *gb_localtime(const time_t *t, struct tm *out);
struct tm *gb_gmtime(const time_t *t, struct tm *out);

/* timegm: civil fields interpreted as UTC, to epoch seconds. Not POSIX at all
 * (a BSD/glibc extension), which is why it needs a seam even on POSIX-like
 * systems that lack it. Windows: _mkgmtime. */
time_t gb_timegm(struct tm *tm);

/* mktime: LOCAL civil fields to an instant (tm_isdst -1 = work it out).
 * Windows: neither this nor the three above use the C runtime, which refuses
 * every instant before 1970 there -- epoch() of a 1950 datetime raised on
 * Windows and answered on Linux (measured). They are calendar arithmetic plus
 * the local zone's offset from Windows' ICU, which carries historical rules and
 * honours TZ=Area/City the way Linux does (Windows' C runtime misreads such a
 * TZ silently). An ambiguous or skipped local time resolves as zone_resolve
 * does: the earlier instant, or the pre-transition offset's reading. */
time_t gb_mktime(struct tm *tm);

/* mkdir(path, mode). Windows: _mkdir(path), which has no mode -- permissions
 * there are ACLs, and the 0777 every caller here passes means "the default",
 * which is what _mkdir gives. Returns 0 on success, -1 with errno set, exactly
 * like mkdir, because the callers test errno == EEXIST and that distinction is
 * what makes `make_dir` usable as a cross-process lock (see run_dir_builtins).
 *
 * UNVERIFIED ON WINDOWS: a path is UTF-8 in gBASIC and _mkdir takes the ANSI
 * code page unless the process runs under a UTF-8 code page. The intended
 * answer is the UTF-8 activeCodePage manifest (Windows 10 1903+), which fixes
 * every narrow-string path call in the tree at once rather than converting at
 * each one -- not yet built or measured. */
int gb_mkdir(const char *path, int mode);

/* flock(fd, LOCK_EX) / flock(fd, LOCK_UN): a whole-file advisory lock that
 * BLOCKS until granted and is released by the OS when the process dies --
 * which is what `with lock(...)` relies on (run_lock_signal.sh measured that
 * the kernel release is the whole of the cleanup). Windows: LockFileEx on ONE
 * BYTE far past any real end-of-file, because Windows locks are MANDATORY for
 * the range they cover and `with lock(f)` writes the very file it locks --
 * covering the contents made that write fail (measured; see platform_win32.c).
 * A byte no data reaches makes the lock advisory, as flock is. Returns 0 / -1. */
/* GB_LOCK_TRY takes the lock only if nobody holds it: -1 with errno
 * EWOULDBLOCK when another process does (book gap G42). */
enum { GB_LOCK_RELEASE = 0, GB_LOCK_EXCLUSIVE = 1, GB_LOCK_TRY = 2 };
int gb_flock(int fd, int op);
/* When a process started (book gap G64), as epoch seconds, or -1 where the platform does
 * not say (read from /proc on Linux). Two answers that differ for one pid mean
 * the pid was reused. */
long long gb_process_started(long pid);

/* realpath(path, NULL): the canonical absolute path of an EXISTING file, with
 * every symlink resolved, malloc'd; NULL if it cannot be resolved. web.static's
 * containment check rests on "canonicalize, then compare" (run_web_routes.sh),
 * so a substitute that did not resolve links would serve files outside the
 * root. Windows: GetFinalPathNameByHandleW on an opened handle -- which, like
 * realpath, requires existence and follows links -- then UTF-8, with every
 * separator written as `/` (C:/Users/...) so that gBASIC's `/`-based path
 * handling works unchanged on Windows. */
char *gb_realpath(const char *path);

/* A file's (or directory's) last-modification time as SECONDS SINCE THE EPOCH,
 * UTC, following links as stat() does. 0 / -1 with errno set.
 *
 * Not stat()'s st_mtime on Windows, because the C runtime COMPUTES that field:
 * it turns the file's UTC FILETIME into local time with the SYSTEM zone and
 * back with TZ, so whenever TZ names a different zone the "epoch" is shifted
 * by the difference -- measured, TZ=UTC on a UTC-5 machine read a file stamped
 * 2020-01-01T00:00Z as 1577818800, five hours early, while gBASIC's own local
 * time honoured TZ correctly. Windows keeps the real UTC time; this reads it. */
int gb_file_mtime(const char *path, time_t *out);

/* A file's PERMISSIONS, which are two different questions and both are
 * answered because conflating them is the classic bug.
 *
 * `mode` is WHAT THE FILE SAYS: the permission bits, 0..07777. `readable` /
 * `writable` / `executable` are WHAT THIS PROCESS CAN DO, from access(2) --
 * root reads a file whose mode is 0000, and a 0644 file on a read-only mount
 * is not writable, so a program asking "can I read this?" must not be handed
 * the bits. `executable` is -1 for UNKNOWN rather than 0, which is the Windows
 * answer: there is no execute bit there and executability is decided by the
 * file's extension, so reporting `false` would be a claim nothing supports.
 *
 * Windows `mode` comes from _wstat, which SYNTHESISES 0666 or 0444 from the
 * read-only attribute -- it is what the platform can say, and the reference
 * says so beside the call rather than presenting it as POSIX bits. 0 / -1. */
typedef struct {
    unsigned mode;
    int readable;
    int writable;
    int executable;   /* 1 yes, 0 no, -1 unknown */
    /* WHO the bits are about (book gap G65): the owning user and group, ids
       and names; -1 and "" where the platform does not say (Windows) or the
       id has no name on this machine */
    long owner_id;
    long group_id;
    char owner_name[64];
    char group_name[64];
} GbPermissions;
int gb_permissions(const char *path, GbPermissions *out);
/* The space on the filesystem holding `path` (Transward §11.1), in bytes:
 * `total` its size, `free` what is not in use, `available` what an
 * unprivileged writer may still use -- below `free` where the filesystem
 * keeps a reserve for root (ext4's 5%), and the one that fills first for a
 * service account. statvfs(3) on POSIX (f_blocks, f_bfree, f_bavail, each
 * times f_frsize); GetDiskFreeSpaceExW on Windows, given the folder holding
 * `path` when it is a file, whose `available` is what this user's quota
 * leaves. 0, or -1 with errno set (ENOENT for a path that is not there). */
int gb_disk_space(const char *path, unsigned long long *total, unsigned long long *free_bytes,
                  unsigned long long *available);
/* This process's user, the one access(2) answers for: its id and name, or -1
 * and "" where the platform does not say. */
long gb_current_user(char *name, size_t cap);

/* chmod(path, mode). POSIX honours every bit.
 *
 * WINDOWS HAS ONE BIT OF THE TWELVE: `*dropped` is set when bits could not be
 * expressed, so the caller can WARN rather than refuse -- the ruling being to
 * keep the divergence minimal and NAMED rather than to refuse the operation, so
 * a program hardening a file on Windows still gets the one bit Windows has
 * (the read-only attribute, from the owner write bit). NO ACL IS ATTEMPTED:
 * src/platform_win32.c is syntax-checked against real windows.h and executed
 * by nothing in this gate, and ACL code that is subtly wrong about permissions
 * is worse than an honest warning. 0 / -1 with errno set. */
int gb_chmod(const char *path, unsigned mode, int *dropped);

/* Set a file's last-modification time, SECONDS SINCE THE EPOCH, UTC -- the
 * write half of `gb_file_mtime`, which has been readable since the port and
 * which `copy` does not preserve. Windows: SetFileTime on an opened handle,
 * for the reason `gb_file_mtime` gives at length -- the C runtime's st_mtime
 * is COMPUTED through two timezone conversions, so the epoch it reports is
 * shifted whenever TZ names a zone other than the system one. Second
 * resolution, because a gBASIC `datetime` has no sub-second field and
 * inventing one would be fabricating precision. 0 / -1. */
int gb_set_mtime(const char *path, time_t when);

/* Create a SYMLINK at `path` pointing at `target`. `why` names the reason on
 * failure, which matters here more than elsewhere: on Windows creating one
 * needs SeCreateSymbolicLinkPrivilege, held by an elevated process or under
 * Developer Mode, and the bare "permission denied" that comes back sends an
 * author to look at the filesystem rather than at Windows policy -- so the
 * message NAMES the privilege. 0 / -1. */
int gb_symlink(const char *target, const char *path, char *why, size_t why_size);

/* Is this path a SYMLINK (or, on Windows, any reparse point -- a symlink,
 * a directory junction or a mount point)? 1 yes, 0 no, and 0 also when the
 * path cannot be interrogated at all, because a caller that cannot read it is
 * not going to walk into it either.
 *
 * WHY IT IS A PLATFORM FUNCTION. The one caller is the recursive glob, which
 * must not descend through a link: `ln -s .. loop` makes a walk run forever,
 * and a HANG reports nothing at all. `lstat`/`S_ISLNK` would have been two
 * lines, and both are POSIX -- absent on MinGW, where `src/eval.c` is also
 * compiled, which is the same wall that ruled out `getline` for the streaming
 * read. Windows is NOT the no-op case here either: a directory junction is
 * exactly the cycle this exists to refuse, and `C:\Users\All Users` is one by
 * default, so the Windows body tests the reparse-point attribute rather than
 * returning 0. */
int gb_is_symlink(const char *path);

/* `stat`, FOLLOWING A LINK TO ITS TARGET -- which is what every caller in
 * src/eval.c assumes and what POSIX stat does. Windows' C-runtime stat does
 * NOT: MEASURED 2026-10-17, it answers rc=0 on a DANGLING directory junction,
 * while opening the same path (which follows) fails. So `exists()` answered
 * true for a link to nothing, and `file_type`, the listing and `file_size` of
 * any link described the link rather than what it points at
 * (docs/windows_port_status.md §28-§29).
 *
 * POSIX: stat. WINDOWS: for a reparse point, resolve it with gb_realpath (which
 * opens it, following) and stat the target; a link whose target cannot be
 * opened is ENOENT, as on POSIX. Not a reparse point: stat, unchanged. */
struct stat;
int gb_stat(const char *path, struct stat *out);

/* REMOVING A FILE, AND REMOVING A LINK, for `remove_tree`'s walk. Both are
 * `unlink` on POSIX, where a read-only FILE is removed happily (the
 * directory's write permission governs) and a link is removed without being
 * followed. Windows differs on both, MEASURED 2026-10-17 (§28):
 *
 *   gb_remove_file -- `unlink` fails with EACCES on FILE_ATTRIBUTE_READONLY,
 *   so a tree holding one stopped part-way. Clear the attribute and retry ONCE,
 *   as `rd /s` and PowerShell's -Force do; if the retry fails too the
 *   attribute is put back, so a refusal leaves the file as it was.
 *
 *   gb_remove_link -- a DIRECTORY reparse point (a directory symlink or a
 *   junction) is a directory to Windows: `unlink` refuses it and
 *   RemoveDirectoryW removes the link without touching the target. A file
 *   symlink is DeleteFileW. Never followed, on either platform. */
int gb_remove_file(const char *path);
int gb_remove_link(const char *path);

/* READING A DIRECTORY. MEASURED 2026-10-17: past 260 characters MinGW's
 * opendir/readdir return an EMPTY listing with no error, though make_dir,
 * exists, write and read all work at that depth on the same machine (manifest
 * longPathAware, LongPathsEnabled=1). So `list()` answered "nothing here" for a
 * folder holding a file, and remove_tree, seeing it empty, failed at rmdir with
 * "Directory not empty" -- the §28 depth case, which never reached its bound.
 *
 * POSIX: opendir/readdir/closedir. WINDOWS: FindFirstFileExW on the `\\?\`
 * form of the full path, so the limit is gone whether or not the system has
 * long paths enabled. Names are UTF-8. `.` and `..` are reported where the
 * filesystem has them, as readdir does, so callers keep skipping them.
 *
 * gb_readdir answers the next name, or NULL: at the end with errno UNTOUCHED
 * (as readdir), on a read error with errno set. The name is valid until the
 * next call on the same handle. */
typedef struct GbDir GbDir;
GbDir *gb_opendir(const char *path);
const char *gb_readdir(GbDir *dir);
int gb_closedir(GbDir *dir);

/* An EMPTY directory, with gb_remove_file's read-only retry. MEASURED
 * 2026-10-17: Windows rmdir refuses a directory carrying
 * FILE_ATTRIBUTE_READONLY with EACCES -- and that is not exotic, since Windows
 * sets the attribute on any folder with a customised icon. POSIX: rmdir. */
int gb_remove_dir(const char *path);

/* Set (on=1) or clear (on=0) close-on-exec / non-inheritance on an fd.
 * Windows: SetHandleInformation(HANDLE_FLAG_INHERIT) on the fd's OS handle.
 * Returns 0 / -1. */
int gb_set_cloexec(int fd, int on);

/* fsync. Windows: _commit. Returns 0 / -1. */
int gb_fsync(int fd);

/* Is a process with this id still running? kill(pid, 0) on POSIX, counting
 * EPERM as alive (it exists, it is just not ours). Windows: OpenProcess and
 * GetExitCodeProcess. Used by the prompt to tell a live session's cache file
 * from an orphan's. */
int gb_process_alive(long pid);

/* Install `handler` for `sig`. `restart`: a blocking read interrupted by the
 * signal resumes rather than failing with EINTR (SA_RESTART).
 * WINDOWS DIFFERS IN A WAY THAT MATTERS: signal() there resets the handler to
 * the default once it fires, so a second Ctrl-C would kill the prompt. The
 * Windows body re-arms before calling the handler. Windows has no SA_RESTART;
 * what a console read does on Ctrl-C there is UNMEASURED. Returns 0 / -1. */
int gb_on_signal(int sig, void (*handler)(int), int restart);

#ifdef _WIN32
/* process.run's LAUNCH-AND-DRAIN half, for Windows. POSIX keeps its fork/exec
 * path in src/eval.c unchanged; option parsing is shared, and the two will
 * converge on one seam when process.start is ported, once there are two real
 * implementations to shape it from rather than one and a guess.
 *
 * Runs argv[0] with argv[1..] (NULL-terminated), stdout and stderr captured,
 * stdin inherited. `cwd` may be NULL. The environment is the parent's MERGED
 * with env_names[i] = env_values[i] (a NULL value unsets) -- process.run's
 * documented `env` semantics, with names compared case-insensitively as Windows
 * does. timeout_ms < 0 means none.
 *
 * THE PROPERTIES KEPT, each the Windows form of a POSIX one:
 *   - the child runs in a JOB OBJECT with KILL_ON_JOB_CLOSE, so a timeout ends
 *     the whole tree (POSIX: kill the process group) and an interpreter killed
 *     outright takes its children with it (POSIX: PR_SET_PDEATHSIG);
 *   - exactly three handles are inherited, by an explicit handle list (POSIX:
 *     close-on-exec on everything else);
 *   - both pipes are drained concurrently, so a child filling one cannot
 *     deadlock against a parent reading the other (POSIX: poll over both).
 *
 * WHAT DIFFERS, and is reported rather than papered over:
 *   - there are no signals: `signal` is always 0, and a timed-out child reports
 *     exit_code -1 with timed_out true;
 *   - CreateProcess searches the application's directory and the CURRENT
 *     directory before PATH, and appends only ".exe" -- so a ".bat"/".cmd"
 *     script needs `cmd /c`, unlike execvp running a script with a shebang.
 *
 * Returns 0 when the child ran (res filled; res->out/err malloc'd, caller
 * frees), 1 when it could not be LAUNCHED (res->why says why; nothing to
 * free), -1 on an internal failure reading its output. */
typedef struct {
    int    exit_code;
    int    timed_out;
    char  *out;
    size_t out_len;
    char  *err;
    size_t err_len;
    char   why[512];
} GbRunResult;

/* `input`, when not NULL, is the child's whole standard input (process.run's
 * `input:`), `input_len` bytes; NULL gives it this process's own */
int gb_run_capture(char *const argv[], const char *cwd,
                   const char *const *env_names, const char *const *env_values,
                   size_t env_count, long timeout_ms, const char *input, size_t input_len,
                   GbRunResult *res);

/* process.start's LIVE CHILD, for Windows: the same launch as gb_run_capture
 * (one function, so the two cannot disagree), but handed back running.
 *
 * THE PIPES ARE C-RUNTIME FILE DESCRIPTORS (_open_osfhandle), so src/eval.c's
 * read/write/close on them work unchanged; what does not is non-blocking
 * reading, which gb_child_read provides with PeekNamedPipe. `in_fd` is -1
 * unless want_stdin (process.start's `stdin: "pipe"`); otherwise the child
 * inherits ours, as on POSIX.
 *
 * The child gets its own PROCESS GROUP (CREATE_NEW_PROCESS_GROUP), the Windows
 * form of POSIX's setpgid: it is what lets gb_child_stop address it, and, as on
 * POSIX, a Ctrl-C typed at the console is not delivered to it. */
typedef struct {
    long  pid;
    void *process;      /* HANDLE; NULL once released */
    void *job;          /* HANDLE or NULL */
    int   out_fd;
    int   err_fd;
    int   in_fd;
    void *stop_event;   /* HANDLE: the polite stop that needs no console (gb_stop_event_watch) */
} GbChild;

/* NAMED TIME ZONES on Windows, through the ICU that ships with Windows 10 1903
 * and later (System32\icu.dll): the full IANA database, kept current by
 * Windows Update, and the same 1903 floor the UTF-8 manifest already sets.
 * POSIX uses /usr/share/zoneinfo and the TZ variable instead, neither of which
 * exists on Windows in a form an IANA name can use.
 *
 * gb_zone_known: 1 for a zone ICU knows, 0 for one it does not, -1 when ICU
 * itself is unavailable (Windows older than 1903) -- distinguished so the
 * caller does not report an absent DATABASE as a misspelled NAME.
 *
 * gb_zone_offset: the zone's total UTC offset (standard + daylight), in
 * seconds, at the UTC instant `utc_epoch`. 0 on success, -1 on failure. Both
 * civil-to-instant and instant-to-civil are built from this one question in
 * src/eval.c, so ICU is asked only what it is unambiguous about. */
int gb_zone_known(const char *zone);
int gb_zone_offset(const char *zone, long long utc_epoch, int *offset_seconds);

/* process.which: the path CreateProcess WOULD RUN for `name`, malloc'd, or NULL.
 *
 * The contract is POSIX's "the path execvp would run", and its point is that
 * asking first never disagrees with running -- so this follows CreateProcess's
 * own search and NOT PATHEXT, which CreateProcess ignores: a `which` that found
 * "tool.bat" through PATHEXT would answer yes for a command process.run then
 * cannot launch. Order, as CreateProcess documents it: the program's own
 * directory, the current directory, System32, the 16-bit System directory, the
 * Windows directory, then each PATH entry (`;`-separated, quotes stripped).
 * ".exe" is appended when the name's last component has no extension. A name
 * containing a separator or a drive is a path, checked as given (plus ".exe"
 * on the same rule). Only a REGULAR FILE answers -- never a directory. The
 * answer is written with `/`, like gb_realpath. */
char *gb_which(const char *name);

/* What process.start asks of the launch beyond argv, cwd and env.
 *
 * out_fd / err_fd: -1 is a pipe the parent reads (the default); -2 is the
 * parent's own handle (`inherit`); any other value is a C-runtime fd the
 * caller opened (`null` is NUL, a file is opened for append) that the child
 * gets a copy of. The caller still owns and closes it.
 *
 * share_sockets: listening sockets (SOCKET values) handed to the child BY
 * HANDLE INHERITANCE, in the explicit inherit list like the standard handles,
 * made inheritable only for the length of the launch. Their handle values are
 * the same in the child, which reads them from LISTEN_SOCKETS (see
 * gb_parent_pid for why there is no LISTEN_PID).
 *
 * memory_limit: > 0 sets the job's per-process committed-memory limit
 * (JOB_OBJECT_LIMIT_PROCESS_MEMORY), the Windows form of RLIMIT_DATA: an
 * allocation past it fails in the child. Set before the child is resumed, so
 * no allocation of its own precedes it. A job the system refuses is a launch
 * failure when a limit was asked for, never a limit silently not applied. */
typedef struct {
    int want_stdin;
    int out_fd;
    int err_fd;
    const int *share_sockets;
    size_t share_count;
    long long memory_limit;
} GbChildOptions;

/* 0 started (*child filled), 1 could not be launched (why says why). */
int gb_child_start(char *const argv[], const char *cwd,
                   const char *const *env_names, const char *const *env_values,
                   size_t env_count, const GbChildOptions *options, GbChild *child,
                   char *why, size_t why_size);

/* A file opened for APPEND AT THE HANDLE (FILE_APPEND_DATA without
 * FILE_WRITE_DATA), created if absent, as a non-inheritable CRT fd, or -1 with
 * errno. The C runtime's O_APPEND is the runtime seeking before each of ITS
 * writes; a child given a copy of that handle writes at offset 0 over what
 * was there. Only an append-only handle appends whoever writes through it. */
int gb_open_append(const char *path);

/* The process that created this one, or -1. LISTEN_PID cannot exist on
 * Windows: the environment is fixed at CreateProcess, before the child's pid
 * is known. So the supervisor names ITSELF (LISTEN_PARENT) and the child
 * checks that against its real parent -- which a grandchild that inherited
 * the variables does not share, the case LISTEN_PID is there to catch. */
long gb_parent_pid(void);

/* The child's peak working set in bytes (POSIX's ru_maxrss), or -1. Asked of
 * the process handle, which stays valid after exit until released. */
long long gb_child_peak_memory(GbChild *child);

/* NEVER BLOCKS. >0 bytes read into buf; 0 end of file (the child closed its end
 * and nothing is left); -1 nothing available right now; -2 an error. */
int gb_child_read(int fd, char *buf, size_t cap);

/* NEVER BLOCKS. 1 and *exit_code once the process has exited, else 0. */
int gb_child_exited(GbChild *child, int *exit_code);

/* force = 0: the POLITE stop -- CTRL_BREAK to the child's process group, the
 * nearest Windows has to SIGTERM; a child may handle it and keep running, which
 * is the same bargain SIGTERM strikes. Ctrl-Break needs a console shared with
 * the child, which a supervisor run as a service or a scheduled task does not
 * have, so the child's stop event is signalled too, and a gbasic child acts on
 * either the same way (gb_stop_event_watch; docs/windows_port_status.md §36).
 * A child that is not gbasic and has no console hears neither.
 * force = 1: TerminateJobObject (the whole tree), the form of SIGKILL. */
void gb_child_stop(GbChild *child, int force);

/* Done with the handle: closes the process handle and RETIRES the job -- closed
 * at once if the tree has exited, otherwise kept so KILL_ON_JOB_CLOSE ends it
 * when the interpreter exits (the orphan bargain POSIX strikes in eval.c).
 * Does not touch the fds. Idempotent. */
void gb_child_release(GbChild *child);

/* `spawn` on Windows: `exe --actor ENTRY PROGRAM --actor-inbox PATH
 * --actor-control HANDLE`, launched as process.start launches (a job with
 * KILL_ON_JOB_CLOSE, its own process group, an explicit inherit list) with the
 * parent's standard handles and ONE more: the write end of `control_fd`, a
 * pipe the child reports ready ('R') or failed ('E') on. 0 started, 1 not
 * (why says why). The caller still owns control_fd. `exe` is run, told it is
 * `argv0` (a built program's GB_AOT_INTERNAL_ARGV0). */
int gb_actor_launch(const char *exe, const char *argv0, const char *entry, const char *program,
                    const char *inbox_path, int control_fd, GbChild *child,
                    char *why, size_t why_size);

/* The child's side: the inherited handle `spec` names, as a writable CRT fd
 * (-1 if it is not a handle number). */
int gb_fd_from_inherited(const char *spec);
#endif

/* Fill buf with n bytes from the operating system's CRYPTOGRAPHIC random
 * source -- secure_token, random_bytes and the unseeded RNG's seed all rest
 * on it. POSIX: /dev/urandom. Windows: BCryptGenRandom with the system
 * preferred RNG (there is no /dev/urandom, and secure_token failed outright
 * without this -- measured). Returns 0 when all n bytes were filled, -1
 * otherwise; never a partial fill reported as success. */
int gb_secure_random(void *buf, size_t n);

/* Create a TEMPORARY FILE or DIRECTORY and report its path. It is CREATED, not
 * merely named, and that is the whole reason these live in the platform layer:
 * a function that hands back an unused name hands back a RACE, which is why
 * `mkstemp` exists at all rather than a "pick me a name" call.
 *
 * `dir` is where it goes. NULL means the system temp directory -- POSIX
 * honours TMPDIR and falls back to /tmp, Windows asks GetTempPathW, the same
 * source `mailbox_new_path` already uses for actor sockets. A CALLER OFTEN
 * WANTS A SPECIFIC DIRECTORY rather than the system one, because
 * `gb_atomic_replace` is same-filesystem only: the safe-write pattern needs
 * the temp file BESIDE its destination, and the system temp directory is
 * routinely on another filesystem.
 *
 * `prefix` is a hint for whoever reads a directory listing later; NULL or ""
 * gives a default.
 *
 * POSIX creates the file with mode 0600 (`mkstemp`) and the directory 0700 --
 * the reason a program can hold a secret in one. WINDOWS KEEPS THE SAME
 * PROMISE BY ACL: both are created with a protected DACL granting the current
 * user alone, in the creating call itself, because MEASURED (§28) an inherited
 * ACL was readable by any signed-in user once TEMP pointed at a shared folder.
 * What still diverges is what `permissions` REPORTS, which is _wstat's
 * synthesis (0666) rather than the ACL. Returns 0 on success with the path in
 * `out`, -1 otherwise with errno set. */
int gb_make_temp_file(const char *dir, const char *prefix, char *out, size_t out_size);
int gb_make_temp_dir(const char *dir, const char *prefix, char *out, size_t out_size);

/* rename(from, to), REPLACING `to` if it exists, atomically on one volume --
 * which is what atomic_replace promises a reader ("the whole old file or the
 * whole new one"). POSIX rename does exactly that. Windows' C-runtime rename
 * REFUSES an existing target, so atomic_replace failed on every call that
 * mattered (measured, examples/nap_fs_test.gb); MoveFileExW with
 * MOVEFILE_REPLACE_EXISTING is the replacing rename. A cross-volume move is
 * refused with errno EXDEV on both, so callers keep their existing "same
 * filesystem" handling. Returns 0 / -1 with errno set. */
int gb_rename_replace(const char *from, const char *to);

/* Flush a file, or a directory's entries, to stable storage: fsync(2) on a
 * descriptor opened read-only (Transward §4). A directory is synced so a file
 * just created or renamed into it survives a crash, which atomic_replace alone
 * does not promise. WINDOWS: a file is FlushFileBuffers'd; a directory cannot
 * be opened to flush there, and NTFS journals its entries, so a directory
 * answers 0 having done nothing. Returns 0 / -1 with errno set. */
int gb_fsync_path(const char *path);

/* Make stdout and stderr write bytes exactly as given. Called first thing in
 * main, before any output.
 *
 * WINDOWS: the C runtime opens both in TEXT mode, translating every "\n" into
 * "\r\n" underneath the program. gBASIC would be emitting LF and the file on
 * disk would hold CRLF, and every one of the ~680 byte-exact goldens in this
 * tree would fail for a reason invisible in the source. Binary mode makes
 * gBASIC write LF on every platform (windows_port_plan.md §7.1). POSIX: no-op.
 *
 * STDIN IS DELIBERATELY LEFT ALONE for now: in binary mode `input()` would see
 * the "\r" a Windows console line ends with. Unmeasured; decide it when
 * something reads stdin on Windows. */
void gb_stdio_binary(void);

/* Make stdin read bytes exactly as sent. NOT for gbasic itself (see above): for
 * a program whose stdin is a PROTOCOL, not a console. gbasic-lsp reads
 * `Content-Length` bytes of JSON-RPC, and in text mode Windows turned every
 * "\r\n" into "\n" before the count was taken -- while its text-mode stdout
 * wrote every "\r\n" header as "\r\r\n" (measured, tests/lsp/run_lsp.sh's
 * handshake on Windows 2026-10-06). POSIX: no-op. */
void gb_stdin_binary(void);

/* What `--line-buffered` (and the prompt) ask of stdout: every completed line
 * leaves the process as it is printed. POSIX: setvbuf _IOLBF.
 *
 * WINDOWS CANNOT LINE-BUFFER: its setvbuf treats _IOLBF as FULL buffering, so
 * the flag silently did nothing -- MEASURED by tests/windows/process_start.bas,
 * where a child's first line stayed in its buffer until it exited. There it
 * is UNBUFFERED instead: at least as prompt (a partial line also leaves at
 * once), the same bytes, at the cost of more writes -- paid only by a program
 * that asked for the flag. */
void gb_stdout_line_buffered(void);

/* A BROKEN PIPE KILLS ONLY THROUGH STDOUT (2026-11-09). With SIGPIPE at its
 * default, a write to any pipe whose reader has gone kills the process, so one
 * diagnostic on a detached child's stderr ended the program mid-run (measured:
 * exit -13, the next statement never ran). This installs a handler that asks
 * whether STDOUT is the broken pipe: if it is, the default is restored and the
 * signal raised again, so `gbasic prog | head` still ends quietly by SIGPIPE as
 * a command-line program should; if not, the write fails with EPIPE and the
 * program goes on (stderr, a child's stdin). A handler rather than SIG_IGN, so
 * a child started by exec gets the default back, as it always had. Windows has
 * no SIGPIPE, and this does nothing there. */
void gb_pipe_guard_install(void);

/* THE SAME RULE WHERE THERE IS NO SIGNAL (Windows; 2026-12-11). A broken stdout
 * ends the program, so `gbasic prog | head` stops when head has read enough,
 * as it does on POSIX -- there by SIGPIPE's default, which Windows has not got.
 * Called after a print to stdout: if the stream's error flag is set and stdout
 * is a pipe whose reader has gone, the process ends at once and silently with
 * GB_STDOUT_BROKEN_STATUS, which is the nearest thing to dying by the signal
 * that a process can do here. Only stdout, and only a pipe: a failed write to
 * stderr or to a file leaves the program running, as it does on POSIX.
 * POSIX: nothing -- gb_pipe_guard_install's handler already does this. */
void gb_stdout_broken_check(void);

/* The status a program ends with when its stdout pipe broke. POSIX cannot be
 * matched exactly: there the program DIES BY SIGPIPE, which a shell reports as
 * 141 and waitpid as a signal death, and no Windows process can die by a
 * signal. 13 is SIGPIPE's own number, so a script that checks for it is reading
 * the same cause under both. */
#define GB_STDOUT_BROKEN_STATUS 13

/* The status a program ends with when an orderly shutdown BEGAN and its grace
 * period expired with work unfinished -- §5 of docs/shutdown_design.md, the
 * middle row of three. Matthew chose 124 (2026-12-16) for the familiar timeout
 * convention, and it is defined here, once, so both platforms report the same
 * cause: a forced kill cannot be matched exactly on Windows, where no process
 * dies by a signal, and a drain that ran out of time is the program's OWN
 * decision rather than the system's either way.
 *
 * ONE AMBIGUITY, AND IT IS OURS, NOT A USER'S: inside this repository 124 is
 * also what `timeout` reports when it fires, which tests/run_all.sh reads as
 * `FAIL TIMEOUT` and tests/portable.sh's shim returns. That is a fact about the
 * harness, not about gBASIC, and it is handled where it lives -- the tier that
 * exercises this status reads the real wait status through
 * tests/lock_signal_probe.py rather than wrapping the fixture in `timeout`, so
 * "the program chose 124" and "the harness killed it" cannot be confused. A
 * suite that bounds a gBASIC run with `timeout` AND expects a drain to expire
 * must do the same.
 *
 * An explicit `exit(n)` still wins over this, as it wins over every other
 * status gBASIC chooses: a program that said what it meant during its shutdown
 * is not overruled. */
#define GB_SHUTDOWN_INCOMPLETE_STATUS 124

/* How long an orderly shutdown may take before that status applies, in
 * seconds. GBASIC_SHUTDOWN_GRACE overrides it, which is how the suite exercises
 * expiry without waiting half a minute. */
#define GB_SHUTDOWN_GRACE_DEFAULT 30.0

/* THE POLITE STOP WITHOUT A CONSOLE (Windows; 2026-11-13). process.stop's
 * polite form is CTRL_BREAK, and Ctrl-Break reaches only a process sharing the
 * sender's console: under a supervisor with none -- a service, a scheduled
 * task -- every drain waited out force_after and was killed (measured, §36).
 * So gb_child_start hands each child an event too, its handle named in
 * GBASIC_STOP_EVENT, and gb_child_stop signals it. This, called at start-up,
 * watches that event on a thread and, when it is signalled, does what
 * Ctrl-Break does: the program's SIGBREAK handler if it has one (the
 * webserver's drain), otherwise the end the console would give it
 * (STATUS_CONTROL_C_EXIT), so either arriving first comes to the same thing.
 * The variable is consumed, so a grandchild does not watch its parent's event.
 * POSIX: nothing (SIGTERM reaches a process with no terminal). */
void gb_stop_event_watch(void);

/* HOW MUCH C STACK THIS PROCESS HAS, in KB, or 0 when it cannot be known.
 *
 * WHY THE RUNTIME NEEDS TO ASK. Two things here recurse per level of a nested
 * value -- the JSON parser and the tree-walking evaluator -- so a depth bound is
 * really a STACK bound wearing a count. `DECODE_MAX_DEPTH` was 10 000 with a
 * comment claiming that sat "~4.5x below the observed crash point (so it holds
 * on a stack a quarter the size)", and MEASURED 2026-10-14 it does not: a
 * quarter of 8 MB is 2 MB and at 2 MB a 9 999-deep document segfaults, because
 * the margin was taken in LEVELS while the thing being conserved is STACK. The
 * two are linear, at about 4.15 levels per KB.
 *
 * THE SAME DEFECT WAS ALREADY DIAGNOSED ONCE, during the Windows port, and fixed
 * as a LINKER FLAG (`-Wl,--stack,8388608`, see the Makefile, whose comment
 * describes exactly this crash). That works on Windows because the build owns
 * the stack there. On POSIX the stack is `ulimit -s` -- the operator's, not the
 * build's -- so the only way to be right is to ask at run time.
 *
 * POSIX: `getrlimit(RLIMIT_STACK)`, answering 0 for `RLIM_INFINITY` so the
 * caller keeps its own ceiling rather than deriving a bound from a number that
 * is not one. WINDOWS: the reserve the build sets, which it does know. */
long gb_stack_limit_kb(void);

/* A BYTE OFFSET INTO A FILE, which is not a `long` everywhere. `read_at` and
 * `overwrite` sized and positioned with fseek/ftell, which take a `long`, and
 * on Windows a `long` is 32 bits even in a 64-bit build. MEASURED 2026-10-17 on
 * a 3 GB sparse file: `read_at(f, 0, 4)` raised `could not read file ...
 * (Invalid argument)` -- not past 2 GB but AT ZERO, because both functions ask
 * the file's size first and `ftell` cannot answer it. So on Windows the two
 * functions that exist for large files refused every large file.
 *
 * POSIX: fseek/ftell, exactly as before -- `long` is 64 bits on every 64-bit
 * POSIX ABI, so this changes nothing there. WINDOWS: _fseeki64/_ftelli64.
 * GB_OFF_MAX is the largest offset the platform's calls accept, which is the
 * bound the argument checks use. */
typedef long long gb_off_t;
#ifdef _WIN32
#define GB_OFF_MAX LLONG_MAX
#else
#define GB_OFF_MAX LONG_MAX
#endif
/* The first double PAST the largest offset, for checking a gBASIC number
 * against it: GB_OFF_MAX itself is no bound for a double, since 2^63 - 1
 * rounds UP to 2^63 and `x > GB_OFF_MAX` then let exactly 2^63 through, to a
 * cast that cannot hold it (clang's -Wimplicit-const-int-float-conversion,
 * 2026-11-18; `read_at(f, 2^63, 1)` said "Invalid argument"). Refuse
 * `x >= GB_OFF_LIMIT`. */
#define GB_OFF_LIMIT ((double)GB_OFF_MAX + 1.0)
int gb_fseek(FILE *file, gb_off_t offset, int whence);
gb_off_t gb_ftell(FILE *file);

/* OPENING A SHARED LIBRARY AT RUN TIME, for a dependency a BUILT PROGRAM must
 * not be made to carry. src/platform_win32.c already did this by hand for
 * icu.dll and src/jit.c for LLVM, each with its own copy of the shim; libpq
 * and OpenLDAP need it next (docs/windows_port_status.md §50.3), so it is one
 * pair here instead of a fourth copy.
 *
 * The symbol comes back as a FUNCTION pointer, not `void *`: ISO C allows
 * converting one function pointer type to another and does NOT allow doing so
 * through an object pointer, which is why platform_win32.c's icu loader casts
 * via its own `AnyFn`. POSIX guarantees dlsym's `void *` survives the round
 * trip; this signature spares every caller from knowing that.
 *
 * gb_dl_open answers NULL when the library is not there, which is not an
 * error -- it is the state an optional dependency is usually in. The caller
 * says what that means in its own words. */
typedef void (*GbDlFn)(void);
void *gb_dl_open(const char *name);
GbDlFn gb_dl_sym(void *handle, const char *name);
void gb_dl_close(void *handle);

/* Which platform the bodies above came from, for diagnostics and for the tests
 * that need to say why a tier does not apply. */
const char *gb_platform_name(void);

#endif /* GBASIC_PLATFORM_H */
