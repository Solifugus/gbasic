/* G-SQL's owner (include/gsql_owner.h, docs/gsql_owner_design.md). The
 * parts:
 *   1. small helpers: time, bodies, where the socket lives
 *   2. connections: their queues, output and cleanup
 *   3. the writer slot and its FIFO
 *   4. cursors
 *   5. answering one request
 *   5b. forked readers: a long read on a core of its own
 *   6. the loop: poll, read, pump, write, timeouts
 *   7. starting and stopping */

#define _POSIX_C_SOURCE 200809L
#include "gsql_owner.h"
#include "lease.h"
#include "platform.h"
#include "serialize_tags.h"
#include "v3.h"
#include "xsort.h"

#include "gsql_sock.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <sys/un.h>
#include <sys/wait.h>
#endif
#include <time.h>
#include <unistd.h>

#define DEFAULT_IDLE_MS 300000u
#define DEFAULT_LINGER_MS 3000u
#define BUSY_WAIT_MS 10000u
#define STARTUP_GRACE_MS 2000u
#define DEFAULT_OUTPUT_LIMIT (4u << 20)
#define MAX_FIELDS 16
#define TIMED_OUT_KEPT 16

/* ==== 1. helpers ========================================================= */

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static int err_set(GsqlError *err, int code, const char *fmt, ...) {
    if (err) {
        va_list ap;
        va_start(ap, fmt);
        err->code = code;
        vsnprintf(err->message, sizeof err->message, fmt, ap);
        va_end(ap);
    }
    return code;
}

/* A request body's fields. Answers the count, or -1 when the body is not a
 * record (an empty body is an empty record). */
static long body_fields(const unsigned char *p, size_t n, V3Field *f) {
    if (n == 0) {
        return 0;
    }
    return v3_record_fields(p, n, f, MAX_FIELDS);
}

static int field_u64(const V3Field *f, long n, const char *name, uint64_t *v) {
    const V3Field *x = v3_field_named(f, n, name);
    return x && v3_read_u64(x->v, x->vlen, v);
}

static char *field_text(const V3Field *f, long n, const char *name) {
    const V3Field *x = v3_field_named(f, n, name);
    return x ? v3_read_text(x->v, x->vlen) : NULL;
}

/* ---- where the socket lives (docs/gsql_owner_design.md §3) ----
 *
 * IN THE DATABASE DIRECTORY, as `db.sock`: whoever can reach the database can
 * reach its owner, which is what two systemd units with their own /tmp, or a
 * service and the person administering it, need (gdash's A1). Two paths to one
 * database meet in one directory, and so at one socket. A local socket's
 * address holds about 108 bytes, so a longer path is reached through a handle
 * on the directory (/proc/self/fd/N/db.sock on Linux, bindat/connectat on
 * FreeBSD); only the address is short, the file is where it says.
 *
 * The RUNTIME DIRECTORY is the fallback, for a filesystem that will not hold a
 * socket file (an SMB share mounted without unix extensions refuses one). An
 * owner that cannot bind in the database directory binds there instead, and a
 * client tries both, the database directory first. */

static const char *g_test_machine;   /* a pretend machine's own socket name */
static int g_test_refuse_dir;        /* behave as a filesystem with no sockets */

void gsql_socket_test_machine(const char *name) { g_test_machine = name && *name ? name : NULL; }
void gsql_socket_test_refuse_dir(int on) { g_test_refuse_dir = on; }

int gsql_socket_path(const char *db, char *out, size_t cap, uint64_t *device, uint64_t *inode,
                     GsqlError *err) {
    struct stat st;
    if (stat(db, &st) != 0) {
        return err_set(err, errno == ENOENT ? GSQL_NOT_FOUND : GSQL_STORAGE,
                       "the database %s cannot be found: %s", db, strerror(errno));
    }
    /* checked, not trusted: an owner believes every client because only this
     * user can reach the socket (§3). The directory is made 0700; one somebody
     * else owns, or can write in, could hold a socket that is not our owner's */
#ifdef _WIN32
    /* the same two questions asked of the ACL, a uid and a mode having no
     * Windows meaning; the identity is the volume and file index */
    unsigned long long dev = 0, ino = 0;
    if (S_ISDIR(st.st_mode)) {
        int t = gs_dir_trust(db, 0);
        if (t == 1) {
            return err_set(err, GSQL_MISUSE, "the database directory %s belongs to another user, so a socket in it "
                           "could be anybody's", db);
        }
        if (t == 2) {
            return err_set(err, GSQL_MISUSE, "the database directory %s can be written by other users, so a socket "
                           "in it could be anybody's; make it yours alone (icacls \"%s\" /inheritance:r /grant:r "
                           "\"%%USERNAME%%:(OI)(CI)F\")", db, db);
        }
    }
    if (gs_dir_identity(db, &dev, &ino) != 0) {
        return err_set(err, GSQL_STORAGE, "the database %s cannot be examined", db);
    }
#else
    if (S_ISDIR(st.st_mode)) {
        if (st.st_uid != getuid()) {
            return err_set(err, GSQL_MISUSE, "the database directory %s belongs to another user (uid %lu), so a "
                           "socket in it could be anybody's", db, (unsigned long)st.st_uid);
        }
        if (st.st_mode & 022) {
            return err_set(err, GSQL_MISUSE, "the database directory %s can be written by other users (mode %03o), "
                           "so a socket in it could be anybody's; chmod 700 it", db, (unsigned)(st.st_mode & 0777));
        }
    }
#endif
    int len = g_test_machine ? snprintf(out, cap, "%s/db.sock.%s", db, g_test_machine)
                             : snprintf(out, cap, "%s/db.sock", db);
    if (len < 0 || (size_t)len >= cap) {
        return err_set(err, GSQL_MISUSE, "the database path %s is too long", db);
    }
#ifdef _WIN32
    *device = (uint64_t)dev;
    *inode = (uint64_t)ino;
#else
    *device = (uint64_t)st.st_dev;
    *inode = (uint64_t)st.st_ino;
#endif
    return GSQL_OK;
}

int gsql_socket_fallback(const char *db, int make, char *out, size_t cap, GsqlError *err) {
    struct stat st;
    if (stat(db, &st) != 0) {
        return err_set(err, errno == ENOENT ? GSQL_NOT_FOUND : GSQL_STORAGE,
                       "the database %s cannot be found: %s", db, strerror(errno));
    }
    char dir[512];
#ifdef _WIN32
    /* Under the user's temporary directory, checked as closely as /tmp's is
     * below, by the ACL (docs/windows_port_status.md §36). NOT under
     * LOCALAPPDATA, where it was: measured 2026-11-13, a socket file made in
     * a direct child of AppData\Local or AppData\Roaming could be bound but
     * not opened afterwards (ERROR_CANT_ACCESS_FILE, 1920), so it could be
     * neither renamed into place nor removed, while one in AppData\Local\Temp
     * or anywhere else in the profile could -- the pattern of the file system
     * redirection Windows applies to packaged apps, which leaves Temp alone.
     * And an MSIX-installed gbasic has its LOCALAPPDATA redirected into its
     * own package, so its owner and an unpackaged client would not have
     * looked in the same place. Made private as mode 0700 makes it, NOT
     * inheriting the parent's entries, which may grant more than this user
     * (a LOCALAPPDATA was measured carrying an AppContainer capability,
     * S-1-15-3-..., with full control). */
    char tdir[MAX_PATH + 1];
    DWORD tn = GetTempPathA(sizeof tdir, tdir);
    if (!tn || tn >= sizeof tdir) {
        return err_set(err, GSQL_STORAGE, "there is no runtime directory: the temporary directory is unknown");
    }
    while (tn > 3 && (tdir[tn - 1] == '\\' || tdir[tn - 1] == '/')) {
        tdir[--tn] = 0;
    }
    snprintf(dir, sizeof dir, "%s/gbasic-run", tdir);
    int made = make ? gsql_io_mkdir(gsql_io_real(), dir) : 0;
    if (made && made != EEXIST) {
        return err_set(err, GSQL_STORAGE, "the runtime directory %s cannot be made: %s", dir, strerror(made));
    }
    DWORD attr = GetFileAttributesA(dir);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return err_set(err, GSQL_NOT_FOUND, "the runtime directory %s cannot be examined", dir);
    }
    if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        return err_set(err, GSQL_MISUSE, "the runtime directory %s is not a directory of its own (a link or a file)", dir);
    }
    int t = gs_dir_trust(dir, 1);
    if (t == 1) {
        return err_set(err, GSQL_MISUSE, "the runtime directory %s belongs to another user, so a socket in it could "
                       "be anybody's", dir);
    }
    if (t == 2) {
        return err_set(err, GSQL_MISUSE, "the runtime directory %s is open to other users, so a socket in it could "
                       "be anybody's", dir);
    }
    unsigned long long dev = 0, ino = 0;
    if (gs_dir_identity(db, &dev, &ino) != 0) {
        return err_set(err, GSQL_STORAGE, "the database %s cannot be examined", db);
    }
    int len = snprintf(out, cap, "%s/gsql-%llx-%llx%s%s.sock", dir, dev, ino, g_test_machine ? "-" : "",
                       g_test_machine ? g_test_machine : "");
    if (len < 0 || (size_t)len >= cap) {
        return err_set(err, GSQL_MISUSE, "the socket path %s is too long", out);
    }
    return GSQL_OK;
#else
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg && *xdg) {
        snprintf(dir, sizeof dir, "%s/gbasic", xdg);
    } else {
        snprintf(dir, sizeof dir, "/tmp/gbasic-%lu", (unsigned long)getuid());
    }
    /* made only by an owner that has to bind there: a client looking for
       one leaves nothing behind */
    if (make && mkdir(dir, 0700) != 0 && errno != EEXIST) {
        return err_set(err, GSQL_STORAGE, "the runtime directory %s cannot be made: %s", dir, strerror(errno));
    }
    /* a directory someone else made in /tmp is the classic attack on the
     * trust above, so this one is checked as closely */
    struct stat d;
    if (lstat(dir, &d) != 0) {
        return err_set(err, errno == ENOENT ? GSQL_NOT_FOUND : GSQL_STORAGE, "the runtime directory %s cannot be examined: %s", dir, strerror(errno));
    }
    if (S_ISLNK(d.st_mode) || !S_ISDIR(d.st_mode)) {
        return err_set(err, GSQL_MISUSE, "the runtime directory %s is not a directory of its own (a symlink or a file)", dir);
    }
    if (d.st_uid != getuid()) {
        return err_set(err, GSQL_MISUSE, "the runtime directory %s belongs to another user (uid %lu), so a socket in it "
                       "could be anybody's", dir, (unsigned long)d.st_uid);
    }
    if (d.st_mode & 077) {
        return err_set(err, GSQL_MISUSE, "the runtime directory %s is open to other users (mode %03o; it must be 0700), "
                       "so a socket in it could be anybody's", dir, (unsigned)(d.st_mode & 0777));
    }
    /* named from the database's identity, since a runtime directory is shared
     * by every database this user has */
    int len = snprintf(out, cap, "%s/gsql-%llx-%llx%s%s.sock", dir, (unsigned long long)st.st_dev,
                       (unsigned long long)st.st_ino, g_test_machine ? "-" : "",
                       g_test_machine ? g_test_machine : "");
    if (len < 0 || (size_t)len >= cap) {
        return err_set(err, GSQL_MISUSE, "the socket path %s is too long", out);
    }
    return GSQL_OK;
#endif
}

/* A short address for `path`: the path itself when it fits, otherwise one
 * through a handle on its directory, left open in *dirfd for the caller to
 * close after the bind or connect. -1 with errno ENAMETOOLONG where neither
 * works. */
static int socket_address(const char *path, struct sockaddr_un *a, int *dirfd) {
    memset(a, 0, sizeof *a);
    a->sun_family = AF_UNIX;
    *dirfd = -1;
    size_t n = strlen(path);
    if (n < sizeof a->sun_path) {
        memcpy(a->sun_path, path, n + 1);
        return 0;
    }
#if defined(__linux__) || defined(__FreeBSD__)
    const char *slash = strrchr(path, '/');
    if (!slash || strlen(slash + 1) + 32 >= sizeof a->sun_path) {
        errno = ENAMETOOLONG;
        return -1;
    }
    char *dir = malloc((size_t)(slash - path) + 2);
    if (!dir) {
        abort();
    }
    memcpy(dir, path, (size_t)(slash - path));
    dir[slash - path] = 0;
    if (!dir[0]) {
        dir[0] = '/', dir[1] = 0;
    }
#ifdef O_PATH
    *dirfd = open(dir, O_PATH | O_DIRECTORY | O_CLOEXEC);
#else
    *dirfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
#endif
    free(dir);
    if (*dirfd < 0) {
        return -1;
    }
#ifdef __linux__
    snprintf(a->sun_path, sizeof a->sun_path, "/proc/self/fd/%d/%s", *dirfd, slash + 1);
#else
    snprintf(a->sun_path, sizeof a->sun_path, "%s", slash + 1);   /* relative to *dirfd: bindat/connectat */
#endif
    return 0;
#else
    errno = ENAMETOOLONG;
    return -1;
#endif
}

static int socket_op(int s, const char *path, int binding) {
    struct sockaddr_un a;
    int dirfd;
    if (socket_address(path, &a, &dirfd) != 0) {
        return -1;
    }
    int rc;
#ifdef __FreeBSD__
    if (dirfd >= 0) {
        rc = binding ? bindat(dirfd, s, (struct sockaddr *)&a, sizeof a)
                     : connectat(dirfd, s, (struct sockaddr *)&a, sizeof a);
    } else
#endif
    rc = binding ? gs_sk_bind(s, (struct sockaddr *)&a, sizeof a) : gs_sk_connect(s, (struct sockaddr *)&a, sizeof a);
    int e = errno;
    if (dirfd >= 0) {
        close(dirfd);
    }
    errno = e;
    return rc;
}

int gsql_socket_connect(const char *path) {
    int s = gs_sk_unix();
    if (s < 0) {
        return -1;
    }
    gs_sk_cloexec(s);
    if (socket_op(s, path, 0) != 0) {
        int e = errno;
        gs_sk_close(s);
        errno = e;
        return -1;
    }
    return s;
}

/* ==== 2. connections ===================================================== */

typedef struct Req {
    struct Req *next;
    unsigned type;
    uint32_t id;
    int cancel_hit;     /* a CANCEL that found its request parked */
    size_t length;
    unsigned char body[];
} Req;

typedef struct Cursor {
    struct Cursor *next;
    uint64_t id;
    void *svc;
    GsTxn *own;         /* an autocommit read's snapshot; NULL inside a transaction */
    uint64_t last_ms;
    struct Reader *reader;   /* a forked reader holds it, and FETCHes go there (§5b) */
} Cursor;

enum { TX_NONE, TX_READ, TX_WRITE, TX_FAILED, TX_TIMED_OUT };

typedef struct {
    int fd;
    int hello;          /* the handshake is done */
    int closing;        /* close once the output is written */
    int dead;           /* closed: freed at the end of the iteration */
    GsqlReader rd;
    GsqlBuf out;
    size_t out_pos;
    Req *head, *tail;
    int tx;
    unsigned depth;     /* BEGINs nested inside the transaction: savepoints in a write one (G8) */
    GsTxn *txn;
    uint64_t tx_ms;     /* the last request inside the transaction */
    char why[300];      /* why a transaction is FAILED or TIMED_OUT */
    Cursor *cursors;
    uint64_t timed_out[TIMED_OUT_KEPT];
    unsigned ntimed;
    int queued;         /* in the writer FIFO */
    /* the head request, a read still folding or collecting: advanced a slice
       a turn by the loop (docs/gsql_slicing_design.md) */
    void *work;
    GsTxn *work_txn;    /* its autocommit snapshot; NULL inside a transaction */
    uint32_t work_id;
    /* a commit's reply waiting for the sync that covers it: nothing more is
       answered on this connection until then, so replies stay in order
       (docs/gsql_group_commit_design.md) */
    int awaiting;
    uint64_t last_commit_ms;   /* when it last committed: it may again (§2) */
    /* the head request is a forked reader's to answer (§5b): its first rows,
       or a FETCH forwarded to it; nothing more is answered here until then */
    struct Reader *wait;
} Conn;

typedef struct {
    Conn *c;            /* NULL once the connection went: the commit stands */
    uint32_t id;
    GsqlBuf frame;      /* the DONE, sent once the sync covers it */
} Pend;

typedef struct {
    const GsEngine *e;
    GsStore *db;
    const GsqlService *svc;
    GsqlOwnerOptions opt;
    int ls;
    Conn **conns;
    size_t nconns, cap;
    Conn *writer;       /* holds BEGIN WRITE */
    Conn **fifo;
    size_t nfifo, fifocap;
    uint64_t next_cursor;
    uint64_t device, inode;
    char sock[4200];
    uint64_t alone_since;   /* when the last connection went; 0 while any is
                               open (gsql_owner_lifetime_design.md §2) */
    int served;             /* a client has ever said HELLO: not a connect alone,
                               since another owner's socket_answers probe
                               connects and closes, and at linger 0 it ended the
                               startup grace before the starter arrived (G20-15) */
    int fenced;             /* another machine took the database (gsql_lease_design.md §5) */
    char fenced_by[200];
    Pend *group;            /* commits made this round, not yet synced */
    size_t ngroup, groupcap;
    int resume;             /* a sync released connections with requests waiting */
    uint64_t group_start_us;   /* when the group's first commit was made */
    uint64_t sync_us[16];      /* the last syncs, timed: the storage, measured */
    unsigned nsync, sync_at;
    struct Reader *readers;    /* forked, and not yet freed (§5b) */
    unsigned nreaders;         /* running: forked and not yet reaped */
    unsigned max_readers;      /* 0: none, every long read sliced here */
} Owner;

static void out_frame(Conn *c, unsigned type, uint32_t id, const GsqlBuf *body) {
    gsql_frame_put(&c->out, type, id, body ? body->bytes : NULL, body ? body->length : 0);
}

/* `position` is where in the SQL text, 1-based; 0 for none, and then the
 * field is absent (§2.2) */
/* ...and `table`, `column` and `constraint`, each only when the refusal is about
 * one (docs/gsql_error_details_design.md): an older client ignores fields it
 * does not read, and an older owner sends none, so this changes nothing for
 * either. */
static void send_error_about(Conn *c, uint32_t id, int code, const char *message, uint32_t position,
                             const GsqlError *about) {
    const char *names[3] = { "table", "column", "constraint" };
    const char *vals[3] = { about ? about->table : "", about ? about->column : "",
                            about ? about->constraint : "" };
    unsigned n = 2 + (position ? 1 : 0) + (about && about->row ? 1 : 0);
    for (int k = 0; k < 3; k++) {
        n += vals[k][0] ? 1 : 0;
    }
    GsqlBuf b = {0};
    v3_w_record(&b, n);
    v3_w_name(&b, "code");
    v3_w_text(&b, gsql_error_name(code));
    v3_w_name(&b, "message");
    v3_w_text(&b, message);
    if (position) {
        v3_w_name(&b, "position");
        v3_w_int(&b, position);
    }
    for (int k = 0; k < 3; k++) {
        if (vals[k][0]) {
            v3_w_name(&b, names[k]);
            v3_w_text(&b, vals[k]);
        }
    }
    if (about && about->row) {
        v3_w_name(&b, "row");
        v3_w_int(&b, about->row);
    }
    out_frame(c, GSQL_M_ERROR, id, &b);
    gsql_buf_free(&b);
}

static void send_error_at(Conn *c, uint32_t id, int code, const char *message, uint32_t position) {
    send_error_about(c, id, code, message, position, NULL);
}

static void send_error(Conn *c, uint32_t id, int code, const char *message) {
    send_error_at(c, id, code, message, 0);
}

static void send_errorf(Conn *c, uint32_t id, int code, const char *fmt, ...) {
    char m[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    send_error(c, id, code, m);
}

static void send_empty(Conn *c, unsigned type, uint32_t id) {
    GsqlBuf b = {0};
    v3_w_record(&b, 0);
    out_frame(c, type, id, &b);
    gsql_buf_free(&b);
}

/* Writes what the socket takes now; the rest waits for POLLOUT. */
static void flush_out(Conn *c) {
    while (c->out_pos < c->out.length) {
        ssize_t w = gs_sk_write(c->fd, c->out.bytes + c->out_pos, c->out.length - c->out_pos);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return;
            }
            c->dead = 1;   /* the client went away: a disconnect */
            return;
        }
        c->out_pos += (size_t)w;
    }
    c->out.length = c->out_pos = 0;
}

static size_t out_backlog(const Conn *c) { return c->out.length - c->out_pos; }

/* ==== 3. the writer slot ================================================= */

static void fifo_remove(Owner *o, Conn *c) {
    for (size_t i = 0; i < o->nfifo; i++) {
        if (o->fifo[i] == c) {
            memmove(o->fifo + i, o->fifo + i + 1, (o->nfifo - i - 1) * sizeof *o->fifo);
            o->nfifo--;
            break;
        }
    }
    c->queued = 0;
}

/* Whether `c` may write now. If not, it waits its turn in the FIFO. */
static int writer_take(Owner *o, Conn *c) {
    if (o->writer == c) {
        return 1;
    }
    if (!o->writer && (o->nfifo == 0 || o->fifo[0] == c)) {
        if (c->queued) {
            fifo_remove(o, c);
        }
        return 1;
    }
    if (!c->queued) {
        if (o->nfifo == o->fifocap) {
            o->fifocap = o->fifocap ? o->fifocap * 2 : 8;
            Conn **g = realloc(o->fifo, o->fifocap * sizeof *g);
            if (!g) {
                abort();
            }
            o->fifo = g;
        }
        o->fifo[o->nfifo++] = c;
        c->queued = 1;
    }
    return 0;
}

/* ==== 4. cursors ========================================================= */

static void reader_let_go(struct Reader *rd);

static void cursor_free(Owner *o, Cursor *k) {
    if (k->reader) {
        reader_let_go(k->reader);
    }
    if (o->svc && o->svc->close && k->svc) {
        o->svc->close(o->svc->ctx, k->svc);
    }
    if (k->own) {
        o->e->abort(k->own);
    }
    free(k);
}

/* Unlinks and frees one cursor. */
static void cursor_drop(Owner *o, Conn *c, Cursor *k) {
    for (Cursor **p = &c->cursors; *p; p = &(*p)->next) {
        if (*p == k) {
            *p = k->next;
            break;
        }
    }
    cursor_free(o, k);
}

/* The cursors opened inside the connection's transaction: they end with it. */
static void cursors_of_txn(Owner *o, Conn *c) {
    Cursor **p = &c->cursors;
    while (*p) {
        /* a reader's cursor is an autocommit read's: its snapshot is the fork */
        if (!(*p)->own && !(*p)->reader) {
            Cursor *k = *p;
            *p = k->next;
            cursor_free(o, k);
        } else {
            p = &(*p)->next;
        }
    }
}

static Cursor *cursor_find(Conn *c, uint64_t id) {
    for (Cursor *k = c->cursors; k; k = k->next) {
        if (k->id == id) {
            return k;
        }
    }
    return NULL;
}

/* Ends the connection's transaction, whatever state it is in. */
static void txn_end(Owner *o, Conn *c) {
    cursors_of_txn(o, c);
    if (c->txn) {
        o->e->abort(c->txn);
        c->txn = NULL;
    }
    if (o->writer == c) {
        o->writer = NULL;
    }
    c->tx = TX_NONE;
    c->depth = 0;
    c->why[0] = 0;
}

static void work_end(Owner *o, Conn *c) {
    if (c->work) {
        if (o->svc && o->svc->close) {
            o->svc->close(o->svc->ctx, c->work);
        }
        if (c->work_txn) {
            o->e->abort(c->work_txn);
        }
        c->work = NULL;
        c->work_txn = NULL;
    }
}

static void conn_cleanup(Owner *o, Conn *c) {
    for (size_t i = 0; i < o->ngroup; i++) {
        if (o->group[i].c == c) {
            o->group[i].c = NULL;   /* its commit stands; only the reply is lost */
        }
    }
    work_end(o, c);   /* before the transaction it may be reading */
    if (c->wait) {
        reader_let_go(c->wait);
        c->wait = NULL;
    }
    txn_end(o, c);
    while (c->cursors) {
        cursor_drop(o, c, c->cursors);
    }
    if (c->queued) {
        fifo_remove(o, c);
    }
    while (c->head) {
        Req *r = c->head;
        c->head = r->next;
        free(r);
    }
    c->tail = NULL;
    gsql_reader_free(&c->rd);
    gsql_buf_free(&c->out);
    if (c->fd >= 0) {
        gs_sk_close(c->fd);
    }
    c->fd = -1;
}

/* ==== 5. answering one request =========================================== */

static void group_add(Owner *o, Conn *c, uint32_t id, size_t mark);

enum { DONE_REQ, PARKED, WORKING };

/* ROWS from a result: cursor (when more remain), more, columns, rows. */
static void send_rows(Owner *o, Conn *c, uint32_t id, GsqlResult *res, GsTxn *own) {
    uint64_t cid = 0;
    if (res->cursor) {
        Cursor *k = calloc(1, sizeof *k);
        if (!k) {
            abort();
        }
        k->id = cid = ++o->next_cursor;
        k->svc = res->cursor;
        k->own = own;
        k->last_ms = now_ms();
        k->next = c->cursors;
        c->cursors = k;
    } else if (own) {
        o->e->abort(own);
    }
    GsqlBuf b = {0};
    size_t n = 2 + (res->columns.length ? 1 : 0) + (cid ? 1 : 0) + (res->warnings.length ? 1 : 0);
    v3_w_record(&b, n);
    if (cid) {
        v3_w_name(&b, "cursor");
        v3_w_int(&b, cid);
    }
    v3_w_name(&b, "more");
    v3_w_bool(&b, cid != 0);
    if (res->columns.length) {
        v3_w_name(&b, "columns");
        v3_put(&b, res->columns.bytes, res->columns.length);
    }
    v3_w_name(&b, "rows");
    if (res->rows.length) {
        v3_put(&b, res->rows.bytes, res->rows.length);
    } else {
        v3_w_array(&b, 0);
    }
    if (res->warnings.length) {
        v3_w_name(&b, "warnings");
        v3_put(&b, res->warnings.bytes, res->warnings.length);
    }
    out_frame(c, GSQL_M_ROWS, id, &b);
    gsql_buf_free(&b);
}

static void send_done(Conn *c, uint32_t id, const GsqlResult *res, int has_commit, uint64_t commit) {
    GsqlBuf b = {0};
    int warned = res && res->warnings.length;
    v3_w_record(&b, (res && res->has_affected ? 1u : 0u) + (has_commit ? 1u : 0u) + (warned ? 1u : 0u));
    if (res && res->has_affected) {
        v3_w_name(&b, "rows");
        v3_w_int(&b, res->affected);
    }
    if (has_commit) {
        v3_w_name(&b, "commit");
        v3_w_int(&b, commit);
    }
    if (warned) {
        v3_w_name(&b, "warnings");
        v3_put(&b, res->warnings.bytes, res->warnings.length);
    }
    out_frame(c, GSQL_M_DONE, id, &b);
    gsql_buf_free(&b);
}

static void result_free(GsqlResult *r) {
    gsql_buf_free(&r->columns);
    gsql_buf_free(&r->rows);
    gsql_buf_free(&r->warnings);
}

/* A transaction that cannot take a statement answers why, and true. */
static int txn_refuses(Conn *c, uint32_t id) {
    if (c->tx == TX_FAILED) {
        send_errorf(c, id, GSQL_FAILED, "%s; the transaction was rolled back, and ROLLBACK acknowledges it", c->why);
        return 1;
    }
    if (c->tx == TX_TIMED_OUT) {
        send_errorf(c, id, GSQL_TIMEOUT, "%s; ROLLBACK acknowledges it", c->why);
        return 1;
    }
    return 0;
}

static void txn_failed(Owner *o, Conn *c, const char *why) {
    /* the engine ended the transaction: everything after it must say so,
     * never carry on outside it (§5.1) */
    cursors_of_txn(o, c);
    if (c->txn) {
        o->e->abort(c->txn);
        c->txn = NULL;
    }
    if (o->writer == c) {
        o->writer = NULL;
    }
    c->tx = TX_FAILED;
    snprintf(c->why, sizeof c->why, "%s", why);
}

static void storage_failed(Owner *o, Conn *c, const char *what) {
    char why[sizeof ((Conn *)0)->why];
    snprintf(why, sizeof why, "an earlier statement failed in the engine (%.200s)", what);
    txn_failed(o, c, why);
}

static int run_query(Owner *o, Conn *c, Req *r, GsqlStatement *sp);
static int reader_start(Owner *o, Conn *c, uint32_t id, void *work, GsTxn *txn);

/* A path's SQL (docs/gsql_paths_design.md §2), its names resolved in the
 * connection's transaction, or in a snapshot of its own taken and dropped at
 * once -- the owner runs nothing between this and the statement, so the
 * statement sees the catalog this saw. The text, as the v3 string a QUERY's
 * `statement` is, in `out`. */
static int path_statement(Owner *o, Conn *c, Req *r, const V3Field *path, GsqlBuf *out, int *uses) {
    if (!o->svc->path) {
        send_error(c, r->id, GSQL_UNSUPPORTED, "this owner's SQL layer reads no paths");
        return 0;
    }
    GsTxn *t = c->tx != TX_NONE ? c->txn : NULL;
    int own = !t;
    if (own) {
        int rc = o->e->begin_read(o->db, &t);
        if (rc) {
            send_errorf(c, r->id, GSQL_STORAGE, "a snapshot could not be taken: the engine answered %s",
                        gs_status_name(rc));
            return 0;
        }
    }
    GsqlBuf sql = {0};
    GsqlError err = { GSQL_OK, "", 0, 0, "", "", "", 0 };
    int rc = o->svc->path(o->e, t, path->v, path->vlen, &sql, uses, &err);
    if (own) {
        o->e->abort(t);
    }
    if (rc != GSQL_OK) {
        gsql_buf_free(&sql);
        send_error_about(c, r->id, rc, err.message, 0, &err);
        return 0;
    }
    v3_w_text(out, (const char *)sql.bytes);
    gsql_buf_free(&sql);
    return 1;
}

static int do_query(Owner *o, Conn *c, Req *r) {
    V3Field f[MAX_FIELDS];
    long nf = body_fields(r->body, r->length, f);
    const V3Field *stmt = nf >= 0 ? v3_field_named(f, nf, "statement") : NULL;
    const V3Field *path = nf >= 0 && !stmt ? v3_field_named(f, nf, "path") : NULL;
    if (!stmt && !path) {
        send_error(c, r->id, GSQL_PROTOCOL, "a QUERY needs a `statement` field");
        return DONE_REQ;
    }
    if (!o->svc) {
        send_error(c, r->id, GSQL_UNSUPPORTED, "this owner has no SQL layer: the statement cannot be run");
        return DONE_REQ;
    }
    if (txn_refuses(c, r->id)) {
        return DONE_REQ;
    }
    GsqlStatement s;
    memset(&s, 0, sizeof s);
    GsqlBuf compiled = {0};
    int uses = 1;
    if (path) {
        if (!path_statement(o, c, r, path, &compiled, &uses)) {
            return DONE_REQ;
        }
        s.statement = compiled.bytes;
        s.statement_length = compiled.length;
    } else {
        s.statement = stmt->v;
        s.statement_length = stmt->vlen;
    }
    const V3Field *x = v3_field_named(f, nf, "parameters");
    if (x && uses) {
        s.parameters = x->v;
        s.parameters_length = x->vlen;
    }
    x = v3_field_named(f, nf, "principal");
    if (x) {
        s.principal = x->v;
        s.principal_length = x->vlen;
    }
    uint64_t batch = 0;
    s.batch = field_u64(f, nf, "batch", &batch) && batch > 0 ? (batch > UINT32_MAX ? UINT32_MAX : (uint32_t)batch) : 100;
    uint64_t rounds = 0;
    s.max_recursion = field_u64(f, nf, "max_recursion", &rounds) ? rounds : 0;
    uint64_t ef = 0;
    s.ef_search = field_u64(f, nf, "ef_search", &ef) && ef <= 1000 ? (uint32_t)ef : 0;
    const V3Field *dx = v3_field_named(f, nf, "describe");
    s.describe = 0;
    if (dx && !v3_read_bool(dx->v, dx->vlen, &s.describe)) {
        s.describe = 0;
    }
    int done = run_query(o, c, r, &s);
    gsql_buf_free(&compiled);
    return done;
}

static int run_query(Owner *o, Conn *c, Req *r, GsqlStatement *sp) {
    GsqlStatement s = *sp;
    GsqlError err = { GSQL_OK, "", 0, 0, "", "", "", 0 };
    int w = o->svc->writes(o->svc->ctx, &s, &err);
    /* a statement only described runs nothing, so it writes nothing: it
       takes no writer slot and is allowed in a read transaction */
    if (s.describe && w > 0) {
        w = 0;
    }
    /* a read may be answered `working`, and is then advanced a slice a turn,
       so a long one does not hold up every other connection */
    s.sliced = w == 0 && o->svc->resume != NULL;
    if (w < 0) {
        send_error_about(c, r->id, err.code ? err.code : GSQL_PROTOCOL, err.message, err.position, &err);
        return DONE_REQ;
    }
    if (w && c->tx == TX_READ) {
        send_error(c, r->id, GSQL_READ_ONLY, "the statement writes, and this transaction began READ");
        return DONE_REQ;
    }
    GsTxn *t = c->txn;
    int auto_write = 0;
    if (c->tx == TX_NONE) {
        if (w) {
            if (!writer_take(o, c)) {
                return PARKED;
            }
            int rc = o->e->begin_write(o->db, &t);
            if (rc) {
                send_errorf(c, r->id, GSQL_STORAGE, "a write transaction could not begin: the engine answered %s",
                            gs_status_name(rc));
                return DONE_REQ;
            }
            auto_write = 1;
            /* its transaction ends with the statement, so a cursor could not
             * outlive it: every row comes back in one batch */
            s.batch = UINT32_MAX;
        } else {
            int rc = o->e->begin_read(o->db, &t);
            if (rc) {
                send_errorf(c, r->id, GSQL_STORAGE, "a snapshot could not be taken: the engine answered %s",
                            gs_status_name(rc));
                return DONE_REQ;
            }
        }
    }
    /* A STATEMENT IS ATOMIC INSIDE A TRANSACTION TOO (G8): a writing one
     * runs under a savepoint of its own, so one refused part way -- row 5 of
     * an UPDATE meeting a duplicate after rows 1 to 4 changed -- is undone
     * alone and the transaction goes on, as one refused before it wrote
     * anything always did. Without savepoints the only undo was the whole
     * transaction, so it FAILED (gsql_sql_design.md §4). */
    int stmt_mark = 0;
    if (w && c->tx == TX_WRITE && o->e->savepoint && o->e->savepoint(t) == GS_OK) {
        stmt_mark = 1;
    }
    GsqlResult res;
    memset(&res, 0, sizeof res);
    int rc = o->svc->run(o->svc->ctx, o->e, t, &s, &res, &err);
    if (stmt_mark && rc == GSQL_OK) {
        o->e->release_savepoint(t);
    }
    if (rc != GSQL_OK) {
        int undone = 0;
        if (stmt_mark && rc != GSQL_STORAGE) {
            undone = o->e->rollback_savepoint(t) == GS_OK;
        } else if (stmt_mark) {
            o->e->release_savepoint(t);
        }
        if (c->tx == TX_NONE) {
            if (res.cursor && o->svc->close) {
                o->svc->close(o->svc->ctx, res.cursor);
            }
            o->e->abort(t);
        } else if (rc == GSQL_STORAGE) {
            storage_failed(o, c, err.message);
        } else if (res.failed_part_way && !undone) {
            /* it changed rows before it failed, and its savepoint could not
             * undo them: only the whole transaction can */
            char why[sizeof c->why];
            snprintf(why, sizeof why, "an earlier statement failed part way, after changing rows (%.200s)", err.message);
            txn_failed(o, c, why);
        }
        send_error_about(c, r->id, rc, err.message, err.position, &err);
        result_free(&res);
        return DONE_REQ;
    }
    if (res.working) {
        /* still working after its first slice: an autocommit read goes on in
           a reader of its own, whose snapshot is the fork (§5b); one inside a
           transaction, or past the readers' cap, is sliced here */
        if (c->tx == TX_NONE && reader_start(o, c, r->id, res.cursor, t)) {
            result_free(&res);
            return WORKING;
        }
        c->work = res.cursor;
        c->work_txn = c->tx == TX_NONE ? t : NULL;
        c->work_id = r->id;
        result_free(&res);
        return WORKING;
    }
    if (auto_write) {
        if (res.cursor && o->svc->close) {
            o->svc->close(o->svc->ctx, res.cursor);
            res.cursor = NULL;
        }
        uint64_t id = 0;
        /* a reply carrying rows is synced at once; a DONE joins the round's
           group (docs/gsql_group_commit_design.md) */
        int crc = o->e->commit(t, res.has_rows, &id);
        if (crc) {
            send_errorf(c, r->id, GSQL_STORAGE, "the commit failed: the engine answered %s, and nothing was written",
                        gs_status_name(crc));
        } else if (res.has_rows) {
            send_rows(o, c, r->id, &res, NULL);
        } else {
            size_t mark = c->out.length;
            send_done(c, r->id, &res, 1, id);
            group_add(o, c, r->id, mark);
        }
    } else if (res.has_rows) {
        send_rows(o, c, r->id, &res, c->tx == TX_NONE ? t : NULL);
    } else {
        if (c->tx == TX_NONE) {
            o->e->abort(t);
        }
        send_done(c, r->id, &res, 0, 0);
    }
    result_free(&res);
    return DONE_REQ;
}

static int cursor_id(Conn *c, Req *r, uint64_t *id, uint64_t *count) {
    V3Field f[MAX_FIELDS];
    long nf = body_fields(r->body, r->length, f);
    if (nf < 0 || !field_u64(f, nf, "cursor", id)) {
        send_errorf(c, r->id, GSQL_PROTOCOL, "a %s needs a `cursor` field holding its id", gsql_msg_name((int)r->type));
        return 0;
    }
    if (count && !field_u64(f, nf, "count", count)) {
        *count = 100;
    }
    return 1;
}

static int cursor_missing(Conn *c, uint32_t req, uint64_t id) {
    for (unsigned i = 0; i < c->ntimed && i < TIMED_OUT_KEPT; i++) {
        if (c->timed_out[i] == id) {
            send_errorf(c, req, GSQL_TIMEOUT, "cursor %llu was closed after being idle past the timeout, "
                        "since its snapshot keeps replaced files from being deleted", (unsigned long long)id);
            return DONE_REQ;
        }
    }
    send_errorf(c, req, GSQL_NOT_FOUND, "there is no cursor %llu on this connection", (unsigned long long)id);
    return DONE_REQ;
}

static int reader_fetch(Owner *o, Conn *c, Req *r, Cursor *k);

static int do_fetch(Owner *o, Conn *c, Req *r) {
    uint64_t id, count;
    if (!cursor_id(c, r, &id, &count)) {
        return DONE_REQ;
    }
    Cursor *k = cursor_find(c, id);
    if (!k) {
        return cursor_missing(c, r->id, id);
    }
    if (k->reader) {
        return reader_fetch(o, c, r, k);
    }
    GsqlResult res;
    memset(&res, 0, sizeof res);
    res.cursor = k->svc;
    GsqlError err = { GSQL_OK, "", 0, 0, "", "", "", 0 };
    int rc = o->svc->fetch(o->svc->ctx, k->svc, count == 0 ? 1 : (count > UINT32_MAX ? UINT32_MAX : (uint32_t)count),
                           &res, &err);
    if (rc != GSQL_OK) {
        /* a failed fetch ends the cursor, never the transaction; a service
           that ended it already says so by clearing res.cursor, and closing it
           again would free it twice (found by a DUMP TO refused part way) */
        if (!res.cursor) {
            k->svc = NULL;
        }
        cursor_drop(o, c, k);
        send_error(c, r->id, rc, err.message);
        result_free(&res);
        return DONE_REQ;
    }
    k->last_ms = now_ms();
    GsqlBuf b = {0};
    int more = res.cursor != NULL;
    v3_w_record(&b, more ? 3 : 2);
    if (more) {
        v3_w_name(&b, "cursor");
        v3_w_int(&b, id);
    }
    v3_w_name(&b, "more");
    v3_w_bool(&b, more);
    v3_w_name(&b, "rows");
    if (res.rows.length) {
        v3_put(&b, res.rows.bytes, res.rows.length);
    } else {
        v3_w_array(&b, 0);
    }
    out_frame(c, GSQL_M_ROWS, r->id, &b);
    gsql_buf_free(&b);
    if (!more) {
        k->svc = NULL;     /* the service ended it */
        cursor_drop(o, c, k);
    }
    result_free(&res);
    return DONE_REQ;
}

static int do_begin(Owner *o, Conn *c, Req *r) {
    if (txn_refuses(c, r->id)) {
        return DONE_REQ;
    }
    V3Field f[MAX_FIELDS];
    long nf = body_fields(r->body, r->length, f);
    char *mode = nf >= 0 ? field_text(f, nf, "mode") : NULL;
    int write = mode && strcmp(mode, "write") == 0;
    if (!mode || (!write && strcmp(mode, "read") != 0)) {
        send_errorf(c, r->id, GSQL_PROTOCOL, "BEGIN needs `mode`, \"read\" or \"write\"%s%s%s",
                    mode ? " (got \"" : "", mode ? mode : "", mode ? "\")" : "");
        free(mode);
        return DONE_REQ;
    }
    free(mode);
    if (c->tx != TX_NONE) {
        /* A BEGIN INSIDE A TRANSACTION NESTS (gap G8): in a write one it is a
         * savepoint, so the matching COMMIT keeps what was done since and the
         * matching ROLLBACK undoes only that. A unit of work written as
         * begin ... commit is then one unit whether it runs alone or inside a
         * caller's transaction. A read one nests with nothing to undo; it
         * cannot become a write one. */
        if (write && c->tx == TX_READ) {
            send_error(c, r->id, GSQL_READ_ONLY,
                       "a write BEGIN inside a transaction that began READ; a read transaction cannot start writing");
            return DONE_REQ;
        }
        if (c->tx == TX_WRITE) {
            int rc = o->e->savepoint ? o->e->savepoint(c->txn) : GS_MISUSE;
            if (rc) {
                send_errorf(c, r->id, GSQL_STORAGE, "a nested BEGIN could not take a savepoint: the engine answered %s",
                            gs_status_name(rc));
                return DONE_REQ;
            }
        }
        c->depth++;
        send_done(c, r->id, NULL, 0, 0);
        return DONE_REQ;
    }
    int rc;
    if (write) {
        if (!writer_take(o, c)) {
            return PARKED;
        }
        rc = o->e->begin_write(o->db, &c->txn);
    } else {
        rc = o->e->begin_read(o->db, &c->txn);
    }
    if (rc) {
        c->txn = NULL;
        send_errorf(c, r->id, GSQL_STORAGE, "BEGIN %s failed: the engine answered %s", write ? "WRITE" : "READ",
                    gs_status_name(rc));
        return DONE_REQ;
    }
    if (write) {
        o->writer = c;
    }
    c->tx = write ? TX_WRITE : TX_READ;
    c->tx_ms = now_ms();
    send_done(c, r->id, NULL, 0, 0);
    return DONE_REQ;
}

static uint64_t mono_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static void sync_sample(Owner *o, uint64_t us) {
    o->sync_us[o->sync_at] = us;
    o->sync_at = (o->sync_at + 1) % 16;
    if (o->nsync < 16) {
        o->nsync++;
    }
}

/* How long a group may wait for more commits: a quarter of a sync, measured
 * on this storage, so waiting costs a fraction of what it saves. 0 before
 * anything has been measured. */
static uint64_t gather_bound_us(const Owner *o) {
    if (!o->nsync) {
        return 0;
    }
    uint64_t v[16];
    memcpy(v, o->sync_us, o->nsync * sizeof *v);
    for (unsigned i = 1; i < o->nsync; i++) {
        for (unsigned j = i; j > 0 && v[j - 1] > v[j]; j--) {
            uint64_t t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
    }
    uint64_t b = v[o->nsync / 2] / 4;
    return b > 2000 ? 2000 : b;
}

/* Whether the group should wait for more: only while a connection that has
 * committed in the last second could commit again, and only within the
 * bound. Alone, nothing waits. Answers the microseconds left, or 0. */
static uint64_t group_gather(Owner *o) {
    uint64_t bound = gather_bound_us(o), now = now_ms();
    uint64_t age = mono_us() - o->group_start_us;
    if (age >= bound) {
        return 0;
    }
    for (size_t i = 0; i < o->nconns; i++) {
        Conn *c = o->conns[i];
        if (!c->dead && !c->awaiting && c->last_commit_ms && now - c->last_commit_ms < 1000) {
            return bound - age;
        }
    }
    return 0;
}

/* A commit made without a sync: its DONE, already written into the
 * connection's output, is taken back out and kept until group_sync. */
static void group_add(Owner *o, Conn *c, uint32_t id, size_t mark) {
    if (o->ngroup == o->groupcap) {
        o->groupcap = o->groupcap ? o->groupcap * 2 : 16;
        Pend *g = realloc(o->group, o->groupcap * sizeof *g);
        if (!g) {
            abort();
        }
        o->group = g;
    }
    if (!o->ngroup) {
        o->group_start_us = mono_us();
    }
    c->last_commit_ms = now_ms();
    Pend *p = &o->group[o->ngroup++];
    memset(p, 0, sizeof *p);
    p->c = c;
    p->id = id;
    v3_put(&p->frame, c->out.bytes + mark, c->out.length - mark);
    c->out.length = mark;
    c->awaiting = 1;
}

/* One sync for every commit made this round, then their replies; a sync
 * that fails fails all of them (§3). */
static void group_sync(Owner *o) {
    if (!o->ngroup) {
        return;
    }
    uint64_t t0 = mono_us();
    int rc = o->e->sync(o->db, NULL);
    sync_sample(o, mono_us() - t0);
    for (size_t i = 0; i < o->ngroup; i++) {
        Pend *p = &o->group[i];
        if (p->c && !p->c->dead) {
            if (rc == GS_OK) {
                v3_put(&p->c->out, p->frame.bytes, p->frame.length);
            } else {
                send_errorf(p->c, p->id, GSQL_STORAGE,
                            "the commit could not be made durable: the engine answered %s, so whether it "
                            "survives a crash is unknown", gs_status_name(rc));
            }
            p->c->awaiting = 0;
            if (p->c->head) {
                o->resume = 1;
            }
        }
        gsql_buf_free(&p->frame);
    }
    o->ngroup = 0;
}

static int do_commit(Owner *o, Conn *c, Req *r) {
    if (c->tx == TX_NONE) {
        send_error(c, r->id, GSQL_STATE, "COMMIT with no transaction open");
        return DONE_REQ;
    }
    if (c->tx == TX_FAILED || c->tx == TX_TIMED_OUT) {
        /* COMMIT ends it, as PostgreSQL's does, and says it was rolled back */
        txn_refuses(c, r->id);
        txn_end(o, c);
        return DONE_REQ;
    }
    if (c->depth > 0) {
        /* the matching COMMIT of a nested BEGIN: keep what it did, inside
         * the transaction, which goes on */
        int rc = c->tx == TX_WRITE ? o->e->release_savepoint(c->txn) : GS_OK;
        c->depth--;
        if (rc) {
            storage_failed(o, c, gs_status_name(rc));
            txn_refuses(c, r->id);
            return DONE_REQ;
        }
        send_done(c, r->id, NULL, 0, 0);
        return DONE_REQ;
    }
    cursors_of_txn(o, c);
    if (c->tx == TX_READ) {
        txn_end(o, c);
        send_done(c, r->id, NULL, 0, 0);
        return DONE_REQ;
    }
    uint64_t id = 0;
    int rc = o->e->commit(c->txn, 0, &id);
    c->txn = NULL;   /* commit ends the transaction whatever it answers */
    txn_end(o, c);
    if (rc) {
        send_errorf(c, r->id, GSQL_STORAGE, "the commit failed: the engine answered %s, and nothing was written",
                    gs_status_name(rc));
    } else {
        size_t mark = c->out.length;
        send_done(c, r->id, NULL, 1, id);
        group_add(o, c, r->id, mark);
    }
    return DONE_REQ;
}

static int do_hello(Owner *o, Conn *c, Req *r) {
    V3Field f[MAX_FIELDS];
    long nf = body_fields(r->body, r->length, f);
    uint64_t major = 0, minor = 0;
    if (nf < 0 || !field_u64(f, nf, "major", &major) || !field_u64(f, nf, "minor", &minor)) {
        GsqlBuf b = {0};
        v3_w_record(&b, 2);
        v3_w_name(&b, "code");
        v3_w_text(&b, "PROTOCOL");
        v3_w_name(&b, "message");
        v3_w_text(&b, "HELLO needs `major` and `minor`, the protocol version the client speaks");
        out_frame(c, GSQL_M_REFUSED, r->id, &b);
        gsql_buf_free(&b);
        c->closing = 1;
        return DONE_REQ;
    }
    if (major != GSQL_PROTO_MAJOR) {
        char m[200];
        snprintf(m, sizeof m, "the client speaks protocol %llu.%llu and this owner speaks %d.%d; the major versions "
                 "must match", (unsigned long long)major, (unsigned long long)minor, GSQL_PROTO_MAJOR, GSQL_PROTO_MINOR);
        GsqlBuf b = {0};
        v3_w_record(&b, 2);
        v3_w_name(&b, "code");
        v3_w_text(&b, "VERSION");
        v3_w_name(&b, "message");
        v3_w_text(&b, m);
        out_frame(c, GSQL_M_REFUSED, r->id, &b);
        gsql_buf_free(&b);
        c->closing = 1;
        return DONE_REQ;
    }
    c->hello = 1;
    o->served = 1;
    GsqlBuf b = {0};
    v3_w_record(&b, 6);
    v3_w_name(&b, "major");
    v3_w_int(&b, GSQL_PROTO_MAJOR);
    v3_w_name(&b, "minor");
    v3_w_int(&b, GSQL_PROTO_MINOR);
    v3_w_name(&b, "pid");
    v3_w_int(&b, (uint64_t)getpid());
    v3_w_name(&b, "device");
    v3_w_int(&b, o->device);
    v3_w_name(&b, "inode");
    v3_w_int(&b, o->inode);
    v3_w_name(&b, "format");
    v3_w_int(&b, 1);
    out_frame(c, GSQL_M_WELCOME, r->id, &b);
    gsql_buf_free(&b);
    return DONE_REQ;
}

static int handle(Owner *o, Conn *c, Req *r) {
    if (!c->hello) {
        if (r->type == GSQL_M_HELLO) {
            return do_hello(o, c, r);
        }
        GsqlBuf b = {0};
        v3_w_record(&b, 2);
        v3_w_name(&b, "code");
        v3_w_text(&b, "PROTOCOL");
        v3_w_name(&b, "message");
        char m[160];
        snprintf(m, sizeof m, "the first message must be HELLO, and this was %s", gsql_msg_name((int)r->type));
        v3_w_text(&b, m);
        out_frame(c, GSQL_M_REFUSED, r->id, &b);
        gsql_buf_free(&b);
        c->closing = 1;
        return DONE_REQ;
    }
    if (c->tx != TX_NONE) {
        c->tx_ms = now_ms();
    }
    switch (r->type) {
    case GSQL_M_PING:
        send_empty(c, GSQL_M_PONG, r->id);
        return DONE_REQ;
    case GSQL_M_BYE:
        c->closing = 1;
        return DONE_REQ;
    case GSQL_M_BEGIN:
        return do_begin(o, c, r);
    case GSQL_M_COMMIT:
        return do_commit(o, c, r);
    case GSQL_M_ROLLBACK:
        if (c->tx == TX_NONE) {
            send_error(c, r->id, GSQL_STATE, "ROLLBACK with no transaction open");
        } else if (c->depth > 0 && c->tx == TX_WRITE) {
            /* the matching ROLLBACK of a nested BEGIN: undo what it did and
             * nothing before. The transaction's cursors close, since a
             * cursor may be reading a table the savepoint did not know */
            cursors_of_txn(o, c);
            int rc = o->e->rollback_savepoint(c->txn);
            c->depth--;
            if (rc == GS_TOO_LARGE) {
                txn_failed(o, c, "the work since the nested BEGIN was too large to undo by itself (its old rows "
                                 "outgrew the bound kept for them), so the whole transaction was rolled back");
                txn_refuses(c, r->id);
            } else if (rc) {
                storage_failed(o, c, gs_status_name(rc));
                txn_refuses(c, r->id);
            } else {
                send_done(c, r->id, NULL, 0, 0);
            }
        } else if (c->depth > 0 && c->tx == TX_READ) {
            c->depth--;
            send_done(c, r->id, NULL, 0, 0);
        } else {
            /* the outermost ROLLBACK, or one of a FAILED or TIMED OUT
             * transaction at any depth: the engine's transaction is gone,
             * so every level of it goes */
            txn_end(o, c);
            send_done(c, r->id, NULL, 0, 0);
        }
        return DONE_REQ;
    case GSQL_M_QUERY:
        return do_query(o, c, r);
    case GSQL_M_FETCH:
        return do_fetch(o, c, r);
    case GSQL_M_CLOSE: {
        uint64_t id;
        if (!cursor_id(c, r, &id, NULL)) {
            return DONE_REQ;
        }
        Cursor *k = cursor_find(c, id);
        if (!k) {
            return cursor_missing(c, r->id, id);
        }
        cursor_drop(o, c, k);
        send_done(c, r->id, NULL, 0, 0);
        return DONE_REQ;
    }
    case GSQL_M_PREPARE: {
        if (!o->svc || !o->svc->prepare) {
            send_error(c, r->id, GSQL_UNSUPPORTED, o->svc ? "this owner's service does not prepare statements"
                                                         : "this owner has no SQL layer: nothing can be prepared");
            return DONE_REQ;
        }
        V3Field f[MAX_FIELDS];
        long nf = body_fields(r->body, r->length, f);
        const V3Field *x = nf >= 0 ? v3_field_named(f, nf, "statement") : NULL;
        if (!x) {
            send_error(c, r->id, GSQL_PROTOCOL, "a PREPARE needs a `statement` field");
            return DONE_REQ;
        }
        GsqlStatement s;
        memset(&s, 0, sizeof s);
        s.statement = x->v;
        s.statement_length = x->vlen;
        s.batch = 1;
        GsqlBuf d = {0};
        GsqlError err = { GSQL_OK, "", 0, 0, "", "", "", 0 };
        int rc = o->svc->prepare(o->svc->ctx, &s, &d, &err);
        if (rc) {
            send_error_about(c, r->id, rc, err.message, err.position, &err);
        } else {
            GsqlBuf b = {0};
            v3_w_record(&b, 1);
            v3_w_name(&b, "description");
            v3_put(&b, d.bytes, d.length);
            out_frame(c, GSQL_M_PREPARED, r->id, &b);
            gsql_buf_free(&b);
        }
        gsql_buf_free(&d);
        return DONE_REQ;
    }
    case GSQL_M_CANCEL: {
        GsqlBuf b = {0};
        v3_w_record(&b, 1);
        v3_w_name(&b, "cancelled");
        v3_w_bool(&b, r->cancel_hit);
        out_frame(c, GSQL_M_DONE, r->id, &b);
        gsql_buf_free(&b);
        return DONE_REQ;
    }
    case GSQL_M_HELLO:
        send_error(c, r->id, GSQL_STATE, "HELLO was already answered on this connection");
        return DONE_REQ;
    default:
        send_errorf(c, r->id, GSQL_PROTOCOL, "%s (type %u) is not a request a client sends",
                    gsql_msg_name((int)r->type), r->type);
        return DONE_REQ;
    }
}

/* Answers a connection's requests in order until one parks. Answers whether
 * any was answered. */
static int process(Owner *o, Conn *c) {
    int progress = 0;
    while (c->head && !c->closing && !c->dead && !c->work && !c->wait && !c->awaiting) {
        Req *r = c->head;
        if (handle(o, c, r) != DONE_REQ) {
            break;   /* parked, or working: its turn comes again */
        }
        c->head = r->next;
        if (!c->head) {
            c->tail = NULL;
        }
        free(r);
        progress = 1;
    }
    return progress;
}

/* A working request's next slice. Answers 1 when it finished, answered or
 * refused, and its request is done. */
static int work_step(Owner *o, Conn *c) {
    GsqlResult res;
    memset(&res, 0, sizeof res);
    GsqlError err = { GSQL_OK, "", 0, 0, "", "", "", 0 };
    int rc = o->svc->resume(o->svc->ctx, c->work, 0, &res, &err);
    if (rc == GSQL_OK && res.working) {
        c->work = res.cursor;
        result_free(&res);
        return 0;
    }
    GsTxn *own = c->work_txn;
    uint32_t id = c->work_id;
    c->work = NULL;
    c->work_txn = NULL;
    if (rc != GSQL_OK) {
        if (own) {
            o->e->abort(own);
        } else if (rc == GSQL_STORAGE) {
            storage_failed(o, c, err.message);
        }
        send_error_about(c, id, rc, err.message, err.position, &err);
    } else {
        send_rows(o, c, id, &res, own);
    }
    result_free(&res);
    Req *r = c->head;
    if (r) {
        c->head = r->next;
        if (!c->head) {
            c->tail = NULL;
        }
        free(r);
    }
    return 1;
}

/* ==== 5b. forked readers (docs/gsql_parallel_readers_design.md §4) ======
 *
 * The owner is one thread, and gBASIC evaluates SQL's operators, so a long
 * read cannot run beside the owner in a thread. It runs in a PROCESS: a read
 * still working after its first slice is forked, and the child, a copy of the
 * owner at that instant, holds the read's snapshot with no snapshot machinery
 * at all. It finishes the read on a core of its own and answers through the
 * owner, which relays each answer on the client's connection as if it had
 * computed it; the client cannot tell. A cursor the read leaves stays in the
 * child, and the owner forwards its FETCHes there.
 *
 * What keeps it safe:
 *   - the child's storage refuses every write (the engine's `reader`), so a
 *     write there is a refusal, not a damaged database;
 *   - the owner holds its own paused copy of the read and its snapshot until
 *     the child is reaped, so no file the child may read is deleted;
 *   - the child dies with the owner (gb_arm_parent_death), and a child that
 *     dies is a LOST read for its one client, never the owner's problem. */

static int g_signal_pipe[2];
static int nonblock(int fd);

typedef struct Reader {
    struct Reader *next;
    pid_t pid;
    int fd;             /* the owner's end of the pair; -1 once reaped */
    GsqlReader in;      /* its answers, as frames */
    GsqlBuf out;        /* FETCHes forwarded to it, not yet written */
    size_t out_pos;
    Conn *c;            /* whose read it answers; NULL once nobody waits on it */
    uint64_t cursor;    /* the cursor id it answers for, reserved at the fork */
    void *work;         /* the owner's copy of the read, paused at the fork, */
    GsTxn *txn;         /* and its snapshot: held until the reader is reaped */
} Reader;

#ifndef _WIN32   /* its callers are POSIX only */
static void reader_note(Owner *o, const char *fmt, ...) {
    if (!o->opt.reader_log) {
        return;
    }
    FILE *f = fopen(o->opt.reader_log, "a");
    if (!f) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}
#endif

/* Nobody waits on it any more: a reader still answering is killed. Reaped
 * when its end of the pair closes. */
static void reader_let_go(Reader *rd) {
    if (rd->c && rd->fd >= 0) {
#ifndef _WIN32
        kill(rd->pid, SIGKILL);
#endif
    }
    rd->c = NULL;
}

static Cursor *reader_cursor(Conn *c, const Reader *rd) {
    for (Cursor *k = c->cursors; k; k = k->next) {
        if (k->reader == rd) {
            return k;
        }
    }
    return NULL;
}

/* The head request is answered: the next may go. */
static void head_done(Conn *c) {
    Req *r = c->head;
    if (r) {
        c->head = r->next;
        if (!c->head) {
            c->tail = NULL;
        }
        free(r);
    }
}

/* Writes what the pair takes now; the rest waits for POLLOUT. */
static void reader_flush(Reader *rd) {
    while (rd->fd >= 0 && rd->out_pos < rd->out.length) {
        ssize_t w = write(rd->fd, rd->out.bytes + rd->out_pos, rd->out.length - rd->out_pos);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;   /* full, or gone: its end closing says which */
        }
        rd->out_pos += (size_t)w;
    }
    if (rd->out_pos == rd->out.length) {
        rd->out.length = rd->out_pos = 0;
    }
}

/* The child: it never returns. Everything it answers goes to `fd`, as the
 * frames the owner would have sent, and it exits once its cursor ends or the
 * owner closes the pair. Nothing is freed: the process ends with _exit, and
 * freeing a snapshot could try to delete files it no longer needs, which is
 * a write. */
#ifndef _WIN32   /* a forked reader: POSIX only (gsql_windows_design.md §6) */
static void reader_main(Owner *o, int fd, pid_t parent, uint32_t id, uint64_t cid, void *work) {
    gb_arm_parent_death();
    signal(SIGTERM, SIG_DFL);
    alarm(0);
    if (getppid() != parent) {
        _exit(1);   /* the owner died before the arming landed */
    }
    /* none of these are the reader's to serve or to hold open */
    if (o->ls >= 0) {
        close(o->ls);
    }
    close(g_signal_pipe[0]);
    close(g_signal_pipe[1]);
    for (size_t i = 0; i < o->nconns; i++) {
        if (o->conns[i]->fd >= 0) {
            close(o->conns[i]->fd);
        }
    }
    for (Reader *rd = o->readers; rd; rd = rd->next) {
        if (rd->fd >= 0) {
            close(rd->fd);
        }
    }
    Conn pc;
    memset(&pc, 0, sizeof pc);
    pc.fd = fd;
    pc.hello = 1;
    int rc = o->e->reader(o->db);
    if (rc) {
        send_errorf(&pc, id, GSQL_STORAGE, "a reader could not make its storage read-only: the engine answered %s",
                    gs_status_name(rc));
        flush_out(&pc);
        _exit(0);
    }
    if (o->opt.reader_test_write) {
        /* the tripwire, exercised: a write from here must be refused */
        GsTxn *w = NULL;
        rc = o->e->begin_write(o->db, &w);
        if (!rc) {
            const char *name = "planted";
            GsBytes tree = { (const unsigned char *)name, strlen(name) };
            rc = o->e->tree_create(w, tree);
            uint64_t ignored = 0;
            if (!rc) {
                rc = o->e->commit(w, 1, &ignored);
            }
        }
        send_errorf(&pc, id, GSQL_STORAGE, "a reader's planted write was answered %s", gs_status_name(rc));
        flush_out(&pc);
        _exit(0);
    }
    GsqlResult res;
    GsqlError err = { GSQL_OK, "", 0, 0, "", "", "", 0 };
    for (;;) {
        /* nobody shares this process's turn: the rest of the read at once */
        memset(&res, 0, sizeof res);
        rc = o->svc->resume(o->svc->ctx, work, UINT64_MAX, &res, &err);
        if (rc != GSQL_OK || !res.working) {
            break;
        }
        work = res.cursor;
        result_free(&res);
    }
    if (rc != GSQL_OK) {
        send_error_about(&pc, id, rc, err.message, err.position, &err);
        flush_out(&pc);
        _exit(0);
    }
    o->next_cursor = cid - 1;   /* so the cursor is the one the owner reserved */
    if (res.has_rows) {
        send_rows(o, &pc, id, &res, NULL);
    } else {
        send_done(&pc, id, &res, 0, 0);   /* as run_query answers a read with no rows */
    }
    flush_out(&pc);
    GsqlReader in;
    memset(&in, 0, sizeof in);
    unsigned char buf[65536];
    while (pc.cursors && !pc.dead) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            _exit(0);   /* the owner let it go */
        }
        gsql_reader_feed(&in, buf, (size_t)n);
        GsqlFrame f;
        while (gsql_reader_next(&in, &f) == GSQL_READ_FRAME) {
            if (f.type != GSQL_M_FETCH) {
                _exit(1);   /* the owner forwards nothing else */
            }
            Req *r = malloc(sizeof *r + f.length);
            if (!r) {
                abort();
            }
            memset(r, 0, sizeof *r);
            r->type = f.type;
            r->id = f.id;
            r->length = f.length;
            if (f.length) {
                memcpy(r->body, f.body, f.length);
            }
            do_fetch(o, &pc, r);
            free(r);
            flush_out(&pc);
        }
    }
    _exit(0);
}
#endif

/* Forks a reader for a read still working after its first slice; answers 1
 * when it did, and the read's state and snapshot are then held for it.
 * Answers 0 past the cap, or when the fork fails: the read is sliced here,
 * so the cap degrades service rather than refusing it. */
static int reader_start(Owner *o, Conn *c, uint32_t id, void *work, GsTxn *txn) {
#ifdef _WIN32
    /* no forked readers on Windows: 0 is "the owner answers it" */
    (void)o; (void)c; (void)id; (void)work; (void)txn;
    return 0;
#else
    if (!o->max_readers || o->nreaders >= o->max_readers || !o->e->reader) {
        return 0;
    }
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
        return 0;
    }
    uint64_t cid = ++o->next_cursor;
    pid_t parent = getpid();
    fflush(NULL);
    uint64_t t0 = mono_us();
    pid_t pid = fork();
    if (pid < 0) {
        close(sv[0]);
        close(sv[1]);
        return 0;
    }
    if (pid == 0) {
        close(sv[0]);
        reader_main(o, sv[1], parent, id, cid, work);
    }
    close(sv[1]);
    nonblock(sv[0]);
    gs_sk_cloexec(sv[0]);
    Reader *rd = calloc(1, sizeof *rd);
    if (!rd) {
        abort();
    }
    rd->pid = pid;
    rd->fd = sv[0];
    rd->c = c;
    rd->cursor = cid;
    rd->work = work;
    rd->txn = txn;
    rd->next = o->readers;
    o->readers = rd;
    o->nreaders++;
    c->wait = rd;
    reader_note(o, "start %ld fork %llu us", (long)pid, (unsigned long long)(mono_us() - t0));
    return 1;
#endif
}

/* A FETCH on a reader's cursor goes to the reader. */
static int reader_fetch(Owner *o, Conn *c, Req *r, Cursor *k) {
    Reader *rd = k->reader;
    if (rd->fd < 0) {
        uint64_t id = k->id;
        cursor_drop(o, c, k);
        send_errorf(c, r->id, GSQL_LOST, "cursor %llu was read by a reader that ended before the read was finished "
                    "(it was killed, or crashed); the database and every other connection go on",
                    (unsigned long long)id);
        return DONE_REQ;
    }
    gsql_frame_put(&rd->out, GSQL_M_FETCH, r->id, r->body, r->length);
    reader_flush(rd);
    k->last_ms = now_ms();
    c->wait = rd;
    return WORKING;
}

/* One answer from a reader: relayed to its client as it came. */
static void reader_answer(Owner *o, Reader *rd, const GsqlFrame *f) {
    Conn *c = rd->c;
    if (!c || c->wait != rd || !c->head || c->head->id != f->id) {
        return;   /* nobody waits for it any more */
    }
    gsql_frame_put(&c->out, f->type, f->id, f->body, f->length);
    int more = 0;
    if (f->type == GSQL_M_ROWS) {
        V3Field fl[MAX_FIELDS];
        long nf = body_fields(f->body, f->length, fl);
        const V3Field *m = nf >= 0 ? v3_field_named(fl, nf, "more") : NULL;
        if (!m || !v3_read_bool(m->v, m->vlen, &more)) {
            more = 0;
        }
    }
    Cursor *k = reader_cursor(c, rd);
    if (more && !k) {
        k = calloc(1, sizeof *k);
        if (!k) {
            abort();
        }
        k->id = rd->cursor;
        k->reader = rd;
        k->next = c->cursors;
        c->cursors = k;
    }
    if (k && !more) {
        k->reader = NULL;   /* it ended its cursor itself */
        cursor_drop(o, c, k);
    }
    if (k && more) {
        k->last_ms = now_ms();
    }
    c->wait = NULL;
    head_done(c);
    if (!more) {
        rd->c = NULL;   /* answered for good: it exits by itself */
    }
}

/* Its end closed: it exited, crashed or was killed. The snapshot it was
 * reading is released here, and not before. */
static void reader_reap(Owner *o, Reader *rd) {
#ifdef _WIN32
    (void)o; (void)rd;   /* never started on Windows */
#else
    close(rd->fd);
    rd->fd = -1;
    int st = 0;
    while (waitpid(rd->pid, &st, 0) < 0 && errno == EINTR) {
    }
    reader_note(o, "reaped %ld %s %d", (long)rd->pid, WIFSIGNALED(st) ? "signal" : "exit",
                WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
    if (rd->work && o->svc->close) {
        o->svc->close(o->svc->ctx, rd->work);
    }
    if (rd->txn) {
        o->e->abort(rd->txn);
    }
    rd->work = NULL;
    rd->txn = NULL;
    o->nreaders--;
    gsql_reader_free(&rd->in);
    gsql_buf_free(&rd->out);
    rd->out_pos = 0;
    Conn *c = rd->c;
    if (c && c->wait == rd) {
        c->wait = NULL;
        send_error(c, c->head->id, GSQL_LOST, "the reader answering this read ended before it answered (it was "
                   "killed, or crashed); the database and every other connection go on");
        head_done(c);
    }
    /* a cursor it held stays, so its next FETCH can say what happened */
    if (c && !reader_cursor(c, rd)) {
        rd->c = NULL;
    }
#endif
}

static void reader_read(Owner *o, Reader *rd) {
    unsigned char buf[65536];
    int ended = 0;
    for (;;) {
        ssize_t n = read(rd->fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ended = errno != EAGAIN && errno != EWOULDBLOCK;
            break;
        }
        if (n == 0) {
            ended = 1;
            break;
        }
        gsql_reader_feed(&rd->in, buf, (size_t)n);
        if ((size_t)n < sizeof buf) {
            break;
        }
    }
    GsqlFrame f;
    int st;
    while ((st = gsql_reader_next(&rd->in, &f)) == GSQL_READ_FRAME) {
        reader_answer(o, rd, &f);
    }
    if (st != GSQL_READ_MORE && !ended) {
#ifndef _WIN32
        kill(rd->pid, SIGKILL);   /* a reader that sends garbage is a defect */
#endif
    }
    if (ended) {
        reader_reap(o, rd);
    }
}

/* Frees the readers reaped and no longer named by any cursor. */
static void readers_sweep(Owner *o) {
    Reader **p = &o->readers;
    while (*p) {
        Reader *rd = *p;
        if (rd->fd < 0 && !rd->c) {
            *p = rd->next;
            free(rd);
        } else {
            p = &rd->next;
        }
    }
}

/* ==== 6. the loop ======================================================== */

static int g_signal_pipe[2] = { -1, -1 };

static unsigned g_stop_grace_s = 10;

#ifndef _WIN32
static void on_term(int sig) {
    (void)sig;
    int saved = errno;
    if (g_signal_pipe[1] >= 0) {
        ssize_t w = write(g_signal_pipe[1], "t", 1);
        (void)w;
    }
    /* A clean stop is asked for through the loop, which only an owner that
     * is still turning will see. One stuck in a loop of its own -- a defect,
     * or a statement that never ends -- would ignore SIGTERM for ever, and
     * with it the PR_SET_PDEATHSIG that is meant to end it with its client,
     * holding the database's lock so that no other owner could start. So the
     * request carries a deadline: SIGALRM's default action ends the process
     * if the stop has not finished by then (§4). */
    alarm(g_stop_grace_s);
    errno = saved;
}
#else
/* The deadline's Windows form: a thread that ends the process if the clean
 * stop has not finished by then. */
static DWORD WINAPI stop_deadline(LPVOID arg) {
    (void)arg;
    Sleep(g_stop_grace_s * 1000u);
    TerminateProcess(GetCurrentProcess(), 1);
    return 0;
}

static BOOL WINAPI on_console_stop(DWORD kind) {
    (void)kind;
    if (g_signal_pipe[1] >= 0) {
        gs_sk_write(g_signal_pipe[1], "t", 1);
    }
    HANDLE t = CreateThread(NULL, 0, stop_deadline, NULL, 0, NULL);
    if (t) {
        CloseHandle(t);
    }
    return TRUE;
}
#endif

static int nonblock(int fd) { return gs_sk_nonblock(fd); }

static void enqueue(Owner *o, Conn *c, const GsqlFrame *f) {
    if (f->type == GSQL_M_CANCEL) {
        /* the one request read out of order (§4): it ends its target now if
         * that target is parked, and its own answer waits its turn */
        V3Field fl[MAX_FIELDS];
        long nf = body_fields(f->body, f->length, fl);
        uint64_t target;
        int hit = 0;
        if (nf >= 0 && field_u64(fl, nf, "request", &target) && c->head && c->wait && c->head->id == target) {
            /* a reader's read, or a FETCH forwarded to one: the reader is
               killed, and with it the cursor it held (§5b) */
            Req *t = c->head;
            Reader *rd = c->wait;
            c->wait = NULL;
            Cursor *k = reader_cursor(c, rd);
            if (k) {
                cursor_drop(o, c, k);
            } else {
                reader_let_go(rd);
            }
            send_error(c, t->id, GSQL_CANCELLED, "cancelled while it was still reading");
            head_done(c);
            hit = 1;
        } else if (nf >= 0 && field_u64(fl, nf, "request", &target) && c->head && c->work && c->head->id == target) {
            /* a read still working: its cursor closed, its snapshot ended */
            Req *t = c->head;
            work_end(o, c);
            send_error(c, t->id, GSQL_CANCELLED, "cancelled while it was still reading");
            c->head = t->next;
            if (!c->head) {
                c->tail = NULL;
            }
            free(t);
            hit = 1;
        } else if (nf >= 0 && field_u64(fl, nf, "request", &target) && c->head && c->queued && c->head->id == target) {
            Req *t = c->head;
            send_error(c, t->id, GSQL_CANCELLED, "cancelled while waiting for the writer");
            c->head = t->next;
            if (!c->head) {
                c->tail = NULL;
            }
            free(t);
            fifo_remove(o, c);
            hit = 1;
        }
        Req *r = calloc(1, sizeof *r);
        if (!r) {
            abort();
        }
        r->type = f->type;
        r->id = f->id;
        r->cancel_hit = hit;
        if (c->tail) {
            c->tail->next = r;
        } else {
            c->head = r;
        }
        c->tail = r;
        return;
    }
    Req *r = malloc(sizeof *r + f->length);
    if (!r) {
        abort();
    }
    r->next = NULL;
    r->type = f->type;
    r->id = f->id;
    r->cancel_hit = 0;
    r->length = f->length;
    if (f->length) {
        memcpy(r->body, f->body, f->length);
    }
    if (c->tail) {
        c->tail->next = r;
    } else {
        c->head = r;
    }
    c->tail = r;
}

static void read_conn(Owner *o, Conn *c) {
    unsigned char buf[65536];
    for (;;) {
        ssize_t n = gs_sk_read(c->fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                c->dead = 1;
            }
            break;
        }
        if (n == 0) {
            c->dead = 1;    /* a dropped connection: cleaned up below */
            break;
        }
        gsql_reader_feed(&c->rd, buf, (size_t)n);
        if ((size_t)n < sizeof buf) {
            break;
        }
    }
    GsqlFrame f;
    for (;;) {
        int st = gsql_reader_next(&c->rd, &f);
        if (st == GSQL_READ_MORE) {
            break;
        }
        if (st == GSQL_READ_SHORT || st == GSQL_READ_TOO_LARGE) {
            /* the stream cannot be resynchronised: say why, then close */
            if (st == GSQL_READ_SHORT) {
                send_error(c, 0, GSQL_PROTOCOL, "a frame's length was under 5 bytes, which no frame can be");
            } else {
                send_errorf(c, 0, GSQL_TOO_LARGE, "a frame was longer than the limit of %u bytes", GSQL_FRAME_MAX);
            }
            c->closing = 1;
            gsql_reader_free(&c->rd);
            break;
        }
        enqueue(o, c, &f);
    }
}

static void accept_all(Owner *o) {
    for (;;) {
        int fd = gs_sk_accept(o->ls);
        if (fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        if (nonblock(fd) != 0 || gs_sk_cloexec(fd) != 0) {
            gs_sk_close(fd);
            continue;
        }
        Conn *c = calloc(1, sizeof *c);
        if (!c) {
            abort();
        }
        c->fd = fd;
        if (o->nconns == o->cap) {
            o->cap = o->cap ? o->cap * 2 : 16;
            Conn **g = realloc(o->conns, o->cap * sizeof *g);
            if (!g) {
                abort();
            }
            o->conns = g;
        }
        o->conns[o->nconns++] = c;
    }
}

/* Whether an owner answers on db's socket, in either place: a connect,
 * nothing sent. */
static int socket_answers(const char *db) {
    char path[4200];
    uint64_t d, i;
    GsqlError err;
    int s = -1;
    if (gsql_socket_path(db, path, sizeof path, &d, &i, &err) == GSQL_OK) {
        s = gsql_socket_connect(path);
    }
    if (s < 0 && gsql_socket_fallback(db, 0, path, sizeof path, &err) == GSQL_OK) {
        s = gsql_socket_connect(path);
    }
    if (s < 0) {
        return 0;
    }
    gs_sk_close(s);
    return 1;
}

static uint32_t idle(uint32_t v) { return v ? v : DEFAULT_IDLE_MS; }

/* Ends what has been idle too long, setting *ended if anything was; answers
 * the milliseconds until the next deadline, or -1 for none. */
static int timeouts(Owner *o, int *ended) {
    uint64_t now = now_ms();
    uint64_t snap = idle(o->opt.snapshot_idle_ms), wr = idle(o->opt.writer_idle_ms);
    uint64_t next = UINT64_MAX;
    for (size_t i = 0; i < o->nconns; i++) {
        Conn *c = o->conns[i];
        if (c->dead) {
            continue;
        }
        if (c->tx == TX_WRITE || c->tx == TX_READ) {
            uint64_t limit = c->tx == TX_WRITE ? wr : snap;
            if (now - c->tx_ms >= limit) {
                int was_write = c->tx == TX_WRITE;
                txn_end(o, c);
                *ended = 1;
                c->tx = TX_TIMED_OUT;
                snprintf(c->why, sizeof c->why, "the %s transaction was idle for %llu ms and was rolled back%s",
                         was_write ? "write" : "read", (unsigned long long)limit,
                         was_write ? ", so other writers could go on" : "");
            } else if (c->tx_ms + limit < next) {
                next = c->tx_ms + limit;
            }
        }
        Cursor *k = c->cursors;
        while (k) {
            Cursor *nk = k->next;
            if (now - k->last_ms >= snap) {
                c->timed_out[c->ntimed++ % TIMED_OUT_KEPT] = k->id;
                cursor_drop(o, c, k);
                *ended = 1;
            } else if (k->last_ms + snap < next) {
                next = k->last_ms + snap;
            }
            k = nk;
        }
    }
    if (next == UINT64_MAX) {
        return -1;
    }
    now = now_ms();
    return next <= now ? 0 : (next - now > 60000 ? 60000 : (int)(next - now));
}

static void serve(Owner *o) {
    struct pollfd *fds = NULL;
    size_t fcap = 0;
    for (;;) {
        /* answer what can be answered: a writer slot freed by one connection
         * may let another's parked request go on */
        int progress;
        do {
            progress = 0;
            for (size_t i = 0; i < o->nconns; i++) {
                if (!o->conns[i]->dead) {
                    progress |= process(o, o->conns[i]);
                }
            }
        } while (progress);
        /* then one slice of each read still working, round-robin: whatever
           else was ready has been answered first */
        int working = 0;
        for (size_t i = 0; i < o->nconns; i++) {
            Conn *c = o->conns[i];
            /* a slice that finished its request counts too: the next
               request pipelined behind it is waiting in c->head, and
               sleeping in poll would leave it there until more input came */
            if (!c->dead && c->work) {
                work_step(o, c);
                working = 1;
            }
        }
        /* every commit this round under one sync: the requests that arrived
           while the last sync ran are the group, so nothing waits on purpose
           (docs/gsql_group_commit_design.md §2) */
        o->resume = 0;
        uint64_t gather = o->ngroup ? group_gather(o) : 0;
        if (!gather) {
            group_sync(o);
        }
        if (o->resume) {
            working = 1;   /* released connections have requests waiting */
        }
        for (size_t i = 0; i < o->nconns; i++) {
            Conn *c = o->conns[i];
            if (!c->dead && out_backlog(c)) {
                flush_out(c);
            }
            if (!c->dead && c->closing && !out_backlog(c)) {
                c->dead = 1;
            }
        }
        /* reap the dead, which frees their transactions and the writer slot */
        size_t keep = 0;
        int freed = 0;
        for (size_t i = 0; i < o->nconns; i++) {
            Conn *c = o->conns[i];
            if (c->dead) {
                conn_cleanup(o, c);
                free(c);
                freed = 1;
            } else {
                o->conns[keep++] = c;
            }
        }
        o->nconns = keep;
        if (freed) {
            continue;   /* a freed slot may let somebody go on */
        }
        int ended = 0;
        int wait = timeouts(o, &ended);
        if (ended) {
            continue;   /* a writer timed out: the next may go on now */
        }
        if (working) {
            wait = 0;   /* look for requests, then the next slice */
        }
        if (gather) {
            /* poll counts milliseconds: under one, look again at once */
            int g = gather >= 1000 ? (int)(gather / 1000) : 0;
            if (wait < 0 || g < wait) {
                wait = g;
            }
        }
        /* alone: stop once the linger has passed, unless somebody is already
           queued -- and then the socket goes before the listener, so a
           connect after the last accept is reset before any request is sent,
           and its client starts again (§3) */
        if (o->nconns == 0) {
            uint64_t now = now_ms();
            if (!o->alone_since) {
                o->alone_since = now;
            }
            uint32_t linger = o->opt.linger_ms == GSQL_LINGER_NONE ? 0
                              : o->opt.linger_ms ? o->opt.linger_ms : DEFAULT_LINGER_MS;
            /* before its first connection an owner waits at least long enough
               for the client that started it to connect, or no linger would
               stop it before its own starter got there */
            if (!o->served && linger < STARTUP_GRACE_MS) {
                linger = STARTUP_GRACE_MS;
            }
            if (now - o->alone_since >= linger) {
                accept_all(o);
                if (o->nconns == 0) {
                    unlink(o->sock);
                    gs_sk_close(o->ls);
                    o->ls = -1;
                    break;
                }
                o->alone_since = 0;
                continue;
            }
            int left = (int)(linger - (now - o->alone_since));
            if (wait < 0 || left < wait) {
                wait = left;
            }
        } else {
            o->alone_since = 0;
        }
        readers_sweep(o);
        size_t nrd = 0;
        for (Reader *rd = o->readers; rd; rd = rd->next) {
            nrd += rd->fd >= 0;
        }
        if (o->nconns + nrd + 2 > fcap) {
            fcap = o->nconns + nrd + 16;
            struct pollfd *g = realloc(fds, fcap * sizeof *g);
            if (!g) {
                abort();
            }
            fds = g;
        }
        fds[0].fd = g_signal_pipe[0];
        fds[0].events = POLLIN;
        fds[1].fd = o->ls;
        fds[1].events = POLLIN;
        for (size_t i = 0; i < o->nconns; i++) {
            Conn *c = o->conns[i];
            fds[i + 2].fd = c->fd;
            /* a client that does not read its replies is not read from either,
             * so its backlog stays bounded (§2.1) */
            fds[i + 2].events = (short)((c->closing || out_backlog(c) > (o->opt.output_limit ? o->opt.output_limit
                                                                                              : DEFAULT_OUTPUT_LIMIT))
                                            ? 0 : POLLIN);
            if (out_backlog(c)) {
                fds[i + 2].events |= POLLOUT;
            }
            fds[i + 2].revents = 0;
        }
        size_t at = o->nconns + 2;
        for (Reader *rd = o->readers; rd; rd = rd->next) {
            if (rd->fd >= 0) {
                fds[at].fd = rd->fd;
                fds[at].events = (short)(POLLIN | (rd->out_pos < rd->out.length ? POLLOUT : 0));
                fds[at].revents = 0;
                at++;
            }
        }
        /* the lease: renewed once a second here, and if another machine has
           taken the database, nothing more is written -- not even the
           planned handoff's flush (gsql_lease_design.md §5) */
        if (o->e->lease_keep) {
            uint64_t due = UINT64_MAX;
            if (o->e->lease_keep(o->db, 0, &due, o->fenced_by, sizeof o->fenced_by) == GS_FENCED) {
                o->fenced = 1;
                break;
            }
            if (due != UINT64_MAX && (wait < 0 || (uint64_t)wait > due)) {
                wait = (int)due;
            }
        }
        int n = gs_sk_poll(fds, (nfds_t)at, wait);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (fds[0].revents & POLLIN) {
            break;      /* SIGTERM */
        }
        size_t before = o->nconns;
        for (size_t i = 0; i < before; i++) {
            Conn *c = o->conns[i];
            short ev = fds[i + 2].revents;
            if (ev & (POLLIN | POLLHUP | POLLERR)) {
                read_conn(o, c);
            }
            if ((ev & POLLOUT) && !c->dead) {
                flush_out(c);
            }
        }
        at = before + 2;
        for (Reader *rd = o->readers; rd && at < before + 2 + nrd; rd = rd->next) {
            if (rd->fd < 0) {
                continue;
            }
            short ev = fds[at++].revents;
            if (ev & POLLOUT) {
                reader_flush(rd);
            }
            if (ev & (POLLIN | POLLHUP | POLLERR)) {
                reader_read(o, rd);
            }
        }
        if (fds[1].revents & POLLIN) {
            accept_all(o);
        }
    }
    free(fds);
}

/* ==== 7. starting and stopping =========================================== */

static void ready_line(int fd, const char *fmt, ...) {
    if (fd < 0) {
        return;
    }
    char m[700];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(m, sizeof m - 1, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof m - 2) {
        n = (int)sizeof m - 2;
    }
    for (int i = 0; i < n; i++) {
        if (m[i] == '\n') {
            m[i] = ' ';
        }
    }
    m[n++] = '\n';
    for (int at = 0; at < n;) {
        ssize_t w = write(fd, m + at, (size_t)(n - at));
        if (w < 0 && errno == EINTR) {
            continue;
        }
        if (w <= 0) {
            break;
        }
        at += (int)w;
    }
}

/* Binds `path` under a temporary name, closes it to everyone else, and renames
 * it into place. -1 with *refused set when the filesystem holds no sockets
 * (the caller then tries the runtime directory), or with why filled. */
static int listen_on(const char *path, int in_db_dir, int *refused, char *why, size_t wcap) {
    *refused = 0;
    char tmp[4300];
    int len = snprintf(tmp, sizeof tmp, "%s.%ld.tmp", path, (long)getpid());
    if (len < 0 || (size_t)len >= sizeof tmp) {
        snprintf(why, wcap, "the socket's temporary name is too long");
        return -1;
    }
    unlink(tmp);
    int s = gs_sk_unix();
    if (s < 0 || gs_sk_cloexec(s) != 0 || nonblock(s) != 0) {
        snprintf(why, wcap, "a socket could not be made: %s", strerror(errno));
        if (s >= 0) {
            gs_sk_close(s);
        }
        return -1;
    }
    int rc = g_test_refuse_dir && in_db_dir ? (errno = EPERM, -1) : socket_op(s, tmp, 1);
    if (rc != 0) {
        int e = errno;
        snprintf(why, wcap, "the socket %s could not be made: %s", tmp, strerror(e));
        /* refused, so the runtime directory is tried: a filesystem with no
         * sockets, or a path no socket address holds where no directory
         * handle can stand in for it (Windows, macOS; socket_address) -- the
         * runtime directory's name is short, and every client looks there */
        *refused = e == EPERM || e == EOPNOTSUPP || e == ENOTSUP || (in_db_dir && e == ENAMETOOLONG);
        gs_sk_close(s);
        unlink(tmp);
        return -1;
    }
    /* the directory's mode is the guard (§3); this is the second one, for a
     * directory that lets others in to read */
#ifdef _WIN32
    /* the socket file inherits the database directory's ACL, which is the
     * guard there (gsql_socket_path); a mode has no Windows meaning */
    if (gs_sk_listen(s, 128) != 0) {
#else
    if (chmod(tmp, 0600) != 0 || gs_sk_listen(s, 128) != 0) {
#endif
        snprintf(why, wcap, "the socket %s could not be made: %s", tmp, strerror(errno));
        gs_sk_close(s);
        unlink(tmp);
        return -1;
    }
    /* renamed over a stale one in one step: this process holds the lock, so
     * no other owner exists, and a client never finds the name missing (§3) */
    if (gs_rename_over(tmp, path) != 0) {
        snprintf(why, wcap, "the socket %s could not be put in place: %s", path, strerror(errno));
        gs_sk_close(s);
        unlink(tmp);
        return -1;
    }
    return s;
}

int gsql_owner_run(const char *db, const GsqlService *service, const GsqlOwnerOptions *opt) {
    Owner o;
    memset(&o, 0, sizeof o);
    o.e = &gs_engine_lsm;
    o.svc = service;
    if (opt) {
        o.opt = *opt;
    } else {
        o.opt.ready_fd = -1;
    }
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    if (gs_sk_pair(g_signal_pipe) != 0) {
        ready_line(o.opt.ready_fd, "error the owner could not make its signal pipe: %s", strerror(errno));
        return 1;
    }
    nonblock(g_signal_pipe[0]);
    nonblock(g_signal_pipe[1]);
    gs_sk_cloexec(g_signal_pipe[0]);
    gs_sk_cloexec(g_signal_pipe[1]);
    g_stop_grace_s = o.opt.stop_grace_s ? o.opt.stop_grace_s : 10;
#ifdef _WIN32
    /* Windows has no SIGTERM to send a detached process; a console's close or
     * break is its nearest form, and a stop from outside is otherwise the
     * process ending, which the engine survives as it survives a crash. */
    SetConsoleCtrlHandler(on_console_stop, TRUE);
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGALRM, SIG_DFL);   /* the stop's deadline must be able to end us */
#endif
#ifdef _WIN32
    /* forked readers are POSIX's: on Windows the owner answers every read
       itself, sliced, as GBASIC_GSQL_READERS=0 does (gsql_windows_design.md §6) */
    o.max_readers = 0;
#else
    if (o.opt.readers == GSQL_READERS_NONE) {
        o.max_readers = 0;
    } else if (o.opt.readers) {
        o.max_readers = o.opt.readers;
    } else {
        /* the owner and the programs need cores too (§7 Q3) */
        long cores = sysconf(_SC_NPROCESSORS_ONLN);
        o.max_readers = cores > 3 ? (unsigned)(cores - 2) : 1;
    }
#endif
    /* what a crashed owner or program left of its sorts and spools */
    gs_xsort_sweep(NULL);

    GsOptions so;
    memset(&so, 0, sizeof so);
    if (o.opt.store) {
        so = *o.opt.store;
    }
    so.create = o.opt.create;
    int status = 1;
    int rc = o.e->open(db, &so, &o.db);
    /* the lock is held. If the holder's socket answers, it is starting or
       serving, and the client connects to it; if not, it may be leaving after
       its linger, so wait for the lock rather than say busy for an owner that
       will never bind (gsql_owner_lifetime_design.md §3) */
    for (uint64_t until = now_ms() + BUSY_WAIT_MS; rc == GS_BUSY && now_ms() < until;) {
        if (socket_answers(db)) {
            break;
        }
#ifdef _WIN32
        /* Sleep(5) lasts a whole 15.6 ms tick; a high-resolution timer waits
         * the 5 ms meant (as the client's pause_ms, §36) */
        HANDLE pt = CreateWaitableTimerExW(NULL, NULL, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                           TIMER_ALL_ACCESS);
        LARGE_INTEGER due;
        due.QuadPart = -50000;   /* 5 ms, relative, in 100 ns units */
        if (pt && SetWaitableTimer(pt, &due, 0, NULL, NULL, FALSE)) {
            WaitForSingleObject(pt, INFINITE);
        } else {
            Sleep(5);
        }
        if (pt) {
            CloseHandle(pt);
        }
#else
        struct timespec ts = { 0, 5 * 1000000L };
        nanosleep(&ts, NULL);
#endif
        rc = o.e->open(db, &so, &o.db);
    }
    if (rc == GS_ELSEWHERE) {
        /* an owner on another machine holds the lease: no socket here will
           ever answer, so say so rather than busy (gsql_lease_design.md §7) */
        char who[200];
        gs_lease_describe(so.io, db, who, sizeof who);
        ready_line(o.opt.ready_fd, "elsewhere %s", who);
        status = 0;
        goto out_pipe;
    }
    if (rc == GS_BUSY) {
        /* another owner won the race: the client connects to it */
        ready_line(o.opt.ready_fd, "busy");
        status = 0;
        goto out_pipe;
    }
    if (rc) {
        /* An IO failure is most often the folder above the database (gap G7
         * from the gBASIC books): "IO" alone named nothing a program could
         * act on. G-SQL makes the database, never the folders above it. */
        char why[700] = "";
        if (rc == GS_NOT_FOUND) {
            snprintf(why, sizeof why, " (it does not exist, and creating it was not asked for)");
        } else if (rc == GS_IO) {
            char parent[600];
            snprintf(parent, sizeof parent, "%s", db);
            char *slash = strrchr(parent, '/');
            if (slash == parent) {
                slash[1] = '\0';
            } else if (slash) {
                *slash = '\0';
            } else {
                snprintf(parent, sizeof parent, ".");
            }
            struct stat st;
            if (stat(parent, &st) != 0) {
                snprintf(why, sizeof why, " (the folder %s does not exist: G-SQL creates the database, not the folders "
                         "above it)", parent);
            } else if (!S_ISDIR(st.st_mode)) {
                snprintf(why, sizeof why, " (%s is not a folder)", parent);
#ifdef _WIN32
            } else if (access(parent, W_OK) != 0) {   /* the UCRT refuses X_OK as a mode */
#else
            } else if (access(parent, W_OK | X_OK) != 0) {
#endif
                snprintf(why, sizeof why, " (the folder %s cannot be written by this user)", parent);
            }
        }
        ready_line(o.opt.ready_fd, "error the database %s could not be opened: the engine answered %s%s", db,
                   gs_status_name(rc), why);
        fprintf(stderr, "gsql owner: the database %s could not be opened: %s\n", db, gs_status_name(rc));
        goto out_pipe;
    }
    /* the storage probe: one renewal of the lease, an open, a sector
       written and synced, is what a sync costs here before any commit has
       said so (docs/gsql_group_commit_design.md) */
    if (o.e->lease_keep) {
        uint64_t t0 = mono_us();
        o.e->lease_keep(o.db, 1, NULL, NULL, 0);
        sync_sample(&o, mono_us() - t0);
    }
    char *sock = o.sock;
    GsqlError err;
    if (gsql_socket_path(db, sock, sizeof o.sock, &o.device, &o.inode, &err) != GSQL_OK) {
        ready_line(o.opt.ready_fd, "error %s", err.message);
        fprintf(stderr, "gsql owner: %s\n", err.message);
        goto out_store;
    }
    char why[4600];
    int refused = 0;
    o.ls = listen_on(sock, 1, &refused, why, sizeof why);
    if (o.ls < 0 && refused) {
        /* a filesystem with no sockets: the runtime directory, where every
           client also looks */
        if (gsql_socket_fallback(db, 1, sock, sizeof o.sock, &err) != GSQL_OK) {
            ready_line(o.opt.ready_fd, "error %s (and %s)", why, err.message);
            fprintf(stderr, "gsql owner: %s (and %s)\n", why, err.message);
            goto out_store;
        }
        o.ls = listen_on(sock, 0, &refused, why, sizeof why);
    }
    if (o.ls < 0) {
        ready_line(o.opt.ready_fd, "error %s", why);
        fprintf(stderr, "gsql owner: %s\n", why);
        goto out_store;
    }
    ready_line(o.opt.ready_fd, "ready %ld", (long)getpid());
    if (o.opt.ready_fd >= 0) {
        close(o.opt.ready_fd);
        o.opt.ready_fd = -1;
    }
    serve(&o);
    /* replies a sync has not yet covered: covered now, and sent if they can be */
    group_sync(&o);
    for (size_t i = 0; i < o.nconns; i++) {
        if (!o.conns[i]->dead && out_backlog(o.conns[i])) {
            flush_out(o.conns[i]);
        }
    }
    free(o.group);
    /* the planned handoff: every transaction rolled back, the log emptied, so
     * the next owner replays nothing (§4) */
    for (size_t i = 0; i < o.nconns; i++) {
        conn_cleanup(&o, o.conns[i]);
        free(o.conns[i]);
    }
    o.nconns = 0;
    /* every reader ended and reaped before the store is flushed and closed:
       each holds a copy of the lock's descriptor until it exits (§5b) */
    for (Reader *rd = o.readers; rd; rd = rd->next) {
        if (rd->fd >= 0) {
#ifndef _WIN32
            kill(rd->pid, SIGKILL);
#endif
            reader_reap(&o, rd);
        }
    }
    readers_sweep(&o);
    /* the socket goes first, before the lock goes with the store: an owner
       started meanwhile finds no socket and waits for the lock (§3) */
    if (o.ls >= 0) {
        unlink(sock);
        gs_sk_close(o.ls);
        o.ls = -1;
    }
    if (o.fenced) {
        fprintf(stderr, "gsql owner: the database %s was taken by %s; stopping without writing\n", db, o.fenced_by);
        status = 1;
        goto out_store;
    }
    if (o.e->flush) {
        o.e->flush(o.db);
    }
    status = 0;
out_store:
    o.e->close(o.db);
out_pipe:
    if (o.opt.ready_fd >= 0) {
        close(o.opt.ready_fd);
    }
    free(o.conns);
    free(o.fifo);
#ifdef _WIN32
    SetConsoleCtrlHandler(on_console_stop, FALSE);
#endif
    gs_sk_close(g_signal_pipe[0]);
    gs_sk_close(g_signal_pipe[1]);
    g_signal_pipe[0] = g_signal_pipe[1] = -1;
    return status;
}
