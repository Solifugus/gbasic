/* G-SQL's owner and protocol under test (docs/gsql_owner_design.md §8;
 * tests/run_gsql_owner.sh).
 *
 *   owner_test owner DB FD MODE   an owner with the TEST service below (what
 *                                 a client starts; GSQL_TEST_NO_SERVICE=1 for
 *                                 none, GSQL_TEST_*_MS for the timeouts)
 *   owner_test wire               frames and their reassembly
 *   owner_test protocol DIR       the handshake, transactions, cursors,
 *                                 pipelining, CANCEL, refusals
 *   owner_test noservice DIR      an owner with no SQL layer
 *   owner_test timeouts DIR       idle writers, snapshots and cursors
 *   owner_test stall DIR          a half-sent frame and an unread backlog
 *   owner_test race DIR N [R]     N clients find no owner at once, R times
 *   owner_test paths DIR          symlinks, stale sockets, where the socket lives
 *   owner_test handoff DIR        the owner killed, and SIGTERM's handoff
 *   owner_test lifetime DIR       an owner outlives its starter, then its linger
 *   owner_test group DIR          commits share syncs (gsql_group_commit_design.md)
 *   owner_test lease DIR          one owner per database where the flock is
 *                                 local to each machine (gsql_lease_design.md)
 *   owner_test cost DIR ITERS     the round trip against in process
 *
 *   owner_test readers DIR        forked readers (gsql_parallel_readers_design.md)
 *
 * THE TEST SERVICE IS NOT SQL. A statement is a word -- put, dup, get, scan,
 * count, whoami, fail, poison, slow, slowscan -- with text parameters, over
 * one tree. It
 * exists so every path the OWNER owns (transactions, the writer, cursors,
 * batches, timeouts, a dropped connection) is reached; what it computes is
 * deliberately trivial and checked by the test, not by itself.
 *
 * Prints `ok N checks` or MISMATCH lines. */

#define _POSIX_C_SOURCE 200809L
#include "gsql_client.h"
#include "gsql_owner.h"
#include "gsql_store.h"
#include "gsql_wire.h"
#include "io_internal.h"
#include "serialize_tags.h"
#include "v3.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include "gsql_sock.h"   /* Winsock, AF_UNIX, and the gs_sk_* calls the owner itself uses */
#include <io.h>
#define MSG_NOSIGNAL 0   /* Winsock raises no SIGPIPE */
/* every directory the test makes is this user's alone, as mode 0700 makes it
 * on POSIX: the store's own private mkdir. An inherited ACL may let other
 * accounts write, and the owner then refuses the directory (gs_dir_trust) */
#define mkdir(p, m) gsql_io_mkdir(gsql_io_real(), (p))
#else
#include <sys/file.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#endif

static const GsEngine *E = &gs_engine_lsm;
static long checks, mismatches;

static void mismatch(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    mismatches++;
    if (mismatches <= 40) {
        printf("MISMATCH ");
        vprintf(fmt, ap);
        printf("\n");
        fflush(stdout);
    }
    va_end(ap);
}

#define EXPECT(cond, ...)       \
    do {                        \
        checks++;               \
        if (!(cond)) {          \
            mismatch(__VA_ARGS__); \
        }                       \
    } while (0)

static int finish(void) {
    printf("ok %ld checks, %ld mismatches\n", checks, mismatches);
    return mismatches ? 1 : 0;
}

static double now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}

static void sleep_ms(long ms) {
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };
    while (nanosleep(&t, &t) != 0 && errno == EINTR) {
    }
}

/* ==== processes, pipes and sockets on both platforms ====================== *
 *
 * The tiers start processes of their own -- racing clients, a starter that is
 * killed, pretend machines -- and talk to them over pipes. POSIX forks, and
 * the child runs its part with the pipes it inherited. Windows cannot fork, so
 * the test runs ITSELF again (`owner_test child ROLE N H1..HN ARGS...`), with
 * exactly the pipe handles that part needs made inheritable, and the child
 * turns them back into descriptors. Both run the same function for a role
 * (child_main), so the code under test is what both platforms run; only the
 * way into it differs. `keep` are the descriptors the child uses, in order;
 * `drop` are the parent's other ends, which a forked child must close (a
 * Windows child never receives them).
 *
 * A Windows owner has no SIGTERM: it is DETACHED, so no console signal reaches
 * it, and its planned stop is its linger (test_proc.h). The tiers that send
 * SIGTERM say so on Windows and check the linger instead, or skip. SIGKILL is
 * TerminateProcess; SIGSTOP and SIGCONT are NtSuspendProcess and
 * NtResumeProcess, which a process may do to its own user's processes. */

static int child_main(const char *role, char **args, const int *fds);

#ifdef _WIN32
static char self_exe[MAX_PATH];

static int setenv(const char *name, const char *value, int overwrite) {
    (void)overwrite;
    SetEnvironmentVariableA(name, value);   /* what a child process is given */
    return _putenv_s(name, value) == 0 ? 0 : -1;   /* what getenv reads here */
}
static int unsetenv(const char *name) {
    SetEnvironmentVariableA(name, NULL);
    return _putenv_s(name, "") == 0 ? 0 : -1;
}

static int tp_pipe(int p[2]) {
    return _pipe(p, 1 << 16, _O_BINARY | _O_NOINHERIT);
}

/* one argument for CreateProcess's command line, quoted as the CRT undoes it */
static void tp_quote(char *out, size_t cap, size_t *len, const char *arg) {
    size_t n = *len;
    if (n && n + 1 < cap) {
        out[n++] = ' ';
    }
    if (n + 1 < cap) {
        out[n++] = '"';
    }
    for (const char *s = arg;; s++) {
        size_t bs = 0;
        while (*s == '\\') {
            bs++;
            s++;
        }
        size_t times = !*s ? bs * 2 : *s == '"' ? bs * 2 + 1 : bs;
        for (size_t i = 0; i < times && n + 1 < cap; i++) {
            out[n++] = '\\';
        }
        if (!*s) {
            break;
        }
        if (n + 1 < cap) {
            out[n++] = *s;
        }
    }
    if (n + 1 < cap) {
        out[n++] = '"';
    }
    out[n] = 0;
    *len = n;
}

/* the children this process started, by pid, for waiting on */
static struct { DWORD pid; HANDLE h; } tp_kids[512];

static pid_t tp_child(const char *role, const char *const *args, int nargs, const int *keep, int nkeep,
                      const int *drop, int ndrop) {
    (void)drop;
    (void)ndrop;
    HANDLE inherit[20];
    int ninherit = 0;
    char cmd[8192], num[32];
    size_t len = 0;
    tp_quote(cmd, sizeof cmd, &len, self_exe);
    tp_quote(cmd, sizeof cmd, &len, "child");
    tp_quote(cmd, sizeof cmd, &len, role);
    snprintf(num, sizeof num, "%d", nkeep);
    tp_quote(cmd, sizeof cmd, &len, num);
    for (int i = 0; i < nkeep && ninherit < 16; i++) {
        HANDLE dup = NULL;
        DuplicateHandle(GetCurrentProcess(), (HANDLE)_get_osfhandle(keep[i]), GetCurrentProcess(), &dup, 0, TRUE,
                        DUPLICATE_SAME_ACCESS);
        inherit[ninherit++] = dup;
        snprintf(num, sizeof num, "%llu", (unsigned long long)(uintptr_t)dup);
        tp_quote(cmd, sizeof cmd, &len, num);
    }
    for (int i = 0; i < nargs; i++) {
        tp_quote(cmd, sizeof cmd, &len, args[i]);
    }
    /* stdin and stdout NUL, stderr this process's: a child's stdout must not
     * reach the line the runner reads, and on POSIX none writes there */
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             OPEN_EXISTING, 0, NULL);
    HANDLE err = NULL;
    DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_ERROR_HANDLE), GetCurrentProcess(), &err, 0, TRUE,
                    DUPLICATE_SAME_ACCESS);
    inherit[ninherit++] = nul;
    if (err) {
        inherit[ninherit++] = err;
    }
    SIZE_T asz = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = malloc(asz);
    STARTUPINFOEXA si;
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = si.StartupInfo.hStdOutput = nul;
    si.StartupInfo.hStdError = err ? err : nul;
    int listed = attrs && InitializeProcThreadAttributeList(attrs, 1, 0, &asz) &&
                 UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
                                           (SIZE_T)ninherit * sizeof(HANDLE), NULL, NULL);
    si.lpAttributeList = listed ? attrs : NULL;
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof pi);
    BOOL ok = listed && CreateProcessA(NULL, cmd, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                                       &si.StartupInfo, &pi);
    if (listed) {
        DeleteProcThreadAttributeList(attrs);
    }
    free(attrs);
    for (int i = 0; i < ninherit; i++) {
        CloseHandle(inherit[i]);
    }
    if (!ok) {
        fprintf(stderr, "owner_test: could not start a child for %s (error %lu)\n", role, GetLastError());
        return -1;
    }
    CloseHandle(pi.hThread);
    for (size_t i = 0; i < sizeof tp_kids / sizeof tp_kids[0]; i++) {
        if (!tp_kids[i].h) {
            tp_kids[i].pid = pi.dwProcessId;
            tp_kids[i].h = pi.hProcess;
            return (pid_t)pi.dwProcessId;
        }
    }
    CloseHandle(pi.hProcess);
    return (pid_t)pi.dwProcessId;
}

/* a child's exit code, once it has exited; -1 if it is not one of ours */
static int tp_wait(pid_t pid) {
    for (size_t i = 0; i < sizeof tp_kids / sizeof tp_kids[0]; i++) {
        if (tp_kids[i].h && tp_kids[i].pid == (DWORD)pid) {
            DWORD code = 0;
            WaitForSingleObject(tp_kids[i].h, INFINITE);
            GetExitCodeProcess(tp_kids[i].h, &code);
            CloseHandle(tp_kids[i].h);
            tp_kids[i].h = NULL;
            return (int)code;
        }
    }
    return -1;
}

/* whether a child has exited within ms, and its code then */
static int tp_exited(pid_t pid, int ms, int *code) {
    for (size_t i = 0; i < sizeof tp_kids / sizeof tp_kids[0]; i++) {
        if (tp_kids[i].h && tp_kids[i].pid == (DWORD)pid) {
            if (WaitForSingleObject(tp_kids[i].h, (DWORD)ms) != WAIT_OBJECT_0) {
                return 0;
            }
            *code = tp_wait(pid);
            return 1;
        }
    }
    return 0;
}

static void tp_kill(pid_t pid) {
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid);
    if (h) {
        TerminateProcess(h, 137);
        CloseHandle(h);
    }
}

static int tp_alive(pid_t pid) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (!h) {
        return 0;
    }
    int alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
}

typedef LONG(__stdcall *TpNtSuspend)(HANDLE);
static void tp_suspend(pid_t pid, int resume) {
    TpNtSuspend f = (TpNtSuspend)(void (*)(void))GetProcAddress(GetModuleHandleA("ntdll.dll"),
                                                                 resume ? "NtResumeProcess" : "NtSuspendProcess");
    HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, (DWORD)pid);
    if (h && f) {
        f(h);
    }
    if (h) {
        CloseHandle(h);
    }
}

/* the owner has no SIGTERM on Windows: callers that send one check first */
#define TP_HAVE_SIGTERM 0

static void tp_pause_forever(void) {
    for (;;) {
        Sleep(INFINITE);
    }
}

static int sk_close(int fd) { return gs_sk_close(fd); }
static ssize_t sk_send(int fd, const void *b, size_t n) { return gs_sk_write(fd, b, n); }
static ssize_t sk_recv(int fd, void *b, size_t n) { return gs_sk_read(fd, b, n); }
static void sk_nonblock(int fd, int on) {
    u_long v = on ? 1 : 0;
    ioctlsocket((SOCKET)fd, FIONBIO, &v);
}
#define poll gs_sk_poll
#else
static int tp_pipe(int p[2]) { return pipe(p); }

static pid_t tp_child(const char *role, const char *const *args, int nargs, const int *keep, int nkeep,
                      const int *drop, int ndrop) {
    (void)nargs;
    (void)nkeep;
    pid_t kid = fork();
    if (kid == 0) {
        for (int i = 0; i < ndrop; i++) {
            close(drop[i]);
        }
        _exit(child_main(role, (char **)args, keep));
    }
    return kid;
}

static int tp_wait(pid_t pid) {
    int status = 0;
    if (waitpid(pid, &status, 0) != pid) {
        return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}

static int tp_exited(pid_t pid, int ms, int *code) {
    for (int t = 0; t <= ms / 10; t++) {
        int status = 0;
        if (waitpid(pid, &status, WNOHANG) == pid) {
            *code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
            return 1;
        }
        sleep_ms(10);
    }
    return 0;
}

static void tp_kill(pid_t pid) { kill(pid, SIGKILL); }
static int tp_alive(pid_t pid) { return kill(pid, 0) == 0; }
static void tp_suspend(pid_t pid, int resume) { kill(pid, resume ? SIGCONT : SIGSTOP); }

#define TP_HAVE_SIGTERM 1

static void tp_pause_forever(void) {
    for (;;) {
        pause();
    }
}

static int sk_close(int fd) { return close(fd); }
static ssize_t sk_send(int fd, const void *b, size_t n) { return send(fd, b, n, MSG_NOSIGNAL); }
static ssize_t sk_recv(int fd, void *b, size_t n) { return read(fd, b, n); }
static void sk_nonblock(int fd, int on) {
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, on ? fl | O_NONBLOCK : fl & ~O_NONBLOCK);
}
#endif

/* ==== the test service =================================================== */

static const unsigned char TREE[] = "t";
static GsBytes tree(void) { GsBytes b = { TREE, 1 }; return b; }

typedef struct {
    char word[16];
    long n;
    GsBytes p[8];
} Stmt;

static int parse(const GsqlStatement *s, Stmt *st, GsqlError *err) {
    char *w = v3_read_text(s->statement, s->statement_length);
    if (!w || strlen(w) >= sizeof st->word) {
        free(w);
        err->code = GSQL_SCHEMA;
        snprintf(err->message, sizeof err->message, "the test service takes a short word as its statement");
        return -1;
    }
    strcpy(st->word, w);
    free(w);
    st->n = 0;
    if (s->parameters_length) {
        st->n = v3_array_items(s->parameters, s->parameters_length, st->p, 8);
        if (st->n < 0) {
            err->code = GSQL_SCHEMA;
            snprintf(err->message, sizeof err->message, "the parameters are not an array");
            return -1;
        }
    }
    return 0;
}

static int svc_writes(void *ctx, const GsqlStatement *s, GsqlError *err) {
    (void)ctx;
    Stmt st;
    if (parse(s, &st, err)) {
        return -1;
    }
    if (!strcmp(st.word, "put") || !strcmp(st.word, "dup") || !strcmp(st.word, "poison") ||
        !strcmp(st.word, "crash_once") || !strcmp(st.word, "spin")) {
        return 1;
    }
    if (!strcmp(st.word, "get") || !strcmp(st.word, "scan") || !strcmp(st.word, "count") ||
        !strcmp(st.word, "whoami") || !strcmp(st.word, "fail") || !strcmp(st.word, "slow") ||
        !strcmp(st.word, "slowscan")) {
        return 0;
    }
    err->code = GSQL_SCHEMA;
    snprintf(err->message, sizeof err->message, "the test service has no statement %s", st.word);
    return -1;
}

/* A parameter's text, as the key bytes. */
static int key_of(const Stmt *st, long i, GsBytes *k) {
    if (i >= st->n || st->p[i].n < 2 || st->p[i].p[0] != SER_STRING) {
        return 0;
    }
    /* the payload after the tag and the one-byte length (short keys only) */
    if (st->p[i].p[1] >= 0x80 || (size_t)st->p[i].p[1] + 2 != st->p[i].n) {
        return 0;
    }
    k->p = st->p[i].p + 2;
    k->n = st->p[i].p[1];
    return 1;
}

static void w_text_n(GsqlBuf *b, const unsigned char *p, size_t n) {
    v3_u8(b, SER_STRING);
    v3_uleb(b, n);
    v3_put(b, p, n);
}

typedef struct {
    GsCursor *cur;
    int positioned;
    /* slow and slowscan: working for `left` more slices of `ms` each, then
       answering; the scan's snapshot is the transaction it began in */
    long left, ms;
    int scan;
    GsTxn *t;
    uint32_t batch;
} Scan;

static int scan_rows(Scan *sc, uint32_t count, GsqlResult *out, GsqlError *err) {
    GsqlBuf rows = {0};
    size_t n = 0;
    GsqlBuf items = {0};
    int rc = GS_OK;
    while (sc->positioned && n < count) {
        GsBytes k, v;
        if ((rc = E->key(sc->cur, &k)) || (rc = E->value(sc->cur, &v))) {
            break;
        }
        v3_w_array(&items, 2);
        w_text_n(&items, k.p, k.n);
        v3_put(&items, v.p, v.n);
        n++;
        if ((rc = E->next(sc->cur, &sc->positioned))) {
            break;
        }
    }
    if (rc) {
        gsql_buf_free(&items);
        err->code = GSQL_STORAGE;
        snprintf(err->message, sizeof err->message, "scan: the engine answered %s", gs_status_name(rc));
        return GSQL_STORAGE;
    }
    v3_w_array(&rows, n);
    v3_put(&rows, items.bytes, items.length);
    gsql_buf_free(&items);
    out->has_rows = 1;
    v3_set(&out->rows, rows.bytes, rows.length);
    gsql_buf_free(&rows);
    return GSQL_OK;
}

static void columns(GsqlResult *out) {
    out->columns.length = 0;
    v3_w_array(&out->columns, 2);
    v3_w_text(&out->columns, "key");
    v3_w_text(&out->columns, "value");
}

static int svc_resume(void *ctx, void *cursor, uint64_t budget, GsqlResult *out, GsqlError *err);
static volatile unsigned long spin_count;   /* the spin statement's work (svc_run) */

static int svc_run(void *ctx, const GsEngine *e, GsTxn *t, const GsqlStatement *s, GsqlResult *out, GsqlError *err) {
    (void)ctx;
    Stmt st;
    if (parse(s, &st, err)) {
        return err->code;
    }
    GsBytes k;
    if (!strcmp(st.word, "put") || !strcmp(st.word, "dup")) {
        if (!key_of(&st, 0, &k) || st.n < 2) {
            err->code = GSQL_SCHEMA;
            snprintf(err->message, sizeof err->message, "%s takes a key and a value", st.word);
            return GSQL_SCHEMA;
        }
        int rc = e->tree_create(t, tree());
        if (rc && rc != GS_EXISTS) {
            snprintf(err->message, sizeof err->message, "tree_create: %s", gs_status_name(rc));
            return err->code = GSQL_STORAGE;
        }
        rc = e->put(t, tree(), k, st.p[1], !strcmp(st.word, "dup") ? GS_NO_OVERWRITE : 0);
        if (rc == GS_EXISTS) {
            snprintf(err->message, sizeof err->message, "the key %.*s is already there", (int)k.n, (const char *)k.p);
            return err->code = GSQL_DUPLICATE;
        }
        if (rc) {
            snprintf(err->message, sizeof err->message, "put: %s", gs_status_name(rc));
            return err->code = GSQL_STORAGE;
        }
        out->has_affected = 1;
        out->affected = 1;
        return GSQL_OK;
    }
    if (!strcmp(st.word, "crash_once")) {
        /* the owner dies HALFWAY THROUGH a request, with a write made and not
         * committed -- the first time; once its marker exists it succeeds,
         * so a client that quietly repeated it would get an answer */
        char *mark = st.n >= 1 ? v3_read_text(st.p[0].p, st.p[0].n) : NULL;
        if (!mark) {
            snprintf(err->message, sizeof err->message, "crash_once takes a marker path");
            return err->code = GSQL_SCHEMA;
        }
        struct stat ms;
        int first = stat(mark, &ms) != 0;
        if (first) {
            FILE *f = fopen(mark, "w");
            if (f) {
                fclose(f);
            }
        }
        free(mark);
        e->tree_create(t, tree());
        GsBytes kb = { (const unsigned char *)"crashed", 7 }, vb = { (const unsigned char *)"\x05\x01x", 3 };
        e->put(t, tree(), kb, vb, 0);
        if (first) {
            _exit(9);
        }
        out->has_affected = 1;
        out->affected = 1;
        return GSQL_OK;
    }
    if (!strcmp(st.word, "spin")) {
        /* a statement that never ends: the owner busy in user code, where no
         * signal it handles gently is ever looked at */
        for (;;) {
            spin_count++;   /* volatile, at file scope: newer GCCs call a local one unused */
        }
    }
    if (!strcmp(st.word, "slow") || !strcmp(st.word, "slowscan")) {
        /* a read that answers `working` for a number of slices, each `ms`
         * long: what the owner forks a reader for. slow answers the pid of
         * the process that finished it; slowscan, the tree as `scan` does */
        char *a = st.n >= 2 ? v3_read_text(st.p[0].p, st.p[0].n) : NULL;
        char *b = st.n >= 2 ? v3_read_text(st.p[1].p, st.p[1].n) : NULL;
        Scan *sc = calloc(1, sizeof *sc);
        sc->ms = a ? atol(a) : 0;
        sc->left = b ? atol(b) : 0;
        free(a);
        free(b);
        sc->scan = !strcmp(st.word, "slowscan");
        sc->t = t;
        sc->batch = s->batch;
        if (s->sliced) {
            sleep_ms(sc->ms);
            sc->left--;
            out->working = 1;
            out->cursor = sc;
            return GSQL_OK;
        }
        while (sc->left-- > 0) {
            sleep_ms(sc->ms);
        }
        sc->left = 0;
        return svc_resume(ctx, sc, 0, out, err);
    }
    if (!strcmp(st.word, "poison")) {
        snprintf(err->message, sizeof err->message, "a failure the test service made on purpose");
        return err->code = GSQL_STORAGE;
    }
    if (!strcmp(st.word, "fail")) {
        snprintf(err->message, sizeof err->message, "refused on purpose");
        return err->code = GSQL_TYPE;
    }
    if (!strcmp(st.word, "whoami")) {
        out->has_rows = 1;
        v3_w_array(&out->rows, 1);
        v3_w_array(&out->rows, 1);
        if (s->principal_length) {
            v3_put(&out->rows, s->principal, s->principal_length);
        } else {
            v3_w_unknown(&out->rows);
        }
        return GSQL_OK;
    }
    if (!strcmp(st.word, "get")) {
        if (!key_of(&st, 0, &k)) {
            snprintf(err->message, sizeof err->message, "get takes a key");
            return err->code = GSQL_SCHEMA;
        }
        GsBytes v;
        int rc = e->get(t, tree(), k, &v);
        columns(out);
        out->has_rows = 1;
        if (rc == GS_NOT_FOUND) {
            v3_w_array(&out->rows, 0);
            return GSQL_OK;
        }
        if (rc) {
            snprintf(err->message, sizeof err->message, "get: %s", gs_status_name(rc));
            return err->code = GSQL_STORAGE;
        }
        v3_w_array(&out->rows, 1);
        v3_w_array(&out->rows, 2);
        w_text_n(&out->rows, k.p, k.n);
        v3_put(&out->rows, v.p, v.n);
        return GSQL_OK;
    }
    if (!strcmp(st.word, "count") || !strcmp(st.word, "scan")) {
        GsCursor *c;
        int rc = e->cursor_open(t, tree(), &c);
        if (rc == GS_NOT_FOUND) {
            out->has_rows = 1;
            columns(out);
            v3_w_array(&out->rows, 0);
            return GSQL_OK;
        }
        if (rc) {
            snprintf(err->message, sizeof err->message, "cursor_open: %s", gs_status_name(rc));
            return err->code = GSQL_STORAGE;
        }
        Scan *sc = calloc(1, sizeof *sc);
        sc->cur = c;
        e->first(c, &sc->positioned);
        if (!strcmp(st.word, "count")) {
            uint64_t n = 0;
            while (sc->positioned) {
                n++;
                e->next(c, &sc->positioned);
            }
            e->cursor_close(c);
            free(sc);
            out->has_rows = 1;
            v3_w_array(&out->rows, 1);
            v3_w_array(&out->rows, 1);
            v3_w_int(&out->rows, n);
            return GSQL_OK;
        }
        columns(out);
        rc = scan_rows(sc, s->batch, out, err);
        if (rc || !sc->positioned) {
            e->cursor_close(c);
            free(sc);
            return rc;
        }
        out->cursor = sc;
        return GSQL_OK;
    }
    snprintf(err->message, sizeof err->message, "no statement %s", st.word);
    return err->code = GSQL_SCHEMA;
}

static int svc_fetch(void *ctx, void *cursor, uint32_t count, GsqlResult *out, GsqlError *err) {
    (void)ctx;
    Scan *sc = cursor;
    int rc = scan_rows(sc, count, out, err);
    if (rc == GSQL_OK && !sc->positioned) {
        E->cursor_close(sc->cur);
        free(sc);
        out->cursor = NULL;
    }
    return rc;
}

static void svc_close(void *ctx, void *cursor) {
    (void)ctx;
    Scan *sc = cursor;
    if (sc->cur) {
        E->cursor_close(sc->cur);
    }
    free(sc);
}

/* slow and slowscan, a slice further */
static int svc_resume(void *ctx, void *cursor, uint64_t budget, GsqlResult *out, GsqlError *err) {
    (void)ctx;
    (void)budget;
    Scan *sc = cursor;
    if (sc->left > 0) {
        sleep_ms(sc->ms);
        sc->left--;
        out->working = 1;
        out->cursor = sc;
        return GSQL_OK;
    }
    out->has_rows = 1;
    if (!sc->scan) {
        out->columns.length = 0;
        v3_w_array(&out->columns, 1);
        v3_w_text(&out->columns, "pid");
        v3_w_array(&out->rows, 1);
        v3_w_array(&out->rows, 1);
        v3_w_int(&out->rows, (uint64_t)getpid());
        free(sc);
        out->cursor = NULL;
        return GSQL_OK;
    }
    columns(out);
    int rc = E->cursor_open(sc->t, tree(), &sc->cur);
    if (rc == GS_NOT_FOUND) {
        v3_w_array(&out->rows, 0);
        free(sc);
        out->cursor = NULL;
        return GSQL_OK;
    }
    if (rc) {
        free(sc);
        out->cursor = NULL;
        snprintf(err->message, sizeof err->message, "cursor_open: %s", gs_status_name(rc));
        return err->code = GSQL_STORAGE;
    }
    E->first(sc->cur, &sc->positioned);
    rc = scan_rows(sc, sc->batch, out, err);
    if (rc || !sc->positioned) {
        E->cursor_close(sc->cur);
        free(sc);
        out->cursor = NULL;
        return rc;
    }
    out->cursor = sc;
    return GSQL_OK;
}

static const GsqlService SERVICE = { NULL, svc_writes, svc_run, svc_fetch, svc_close, NULL, svc_resume, NULL };

static uint32_t env_ms(const char *name) {
    const char *v = getenv(name);
    return v ? (uint32_t)strtoul(v, NULL, 10) : 0;
}

/* The group tier's storage: a delay on every sync, as a NAS would add, and
 * syncs that fail while a marker file exists. syncbench's seam, in the owner. */
static long g_sync_delay_us;
static const char *g_sync_fail_file;
/* HOW MANY SYNCS THE OWNER MADE, written to GSQL_TEST_SYNC_COUNT_FILE so the
 * test process can read a number the OWNER counted. The group tier used to
 * judge grouping by a THROUGHPUT RATIO (eight clients a second against one),
 * and that ratio is not scale-free: the single client is paced by the 5 ms
 * sync and barely moves under load, while eight clients compete for the CPU
 * and fewer reach each sync in time -- so load suppresses the numerator ALONE.
 * Measured 2026-12-19: idle one=189 eight=1153 (6.11), and inside gate lane 2
 * one=162 eight=426 (2.62), under the 3.0 bound with nothing wrong. The
 * denominator fell 14%, the numerator 63%. COMMITS PER SYNC is the quantity
 * the design is about, and it is COUNTED rather than timed, so no amount of
 * contention can move it. Atomic because syncs come from more than one thread
 * (see slow_sync). */
static _Atomic long g_sync_count;
static int g_sync_count_fd = -1;
static GsqlIoOps g_slow_ops;
static const GsqlIoOps *g_real_ops;
static int slow_sync(GsqlFile *f) {
    if (g_sync_delay_us) {
#ifdef _WIN32
        /* a sleep lasts a whole timer tick on Windows, 15.6 ms by default, so
         * nanosleep(5 ms) made a 15.6 ms disk and the group tier measured
         * that (one client, 56 commits/s); a high-resolution timer waits the
         * delay asked for */
        /* one per wait: syncs may come from more than one thread */
        HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                              TIMER_ALL_ACCESS);
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)g_sync_delay_us * 10;   /* relative, in 100 ns units */
        if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
            WaitForSingleObject(timer, INFINITE);
        } else {
            Sleep((DWORD)(g_sync_delay_us / 1000));
        }
        if (timer) {
            CloseHandle(timer);
        }
#else
        struct timespec ts = { g_sync_delay_us / 1000000, (g_sync_delay_us % 1000000) * 1000 };
        nanosleep(&ts, NULL);
#endif
    }
    if (g_sync_count_fd >= 0) {
        long n = atomic_fetch_add(&g_sync_count, 1) + 1;
        /* one 8-byte write at a fixed offset: no append, no allocation, and
         * noise beside a 5 ms sync */
        if (pwrite(g_sync_count_fd, &n, sizeof n, 0) != (ssize_t)sizeof n) {
            /* nothing to do here; the test fails on a count it cannot read */
        }
    }
    if (g_sync_fail_file && access(g_sync_fail_file, F_OK) == 0) {
        return EIO;
    }
    return g_real_ops->sync(f);
}

static int owner_main(const char *db, const char *fd, const char *mode) {
    GsqlOwnerOptions o;
    memset(&o, 0, sizeof o);
    o.create = !strcmp(mode, "create");
    o.ready_fd = atoi(fd);
    o.snapshot_idle_ms = env_ms("GSQL_TEST_SNAPSHOT_MS");
    o.writer_idle_ms = env_ms("GSQL_TEST_WRITER_MS");
    o.output_limit = env_ms("GSQL_TEST_OUTPUT_LIMIT");
    o.stop_grace_s = env_ms("GSQL_TEST_STOP_GRACE_S");
    o.linger_ms = env_ms("GSQL_TEST_LINGER_MS");
    /* a pretend machine, its own local lock and scaled timings (the lease
       tier); unset, the owner is this machine's like any other */
    static GsLeaseOptions lo;
    static GsOptions so;
    const char *m = getenv("GSQL_TEST_MACHINE");
    /* an owner that finds the database's filesystem holds no sockets (the
       paths tier's fallback) */
    const char *nd = getenv("GSQL_TEST_NO_DIR_SOCKET");
    gsql_socket_test_refuse_dir(nd && *nd);
    if (m && *m) {
        gsql_socket_test_machine(m);
        lo.machine = m;
        lo.lock_local = 1;
        const char *t = getenv("GSQL_TEST_LEASE");
        unsigned r = 0, tr = 0, d = 0, st = 0;
        if (t && sscanf(t, "%u,%u,%u,%u", &r, &tr, &d, &st) == 4) {
            lo.renew_ms = r;
            lo.trust_ms = tr;
            lo.dead_ms = d;
            lo.settle_ms = st;
        }
        lo.race_ms = env_ms("GSQL_TEST_LEASE_RACE_MS");
        so.lease = &lo;
        o.store = &so;
    }
    const char *sd = getenv("GSQL_TEST_SYNC_DELAY_US"), *sf = getenv("GSQL_TEST_SYNC_FAIL_FILE");
    const char *sc = getenv("GSQL_TEST_SYNC_COUNT_FILE");
    if (sc && *sc) {
        g_sync_count_fd = open(sc, O_RDWR | O_CREAT, 0600);
    }
    if ((sd && *sd) || (sf && *sf) || g_sync_count_fd >= 0) {
        g_sync_delay_us = sd ? atol(sd) : 0;
        g_sync_fail_file = sf && *sf ? sf : NULL;
        GsqlIo *io = gsql_io_real();
        g_real_ops = io->ops;
        g_slow_ops = *io->ops;
        g_slow_ops.sync = slow_sync;
        io->ops = &g_slow_ops;
        if (!o.store) {
            o.store = &so;
        }
        so.io = io;
    }
    /* forked readers: GSQL_TEST_READERS 0 for none, and a log of them */
    const char *rv = getenv("GSQL_TEST_READERS");
    if (rv && *rv) {
        o.readers = atol(rv) <= 0 ? GSQL_READERS_NONE : (uint32_t)atol(rv);
    }
    const char *rl = getenv("GSQL_TEST_READER_LOG");
    o.reader_log = rl && *rl ? rl : NULL;
    const char *ns = getenv("GSQL_TEST_NO_SERVICE");
    return gsql_owner_run(db, ns && *ns == '1' ? NULL : &SERVICE, &o);
}

/* The busygone tier's owner: the real owner runs in a child writing its one
 * line to this process, which relays it. In GSQL_TEST_RELAY_DIR: a "busy" is
 * held back until the test has made the winner go (files busy and go); with
 * GSQL_TEST_RELAY_PROBE, a "ready" is relayed only after a connect and close
 * on the new owner's socket, as another owner's busy check makes, with its
 * pid written to the file pid; with GSQL_TEST_RELAY_LIES=N, the first N starts
 * say busy and start no owner at all (counted in the file lies). */
static int owner_relay_main(const char *db, const char *fd, const char *mode) {
    const char *dir = getenv("GSQL_TEST_RELAY_DIR");

    const char *lies = getenv("GSQL_TEST_RELAY_LIES");
    const char *probe = getenv("GSQL_TEST_RELAY_PROBE");
    char path[700];
    if (!dir) {
        return 1;
    }
    if (lies && *lies) {
        snprintf(path, sizeof path, "%s/lies", dir);
        FILE *f = fopen(path, "r");
        int told = 0;
        if (f) {
            if (fscanf(f, "%d", &told) != 1) {
                told = 0;
            }
            fclose(f);
        }
        if (told < atoi(lies)) {
            f = fopen(path, "w");
            if (f) {
                fprintf(f, "%d\n", told + 1);
                fclose(f);
            }
            return write(atoi(fd), "busy\n", 5) == 5 ? 0 : 1;
        }
    }
    int p[2];
    if (tp_pipe(p) != 0) {
        return 1;
    }
    /* the real owner, writing its line to this process; it never holds
       this process's own ready pipe */
    const char *oargs[] = { db, mode };
    int okeep[] = { p[1] }, odrop[] = { p[0], atoi(fd) };
    if (tp_child("owner", oargs, 2, okeep, 1, odrop, 2) < 0) {
        return 1;
    }
    close(p[1]);
    char line[800];
    ssize_t n = read(p[0], line, sizeof line);
    if (n <= 0) {
        return 1;
    }
    if (probe && *probe && n >= 6 && !memcmp(line, "ready ", 6)) {
        char sock[4200];
        uint64_t d, i;
        GsqlError err;
        if (gsql_socket_path(db, sock, sizeof sock, &d, &i, &err) == GSQL_OK) {
            int s = gsql_socket_connect(sock);
            if (s >= 0) {
                sk_close(s);
            }
        }
        sleep_ms(100);
        snprintf(path, sizeof path, "%s/pid", dir);
        FILE *f = fopen(path, "w");
        if (f) {
            fprintf(f, "%ld\n", atol(line + 6));
            fclose(f);
        }
    }
    if (n >= 4 && !memcmp(line, "busy", 4)) {
        char busy[700], go[700];
        snprintf(busy, sizeof busy, "%s/busy", dir);
        snprintf(go, sizeof go, "%s/go", dir);
        close(open(busy, O_CREAT | O_WRONLY, 0600));
        for (int t = 0; t < 2000 && access(go, F_OK) != 0; t++) {
            sleep_ms(10);
        }
    }
    return write(atoi(fd), line, (size_t)n) == n ? 0 : 1;
}

/* An owner is nobody's child (gsql_owner_lifetime_design.md §2), so it
 * cannot be waited for: whether pid is gone within ms, read from /proc (a
 * zombie counts as gone). */
static int gone_within(pid_t pid, int ms) {
#ifdef _WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (!h) {
        return 1;
    }
    int gone = WaitForSingleObject(h, (DWORD)ms) == WAIT_OBJECT_0;
    CloseHandle(h);
    return gone;
#else
    char stat_path[64], buf[256];
    snprintf(stat_path, sizeof stat_path, "/proc/%ld/stat", (long)pid);
    for (int t = 0; t <= ms / 10; t++) {
        FILE *f = fopen(stat_path, "r");
        if (!f) {
            return 1;
        }
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = 0;
        const char *rp = strrchr(buf, ')');
        if (rp && rp[1] == ' ' && rp[2] == 'Z') {
            return 1;
        }
        sleep_ms(10);
    }
    return 0;
#endif
}

/* ==== the client side's helpers ========================================== */

/* [0] is this program: /proc/self/exe, or on Windows its path (main) */
static const char *OWNER_ARGV[] = { "/proc/self/exe", "owner", NULL };
static const char *RELAY_ARGV[] = { "/proc/self/exe", "owner-relay", NULL };

static GsqlClient *open_db(const char *db, int create) {
    GsqlClientOptions o;
    memset(&o, 0, sizeof o);
    o.owner_argv = OWNER_ARGV;
    o.create = create;
    GsqlClient *c = NULL;
    GsqlError err;
    if (gsql_client_open(db, &o, &c, &err)) {
        mismatch("open %s: %s: %s", db, gsql_error_name(err.code), err.message);
        return NULL;
    }
    return c;
}

static void b_text_array(GsqlBuf *b, int n, const char *const *t) {
    v3_w_array(b, (size_t)n);
    for (int i = 0; i < n; i++) {
        v3_w_text(b, t[i]);
    }
}

static void b_query(GsqlBuf *b, const char *word, int n, const char *const *params, uint32_t batch) {
    b->length = 0;
    v3_w_record(b, batch ? 3 : 2);
    v3_w_name(b, "statement");
    v3_w_text(b, word);
    v3_w_name(b, "parameters");
    b_text_array(b, n, params);
    if (batch) {
        v3_w_name(b, "batch");
        v3_w_int(b, batch);
    }
}

static void b_one(GsqlBuf *b, const char *name, uint64_t v) {
    b->length = 0;
    v3_w_record(b, 1);
    v3_w_name(b, name);
    v3_w_int(b, v);
}

static void b_mode(GsqlBuf *b, const char *mode) {
    b->length = 0;
    v3_w_record(b, 1);
    v3_w_name(b, "mode");
    v3_w_text(b, mode);
}

static void b_fetch(GsqlBuf *b, uint64_t cursor, uint64_t count) {
    b->length = 0;
    v3_w_record(b, 2);
    v3_w_name(b, "cursor");
    v3_w_int(b, cursor);
    v3_w_name(b, "count");
    v3_w_int(b, count);
}

/* A reply as a word: DONE, ROWS, PONG, ERROR:CODE. */
static const char *word_of(const GsqlFrame *f, char *buf, size_t cap) {
    if (f->type == GSQL_M_ERROR || f->type == GSQL_M_REFUSED) {
        V3Field fl[16];
        long n = v3_record_fields(f->body, f->length, fl, 16);
        const V3Field *x = n > 0 ? v3_field_named(fl, n, "code") : NULL;
        char *code = x ? v3_read_text(x->v, x->vlen) : NULL;
        snprintf(buf, cap, "%s:%s", gsql_msg_name((int)f->type), code ? code : "?");
        free(code);
        return buf;
    }
    snprintf(buf, cap, "%s", gsql_msg_name((int)f->type));
    return buf;
}

static char last_message[600];

static void remember_message(const GsqlFrame *f) {
    last_message[0] = 0;
    V3Field fl[16];
    long n = v3_record_fields(f->body, f->length, fl, 16);
    const V3Field *x = n > 0 ? v3_field_named(fl, n, "message") : NULL;
    char *m = x ? v3_read_text(x->v, x->vlen) : NULL;
    if (m) {
        snprintf(last_message, sizeof last_message, "%s", m);
        free(m);
    }
}

static GsqlFrame last;
static char last_word[64];

/* One request and its reply, as a word; LOST and the like for a client error. */
static const char *call(GsqlClient *c, unsigned type, const GsqlBuf *body) {
    GsqlError err;
    if (gsql_client_call(c, type, body, &last, &err)) {
        snprintf(last_word, sizeof last_word, "client:%s", gsql_error_name(err.code));
        snprintf(last_message, sizeof last_message, "%s", err.message);
        return last_word;
    }
    remember_message(&last);
    return word_of(&last, last_word, sizeof last_word);
}

static const char *q(GsqlClient *c, const char *word, int n, const char *const *params) {
    GsqlBuf b = {0};
    b_query(&b, word, n, params, 0);
    const char *w = call(c, GSQL_M_QUERY, &b);
    gsql_buf_free(&b);
    return w;
}

static const char *begin(GsqlClient *c, const char *mode) {
    GsqlBuf b = {0};
    b_mode(&b, mode);
    const char *w = call(c, GSQL_M_BEGIN, &b);
    gsql_buf_free(&b);
    return w;
}

static int field_u64(const GsqlFrame *f, const char *name, uint64_t *v) {
    V3Field fl[16];
    long n = v3_record_fields(f->body, f->length, fl, 16);
    const V3Field *x = n > 0 ? v3_field_named(fl, n, name) : NULL;
    return x && v3_read_u64(x->v, x->vlen, v);
}

static int field_bool(const GsqlFrame *f, const char *name, int *v) {
    V3Field fl[16];
    long n = v3_record_fields(f->body, f->length, fl, 16);
    const V3Field *x = n > 0 ? v3_field_named(fl, n, name) : NULL;
    return x && v3_read_bool(x->v, x->vlen, v);
}

/* The rows of a ROWS reply, borrowed. Answers the count, or -1. */
static long rows_of(const GsqlFrame *f, GsBytes *rows, long max) {
    V3Field fl[16];
    long n = v3_record_fields(f->body, f->length, fl, 16);
    const V3Field *x = n > 0 ? v3_field_named(fl, n, "rows") : NULL;
    return x ? v3_array_items(x->v, x->vlen, rows, max) : -1;
}

/* Whether `get key` saw a row. */
static int has(GsqlClient *c, const char *key) {
    const char *p[] = { key };
    const char *w = q(c, "get", 1, p);
    if (strcmp(w, "ROWS")) {
        mismatch("get %s answered %s: %s", key, w, last_message);
        return -1;
    }
    GsBytes r[2];
    return rows_of(&last, r, 2) == 1;
}

static long count_rows(GsqlClient *c) {
    const char *w = q(c, "count", 0, NULL);
    GsBytes r[1], cells[1];
    uint64_t n;
    if (strcmp(w, "ROWS") || rows_of(&last, r, 1) != 1 || v3_array_items(r[0].p, r[0].n, cells, 1) != 1 ||
        !v3_read_u64(cells[0].p, cells[0].n, &n)) {
        mismatch("count answered %s", w);
        return -1;
    }
    return (long)n;
}

static const char *put(GsqlClient *c, const char *k, const char *v) {
    const char *p[] = { k, v };
    return q(c, "put", 2, p);
}

/* ==== raw connections, for what a well-behaved client never sends ======== */

static int raw_connect(const char *db) {
    char path[4200];
    uint64_t d, i;
    GsqlError err;
    if (gsql_socket_path(db, path, sizeof path, &d, &i, &err)) {
        mismatch("socket path: %s", err.message);
        return -1;
    }
    int s = gsql_socket_connect(path);
    if (s < 0) {
        mismatch("raw connect %s: %s", path, strerror(errno));
    }
    return s;
}

static void raw_bytes(int fd, const void *p, size_t n) {
    const unsigned char *b = p;
    while (n) {
        ssize_t w = sk_send(fd, b, n);
        if (w <= 0) {
            return;
        }
        b += w;
        n -= (size_t)w;
    }
}

static void raw_send(int fd, unsigned type, uint32_t id, const GsqlBuf *body) {
    GsqlBuf f = {0};
    gsql_frame_put(&f, type, id, body ? body->bytes : NULL, body ? body->length : 0);
    raw_bytes(fd, f.bytes, f.length);
    gsql_buf_free(&f);
}

/* GATE_TIME_SCALE (tests/portable.sh), or 1: how many times slower than an
 * x86 desktop this machine is said to be. */
static double time_scale(void) {
    const char *s = getenv("GATE_TIME_SCALE");
    double v = s ? atof(s) : 1;
    return v > 1 ? v : 1;
}

/* 1 a frame, 0 nothing within `ms`, -1 the connection ended. `ms` is a bound
 * on a reply that must come, scaled by GATE_TIME_SCALE: draining 50 000
 * pipelined pings paused 34 ms here and 7.2 s on the Orange Pi RV under ASan
 * (2026-11-11), so a 5 s bound failed there on an owner that answered every
 * one. No caller waits for nothing (0) as a success, so a longer bound only
 * makes a failure slower to report. */
static int raw_recv(int fd, GsqlReader *rd, GsqlFrame *f, int ms) {
    ms = (int)(ms * time_scale());
    for (;;) {
        int st = gsql_reader_next(rd, f);
        if (st == GSQL_READ_FRAME) {
            return 1;
        }
        struct pollfd p = { fd, POLLIN, 0 };
        int r = poll(&p, 1, ms);
        if (r == 0) {
            return 0;
        }
        unsigned char buf[65536];
        ssize_t n = sk_recv(fd, buf, sizeof buf);
        if (n <= 0) {
            return -1;
        }
        gsql_reader_feed(rd, buf, (size_t)n);
    }
}

static void raw_hello(int fd, GsqlReader *rd, uint64_t major, uint64_t minor, GsqlFrame *f) {
    GsqlBuf b = {0};
    v3_w_record(&b, 2);
    v3_w_name(&b, "major");
    v3_w_int(&b, major);
    v3_w_name(&b, "minor");
    v3_w_int(&b, minor);
    raw_send(fd, GSQL_M_HELLO, 7, &b);
    gsql_buf_free(&b);
    if (raw_recv(fd, rd, f, 5000) != 1) {
        mismatch("no answer to a raw HELLO %llu.%llu", (unsigned long long)major, (unsigned long long)minor);
        f->type = 0;
    }
}

/* ==== wire =============================================================== */

static int wire_main(void) {
    /* every code's name reads back as that code */
    for (int c = GSQL_OK; c <= GSQL_CODE_LAST; c++) {
        if (c > GSQL_MISUSE && c < GSQL_PROTOCOL) {
            continue;
        }
        EXPECT(gsql_error_code(gsql_error_name(c)) == c, "code %d's name %s reads back as %d", c, gsql_error_name(c),
               gsql_error_code(gsql_error_name(c)));
    }
    EXPECT(gsql_error_code("NO_SUCH_CODE") == -1, "an unknown name reads back as a code");

    /* a stream of frames, including an empty body, a large one and odd sizes */
    enum { NF = 40 };
    size_t lens[NF];
    GsqlBuf stream = {0};
    unsigned seed = 12345;
    for (int i = 0; i < NF; i++) {
        seed = seed * 1103515245u + 12345u;
        lens[i] = i == 0 ? 0 : i == 1 ? (1u << 20) + 3 : (seed >> 8) % 3000;
        unsigned char *body = malloc(lens[i] + 1);
        for (size_t j = 0; j < lens[i]; j++) {
            body[j] = (unsigned char)(i * 7 + (int)j);
        }
        gsql_frame_put(&stream, (unsigned)(1 + i % GSQL_M_LAST), (uint32_t)(1000 + i), body, lens[i]);
        free(body);
    }
    /* fed whole, byte by byte, and in uneven pieces: the same frames each time */
    for (int way = 0; way < 3; way++) {
        GsqlReader r = {0};
        size_t at = 0;
        int got = 0, bad = 0;
        seed = 99;
        while (at < stream.length || got < NF) {
            size_t piece = way == 0 ? stream.length : way == 1 ? 1 : 1 + (seed = seed * 1103515245u + 12345u) % 7001;
            if (at < stream.length) {
                if (piece > stream.length - at) {
                    piece = stream.length - at;
                }
                gsql_reader_feed(&r, stream.bytes + at, piece);
                at += piece;
            }
            GsqlFrame f;
            int st;
            while ((st = gsql_reader_next(&r, &f)) == GSQL_READ_FRAME) {
                int i = got++;
                if (i >= NF || f.id != (uint32_t)(1000 + i) || f.type != (unsigned)(1 + i % GSQL_M_LAST) ||
                    f.length != lens[i]) {
                    bad++;
                    continue;
                }
                for (size_t j = 0; j < f.length; j++) {
                    if (f.body[j] != (unsigned char)(i * 7 + (int)j)) {
                        bad++;
                        break;
                    }
                }
            }
            if (st != GSQL_READ_MORE) {
                bad++;
                break;
            }
            if (at >= stream.length && got < NF) {
                break;
            }
        }
        EXPECT(got == NF && bad == 0 && gsql_reader_pending(&r) == 0,
               "fed %s: %d frames of %d, %d wrong, %zu bytes left", way == 0 ? "whole" : way == 1 ? "a byte at a time" : "in pieces",
               got, NF, bad, gsql_reader_pending(&r));
        gsql_reader_free(&r);
    }
    /* every strict prefix of one frame is MORE, and the whole is the frame */
    GsqlBuf one = {0};
    gsql_frame_put(&one, GSQL_M_PING, 5, "abc", 3);
    for (size_t cut = 0; cut < one.length; cut++) {
        GsqlReader r = {0};
        GsqlFrame f;
        gsql_reader_feed(&r, one.bytes, cut);
        EXPECT(gsql_reader_next(&r, &f) == GSQL_READ_MORE, "a prefix of %zu bytes of %zu is not MORE", cut, one.length);
        gsql_reader_feed(&r, one.bytes + cut, one.length - cut);
        EXPECT(gsql_reader_next(&r, &f) == GSQL_READ_FRAME && f.id == 5 && f.length == 3 && !memcmp(f.body, "abc", 3),
               "split at %zu, the frame does not come back whole", cut);
        gsql_reader_free(&r);
    }
    gsql_buf_free(&one);
    /* the length is judged as soon as it is there */
    static const struct { uint32_t len; int want; const char *what; } L[] = {
        { 0, GSQL_READ_SHORT, "0" }, { 4, GSQL_READ_SHORT, "4" }, { 5, GSQL_READ_MORE, "5 (no body), header only" },
        { GSQL_FRAME_MAX, GSQL_READ_MORE, "the limit" }, { GSQL_FRAME_MAX + 1, GSQL_READ_TOO_LARGE, "one past the limit" },
        { 0xffffffffu, GSQL_READ_TOO_LARGE, "4 GiB" },
    };
    for (size_t i = 0; i < sizeof L / sizeof L[0]; i++) {
        unsigned char h[4] = { (unsigned char)L[i].len, (unsigned char)(L[i].len >> 8), (unsigned char)(L[i].len >> 16),
                               (unsigned char)(L[i].len >> 24) };
        GsqlReader r = {0};
        GsqlFrame f;
        gsql_reader_feed(&r, h, 4);
        int st = gsql_reader_next(&r, &f);
        EXPECT(st == L[i].want, "a length of %s answered %d, not %d", L[i].what, st, L[i].want);
        gsql_reader_free(&r);
    }
    /* a frame exactly at the limit is accepted */
    {
        GsqlBuf big = {0};
        unsigned char *body = calloc(GSQL_FRAME_MAX - 5, 1);
        gsql_frame_put(&big, GSQL_M_QUERY, 9, body, GSQL_FRAME_MAX - 5);
        free(body);
        GsqlReader r = {0};
        GsqlFrame f;
        gsql_reader_feed(&r, big.bytes, big.length);
        EXPECT(gsql_reader_next(&r, &f) == GSQL_READ_FRAME && f.length == GSQL_FRAME_MAX - 5,
               "a frame exactly at the limit was not accepted");
        gsql_reader_free(&r);
        gsql_buf_free(&big);
    }
    gsql_buf_free(&stream);
    return finish();
}

/* ==== protocol =========================================================== */

static int protocol_main(const char *dir) {
    char db[600];
    snprintf(db, sizeof db, "%s/proto", dir);
    GsqlClient *a = open_db(db, 1);
    GsqlClient *b = open_db(db, 0);
    if (!a || !b) {
        return finish();
    }
    EXPECT(gsql_client_started(a) > 0, "the first client did not start an owner");
    EXPECT(gsql_client_started(b) == 0, "the second client started an owner of its own (pid %ld)",
           (long)gsql_client_started(b));
    EXPECT(gsql_client_owner_pid(a) == gsql_client_owner_pid(b) && gsql_client_owner_pid(a) == gsql_client_started(a),
           "the two clients reached different owners: %ld and %ld", (long)gsql_client_owner_pid(a),
           (long)gsql_client_owner_pid(b));
    const char *w;

    /* ping, and the request id echoed */
    uint32_t id;
    GsqlError err;
    gsql_client_send(a, GSQL_M_PING, NULL, &id, &err);
    gsql_client_recv(a, &last, &err);
    EXPECT(last.type == GSQL_M_PONG && last.id == id, "PING %u answered %s %u", id, gsql_msg_name((int)last.type), last.id);

    /* autocommit */
    w = put(a, "k1", "one");
    uint64_t commit1 = 0;
    EXPECT(!strcmp(w, "DONE") && field_u64(&last, "commit", &commit1) && commit1 > 0,
           "an autocommit put answered %s without a commit id", w);
    uint64_t affected = 0;
    EXPECT(field_u64(&last, "rows", &affected) && affected == 1, "an autocommit put reported %llu rows",
           (unsigned long long)affected);
    EXPECT(has(b, "k1") == 1, "another client does not see a committed autocommit write");

    /* an open write is invisible until it commits */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    EXPECT(!strcmp(put(a, "k2", "two"), "DONE"), "a put in a transaction answered %s", last_word);
    uint64_t c;
    EXPECT(!field_u64(&last, "commit", &c), "a put inside a transaction reported a commit id");
    EXPECT(has(a, "k2") == 1, "a transaction does not see its own write");
    EXPECT(has(b, "k2") == 0, "an uncommitted write is visible to another connection");
    w = call(a, GSQL_M_COMMIT, NULL);
    uint64_t commit2 = 0;
    EXPECT(!strcmp(w, "DONE") && field_u64(&last, "commit", &commit2) && commit2 > commit1,
           "COMMIT answered %s, commit %llu after %llu", w, (unsigned long long)commit2, (unsigned long long)commit1);
    EXPECT(has(b, "k2") == 1, "a committed transaction is not visible");

    /* a snapshot holds while others commit */
    EXPECT(!strcmp(begin(b, "read"), "DONE"), "BEGIN READ answered %s", last_word);
    EXPECT(!strcmp(put(a, "k3", "three"), "DONE"), "an autocommit put beside a reader answered %s", last_word);
    EXPECT(has(b, "k3") == 0, "a BEGIN READ snapshot saw a later commit");
    EXPECT(!strcmp(put(b, "k4", "x"), "ERROR:READ_ONLY"), "a write in BEGIN READ answered %s", last_word);
    EXPECT(has(b, "k1") == 1, "a refused write ended the read transaction");
    EXPECT(!strcmp(call(b, GSQL_M_COMMIT, NULL), "DONE"), "COMMIT of a read answered %s", last_word);
    EXPECT(has(b, "k3") == 1, "after its snapshot ended a reader does not see a commit");

    /* state errors, beside the requests that are right */
    EXPECT(!strcmp(call(a, GSQL_M_COMMIT, NULL), "ERROR:STATE"), "COMMIT with nothing begun answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "ERROR:STATE"), "ROLLBACK with nothing begun answered %s", last_word);
    EXPECT(!strcmp(begin(a, "read"), "DONE"), "BEGIN READ answered %s", last_word);
    /* a BEGIN inside a transaction NESTS (gap G8); a read one cannot start writing */
    EXPECT(!strcmp(begin(a, "read"), "DONE"), "a BEGIN READ inside a read transaction answered %s", last_word);
    EXPECT(!strcmp(begin(a, "write"), "ERROR:READ_ONLY"), "a BEGIN WRITE inside a read one answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "the nested ROLLBACK answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK of a read answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "ERROR:STATE"), "a third ROLLBACK, with nothing open, answered %s",
           last_word);
    EXPECT(!strcmp(begin(a, "sideways"), "ERROR:PROTOCOL") && strstr(last_message, "sideways"),
           "BEGIN with a mode that is not one answered %s: %s", last_word, last_message);

    /* a refused statement leaves the transaction usable */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    const char *dup[] = { "k1", "again" };
    EXPECT(!strcmp(q(a, "dup", 2, dup), "ERROR:DUPLICATE") && strstr(last_message, "k1"),
           "a duplicate in a transaction answered %s: %s", last_word, last_message);
    EXPECT(!strcmp(put(a, "k5", "five"), "DONE"), "after a refusal the transaction refused a put: %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_COMMIT, NULL), "DONE"), "COMMIT after a refusal answered %s", last_word);
    EXPECT(has(b, "k5") == 1, "the write after a refusal was lost");

    /* an engine failure ends it: FAILED until it is ended, and nothing kept */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    EXPECT(!strcmp(put(a, "k6", "six"), "DONE"), "put answered %s", last_word);
    EXPECT(!strcmp(q(a, "poison", 0, NULL), "ERROR:STORAGE"), "poison answered %s", last_word);
    const char *k1[] = { "k1" };
    EXPECT(!strcmp(q(a, "get", 1, k1), "ERROR:FAILED") && strstr(last_message, "ROLLBACK"),
           "a statement after an engine failure answered %s: %s", last_word, last_message);
    EXPECT(!strcmp(call(a, GSQL_M_COMMIT, NULL), "ERROR:FAILED"), "COMMIT of a failed transaction answered %s", last_word);
    EXPECT(has(b, "k6") == 0, "a failed transaction's write survived");
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "after a failed transaction's COMMIT, BEGIN answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK answered %s", last_word);
    /* and its control: ROLLBACK also ends a failed one */
    begin(a, "write");
    q(a, "poison", 0, NULL);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK of a failed transaction answered %s", last_word);

    /* autocommit refusals change nothing */
    long before = count_rows(b);
    EXPECT(!strcmp(q(a, "dup", 2, dup), "ERROR:DUPLICATE"), "an autocommit duplicate answered %s", last_word);
    EXPECT(!strcmp(q(a, "poison", 0, NULL), "ERROR:STORAGE"), "an autocommit poison answered %s", last_word);
    EXPECT(!strcmp(q(a, "fail", 0, NULL), "ERROR:TYPE"), "an autocommit refused read answered %s", last_word);
    EXPECT(count_rows(b) == before, "a refused autocommit statement changed the row count");
    EXPECT(!strcmp(begin(a, "write"), "DONE") && !strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"),
           "after autocommit refusals the writer slot was not free");

    /* the writer queue: B's BEGIN WRITE waits for A's, and B's requests behind it wait too */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    GsqlBuf body = {0};
    b_mode(&body, "write");
    uint32_t bid, pid2;
    gsql_client_send(b, GSQL_M_BEGIN, &body, &bid, &err);
    gsql_client_send(b, GSQL_M_PING, NULL, &pid2, &err);
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "PONG"), "the writer was not served while another waited");
    struct pollfd pf = { gsql_client_fd(b), POLLIN, 0 };
    EXPECT(poll(&pf, 1, 150) == 0, "a waiting BEGIN WRITE was answered while another connection held the writer");
    EXPECT(!strcmp(put(a, "k7", "seven"), "DONE"), "put answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_COMMIT, NULL), "DONE"), "COMMIT answered %s", last_word);
    gsql_client_recv(b, &last, &err);
    EXPECT(last.type == GSQL_M_DONE && last.id == bid, "the waiting BEGIN was answered %s %u, not DONE %u",
           gsql_msg_name((int)last.type), last.id, bid);
    gsql_client_recv(b, &last, &err);
    EXPECT(last.type == GSQL_M_PONG && last.id == pid2, "the PING behind it was answered %s %u",
           gsql_msg_name((int)last.type), last.id);
    EXPECT(has(b, "k7") == 1, "a write transaction begun after another's commit does not see it");
    /* and a reader is never made to wait */
    EXPECT(has(a, "k1") == 1, "a reader waited behind the writer");
    EXPECT(!strcmp(call(b, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK answered %s", last_word);

    /* the writer queue is first come, first served: C, connected after B,
     * asks first and must be served first -- the owner visits connections in
     * the order they arrived, so without the queue B would win */
    {
        GsqlClient *c3 = open_db(db, 0);
        uint32_t c3id, b2id;
        EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
        gsql_client_send(c3, GSQL_M_BEGIN, &body, &c3id, &err);
        sleep_ms(50);
        gsql_client_send(b, GSQL_M_BEGIN, &body, &b2id, &err);
        sleep_ms(50);
        EXPECT(!strcmp(call(a, GSQL_M_COMMIT, NULL), "DONE"), "COMMIT answered %s", last_word);
        struct pollfd p3 = { gsql_client_fd(c3), POLLIN, 0 };
        EXPECT(poll(&p3, 1, 2000) == 1, "the first in the writer queue was not served when the writer committed");
        struct pollfd pb = { gsql_client_fd(b), POLLIN, 0 };
        EXPECT(poll(&pb, 1, 150) == 0, "the second in the writer queue was served before the first");
        gsql_client_recv(c3, &last, &err);
        EXPECT(last.id == c3id && last.type == GSQL_M_DONE, "the first waiter was answered %s", gsql_msg_name((int)last.type));
        EXPECT(!strcmp(call(c3, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK answered %s", last_word);
        gsql_client_recv(b, &last, &err);
        EXPECT(last.id == b2id && last.type == GSQL_M_DONE, "the second waiter was answered %s",
               gsql_msg_name((int)last.type));
        EXPECT(!strcmp(call(b, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK answered %s", last_word);
        gsql_client_close(c3);
    }

    /* CANCEL of a waiting request */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    gsql_client_send(b, GSQL_M_BEGIN, &body, &bid, &err);
    sleep_ms(50);
    GsqlBuf cb = {0};
    b_one(&cb, "request", bid);
    uint32_t cid;
    gsql_client_send(b, GSQL_M_CANCEL, &cb, &cid, &err);
    gsql_client_recv(b, &last, &err);
    EXPECT(last.id == bid && !strcmp(word_of(&last, last_word, sizeof last_word), "ERROR:CANCELLED"),
           "the cancelled BEGIN was answered %s for %u", last_word, last.id);
    gsql_client_recv(b, &last, &err);
    int hit = 0;
    EXPECT(last.id == cid && last.type == GSQL_M_DONE && field_bool(&last, "cancelled", &hit) && hit,
           "the CANCEL was answered %s, cancelled %d", gsql_msg_name((int)last.type), hit);
    b_one(&cb, "request", 424242);
    w = call(b, GSQL_M_CANCEL, &cb);
    EXPECT(!strcmp(w, "DONE") && field_bool(&last, "cancelled", &hit) && !hit,
           "a CANCEL of nothing answered %s, cancelled %d", w, hit);
    EXPECT(!strcmp(call(b, GSQL_M_PING, NULL), "PONG"), "after a CANCEL the connection was not usable");
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK answered %s", last_word);
    EXPECT(!strcmp(begin(b, "write"), "DONE") && !strcmp(call(b, GSQL_M_ROLLBACK, NULL), "DONE"),
           "after a cancelled wait the connection could not take the writer");
    gsql_buf_free(&cb);

    /* a dropped connection rolls back and frees the writer */
    {
        GsqlReader rd = {0};
        GsqlFrame f;
        int fd = raw_connect(db);
        raw_hello(fd, &rd, GSQL_PROTO_MAJOR, GSQL_PROTO_MINOR, &f);
        GsqlBuf bb = {0};
        b_mode(&bb, "write");
        raw_send(fd, GSQL_M_BEGIN, 1, &bb);
        const char *p[] = { "k8", "eight" };
        b_query(&bb, "put", 2, p, 0);
        raw_send(fd, GSQL_M_QUERY, 2, &bb);
        int r1 = raw_recv(fd, &rd, &f, 5000), r2 = raw_recv(fd, &rd, &f, 5000);
        EXPECT(r1 == 1 && r2 == 1 && f.type == GSQL_M_DONE, "the raw writer's put was not answered DONE");
        sk_close(fd);
        gsql_reader_free(&rd);
        gsql_buf_free(&bb);
        double t0 = now_us();
        EXPECT(!strcmp(begin(a, "write"), "DONE"), "after a writer dropped its connection BEGIN answered %s", last_word);
        EXPECT(now_us() - t0 < 2e6, "the writer slot took %.0f ms to come back after a dropped connection",
               (now_us() - t0) / 1e3);
        EXPECT(has(a, "k8") == 0, "a dropped connection's uncommitted write survived");
        call(a, GSQL_M_ROLLBACK, NULL);
    }

    /* cursors: batches, the end, the snapshot they hold, and their ids */
    begin(a, "write");
    for (int i = 0; i < 250; i++) {
        char k[16];
        snprintf(k, sizeof k, "s%03d", i);
        put(a, k, "v");
    }
    call(a, GSQL_M_COMMIT, NULL);
    long total = count_rows(a);
    GsqlBuf qb = {0};
    b_query(&qb, "scan", 0, NULL, 100);
    w = call(b, GSQL_M_QUERY, &qb);
    uint64_t cur = 0;
    int more = 0;
    GsBytes rows[300];
    EXPECT(!strcmp(w, "ROWS") && field_u64(&last, "cursor", &cur) && field_bool(&last, "more", &more) && more &&
           rows_of(&last, rows, 300) == 100, "a scan of %ld rows by 100 answered %s, more %d, %ld rows", total, w, more,
           rows_of(&last, rows, 300));
    V3Field fl[16];
    long nf = v3_record_fields(last.body, last.length, fl, 16);
    EXPECT(nf > 0 && v3_field_named(fl, nf, "columns"), "the first batch carries no columns");
    EXPECT(!strcmp(put(a, "zzz", "late"), "DONE"), "a write beside an open cursor answered %s", last_word);
    long seen = 100;
    int saw_late = 0;
    GsqlBuf fb = {0};
    for (int i = 0; i < 10 && more; i++) {
        b_fetch(&fb, cur, 100);
        w = call(b, GSQL_M_FETCH, &fb);
        long n = rows_of(&last, rows, 300);
        if (strcmp(w, "ROWS") || n < 0) {
            mismatch("FETCH answered %s", w);
            break;
        }
        for (long j = 0; j < n; j++) {
            GsBytes cells[2];
            if (v3_array_items(rows[j].p, rows[j].n, cells, 2) == 2 && cells[0].n == 5 && !memcmp(cells[0].p + 2, "zzz", 3)) {
                saw_late = 1;
            }
        }
        seen += n;
        field_bool(&last, "more", &more);
        nf = v3_record_fields(last.body, last.length, fl, 16);
        if (i == 0) {
            EXPECT(nf > 0 && !v3_field_named(fl, nf, "columns"), "a later batch repeats the columns");
        }
        if (!more) {
            EXPECT(nf > 0 && !v3_field_named(fl, nf, "cursor"), "the last batch still names a cursor");
        }
    }
    EXPECT(seen == total && !more, "a cursor gave %ld rows of %ld", seen, total);
    EXPECT(!saw_late, "a cursor's snapshot saw a row committed after it opened");
    b_fetch(&fb, cur, 100);
    EXPECT(!strcmp(call(b, GSQL_M_FETCH, &fb), "ERROR:NOT_FOUND"), "a FETCH past the end answered %s", last_word);
    /* CLOSE, and the cursor is gone */
    call(b, GSQL_M_QUERY, &qb);
    field_u64(&last, "cursor", &cur);
    b_one(&fb, "cursor", cur);
    EXPECT(!strcmp(call(b, GSQL_M_CLOSE, &fb), "DONE"), "CLOSE answered %s", last_word);
    b_fetch(&fb, cur, 10);
    EXPECT(!strcmp(call(b, GSQL_M_FETCH, &fb), "ERROR:NOT_FOUND"), "a FETCH after CLOSE answered %s", last_word);
    /* a cursor opened in a transaction ends with it */
    begin(b, "read");
    call(b, GSQL_M_QUERY, &qb);
    EXPECT(field_u64(&last, "cursor", &cur), "a scan in BEGIN READ has no cursor");
    call(b, GSQL_M_COMMIT, NULL);
    b_fetch(&fb, cur, 10);
    EXPECT(!strcmp(call(b, GSQL_M_FETCH, &fb), "ERROR:NOT_FOUND"), "a cursor outlived its transaction: %s", last_word);
    /* a small read keeps no cursor */
    b_query(&qb, "scan", 0, NULL, 100000);
    w = call(b, GSQL_M_QUERY, &qb);
    EXPECT(!strcmp(w, "ROWS") && !field_u64(&last, "cursor", &cur) && field_bool(&last, "more", &more) && !more,
           "a scan that fits one batch answered %s with a cursor", w);
    gsql_buf_free(&qb);
    gsql_buf_free(&fb);

    /* the principal reaches the service as the client sent it */
    {
        GsqlBuf pb = {0};
        v3_w_record(&pb, 2);
        v3_w_name(&pb, "statement");
        v3_w_text(&pb, "whoami");
        v3_w_name(&pb, "principal");
        v3_w_record(&pb, 1);
        v3_w_name(&pb, "user");
        v3_w_text(&pb, "gwen");
        size_t plen = pb.length;
        GsqlBuf want = {0};
        v3_w_record(&want, 1);
        v3_w_name(&want, "user");
        v3_w_text(&want, "gwen");
        w = call(a, GSQL_M_QUERY, &pb);
        GsBytes r[1], cells[1];
        EXPECT(!strcmp(w, "ROWS") && rows_of(&last, r, 1) == 1 && v3_array_items(r[0].p, r[0].n, cells, 1) == 1 &&
               cells[0].n == want.length && !memcmp(cells[0].p, want.bytes, want.length),
               "the principal did not reach the service unchanged (%s, %zu bytes sent)", w, plen);
        gsql_buf_free(&pb);
        gsql_buf_free(&want);
    }

    /* pipelining: many requests, then their answers in order */
    {
        enum { NP = 60 };
        uint32_t ids[NP];
        for (int i = 0; i < NP; i++) {
            if (i % 3 == 0) {
                gsql_client_send(a, GSQL_M_PING, NULL, &ids[i], &err);
            } else {
                GsqlBuf gb = {0};
                const char *p[] = { "k1" };
                b_query(&gb, "get", 1, p, 0);
                gsql_client_send(a, GSQL_M_QUERY, &gb, &ids[i], &err);
                gsql_buf_free(&gb);
            }
        }
        int order = 1;
        for (int i = 0; i < NP; i++) {
            if (gsql_client_recv(a, &last, &err) || last.id != ids[i] ||
                last.type != (i % 3 == 0 ? GSQL_M_PONG : GSQL_M_ROWS)) {
                order = 0;
            }
        }
        EXPECT(order, "%d pipelined requests were not answered in order", NP);
    }

    /* PREPARE: this service has none, and says so by name */
    {
        GsqlBuf pb = {0};
        v3_w_record(&pb, 1);
        v3_w_name(&pb, "statement");
        v3_w_text(&pb, "get");
        EXPECT(!strcmp(call(a, GSQL_M_PREPARE, &pb), "ERROR:UNSUPPORTED") && strstr(last_message, "prepare"),
               "PREPARE without a prepare answered %s: %s", last_word, last_message);
        pb.length = 0;
        v3_w_record(&pb, 0);
        EXPECT(!strcmp(call(a, GSQL_M_QUERY, &pb), "ERROR:PROTOCOL") && strstr(last_message, "statement"),
               "a QUERY with no statement answered %s", last_word);
        gsql_buf_free(&pb);
    }

    /* the handshake's refusals, and a newer minor accepted */
    {
        GsqlReader rd = {0};
        GsqlFrame f;
        int fd = raw_connect(db);
        raw_send(fd, GSQL_M_PING, 3, NULL);
        int r = raw_recv(fd, &rd, &f, 5000);
        EXPECT(r == 1 && f.type == GSQL_M_REFUSED, "a first message that is not HELLO was not REFUSED");
        remember_message(&f);
        EXPECT(strstr(last_message, "HELLO") && strstr(last_message, "PING"), "the refusal does not say why: %s",
               last_message);
        EXPECT(raw_recv(fd, &rd, &f, 5000) == -1, "after refusing, the owner kept the connection open");
        sk_close(fd);
        gsql_reader_free(&rd);

        fd = raw_connect(db);
        raw_hello(fd, &rd, 2, 0, &f);
        EXPECT(!strcmp(word_of(&f, last_word, sizeof last_word), "REFUSED:VERSION"), "a HELLO of major 2 answered %s",
               last_word);
        remember_message(&f);
        EXPECT(strstr(last_message, "2.0") && strstr(last_message, "1.0"), "the version refusal does not name both: %s",
               last_message);
        sk_close(fd);
        gsql_reader_free(&rd);

        fd = raw_connect(db);
        raw_hello(fd, &rd, GSQL_PROTO_MAJOR, 7, &f);
        EXPECT(f.type == GSQL_M_WELCOME, "a HELLO of a newer minor was not welcomed");
        /* and on a working connection: an unknown type is refused and the
         * connection stays; a second HELLO is STATE */
        raw_send(fd, 99, 4, NULL);
        r = raw_recv(fd, &rd, &f, 5000);
        EXPECT(r == 1 && !strcmp(word_of(&f, last_word, sizeof last_word), "ERROR:PROTOCOL") && f.id == 4,
               "an unknown message type answered %s", last_word);
        raw_send(fd, GSQL_M_HELLO, 5, NULL);
        r = raw_recv(fd, &rd, &f, 5000);
        EXPECT(r == 1 && !strcmp(word_of(&f, last_word, sizeof last_word), "ERROR:STATE"), "a second HELLO answered %s",
               last_word);
        raw_send(fd, GSQL_M_PING, 6, NULL);
        EXPECT(raw_recv(fd, &rd, &f, 5000) == 1 && f.type == GSQL_M_PONG, "after refusals the connection was not usable");
        /* a length no frame can have: said, then closed */
        unsigned char shortlen[4] = { 3, 0, 0, 0 };
        raw_bytes(fd, shortlen, 4);
        r = raw_recv(fd, &rd, &f, 5000);
        EXPECT(r == 1 && !strcmp(word_of(&f, last_word, sizeof last_word), "ERROR:PROTOCOL"),
               "a frame length of 3 answered %s", last_word);
        EXPECT(raw_recv(fd, &rd, &f, 5000) == -1, "after a short length the connection stayed open");
        sk_close(fd);
        gsql_reader_free(&rd);

        fd = raw_connect(db);
        raw_hello(fd, &rd, GSQL_PROTO_MAJOR, 0, &f);
        unsigned char huge[4] = { 0, 0, 0, 2 };    /* 32 MiB, and none of it sent */
        raw_bytes(fd, huge, 4);
        r = raw_recv(fd, &rd, &f, 5000);
        EXPECT(r == 1 && !strcmp(word_of(&f, last_word, sizeof last_word), "ERROR:TOO_LARGE"),
               "a 32 MiB frame length answered %s", last_word);
        EXPECT(raw_recv(fd, &rd, &f, 5000) == -1, "after a frame too large the connection stayed open");
        sk_close(fd);
        gsql_reader_free(&rd);
    }
    /* the client's own refusal: a major this owner does not speak */
    {
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = OWNER_ARGV;
        o.major = 2;
        GsqlClient *x = NULL;
        int rc = gsql_client_open(db, &o, &x, &err);
        EXPECT(rc == GSQL_VERSION && strstr(err.message, "2.0"), "a client of major 2 was answered %s: %s",
               gsql_error_name(rc), err.message);
        gsql_client_close(x);
    }
    gsql_buf_free(&body);
    gsql_client_close(b);
    gsql_client_close(a);
    return finish();
}

/* ==== no service ========================================================= */

static int noservice_main(const char *dir) {
    char db[600];
    snprintf(db, sizeof db, "%s/nosvc", dir);
    setenv("GSQL_TEST_NO_SERVICE", "1", 1);
    GsqlClient *a = open_db(db, 1);
    unsetenv("GSQL_TEST_NO_SERVICE");
    if (!a) {
        return finish();
    }
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "PONG"), "an owner with no service does not answer PING");
    EXPECT(!strcmp(put(a, "k", "v"), "ERROR:UNSUPPORTED") && strstr(last_message, "SQL layer"),
           "a statement with no service answered %s: %s", last_word, last_message);
    GsqlBuf pb = {0};
    v3_w_record(&pb, 1);
    v3_w_name(&pb, "statement");
    v3_w_text(&pb, "x");
    EXPECT(!strcmp(call(a, GSQL_M_PREPARE, &pb), "ERROR:UNSUPPORTED") && strstr(last_message, "SQL layer"),
           "PREPARE with no service answered %s: %s", last_word, last_message);
    gsql_buf_free(&pb);
    /* the owner's own requests do not need a service */
    EXPECT(!strcmp(begin(a, "write"), "DONE") && !strcmp(call(a, GSQL_M_COMMIT, NULL), "DONE"),
           "BEGIN and COMMIT with no service answered %s", last_word);
    gsql_client_close(a);
    return finish();
}

/* ==== timeouts =========================================================== */

static int timeouts_main(const char *dir) {
    char db[600];
    snprintf(db, sizeof db, "%s/idle", dir);
    setenv("GSQL_TEST_SNAPSHOT_MS", "300", 1);
    setenv("GSQL_TEST_WRITER_MS", "300", 1);
    GsqlClient *a = open_db(db, 1);
    GsqlClient *b = a ? open_db(db, 0) : NULL;
    if (!a || !b) {
        return finish();
    }
    for (int i = 0; i < 30; i++) {
        char k[16];
        snprintf(k, sizeof k, "r%02d", i);
        put(a, k, "v");
    }
    /* an idle writer is rolled back, and the next writer goes on */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    put(a, "lost", "x");
    GsqlBuf mb = {0};
    b_mode(&mb, "write");
    double t0 = now_us();
    EXPECT(!strcmp(call(b, GSQL_M_BEGIN, &mb), "DONE"), "the waiting writer was answered %s", last_word);
    double waited = (now_us() - t0) / 1e3;
    EXPECT(waited > 200 && waited < 3000, "the next writer waited %.0f ms for a 300 ms idle timeout", waited);
    call(b, GSQL_M_ROLLBACK, NULL);
    EXPECT(!strcmp(put(a, "after", "x"), "ERROR:TIMEOUT") && strstr(last_message, "idle"),
           "the timed-out writer's next statement answered %s: %s", last_word, last_message);
    EXPECT(!strcmp(begin(a, "read"), "ERROR:TIMEOUT"), "BEGIN after a timeout answered %s", last_word);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK of a timed-out transaction answered %s", last_word);
    EXPECT(has(a, "lost") == 0, "a timed-out writer's write survived");
    EXPECT(!strcmp(begin(a, "read"), "DONE") && !strcmp(call(a, GSQL_M_COMMIT, NULL), "DONE"),
           "after ROLLBACK the connection could not begin again");
    /* the control: a writer that keeps talking is not idle */
    EXPECT(!strcmp(begin(a, "write"), "DONE"), "BEGIN WRITE answered %s", last_word);
    for (int i = 0; i < 6; i++) {
        sleep_ms(100);
        call(a, GSQL_M_PING, NULL);
    }
    EXPECT(!strcmp(put(a, "kept", "x"), "DONE") && !strcmp(call(a, GSQL_M_COMMIT, NULL), "DONE"),
           "a writer active every 100 ms was timed out: %s", last_word);
    EXPECT(has(b, "kept") == 1, "the active writer's commit is missing");
    /* an idle BEGIN READ */
    begin(b, "read");
    sleep_ms(600);
    EXPECT(!strcmp(q(b, "count", 0, NULL), "ERROR:TIMEOUT"), "an idle BEGIN READ's next statement answered %s", last_word);
    call(b, GSQL_M_ROLLBACK, NULL);
    /* an idle cursor, which says why it is gone */
    GsqlBuf qb = {0};
    b_query(&qb, "scan", 0, NULL, 5);
    uint64_t cur = 0;
    EXPECT(!strcmp(call(b, GSQL_M_QUERY, &qb), "ROWS") && field_u64(&last, "cursor", &cur), "a scan had no cursor");
    sleep_ms(600);
    GsqlBuf fb = {0};
    b_fetch(&fb, cur, 5);
    EXPECT(!strcmp(call(b, GSQL_M_FETCH, &fb), "ERROR:TIMEOUT") && strstr(last_message, "idle"),
           "a FETCH on an idle cursor answered %s: %s", last_word, last_message);
    /* and a cursor fetched often enough lives */
    call(b, GSQL_M_QUERY, &qb);
    field_u64(&last, "cursor", &cur);
    int ok_all = 1, more = 1;
    for (int i = 0; i < 4 && more; i++) {
        sleep_ms(150);
        b_fetch(&fb, cur, 5);
        if (strcmp(call(b, GSQL_M_FETCH, &fb), "ROWS")) {
            ok_all = 0;
        }
        field_bool(&last, "more", &more);
    }
    EXPECT(ok_all, "a cursor fetched every 150 ms was timed out: %s", last_word);
    gsql_buf_free(&qb);
    gsql_buf_free(&fb);
    gsql_buf_free(&mb);
    gsql_client_close(b);
    gsql_client_close(a);
    unsetenv("GSQL_TEST_SNAPSHOT_MS");
    unsetenv("GSQL_TEST_WRITER_MS");
    return finish();
}

/* ==== stall ============================================================== */

static int stall_main(const char *dir) {
    char db[600];
    snprintf(db, sizeof db, "%s/stall", dir);
    setenv("GSQL_TEST_OUTPUT_LIMIT", "65536", 1);
    GsqlClient *a = open_db(db, 1);
    unsetenv("GSQL_TEST_OUTPUT_LIMIT");
    if (!a) {
        return finish();
    }
    /* half a frame from one client: the others are still served */
    GsqlReader rd = {0};
    GsqlFrame f;
    int fd = raw_connect(db);
    raw_hello(fd, &rd, GSQL_PROTO_MAJOR, GSQL_PROTO_MINOR, &f);
    GsqlBuf one = {0};
    gsql_frame_put(&one, GSQL_M_PING, 77, NULL, 0);
    raw_bytes(fd, one.bytes, 6);
    double t0 = now_us();
    int served = 0;
    for (int i = 0; i < 200; i++) {
        if (!strcmp(call(a, GSQL_M_PING, NULL), "PONG")) {
            served++;
        }
    }
    EXPECT(served == 200 && now_us() - t0 < 5e6, "with half a frame outstanding, %d of 200 pings were served in %.0f ms",
           served, (now_us() - t0) / 1e3);
    raw_bytes(fd, one.bytes + 6, one.length - 6);
    EXPECT(raw_recv(fd, &rd, &f, 5000) == 1 && f.type == GSQL_M_PONG && f.id == 77,
           "the frame completed later was not answered");
    gsql_buf_free(&one);

    /* a client that never reads: the owner stops reading it (bounded), and
     * serves the rest meanwhile */
    sk_nonblock(fd, 1);
    GsqlBuf burst = {0};
    for (int i = 0; i < 2000; i++) {
        gsql_frame_put(&burst, GSQL_M_PING, (uint32_t)(1000 + i), NULL, 0);
    }
    long sent = 0, rounds = 0;
    int blocked = 0;
    while (rounds < 20000 && !blocked) {
        size_t at = 0;
        while (at < burst.length) {
            ssize_t w = sk_send(fd, burst.bytes + at, burst.length - at);
            if (w < 0) {
                blocked = errno == EAGAIN || errno == EWOULDBLOCK;
                break;
            }
            at += (size_t)w;
        }
        sent += (long)at;
        rounds++;
        if (!blocked) {
            /* keep the owner's attention elsewhere too */
            call(a, GSQL_M_PING, NULL);
        }
    }
    EXPECT(blocked, "a client that never read its replies could send %ld bytes: the owner never stopped reading it", sent);
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "PONG"), "while one client's backlog was full the others were not served");
    /* drain: every reply arrives, in order, none lost */
    sk_nonblock(fd, 0);
    long frames_sent = sent / 9, got = 0;
    int in_order = 1;
    int r;
    /* the bytes sent may end mid-frame; finish that one */
    if (sent % 9) {
        GsqlBuf tail = {0};
        gsql_frame_put(&tail, GSQL_M_PING, 1, NULL, 0);
        raw_bytes(fd, tail.bytes + sent % 9, 9 - (size_t)(sent % 9));
        frames_sent++;
        gsql_buf_free(&tail);
    }
    /* ids run 1000..2999 in every burst, so each reply's id is the next */
    while (got < frames_sent && (r = raw_recv(fd, &rd, &f, 5000)) == 1) {
        uint32_t want = (uint32_t)(1000 + got % 2000);
        if (f.type != GSQL_M_PONG || (got + 1 < frames_sent && f.id != want)) {
            in_order = 0;
        }
        got++;
    }
    EXPECT(got == frames_sent && in_order, "of %ld pipelined pings %ld were answered", frames_sent, got);
    gsql_buf_free(&burst);
    sk_close(fd);
    gsql_reader_free(&rd);
    gsql_client_close(a);
    return finish();
}

/* ==== race =============================================================== */

static int race_round(const char *dir, int round, int n) {
    if (n < 1 || n > 200) {
        fprintf(stderr, "race: between 1 and 200 clients\n");
        return 2;
    }
    char db[600];
    snprintf(db, sizeof db, "%s/race%d", dir, round);
    /* a pipe to start everyone and ANOTHER to release them: on one pipe a
     * fast child took a slow one's start byte as its release, exited, and
     * left the slow one waiting for ever (it hung 3 runs in 30) */
    int go[2], rep[2], hold[2];
    if (tp_pipe(go) || tp_pipe(rep) || tp_pipe(hold)) {
        return 1;
    }
    pid_t *kids = calloc((size_t)n, sizeof *kids);
    const char *args[] = { db };
    int keep[] = { go[0], rep[1], hold[0] }, drop[] = { go[1], rep[0], hold[1] };
    for (int i = 0; i < n; i++) {
        kids[i] = tp_child("race", args, 1, keep, 3, drop, 3);
    }
    close(go[0]);
    close(rep[1]);
    close(hold[0]);
    char start[256];
    memset(start, 'g', sizeof start);
    /* everyone at once: one byte each */
    if (write(go[1], start, (size_t)n) != (ssize_t)n) {
        return 1;
    }
    long owner = -1;
    int same = 1, starters = 0, pinged = 0, reported = 0;
    for (int i = 0; i < n; i++) {
        long line[3];
        if (read(rep[0], line, sizeof line) != (ssize_t)sizeof line) {
            break;
        }
        reported++;
        if (owner < 0) {
            owner = line[0];
        }
        if (line[0] != owner || line[0] <= 0) {
            same = 0;
        }
        starters += line[1] > 0;
        pinged += (int)line[2];
    }
    EXPECT(reported == n && same, "%d clients racing reported %d answers, %s", n, reported,
           same ? "all one owner" : "MORE THAN ONE OWNER");
    EXPECT(starters == 1, "%d clients racing: %d of them hold a running owner they started (one should)", n, starters);
    EXPECT(pinged == n, "%d of %d racing clients were served", pinged, n);
    close(go[1]);
    close(hold[1]);   /* EOF: the children close and exit */
    for (int i = 0; i < n; i++) {
        tp_wait(kids[i]);
    }
    free(kids);
    return 0;
}

/* Several rounds, each a fresh database: whether two creators collide is a
 * matter of timing, and with the EEXIST fix in gs_db_dir reverted one round
 * of 24 clients fails about one time in three (10 of 30, measured), so one
 * round would pass on the defect two times in three. */
static int race_main(const char *dir, int n, int rounds) {
    for (int r = 0; r < rounds; r++) {
        race_round(dir, r, n);
    }
    return finish();
}

/* ==== paths ============================================================== */

static int exists(const char *p) {
#ifdef _WIN32
    /* the name itself, as lstat: a socket is a reparse point stat may not open */
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return lstat(p, &st) == 0;
#endif
}

static int paths_main(const char *dir) {
    char real[600], lnk[600], sock[4200];
    snprintf(real, sizeof real, "%s/real", dir);
    snprintf(lnk, sizeof lnk, "%s/link", dir);
    GsqlError err;
    uint64_t d, i;

    /* no database and no permission to create one */
    {
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = OWNER_ARGV;
        GsqlClient *x = NULL;
        int rc = gsql_client_open(real, &o, &x, &err);
        EXPECT(rc == GSQL_NOT_FOUND && strstr(err.message, real), "opening an absent database answered %s: %s",
               gsql_error_name(rc), err.message);
    }
    GsqlClient *a = open_db(real, 1);
    if (!a) {
        return finish();
    }
#ifdef _WIN32
    /* a directory symlink needs Developer Mode or the privilege to make one;
     * without either, nothing about symlinks is measured, and that is said */
    int linked = CreateSymbolicLinkA(lnk, real, SYMBOLIC_LINK_FLAG_DIRECTORY | 0x2 /* unprivileged */) != 0;
    if (!linked) {
        printf("NOTE no directory symlink could be made (error %lu): a symlink reaching the same owner was NOT "
               "measured\n", GetLastError());
    }
#else
    int linked = symlink(real, lnk) == 0;
    if (!linked) {
        mismatch("symlink: %s", strerror(errno));
    }
#endif
    if (linked) {
        GsqlClient *b = open_db(lnk, 0);
        EXPECT(b && gsql_client_owner_pid(b) == gsql_client_owner_pid(a) && gsql_client_started(b) == 0,
               "a symlink to the database reached another owner");
        gsql_client_close(b);
    }

    /* a stale socket, left by an owner killed outright, is replaced */
    gsql_socket_path(real, sock, sizeof sock, &d, &i, &err);
    pid_t first = gsql_client_owner_pid(a);
    tp_kill(first);
    gone_within(first, 10000);
    EXPECT(exists(sock), "a killed owner left no socket file, so this tier measures nothing");
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "client:LOST"), "after its owner was killed the client answered %s",
           last_word);
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "PONG"), "over a stale socket the client did not reach a new owner: %s %s",
           last_word, last_message);
    EXPECT(gsql_client_owner_pid(a) != first && gsql_client_started(a) == gsql_client_owner_pid(a),
           "the new owner is not one this client started");
    gsql_client_close(a);

    /* a socket leading to ANOTHER database's owner is refused: the WELCOME
     * names the database it holds, and the client compares */
    {
        char other[700], osock[4200];
        snprintf(other, sizeof other, "%s/other", dir);
        GsqlClient *x = open_db(real, 0);
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = OWNER_ARGV;
        o.create = 1;
        GsqlClient *y = NULL;
        gsql_client_open(other, &o, &y, &err);
        pid_t yowner = y ? gsql_client_owner_pid(y) : 0;
        gsql_client_close(y);
        if (yowner > 0) {
#if TP_HAVE_SIGTERM
            kill(yowner, SIGTERM);
#endif
            gone_within(yowner, 10000);   /* on Windows, its linger */
        }
        /* `other` has no owner now; its socket's name is made to lead to
         * `real`'s owner */
        gsql_socket_path(other, osock, sizeof osock, &d, &i, &err);
        gsql_socket_path(real, sock, sizeof sock, &d, &i, &err);
#ifdef _WIN32
        int misled = x && CreateHardLinkA(osock, sock, NULL);
        if (x && !misled) {
            printf("NOTE the socket file could not be hard-linked (error %lu): a socket leading to another "
                   "database's owner was NOT measured\n", GetLastError());
        }
#else
        int misled = 1;
        if (x && link(sock, osock) != 0) {
            mismatch("link: %s", strerror(errno));
        }
#endif
        if (misled) {
            o.create = 0;
            o.owner_argv = NULL;   /* never start one: only the misdirected socket answers */
            int rc = gsql_client_open(other, &o, &y, &err);
            EXPECT(rc == GSQL_PROTOCOL && strstr(err.message, "different database"),
                   "a socket leading to another database's owner answered %s: %s", gsql_error_name(rc), err.message);
            gsql_client_close(y);
        }
        unlink(osock);
        gsql_client_close(x);
    }

    /* THE SOCKET IS IN THE DATABASE DIRECTORY (§3): whoever reaches the
     * database reaches its owner, whatever /tmp or XDG_RUNTIME_DIR it has */
    {
        GsqlClient *x = open_db(real, 0);
        struct stat st;
        char fb[600];
        GsqlError ignored;
        EXPECT(gsql_socket_path(real, sock, sizeof sock, &d, &i, &err) == GSQL_OK, "socket path: %s", err.message);
        snprintf(fb, sizeof fb, "%s", "");
        gsql_socket_fallback(real, 1, fb, sizeof fb, &ignored);
#ifdef _WIN32
        (void)st;   /* no mode: the directory's ACL is the guard (gsql_socket_path) */
        EXPECT(x && exists(sock), "the database's socket %s is not inside it", sock);
#else
        EXPECT(x && lstat(sock, &st) == 0 && S_ISSOCK(st.st_mode) && (st.st_mode & 0777) == 0600,
               "the database's socket %s is not a socket at 0600 inside it", sock);
#endif
        EXPECT(fb[0] && !exists(fb), "a socket was also made in the runtime directory (%s)", fb);
        gsql_client_close(x);
    }
    int rc;
#ifdef _WIN32
    printf("NOTE Windows: a database directory others can write in (an ACL, not a mode) was NOT measured, nor the "
           "runtime directory's checks\n");
#else
    /* a directory others can write in could hold anybody's socket */
    chmod(real, 0770);
    rc = gsql_socket_path(real, sock, sizeof sock, &d, &i, &err);
    EXPECT(rc == GSQL_MISUSE && strstr(err.message, "written by other users") && strstr(err.message, "chmod 700"),
           "a database directory at 0770 answered %s: %s", gsql_error_name(rc), err.message);
    {
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = OWNER_ARGV;
        GsqlClient *x = NULL;
        rc = gsql_client_open(real, &o, &x, &err);
        EXPECT(rc == GSQL_MISUSE && strstr(err.message, "written by other users"),
               "a client of a database directory at 0770 answered %s: %s", gsql_error_name(rc), err.message);
        gsql_client_close(x);
    }
    chmod(real, 0750);
    EXPECT(gsql_socket_path(real, sock, sizeof sock, &d, &i, &err) == GSQL_OK,
           "a database directory others may only read (0750) was refused: %s", err.message);
    chmod(real, 0700);
#endif

    /* a path no socket address can hold (108 bytes) is reached through a
     * handle on its directory */
    {
        char deep[900];
        snprintf(deep, sizeof deep, "%s/%0100d/%0100d", dir, 0, 1);
        char parent[900];
        snprintf(parent, sizeof parent, "%s/%0100d", dir, 0);
        mkdir(parent, 0700);
        GsqlClient *x = open_db(deep, 1);
        GsqlClient *y = x ? open_db(deep, 0) : NULL;
        EXPECT(strlen(deep) + 8 > 108, "the deep path is %zu bytes, short enough to measure nothing", strlen(deep));
        EXPECT(y && gsql_client_owner_pid(y) == gsql_client_owner_pid(x) && gsql_client_started(y) == 0,
               "a second client of a %zu-byte database path did not reach the first's owner", strlen(deep));
        EXPECT(y && !strcmp(call(y, GSQL_M_PING, NULL), "PONG"), "over a long path: %s %s", last_word, last_message);
        gsql_client_close(y);
        gsql_client_close(x);
    }

    /* A FILESYSTEM WITH NO SOCKETS (an SMB share without unix extensions):
     * the owner binds in the runtime directory and every client looks there
     * second. The runtime directory's checks apply then. */
    {
        char fdb[700], fb[600];
        snprintf(fdb, sizeof fdb, "%s/nosockets", dir);
        setenv("GSQL_TEST_NO_DIR_SOCKET", "1", 1);
        GsqlClient *x = open_db(fdb, 1);
        GsqlClient *y = x ? open_db(fdb, 0) : NULL;
        GsqlError ignored;
        gsql_socket_path(fdb, sock, sizeof sock, &d, &i, &ignored);
        EXPECT(gsql_socket_fallback(fdb, 0, fb, sizeof fb, &err) == GSQL_OK, "fallback path: %s", err.message);
        EXPECT(x && !exists(sock) && exists(fb), "an owner refused a socket in the database did not bind %s instead", fb);
        EXPECT(y && gsql_client_owner_pid(y) == gsql_client_owner_pid(x) && gsql_client_started(y) == 0,
               "a second client did not find an owner in the runtime directory");
        gsql_client_close(y);
        gsql_client_close(x);
        unsetenv("GSQL_TEST_NO_DIR_SOCKET");
    }

#ifndef _WIN32
    /* the runtime directory is checked, not trusted */
    /* beside the runtime directory in use, since that one is short enough for
     * a socket and the test directory need not be */
    const char *saved = getenv("XDG_RUNTIME_DIR");
    char keep[600];
    snprintf(keep, sizeof keep, "%s", saved ? saved : "/tmp");
    char rt[700], rtg[800];
    snprintf(rt, sizeof rt, "%s/r2", keep);
    snprintf(rtg, sizeof rtg, "%s/gbasic", rt);
    mkdir(rt, 0700);
    mkdir(rtg, 0755);
    chmod(rtg, 0755);
    setenv("XDG_RUNTIME_DIR", rt, 1);
    rc = gsql_socket_fallback(real, 0, sock, sizeof sock, &err);
    EXPECT(rc == GSQL_MISUSE && strstr(err.message, "open to other users") && strstr(err.message, rtg),
           "a runtime directory at 0755 answered %s: %s", gsql_error_name(rc), err.message);
    chmod(rtg, 0700);
    EXPECT(gsql_socket_fallback(real, 0, sock, sizeof sock, &err) == GSQL_OK,
           "the same runtime directory at 0700 was refused: %s", err.message);
    rmdir(rtg);
    char elsewhere[800];
    snprintf(elsewhere, sizeof elsewhere, "%s/elsewhere", keep);
    mkdir(elsewhere, 0700);
    if (symlink(elsewhere, rtg) != 0) {
        mismatch("symlink: %s", strerror(errno));
    }
    rc = gsql_socket_fallback(real, 0, sock, sizeof sock, &err);
    EXPECT(rc == GSQL_MISUSE && strstr(err.message, "symlink"), "a runtime directory that is a symlink answered %s: %s",
           gsql_error_name(rc), err.message);
    {
        /* refused only where it is used: a database that holds its socket
           does not care, and an owner driven to the runtime directory says
           why it could not serve */
        GsqlClient *x = open_db(real, 0);
        EXPECT(x != NULL, "a bad runtime directory stopped a database that holds its own socket");
        gsql_client_close(x);
        char fdb[700];
        snprintf(fdb, sizeof fdb, "%s/nosockets2", dir);
        setenv("GSQL_TEST_NO_DIR_SOCKET", "1", 1);
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = OWNER_ARGV;
        o.create = 1;
        rc = gsql_client_open(fdb, &o, &x, &err);
        EXPECT(rc != GSQL_OK && strstr(err.message, "symlink"),
               "an owner that had to use a symlinked runtime directory answered %s: %s", gsql_error_name(rc),
               err.message);
        gsql_client_close(rc == GSQL_OK ? x : NULL);
        unsetenv("GSQL_TEST_NO_DIR_SOCKET");
    }
    setenv("XDG_RUNTIME_DIR", keep, 1);
#endif

    /* an owner that cannot start says why, through the client */
    {
        static const char *const nothing[] = { "/nonexistent/gsql-owner", NULL };
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = nothing;
        o.create = 1;
        char other[700];
        snprintf(other, sizeof other, "%s/never", dir);
        GsqlClient *x = NULL;
        rc = gsql_client_open(other, &o, &x, &err);
#ifdef _WIN32
        const char *cannot = "could not be run";   /* CreateProcess refuses it */
#else
        const char *cannot = "127";                /* the exec failed in the child */
#endif
        EXPECT(rc == GSQL_NO_OWNER && strstr(err.message, cannot), "an owner program that cannot run answered %s: %s",
               gsql_error_name(rc), err.message);
        /* a directory that is not a database: the owner's open is refused,
         * and the client hears the engine's word for it */
        char foreign[700], file[800];
        snprintf(foreign, sizeof foreign, "%s/foreign", dir);
        mkdir(foreign, 0700);
        snprintf(file, sizeof file, "%s/notes.txt", foreign);
        FILE *fp = fopen(file, "w");
        if (fp) {
            fputs("not a database\n", fp);
            fclose(fp);
        }
        o.owner_argv = OWNER_ARGV;
        o.create = 0;
        rc = gsql_client_open(foreign, &o, &x, &err);
        EXPECT(rc == GSQL_NO_OWNER && strstr(err.message, "FORMAT"), "a directory that is not a database answered %s: %s",
               gsql_error_name(rc), err.message);
    }
    return finish();
}

/* ==== handoff ============================================================ */

static int handoff_main(const char *dir) {
    char db[600];
    snprintf(db, sizeof db, "%s/hand", dir);
    GsqlClient *a = open_db(db, 1);
    GsqlClient *b = a ? open_db(db, 0) : NULL;
    if (!a || !b) {
        return finish();
    }
    EXPECT(!strcmp(put(a, "kept", "1"), "DONE"), "put answered %s", last_word);
    EXPECT(!strcmp(begin(a, "write"), "DONE") && !strcmp(put(a, "inflight", "2"), "DONE"), "the open transaction: %s",
           last_word);
    pid_t first = gsql_client_owner_pid(a);
    tp_kill(first);
    gone_within(first, 10000);
    double t0 = now_us();
    EXPECT(!strcmp(put(a, "next", "3"), "client:LOST") && strstr(last_message, "rolled back") &&
           strstr(last_message, "nothing was retried"),
           "the request after the owner died answered %s: %s", last_word, last_message);
    EXPECT(has(a, "kept") == 1, "a committed row did not survive the owner's death");
    double handoff = (now_us() - t0) / 1e3;
    EXPECT(gsql_client_owner_pid(a) != first, "the client did not reach a new owner");
    EXPECT(has(a, "inflight") == 0, "the dead owner's open transaction survived");
    EXPECT(has(a, "next") == 0, "the failed request was retried silently");
    /* the other client sees the loss too, and then the same new owner */
    EXPECT(!strcmp(call(b, GSQL_M_PING, NULL), "client:LOST"), "the second client answered %s after the owner died",
           last_word);
    EXPECT(!strcmp(call(b, GSQL_M_PING, NULL), "PONG") && gsql_client_owner_pid(b) == gsql_client_owner_pid(a),
           "the second client reached owner %ld, the first %ld", (long)gsql_client_owner_pid(b),
           (long)gsql_client_owner_pid(a));
    printf("handoff_ms %.2f\n", handoff);

    /* the owner dying MID-REQUEST: the request is reported lost, its write is
     * not there, and it was not repeated -- the control beside it is that the
     * same statement, run again on purpose, succeeds, so a client that had
     * repeated it would have had an answer to give */
    {
        char mark[700];
        snprintf(mark, sizeof mark, "%s.crashed", db);
        const char *p[] = { mark };
        EXPECT(!strcmp(q(a, "crash_once", 1, p), "client:LOST") && strstr(last_message, "nothing was retried"),
               "a request the owner died in the middle of answered %s: %s", last_word, last_message);
        EXPECT(has(a, "crashed") == 0, "the write of a request the owner died during survived, or the request was repeated");
        EXPECT(!strcmp(q(a, "crash_once", 1, p), "DONE"), "the same statement run again on purpose answered %s", last_word);
        EXPECT(has(a, "crashed") == 1, "the statement run again on purpose did not write");
    }

    /* SIGTERM is the planned handoff: the next open replays nothing, where
     * a kill -9 leaves the log to replay */
    for (int i = 0; i < 50; i++) {
        char k[16];
        snprintf(k, sizeof k, "p%02d", i);
        put(a, k, "v");
    }
    pid_t second = gsql_client_owner_pid(a);
    gsql_client_close(b);
    gsql_client_close(a);
#if TP_HAVE_SIGTERM
    kill(second, SIGTERM);
    EXPECT(gone_within(second, 10000), "the owner did not stop on SIGTERM");
#else
    /* no SIGTERM reaches a detached owner: its planned stop is its linger,
     * which must replay nothing just the same */
    printf("NOTE Windows: the planned stop checked is the owner's linger, not SIGTERM\n");
    EXPECT(gone_within(second, 10000), "the owner did not stop after its linger");
#endif
    char sock[200];
    uint64_t d, i;
    GsqlError err;
    gsql_socket_path(db, sock, sizeof sock, &d, &i, &err);
    EXPECT(!exists(sock), "the owner left its socket after a clean stop");
    GsOptions o;
    memset(&o, 0, sizeof o);
    GsStore *st;
    GsStats stats;
    if (E->open(db, &o, &st) == GS_OK) {
        E->stats(st, &stats);
        EXPECT(stats.replayed == 0, "after SIGTERM the next open replayed %llu records", (unsigned long long)stats.replayed);
        GsTxn *w;
        E->begin_write(st, &w);
        for (int k = 0; k < 50; k++) {
            char key[16];
            snprintf(key, sizeof key, "q%02d", k);
            GsBytes kb = { (const unsigned char *)key, strlen(key) }, vb = { (const unsigned char *)"v", 1 };
            E->put(w, tree(), kb, vb, 0);
        }
        E->commit(w, 1, NULL);
        E->close(st);
    } else {
        mismatch("the database could not be opened directly after the owner stopped");
    }
    /* the control: an owner killed outright leaves its commits to replay */
    a = open_db(db, 0);
    if (a) {
        put(a, "x1", "v");
        put(a, "x2", "v");
        pid_t third = gsql_client_owner_pid(a);
        tp_kill(third);
        gone_within(third, 10000);
        gsql_client_close(a);
        if (E->open(db, &o, &st) == GS_OK) {
            E->stats(st, &stats);
            EXPECT(stats.replayed > 0, "after kill -9 the next open replayed nothing, so the SIGTERM check measures nothing");
            E->close(st);
        }
    }
    return finish();
}

/* ==== lifetime =========================================================== */
/* An owner lives while it has connections and for its linger after the last
 * one closes, and it is nobody's child, so the program that started it may
 * go without taking anybody else's connection with it
 * (gsql_owner_lifetime_design.md). The linger here is 600 ms. */

#define LINGER_MS 600

/* A child process that opens db (creating it), reports its owner's pid on
 * the pipe, and waits to be killed. */
static pid_t starter(const char *db, long *owner_out) {
    int p[2];
    if (tp_pipe(p)) {
        return -1;
    }
    const char *args[] = { db };
    int keep[] = { p[1] }, drop[] = { p[0] };
    pid_t kid = tp_child("starter", args, 1, keep, 1, drop, 1);
    close(p[1]);
    *owner_out = -1;
    if (read(p[0], owner_out, sizeof *owner_out) != (ssize_t)sizeof *owner_out) {
        *owner_out = -1;
    }
    close(p[0]);
    return kid;
}

static int lifetime_main(const char *dir) {
    char db[600], sock[200];
    uint64_t d, i;
    GsqlError err;
    char lms[16];
    snprintf(lms, sizeof lms, "%d", LINGER_MS);
    setenv("GSQL_TEST_LINGER_MS", lms, 1);

    /* the starter killed outright: the owner is untouched, and stops on its
       own once its linger has passed, the planned way */
    snprintf(db, sizeof db, "%s/life", dir);
    long owner;
    pid_t kid = starter(db, &owner);
    if (owner <= 0) {
        mismatch("the client never reported its owner");
        return finish();
    }
    gsql_socket_path(db, sock, sizeof sock, &d, &i, &err);
    EXPECT(tp_alive((pid_t)owner) && exists(sock), "the owner is not running while its client is");
    double t0 = now_us();
    tp_kill(kid);
    tp_wait(kid);
    sleep_ms(LINGER_MS / 3);
    EXPECT(tp_alive((pid_t)owner) && exists(sock),
           "the owner went with the program that started it: it is still that program's child");
    EXPECT(gone_within((pid_t)owner, 5000), "the owner (pid %ld) was still there 5 s after its last connection went",
           owner);
    double took = (now_us() - t0) / 1e3;
    EXPECT(took >= LINGER_MS * 0.9, "the owner was gone %.0f ms after its last connection, before its %d ms linger",
           took, LINGER_MS);
    EXPECT(!exists(sock), "the owner stopped after its linger but left its socket: not the planned handoff");
    {
        GsOptions o;
        memset(&o, 0, sizeof o);
        GsStore *st;
        GsStats stats;
        if (E->open(db, &o, &st) == GS_OK) {
            E->stats(st, &stats);
            EXPECT(stats.replayed == 0, "after the linger the next open replayed %llu records",
                   (unsigned long long)stats.replayed);
            E->close(st);
        } else {
            mismatch("the database could not be opened after its owner's linger");
        }
    }

    /* THE DEFECT: another program connected when the starter goes keeps
       its owner and its connection, past any linger */
    snprintf(db, sizeof db, "%s/shared", dir);
    kid = starter(db, &owner);
    GsqlClient *b = owner > 0 ? open_db(db, 0) : NULL;
    if (!b) {
        mismatch("the second client could not open the shared database");
        return finish();
    }
    EXPECT(gsql_client_owner_pid(b) == owner && gsql_client_started(b) == 0, "the second client reached another owner");
    tp_kill(kid);
    tp_wait(kid);
    sleep_ms(LINGER_MS * 2);
    EXPECT(!strcmp(call(b, GSQL_M_PING, NULL), "PONG") && gsql_client_owner_pid(b) == owner,
           "the starter's death cost another program its connection: %s %s", last_word, last_message);
    EXPECT(!strcmp(put(b, "after", "1"), "DONE"), "a write after the starter went answered %s", last_word);
    gsql_client_close(b);
    EXPECT(gone_within((pid_t)owner, 5000), "the shared owner did not stop after its last connection closed");

    /* reconnecting within the linger reaches the SAME owner */
    snprintf(db, sizeof db, "%s/again", dir);
    GsqlClient *c = open_db(db, 1);
    long first = c ? (long)gsql_client_owner_pid(c) : -1;
    gsql_client_close(c);
    sleep_ms(LINGER_MS / 3);
    c = open_db(db, 0);
    EXPECT(c && gsql_client_owner_pid(c) == first && gsql_client_started(c) == 0,
           "reconnecting within the linger started another owner");
    gsql_client_close(c);
    gone_within((pid_t)first, 5000);

    /* an owner started and never connected to stops on its own */
    snprintf(db, sizeof db, "%s/never", dir);
    {
        int p[2];
        if (tp_pipe(p)) {
            return 1;
        }
        const char *oargs[] = { db, "create" };
        int okeep[] = { p[1] }, odrop[] = { p[0] };
        pid_t op = tp_child("owner", oargs, 2, okeep, 1, odrop, 1);
        close(p[1]);
        char line[64] = {0};
        ssize_t got = read(p[0], line, sizeof line - 1);
        close(p[0]);
        EXPECT(got > 0 && !strncmp(line, "ready ", 6), "a lone owner said %s", got > 0 ? line : "nothing");
        int status = -1;
        int done = op > 0 && tp_exited(op, 5000, &status);
        EXPECT(done && status == 0,
               "an owner nobody connected to did not stop cleanly on its own (status %d)", status);
    }

    /* leaving and arriving at once: with no linger every close stops the
       owner, so each open meets one that is leaving or gone. Every open must
       succeed, and none may sit out the client's wait (10 s) for a socket a
       leaving owner will never bind (§3) */
    setenv("GSQL_TEST_LINGER_MS", "4294967295", 1);
    snprintf(db, sizeof db, "%s/churn", dir);
    double worst = 0;
    int opened = 0, owners = 0;
    long last_owner = -1;
    for (int k = 0; k < 40; k++) {
        double s0 = now_us();
        GsqlClient *x = open_db(db, 1);
        double ms = (now_us() - s0) / 1e3;
        worst = ms > worst ? ms : worst;
        if (x && !strcmp(call(x, GSQL_M_PING, NULL), "PONG")) {
            opened++;
            owners += gsql_client_owner_pid(x) != last_owner;
            last_owner = gsql_client_owner_pid(x);
        }
        gsql_client_close(x);
    }
    EXPECT(opened == 40, "%d of 40 opens against owners leaving at once succeeded", opened);
    EXPECT(worst < 2000, "an open against a leaving owner took %.0f ms: it waited for a socket that would never come",
           worst);
    /* how many owners turn over is a race against each owner noticing its
       last connection went: measured 13 to 40 on the build that introduced
       this check, and 5 once under the suite's load, so a floor of 20 was
       flaky from the start. This only says owners did come and go; the
       window itself is held open deterministically below. On a machine
       GATE_TIME_SCALE calls slow, with a suite running beside it, it was 2
       (Orange Pi RV, 2026-11-11): one owner left and another came, which is
       still the claim, so there the floor is the least that shows it. */
    int floor = time_scale() > 1 ? 2 : 3;
    EXPECT(owners >= floor, "only %d owners served 40 opens with no linger, so leaving was not exercised", owners);
    gone_within((pid_t)last_owner, 5000);
    snprintf(lms, sizeof lms, "%d", LINGER_MS);
    setenv("GSQL_TEST_LINGER_MS", lms, 1);

    /* the window the churn above rarely lands in, held open on purpose: the
       lock is held and no socket answers, which is an owner leaving after its
       linger. The owner a client starts must wait for the lock and take over,
       not say `busy` for a socket nobody will bind (the client would then
       wait its whole 10 s for it) */
    snprintf(db, sizeof db, "%s/leaving", dir);
    {
        GsqlClient *x = open_db(db, 1);
        long xo = x ? (long)gsql_client_owner_pid(x) : -1;
        gsql_client_close(x);
        gone_within((pid_t)xo, 5000);
        /* the opener is forked BEFORE the lock is taken: a child inheriting
           the lock's descriptor would hold it after this process let go */
        int p2[2], go[2];
        if (tp_pipe(p2) || tp_pipe(go)) {
            return 1;
        }
        const char *args[] = { db };
        int keep[] = { go[0], p2[1] }, drop[] = { p2[0], go[1] };
        pid_t opener = tp_child("opener", args, 1, keep, 2, drop, 2);
        close(p2[1]);
        close(go[0]);
        GsOptions o;
        memset(&o, 0, sizeof o);
        GsStore *st = NULL;
        if (E->open(db, &o, &st) != GS_OK) {
            mismatch("the leaving tier could not hold the database's lock");
            close(go[1]);
        } else {
            double s0 = now_us();
            if (write(go[1], "g", 1) != 1) {
                return 1;
            }
            close(go[1]);
            sleep_ms(300);
            E->close(st);   /* the leaving owner lets go */
            char ok = 0;
            ssize_t got = read(p2[0], &ok, 1);
            double ms = (now_us() - s0) / 1e3;
            EXPECT(got == 1 && ok, "an open while the lock was held by an owner leaving did not succeed");
            EXPECT(ms < 2000, "an open while an owner was leaving took %.0f ms: its owner said busy for a socket "
                   "nobody would bind", ms);
            EXPECT(ms > 250, "the open finished in %.0f ms, before the lock was let go, so it never met it", ms);
        }
        close(p2[0]);
        tp_wait(opener);
    }

    /* an owner STUCK in a statement cannot notice its connection going, so
       it lingers in the statement; SIGTERM still ends it, with a deadline
       (1 s here), since a clean stop it cannot reach would hold the database
       for ever */
    snprintf(db, sizeof db, "%s/stuck", dir);
    int p[2];
    if (tp_pipe(p)) {
        return 1;
    }
    setenv("GSQL_TEST_STOP_GRACE_S", "1", 1);
    {
        const char *args[] = { db };
        int keep[] = { p[1] }, drop[] = { p[0] };
        kid = tp_child("stuck", args, 1, keep, 1, drop, 1);
    }
    unsetenv("GSQL_TEST_STOP_GRACE_S");
    close(p[1]);
    owner = -1;
    if (read(p[0], &owner, sizeof owner) != (ssize_t)sizeof owner || owner <= 0) {
        mismatch("the stuck tier's client never reported its owner");
        return finish();
    }
    sleep_ms(300);   /* the owner is inside the statement now */
    tp_kill(kid);
    tp_wait(kid);
    sleep_ms(LINGER_MS * 2);
    EXPECT(tp_alive((pid_t)owner), "the stuck owner was gone before anything stopped it, so this check measures "
           "nothing");
#if !TP_HAVE_SIGTERM
    /* WINDOWS HAS NO STOP FOR IT: no signal reaches a detached owner, and one
     * spinning in a statement never reaches its linger. It is ended outright
     * here, which the engine survives as a crash; that it lingers on is the
     * premise checked above, and the gap is said rather than passed */
    printf("NOTE Windows: an owner stuck in a statement has no planned stop (no SIGTERM); only TerminateProcess "
           "ends it, so the stop's deadline was NOT measured\n");
    tp_kill((pid_t)owner);
    gone_within((pid_t)owner, 10000);
#else
    t0 = now_us();
    kill((pid_t)owner, SIGTERM);
    int gone = gone_within((pid_t)owner, 10000);
    took = (now_us() - t0) / 1e3;
    EXPECT(gone, "an owner stuck in a statement outlived its SIGTERM by %.0f ms: the stop has no deadline", took);
    EXPECT(took > 700, "the stuck owner was gone %.0f ms after SIGTERM, before its 1 s grace: something other than the "
           "deadline ended it, so this check measured nothing", took);
    if (!gone) {
        /* the check has failed; the owner must not go on spinning after it
           (measured 2026-11-02: one left by a failed run on Nov 1 had spun at
           100% CPU for 35 hours, under every timing tier since) */
        tp_kill((pid_t)owner);
    }
#endif
    return finish();
}

/* ==== cost =============================================================== */

/* ==== group commit (gsql_group_commit_design.md) ========================== */

/* `n` clients at once, each making `per` one-row commits; answers commits a
 * second across all of them, and how many replies were not DONE. */
static double commit_rate(const char *db, int n, int per, long *refused) {
    int res[2];
    if (tp_pipe(res)) {
        return -1;
    }
    double t0 = now_us();
    pid_t kids[64];
    char nt[16], kt[16], pt[16];
    snprintf(nt, sizeof nt, "%d", n);
    snprintf(pt, sizeof pt, "%d", per);
    int keep[] = { res[1] }, drop[] = { res[0] };
    for (int k = 0; k < n && k < 64; k++) {
        snprintf(kt, sizeof kt, "%d", k);
        const char *args[] = { db, nt, kt, pt };
        kids[k] = tp_child("commit", args, 4, keep, 1, drop, 1);
    }
    close(res[1]);
    *refused = 0;
    for (int k = 0; k < n; k++) {
        long bad = per;
        if (read(res[0], &bad, sizeof bad) != (ssize_t)sizeof bad) {
            bad = per;
        }
        *refused += bad;
    }
    close(res[0]);
    for (int k = 0; k < n && k < 64; k++) {
        tp_wait(kids[k]);
    }
    return n * per / ((now_us() - t0) / 1e6);
}

/* the owner's own count of syncs, read back from the file it writes */
static long syncs_made(const char *path) {
    long n = -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    if (pread(fd, &n, sizeof n, 0) != (ssize_t)sizeof n) {
        n = -1;
    }
    close(fd);
    return n;
}

static int group_main(const char *dir) {
    char db[600];
    long refused;
    /* a NAS's sync: one client is paced by it, and eight share it */
    setenv("GSQL_TEST_SYNC_DELAY_US", "5000", 1);
    char synccount[700];
    snprintf(synccount, sizeof synccount, "%s/syncs", dir);
    setenv("GSQL_TEST_SYNC_COUNT_FILE", synccount, 1);
    snprintf(db, sizeof db, "%s/g", dir);
    GsqlClient *warm = open_db(db, 1);   /* the owner stays up across both runs */
    if (!warm) {
        return finish();
    }
    long s0 = syncs_made(synccount);
    double one = commit_rate(db, 1, 40, &refused);
    long s1 = syncs_made(synccount);
    EXPECT(refused == 0, "%ld of 40 single-client commits were not DONE", refused);
    long before = s1;
    double eight = commit_rate(db, 8, 40, &refused);
    long after = syncs_made(synccount);
    EXPECT(refused == 0, "%ld of 320 commits from eight clients were not DONE", refused);
    printf("group one_client_per_s %.0f eight_clients_per_s %.0f ratio %.2f\n", one, eight, eight / one);
    /* THE ASSERTION IS COUNTED, NOT TIMED (2026-12-19). It was
       `eight > 3.0 * one`, a ratio of two throughputs, measured 6.6 to 8.2
       alone, 7.3 under sixteen busy loops and 4.56 inside a parallel gate --
       and then 2.62 inside gate LANE 2, red with nothing wrong. A RATIO OF TWO
       WHOLE RUNS IS NOT SCALE-FREE HERE: the single client is paced by the
       5 ms sync and hardly moves under load (189 idle, 162 in the lane, -14%)
       while eight clients compete for the CPU and fewer reach each sync in
       time (1153 to 426, -63%), so contention suppresses the NUMERATOR alone
       and the bound became a property of the machine's load.
       COMMITS PER SYNC is what group commit is about, and the owner counts its
       own syncs through the same seam that slows them. 320 commits from eight
       clients, each waiting for its reply, leave up to eight pending at a
       time, so a sync should cover several. IT IS NOT LOAD-PROOF EITHER, and
       saying so is the point: under load fewer clients are pending when a sync
       goes, so the group really is smaller. But it degrades far less, and its
       floor is PINNED AT EXACTLY 1.0 by the control below rather than by a
       guess. Measured 2026-12-19: 6.81 and 7.11 idle, 5.16 under 22 busy loops
       (where the old throughput ratio fell from 6.28 to 4.14, and in gate lane
       2 to 2.62). The bound is 2.0 -- every sync covering two commits on
       average is already grouping, and no grouping at all is 1.0, measured
       beside it in the same run. */
    EXPECT(s0 >= 0 && after > before, "the owner did not count its syncs (%ld then %ld)", before, after);
    /* THE CONTROL, FROM THE SAME INSTRUMENT IN THE SAME RUN: one client waiting
       for each reply is the UNGROUPED case by construction -- nothing else is
       pending, so each commit gets a sync of its own. It must measure about
       1.0 commits a sync, which is what a broken group would give eight
       clients, and it pins the bottom of the scale the bound above sits on.
       If this ever reads much above 1, the counter is counting the wrong
       thing and the figure above means nothing. */
    double one_per_sync = s1 > s0 ? 40.0 / (double)(s1 - s0) : 0.0;
    printf("group one_client_syncs %ld commits_per_sync %.2f\n", s1 - s0, one_per_sync);
    EXPECT(one_per_sync > 0.5 && one_per_sync < 1.3,
           "one client made 40 commits in %ld syncs, %.2f a sync: the control for the figure below is not 1 to 1",
           s1 - s0, one_per_sync);
    double per_sync = after > before ? 320.0 / (double)(after - before) : 0.0;
    printf("group syncs %ld commits_per_sync %.2f\n", after - before, per_sync);
    EXPECT(per_sync > 2.0, "320 commits from eight clients took %ld syncs, %.2f commits a sync: syncs were barely shared",
           after - before, per_sync);
    /* a reply is sent only once a sync covers its commit: a client waiting
       for each reply cannot outrun the sync, 200 a second at 5 ms */
    EXPECT(one < 210, "a single client made %.0f commits/s with a 5 ms sync: replies went out before their sync", one);
    /* the control, and a loose one: alone, a commit is paced by its sync.
       A lone client that waited for nobody would make about 155/s here
       against 171 to 192 measured, too thin a margin to assert under load */
    EXPECT(one > 100, "a single client made %.0f commits/s at 5 ms a sync: something waits besides the sync", one);
    EXPECT(count_rows(warm) == 360, "the database holds %ld rows, not the 360 committed", count_rows(warm));
    /* the counting seam belongs to this tier alone */
    unsetenv("GSQL_TEST_SYNC_COUNT_FILE");
    long wo = (long)gsql_client_owner_pid(warm);
    gsql_client_close(warm);
    gone_within((pid_t)wo, 10000);

    /* a sync that fails fails every commit it was to cover: none is DONE */
    char marker[700];
    snprintf(marker, sizeof marker, "%s/fail-syncs", dir);
    setenv("GSQL_TEST_SYNC_DELAY_US", "0", 1);
    setenv("GSQL_TEST_SYNC_FAIL_FILE", marker, 1);
    snprintf(db, sizeof db, "%s/f", dir);
    GsqlClient *f = open_db(db, 1);
    if (f) {
        EXPECT(!strcmp(put(f, "k0", "v"), "DONE"), "a commit before the failure answered %s", last_word);
        FILE *mf = fopen(marker, "w");
        if (mf) {
            fclose(mf);
        }
        const char *w = put(f, "k", "v");
        EXPECT(strcmp(w, "DONE"), "a commit whose sync failed was answered DONE");
        EXPECT(strstr(last_message, "durable") != NULL, "the refusal does not say durability is unknown: %s",
               last_message);
        long fo = (long)gsql_client_owner_pid(f);
        gsql_client_close(f);
        tp_kill((pid_t)fo);
        gone_within((pid_t)fo, 5000);
    }
    unlink(marker);
    unsetenv("GSQL_TEST_SYNC_FAIL_FILE");
    unsetenv("GSQL_TEST_SYNC_DELAY_US");
    return finish();
}

/* ==== the lease (gsql_lease_design.md) ==================================== */

/* Scaled timings: renew, trust, dead, settle -- and scaled again by
 * GATE_TIME_SCALE, every one together, so the bounds below keep their
 * proportions. Unscaled, a renewal every 100 ms was a rhythm s390x under QEMU
 * could not keep (each step took about 900 ms), and three bounds stated as
 * fractions of the dead time failed on a lease that was behaving correctly. */
#define L_SCALE ((int)time_scale())
#define L_RENEW (100 * L_SCALE)
#define L_DEAD (1200 * L_SCALE)
#define L_SETTLE (200 * L_SCALE)
static const char *lease_timings(void) {
    static char t[64];
    snprintf(t, sizeof t, "%d,%d,%d,%d", L_RENEW, 400 * L_SCALE, L_DEAD, L_SETTLE);
    return t;
}

/* Become machine `name`: its own runtime directory (so its own sockets, as
 * on a real second machine), identity and local lock, inherited by every
 * owner this process starts from now on. */
static void be_machine(const char *dir, const char *name) {
    char rt[600];
    snprintf(rt, sizeof rt, "%s/rt-%s", dir, name);
    mkdir(rt, 0700);
    setenv("XDG_RUNTIME_DIR", rt, 1);
    setenv("GSQL_TEST_MACHINE", name, 1);
    /* the machines share the database directory, as on NFS, and a socket
       there would reach across them as it cannot on NFS: each its own name */
    gsql_socket_test_machine(name);
    setenv("GSQL_TEST_LEASE", lease_timings(), 1);
}

/* An open whose refusal is the point: the code, the message and the time. */
static GsqlClient *try_open(const char *db, int create, int *code, char *msg, size_t n, double *ms) {
    GsqlClientOptions o;
    memset(&o, 0, sizeof o);
    o.owner_argv = OWNER_ARGV;
    o.create = create;
    o.wait_ms = 20000 * L_SCALE;   /* past the scaled L_DEAD * 4 */
    GsqlClient *c = NULL;
    GsqlError err;
    memset(&err, 0, sizeof err);
    double t0 = now_us();
    int rc = gsql_client_open(db, &o, &c, &err);
    *ms = (now_us() - t0) / 1000.0;
    *code = rc ? err.code : 0;
    snprintf(msg, n, "%s", rc ? err.message : "");
    return rc ? NULL : c;
}

static int file_there(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

/* Two pretend machines race for one database from forked children; answers
 * how many opened it. Each keeps its connection, and so its owner, until
 * both have answered: a winner that let go at once would let the other take
 * the database legitimately afterwards, which counts as two winners and is
 * not a violation -- the first version of this check did exactly that. */
static int contend(const char *dir, const char *db, int create, const char *m1, const char *m2, long *owners) {
    int go[2], res[2], rel[2];
    if (tp_pipe(go) || tp_pipe(res) || tp_pipe(rel)) {
        return -1;
    }
    pid_t kids[2];
    const char *names[2] = { m1, m2 };
    int keep[] = { go[0], res[1], rel[0] }, drop[] = { go[1], res[0], rel[1] };
    for (int k = 0; k < 2; k++) {
        const char *args[] = { dir, db, create ? "1" : "0", names[k] };
        kids[k] = tp_child("contend", args, 4, keep, 3, drop, 3);
    }
    close(go[0]);
    close(res[1]);
    close(rel[0]);
    if (write(go[1], "gg", 2) != 2) {
        return -1;
    }
    close(go[1]);
    int opened = 0;
    for (int k = 0; k < 2; k++) {
        long o = -1;
        if (read(res[0], &o, sizeof o) != (ssize_t)sizeof o) {
            o = -1;
        }
        owners[k] = o;
        if (o > 0) {
            opened++;
        }
    }
    close(res[0]);
    close(rel[1]);   /* both answered: let go */
    for (int k = 0; k < 2; k++) {
        tp_wait(kids[k]);
    }
    return opened;
}

/* ==== the handoff window ================================================= *
 *
 * An owner stopping at its last close removes its socket FIRST and releases
 * the store's lock LAST, after its final write (§3). A client arriving between
 * the two finds no socket and starts a new owner, which waits for the lock.
 * gdash saw a request stall more than 20 s under concurrent connects at
 * linger 0 (its G20-15). This makes the window wide -- every sync slowed to
 * 1.5 s -- and times a client that connects into it: it should be served about
 * when the old owner finishes, not at a multiple of the 10 s waits. */
static int window_main(const char *dir) {
    char db[600];
    snprintf(db, sizeof db, "%s/win", dir);
    setenv("GSQL_TEST_LINGER_MS", "4294967295", 1);   /* no linger */
    GsqlClient *a = open_db(db, 1);
    if (!a) {
        return finish();
    }
    EXPECT(!strcmp(put(a, "k", "v"), "DONE"), "the first put answered %s", last_word);
    setenv("GSQL_TEST_SYNC_DELAY_US", "1500000", 1);   /* owners started from here on */
    gsql_client_close(a);
    a = open_db(db, 0);
    EXPECT(a != NULL, "reopening at 1.5 s a sync failed");
    if (!a) {
        return finish();
    }
    EXPECT(!strcmp(put(a, "k2", "v2"), "DONE"), "the slow owner's put answered %s", last_word);
    pid_t slow = gsql_client_owner_pid(a);
    char sock[4200];
    uint64_t dv, iv;
    GsqlError serr;
    gsql_socket_path(db, sock, sizeof sock, &dv, &iv, &serr);
    gsql_client_close(a);        /* that owner now stops, slowly, holding the lock */
    /* only THAT owner is slow: the one the next client starts is not, so the
       time measured below is the handoff's and not a slow open's */
    unsetenv("GSQL_TEST_SYNC_DELAY_US");
    /* INTO THE WINDOW: its socket gone, its lock still held while it finishes */
    double w0 = now_us();
    while (exists(sock) && now_us() - w0 < 20e6) {
        struct timespec ts = { 0, 1000000L };
        nanosleep(&ts, NULL);
    }
    EXPECT(!exists(sock), "the stopping owner never removed its socket");
    EXPECT(tp_alive(slow), "the owner had already exited when its socket went, so there was no window to test");
    double t0 = now_us();
    /* when the stopping owner itself is gone, watched from beside the client
       while it waits, for the comparison */
    int wp[2];
    if (tp_pipe(wp) != 0) {
        mismatch("pipe: %s", strerror(errno));
        return finish();
    }
    char slowt[32], t0t[64];
    snprintf(slowt, sizeof slowt, "%ld", (long)slow);
    snprintf(t0t, sizeof t0t, "%.0f", t0);   /* the monotonic clock is the machine's, not the process's */
    const char *wargs[] = { slowt, t0t };
    int wkeep[] = { wp[1] }, wdrop[] = { wp[0] };
    pid_t watcher = tp_child("watcher", wargs, 2, wkeep, 1, wdrop, 1);
    close(wp[1]);
    GsqlClient *b = open_db(db, 0);
    double ms = (now_us() - t0) / 1000.0;
    double gone = -1;
    if (read(wp[0], &gone, sizeof gone) != (ssize_t)sizeof gone) {
        gone = -1;
    }
    close(wp[0]);
    tp_wait(watcher);
    printf("window: a client connecting as the owner stopped was served after %.0f ms; the stopping owner was "
           "gone after %.0f ms\n", ms, gone);
    EXPECT(b != NULL, "a client connecting into the handoff window was not served");
    EXPECT(b && gsql_client_owner_pid(b) != slow, "the client was served by the stopping owner");
    /* served when the stopping owner is gone, not a fixed wait later.
       MEASURED 2026-11-07: at 1.5 s a sync the owner takes about 6 s to stop
       and the client is served then; at 4 s a sync it took 72 s, and the
       client was served at 80 s, because a new owner gives up on the lock
       after 10 s and the client waits out its own 10 s before starting
       another. So the handoff costs up to 10 s more than the stop, but only
       for a stop longer than 10 s. That was before G20-15's fix (the
       busygone tier), after which a client starts again at once rather
       than waiting out its 10 s; the 4 s case was not re-measured. */
    EXPECT(gone >= 0 && ms < gone + 2000, "a client connecting into the handoff window was served after %.0f ms, "
           "more than 2 s after the stopping owner was gone (%.0f ms)", ms, gone);
    gsql_client_close(b);
    return finish();
}

/* ==== churn ============================================================== *
 *
 * gdash's G20-15, reproduced 2026-11-07: at linger 0 an owner goes with its
 * last client in milliseconds. A client whose own owner said "busy" -- the
 * winner's socket answered -- waited 10 s to connect to a winner that had
 * already gone: lock free, no socket, no owner, for the client's whole wait.
 * Here clients open, ping and close at once, all together, so owners come
 * and go under them; no open may take more than CHURN_BOUND_MS.
 *
 * The defect waits out the client's WHOLE wait (10 s, DEFAULT_WAIT_MS in
 * client.c), so the bound only has to sit clearly below that. On a machine
 * GATE_TIME_SCALE calls slow it is 8 s, not 2 s scaled: the s390x VM (about
 * 100x) opened in up to 2.5 s with nothing wrong (2026-11-13), and a bound
 * scaled past 10 s would let the defect through. */
#define CHURN_BOUND_MS (time_scale() > 1 ? 8000.0 : 2000.0)
static int churn_main(const char *dir, int n, int rounds) {
    char db[600];
    snprintf(db, sizeof db, "%s/churn", dir);
    setenv("GSQL_TEST_LINGER_MS", "4294967295", 1);   /* no linger */
    GsqlClient *a = open_db(db, 1);
    if (!a) {
        return finish();
    }
    gsql_client_close(a);
    int rep[2];
    if (tp_pipe(rep) != 0) {
        mismatch("pipe: %s", strerror(errno));
        return finish();
    }
    pid_t *kids = calloc((size_t)n, sizeof *kids);
    char rt[16];
    snprintf(rt, sizeof rt, "%d", rounds);
    const char *args[] = { db, rt };
    int keep[] = { rep[1] }, drop[] = { rep[0] };
    for (int i = 0; i < n; i++) {
        kids[i] = tp_child("churn", args, 2, keep, 1, drop, 1);
    }
    close(rep[1]);
    double opens = 0, served = 0, slow = 0, slowest = 0;
    for (int i = 0; i < n; i++) {
        double line[4];
        if (read(rep[0], line, sizeof line) != (ssize_t)sizeof line) {
            mismatch("a churning client reported nothing");
            continue;
        }
        opens += line[0];
        served += line[1];
        slow += line[2];
        if (line[3] > slowest) {
            slowest = line[3];
        }
    }
    close(rep[0]);
    for (int i = 0; i < n; i++) {
        tp_wait(kids[i]);
    }
    free(kids);
    printf("churn: %.0f opens by %d clients at linger 0, the slowest %.0f ms\n", opens, n, slowest);
    EXPECT(opens == (double)n * rounds && served == opens, "of %.0f opens %.0f were served", opens, served);
    EXPECT(slow == 0, "%.0f of %.0f opens took more than %.0f ms (the slowest %.0f ms): a client waited for an owner "
           "that had gone", slow, opens, CHURN_BOUND_MS, slowest);
    return finish();
}

/* ==== busy, then gone ===================================================== *
 *
 * G20-15's sequence made to happen every time. Owner W holds the lock but
 * has not bound (its start's sync slowed); client B arrives then, finds no
 * socket, and starts an owner, which finds W's socket answering and says
 * busy. That answer is held back (owner_relay_main) while W's only client
 * leaves and W, at linger 0, goes. B then has "busy" and no owner: it must
 * start again at once. It waited out 10 s for W instead. */
static int busygone_main(const char *dir) {
    char db[600], relay[600], go[700], busy[700];
    snprintf(db, sizeof db, "%s/bg", dir);
    snprintf(relay, sizeof relay, "%s/relay", dir);
    snprintf(go, sizeof go, "%s/go", relay);
    snprintf(busy, sizeof busy, "%s/busy", relay);
    mkdir(relay, 0700);
    setenv("GSQL_TEST_RELAY_DIR", relay, 1);
    setenv("GSQL_TEST_LINGER_MS", "4294967295", 1);   /* no linger */
    GsqlClient *a = open_db(db, 1);
    if (!a) {
        return finish();
    }
    pid_t first = gsql_client_owner_pid(a);
    gsql_client_close(a);
    /* the creating owner gone first: until it is, it holds the lock B waits
       to see W take, and B would open into its leaving */
    EXPECT(first > 0 && gone_within(first, 10000), "the creating owner did not go after its only client left");
    int rep[2];
    if (tp_pipe(rep) != 0) {
        mismatch("pipe: %s", strerror(errno));
        return finish();
    }
    /* W's start: lock held, not yet bound, its syncs slow. B opens once W
       HOLDS THE LOCK, read by a non-blocking flock on it, so B's client finds
       no socket, starts an owner, and that owner finds the lock taken. It was
       B opening 200 ms in, a guess: under the parallel gate W had not taken
       the lock by then, or B ran only after W had bound and connected to it
       directly, and nobody said busy (2026-11-07, red 2 of 5 under load). */
    char lockpath[700];
    snprintf(lockpath, sizeof lockpath, "%s/db.lock", db);
    setenv("GSQL_TEST_SYNC_DELAY_US", "800000", 1);
    const char *bargs[] = { db, lockpath };
    int bkeep[] = { rep[1] }, bdrop[] = { rep[0] };
    pid_t b = tp_child("busygone", bargs, 2, bkeep, 1, bdrop, 1);
    close(rep[1]);
    a = open_db(db, 0);   /* starts W, slowly */
    unsetenv("GSQL_TEST_SYNC_DELAY_US");
    pid_t w = a ? gsql_client_owner_pid(a) : 0;
    for (int t = 0; t < 1000 && access(busy, F_OK) != 0; t++) {
        sleep_ms(10);
    }
    int said_busy = access(busy, F_OK) == 0;
    EXPECT(said_busy, "B's owner never said busy, so the sequence under test did not happen");
    gsql_client_close(a);
    EXPECT(w > 0 && gone_within(w, 10000), "the winner did not go after its only client left");
    double t0 = now_us();
    close(open(go, O_CREAT | O_WRONLY, 0600));
    double line[2] = { 0, 0 };
    if (read(rep[0], line, sizeof line) != (ssize_t)sizeof line) {
        mismatch("client B reported nothing");
    }
    close(rep[0]);
    tp_wait(b);
    double ms = (line[1] - t0) / 1000.0;
    printf("busygone: told busy by an owner whose winner had gone, the client was served %.0f ms later\n", ms);
    EXPECT(line[0] == 1, "the client told busy after the winner went was not served");
    EXPECT(ms < 2000, "the client told busy after the winner went was served %.0f ms later: it waited for an owner "
           "that had gone", ms);

    /* PROBED: a connect and close reaching a new owner before its starter
       is not a client. It ended the owner's startup grace, and at linger 0
       the owner went before the client that started it could connect. */
    char pdb[600], pidf[700];
    snprintf(pdb, sizeof pdb, "%s/probed", dir);
    snprintf(pidf, sizeof pidf, "%s/pid", relay);
    setenv("GSQL_TEST_RELAY_PROBE", "1", 1);
    GsqlClientOptions o;
    memset(&o, 0, sizeof o);
    o.owner_argv = RELAY_ARGV;
    o.create = 1;
    GsqlClient *c = NULL;
    GsqlError err;
    int rc = gsql_client_open(pdb, &o, &c, &err);
    unsetenv("GSQL_TEST_RELAY_PROBE");
    long started = 0;
    FILE *f = fopen(pidf, "r");
    if (f) {
        if (fscanf(f, "%ld", &started) != 1) {
            started = 0;
        }
        fclose(f);
    }
    EXPECT(rc == GSQL_OK && started > 0, "the probed owner's client was not served: %s", err.message);
    EXPECT(rc != GSQL_OK || (long)gsql_client_owner_pid(c) == started, "a probe ended the owner it reached before its "
           "starter connected: owner %ld started, owner %ld served", started,
           rc == GSQL_OK ? (long)gsql_client_owner_pid(c) : 0L);
    if (rc == GSQL_OK) {
        gsql_client_close(c);
    }

    /* LIES: six starts in a row each lose to an owner that is gone by the
       time the client looks, which owners at linger 0 can do. The client
       must keep trying for its wait, not give up after a count. */
    char ldb[600];
    snprintf(ldb, sizeof ldb, "%s/lies", dir);
    a = open_db(ldb, 1);
    w = a ? gsql_client_owner_pid(a) : 0;
    gsql_client_close(a);
    /* that owner gone first, or the client would simply connect to it */
    EXPECT(w > 0 && gone_within(w, 10000), "the lies database's first owner did not go");
    setenv("GSQL_TEST_RELAY_LIES", "6", 1);
    memset(&o, 0, sizeof o);
    o.owner_argv = RELAY_ARGV;
    c = NULL;
    rc = gsql_client_open(ldb, &o, &c, &err);
    unsetenv("GSQL_TEST_RELAY_LIES");
    EXPECT(rc == GSQL_OK, "a client whose six starts each lost gave up: %s", err.message);
    if (rc == GSQL_OK) {
        gsql_client_close(c);
    }
    return finish();
}

static int lease_main(const char *dir) {
    char db[600], lease[700], msg[600];
    int code;
    double ms;
    snprintf(db, sizeof db, "%s/shared", dir);
    snprintf(lease, sizeof lease, "%s/db.lease", db);
    setenv("GSQL_TEST_LINGER_MS", "4294967295", 1);   /* no linger: an owner goes with its last client */

    /* THE GAP: machine A serves the database; machine B, whose flock does
       not see A's, is refused -- fast, because A's lease moves -- and told
       which machine has it */
    be_machine(dir, "alpha");
    GsqlClient *a = try_open(db, 1, &code, msg, sizeof msg, &ms);
    EXPECT(a != NULL, "machine alpha could not create the database: %s", msg);
    if (!a) {
        return finish();
    }
    EXPECT(!strcmp(put(a, "k1", "one"), "DONE"), "alpha's first put answered %s", last_word);
    long a_owner = (long)gsql_client_owner_pid(a);
    EXPECT(file_there(lease), "alpha's owner holds no lease file (%s)", lease);
    be_machine(dir, "beta");
    GsqlClient *b = try_open(db, 0, &code, msg, sizeof msg, &ms);
    EXPECT(b == NULL && code == GSQL_ELSEWHERE, "machine beta opened a database alpha is serving (%s: %s)",
           gsql_error_name(code), msg);
    EXPECT(strstr(msg, "host alpha") != NULL, "beta's refusal does not name alpha: %s", msg);
    EXPECT(ms < L_DEAD * 0.75, "beta was refused after %.0f ms; a live lease moves within %d ms", ms, L_RENEW);
    if (b) {
        gsql_client_close(b);
    }

    /* a crash on alpha: beta waits the lease out, then takes the database
       and every row alpha committed */
    tp_kill((pid_t)a_owner);
    EXPECT(gone_within((pid_t)a_owner, 5000), "alpha's owner survived SIGKILL");
    gsql_client_close(a);
    b = try_open(db, 0, &code, msg, sizeof msg, &ms);
    EXPECT(b != NULL, "beta could not take a database whose owner died: %s: %s", gsql_error_name(code), msg);
    EXPECT(ms >= L_DEAD, "beta took a dead machine's lease after %.0f ms, under its %d ms watch", ms, L_DEAD);
    EXPECT(ms < L_DEAD * 4, "beta took %.0f ms to take a dead lease", ms);
    if (!b) {
        return finish();
    }
    EXPECT(has(b, "k1") == 1, "beta does not see the row alpha committed");

    /* the same machine after a crash: no wait, the flock says so */
    long b_owner = (long)gsql_client_owner_pid(b);
    tp_kill((pid_t)b_owner);
    gone_within((pid_t)b_owner, 5000);
    gsql_client_close(b);
    b = try_open(db, 0, &code, msg, sizeof msg, &ms);
    EXPECT(b != NULL, "beta could not reopen after its own owner crashed: %s", msg);
    EXPECT(ms < L_DEAD / 2.0, "beta's restart on its own machine waited %.0f ms", ms);
    if (!b) {
        return finish();
    }

    /* a clean close removes the lease, and another machine then opens at once */
    b_owner = (long)gsql_client_owner_pid(b);
    gsql_client_close(b);
    EXPECT(gone_within((pid_t)b_owner, 5000), "beta's owner did not stop after its last client");
    EXPECT(!file_there(lease), "a clean close left the lease file");
    be_machine(dir, "alpha");
    a = try_open(db, 0, &code, msg, sizeof msg, &ms);
    EXPECT(a != NULL, "alpha could not open after beta's clean close: %s", msg);
    EXPECT(ms < L_DEAD / 2.0, "alpha waited %.0f ms after a clean close", ms);
    if (!a) {
        return finish();
    }

    /* THEFT AND THE FENCE: alpha's owner is stopped past the lease; beta takes
       it; alpha, resumed, must write nothing -- its put refused, its owner gone */
    a_owner = (long)gsql_client_owner_pid(a);
    tp_suspend((pid_t)a_owner, 0);
    be_machine(dir, "beta");
    b = try_open(db, 0, &code, msg, sizeof msg, &ms);
    EXPECT(b != NULL, "beta could not take a lease whose owner was stopped: %s: %s", gsql_error_name(code), msg);
    if (b) {
        EXPECT(!strcmp(put(b, "k2", "two"), "DONE"), "beta's put answered %s", last_word);
    }
    tp_suspend((pid_t)a_owner, 1);
    const char *w = put(a, "k3", "three");
    EXPECT(strcmp(w, "DONE"), "alpha, taken over, still committed a put");
    EXPECT(gone_within((pid_t)a_owner, 5000), "alpha's owner kept running after its lease was taken");
    gsql_client_close(a);
    if (b) {
        EXPECT(has(b, "k3") == 0, "a put by the owner that lost its lease reached the database");
        EXPECT(has(b, "k2") == 1, "beta's own put is not there");
        b_owner = (long)gsql_client_owner_pid(b);
        gsql_client_close(b);
        gone_within((pid_t)b_owner, 5000);
    }

    /* a damaged lease: one that keeps changing is movement, whatever it
       holds, so nobody takes it; one that stays damaged is taken after the
       watch, since damage that never moves is not an owner */
    {
        char tdb[700], tl[760];
        snprintf(tdb, sizeof tdb, "%s/torn", dir);
        snprintf(tl, sizeof tl, "%s/db.lease", tdb);
        be_machine(dir, "zeta");
        GsqlClient *z = try_open(tdb, 1, &code, msg, sizeof msg, &ms);
        EXPECT(z != NULL, "zeta could not create the torn-lease database: %s", msg);
        if (z) {
            long zo = (long)gsql_client_owner_pid(z);
            tp_kill((pid_t)zo);
            gone_within((pid_t)zo, 5000);
            gsql_client_close(z);
        }
        const char *sargs[] = { tl };
        pid_t scribbler = tp_child("scribbler", sargs, 1, NULL, 0, NULL, 0);
        be_machine(dir, "eta");
        GsqlClient *e = try_open(tdb, 0, &code, msg, sizeof msg, &ms);
        EXPECT(e == NULL && code == GSQL_ELSEWHERE, "eta took a lease whose damaged sector kept changing (%s)",
               gsql_error_name(code));
        if (e) {
            gsql_client_close(e);
        }
        tp_kill(scribbler);
        tp_wait(scribbler);
        e = try_open(tdb, 0, &code, msg, sizeof msg, &ms);
        EXPECT(e != NULL, "eta could not take a lease that stayed damaged: %s: %s", gsql_error_name(code), msg);
        EXPECT(ms >= L_DEAD, "eta took a damaged lease after %.0f ms, under its %d ms watch", ms, L_DEAD);
        if (e) {
            long eo = (long)gsql_client_owner_pid(e);
            gsql_client_close(e);
            gone_within((pid_t)eo, 5000);
        }
    }

    /* two machines at once over a crashed third's lease: exactly one wins,
       every round; and two creating one database at once */
    int bad = 0, rounds = 6;
    for (int r = 0; r < rounds; r++) {
        char rdb[700];
        snprintf(rdb, sizeof rdb, "%s/race%d", dir, r);
        be_machine(dir, "gamma");
        GsqlClient *g = try_open(rdb, 1, &code, msg, sizeof msg, &ms);
        if (!g) {
            bad++;
            continue;
        }
        long go = (long)gsql_client_owner_pid(g);
        tp_kill((pid_t)go);
        gone_within((pid_t)go, 5000);
        gsql_client_close(g);
        long owners[2];
        /* the race widened past the two children's start-up jitter, so both
           decide before either writes, every round */
        setenv("GSQL_TEST_LEASE_RACE_MS", "150", 1);
        int opened = contend(dir, rdb, 0, "delta", "epsilon", owners);
        if (opened != 1) {
            bad++;
            mismatch("round %d over a dead lease: %d machines opened it (owners %ld, %ld)", r, opened, owners[0], owners[1]);
        }
        char cdb[700];
        snprintf(cdb, sizeof cdb, "%s/new%d", dir, r);
        opened = contend(dir, cdb, 1, "delta", "epsilon", owners);
        if (opened != 1) {
            bad++;
            mismatch("round %d creating: %d machines opened it (owners %ld, %ld)", r, opened, owners[0], owners[1]);
        }
        unsetenv("GSQL_TEST_LEASE_RACE_MS");
        for (int k = 0; k < 2; k++) {
            if (owners[k] > 0) {
                gone_within((pid_t)owners[k], 5000);
            }
        }
    }
    EXPECT(bad == 0, "%d of %d contended rounds did not have exactly one winner", bad, 2 * rounds);
    return finish();
}

static int cmp_d(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static int cost_main(const char *dir, long iters) {
    char db[600];
    snprintf(db, sizeof db, "%s/cost", dir);
    GsqlClient *a = open_db(db, 1);
    if (!a) {
        return finish();
    }
    begin(a, "write");
    for (int k = 0; k < 1000; k++) {
        char key[16];
        snprintf(key, sizeof key, "c%04d", k);
        put(a, key, "value-of-some-length");
    }
    call(a, GSQL_M_COMMIT, NULL);
    double *lat = malloc((size_t)iters * sizeof *lat);
    long bad = 0;
    GsqlBuf qb = {0};
    double p50[2] = { 0, 0 }, p99[2] = { 0, 0 };
    for (int kind = 0; kind < 2; kind++) {
        for (long n = 0; n < iters; n++) {
            char key[16];
            snprintf(key, sizeof key, "c%04ld", (n * 7919) % 1000);
            const char *p[] = { key };
            b_query(&qb, "get", 1, p, 0);
            double t0 = now_us();
            if (kind == 0) {
                if (strcmp(call(a, GSQL_M_PING, NULL), "PONG")) {
                    bad++;
                }
            } else {
                GsBytes r[1];
                if (strcmp(call(a, GSQL_M_QUERY, &qb), "ROWS") || rows_of(&last, r, 1) != 1) {
                    bad++;
                }
            }
            lat[n] = now_us() - t0;
        }
        qsort(lat, (size_t)iters, sizeof *lat, cmp_d);
        p50[kind] = lat[iters / 2];
        p99[kind] = lat[iters * 99 / 100];
    }
    /* the same point read in process: a snapshot, the service's run, a
     * release. The owner holds the lock while this process lives, so it is
     * stopped first. */
    pid_t op = gsql_client_owner_pid(a);
    gsql_client_close(a);
#if TP_HAVE_SIGTERM
    kill(op, SIGTERM);
#endif
    gone_within(op, 10000);   /* on Windows, its linger */

    GsOptions o;
    memset(&o, 0, sizeof o);
    GsStore *st = NULL;
    double inproc = 0;
    if (E->open(db, &o, &st) == GS_OK) {
        for (long n = 0; n < iters; n++) {
            char key[16];
            snprintf(key, sizeof key, "c%04ld", (n * 7919) % 1000);
            const char *p[] = { key };
            b_query(&qb, "get", 1, p, 0);
            V3Field fl[8];
            long nf = v3_record_fields(qb.bytes, qb.length, fl, 8);
            const V3Field *s1 = v3_field_named(fl, nf, "statement"), *s2 = v3_field_named(fl, nf, "parameters");
            GsqlStatement s;
            memset(&s, 0, sizeof s);
            s.statement = s1->v;
            s.statement_length = s1->vlen;
            s.parameters = s2->v;
            s.parameters_length = s2->vlen;
            s.batch = 100;
            double t0 = now_us();
            GsTxn *t;
            E->begin_read(st, &t);
            GsqlResult res;
            memset(&res, 0, sizeof res);
            GsqlError err;
            if (svc_run(NULL, E, t, &s, &res, &err) != GSQL_OK) {
                bad++;
            }
            E->abort(t);
            lat[n] = now_us() - t0;
            gsql_buf_free(&res.rows);
            gsql_buf_free(&res.columns);
        }
        qsort(lat, (size_t)iters, sizeof *lat, cmp_d);
        inproc = lat[iters / 2];
        E->close(st);
    } else {
        mismatch("the database could not be opened in process");
    }
    printf("cost empty_p50_us %.2f empty_p99_us %.2f point_p50_us %.2f point_p99_us %.2f inprocess_point_p50_us %.2f "
           "added_p50_us %.2f\n", p50[0], p99[0], p50[1], p99[1], inproc, p50[1] - inproc);
    EXPECT(bad == 0, "%ld replies in the cost run were wrong", bad);
    const char *strict = getenv("GSQL_OWNER_COST_STRICT");
    if (strict && *strict == '1') {
        EXPECT(p50[1] - inproc <= 20.0, "the owner adds %.2f us to a point read at the median, past the 20 us gate",
               p50[1] - inproc);
    }
    gsql_buf_free(&qb);
    free(lat);
    return finish();
}

#ifndef _WIN32   /* forked readers are POSIX's (docs/gsql_windows_design.md §6) */
/* ==== forked readers (docs/gsql_parallel_readers_design.md §6, 2) ======== */

/* The pid of the reader log's last `start` line after `after` of them, or 0
 * once `wait_ms` has passed without one. */
static long reader_started(const char *log, int after, long wait_ms) {
    for (long waited = 0; waited <= wait_ms; waited += 10) {
        FILE *f = fopen(log, "r");
        int n = 0;
        long pid = 0;
        char line[200];
        while (f && fgets(line, sizeof line, f)) {
            long p;
            if (sscanf(line, "start %ld", &p) == 1 && ++n > after) {
                pid = p;
                break;
            }
        }
        if (f) {
            fclose(f);
        }
        if (pid) {
            return pid;
        }
        sleep_ms(10);
    }
    return 0;
}

/* Whether the log says `pid` was reaped, and how: "signal 9", "exit 0". */
static int reader_reaped(const char *log, long pid, const char *how, long wait_ms) {
    char want[120];
    snprintf(want, sizeof want, "reaped %ld %s", pid, how);
    for (long waited = 0; waited <= wait_ms; waited += 10) {
        FILE *f = fopen(log, "r");
        char line[200];
        int hit = 0;
        while (f && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\n")] = 0;
            hit |= !strcmp(line, want);
        }
        if (f) {
            fclose(f);
        }
        if (hit) {
            return 1;
        }
        sleep_ms(10);
    }
    return 0;
}

static long count_starts(const char *log) {
    FILE *f = fopen(log, "r");
    long n = 0;
    char line[200];
    while (f && fgets(line, sizeof line, f)) {
        n += !strncmp(line, "start ", 6);
    }
    if (f) {
        fclose(f);
    }
    return n;
}

/* A `slow` reply's pid, or -1. */
static long slow_pid(const GsqlFrame *f) {
    GsBytes r[1], cells[1];
    uint64_t pid;
    if (f->type != GSQL_M_ROWS || rows_of(f, r, 1) != 1 || v3_array_items(r[0].p, r[0].n, cells, 1) != 1 ||
        !v3_read_u64(cells[0].p, cells[0].n, &pid)) {
        return -1;
    }
    return (long)pid;
}

static uint32_t send_q(GsqlClient *c, const char *word, int n, const char *const *params, uint32_t batch) {
    GsqlBuf b = {0};
    b_query(&b, word, n, params, batch);
    uint32_t id = 0;
    GsqlError err;
    gsql_client_send(c, GSQL_M_QUERY, &b, &id, &err);
    gsql_buf_free(&b);
    return id;
}

static int readers_main(const char *dir) {
    char db[600], log[700];
    snprintf(db, sizeof db, "%s/readers", dir);
    snprintf(log, sizeof log, "%s/readers.log", dir);
    setenv("GSQL_TEST_READER_LOG", log, 1);
    GsqlClient *a = open_db(db, 1);
    GsqlClient *b = open_db(db, 0);
    if (!a || !b) {
        return finish();
    }
    long owner = (long)gsql_client_owner_pid(a);
    GsqlError err;
    for (int i = 1; i <= 5; i++) {
        char k[16];
        snprintf(k, sizeof k, "k%d", i);
        put(a, k, "v");
    }

    /* a read still working after its first slice is answered by a reader,
       and the client cannot tell: the reply is the reply */
    const char *quick[] = { "20", "5" };
    EXPECT(!strcmp(q(a, "slow", 2, quick), "ROWS"), "slow answered %s: %s", last_word, last_message);
    long pid = slow_pid(&last);
    EXPECT(pid > 0 && pid != owner, "the slow read was finished by pid %ld, the owner being %ld", pid, owner);
    EXPECT(reader_started(log, 0, 0) == pid, "the reader log's first start is %ld, the read's pid %ld",
           reader_started(log, 0, 0), pid);
    EXPECT(reader_reaped(log, pid, "exit 0", 2000), "the reader %ld was not reaped after a clean exit", pid);
    /* a read that is done in one slice is never forked */
    EXPECT(!strcmp(q(a, "count", 0, NULL), "ROWS") && count_starts(log) == 1,
           "a one-slice read started a reader (%ld starts)", count_starts(log));

    /* the owner stays free while a reader works, and CANCEL kills it */
    const char *longer[] = { "50", "60" };
    long rpid = count_starts(log);
    uint32_t qid = send_q(a, "slow", 2, longer, 0);
    rpid = reader_started(log, (int)rpid, 2000);
    EXPECT(rpid > 0, "the long read started no reader");
    double t0 = now_us();
    EXPECT(!strcmp(call(b, GSQL_M_PING, NULL), "PONG") && count_rows(b) == 5,
           "another connection was not served while a reader worked");
    EXPECT(now_us() - t0 < 500000, "another connection waited %.0f ms beside a reader", (now_us() - t0) / 1000);
    GsqlBuf cb = {0};
    b_one(&cb, "request", qid);
    uint32_t cid;
    gsql_client_send(a, GSQL_M_CANCEL, &cb, &cid, &err);
    gsql_client_recv(a, &last, &err);
    EXPECT(last.id == qid && !strcmp(word_of(&last, last_word, sizeof last_word), "ERROR:CANCELLED"),
           "the cancelled read was answered %s", last_word);
    gsql_client_recv(a, &last, &err);
    int hit = 0;
    EXPECT(last.id == cid && last.type == GSQL_M_DONE && field_bool(&last, "cancelled", &hit) && hit,
           "the CANCEL was answered %s, cancelled %d", gsql_msg_name((int)last.type), hit);
    EXPECT(now_us() - t0 < 1500000, "the cancel took %.0f ms; the read had 3 s left", (now_us() - t0) / 1000);
    EXPECT(reader_reaped(log, rpid, "signal 9", 2000), "the cancelled reader %ld was not killed and reaped", rpid);
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "PONG"), "after a cancelled read the connection was not usable");

    /* a reader killed from outside: LOST for its one read, nothing else */
    rpid = count_starts(log);
    qid = send_q(a, "slow", 2, longer, 0);
    rpid = reader_started(log, (int)rpid, 2000);
    EXPECT(rpid > 0, "the long read started no reader");
    if (rpid > 0) {
        kill((pid_t)rpid, SIGKILL);
    }
    gsql_client_recv(a, &last, &err);
    remember_message(&last);
    EXPECT(last.id == qid && !strcmp(word_of(&last, last_word, sizeof last_word), "ERROR:LOST"),
           "a read whose reader was killed was answered %s: %s", last_word, last_message);
    EXPECT(!strcmp(call(a, GSQL_M_PING, NULL), "PONG") && count_rows(a) == 5 && count_rows(b) == 5,
           "after a killed reader the connections were not served");
    EXPECT(reader_reaped(log, rpid, "signal 9", 2000), "the killed reader %ld was not reaped", rpid);

    /* the snapshot is the fork: a commit made while the reader works is not
       in its rows, which come in batches through a cursor it holds */
    const char *scan5[] = { "30", "6" };
    rpid = count_starts(log);
    qid = send_q(a, "slowscan", 2, scan5, 2);
    rpid = reader_started(log, (int)rpid, 2000);
    EXPECT(rpid > 0, "the slow scan started no reader");
    EXPECT(!strcmp(put(b, "k6", "late"), "DONE"), "a put beside the reader answered %s", last_word);
    gsql_client_recv(a, &last, &err);
    long seen = 0;
    uint64_t cur = 0;
    int more = 0;
    GsBytes rr[8];
    for (int guard = 0; guard < 10; guard++) {
        if (last.type != GSQL_M_ROWS) {
            remember_message(&last);
            mismatch("the slow scan was answered %s: %s", word_of(&last, last_word, sizeof last_word), last_message);
            break;
        }
        long got = rows_of(&last, rr, 8);
        seen += got > 0 ? got : 0;
        more = 0;
        field_bool(&last, "more", &more);
        if (!more) {
            break;
        }
        EXPECT(field_u64(&last, "cursor", &cur), "a batch with more had no cursor");
        GsqlBuf fb = {0};
        b_fetch(&fb, cur, 2);
        call(a, GSQL_M_FETCH, &fb);
        gsql_buf_free(&fb);
    }
    EXPECT(seen == 5, "the reader's cursor gave %ld rows; there were 5 when it began", seen);
    EXPECT(count_rows(a) == 6, "the later put is not there for a new read");
    EXPECT(reader_reaped(log, rpid, "exit 0", 2000), "the scan's reader %ld did not exit when its cursor ended", rpid);

    /* a reader's cursor closed early: the reader is killed and reaped */
    rpid = count_starts(log);
    qid = send_q(a, "slowscan", 2, scan5, 1);
    rpid = reader_started(log, (int)rpid, 2000);
    gsql_client_recv(a, &last, &err);
    cur = 0;
    EXPECT(last.type == GSQL_M_ROWS && field_u64(&last, "cursor", &cur), "the slow scan had no cursor");
    GsqlBuf ob = {0};
    b_one(&ob, "cursor", cur);
    EXPECT(!strcmp(call(a, GSQL_M_CLOSE, &ob), "DONE"), "CLOSE of a reader's cursor answered %s", last_word);
    gsql_buf_free(&ob);
    EXPECT(reader_reaped(log, rpid, "signal 9", 2000), "the reader %ld of a closed cursor was not ended", rpid);

    /* inside a transaction a read is sliced in the owner, as before (§4) */
    EXPECT(!strcmp(begin(a, "read"), "DONE"), "BEGIN READ answered %s", last_word);
    EXPECT(!strcmp(q(a, "slow", 2, quick), "ROWS") && slow_pid(&last) == owner,
           "a read inside a transaction was finished by pid %ld, not the owner %ld", slow_pid(&last), owner);
    EXPECT(!strcmp(call(a, GSQL_M_ROLLBACK, NULL), "DONE"), "ROLLBACK answered %s", last_word);

    /* the owner stopped with a reader working: the reader goes with it */
    rpid = count_starts(log);
    qid = send_q(a, "slow", 2, longer, 0);
    rpid = reader_started(log, (int)rpid, 2000);
    EXPECT(rpid > 0, "the long read started no reader");
    kill((pid_t)owner, SIGTERM);
    gsql_client_recv(a, &last, &err);
    for (int w = 0; w < 200 && rpid > 0 && kill((pid_t)rpid, 0) == 0; w++) {
        sleep_ms(10);
    }
    EXPECT(rpid > 0 && kill((pid_t)rpid, 0) != 0, "the reader %ld outlived its stopped owner", rpid);
    gsql_client_close(a);
    gsql_client_close(b);
    for (int w = 0; w < 300 && kill((pid_t)owner, 0) == 0; w++) {
        sleep_ms(10);
    }

    /* the owner killed outright: the reader dies with it */
    a = open_db(db, 0);
    owner = a ? (long)gsql_client_owner_pid(a) : 0;
    if (a) {
        long before = count_starts(log);
        send_q(a, "slow", 2, longer, 0);
        rpid = reader_started(log, (int)before, 2000);
        EXPECT(rpid > 0, "the long read started no reader");
        kill((pid_t)owner, SIGKILL);
        for (int w = 0; w < 200 && rpid > 0 && kill((pid_t)rpid, 0) == 0; w++) {
            sleep_ms(10);
        }
        EXPECT(rpid > 0 && kill((pid_t)rpid, 0) != 0, "the reader %ld outlived its killed owner", rpid);
        gsql_client_close(a);
    }

    /* the cap: one reader at most, so a second long read beside it is sliced
       in the owner; and none at all */
    char db2[600];
    snprintf(db2, sizeof db2, "%s/capped", dir);
    setenv("GSQL_TEST_READERS", "1", 1);
    a = open_db(db2, 1);
    b = open_db(db2, 0);
    unsetenv("GSQL_TEST_READERS");
    if (a && b) {
        owner = (long)gsql_client_owner_pid(a);
        const char *mid[] = { "20", "15" };
        uint32_t ia = send_q(a, "slow", 2, mid, 0);
        sleep_ms(40);
        uint32_t ib = send_q(b, "slow", 2, mid, 0);
        gsql_client_recv(a, &last, &err);
        long pa = last.id == ia ? slow_pid(&last) : -1;
        gsql_client_recv(b, &last, &err);
        long pb = last.id == ib ? slow_pid(&last) : -1;
        EXPECT(pa > 0 && pa != owner && pb == owner,
               "with a cap of 1 the reads were finished by %ld and %ld (owner %ld): want a reader, then the owner",
               pa, pb, owner);
        gsql_client_close(a);
        gsql_client_close(b);
    }
    char db3[600];
    snprintf(db3, sizeof db3, "%s/none", dir);
    setenv("GSQL_TEST_READERS", "0", 1);
    a = open_db(db3, 1);
    unsetenv("GSQL_TEST_READERS");
    if (a) {
        EXPECT(!strcmp(q(a, "slow", 2, quick), "ROWS") && slow_pid(&last) == (long)gsql_client_owner_pid(a),
               "with readers off a long read was finished by pid %ld, not the owner", slow_pid(&last));
        gsql_client_close(a);
    }
    gsql_buf_free(&cb);
    unsetenv("GSQL_TEST_READER_LOG");
    return finish();
}
#endif

/* ==== the children's parts =============================================== *
 *
 * What each tier's child process does, by role: forked on POSIX, the test run
 * again on Windows (tp_child). `fds` are the descriptors the tier passed as
 * `keep`, in order; `a` its text arguments. */

static int lock_held(const char *lockpath) {
#ifdef _WIN32
    /* the store's own lock, through its own layer: Windows locks a byte far
     * past the data, where flock has no meaning */
    GsqlIo *io = gsql_io_real();
    GsqlFile *lf = NULL;
    int held = 0;
    if (gsql_io_open(io, lockpath, 0, &lf) == 0) {
        held = gsql_io_lock(lf, 1) == EWOULDBLOCK;
        gsql_io_close(lf);   /* and with it any lock this probe took */
    }
    return held;
#else
    int lf = open(lockpath, O_RDONLY);
    int held = lf >= 0 && flock(lf, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK;
    if (lf >= 0) {
        close(lf);   /* and with it any lock this probe took */
    }
    return held;
#endif
}

static int child_main(const char *role, char **a, const int *fds) {
    if (!strcmp(role, "owner")) {   /* a: db mode; fds: ready */
        char f[16];
        snprintf(f, sizeof f, "%d", fds[0]);
        return owner_main(a[0], f, a[1]);
    }
    if (!strcmp(role, "race")) {   /* a: db; fds: go rep hold */
        char x;
        if (read(fds[0], &x, 1) != 1) {
            return 2;
        }
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = OWNER_ARGV;
        o.create = 1;
        GsqlClient *c = NULL;
        GsqlError err;
        long line[3] = { 0, 0, 0 };
        if (gsql_client_open(a[0], &o, &c, &err) == GSQL_OK) {
            line[0] = (long)gsql_client_owner_pid(c);
            line[1] = (long)gsql_client_started(c);
            line[2] = strcmp(call(c, GSQL_M_PING, NULL), "PONG") == 0;
        } else {
            fprintf(stderr, "race client: %s\n", err.message);
        }
        if (write(fds[1], line, sizeof line) != (ssize_t)sizeof line) {
            return 3;
        }
        /* hold the connection until the parent has read everyone */
        if (read(fds[2], &x, 1) < 0) {
            return 4;
        }
        gsql_client_close(c);
        return 0;
    }
    if (!strcmp(role, "starter")) {   /* a: db; fds: report. Waits to be killed */
        GsqlClient *c = open_db(a[0], 1);
        long owner = c ? (long)gsql_client_owner_pid(c) : -1;
        if (write(fds[0], &owner, sizeof owner) != (ssize_t)sizeof owner) {
            return 2;
        }
        tp_pause_forever();
    }
    if (!strcmp(role, "opener")) {   /* a: db; fds: go result */
        char g;
        if (read(fds[0], &g, 1) != 1) {
            return 2;
        }
        GsqlClient *y = open_db(a[0], 0);
        char ok = y && !strcmp(call(y, GSQL_M_PING, NULL), "PONG");
        if (write(fds[1], &ok, 1) != 1) {
            return 2;
        }
        gsql_client_close(y);
        return 0;
    }
    if (!strcmp(role, "stuck")) {   /* a: db; fds: report. Waits to be killed */
        GsqlClient *x = open_db(a[0], 1);
        long o = x ? (long)gsql_client_owner_pid(x) : -1;
        if (x) {
            GsqlBuf qb = {0};
            b_query(&qb, "spin", 0, NULL, 0);
            uint32_t id;
            GsqlError e2;
            gsql_client_send(x, GSQL_M_QUERY, &qb, &id, &e2);
        }
        if (write(fds[0], &o, sizeof o) != (ssize_t)sizeof o) {
            return 2;
        }
        tp_pause_forever();
    }
    if (!strcmp(role, "commit")) {   /* a: db n k per; fds: result */
        int n = atoi(a[1]), k = atoi(a[2]), per = atoi(a[3]);
        GsqlClient *c = open_db(a[0], 1);
        long bad = c ? 0 : per;
        for (int i = 0; c && i < per; i++) {
            char key[48];
            snprintf(key, sizeof key, "c%d-%d-%d", n, k, i);
            /* odd clients commit explicitly, even ones in autocommit: the
               two paths each make a commit without a sync */
            if (k % 2) {
                if (strcmp(begin(c, "write"), "DONE") || strcmp(put(c, key, "v"), "DONE") ||
                    strcmp(call(c, GSQL_M_COMMIT, NULL), "DONE")) {
                    bad++;
                }
            } else if (strcmp(put(c, key, "v"), "DONE")) {
                bad++;
            }
        }
        if (c) {
            gsql_client_close(c);
        }
        return write(fds[0], &bad, sizeof bad) == (ssize_t)sizeof bad ? 0 : 2;
    }
    if (!strcmp(role, "contend")) {   /* a: dir db create machine; fds: go result release */
        be_machine(a[0], a[3]);
        char x;
        if (read(fds[0], &x, 1) != 1) {
            return 3;
        }
        int code;
        char msg[600];
        double ms;
        GsqlClient *c = try_open(a[1], atoi(a[2]), &code, msg, sizeof msg, &ms);
        long o = c ? (long)gsql_client_owner_pid(c) : (code == GSQL_ELSEWHERE ? 0 : -1);
        if (write(fds[1], &o, sizeof o) != (ssize_t)sizeof o) {
            return 2;
        }
        char y;
        if (read(fds[2], &y, 1) < 0) {
            return 4;
        }
        if (c) {
            gsql_client_close(c);
        }
        return 0;
    }
    if (!strcmp(role, "watcher")) {   /* a: pid t0; fds: result */
        pid_t slow = (pid_t)atol(a[0]);
        double t0 = atof(a[1]);
        while (tp_alive(slow) && now_us() - t0 < 120e6) {
            sleep_ms(5);
        }
        double gone = (now_us() - t0) / 1000.0;
        return write(fds[0], &gone, sizeof gone) == (ssize_t)sizeof gone ? 0 : 1;
    }
    if (!strcmp(role, "churn")) {   /* a: db rounds; fds: result */
        int rounds = atoi(a[1]);
        /* {opens, served, slow, slowest ms} */
        double line[4] = { 0, 0, 0, 0 };
        for (int r = 0; r < rounds; r++) {
            double t0 = now_us();
            GsqlClientOptions o;
            memset(&o, 0, sizeof o);
            o.owner_argv = OWNER_ARGV;
            GsqlClient *c = NULL;
            GsqlError err;
            int rc = gsql_client_open(a[0], &o, &c, &err);
            double ms = (now_us() - t0) / 1000.0;
            line[0]++;
            if (rc == GSQL_OK && !strcmp(call(c, GSQL_M_PING, NULL), "PONG")) {
                line[1]++;
            } else if (rc != GSQL_OK) {
                fprintf(stderr, "churn client: %s\n", err.message);
            }
            line[2] += ms > CHURN_BOUND_MS;
            if (ms > line[3]) {
                line[3] = ms;
            }
            gsql_client_close(c);
        }
        return write(fds[0], line, sizeof line) == (ssize_t)sizeof line ? 0 : 3;
    }
    if (!strcmp(role, "busygone")) {   /* a: db lockpath; fds: result */
        unsetenv("GSQL_TEST_SYNC_DELAY_US");
        for (int t = 0; t < 4000 && !lock_held(a[1]); t++) {
            sleep_ms(5);
        }
        GsqlClientOptions o;
        memset(&o, 0, sizeof o);
        o.owner_argv = RELAY_ARGV;
        GsqlClient *c = NULL;
        GsqlError err;
        double line[2] = { 0, 0 };
        if (gsql_client_open(a[0], &o, &c, &err) == GSQL_OK) {
            line[0] = !strcmp(call(c, GSQL_M_PING, NULL), "PONG");
        } else {
            fprintf(stderr, "busygone client: %s\n", err.message);
        }
        line[1] = now_us();
        gsql_client_close(c);
        return write(fds[0], line, sizeof line) == (ssize_t)sizeof line ? 0 : 3;
    }
    if (!strcmp(role, "scribbler")) {   /* a: lease file. Damages it until killed */
        for (unsigned n = 0;; n++) {
            unsigned char junk[512];
            for (int k = 0; k < 512; k++) {
                junk[k] = (unsigned char)(n * 131 + (unsigned)k * 7);
            }
#ifdef _WIN32
            int fd = open(a[0], O_WRONLY | O_CREAT | O_BINARY, 0644);
            if (fd >= 0) {
                if (lseek(fd, 0, SEEK_SET) != 0 || write(fd, junk, sizeof junk) < 0) {
                    return 1;
                }
                close(fd);
            }
#else
            int fd = open(a[0], O_WRONLY | O_CREAT, 0644);
            if (fd >= 0) {
                if (pwrite(fd, junk, sizeof junk, 0) < 0) {
                    return 1;
                }
                close(fd);
            }
#endif
            sleep_ms(50);
        }
    }
    fprintf(stderr, "owner_test: no child role %s\n", role);
    return 2;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    /* this program's own path stands where POSIX names /proc/self/exe */
    GetModuleFileNameA(NULL, self_exe, sizeof self_exe);
    OWNER_ARGV[0] = RELAY_ARGV[0] = self_exe;
    /* a child part: `child ROLE N H1..HN ARGS...`, the handles made
     * descriptors again */
    if (argc >= 4 && !strcmp(argv[1], "child")) {
        int n = atoi(argv[3]);
        int fds[16];
        for (int i = 0; i < n && i < 16; i++) {
            fds[i] = _open_osfhandle((intptr_t)strtoull(argv[4 + i], NULL, 10), _O_BINARY);
        }
        return child_main(argv[2], argv + 4 + n, fds);
    }
    /* an owner a client started: its ready pipe arrives as a HANDLE
     * (src/gsql/client.c), as gbasic --gsql-owner takes it */
    if (argc >= 5 && (!strcmp(argv[1], "owner") || !strcmp(argv[1], "owner-relay"))) {
        unsigned long long h = strtoull(argv[3], NULL, 10);
        static char fdtext[16];
        snprintf(fdtext, sizeof fdtext, "%d", h ? _open_osfhandle((intptr_t)h, _O_WRONLY | _O_BINARY) : -1);
        argv[3] = fdtext;
    }
#endif
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    if (argc >= 5 && !strcmp(argv[1], "owner")) {
        return owner_main(argv[2], argv[3], argv[4]);
    }
    if (argc >= 5 && !strcmp(argv[1], "owner-relay")) {
        return owner_relay_main(argv[2], argv[3], argv[4]);
    }
    if (argc >= 2 && !strcmp(argv[1], "wire")) {
        return wire_main();
    }
    if (argc >= 3 && !strcmp(argv[1], "protocol")) {
        return protocol_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "noservice")) {
        return noservice_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "timeouts")) {
        return timeouts_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "stall")) {
        return stall_main(argv[2]);
    }
    if (argc >= 4 && !strcmp(argv[1], "race")) {
        return race_main(argv[2], atoi(argv[3]), argc >= 5 ? atoi(argv[4]) : 1);
    }
    if (argc >= 3 && !strcmp(argv[1], "paths")) {
        return paths_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "handoff")) {
        return handoff_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "lifetime")) {
        return lifetime_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "group")) {
        return group_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "lease")) {
        return lease_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "window")) {
        return window_main(argv[2]);
    }
    if (argc >= 3 && !strcmp(argv[1], "busygone")) {
        return busygone_main(argv[2]);
    }
    if (argc >= 5 && !strcmp(argv[1], "churn")) {
        return churn_main(argv[2], atoi(argv[3]), atoi(argv[4]));
    }
#ifndef _WIN32
    if (argc >= 3 && !strcmp(argv[1], "readers")) {
        return readers_main(argv[2]);
    }
#endif
    if (argc >= 4 && !strcmp(argv[1], "cost")) {
        return cost_main(argv[2], atol(argv[3]));
    }
    fprintf(stderr, "usage: owner_test owner DB FD MODE | wire | protocol DIR | noservice DIR | timeouts DIR | stall DIR "
                    "| race DIR N [ROUNDS] | paths DIR | handoff DIR | lifetime DIR | busygone DIR | churn DIR N ROUNDS | readers DIR | cost DIR ITERS\n");
    return 2;
}
