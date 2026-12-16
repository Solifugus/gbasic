/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
 *
 * platform_win32.c -- the three mechanisms include/platform.h names, for
 * Windows. NOT YET BUILT INTO ANYTHING: the Makefile still compiles
 * platform_posix.c, and a Windows build needs the socket seam, an ERE engine and
 * a console line editor before it links. What this file IS: the two mechanisms
 * whose Windows answer is unambiguous, written and SYNTAX-CHECKED against real
 * Windows headers by tools/cross-build-windows.sh, plus the one that is not,
 * refusing rather than pretending.
 *
 * It is here rather than waiting because the alternative is discovering these
 * three answers on a machine we are borrowing.
 */
#include "platform.h"

#include <windows.h>
#include <appmodel.h>
#include <aclapi.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <bcrypt.h>
#include <sddl.h>
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <signal.h>
#include <stdint.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

const char *gb_platform_name(void) { return "windows"; }

/* LoadLibraryA, not LoadLibraryExW with LOAD_LIBRARY_SEARCH_SYSTEM32 as the
 * icu.dll loader below uses: icu.dll IS a system library and must come from
 * System32, while libpq.dll and libldap.dll ship BESIDE gbasic.exe and are
 * found by the ordinary search, which looks in the executable's own directory
 * first. Restricting the search to System32 would be exactly wrong for them. */
void *gb_dl_open(const char *name) {
    return (void *)LoadLibraryA(name);
}

GbDlFn gb_dl_sym(void *handle, const char *name) {
    /* Through the generic function pointer: ISO C allows converting one
     * function pointer type to another, and not via an object pointer. */
    return (GbDlFn)GetProcAddress((HMODULE)handle, name);
}

void gb_dl_close(void *handle) {
    if (handle) {
        FreeLibrary((HMODULE)handle);
    }
}

/* 64-bit offsets: Windows' fseek/ftell take a 32-bit `long`. */
int gb_fseek(FILE *file, gb_off_t offset, int whence) {
    return _fseeki64(file, offset, whence);
}

gb_off_t gb_ftell(FILE *file) { return _ftelli64(file); }

/* GetModuleFileNameW with a NULL module is the running .exe. WIDE, then UTF-8:
 * the ANSI form goes through the process code page, so a path containing any
 * character outside it comes back MANGLED rather than failing -- a wrong path
 * that looks like a path, which is how the stdlib would be "not found" in a
 * directory that plainly contains it.
 *
 * Unlike /proc/self/exe this is already canonical, so there is no realpath step
 * (which macOS does need -- see platform_posix.c). */
/* a wide path as UTF-8 with '/', or 0 where it does not fit */
static int wide_path_utf8(const WCHAR *w, char *buf, size_t size) {
    int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (need <= 0 || (size_t)need > size || WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, need, NULL, NULL) <= 0) {
        return 0;
    }
    for (char *p = buf; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    size_t n = strlen(buf);
    while (n > 1 && buf[n - 1] == '/') {
        buf[--n] = '\0';
    }
    return 1;
}

int gb_build_tools_dir(char *buf, size_t size) {
    if (!buf || size == 0) {
        return 0;
    }
    const char *env = getenv("GBASIC_BUILD_TOOLS");
    if (env && *env) {
        int n = snprintf(buf, size, "%s", env);
        if (n <= 0 || (size_t)n >= size) {
            return 0;
        }
        for (char *p = buf; *p; p++) {
            if (*p == '\\') {
                *p = '/';
            }
        }
        while (n > 1 && buf[n - 1] == '/') {
            buf[--n] = '\0';
        }
        /* A NAMED DIRECTORY THAT IS NOT THERE IS NONE, which is what the header
         * promises and what the callers need. Answering 1 for a stale variable
         * costs more than a wrong path: --build's "install the build tools
         * package, or name a compiler in CC" is printed only when this answers
         * 0, so a leftover GBASIC_BUILD_TOOLS silently replaced that sentence
         * with `--build: cc: No such file or directory` -- the generic failure
         * of a tool that could not have been there. (A desktop session on the
         * win11 VM met that generic message where the helpful one was expected,
         * 2026-12-12; this is one of the two ways it can happen, and the only
         * one visible from here.) */
        DWORD attrs = GetFileAttributesA(buf);
        if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
            return 0;
        }
        return 1;
    }
    /* an optional package of this gbasic's own MSIX package; an unpackaged
       gbasic (MSYS2, a copied folder) is answered APPMODEL_ERROR_NO_PACKAGE */
    UINT32 len = 0, count = 0;
    if (GetCurrentPackageInfo(PACKAGE_FILTER_OPTIONAL, &len, NULL, &count) != ERROR_INSUFFICIENT_BUFFER || len == 0) {
        return 0;
    }
    BYTE *info = malloc(len);
    if (!info) {
        return 0;
    }
    int found = 0;
    if (GetCurrentPackageInfo(PACKAGE_FILTER_OPTIONAL, &len, info, &count) == ERROR_SUCCESS) {
        const PACKAGE_INFO *pkg = (const PACKAGE_INFO *)info;
        for (UINT32 i = 0; i < count && !found; i++) {
            if (pkg[i].packageId.name && pkg[i].path && wcscmp(pkg[i].packageId.name, L"gBASIC.BuildTools") == 0) {
                found = wide_path_utf8(pkg[i].path, buf, size);
            }
        }
    }
    free(info);
    return found;
}

int gb_exe_path(char *buf, size_t size) {
    if (!buf || size == 0) {
        return 0;
    }
    WCHAR wide[32768];   /* the extended-length maximum, not MAX_PATH: a path
                          * longer than 260 is legal and truncating one silently
                          * is the same defect as the ANSI form above. */
    DWORD n = GetModuleFileNameW(NULL, wide, (DWORD)(sizeof wide / sizeof wide[0]));
    if (n == 0 || n >= (sizeof wide / sizeof wide[0])) {
        return 0;
    }
    int need = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (need <= 0 || (size_t)need > size) {
        return 0;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, buf, need, NULL, NULL) <= 0) {
        return 0;
    }
    /* FORWARD SLASHES, the convention gb_realpath already answers in. The
     * stdlib-beside-the-binary rule walks back from this path by '/', and with
     * Windows' own backslashes it found no separator at all -- so an extracted
     * tree resolved NO library, which is the one thing an installer must not
     * do. Windows accepts '/' everywhere this path is handed back to it. */
    for (char *p = buf; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    return 1;
}

/* STILL REFUSES, AND NOTHING ON WINDOWS ASKS ANY MORE.
 *
 * The property a pair was used for is that ONE READ IS EXACTLY ONE WHOLE FRAME,
 * which SOCK_SEQPACKET provides and Windows' STREAM-ONLY AF_UNIX cannot. A pair
 * of stream sockets standing in for it would silently coalesce and split
 * messages. So the Windows actor transport (src/actor.c,
 * docs/windows_port_status.md §22) does not use a pair at all: an inbox is a
 * named listener, every frame carries a length prefix, and a handle travels as
 * the inbox's path. This stays a refusal so that anything new reaching for a
 * pair meets one, rather than a channel that loses boundaries. */
int gb_channel_socketpair(int sv[2]) {
    (void)sv;
    return 0;
}

/* A JOB OBJECT WITH KILL_ON_JOB_CLOSE is Windows' PDEATHSIG, and it is stronger
 * in the way that matters: the kernel kills the children when the last handle to
 * the job closes, INCLUDING when the parent is killed uncatchably -- which is
 * the case a userspace sweep can never cover and the reason PDEATHSIG is used on
 * Linux at all.
 *
 * IT IS THE OPPOSITE WAY ROUND, and that is the part to read carefully. On Linux
 * the CHILD arms this on itself between fork and exec. On Windows the PARENT
 * creates the job and assigns the child to it, so this function -- which has
 * only the child's point of view -- can do the useful half: put the CURRENT
 * process into a job that dies with its handle. The caller still re-checks
 * getppid() equivalently.
 *
 * The job is deliberately LEAKED: it must outlive this call and be released only
 * when the process does, which is exactly what not closing the handle means. */
void gb_arm_parent_death(void) {
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (!job) {
        return;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    memset(&li, 0, sizeof li);
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li)) {
        CloseHandle(job);
        return;
    }
    if (!AssignProcessToJobObject(job, GetCurrentProcess())) {
        CloseHandle(job);   /* already in a job that forbids nesting: no worse
                             * than Linux's setuid case, which the header names */
    }
}

/* _putenv_s with an empty value REMOVES the variable; see the header. */
int gb_setenv(const char *name, const char *value) {
    return _putenv_s(name, value) == 0;
}

int gb_unsetenv(const char *name) {
    return _putenv_s(name, "") == 0;
}

/* gb_localtime, gb_gmtime, gb_timegm and gb_mktime are below the ICU section,
 * which the local-time pair is built on. */

/* No mode: see the header. _mkdir sets errno = EEXIST for an existing entry,
 * which is the distinction the callers depend on. */
int gb_mkdir(const char *path, int mode) {
    (void)mode;
    return _mkdir(path);
}

/* ONE BYTE AT OFFSET 2^62, NOT THE FILE'S CONTENTS -- and the first version got
 * this wrong. Windows byte-range locks are MANDATORY: locking the whole file
 * made every other handle's read or write of it FAIL, including the program's
 * own. `with lock(f)` locks the very file it then writes (examples/lock_test.gb),
 * so the write inside the block was lost -- measured, with nothing raised.
 *
 * Windows allows locking past end-of-file, and no real file reaches 2^62
 * bytes, so this byte never overlaps content: the lock excludes only another
 * locker, which is exactly flock's ADVISORY meaning. Every gBASIC process locks
 * the same byte, so mutual exclusion between them is unchanged. (SQLite locks
 * the same way, at a fixed offset outside the data.) LockFileEx needs the
 * OVERLAPPED even on a synchronous handle: it carries the range's offset. */
long long gb_process_started(long pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) {
        return -1;
    }
    FILETIME created, exited, kernel, user;
    BOOL ok = GetProcessTimes(h, &created, &exited, &kernel, &user);
    CloseHandle(h);
    if (!ok) {
        return -1;
    }
    unsigned long long t = ((unsigned long long)created.dwHighDateTime << 32) | created.dwLowDateTime;
    return (long long)(t / 10000000ULL) - 11644473600LL;   /* 1601 to 1970, in seconds */
}

int gb_flock(int fd, int op) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof ov);
    ov.OffsetHigh = 0x40000000;     /* offset 2^62 */
    BOOL ok = op == GB_LOCK_EXCLUSIVE ? LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov)
              : op == GB_LOCK_TRY ? LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)
                                  : UnlockFileEx(h, 0, 1, 0, &ov);
    if (!ok && op == GB_LOCK_TRY && GetLastError() == ERROR_LOCK_VIOLATION) {
        errno = EWOULDBLOCK;
    }
    return ok ? 0 : -1;
}

/* UTF-8 <-> UTF-16 for the W APIs. The caller frees. NULL on failure. */
static WCHAR *utf8_to_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    WCHAR *w = malloc((size_t)n * sizeof(WCHAR));
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}

static char *wide_to_utf8(const WCHAR *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) {
        return NULL;
    }
    char *s = malloc((size_t)n);
    if (s && WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) <= 0) {
        free(s);
        return NULL;
    }
    return s;
}

/* Open, then ask the handle for its final name: that resolves symlinks and
 * junctions and fails for a path that does not exist, both as realpath does.
 * BACKUP_SEMANTICS is what lets CreateFileW open a DIRECTORY. The result
 * carries the \\?\ prefix, which is stripped (\\?\UNC\server\share becomes
 * \\server\share) so the answer reads as an ordinary path. */
char *gb_realpath(const char *path) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        return NULL;
    }
    HANDLE h = CreateFileW(wpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    DWORD need = GetFinalPathNameByHandleW(h, NULL, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    WCHAR *final = need ? malloc((size_t)(need + 1) * sizeof(WCHAR)) : NULL;
    DWORD got = final ? GetFinalPathNameByHandleW(h, final, need + 1,
                                                  FILE_NAME_NORMALIZED | VOLUME_NAME_DOS)
                      : 0;
    CloseHandle(h);
    if (got == 0 || got > need) {
        free(final);
        return NULL;
    }
    WCHAR *start = final;
    if (wcsncmp(start, L"\\\\?\\UNC\\", 8) == 0) {
        start += 6;        /* keep "\\" + "server\share..." */
        start[0] = L'\\';
    } else if (wcsncmp(start, L"\\\\?\\", 4) == 0) {
        start += 4;
    }
    char *out = wide_to_utf8(start);
    free(final);
    /* FORWARD SLASHES. gBASIC paths are written with `/` throughout -- file_name,
     * dir_name, "beside the loader", web.static's containment, every stdlib
     * library -- and every Windows API accepts `/`. Answering C:\Users\... made
     * file_name(real_path(p)) return the WHOLE PATH (measured,
     * examples/path_builtins_test.bas), so a portable program would break on
     * the one platform. C:/Users/... keeps it portable; a UNC share becomes
     * //server/share, which Windows also accepts. A backslash cannot be part of
     * a Windows file name, so nothing is lost by converting. */
    for (char *p = out; p && *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    return out;
}

/* The UTC FILETIME, read from a handle -- opened like gb_realpath's, so a
 * directory works and a link is followed as stat() follows it -- and never
 * through the C runtime, which shifts it by TZ (see platform.h). FILETIME
 * counts 100ns ticks since 1601-01-01; 11644473600 s separate that from 1970. */
int gb_file_mtime(const char *path, time_t *out) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        errno = EINVAL;
        return -1;
    }
    HANDLE h = CreateFileW(wpath, FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        errno = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? ENOENT
              : (e == ERROR_ACCESS_DENIED) ? EACCES : EIO;
        return -1;
    }
    FILETIME written;
    BOOL ok = GetFileTime(h, NULL, NULL, &written);
    CloseHandle(h);
    if (!ok) {
        errno = EIO;
        return -1;
    }
    ULARGE_INTEGER ticks;
    ticks.LowPart = written.dwLowDateTime;
    ticks.HighPart = written.dwHighDateTime;
    *out = (time_t)((long long)(ticks.QuadPart / 10000000ULL) - 11644473600LL);
    return 0;
}

/* A reparse point is a symlink, a directory junction or a mount point, and all
 * three can point at an ancestor -- which is the cycle gb_is_symlink exists to
 * stop a recursive walk falling into. GetFileAttributesW does NOT follow the
 * link, which is the whole requirement; an unreadable path answers 0, matching
 * the POSIX body's lstat failure. */
int gb_is_symlink(const char *path) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        return 0;
    }
    DWORD attrs = GetFileAttributesW(wpath);
    free(wpath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return 0;
    }
    return (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ? 1 : 0;
}

int gb_stat(const char *path, struct stat *out) {
    if (!gb_is_symlink(path)) {
        return stat(path, out);
    }
    char *target = gb_realpath(path);
    if (!target) {
        errno = ENOENT;   /* a link whose target cannot be opened is not there */
        return -1;
    }
    int rc = stat(target, out);
    int e = errno;
    free(target);
    errno = e;
    return rc;
}

static int errno_from_win(DWORD e) {
    switch (e) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return ENOENT;
    case ERROR_ACCESS_DENIED:  return EACCES;
    case ERROR_DIR_NOT_EMPTY:  return ENOTEMPTY;
    case ERROR_SHARING_VIOLATION: return EBUSY;
    default:                   return EIO;
    }
}

/* Remove with `rm`; on EACCES over a READ-ONLY item, clear the attribute and
 * retry once, putting it back if the retry fails too. */
static int remove_clearing_readonly(const char *path, int (*rm)(const char *)) {
    if (rm(path) == 0) {
        return 0;
    }
    if (errno != EACCES) {
        return -1;
    }
    WCHAR *wpath = utf8_to_wide(path);
    DWORD attrs = wpath ? GetFileAttributesW(wpath) : INVALID_FILE_ATTRIBUTES;
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_READONLY) ||
        !SetFileAttributesW(wpath, attrs & ~(DWORD)FILE_ATTRIBUTE_READONLY)) {
        free(wpath);
        errno = EACCES;   /* not the read-only case: the original refusal stands */
        return -1;
    }
    if (rm(path) == 0) {
        free(wpath);
        return 0;
    }
    int e = errno;
    SetFileAttributesW(wpath, attrs);   /* a refusal leaves the item as it was */
    free(wpath);
    errno = e;
    return -1;
}

/* The `\\?\` form of `path`'s full path with `suffix` appended, which every
 * wide Win32 call accepts at any length regardless of LongPathsEnabled.
 * GetFullPathNameW resolves `.`/`..` and turns '/' into '\\', both of which
 * the prefix requires; a UNC path takes the `\\?\UNC\` form. */
static WCHAR *long_wide_path(const char *path, const WCHAR *suffix) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        return NULL;
    }
    DWORD need = GetFullPathNameW(wpath, 0, NULL, NULL);
    WCHAR *full = need ? malloc((size_t)need * sizeof(WCHAR)) : NULL;
    DWORD got = full ? GetFullPathNameW(wpath, need, full, NULL) : 0;
    free(wpath);
    if (got == 0 || got >= need) {
        free(full);
        return NULL;
    }
    const WCHAR *lead;
    const WCHAR *rest = full;
    if (wcsncmp(full, L"\\\\?\\", 4) == 0) {
        lead = L"";
    } else if (wcsncmp(full, L"\\\\", 2) == 0) {
        lead = L"\\\\?\\UNC\\";
        rest = full + 2;
    } else {
        lead = L"\\\\?\\";
    }
    size_t rlen = wcslen(rest);
    while (rlen > 0 && rest[rlen - 1] == L'\\' && !(rlen == 3 && rest[1] == L':')) {
        rlen--;               /* "C:\" keeps its root separator, others lose a trailing one */
    }
    size_t total = wcslen(lead) + rlen + wcslen(suffix) + 1;
    WCHAR *out = malloc(total * sizeof(WCHAR));
    if (out) {
        wcscpy(out, lead);
        wcsncat(out, rest, rlen);
        if (suffix[0] == L'\\' && rlen > 0 && rest[rlen - 1] == L'\\') {
            suffix++;         /* "C:\" + "\*" must not become "C:\\*" */
        }
        wcscat(out, suffix);
    }
    free(full);
    return out;
}

struct GbDir {
    HANDLE h;
    WIN32_FIND_DATAW data;
    int pending;      /* `data` holds an entry not yet handed out */
    char *name;
};

GbDir *gb_opendir(const char *path) {
    WCHAR *plain = long_wide_path(path, L"");
    if (!plain) {
        errno = ENOENT;
        return NULL;
    }
    DWORD attrs = GetFileAttributesW(plain);
    DWORD aerr = attrs == INVALID_FILE_ATTRIBUTES ? GetLastError() : 0;
    free(plain);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        errno = errno_from_win(aerr);
        return NULL;
    }
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        errno = ENOTDIR;
        return NULL;
    }
    WCHAR *pattern = long_wide_path(path, L"\\*");
    if (!pattern) {
        errno = ENOMEM;
        return NULL;
    }
    GbDir *dir = calloc(1, sizeof *dir);
    if (!dir) {
        free(pattern);
        errno = ENOMEM;
        return NULL;
    }
    dir->h = FindFirstFileExW(pattern, FindExInfoBasic, &dir->data,
                              FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    DWORD ferr = dir->h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    free(pattern);
    if (dir->h == INVALID_HANDLE_VALUE) {
        if (ferr == ERROR_FILE_NOT_FOUND) {
            return dir;       /* nothing matched: a drive root with no entries */
        }
        free(dir);
        errno = errno_from_win(ferr);
        return NULL;
    }
    dir->pending = 1;
    return dir;
}

const char *gb_readdir(GbDir *dir) {
    if (dir->h == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (!dir->pending) {
        if (!FindNextFileW(dir->h, &dir->data)) {
            DWORD e = GetLastError();
            if (e != ERROR_NO_MORE_FILES) {
                errno = errno_from_win(e);
            }
            return NULL;
        }
    }
    dir->pending = 0;
    free(dir->name);
    dir->name = wide_to_utf8(dir->data.cFileName);
    if (!dir->name) {
        errno = ENOMEM;
    }
    return dir->name;
}

int gb_closedir(GbDir *dir) {
    int rc = 0;
    if (dir->h != INVALID_HANDLE_VALUE && !FindClose(dir->h)) {
        errno = EIO;
        rc = -1;
    }
    free(dir->name);
    free(dir);
    return rc;
}

int gb_remove_file(const char *path) { return remove_clearing_readonly(path, _unlink); }

int gb_remove_dir(const char *path) { return remove_clearing_readonly(path, _rmdir); }

int gb_remove_link(const char *path) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        errno = ENOMEM;
        return -1;
    }
    DWORD attrs = GetFileAttributesW(wpath);
    BOOL ok = (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
                  ? RemoveDirectoryW(wpath)
                  : DeleteFileW(wpath);
    DWORD e = ok ? 0 : GetLastError();
    free(wpath);
    if (!ok) {
        errno = errno_from_win(e);
        return -1;
    }
    return 0;
}

int gb_set_cloexec(int fd, int on) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    return SetHandleInformation(h, HANDLE_FLAG_INHERIT, on ? 0 : HANDLE_FLAG_INHERIT) ? 0 : -1;
}

int gb_fsync(int fd) {
    return _commit(fd);
}

/* ACCESS_DENIED means the process exists and is not ours: alive, as EPERM is. */
int gb_process_alive(long pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) {
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD code = 0;
    BOOL ok = GetExitCodeProcess(h, &code);
    CloseHandle(h);
    return ok && code == STILL_ACTIVE;
}

/* signal() on Windows resets the disposition to SIG_DFL once a handler runs, so
 * the trampoline re-arms FIRST and then calls the real handler -- otherwise the
 * second Ctrl-C at the prompt would end the session. `restart` has no Windows
 * equivalent and is ignored; see the header. */
static void (*gb_signal_handlers[NSIG])(int);

static void gb_signal_trampoline(int sig) {
    signal(sig, gb_signal_trampoline);
    if (sig >= 0 && sig < NSIG && gb_signal_handlers[sig]) {
        gb_signal_handlers[sig](sig);
    }
}

int gb_on_signal(int sig, void (*handler)(int), int restart) {
    (void)restart;
    if (sig < 0 || sig >= NSIG) {
        return -1;
    }
    gb_signal_handlers[sig] = handler;
    return signal(sig, gb_signal_trampoline) == SIG_ERR ? -1 : 0;
}

/* ---- process.run: CreateProcessW, pipes, threads, a job ------------------- */

typedef struct {
    WCHAR *buf;
    size_t len;
    size_t cap;
} WBuf;

static int wbuf_put(WBuf *b, const WCHAR *s, size_t n) {
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        while (cap < b->len + n + 1) {
            cap *= 2;
        }
        WCHAR *next = realloc(b->buf, cap * sizeof(WCHAR));
        if (!next) {
            return 0;
        }
        b->buf = next;
        b->cap = cap;
    }
    memcpy(b->buf + b->len, s, n * sizeof(WCHAR));
    b->len += n;
    b->buf[b->len] = 0;
    return 1;
}

static int wbuf_putc(WBuf *b, WCHAR c) {
    return wbuf_put(b, &c, 1);
}

/* ONE ARGUMENT, QUOTED SO THE CHILD'S C RUNTIME SPLITS IT BACK EXACTLY. Windows
 * has no argv: CreateProcess takes ONE string and the child re-parses it, so
 * an argument containing a space, a quote or a trailing backslash would arrive
 * as several arguments or a different one -- an ordinary-looking wrong answer.
 * The rules are the MS C runtime's (and CommandLineToArgvW's): backslashes are
 * literal UNLESS they precede a quote, where 2n backslashes + quote means n
 * backslashes and a closing quote, and 2n+1 means n backslashes and a literal
 * quote. Note cmd.exe parses its own command line differently again; this is
 * correct for ordinary programs, which is what process.run promises. */
static int append_quoted_arg(WBuf *b, const WCHAR *arg) {
    size_t n = wcslen(arg);
    if (n > 0 && !wcspbrk(arg, L" \t\n\v\"")) {
        return wbuf_put(b, arg, n);
    }
    if (!wbuf_putc(b, L'"')) {
        return 0;
    }
    size_t i = 0;
    for (;;) {
        size_t backslashes = 0;
        while (i < n && arg[i] == L'\\') {
            backslashes++;
            i++;
        }
        if (i == n) {
            for (size_t k = 0; k < backslashes * 2; k++) {
                if (!wbuf_putc(b, L'\\')) return 0;
            }
            break;
        }
        if (arg[i] == L'"') {
            for (size_t k = 0; k < backslashes * 2 + 1; k++) {
                if (!wbuf_putc(b, L'\\')) return 0;
            }
        } else {
            for (size_t k = 0; k < backslashes; k++) {
                if (!wbuf_putc(b, L'\\')) return 0;
            }
        }
        if (!wbuf_putc(b, arg[i])) return 0;
        i++;
    }
    return wbuf_putc(b, L'"');
}

/* The parent's environment with the edits applied, as a CREATE_UNICODE_ENVIRONMENT
 * block: NAME=VALUE entries, each NUL-terminated, then one more NUL. Windows
 * compares names case-insensitively, so an edit to "path" replaces "Path".
 * Entries beginning with '=' (the per-drive current directories cmd keeps) are
 * carried through untouched; an edit name can never match one, since process.run
 * refuses a name containing '='. NULL with *ok = 1 means "no edits: inherit". */
static WCHAR *build_env_block(const char *const *names, const char *const *values,
                              size_t count, int *ok) {
    *ok = 1;
    if (count == 0) {
        return NULL;
    }
    *ok = 0;
    WCHAR **wnames = calloc(count, sizeof(WCHAR *));
    WCHAR **wvalues = calloc(count, sizeof(WCHAR *));
    WCHAR *current = GetEnvironmentStringsW();
    WBuf out = {0};
    int good = wnames && wvalues && current;
    for (size_t i = 0; good && i < count; i++) {
        wnames[i] = utf8_to_wide(names[i]);
        wvalues[i] = values[i] ? utf8_to_wide(values[i]) : NULL;
        good = wnames[i] && (!values[i] || wvalues[i]);
    }
    for (const WCHAR *e = current; good && e && *e; e += wcslen(e) + 1) {
        int replaced = 0;
        for (size_t i = 0; i < count && !replaced; i++) {
            size_t nl = wcslen(wnames[i]);
            replaced = e[0] != L'=' && _wcsnicmp(e, wnames[i], nl) == 0 && e[nl] == L'=';
        }
        if (!replaced) {
            good = wbuf_put(&out, e, wcslen(e) + 1);
        }
    }
    for (size_t i = 0; good && i < count; i++) {
        if (wvalues[i]) {
            good = wbuf_put(&out, wnames[i], wcslen(wnames[i])) && wbuf_putc(&out, L'=') &&
                   wbuf_put(&out, wvalues[i], wcslen(wvalues[i])) && wbuf_putc(&out, 0);
        }
    }
    good = good && wbuf_putc(&out, 0);
    if (current) {
        FreeEnvironmentStringsW(current);
    }
    for (size_t i = 0; i < count; i++) {
        if (wnames) free(wnames[i]);
        if (wvalues) free(wvalues[i]);
    }
    free(wnames);
    free(wvalues);
    if (!good) {
        free(out.buf);
        return NULL;
    }
    *ok = 1;
    return out.buf;
}

/* One pipe, drained on its own thread. Anonymous pipes cannot be polled or
 * overlapped, so concurrency comes from threads: each blocks in ReadFile on
 * its own pipe, and neither can stall the other. */
typedef struct {
    HANDLE pipe;
    char  *data;
    size_t len;
    size_t cap;
    int    failed;
} PipeReader;

static DWORD WINAPI pipe_reader_main(LPVOID arg) {
    PipeReader *r = arg;
    char chunk[65536];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(r->pipe, chunk, sizeof chunk, &got, NULL)) {
            if (GetLastError() != ERROR_BROKEN_PIPE) {   /* broken pipe IS end of file */
                r->failed = 1;
            }
            break;
        }
        if (got == 0) {
            break;
        }
        if (r->len + got > r->cap) {
            size_t cap = r->cap ? r->cap * 2 : 65536;
            while (cap < r->len + got) {
                cap *= 2;
            }
            char *next = realloc(r->data, cap);
            if (!next) {
                r->failed = 1;
                break;
            }
            r->data = next;
            r->cap = cap;
        }
        memcpy(r->data + r->len, chunk, got);
        r->len += got;
    }
    return 0;
}

static void set_why_from_error(char *why, size_t why_size, DWORD code) {
    WCHAR *msg = NULL;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                   NULL, code, 0, (LPWSTR)&msg, 0, NULL);
    char *utf8 = msg ? wide_to_utf8(msg) : NULL;
    if (msg) {
        LocalFree(msg);
    }
    if (utf8) {
        size_t n = strlen(utf8);
        while (n > 0 && (utf8[n - 1] == '\n' || utf8[n - 1] == '\r' || utf8[n - 1] == ' ')) {
            utf8[--n] = '\0';
        }
        snprintf(why, why_size, "%s", utf8);
        free(utf8);
    } else {
        snprintf(why, why_size, "Windows error %lu", (unsigned long)code);
    }
}

/* Jobs whose tree was still running when process.run returned -- something the
 * command started in the background. They are kept open, deliberately, so that
 * KILL_ON_JOB_CLOSE ends those processes when the interpreter exits (by any
 * means, including being killed outright): "nothing this interpreter started
 * outlives it". A job whose tree has fully exited is closed at once, so a loop
 * of process.run calls does not accumulate handles. */
static HANDLE *lingering_jobs = NULL;
static size_t lingering_count = 0;

static void retire_job(HANDLE job) {
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION acct;
    if (QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &acct,
                                  sizeof acct, NULL) &&
        acct.ActiveProcesses == 0) {
        CloseHandle(job);
        return;
    }
    HANDLE *next = realloc(lingering_jobs, (lingering_count + 1) * sizeof(HANDLE));
    if (next) {
        lingering_jobs = next;
        lingering_jobs[lingering_count++] = job;
    }
    /* realloc failing leaks the handle, which the OS closes at exit: the same
     * outcome, without the bookkeeping. */
}

/* ONE LAUNCH, shared by process.run and process.start so the two cannot
 * disagree about quoting, the environment, which handles a child inherits, or
 * the job it lives in.
 *
 * `in`, `out`, `err` are the child's three standard handles, already
 * inheritable; exactly these and nothing else reach it (POSIX's close-on-exec
 * discipline, by an explicit handle list). The child is created SUSPENDED,
 * put in a fresh Job Object with KILL_ON_JOB_CLOSE, then resumed -- so it is in
 * the job before it can start anything of its own. `extra_flags` adds creation
 * flags (process.start passes CREATE_NEW_PROCESS_GROUP; see gb_child_stop).
 *
 * Returns 0 with *pi (thread handle already closed) and *job filled -- *job may
 * be NULL where the system refused a job, in which case ending the child ends
 * that process alone -- or 1 with `why` saying why it could not be launched. */
/* `extra` names further handles the child inherits beside its three standard
 * ones (an actor's control pipe, a worker's listening sockets); they must
 * already be inheritable. At most WIN_LAUNCH_EXTRA_MAX of them.
 *
 * `memory_limit` > 0 is the job's per-process committed-memory limit, set
 * while the child is still suspended. It needs the job, so a system that
 * refuses one fails the launch rather than running the child unlimited. */
#define WIN_LAUNCH_EXTRA_MAX 68
static int win_launch_ex(const char *app, char *const argv[], const char *cwd,
                         const char *const *env_names, const char *const *env_values,
                         size_t env_count, HANDLE in, HANDLE out, HANDLE err,
                         const HANDLE *extra, size_t extra_count,
                         DWORD extra_flags, long long memory_limit,
                         PROCESS_INFORMATION *pi, HANDLE *job_out,
                         char *why, size_t why_size) {
    *job_out = NULL;
    memset(pi, 0, sizeof *pi);

    WBuf cmdline = {0};
    for (size_t i = 0; argv[i]; i++) {
        WCHAR *w = utf8_to_wide(argv[i]);
        int good = w && (i == 0 || wbuf_putc(&cmdline, L' ')) && append_quoted_arg(&cmdline, w);
        free(w);
        if (!good) {
            free(cmdline.buf);
            snprintf(why, why_size, "an argument is not valid UTF-8");
            return 1;
        }
    }
    /* `app`, when given, is the file run, and argv[0] only what the child
       reads as its name: a built program re-run as itself is told so by its
       argv[0] (gb_aot.h), which is no file */
    WCHAR *wapp = NULL;
    if (app && !(wapp = utf8_to_wide(app))) {
        free(cmdline.buf);
        snprintf(why, why_size, "the program's path is not valid UTF-8");
        return 1;
    }
    WCHAR *wcwd = NULL;
    if (cwd && !(wcwd = utf8_to_wide(cwd))) {
        free(cmdline.buf);
        free(wapp);
        snprintf(why, why_size, "the working directory is not valid UTF-8");
        return 1;
    }
    int env_ok = 0;
    WCHAR *envblock = build_env_block(env_names, env_values, env_count, &env_ok);
    if (!env_ok) {
        free(cmdline.buf);
        free(wcwd);
        snprintf(why, why_size, "could not build the environment");
        return 1;
    }

    int ready = 1;
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = NULL;
    /* Each handle once: the list refuses a repeat, and `inherit` can name the
     * same handle for two streams. */
    HANDLE inherit[3 + WIN_LAUNCH_EXTRA_MAX];
    size_t inherit_count = 0;
    HANDLE wanted[3 + WIN_LAUNCH_EXTRA_MAX];
    size_t wanted_count = 0;
    wanted[wanted_count++] = in;
    wanted[wanted_count++] = out;
    wanted[wanted_count++] = err;
    if (extra_count > WIN_LAUNCH_EXTRA_MAX) {
        free(cmdline.buf);
        free(wcwd);
        free(envblock);
        snprintf(why, why_size, "too many handles to hand to the child");
        return 1;
    }
    for (size_t i = 0; i < extra_count; i++) {
        wanted[wanted_count++] = extra[i];
    }
    for (size_t i = 0; i < wanted_count; i++) {
        int seen = 0;
        for (size_t j = 0; j < inherit_count; j++) {
            seen |= inherit[j] == wanted[i];
        }
        if (!seen) {
            inherit[inherit_count++] = wanted[i];
        }
    }
    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
    attrs = malloc(attr_size);
    if (!attrs || !InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size)) {
        free(attrs);
        attrs = NULL;
        ready = 0;
    } else if (!UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          inherit, sizeof(HANDLE) * inherit_count,
                                          NULL, NULL)) {
        ready = 0;
    }

    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (memory_limit > 0) {
            li.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
            li.ProcessMemoryLimit = (SIZE_T)memory_limit;
        }
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li)) {
            CloseHandle(job);
            job = NULL;
        }
    }
    if (memory_limit > 0 && !job) {
        if (attrs) {
            DeleteProcThreadAttributeList(attrs);
            free(attrs);
        }
        free(cmdline.buf);
        free(wcwd);
        free(envblock);
        snprintf(why, why_size, "the system refused the job object a memory limit needs");
        return 1;
    }

    BOOL launched = FALSE;
    DWORD launch_error = ERROR_NOT_ENOUGH_MEMORY;
    if (ready) {
        STARTUPINFOEXW si;
        memset(&si, 0, sizeof si);
        si.StartupInfo.cb = sizeof si;
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = in;
        si.StartupInfo.hStdOutput = out;
        si.StartupInfo.hStdError = err;
        si.lpAttributeList = attrs;
        launched = CreateProcessW(wapp, cmdline.buf, NULL, NULL, TRUE,
                                  CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT |
                                      EXTENDED_STARTUPINFO_PRESENT | extra_flags,
                                  envblock, wcwd, &si.StartupInfo, pi);
        if (!launched) {
            launch_error = GetLastError();
        }
    }
    if (attrs) {
        DeleteProcThreadAttributeList(attrs);
        free(attrs);
    }
    free(cmdline.buf);
    free(wapp);
    free(wcwd);
    free(envblock);

    if (!launched) {
        if (job) CloseHandle(job);
        set_why_from_error(why, why_size, launch_error);
        return 1;
    }
    if (job && !AssignProcessToJobObject(job, pi->hProcess)) {
        CloseHandle(job);
        job = NULL;
        if (memory_limit > 0) {
            /* Unlimited is not what was asked for: end it before it runs. */
            TerminateProcess(pi->hProcess, 1);
            CloseHandle(pi->hThread);
            CloseHandle(pi->hProcess);
            memset(pi, 0, sizeof *pi);
            snprintf(why, why_size, "the child could not be put in the job its memory limit needs");
            return 1;
        }
    }
    ResumeThread(pi->hThread);
    CloseHandle(pi->hThread);
    pi->hThread = NULL;
    *job_out = job;
    return 0;
}

static int win_launch(char *const argv[], const char *cwd,
                      const char *const *env_names, const char *const *env_values,
                      size_t env_count, HANDLE in, HANDLE out, HANDLE err,
                      DWORD extra_flags, PROCESS_INFORMATION *pi, HANDLE *job_out,
                      char *why, size_t why_size) {
    return win_launch_ex(NULL, argv, cwd, env_names, env_values, env_count, in, out, err,
                         NULL, 0, extra_flags, 0, pi, job_out, why, why_size);
}

/* The parent's stdin, duplicated inheritable for a child -- inherited, as on
 * POSIX -- or NUL when there is none (no console). NULL only on failure. */
static HANDLE inheritable_stdin(void) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE std_in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE dup = NULL;
    if (std_in && std_in != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), std_in, GetCurrentProcess(), &dup,
                        0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return dup;
    }
    dup = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                      OPEN_EXISTING, 0, NULL);
    return dup == INVALID_HANDLE_VALUE ? NULL : dup;
}

/* A pipe whose CHILD end is inheritable and whose PARENT end is not. `child_reads`
 * says which end the child gets. Returns 1 on success. */
static int child_pipe(HANDLE *parent_end, HANDLE *child_end, int child_reads) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE r = NULL, w = NULL;
    if (!CreatePipe(&r, &w, &sa, 0)) {
        return 0;
    }
    *parent_end = child_reads ? w : r;
    *child_end = child_reads ? r : w;
    if (!SetHandleInformation(*parent_end, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(r);
        CloseHandle(w);
        return 0;
    }
    return 1;
}

/* PROCESS.RUN'S `input:` (master 2026-11-28, Windows 2026-12-08): the whole
 * text in a temporary file the child inherits as its standard input, written
 * and rewound before the child starts -- POSIX's own way, so no write can wait
 * on a child that is waiting for us to read its output. Delete-on-close: the
 * file goes when the last handle to it does. NULL on failure. */
static HANDLE input_file(const char *input, size_t len) {
    WCHAR dir[MAX_PATH + 1], path[MAX_PATH + 1];
    if (!GetTempPathW(MAX_PATH + 1, dir) || !GetTempFileNameW(dir, L"gbi", 0, path)) {
        return NULL;
    }
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DeleteFileW(path);
        return NULL;
    }
    while (len > 0) {
        DWORD chunk = len > 0x40000000u ? 0x40000000u : (DWORD)len, wrote = 0;
        if (!WriteFile(h, input, chunk, &wrote, NULL) || wrote == 0) {
            CloseHandle(h);
            return NULL;
        }
        input += wrote;
        len -= wrote;
    }
    if (SetFilePointer(h, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER) {
        CloseHandle(h);
        return NULL;
    }
    return h;
}

int gb_run_capture(char *const argv[], const char *cwd,
                   const char *const *env_names, const char *const *env_values,
                   size_t env_count, long timeout_ms, const char *input, size_t input_len,
                   GbRunResult *res) {
    memset(res, 0, sizeof *res);

    HANDLE out_r = NULL, out_w = NULL, err_r = NULL, err_w = NULL;
    HANDLE in_dup = NULL;
    int pipes = child_pipe(&out_r, &out_w, 0);
    pipes = pipes && child_pipe(&err_r, &err_w, 0);
    pipes = pipes && (in_dup = input ? input_file(input, input_len) : inheritable_stdin()) != NULL;
    if (!pipes) {
        if (out_r) CloseHandle(out_r);
        if (out_w) CloseHandle(out_w);
        if (err_r) CloseHandle(err_r);
        if (err_w) CloseHandle(err_w);
        snprintf(res->why, sizeof res->why, "could not create pipes");
        return 1;
    }

    PROCESS_INFORMATION pi;
    HANDLE job = NULL;
    int rc = win_launch(argv, cwd, env_names, env_values, env_count,
                        in_dup, out_w, err_w, 0, &pi, &job, res->why, sizeof res->why);
    /* Our copies of the child's ends: closed, or the readers never see EOF. */
    CloseHandle(out_w);
    CloseHandle(err_w);
    CloseHandle(in_dup);
    if (rc != 0) {
        CloseHandle(out_r);
        CloseHandle(err_r);
        return 1;
    }

    PipeReader out = { out_r, NULL, 0, 0, 0 };
    PipeReader err = { err_r, NULL, 0, 0, 0 };
    HANDLE threads[2];
    threads[0] = CreateThread(NULL, 0, pipe_reader_main, &out, 0, NULL);
    threads[1] = CreateThread(NULL, 0, pipe_reader_main, &err, 0, NULL);
    if (!threads[0] || !threads[1]) {
        /* Cannot drain: end the child rather than leave it blocked on a pipe. */
        if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
        if (threads[0]) { WaitForSingleObject(threads[0], INFINITE); CloseHandle(threads[0]); }
        if (threads[1]) { WaitForSingleObject(threads[1], INFINITE); CloseHandle(threads[1]); }
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hProcess);
        CloseHandle(out_r);
        CloseHandle(err_r);
        if (job) CloseHandle(job);
        free(out.data);
        free(err.data);
        return -1;
    }

    /* The timeout covers the child AND the draining, as on POSIX: output still
     * arriving from something the child left behind counts against it too. */
    ULONGLONG deadline = timeout_ms >= 0 ? GetTickCount64() + (ULONGLONG)timeout_ms : 0;
    DWORD wait = WaitForSingleObject(pi.hProcess,
                                     timeout_ms >= 0 ? (DWORD)timeout_ms : INFINITE);
    if (wait == WAIT_OBJECT_0) {
        DWORD left = INFINITE;
        if (timeout_ms >= 0) {
            ULONGLONG now = GetTickCount64();
            left = now >= deadline ? 0 : (DWORD)(deadline - now);
        }
        wait = WaitForMultipleObjects(2, threads, TRUE, left);
    }
    if (wait == WAIT_TIMEOUT) {
        res->timed_out = 1;
        if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
    }
    WaitForMultipleObjects(2, threads, TRUE, INFINITE);
    CloseHandle(threads[0]);
    CloseHandle(threads[1]);
    CloseHandle(out_r);
    CloseHandle(err_r);

    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (job) {
        retire_job(job);
    }

    if (out.failed || err.failed) {
        free(out.data);
        free(err.data);
        return -1;
    }
    res->exit_code = res->timed_out ? -1 : (int)code;
    res->out = out.data;
    res->out_len = out.len;
    res->err = err.data;
    res->err_len = err.len;
    return 0;
}

/* ---- named time zones: Windows' own ICU ------------------------------------ */

/* The few ICU C-API calls used, bound at first use from System32\icu.dll (the
 * combined, unversioned ICU Windows ships since 1903). Loaded rather than
 * linked so a Windows without it still RUNS gBASIC and only refuses zones. */
typedef void   *(*IcuCalOpen)(const WCHAR *zone, int32_t len, const char *locale,
                              int type, int *status);
typedef void    (*IcuCalClose)(void *cal);
typedef void    (*IcuCalSetMillis)(void *cal, double ms, int *status);
typedef int32_t (*IcuCalGet)(const void *cal, int field, int *status);
typedef int32_t (*IcuCalCanonical)(const WCHAR *id, int32_t len, WCHAR *result,
                                   int32_t cap, signed char *is_system, int *status);

static struct {
    int tried;
    int ok;
    IcuCalOpen open;
    IcuCalClose close;
    IcuCalSetMillis set_millis;
    IcuCalGet get;
    IcuCalCanonical canonical;
} icu;

enum { ICU_GREGORIAN = 1, ICU_ZONE_OFFSET = 15, ICU_DST_OFFSET = 16 };
#define ICU_FAILED(status) ((status) > 0)

static int icu_load(void) {
    if (icu.tried) {
        return icu.ok;
    }
    icu.tried = 1;
    HMODULE m = LoadLibraryExW(L"icu.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) {
        return 0;
    }
    /* Through a generic FUNCTION pointer, not void *: ISO C allows converting
     * one function pointer type to another, and not via an object pointer. */
    typedef void (*AnyFn)(void);
    icu.open = (IcuCalOpen)(AnyFn)GetProcAddress(m, "ucal_open");
    icu.close = (IcuCalClose)(AnyFn)GetProcAddress(m, "ucal_close");
    icu.set_millis = (IcuCalSetMillis)(AnyFn)GetProcAddress(m, "ucal_setMillis");
    icu.get = (IcuCalGet)(AnyFn)GetProcAddress(m, "ucal_get");
    icu.canonical = (IcuCalCanonical)(AnyFn)GetProcAddress(m, "ucal_getCanonicalTimeZoneID");
    icu.ok = icu.open && icu.close && icu.set_millis && icu.get && icu.canonical;
    return icu.ok;
}

/* KNOWN means ICU's own system data has it. Asked explicitly, because
 * ucal_open on an unknown name does NOT fail: it quietly opens "Etc/Unknown",
 * which is GMT -- the same silent fallback glibc's tzset makes, and the
 * reason the POSIX side checks /usr/share/zoneinfo before trusting TZ. */
int gb_zone_known(const char *zone) {
    if (!icu_load()) {
        return -1;
    }
    WCHAR *w = utf8_to_wide(zone);
    if (!w) {
        return 0;
    }
    WCHAR canon[128];
    signed char is_system = 0;
    int status = 0;
    icu.canonical(w, -1, canon, (int32_t)(sizeof canon / sizeof canon[0]), &is_system, &status);
    free(w);
    return !ICU_FAILED(status) && is_system;
}

int gb_zone_offset(const char *zone, long long utc_epoch, int *offset_seconds) {
    if (!icu_load()) {
        return -1;
    }
    WCHAR *w = utf8_to_wide(zone);
    if (!w) {
        return -1;
    }
    int status = 0;
    void *cal = icu.open(w, -1, "", ICU_GREGORIAN, &status);
    free(w);
    if (!cal || ICU_FAILED(status)) {
        if (cal) icu.close(cal);
        return -1;
    }
    icu.set_millis(cal, (double)utc_epoch * 1000.0, &status);
    int32_t zone_ms = icu.get(cal, ICU_ZONE_OFFSET, &status);
    int32_t dst_ms = icu.get(cal, ICU_DST_OFFSET, &status);
    icu.close(cal);
    if (ICU_FAILED(status)) {
        return -1;
    }
    *offset_seconds = (int)((zone_ms + dst_ms) / 1000);
    return 0;
}

/* ---- civil time: any year, not only 1970 onward --------------------------- */

/* WHY NOT THE C RUNTIME. gmtime_s, localtime_s, _mkgmtime and mktime all refuse
 * an instant before 1970 on Windows, where glibc's accept any year -- so
 * epoch() of a 1950 datetime RAISED on Windows and answered on Linux, and a
 * pinned 1900 clock read as zero (measured, examples and run_xlsx.sh). UTC is
 * therefore pure arithmetic (Howard Hinnant's days-from-civil algorithms,
 * exact for every proleptic Gregorian year), and LOCAL time is UTC plus the
 * zone's offset at that instant from the ICU above, which also carries the
 * HISTORICAL rules glibc's tz database does (New York's 1950 daylight time). */

static long long floor_div(long long a, long long b) {
    long long q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

static long long days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = floor_div(y, 400);
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? (unsigned)-3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

static void civil_from_days(long long z, long long *y, unsigned *m, unsigned *d) {
    z += 719468;
    long long era = floor_div(z, 146097);
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (long long)yoe + era * 400 + (*m <= 2);
}

struct tm *gb_gmtime(const time_t *t, struct tm *out) {
    long long secs = (long long)*t;
    long long days = floor_div(secs, 86400);
    long long rem = secs - days * 86400;
    long long y;
    unsigned m, d;
    civil_from_days(days, &y, &m, &d);
    memset(out, 0, sizeof *out);
    out->tm_year = (int)(y - 1900);
    out->tm_mon = (int)m - 1;
    out->tm_mday = (int)d;
    out->tm_hour = (int)(rem / 3600);
    out->tm_min = (int)(rem % 3600 / 60);
    out->tm_sec = (int)(rem % 60);
    out->tm_wday = (int)(floor_div(days + 4, 7) * -7 + days + 4);   /* 1970-01-01: Thursday */
    out->tm_yday = (int)(days - days_from_civil(y, 1, 1));
    return out;
}

/* Like timegm: out-of-range fields are normalised (month 12 is next January,
 * day 32 runs into the next month), and the fields are rewritten to match. */
time_t gb_timegm(struct tm *tm) {
    long long y = (long long)tm->tm_year + 1900 + floor_div(tm->tm_mon, 12);
    long long mon = tm->tm_mon - floor_div(tm->tm_mon, 12) * 12;
    long long days = days_from_civil(y, (unsigned)mon + 1, 1) + tm->tm_mday - 1;
    long long secs = days * 86400 + (long long)tm->tm_hour * 3600 + (long long)tm->tm_min * 60 +
                     tm->tm_sec;
    time_t t = (time_t)secs;
    gb_gmtime(&t, tm);
    return t;
}

/* THE LOCAL ZONE, as Linux understands it: the TZ variable when it names a zone
 * ICU knows, else the system's own zone. Windows' C runtime reads TZ only in
 * POSIX form ("EST5EDT") and MISREADS an IANA name in silence, so a TZ of
 * "Australia/Sydney" gave the system's time with no complaint (measured,
 * run_xlsx.sh); here it means what it means on Linux. NULL = ICU's default
 * zone, which ICU derives from the Windows setting. */
static const char *local_zone_name(void) {
    const char *tz = getenv("TZ");
    return (tz && tz[0] && gb_zone_known(tz) == 1) ? tz : NULL;
}

/* Offset of the LOCAL zone at UTC instant `t`, and whether that is daylight
 * time. 0 on success; -1 when ICU is unavailable. */
static int local_offset(long long t, int *offset, int *is_dst) {
    if (!icu_load()) {
        return -1;
    }
    const char *zone = local_zone_name();
    WCHAR *w = zone ? utf8_to_wide(zone) : NULL;
    int status = 0;
    void *cal = icu.open(w, w ? -1 : 0, "", ICU_GREGORIAN, &status);
    free(w);
    if (!cal || ICU_FAILED(status)) {
        if (cal) icu.close(cal);
        return -1;
    }
    icu.set_millis(cal, (double)t * 1000.0, &status);
    int32_t zone_ms = icu.get(cal, ICU_ZONE_OFFSET, &status);
    int32_t dst_ms = icu.get(cal, ICU_DST_OFFSET, &status);
    icu.close(cal);
    if (ICU_FAILED(status)) {
        return -1;
    }
    *offset = (int)((zone_ms + dst_ms) / 1000);
    *is_dst = dst_ms != 0;
    return 0;
}

struct tm *gb_localtime(const time_t *t, struct tm *out) {
    int offset = 0, is_dst = 0;
    if (local_offset((long long)*t, &offset, &is_dst) != 0) {
        /* No ICU (before Windows 10 1903): the C runtime, 1970 onward only. */
        return localtime_s(out, t) == 0 ? out : NULL;
    }
    time_t shifted = *t + (time_t)offset;
    gb_gmtime(&shifted, out);
    out->tm_isdst = is_dst;
    return out;
}

/* Local civil fields to an instant, for any year. The tm_isdst hint is not
 * consulted: the fields are resolved the way zone_resolve resolves a named
 * zone -- an ambiguous time takes the EARLIER instant, a time in the
 * spring-forward gap the one read with the pre-transition offset -- so local
 * and named zones answer alike. Returns -1 only when there is no answer. */
time_t gb_mktime(struct tm *tm) {
    struct tm copy = *tm;
    long long naive = (long long)gb_timegm(&copy);
    int before = 0, after = 0, dst = 0;
    if (local_offset(naive - 86400, &before, &dst) != 0 ||
        local_offset(naive + 86400, &after, &dst) != 0) {
        return mktime(tm);          /* no ICU: the C runtime, 1970 onward */
    }
    long long cand[2] = { naive - before, naive - after };
    int want[2] = { before, after };
    int valid[2] = { 0, 0 };
    for (int i = 0; i < 2; i++) {
        int got = 0;
        valid[i] = local_offset(cand[i], &got, &dst) == 0 && got == want[i];
    }
    if (before == after) {
        valid[1] = 0;
    }
    long long lo = cand[0] < cand[1] ? cand[0] : cand[1];
    long long hi = cand[0] < cand[1] ? cand[1] : cand[0];
    long long chosen = (valid[0] && valid[1]) ? lo
                     : valid[0] ? cand[0]
                     : valid[1] ? cand[1]
                     : hi;
    time_t t = (time_t)chosen;
    gb_localtime(&t, tm);
    return t;
}

/* ---- process.which: CreateProcess's search, answered without launching --- */

/* Is `w` an existing REGULAR file (not a directory)? */
static int which_is_file(const WCHAR *w) {
    DWORD attrs = GetFileAttributesW(w);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

/* Try dir + name (+ ".exe" when the name has no extension). On a hit, the
 * full path as UTF-8 with `/` separators; NULL otherwise. `dir` may be NULL
 * for "the name as given". */
static char *which_try(const WCHAR *dir, size_t dir_len, const WCHAR *name, int add_exe) {
    WBuf b = {0};
    int good = 1;
    if (dir && dir_len > 0) {
        good = wbuf_put(&b, dir, dir_len);
        if (good && dir[dir_len - 1] != L'\\' && dir[dir_len - 1] != L'/') {
            good = wbuf_putc(&b, L'\\');
        }
    }
    good = good && wbuf_put(&b, name, wcslen(name));
    if (good && add_exe) {
        good = wbuf_put(&b, L".exe", 4);
    }
    char *out = NULL;
    if (good && which_is_file(b.buf)) {
        WCHAR full[32768];
        DWORD n = GetFullPathNameW(b.buf, (DWORD)(sizeof full / sizeof full[0]), full, NULL);
        out = (n > 0 && n < sizeof full / sizeof full[0]) ? wide_to_utf8(full) : NULL;
        for (char *p = out; p && *p; p++) {
            if (*p == '\\') {
                *p = '/';
            }
        }
    }
    free(b.buf);
    return out;
}

char *gb_which(const char *name) {
    WCHAR *wname = utf8_to_wide(name);
    if (!wname || !wname[0]) {
        free(wname);
        return NULL;
    }
    /* CreateProcess appends ".exe" only when the LAST COMPONENT has no
     * extension at all; "tool.bat" and "tool.exe" are taken as given. */
    const WCHAR *last = wname;
    for (const WCHAR *p = wname; *p; p++) {
        if (*p == L'\\' || *p == L'/' || *p == L':') {
            last = p + 1;
        }
    }
    int add_exe = wcschr(last, L'.') == NULL;
    int is_path = last != wname;     /* a separator or a drive: not searched */

    char *hit = NULL;
    if (is_path) {
        hit = which_try(NULL, 0, wname, add_exe);
        free(wname);
        return hit;
    }

    /* The documented order: application dir, current dir, System32, System,
     * Windows, then PATH. */
    WCHAR dir[32768];
    DWORD n = GetModuleFileNameW(NULL, dir, (DWORD)(sizeof dir / sizeof dir[0]));
    if (n > 0 && n < sizeof dir / sizeof dir[0]) {
        WCHAR *slash = wcsrchr(dir, L'\\');
        if (slash) {
            hit = which_try(dir, (size_t)(slash - dir), wname, add_exe);
        }
    }
    if (!hit && (n = GetCurrentDirectoryW((DWORD)(sizeof dir / sizeof dir[0]), dir)) > 0 &&
        n < sizeof dir / sizeof dir[0]) {
        hit = which_try(dir, n, wname, add_exe);
    }
    if (!hit && (n = GetSystemDirectoryW(dir, (DWORD)(sizeof dir / sizeof dir[0]))) > 0 &&
        n < sizeof dir / sizeof dir[0]) {
        hit = which_try(dir, n, wname, add_exe);
    }
    WCHAR windir[MAX_PATH + 1];
    DWORD wn = GetWindowsDirectoryW(windir, MAX_PATH + 1);
    if (!hit && wn > 0 && wn <= MAX_PATH) {
        WCHAR sys16[MAX_PATH + 16];
        swprintf(sys16, sizeof sys16 / sizeof sys16[0], L"%ls\\System", windir);
        hit = which_try(sys16, wcslen(sys16), wname, add_exe);
        if (!hit) {
            hit = which_try(windir, wn, wname, add_exe);
        }
    }
    if (!hit) {
        DWORD need = GetEnvironmentVariableW(L"PATH", NULL, 0);
        WCHAR *path = need ? malloc((size_t)need * sizeof(WCHAR)) : NULL;
        if (path && GetEnvironmentVariableW(L"PATH", path, need) > 0) {
            WCHAR *cursor = path;
            while (!hit && cursor) {
                WCHAR *semi = wcschr(cursor, L';');
                size_t len = semi ? (size_t)(semi - cursor) : wcslen(cursor);
                /* A PATH entry may be quoted ("C:\Program Files\x"). An empty
                 * entry is skipped: unlike POSIX it does not mean the current
                 * directory, which CreateProcess already searched. */
                WCHAR *entry = cursor;
                if (len >= 2 && entry[0] == L'"' && entry[len - 1] == L'"') {
                    entry++;
                    len -= 2;
                }
                if (len > 0) {
                    hit = which_try(entry, len, wname, add_exe);
                }
                cursor = semi ? semi + 1 : NULL;
            }
        }
        free(path);
    }
    free(wname);
    return hit;
}

/* ---- process.start: the same launch, handed back running ----------------- */

static HANDLE inheritable_std(DWORD which, int writing);

/* An inheritable copy of the caller's CRT fd, for a child's stdout/stderr. */
static HANDLE inheritable_copy_of_fd(int fd) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    HANDLE dup = NULL;
    if (h == INVALID_HANDLE_VALUE ||
        !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &dup,
                         0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return NULL;
    }
    return dup;
}

/* The child's end of one output stream, per GbChildOptions; *parent_end is set
 * only for a pipe. NULL on failure. */
static HANDLE child_output(int spec, DWORD which, HANDLE *parent_end) {
    *parent_end = NULL;
    if (spec == -1) {
        HANDLE child_end = NULL;
        return child_pipe(parent_end, &child_end, 0) ? child_end : NULL;
    }
    if (spec == -2) {
        return inheritable_std(which, 1);
    }
    return inheritable_copy_of_fd(spec);
}

int gb_child_start(char *const argv[], const char *cwd,
                   const char *const *env_names, const char *const *env_values,
                   size_t env_count, const GbChildOptions *options, GbChild *child,
                   char *why, size_t why_size) {
    memset(child, 0, sizeof *child);
    child->out_fd = child->err_fd = child->in_fd = -1;

    HANDLE out_r = NULL, out_w = NULL, err_r = NULL, err_w = NULL;
    HANDLE in_parent = NULL, in_child = NULL;
    out_w = child_output(options->out_fd, STD_OUTPUT_HANDLE, &out_r);
    err_w = out_w ? child_output(options->err_fd, STD_ERROR_HANDLE, &err_r) : NULL;
    int ok = out_w && err_w;
    if (ok) {
        ok = options->want_stdin ? child_pipe(&in_parent, &in_child, 1)
                                 : (in_child = inheritable_stdin()) != NULL;
    }
    if (!ok) {
        HANDLE all[] = { out_r, out_w, err_r, err_w, in_parent, in_child };
        for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
            if (all[i]) CloseHandle(all[i]);
        }
        snprintf(why, why_size, "could not create pipes");
        return 1;
    }

    /* Listening sockets go in the inherit list, inheritable only while the
     * launch runs: the rest of the time a listener is not inheritable, so no
     * other launch (one not using an explicit list) can carry it off. */
    HANDLE socks[WIN_LAUNCH_EXTRA_MAX] = { 0 };
    size_t nsocks = options->share_count;
    if (nsocks > WIN_LAUNCH_EXTRA_MAX) {
        nsocks = WIN_LAUNCH_EXTRA_MAX;
    }
    int socks_ok = 1;
    for (size_t i = 0; i < nsocks; i++) {
        socks[i] = (HANDLE)(uintptr_t)(SOCKET)options->share_sockets[i];
        socks_ok &= SetHandleInformation(socks[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) != 0;
    }

    /* The polite stop's second road (gb_stop_event_watch): an event the child
     * inherits, named in GBASIC_STOP_EVENT, inheritable only for the launch
     * like the sockets. Ahead of the caller's env, so a caller may override
     * it; without one the child simply has Ctrl-Break alone, as before. */
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    const char **senv_names = NULL, **senv_values = NULL;
    size_t senv_count = env_count;
    char stop_text[32];
    if (stop && nsocks < WIN_LAUNCH_EXTRA_MAX &&
        SetHandleInformation(stop, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
        senv_names = malloc((env_count + 1) * sizeof *senv_names);
        senv_values = malloc((env_count + 1) * sizeof *senv_values);
    }
    if (senv_names && senv_values) {
        snprintf(stop_text, sizeof stop_text, "%llu", (unsigned long long)(uintptr_t)stop);
        int overridden = 0;
        for (size_t i = 0; i < env_count; i++) {
            overridden |= _stricmp(env_names[i], "GBASIC_STOP_EVENT") == 0;
        }
        senv_count = 0;
        if (!overridden) {
            senv_names[senv_count] = "GBASIC_STOP_EVENT";
            senv_values[senv_count++] = stop_text;
        }
        for (size_t i = 0; i < env_count; i++) {
            senv_names[senv_count] = env_names[i];
            senv_values[senv_count++] = env_values[i];
        }
        socks[nsocks] = stop;
    } else {
        free(senv_names);
        free(senv_values);
        senv_names = senv_values = NULL;
        if (stop) {
            CloseHandle(stop);
            stop = NULL;
        }
    }

    PROCESS_INFORMATION pi;
    HANDLE job = NULL;
    int rc = 1;
    if (socks_ok) {
        const char *const *use_names = senv_names ? (const char *const *)senv_names : env_names;
        const char *const *use_values = senv_values ? (const char *const *)senv_values : env_values;
        rc = win_launch_ex(NULL, argv, cwd, use_names, use_values, senv_count,
                           in_child, out_w, err_w, socks, nsocks + (stop ? 1 : 0), CREATE_NEW_PROCESS_GROUP,
                           options->memory_limit, &pi, &job, why, why_size);
    } else {
        snprintf(why, why_size, "a listening socket could not be made inheritable");
    }
    for (size_t i = 0; i < nsocks; i++) {
        SetHandleInformation(socks[i], HANDLE_FLAG_INHERIT, 0);
    }
    free(senv_names);
    free(senv_values);
    if (stop) {
        SetHandleInformation(stop, HANDLE_FLAG_INHERIT, 0);
        if (rc != 0) {
            CloseHandle(stop);
            stop = NULL;
        }
    }
    child->stop_event = stop;
    CloseHandle(out_w);
    CloseHandle(err_w);
    CloseHandle(in_child);
    if (rc != 0) {
        if (out_r) CloseHandle(out_r);
        if (err_r) CloseHandle(err_r);
        if (in_parent) CloseHandle(in_parent);
        return 1;
    }

    /* Ours become C-runtime fds: eval.c reads, writes and closes them with the
     * same calls it uses on POSIX, and closing the fd closes the handle. A
     * stream not piped has no fd here (-1), as on POSIX. */
    child->out_fd = out_r ? _open_osfhandle((intptr_t)out_r, _O_RDONLY | _O_BINARY) : -1;
    child->err_fd = err_r ? _open_osfhandle((intptr_t)err_r, _O_RDONLY | _O_BINARY) : -1;
    child->in_fd = in_parent ? _open_osfhandle((intptr_t)in_parent, _O_WRONLY | _O_BINARY) : -1;
    child->pid = (long)pi.dwProcessId;
    child->process = pi.hProcess;
    child->job = job;
    return 0;
}

long long gb_child_peak_memory(GbChild *child) {
    PROCESS_MEMORY_COUNTERS pmc;
    memset(&pmc, 0, sizeof pmc);
    if (!child->process ||
        !K32GetProcessMemoryInfo((HANDLE)child->process, &pmc, sizeof pmc)) {
        return -1;
    }
    return (long long)pmc.PeakWorkingSetSize;
}

int gb_open_append(const char *path) {
    WCHAR *w = utf8_to_wide(path);
    if (!w) {
        errno = EINVAL;
        return -1;
    }
    HANDLE h = CreateFileW(w, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES |
                               FILE_READ_EA | READ_CONTROL | SYNCHRONIZE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        errno = errno_from_win(e);
        return -1;
    }
    int fd = _open_osfhandle((intptr_t)h, _O_WRONLY | _O_APPEND | _O_BINARY);
    if (fd < 0) {
        CloseHandle(h);
    }
    return fd;
}

long gb_parent_pid(void) {
    DWORD me = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return -1;
    }
    long parent = -1;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof pe;
    for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe)) {
        if (pe.th32ProcessID == me) {
            parent = (long)pe.th32ParentProcessID;
            break;
        }
    }
    CloseHandle(snap);
    return parent;
}

/* Anonymous pipes cannot be made non-blocking or polled, so ask how much is
 * there and read exactly that. A broken pipe with nothing left is end of
 * file: the child's end was closed (it exited, or closed its stdout). */
int gb_child_read(int fd, char *buf, size_t cap) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        return -2;
    }
    DWORD avail = 0;
    if (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -2;
    }
    if (avail == 0) {
        return -1;
    }
    DWORD want = avail < cap ? avail : (DWORD)cap;
    DWORD got = 0;
    if (!ReadFile(h, buf, want, &got, NULL)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -2;
    }
    return (int)got;
}

int gb_child_exited(GbChild *child, int *exit_code) {
    if (!child->process) {
        return 1;
    }
    if (WaitForSingleObject((HANDLE)child->process, 0) != WAIT_OBJECT_0) {
        return 0;
    }
    DWORD code = 0;
    GetExitCodeProcess((HANDLE)child->process, &code);
    *exit_code = (int)code;
    return 1;
}

void gb_child_stop(GbChild *child, int force) {
    if (!child->process) {
        return;
    }
    if (!force) {
        /* both roads: Ctrl-Break where a console is shared, the event where it
         * is not (a service); a gbasic child takes either the same way */
        if (child->stop_event) {
            SetEvent((HANDLE)child->stop_event);
        }
        GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, (DWORD)child->pid);
        return;
    }
    if (child->job) {
        TerminateJobObject((HANDLE)child->job, 1);
    } else {
        TerminateProcess((HANDLE)child->process, 1);
    }
}

void gb_child_release(GbChild *child) {
    if (child->process) {
        CloseHandle((HANDLE)child->process);
        child->process = NULL;
    }
    if (child->stop_event) {
        CloseHandle((HANDLE)child->stop_event);
        child->stop_event = NULL;
    }
    if (child->job) {
        retire_job((HANDLE)child->job);
        child->job = NULL;
    }
}

/* ---- spawn: an actor is the same launch, with a control pipe ------------- */

/* One of the parent's standard handles, duplicated inheritable -- or NUL when
 * there is none (a GUI parent has no console). NULL only on failure. */
static HANDLE inheritable_std(DWORD which, int writing) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE std = GetStdHandle(which);
    HANDLE dup = NULL;
    if (std && std != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), std, GetCurrentProcess(), &dup,
                        0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return dup;
    }
    dup = CreateFileW(L"NUL", writing ? GENERIC_WRITE : GENERIC_READ,
                      FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    return dup == INVALID_HANDLE_VALUE ? NULL : dup;
}

int gb_actor_launch(const char *exe, const char *argv0, const char *entry, const char *program,
                    const char *inbox_path, int control_fd, GbChild *child,
                    char *why, size_t why_size) {
    memset(child, 0, sizeof *child);
    child->out_fd = child->err_fd = child->in_fd = -1;

    HANDLE ctl = (HANDLE)_get_osfhandle(control_fd);
    HANDLE ctl_child = NULL;
    if (ctl == INVALID_HANDLE_VALUE ||
        !DuplicateHandle(GetCurrentProcess(), ctl, GetCurrentProcess(), &ctl_child,
                         0, TRUE, DUPLICATE_SAME_ACCESS)) {
        snprintf(why, why_size, "could not pass the control pipe");
        return 1;
    }
    /* An inherited handle has the SAME VALUE in the child, so the number is
     * all the child needs (gb_fd_from_inherited). */
    char ctl_s[32];
    snprintf(ctl_s, sizeof ctl_s, "%llu", (unsigned long long)(uintptr_t)ctl_child);
    char *argv[] = {
        (char *)argv0, "--actor", (char *)entry, (char *)program,
        "--actor-inbox", (char *)inbox_path,
        "--actor-control", ctl_s,
        NULL
    };
    HANDLE in = inheritable_std(STD_INPUT_HANDLE, 0);
    HANDLE out = inheritable_std(STD_OUTPUT_HANDLE, 1);
    HANDLE err = inheritable_std(STD_ERROR_HANDLE, 1);
    int rc = 1;
    PROCESS_INFORMATION pi;
    HANDLE job = NULL;
    if (in && out && err) {
        /* CREATE_NEW_PROCESS_GROUP, as POSIX puts actors in their own process
         * group: a Ctrl-C at the console is the parent's, not the actors'. */
        rc = win_launch_ex(exe, argv, NULL, NULL, NULL, 0, in, out, err, &ctl_child, 1,
                           CREATE_NEW_PROCESS_GROUP, 0, &pi, &job, why, why_size);
    } else {
        snprintf(why, why_size, "could not pass the standard handles");
    }
    if (in) CloseHandle(in);
    if (out) CloseHandle(out);
    if (err) CloseHandle(err);
    CloseHandle(ctl_child);
    if (rc != 0) {
        return 1;
    }
    child->pid = (long)pi.dwProcessId;
    child->process = pi.hProcess;
    child->job = job;
    return 0;
}

int gb_fd_from_inherited(const char *spec) {
    char *end = NULL;
    unsigned long long v = strtoull(spec, &end, 10);
    if (!end || *end || v == 0) {
        return -1;
    }
    return _open_osfhandle((intptr_t)v, _O_WRONLY | _O_BINARY);
}

/* BCryptGenRandom takes a ULONG count, so a large request is filled in
 * pieces; the system-preferred RNG needs no algorithm handle. */
int gb_secure_random(void *buf, size_t n) {
    unsigned char *p = buf;
    while (n > 0) {
        ULONG chunk = n > 0x40000000u ? 0x40000000u : (ULONG)n;
        if (BCryptGenRandom(NULL, p, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            return -1;
        }
        p += chunk;
        n -= chunk;
    }
    return 0;
}

/* The replacing rename. Wide on both sides so a UTF-8 path is not mangled by
 * the ANSI code page; GetLastError mapped onto the errno values the callers
 * already test, EXDEV above all. */
int gb_rename_replace(const char *from, const char *to) {
    WCHAR *wfrom = utf8_to_wide(from);
    WCHAR *wto = wfrom ? utf8_to_wide(to) : NULL;
    if (!wfrom || !wto) {
        free(wfrom);
        free(wto);
        errno = EINVAL;
        return -1;
    }
    BOOL ok = MoveFileExW(wfrom, wto, MOVEFILE_REPLACE_EXISTING);
    DWORD e = ok ? 0 : GetLastError();
    free(wfrom);
    free(wto);
    if (ok) {
        return 0;
    }
    switch (e) {
        case ERROR_NOT_SAME_DEVICE:   errno = EXDEV;  break;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:    errno = ENOENT; break;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION: errno = EACCES; break;
        case ERROR_ALREADY_EXISTS:    errno = EEXIST; break;
        default:                      errno = EIO;    break;
    }
    return -1;
}

int gb_fsync_path(const char *path) {
    WCHAR *w = utf8_to_wide(path);
    if (!w) {
        errno = EINVAL;
        return -1;
    }
    DWORD attrs = GetFileAttributesW(w);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        free(w);
        errno = ENOENT;
        return -1;
    }
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        free(w);
        return 0;            /* see platform.h: NTFS journals directory entries */
    }
    HANDLE h = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        errno = EACCES;
        return -1;
    }
    BOOL ok = FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) {
        errno = EIO;
        return -1;
    }
    return 0;
}

/* _IONBF, not _IOLBF: see the header -- Windows' _IOLBF is full buffering. */
/* The reserve the Makefile's `-Wl,--stack,8388608` sets. Windows' own default is
 * 1 MB, which is why that flag exists: the 10 000-level decode cap was sized for
 * 8 MB and on 1 MB a deep document crashed the interpreter before the cap could
 * refuse it. Reported rather than queried, because what the caller needs is the
 * reserve the BUILD asked for, and this build asks for exactly this. */
long gb_stack_limit_kb(void) {
    return 8192;
}

void gb_stdout_line_buffered(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
}

/* See the header: Windows has no SIGPIPE, and a write to a closed pipe fails. */
void gb_pipe_guard_install(void) {
}

/* See the header: the same rule, kept by LOOKING, since no signal carries it
 * here. The condition is read from what a failed write to a dead pipe actually
 * reports (measured on the win11 VM, 2026-12-11), not from what POSIX would
 * report. Only a PIPE: stdout on a full disk sets the error flag too, and that
 * is not this rule. ExitProcess, not exit(), so nothing on the way out writes
 * to the broken stream again -- as the signal's default did nothing either. */
void gb_stdout_broken_check(void) {
    if (!ferror(stdout)) {
        return;
    }
    /* THE TEST IS "the error flag is set and stdout is a pipe", not the errno.
     * MEASURED on the win11 VM (2026-12-11) with a probe writing to a pipe
     * whose read end the launcher had closed: the write reports errno EINVAL
     * (22) -- not EPIPE -- and GetLastError ERROR_NO_DATA (232), unbuffered at
     * the fwrite and buffered at the flush. EINVAL is far too general a code to
     * end a program on, and GetLastError is set by any call that runs between
     * the failure and this check, so neither is the condition. What is left is
     * exact enough: a write to a pipe does not fail while its reader lives -- a
     * full pipe blocks, it does not fail -- so the flag and the file type
     * together say the reader has gone. A file (a redirect to a full disk) or a
     * console is left alone, as on POSIX, where the signal is about pipes. */
    HANDLE h = (HANDLE)_get_osfhandle(_fileno(stdout));
    if (h == INVALID_HANDLE_VALUE || GetFileType(h) != FILE_TYPE_PIPE) {
        return;
    }
    ExitProcess(GB_STDOUT_BROKEN_STATUS);
}

/* See the header: Ctrl-Break's effect, reached by an event when no console
 * carries it. */
static DWORD WINAPI stop_event_thread(LPVOID event) {
    if (WaitForSingleObject((HANDLE)event, INFINITE) != WAIT_OBJECT_0) {
        return 0;
    }
    if (gb_signal_handlers[SIGBREAK]) {
        gb_signal_handlers[SIGBREAK](SIGBREAK);   /* as the C runtime's console handler calls it */
    } else {
        ExitProcess(0xC000013AUL);   /* STATUS_CONTROL_C_EXIT: Ctrl-Break unhandled */
    }
    return 0;
}

void gb_stop_event_watch(void) {
    const char *text = getenv("GBASIC_STOP_EVENT");
    if (!text || !*text) {
        return;
    }
    HANDLE event = (HANDLE)(uintptr_t)strtoull(text, NULL, 10);
    gb_unsetenv("GBASIC_STOP_EVENT");
    DWORD flags = 0;
    if (!event || !GetHandleInformation(event, &flags)) {
        return;   /* not a handle this process holds: a variable someone else set */
    }
    SetHandleInformation(event, HANDLE_FLAG_INHERIT, 0);   /* nothing this process starts carries it on */
    HANDLE t = CreateThread(NULL, 0, stop_event_thread, event, 0, NULL);
    if (t) {
        CloseHandle(t);
    }
}

/* See the header: LF out, on every platform. */
void gb_stdio_binary(void) {
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
}

/* See the header: for a protocol on stdin, never for the console. */
void gb_stdin_binary(void) {
    _setmode(_fileno(stdin), _O_BINARY);
}

/* WSAStartup is not optional and not idempotent-by-accident: every socket call
 * before it fails with WSANOTINITIALISED. Called once, from wherever a socket is
 * first wanted; Winsock refcounts, so a second call is harmless. */
int gb_net_init(void) {
    static int started = 0;
    if (started) {
        return 1;
    }
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return 0;
    }
    started = 1;
    return 1;
}

/* `close()` on a SOCKET does not close it -- it fails, and the socket leaks
 * until the process ends. A server that leaked one per request would run for a
 * while and then stop accepting, which is the ordinary-looking failure this
 * wrapper exists to prevent. */
int gb_sock_set_timeouts(int fd, int milliseconds) {
    DWORD ms = (DWORD)(milliseconds < 0 ? 0 : milliseconds);
    int a = setsockopt((SOCKET)fd, SOL_SOCKET, SO_SNDTIMEO,
                       (const char *)&ms, (int)sizeof ms);
    int b = setsockopt((SOCKET)fd, SOL_SOCKET, SO_RCVTIMEO,
                       (const char *)&ms, (int)sizeof ms);
    return (a == 0 && b == 0) ? 1 : 0;
}

int gb_sock_close(int fd) {
    return closesocket((SOCKET)fd) == 0;
}

int gb_sock_set_inherit(int fd, int inherit) {
    return SetHandleInformation((HANDLE)(uintptr_t)(SOCKET)fd, HANDLE_FLAG_INHERIT,
                                inherit ? HANDLE_FLAG_INHERIT : 0) != 0;
}

/* FIONBIO rather than fcntl: there is no F_GETFL on a socket, and Windows
 * offers no way to READ the current mode back -- so unlike the POSIX body this
 * cannot preserve other flags. It does not need to; O_NONBLOCK is the only flag
 * this tree ever changes on a socket. */
int gb_sock_set_blocking(int fd, int blocking) {
    u_long nonblocking = blocking ? 0 : 1;
    return ioctlsocket((SOCKET)fd, FIONBIO, &nonblocking) == 0;
}

int gb_sock_would_block(void) {
    return WSAGetLastError() == WSAEWOULDBLOCK;
}

/* ---- iconv for libxml2, without the LGPL libiconv ------------------------- */
/*
 * libxml2 decodes UTF-8, UTF-16 and ISO-8859-x itself and hands every other
 * declared encoding to iconv -- referencing exactly libiconv_open, libiconv and
 * libiconv_close (nm -u). The libiconv that provides them is LGPL, and linked
 * STATICALLY into gbasic.exe it would bind every release to ship a relink kit,
 * so these three are supplied here instead, over Windows' own code pages (what
 * the retired win-iconv did; this is gBASIC's code). Measured against glibc's
 * iconv by tests/windows/xml_encodings.bas, whose expected codepoints come from
 * the encoding standards rather than from either implementation.
 *
 * ONE CHARACTER AT A TIME, because the contract is about character boundaries:
 * input ending inside a character is EINVAL (the caller resubmits it with more
 * bytes -- libxml2 converts long documents in pieces, so this happens), output
 * with no room for the next character is E2BIG, and an invalid or unmappable
 * character is EILSEQ. Only encodings whose characters are at most two bytes
 * and carry no shift state are accepted; ISO-2022, UTF-7 and GB18030's
 * four-byte forms are REFUSED at open, never half-handled.
 */
enum { GB_ICONV_CP, GB_ICONV_U16LE, GB_ICONV_U16BE };

typedef struct {
    int from_kind, to_kind;
    UINT from_cp, to_cp;
    UINT from_max;      /* MaxCharSize of a code-page source */
} GbIconv;

static int iconv_lookup(const char *name, int *kind, UINT *cp) {
    char n[64];
    size_t k = 0;
    for (const char *p = name; *p && k + 1 < sizeof n; p++) {
        char c = *p;
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            n[k++] = c;
        }
    }
    n[k] = '\0';
    static const struct { const char *name; UINT cp; } names[] = {
        {"UTF8", 65001}, {"USASCII", 20127}, {"ASCII", 20127}, {"ANSIX341968", 20127},
        {"ISO88591", 28591}, {"LATIN1", 28591}, {"ISO88592", 28592}, {"ISO88593", 28593},
        {"ISO88594", 28594}, {"ISO88595", 28595}, {"ISO88596", 28596}, {"ISO88597", 28597},
        {"ISO88598", 28598}, {"ISO88599", 28599}, {"ISO885913", 28603}, {"ISO885915", 28605},
        {"KOI8R", 20866}, {"KOI8U", 21866},
        {"SHIFTJIS", 932}, {"SJIS", 932}, {"MSKANJI", 932}, {"WINDOWS31J", 932},
        {"EUCJP", 20932},
        {"GB2312", 936}, {"GBK", 936}, {"EUCCN", 936},
        {"BIG5", 950},
        {"EUCKR", 949}, {"UHC", 949}, {"KSC5601", 949},
    };
    if (strcmp(n, "UTF16LE") == 0) { *kind = GB_ICONV_U16LE; *cp = 0; return 1; }
    if (strcmp(n, "UTF16BE") == 0) { *kind = GB_ICONV_U16BE; *cp = 0; return 1; }
    *kind = GB_ICONV_CP;
    *cp = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (strcmp(n, names[i].name) == 0) {
            *cp = names[i].cp;
            break;
        }
    }
    if (!*cp) {
        /* WINDOWS-1252, CP1252, CP437, IBM850: the number IS the code page. */
        const char *digits = NULL;
        if (strncmp(n, "WINDOWS", 7) == 0) digits = n + 7;
        else if (strncmp(n, "CP", 2) == 0) digits = n + 2;
        else if (strncmp(n, "IBM", 3) == 0) digits = n + 3;
        if (digits && *digits) {
            UINT v = 0;
            for (const char *d = digits; *d; d++) {
                if (*d < '0' || *d > '9' || v > 100000) { v = 0; break; }
                v = v * 10 + (UINT)(*d - '0');
            }
            *cp = v;
        }
    }
    if (!*cp || !IsValidCodePage(*cp)) {
        return 0;
    }
    CPINFO info;
    if (*cp != 65001 && (!GetCPInfo(*cp, &info) || info.MaxCharSize > 2)) {
        return 0;   /* stateful or four-byte: refused, not half-handled */
    }
    return 1;
}

void *libiconv_open(const char *tocode, const char *fromcode) {
    GbIconv *cd = calloc(1, sizeof *cd);
    if (!cd || !iconv_lookup(tocode, &cd->to_kind, &cd->to_cp) ||
        !iconv_lookup(fromcode, &cd->from_kind, &cd->from_cp)) {
        free(cd);
        errno = EINVAL;
        return (void *)-1;
    }
    CPINFO info;
    cd->from_max = (cd->from_kind == GB_ICONV_CP && cd->from_cp != 65001 &&
                    GetCPInfo(cd->from_cp, &info)) ? info.MaxCharSize : 1;
    return cd;
}

int libiconv_close(void *cd) {
    if (cd && cd != (void *)-1) {
        free(cd);
    }
    return 0;
}

/* Bytes in the next source character, from its first byte(s); 0 = invalid. */
static size_t iconv_char_len(const GbIconv *cd, const unsigned char *in, size_t avail) {
    if (cd->from_kind != GB_ICONV_CP) {
        if (avail < 2) return 2;
        unsigned u = cd->from_kind == GB_ICONV_U16LE ? (unsigned)(in[0] | in[1] << 8)
                                                     : (unsigned)(in[0] << 8 | in[1]);
        return (u >= 0xD800 && u <= 0xDBFF) ? 4 : 2;
    }
    if (cd->from_cp == 65001) {
        unsigned char b = in[0];
        if (b < 0x80) return 1;
        if (b >= 0xC2 && b <= 0xDF) return 2;
        if (b >= 0xE0 && b <= 0xEF) return 3;
        if (b >= 0xF0 && b <= 0xF4) return 4;
        return 0;
    }
    if (cd->from_max == 2 && IsDBCSLeadByteEx(cd->from_cp, in[0])) {
        return 2;
    }
    return 1;
}

size_t libiconv(void *handle, char **inbuf, size_t *inleft, char **outbuf, size_t *outleft) {
    GbIconv *cd = handle;
    if (!inbuf || !*inbuf) {
        return 0;               /* reset: nothing here carries shift state */
    }
    while (*inleft > 0) {
        const unsigned char *in = (const unsigned char *)*inbuf;
        size_t len = iconv_char_len(cd, in, *inleft);
        if (len == 0) { errno = EILSEQ; return (size_t)-1; }
        if (len > *inleft) { errno = EINVAL; return (size_t)-1; }

        WCHAR w[2];
        int nw;
        if (cd->from_kind == GB_ICONV_CP) {
            nw = MultiByteToWideChar(cd->from_cp, MB_ERR_INVALID_CHARS,
                                     (const char *)in, (int)len, w, 2);
            if (nw <= 0 && GetLastError() == ERROR_INVALID_FLAGS) {
                nw = MultiByteToWideChar(cd->from_cp, 0, (const char *)in, (int)len, w, 2);
            }
        } else {
            int le = cd->from_kind == GB_ICONV_U16LE;
            nw = (int)(len / 2);
            for (int i = 0; i < nw; i++) {
                w[i] = le ? (WCHAR)(in[2 * i] | in[2 * i + 1] << 8)
                          : (WCHAR)(in[2 * i] << 8 | in[2 * i + 1]);
            }
            if (nw == 2 && (w[1] < 0xDC00 || w[1] > 0xDFFF)) nw = 0;
            if (nw == 1 && w[0] >= 0xDC00 && w[0] <= 0xDFFF) nw = 0;
        }
        if (nw <= 0) { errno = EILSEQ; return (size_t)-1; }

        char tmp[8];
        int nout;
        if (cd->to_kind == GB_ICONV_CP) {
            BOOL used = FALSE;
            if (cd->to_cp == 65001) {
                nout = WideCharToMultiByte(65001, WC_ERR_INVALID_CHARS, w, nw,
                                           tmp, (int)sizeof tmp, NULL, NULL);
            } else {
                nout = WideCharToMultiByte(cd->to_cp, WC_NO_BEST_FIT_CHARS, w, nw,
                                           tmp, (int)sizeof tmp, NULL, &used);
                if (nout <= 0 && GetLastError() == ERROR_INVALID_FLAGS) {
                    nout = WideCharToMultiByte(cd->to_cp, 0, w, nw, tmp, (int)sizeof tmp,
                                               NULL, &used);
                }
            }
            if (nout <= 0 || used) { errno = EILSEQ; return (size_t)-1; }
        } else {
            int le = cd->to_kind == GB_ICONV_U16LE;
            nout = nw * 2;
            for (int i = 0; i < nw; i++) {
                tmp[2 * i + (le ? 0 : 1)] = (char)(w[i] & 0xFF);
                tmp[2 * i + (le ? 1 : 0)] = (char)(w[i] >> 8);
            }
        }
        if ((size_t)nout > *outleft) { errno = E2BIG; return (size_t)-1; }
        memcpy(*outbuf, tmp, (size_t)nout);
        *outbuf += nout;
        *outleft -= (size_t)nout;
        *inbuf += len;
        *inleft -= len;
    }
    return 0;
}

/* The system temp directory plus a random name, created with CREATE_NEW so the
 * creation is the test -- Windows has no `mkstemp`, and asking "does this name
 * exist" before creating it is the race these functions exist to avoid.
 *
 * The POSIX body gets 0600 from `mkstemp`; the callers below pass an
 * owner-only security descriptor for the same promise (owner_only_attributes). */
static int win32_temp_name(const char *dir, const char *prefix,
                           char *out, size_t out_size) {
    char root[MAX_PATH * 4];
    if (dir && dir[0] != '\0') {
        int w = snprintf(root, sizeof root, "%s", dir);
        if (w < 0 || (size_t)w >= sizeof root) {
            errno = ENAMETOOLONG;
            return -1;
        }
    } else {
        WCHAR wtmp[MAX_PATH + 1];
        DWORD n = GetTempPathW(MAX_PATH + 1, wtmp);
        if (n == 0 || n > MAX_PATH) {
            errno = EIO;
            return -1;
        }
        if (!WideCharToMultiByte(CP_UTF8, 0, wtmp, -1, root, sizeof root, NULL, NULL)) {
            errno = EIO;
            return -1;
        }
    }
    size_t len = strlen(root);
    /* JOIN WITH A FORWARD SLASH, which is the rule `gb_realpath` and
     * `gb_exe_path` already follow and which this body broke: gBASIC speaks
     * '/' and the platform layer normalises at the boundary, because the four
     * path splitters scan for '/' and nothing else. MEASURED on Windows
     * 2026-10-17 -- with a backslash here, `file_name(temp_file({prefix:
     * "vendor-"}))` answered the WHOLE PATH and `directory_name` of a file made
     * `in:` a directory answered that directory's PARENT, so the increment
     * disagreed with itself. Windows accepts '/' everywhere a path is handed
     * back to it, and a backslash cannot be part of a Windows file name, so
     * nothing is lost. */
    const char *sep = (len > 0 && (root[len - 1] == '\\' || root[len - 1] == '/'))
                          ? "" : "/";
    unsigned char rnd[8];
    if (gb_secure_random(rnd, sizeof rnd) != 0) {
        errno = EIO;
        return -1;
    }
    const char *use = (prefix && prefix[0] != '\0') ? prefix : "gbasic-";
    int w = snprintf(out, out_size,
                     "%s%s%s%02x%02x%02x%02x%02x%02x%02x%02x",
                     root, sep, use, rnd[0], rnd[1], rnd[2], rnd[3],
                     rnd[4], rnd[5], rnd[6], rnd[7]);
    if (w < 0 || (size_t)w >= out_size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

/* OWNER-ONLY, AT CREATION -- the Windows half of mkstemp's 0600 (§29 item 2).
 * MEASURED 2026-10-17 (§28): an inherited ACL is private only as far as the
 * parent folder is. On a default profile %TEMP% grants just the owner, SYSTEM
 * and Administrators; the first machine measured also carried an explicit grant
 * to an account that no longer exists; and with TEMP pointed at a shared folder
 * a temp file holding a secret was readable and modifiable by INTERACTIVE,
 * SERVICE and BATCH while `permissions` reported 0666.
 *
 * So the file is created WITH a protected DACL granting the current user full
 * access and nobody else -- in the CreateFileW / CreateDirectoryW call itself,
 * so there is no moment at which it exists with the inherited ACL, which a
 * chmod afterwards would leave. `P` blocks inheritance from the parent; on a
 * directory OI/CI carry the grant down to what is created inside it, which is
 * what 0700 means in practice. If the descriptor cannot be built, creation
 * FAILS: a temp file that is silently not private breaks the promise this
 * exists to keep. Administrators can still take ownership, as root can read a
 * 0600 file. */
static int owner_only_attributes(int for_dir, SECURITY_ATTRIBUTES *sa) {
    HANDLE token = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return -1;
    }
    DWORD need = 0;
    GetTokenInformation(token, TokenUser, NULL, 0, &need);
    TOKEN_USER *user = need ? malloc(need) : NULL;
    LPWSTR sid = NULL;
    int ok = user && GetTokenInformation(token, TokenUser, user, need, &need) &&
             ConvertSidToStringSidW(user->User.Sid, &sid);
    CloseHandle(token);
    free(user);
    if (!ok) {
        return -1;
    }
    WCHAR sddl[256];
    _snwprintf(sddl, sizeof sddl / sizeof sddl[0],
               for_dir ? L"D:P(A;OICI;FA;;;%ls)" : L"D:P(A;;FA;;;%ls)", sid);
    sddl[sizeof sddl / sizeof sddl[0] - 1] = L'\0';
    LocalFree(sid);
    PSECURITY_DESCRIPTOR sd = NULL;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1,
                                                              &sd, NULL)) {
        return -1;
    }
    sa->nLength = sizeof *sa;
    sa->lpSecurityDescriptor = sd;   /* the caller LocalFree()s it */
    sa->bInheritHandle = FALSE;
    return 0;
}

int gb_make_temp_file(const char *dir, const char *prefix, char *out, size_t out_size) {
    SECURITY_ATTRIBUTES sa;
    if (owner_only_attributes(0, &sa) != 0) {
        errno = EACCES;
        return -1;
    }
    int rc = -1;
    errno = EEXIST;
    for (int attempt = 0; attempt < 64; attempt++) {
        if (win32_temp_name(dir, prefix, out, out_size) != 0) {
            break;
        }
        WCHAR *wpath = utf8_to_wide(out);
        if (!wpath) {
            errno = ENOMEM;
            break;
        }
        HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, &sa, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD err = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
        free(wpath);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            rc = 0;
            break;
        }
        if (err != ERROR_FILE_EXISTS) {
            errno = EACCES;
            break;
        }
        errno = EEXIST;
    }
    LocalFree(sa.lpSecurityDescriptor);
    return rc;
}

int gb_make_temp_dir(const char *dir, const char *prefix, char *out, size_t out_size) {
    SECURITY_ATTRIBUTES sa;
    if (owner_only_attributes(1, &sa) != 0) {
        errno = EACCES;
        return -1;
    }
    int rc = -1;
    errno = EEXIST;
    for (int attempt = 0; attempt < 64; attempt++) {
        if (win32_temp_name(dir, prefix, out, out_size) != 0) {
            break;
        }
        WCHAR *wpath = utf8_to_wide(out);
        if (!wpath) {
            errno = ENOMEM;
            break;
        }
        BOOL ok = CreateDirectoryW(wpath, &sa);
        DWORD err = ok ? 0 : GetLastError();
        free(wpath);
        if (ok) {
            rc = 0;
            break;
        }
        if (err != ERROR_ALREADY_EXISTS) {
            errno = EACCES;
            break;
        }
        errno = EEXIST;
    }
    LocalFree(sa.lpSecurityDescriptor);
    return rc;
}

int gb_disk_space(const char *path, unsigned long long *total, unsigned long long *free_bytes,
                  unsigned long long *available) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        errno = ENOMEM;
        return -1;
    }
    DWORD attrs = GetFileAttributesW(wpath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        DWORD e = GetLastError();
        free(wpath);
        errno = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? ENOENT
              : (e == ERROR_ACCESS_DENIED) ? EACCES : EIO;
        return -1;
    }
    /* GetDiskFreeSpaceExW takes a folder: a file's is the one holding it */
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        WCHAR *cut = NULL;
        for (WCHAR *p = wpath; *p; p++) {
            if (*p == L'\\' || *p == L'/') cut = p;
        }
        if (cut) cut[1] = L'\0';
        else wcscpy(wpath, L".");
    }
    ULARGE_INTEGER avail, size, freeb;
    BOOL ok = GetDiskFreeSpaceExW(wpath, &avail, &size, &freeb);
    free(wpath);
    if (!ok) {
        errno = GetLastError() == ERROR_ACCESS_DENIED ? EACCES : EIO;
        return -1;
    }
    *total = size.QuadPart;
    *free_bytes = freeb.QuadPart;
    *available = avail.QuadPart;
    return 0;
}

/* WHO OWNS IT, by name (book gap G65). The IDS stay -1: a Windows account is a
 * SID, not a number, and inventing one would be a claim nothing here supports.
 * The NAMES are a real answer, so `permissions(f).owner_name` said "" on
 * Windows for no reason but that nobody had asked the question -- the owner and
 * group are in the file's security descriptor, and LookupAccountSid turns each
 * SID into the account's name. DOMAIN\name where the account is a domain's, so
 * two accounts of one name on different domains are not read as one; the bare
 * name where there is no domain part (a local account, or a well-known SID like
 * Administrators). Quiet on failure -- a file on a filesystem with no security
 * (FAT32, a network share that does not answer) leaves "" as before, which is
 * what the field means. */
static void sid_name(PSID sid, char *out, size_t cap) {
    if (!sid || !IsValidSid(sid) || cap == 0) {
        return;
    }
    WCHAR name[256], domain[256];
    DWORD nl = 256, dl = 256;
    SID_NAME_USE use;
    if (!LookupAccountSidW(NULL, sid, name, &nl, domain, &dl, &use)) {
        return;
    }
    WCHAR joined[520];
    if (domain[0]) {
        _snwprintf(joined, 520, L"%ls\\%ls", domain, name);
    } else {
        _snwprintf(joined, 520, L"%ls", name);
    }
    joined[519] = L'\0';
    char *utf8 = wide_to_utf8(joined);
    if (utf8) {
        /* cut on a WHOLE character: a name cut mid-sequence is not UTF-8 */
        size_t n = strlen(utf8);
        if (n >= cap) {
            n = cap - 1;
            while (n > 0 && ((unsigned char)utf8[n] & 0xC0) == 0x80) {
                n--;
            }
        }
        memcpy(out, utf8, n);
        out[n] = '\0';
        free(utf8);
    }
}

static void owner_group_names(const WCHAR *wpath, GbPermissions *out) {
    PSID owner = NULL, group = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    if (GetNamedSecurityInfoW((LPCWSTR)wpath, SE_FILE_OBJECT,
                              OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION,
                              &owner, &group, NULL, NULL, &sd) != ERROR_SUCCESS) {
        return;
    }
    sid_name(owner, out->owner_name, sizeof out->owner_name);
    sid_name(group, out->group_name, sizeof out->group_name);
    LocalFree(sd);
}

int gb_permissions(const char *path, GbPermissions *out) {
    out->owner_id = -1;
    out->group_id = -1;
    out->owner_name[0] = '\0';
    out->group_name[0] = '\0';
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        errno = ENOMEM;
        return -1;
    }
    struct _stat64 info;
    int rc = _wstat64(wpath, &info);
    if (rc != 0) {
        free(wpath);
        return -1;
    }
    /* _wstat SYNTHESISES these: 0444 when the read-only attribute is set,
     * 0666 otherwise, with 0111 added for a directory. It is what the platform
     * can say, and the reference says so beside the call. */
    out->mode = (unsigned)(info.st_mode & 07777);
    out->readable = _waccess(wpath, 4) == 0;
    out->writable = _waccess(wpath, 2) == 0;
    /* UNKNOWN, not false: Windows has no execute bit and decides by extension,
     * so `false` would be a claim nothing here supports. */
    out->executable = -1;
    owner_group_names(wpath, out);
    free(wpath);
    return 0;
}

/* The id stays -1 (see owner_group_names: a Windows account is a SID, not a
 * number), and the NAME comes from this process's token through the same
 * LookupAccountSid that names a file's owner -- NOT from GetUserNameW, which
 * answers the bare `matth` where the descriptor says `LAPHOPPER\matth`. Two
 * spellings of one account would break the thing a program actually asks:
 * whether the file it is looking at is its own. GetUserNameW is the fallback,
 * for a token this cannot read. */
long gb_current_user(char *name, size_t cap) {
    if (!cap) {
        return -1;
    }
    name[0] = '\0';
    HANDLE token = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        DWORD need = 0;
        GetTokenInformation(token, TokenUser, NULL, 0, &need);
        TOKEN_USER *user = need ? malloc(need) : NULL;
        if (user && GetTokenInformation(token, TokenUser, user, need, &need)) {
            sid_name(user->User.Sid, name, cap);
        }
        free(user);
        CloseHandle(token);
    }
    if (name[0] == '\0') {
        WCHAR wide[256];
        DWORD n = 256;
        if (GetUserNameW(wide, &n)) {
            char *utf8 = wide_to_utf8(wide);
            if (utf8) {
                size_t len = strlen(utf8);
                if (len >= cap) {
                    len = cap - 1;
                    while (len > 0 && ((unsigned char)utf8[len] & 0xC0) == 0x80) {
                        len--;
                    }
                }
                memcpy(name, utf8, len);
                name[len] = '\0';
                free(utf8);
            }
        }
    }
    return -1;
}

int gb_chmod(const char *path, unsigned mode, int *dropped) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        errno = ENOMEM;
        return -1;
    }
    DWORD attrs = GetFileAttributesW(wpath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        free(wpath);
        errno = ENOENT;
        return -1;
    }
    /* THE ONE BIT WINDOWS HAS. The owner write bit becomes the read-only
     * attribute, which applies to everybody; every other bit is dropped and
     * REPORTED rather than silently ignored. */
    if (mode & 0200u) {
        attrs &= ~(DWORD)FILE_ATTRIBUTE_READONLY;
    } else {
        attrs |= (DWORD)FILE_ATTRIBUTE_READONLY;
    }
    BOOL ok = SetFileAttributesW(wpath, attrs);
    free(wpath);
    if (!ok) {
        errno = EACCES;
        return -1;
    }
    if (dropped) {
        /* Anything beyond the owner read/write pair could not be expressed. */
        *dropped = (mode & 07577u) != (mode & 0600u) ? 1 : 0;
    }
    return 0;
}

int gb_set_mtime(const char *path, time_t when) {
    WCHAR *wpath = utf8_to_wide(path);
    if (!wpath) {
        errno = ENOMEM;
        return -1;
    }
    HANDLE h = CreateFileW(wpath, FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        errno = ENOENT;
        return -1;
    }
    /* FILETIME is 100-nanosecond ticks since 1601-01-01; the offset to the
     * Unix epoch is 11644473600 seconds. Set directly rather than through the
     * C runtime, for the reason gb_file_mtime gives: _utime goes through two
     * timezone conversions and shifts the epoch whenever TZ disagrees with
     * the system zone. */
    unsigned long long ticks =
        ((unsigned long long)when + 11644473600ULL) * 10000000ULL;
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(ticks & 0xFFFFFFFFULL);
    ft.dwHighDateTime = (DWORD)(ticks >> 32);
    BOOL ok = SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
    if (!ok) {
        errno = EACCES;
        return -1;
    }
    return 0;
}

int gb_symlink(const char *target, const char *path, char *why, size_t why_size) {
    WCHAR *wtarget = utf8_to_wide(target);
    WCHAR *wpath = utf8_to_wide(path);
    if (!wtarget || !wpath) {
        free(wtarget);
        free(wpath);
        snprintf(why, why_size, "out of memory creating symlink %s", path);
        errno = ENOMEM;
        return -1;
    }
    /* A WINDOWS SYMLINK IS TYPED, so this has to know whether the target is a
     * directory -- and a RELATIVE target is relative to the LINK, not to this
     * process. GetFileAttributesW resolves against the current directory, so
     * `symlink("../good", d + "/prune/linked")` asked about `../good` beside
     * the running program, found nothing, and made a FILE symlink pointing at
     * a directory: `is_symlink` said true and opening it gave ENOTDIR, "Not a
     * directory" (win11, 2026-12-15; run_glob's symlink tier). POSIX's
     * symlink() never looks at the target at all, which is why only Windows
     * shows it. So an unqualified target is resolved against the link's own
     * directory first, and the old question is kept as the fallback. */
    /* AND THE SEPARATOR INSIDE THE TARGET IS STORED VERBATIM in the reparse
     * point, where only a backslash resolves. The same link made twice in one
     * directory, differing in nothing else, measured `..\good` resolvable and
     * `../good` not: `is_symlink` true, `exists` false, and opening it gave
     * "Input/output error" (win11, 2026-12-15). The author's spelling is kept
     * for every message; only the bytes Windows will have to resolve are
     * rewritten, which is the glob rule (docs/compatibility_1_0.md §8) applied
     * where the OS, not gBASIC, reads the path. */
    for (WCHAR *q = wtarget; *q; q++) {
        if (*q == L'/') {
            *q = L'\\';
        }
    }
    DWORD flags = 0;
    DWORD attrs = GetFileAttributesW(wtarget);
    /* no `/` arm: the loop above left none. */
    int target_rooted = (wtarget[0] == L'\\' ||
                         (wtarget[0] && wtarget[1] == L':'));
    if (attrs == INVALID_FILE_ATTRIBUTES && !target_rooted) {
        const WCHAR *bslash = wcsrchr(wpath, L'\\');
        const WCHAR *fslash = wcsrchr(wpath, L'/');
        const WCHAR *cut = (bslash > fslash) ? bslash : fslash;
        if (cut) {
            size_t dlen = (size_t)(cut - wpath) + 1;      /* keep the separator */
            size_t tlen = wcslen(wtarget);
            WCHAR *joined = malloc((dlen + tlen + 1) * sizeof *joined);
            if (joined) {
                memcpy(joined, wpath, dlen * sizeof *joined);
                memcpy(joined + dlen, wtarget, (tlen + 1) * sizeof *joined);
                attrs = GetFileAttributesW(joined);
                free(joined);
            }
        }
    }
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        flags |= 0x1;   /* SYMBOLIC_LINK_FLAG_DIRECTORY */
    }
    /* ALLOW_UNPRIVILEGED_SYMLINK_CREATE: under Developer Mode this is all that
     * is needed, and on an older build the flag is ignored rather than fatal. */
    flags |= 0x2;
    BOOL ok = CreateSymbolicLinkW(wpath, wtarget, flags);
    DWORD err = ok ? 0 : GetLastError();
    free(wtarget);
    free(wpath);
    if (ok) {
        return 0;
    }
    if (err == ERROR_PRIVILEGE_NOT_HELD) {
        /* NAME THE PRIVILEGE. "Permission denied" sends an author to look at
         * the filesystem, where there is nothing to find: creating a symlink
         * on Windows is a POLICY decision, not a file permission. */
        snprintf(why, why_size,
                 "could not create symlink %s -> %s: Windows requires the"
                 " SeCreateSymbolicLinkPrivilege, which means Developer Mode"
                 " or an elevated process", path, target);
        errno = EPERM;
    } else {
        snprintf(why, why_size,
                 "could not create symlink %s -> %s (Windows error %lu)",
                 path, target, (unsigned long)err);
        errno = EACCES;
    }
    return -1;
}
