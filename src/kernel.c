/* `gbasic --kernel`: a live session as a protocol (docs/kernel_design.md).
 *
 * The prompt's session (gb_session_open/run/close) with a machine at the other
 * end instead of a person: newline-delimited JSON requests on stdin, replies on
 * stdout, so a notebook (gBASIC Studio's live mode, first) can run one section
 * against the state the sections before it left. Increment 1: run, output
 * framing, the document's line numbers, SIGINT. Increment 2: requests read by
 * a thread of their own, so `interrupt` reaches a running chunk, and the event
 * loop served between chunks, so a server or timer a chunk starts goes on
 * while the kernel waits for the next request.
 *
 * THE PROGRAM'S OWN OUTPUT NEVER TOUCHES THE PROTOCOL. Before anything runs,
 * the protocol takes copies of fd 0 and fd 1 for itself; fd 1 and fd 2 become
 * pipes this file reads and frames, tagged with the running request's id, and
 * fd 0 becomes /dev/null, so `print`, `print to error`, a child the program
 * starts and `input()` cannot corrupt or consume a protocol line. One limit,
 * said in the design: output from a child that outlives its chunk is tagged
 * with whichever request is running when it arrives.
 *
 * A CHUNK'S OUTPUT IS ALL SENT BEFORE ITS `done`. Each reader reads and sends
 * under one lock, taking exactly what the pipe holds; the main thread, after
 * flushing, waits under that lock until both pipes are empty. So nothing the
 * chunk wrote can arrive after the reply that says it finished.
 *
 * Text that is not UTF-8 is sent as `bytes` (base64), never repaired: a
 * program's output is its bytes. A multi-byte character cut by a pipe read is
 * held for the next read rather than sent split. */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "kernel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>

#ifdef _WIN32
#include "posix_compat.h"   /* winsock2 FIRST, and poll -> WSAPoll */
#include <windows.h>        /* PeekNamedPipe, SetHandleInformation, Sleep */
#include <io.h>
#else
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "ast.h"
#include "diagnostics.h"
#include "eval.h"
#include "gbasic.h"
#include "platform.h"

/* ---- THE FOUR MECHANISMS THIS FILE NEEDS FROM THE PLATFORM ---------------
 *
 * The protocol is portable -- JSON lines in and out -- and so is everything
 * above these: the session, the declarations, the framing, the interrupt's
 * bookkeeping. What is NOT portable is how you ask a pipe what it holds, how
 * you wait on one, how a thread wakes the main thread out of a sleeping call,
 * and (the one that decides the shape) how the EVENT LOOP is woken by a
 * request arriving while it serves a server or a timer between chunks.
 *
 * That last one is why the wake channel is a SOCKET PAIR rather than a pipe.
 * The loop waits in poll(), which on Windows is WSAPoll and TAKES SOCKETS
 * ONLY (include/posix_compat.h says so, and include/platform.h records that
 * the loop's pollfd set holds zero process pipes, which is what made that
 * workable). A pipe handed to it is simply not polled. src/modules/net.c met
 * the same wall for the resolver's wake and answered it the same way: a
 * connected loopback TCP pair, the listener alive only for the instant it
 * takes to connect, and the accepted peer checked to BE the socket this
 * function connected, so nothing else can slip in as the wake. The pair is
 * used the same way on both platforms rather than one each, so the thing the
 * loop waits on is one thing with one behaviour.
 *
 * The stdout/stderr capture pipes stay pipes: only the reader threads wait on
 * those, never the loop, and there the wait is a peek and a 1 ms nap -- the
 * shape output_drain has had since it was written. */

static void kernel_on_interrupt(int sig);   /* with the signal handlers, below */

/* a stream that collects bytes in memory; see kmem_open below */
typedef struct {
    FILE  *f;
    char  *buf;
    size_t len;
} KMem;

#ifdef _WIN32

/* bytes readable now; -1 when the pipe is broken, which is its writer gone */
static int kern_avail(int fd, int *avail) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    DWORD n = 0;
    if (h == INVALID_HANDLE_VALUE || !PeekNamedPipe(h, NULL, 0, NULL, &n, NULL)) {
        return -1;
    }
    *avail = (int)n;
    return 0;
}

static int kern_pipe(int fds[2]) {
    return _pipe(fds, 1 << 16, _O_BINARY) == 0 ? 0 : -1;
}

/* A descriptor a child must not inherit. There is no FD_CLOEXEC here: the
 * handle's own inherit flag is the same rule by another name, and gb_child_start
 * passes only the three standard handles on. */
static void kern_no_inherit(int fd) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h != INVALID_HANDLE_VALUE) {
        SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);
    }
}

#define KERN_DEVNULL "NUL"

/* See the block above: a connected loopback TCP pair, net.c's own shape. */
static int kern_wake_pair(int fds[2]) {
    SOCKET l = socket(AF_INET, SOCK_STREAM, 0), c = INVALID_SOCKET, a = INVALID_SOCKET;
    struct sockaddr_in in, peer, mine;
    int n = sizeof in;
    memset(&in, 0, sizeof in);
    in.sin_family = AF_INET;
    in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (l == INVALID_SOCKET || bind(l, (struct sockaddr *)&in, sizeof in) != 0 ||
        listen(l, 1) != 0 || getsockname(l, (struct sockaddr *)&in, &n) != 0) {
        goto fail;
    }
    c = socket(AF_INET, SOCK_STREAM, 0);
    if (c == INVALID_SOCKET || connect(c, (struct sockaddr *)&in, sizeof in) != 0) {
        goto fail;
    }
    n = sizeof peer;
    a = accept(l, (struct sockaddr *)&peer, &n);
    int mn = sizeof mine;
    if (a == INVALID_SOCKET || getsockname(c, (struct sockaddr *)&mine, &mn) != 0 ||
        peer.sin_port != mine.sin_port || peer.sin_addr.s_addr != mine.sin_addr.s_addr) {
        goto fail;
    }
    closesocket(l);
    u_long nb = 1;
    ioctlsocket(a, FIONBIO, &nb);     /* the read end never blocks the drain */
    fds[0] = (int)a;
    fds[1] = (int)c;
    return 0;
fail:
    if (a != INVALID_SOCKET) closesocket(a);
    if (c != INVALID_SOCKET) closesocket(c);
    if (l != INVALID_SOCKET) closesocket(l);
    return -1;
}

static void kern_wake_poke(int fd) {
    char b = 1;
    send(fd, &b, 1, 0);
}

static void kern_wake_drain(int fd) {
    char buf[64];
    while (recv(fd, buf, sizeof buf, 0) > 0) {
    }
}

/* Wait until a request has arrived on the wake channel. A socket, so this is
 * the poll the loop itself uses. */
static int kern_wake_wait(int fd) {
    struct pollfd p = { (SOCKET)fd, POLLIN, 0 };
    int rc = poll(&p, 1, -1);
    return rc >= 0 || errno == EINTR;
}

static void kern_nap_ms(int ms) {
    Sleep((DWORD)ms);
}

/* dup2 MOVES A CRT DESCRIPTOR; A CHILD INHERITS THE PROCESS'S STD HANDLES, and
 * those are a different thing that dup2 does not touch. Without this a program
 * that starts a child would hand it the kernel's OWN stdout -- the protocol's
 * stream -- and the child's first line would corrupt a reply, which is the one
 * thing this file promises cannot happen. POSIX has one notion of fd 1 and
 * needs no such call. */
static void kern_std_follow(int fd, DWORD which) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h != INVALID_HANDLE_VALUE) {
        SetStdHandle(which, h);
    }
}
#define KERN_STD_FOLLOW(fd, which) kern_std_follow(fd, which)

/* A FILE THAT COLLECTS BYTES IN MEMORY, for gb_diag_write_json, which writes to
 * a stream. open_memstream is POSIX's and Windows' C runtime has none, so what
 * is left is tmpfile(): unnamed, deleted when closed, and a diagnostic is a few
 * hundred bytes written once. */
static int kmem_open(KMem *m) {
    m->buf = NULL;
    m->len = 0;
    m->f = tmpfile();
    return m->f != NULL;
}

static char *kmem_take(KMem *m, size_t *len) {
    char *out = NULL;
    *len = 0;
    if (fflush(m->f) == 0 && fseek(m->f, 0, SEEK_END) == 0) {
        long n = ftell(m->f);
        if (n >= 0 && fseek(m->f, 0, SEEK_SET) == 0 && (out = malloc((size_t)n + 1)) != NULL) {
            size_t got = n > 0 ? fread(out, 1, (size_t)n, m->f) : 0;
            out[got] = '\0';
            *len = got;
        }
    }
    fclose(m->f);
    return out;
}

/* CTRL-BREAK IS THE INTERRUPT HERE (Matthew's ruling, 2026-12-12). Windows has
 * no SIGINT to send from outside: the C runtime raises SIGINT for a console
 * Ctrl-C, so a person pressing it is served, but CTRL_C_EVENT reaches every
 * process sharing a console -- a test driver included -- while CTRL_BREAK_EVENT
 * can be sent to one process group and arrives as SIGBREAK.
 *
 * CLAIMED BEFORE EVERY CHUNK, NOT ONCE AT START, because SIGBREAK has another
 * owner: a `server` block installs webserver_term_handler on it for the drain
 * (src/eval.c, where CTRL_BREAK is process.stop's polite form), and
 * gb_on_signal holds ONE handler per signal. So a cell that starts a server
 * would take the key away from every later cell, silently. Claiming it as each
 * chunk starts means the running chunk always owns it; BETWEEN chunks the last
 * installer does, which is the server's drain if a cell started one -- and
 * between chunks a server is the only thing running, so that is the right
 * owner. The `interrupt` request is unaffected either way, and is what a
 * notebook actually uses. */
static void kern_claim_break(void) {
    gb_on_signal(SIGBREAK, kernel_on_interrupt, 1);
}

/* WAKING A SLEEPING CALL IS THE ONE THING WINDOWS DOES NOT DO HERE. On POSIX
 * the interrupt sets the session's flag and then sends SIGUSR2, whose only job
 * is to make a call that is SLEEPING return early (`sleep`, a poll) so the flag
 * is seen at once. Windows has no such signal and no way to make a blocked
 * CRT or Winsock call in another thread return. The flag is still set, so a
 * chunk that is RUNNING stops at its next statement, exactly as on POSIX; a
 * chunk sitting in `sleep(10)` stops when the sleep ends instead of at once,
 * and the interrupt's reply reports what actually happened either way because
 * it waits on the chunk's own bookkeeping, not on the signal. */
static void kern_wake_main(void) {
}

#else

static int kern_avail(int fd, int *avail) {
    return ioctl(fd, FIONREAD, avail) < 0 ? -1 : 0;
}

static int kern_pipe(int fds[2]) {
    return pipe(fds);
}

static void kern_no_inherit(int fd) {
    int flags = fcntl(fd, F_GETFD);
    if (flags >= 0) {
        fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
}

#define KERN_DEVNULL "/dev/null"

static int kern_wake_pair(int fds[2]) {
    if (pipe(fds) != 0) {
        return -1;
    }
    kern_no_inherit(fds[0]);
    kern_no_inherit(fds[1]);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    return 0;
}

static void kern_wake_poke(int fd) {
    char b = 1;
    while (write(fd, &b, 1) < 0 && errno == EINTR) {
    }
}

static void kern_wake_drain(int fd) {
    char buf[64];
    while (read(fd, buf, sizeof buf) > 0) {
    }
}

static int kern_wake_wait(int fd) {
    struct pollfd p = { fd, POLLIN, 0 };
    return poll(&p, 1, -1) >= 0 || errno == EINTR;
}

static void kern_nap_ms(int ms) {
    struct timespec nap = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&nap, NULL);
}

/* one notion of fd 1 here; see the Windows half */
#define KERN_STD_FOLLOW(fd, which) ((void)0)

/* SIGINT is the interrupt here and nothing competes for it. */
static void kern_claim_break(void) {
}

static int kmem_open(KMem *m) {
    m->buf = NULL;
    m->len = 0;
    m->f = open_memstream(&m->buf, &m->len);
    return m->f != NULL;
}

static char *kmem_take(KMem *m, size_t *len) {
    fclose(m->f);
    *len = m->len;
    return m->buf;   /* open_memstream NUL-terminates it */
}

static pthread_t kern_main_thread;

static void kern_wake_main(void) {
    pthread_kill(kern_main_thread, SIGUSR2);
}

#endif

#define KERNEL_PROTOCOL 1
#define KERNEL_DEFAULT_PATH "<kernel>"

/* ---- a growing buffer ---------------------------------------------------- */

typedef struct {
    char  *p;
    size_t n, cap;
} KBuf;

static void kb_put(KBuf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        while (cap < b->n + n + 1) {
            cap *= 2;
        }
        char *grown = realloc(b->p, cap);
        if (!grown) {
            abort();
        }
        b->p = grown;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

static void kb_str(KBuf *b, const char *s) {
    kb_put(b, s, strlen(s));
}

/* `s` (n bytes, UTF-8) as a JSON string */
static void kb_json(KBuf *b, const char *s, size_t n) {
    kb_put(b, "\"", 1);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        char esc[8];
        if (c == '"' || c == '\\') {
            esc[0] = '\\';
            esc[1] = (char)c;
            kb_put(b, esc, 2);
        } else if (c == '\n') {
            kb_put(b, "\\n", 2);
        } else if (c == '\r') {
            kb_put(b, "\\r", 2);
        } else if (c == '\t') {
            kb_put(b, "\\t", 2);
        } else if (c < 0x20 || c == 0x7f) {
            snprintf(esc, sizeof esc, "\\u%04x", c);
            kb_put(b, esc, 6);
        } else {
            kb_put(b, (const char *)&c, 1);
        }
    }
    kb_put(b, "\"", 1);
}

static void kb_base64(KBuf *b, const unsigned char *s, size_t n) {
    static const char tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    kb_put(b, "\"", 1);
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)s[i] << 16;
        if (i + 1 < n) v |= (unsigned)s[i + 1] << 8;
        if (i + 2 < n) v |= s[i + 2];
        char q[4] = { tab[(v >> 18) & 63], tab[(v >> 12) & 63],
                      i + 1 < n ? tab[(v >> 6) & 63] : '=', i + 2 < n ? tab[v & 63] : '=' };
        kb_put(b, q, 4);
    }
    kb_put(b, "\"", 1);
}

/* ---- the protocol's own stream ------------------------------------------- */

static int proto_fd = -1;
static pthread_mutex_t proto_lock = PTHREAD_MUTEX_INITIALIZER;
static char current_id[256] = "null";   /* the running request's id, as JSON */

static void set_current_id(const char *id) {
    pthread_mutex_lock(&proto_lock);
    snprintf(current_id, sizeof current_id, "%s", id && *id ? id : "null");
    pthread_mutex_unlock(&proto_lock);
}

/* one reply line; the caller holds proto_lock */
static void proto_send_locked(KBuf *line) {
    kb_put(line, "\n", 1);
    size_t off = 0;
    while (off < line->n) {
        ssize_t w = write(proto_fd, line->p + off, line->n - off);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;   /* the other end has gone: nothing to tell */
        }
        off += (size_t)w;
    }
}

static void proto_send(KBuf *line) {
    pthread_mutex_lock(&proto_lock);
    proto_send_locked(line);
    pthread_mutex_unlock(&proto_lock);
}

/* ---- the program's output, framed ---------------------------------------- */

typedef struct {
    int           fd;       /* the read end of fd 1's or fd 2's pipe */
    const char   *stream;   /* "out" or "err" */
    unsigned char carry[4]; /* a character the last read cut */
    size_t        ncarry;
} Reader;

static Reader readers[2];

/* How many leading bytes of s are whole UTF-8 characters: *bad when a byte is
 * no part of one, else the rest (at most 3) is a character still arriving. */
static size_t utf8_whole(const unsigned char *s, size_t n, int *bad) {
    size_t i = 0;
    *bad = 0;
    while (i < n) {
        unsigned char c = s[i];
        size_t len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
        if (len == 0 || (len == 2 && c < 0xc2) || (len == 4 && c > 0xf4)) {
            *bad = 1;
            return i;
        }
        if (i + len > n) {
            return i;
        }
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xc0) != 0x80) {
                *bad = 1;
                return i;
            }
        }
        if (len == 3) {
            unsigned cp = ((c & 0x0fu) << 12) | ((s[i + 1] & 0x3fu) << 6) | (s[i + 2] & 0x3fu);
            if (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff)) {
                *bad = 1;
                return i;
            }
        } else if (len == 4) {
            unsigned cp = ((c & 0x07u) << 18) | ((s[i + 1] & 0x3fu) << 12) | ((s[i + 2] & 0x3fu) << 6) |
                          (s[i + 3] & 0x3fu);
            if (cp < 0x10000 || cp > 0x10ffff) {
                *bad = 1;
                return i;
            }
        }
        i += len;
    }
    return i;
}

static void send_output(const char *stream, const unsigned char *s, size_t n, int as_bytes) {
    if (n == 0) {
        return;
    }
    KBuf line = {0};
    kb_str(&line, "{\"id\":");
    kb_str(&line, current_id);
    kb_str(&line, ",\"stream\":\"");
    kb_str(&line, stream);
    kb_str(&line, as_bytes ? "\",\"bytes\":" : "\",\"text\":");
    if (as_bytes) {
        kb_base64(&line, s, n);
    } else {
        kb_json(&line, (const char *)s, n);
    }
    kb_str(&line, "}");
    proto_send_locked(&line);
    free(line.p);
}

/* what one read took, sent: the whole characters as text, a cut one held,
 * anything not UTF-8 as bytes. The caller holds proto_lock. */
static void reader_take(Reader *r, unsigned char *data, size_t n, int final) {
    int bad = 0;
    size_t whole = utf8_whole(data, n, &bad);
    if (bad) {
        send_output(r->stream, data, n, 1);
        r->ncarry = 0;
        return;
    }
    send_output(r->stream, data, whole, 0);
    size_t rest = n - whole;
    if (final && rest) {
        send_output(r->stream, data + whole, rest, 1);
        rest = 0;
    }
    memcpy(r->carry, data + whole, rest);
    r->ncarry = rest;
}

/* read what the pipe holds now, under the lock; 0 at its end */
static int reader_pump(Reader *r) {
    int avail = 0;
    if (kern_avail(r->fd, &avail) < 0) {
        return 0;
    }
    if (avail <= 0) {
        return 1;
    }
    unsigned char *data = malloc((size_t)avail + sizeof r->carry);
    if (!data) {
        abort();
    }
    memcpy(data, r->carry, r->ncarry);
    ssize_t got = read(r->fd, data + r->ncarry, (size_t)avail);
    if (got > 0) {
        reader_take(r, data, r->ncarry + (size_t)got, 0);
    }
    free(data);
    return got != 0;
}

static void *reader_loop(void *arg) {
    Reader *r = arg;
    for (;;) {
#ifdef _WIN32
        /* No poll for a pipe here: WSAPoll takes sockets only. The wait is a
         * peek and a 1 ms nap, output_drain's own shape. A broken pipe is the
         * writer gone, which is this reader's end -- kern_avail says so, and
         * reader_pump answers 0 for the same reason. */
        int avail = 0;
        while (kern_avail(r->fd, &avail) == 0 && avail == 0) {
            Sleep(1);
        }
        pthread_mutex_lock(&proto_lock);
        int alive = reader_pump(r);
        pthread_mutex_unlock(&proto_lock);
#else
        struct pollfd p = { r->fd, POLLIN, 0 };
        int rc = poll(&p, 1, -1);
        if (rc < 0 && errno == EINTR) {
            continue;
        }
        pthread_mutex_lock(&proto_lock);
        int alive = rc > 0 && reader_pump(r);
        int avail = 0;
        if (alive && (p.revents & (POLLHUP | POLLERR)) && kern_avail(r->fd, &avail) == 0 && avail == 0) {
            alive = 0;
        }
        pthread_mutex_unlock(&proto_lock);
#endif
        if (!alive) {
            return NULL;
        }
    }
}

/* Everything the chunk wrote, sent: flushed, then waited for until both pipes
 * are empty under the lock the readers send under. A character still cut at
 * the end is sent as bytes, so no byte is held past its chunk. */
static void output_drain(void) {
    fflush(stdout);
    fflush(stderr);
    for (int tries = 0; tries < 5000; tries++) {
        pthread_mutex_lock(&proto_lock);
        int pending = 0;
        for (int i = 0; i < 2; i++) {
            int avail = 0;
            if (kern_avail(readers[i].fd, &avail) == 0 && avail > 0) {
                pending = 1;
            }
        }
        if (!pending) {
            for (int i = 0; i < 2; i++) {
                if (readers[i].ncarry) {
                    send_output(readers[i].stream, readers[i].carry, readers[i].ncarry, 1);
                    readers[i].ncarry = 0;
                }
            }
            pthread_mutex_unlock(&proto_lock);
            return;
        }
        pthread_mutex_unlock(&proto_lock);
        kern_nap_ms(1);
    }
}

/* ---- the requests -------------------------------------------------------- */

/* A request is one flat JSON object: strings, numbers, booleans, null. */
typedef struct {
    char *id;     /* its JSON text, re-sent as written */
    char *op;
    char *code;
    char *path;
    long  line;
    int   has_line;
    char  error[200];
} Request;

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

static void put_utf8(KBuf *b, unsigned cp) {
    char u[4];
    if (cp < 0x80) {
        u[0] = (char)cp;
        kb_put(b, u, 1);
    } else if (cp < 0x800) {
        u[0] = (char)(0xc0 | (cp >> 6));
        u[1] = (char)(0x80 | (cp & 0x3f));
        kb_put(b, u, 2);
    } else if (cp < 0x10000) {
        u[0] = (char)(0xe0 | (cp >> 12));
        u[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
        u[2] = (char)(0x80 | (cp & 0x3f));
        kb_put(b, u, 3);
    } else {
        u[0] = (char)(0xf0 | (cp >> 18));
        u[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
        u[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
        u[3] = (char)(0x80 | (cp & 0x3f));
        kb_put(b, u, 4);
    }
}

static int hex4(const char *p, unsigned *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

/* a JSON string at p (its opening quote), unescaped into *out; the byte after
 * it, or NULL. A NUL escaped into it is refused: a chunk's source is text. */
static const char *parse_string(const char *p, char **out) {
    KBuf b = {0};
    kb_put(&b, "", 0);
    p++;
    while (*p && *p != '"') {
        if ((unsigned char)*p < 0x20) {
            free(b.p);
            return NULL;
        }
        if (*p != '\\') {
            kb_put(&b, p, 1);
            p++;
            continue;
        }
        p++;
        unsigned cp;
        switch (*p) {
        case '"': kb_put(&b, "\"", 1); break;
        case '\\': kb_put(&b, "\\", 1); break;
        case '/': kb_put(&b, "/", 1); break;
        case 'b': kb_put(&b, "\b", 1); break;
        case 'f': kb_put(&b, "\f", 1); break;
        case 'n': kb_put(&b, "\n", 1); break;
        case 'r': kb_put(&b, "\r", 1); break;
        case 't': kb_put(&b, "\t", 1); break;
        case 'u':
            if (!hex4(p + 1, &cp)) {
                free(b.p);
                return NULL;
            }
            p += 4;
            if (cp >= 0xd800 && cp <= 0xdbff) {
                unsigned lo;
                if (p[1] != '\\' || p[2] != 'u' || !hex4(p + 3, &lo) || lo < 0xdc00 || lo > 0xdfff) {
                    free(b.p);
                    return NULL;
                }
                cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                p += 6;
            } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                free(b.p);
                return NULL;
            }
            if (cp == 0) {
                free(b.p);
                return NULL;
            }
            put_utf8(&b, cp);
            break;
        default:
            free(b.p);
            return NULL;
        }
        p++;
    }
    if (*p != '"') {
        free(b.p);
        return NULL;
    }
    *out = b.p;
    return p + 1;
}

static void request_free(Request *r) {
    free(r->id);
    free(r->op);
    free(r->code);
    free(r->path);
}

/* 1 parsed; 0 with r->error said */
static int request_parse(const char *text, Request *r) {
    memset(r, 0, sizeof *r);
    const char *p = skip_ws(text);
    if (*p != '{') {
        snprintf(r->error, sizeof r->error, "a request is one JSON object on one line");
        return 0;
    }
    p = skip_ws(p + 1);
    while (*p && *p != '}') {
        char *key = NULL;
        if (*p != '"' || !(p = parse_string(p, &key))) {
            snprintf(r->error, sizeof r->error, "a request's keys are JSON strings");
            return 0;
        }
        p = skip_ws(p);
        if (*p != ':') {
            snprintf(r->error, sizeof r->error, "expected `:` after \"%.40s\"", key);
            free(key);
            return 0;
        }
        p = skip_ws(p + 1);
        const char *start = p;
        char *str = NULL;
        int is_string = *p == '"';
        if (is_string) {
            p = parse_string(p, &str);
            if (!p) {
                snprintf(r->error, sizeof r->error, "\"%.40s\" is not a valid JSON string", key);
                free(key);
                return 0;
            }
        } else if (*p == '-' || (*p >= '0' && *p <= '9')) {
            p++;
            while ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-') {
                p++;
            }
        } else if (strncmp(p, "true", 4) == 0 || strncmp(p, "null", 4) == 0) {
            p += 4;
        } else if (strncmp(p, "false", 5) == 0) {
            p += 5;
        } else {
            snprintf(r->error, sizeof r->error, "\"%.40s\": a request's values are strings, numbers, booleans "
                     "or null", key);
            free(key);
            return 0;
        }
        size_t raw = (size_t)(p - start);
        if (strcmp(key, "id") == 0) {
            free(r->id);
            r->id = malloc(raw + 1);
            if (!r->id) {
                abort();
            }
            memcpy(r->id, start, raw);
            r->id[raw] = '\0';
        } else if (strcmp(key, "op") == 0 && is_string) {
            free(r->op);
            r->op = str;
            str = NULL;
        } else if (strcmp(key, "code") == 0 && is_string) {
            free(r->code);
            r->code = str;
            str = NULL;
        } else if (strcmp(key, "path") == 0 && is_string) {
            free(r->path);
            r->path = str;
            str = NULL;
        } else if (strcmp(key, "line") == 0 && !is_string) {
            char *end;
            long v = strtol(start, &end, 10);
            if (end != p || v < 1 || v > 100000000) {
                snprintf(r->error, sizeof r->error, "\"line\" is a whole number from 1");
                free(key);
                free(str);
                return 0;
            }
            r->line = v;
            r->has_line = 1;
        } else {
            snprintf(r->error, sizeof r->error, "unknown field \"%.40s\", or not of its kind (the fields are: id, "
                     "op, code as text, line as a number, path as text)", key);
            free(key);
            free(str);
            return 0;
        }
        free(key);
        free(str);
        p = skip_ws(p);
        if (*p == ',') {
            p = skip_ws(p + 1);
        } else if (*p != '}') {
            snprintf(r->error, sizeof r->error, "expected `,` or `}`");
            return 0;
        }
    }
    if (*p != '}' || *skip_ws(p + 1)) {
        snprintf(r->error, sizeof r->error, "a request is one JSON object on one line");
        return 0;
    }
    return 1;
}

/* ---- replies ------------------------------------------------------------- */

/* `id` NULL for the running request's; `extra` a JSON member to add, or NULL */
static void send_reply(const char *id, int ok, const char *error, int exit_code, const char *extra) {
    KBuf line = {0};
    pthread_mutex_lock(&proto_lock);
    kb_str(&line, "{\"id\":");
    kb_str(&line, id ? id : current_id);
    kb_str(&line, ok ? ",\"done\":true,\"ok\":true" : ",\"done\":true,\"ok\":false");
    if (extra) {
        kb_str(&line, ",");
        kb_str(&line, extra);
    }
    if (error) {
        kb_str(&line, ",\"error\":");
        kb_json(&line, error, strlen(error));
    }
    if (exit_code >= 0) {
        char n[32];
        snprintf(n, sizeof n, ",\"exit\":%d", exit_code);
        kb_str(&line, n);
    }
    kb_str(&line, "}");
    proto_send_locked(&line);
    pthread_mutex_unlock(&proto_lock);
    free(line.p);
}

static void send_done(int ok, const char *error, int exit_code) {
    send_reply(NULL, ok, error, exit_code, NULL);
}

/* each diagnostic as --json-diagnostics writes it, inside a reply */
static void send_diagnostics(const gb_diagnostics *diags) {
    for (size_t i = 0; i < gb_diagnostics_count(diags); i++) {
        KMem m;
        if (!kmem_open(&m)) {
            continue;
        }
        gb_diag_write_json(m.f, gb_diagnostics_at(diags, i));
        size_t len = 0;
        char *json = kmem_take(&m, &len);
        if (!json) {
            continue;
        }
        while (len && (json[len - 1] == '\n' || json[len - 1] == '\r')) {
            json[--len] = '\0';
        }
        KBuf line = {0};
        pthread_mutex_lock(&proto_lock);
        kb_str(&line, "{\"id\":");
        kb_str(&line, current_id);
        kb_str(&line, ",\"diagnostic\":");
        kb_put(&line, json, len);
        kb_str(&line, "}");
        proto_send_locked(&line);
        pthread_mutex_unlock(&proto_lock);
        free(line.p);
        free(json);
    }
}

/* ---- the file a spawned actor re-reads ----------------------------------- */

/* A SPAWNED ACTOR IS A FRESH INTERPRETER THAT RE-READS THE PROGRAM'S SOURCE
 * FILE, registers its declarations and calls the function; it runs none of the
 * file's statements. A kernel's program is its chunks, so the kernel keeps
 * that file itself, and actors are pointed at it from the start: left to
 * fall back on the chunk's `path`, a spawn re-read the DOCUMENT as last
 * saved, which need not be what the session ran (increment 1's defect).
 *
 * It holds the session's declarations, the latest text of each by kind and
 * name (a cell run again replaces what it declared, so the child never meets
 * a function twice), and the libraries the session loaded, by their resolved
 * paths (gb_session_loads_source), since the file is not beside the document.
 * Written after every chunk, through a temporary and a rename; 0600, in a 0700
 * directory of its own, removed when the kernel ends. */
typedef struct {
    int   kind;
    char *name;
    char *text;
} KDecl;

static KDecl *decls;
static size_t ndecls;
static char actor_dir[4096];
static char actor_file[4200];

static void decl_put(int kind, const char *name, const char *text) {
    for (size_t i = 0; i < ndecls; i++) {
        if (decls[i].kind == kind && strcmp(decls[i].name, name) == 0) {
            free(decls[i].text);
            decls[i].text = strdup(text);
            if (!decls[i].text) {
                abort();
            }
            return;
        }
    }
    KDecl *grown = realloc(decls, sizeof *decls * (ndecls + 1));
    if (!grown) {
        abort();
    }
    decls = grown;
    decls[ndecls].kind = kind;
    decls[ndecls].name = strdup(name);
    decls[ndecls].text = strdup(text);
    if (!decls[ndecls].name || !decls[ndecls].text) {
        abort();
    }
    ndecls++;
}

/* the name a top-level statement declares, for the kinds an actor registers */
static const char *decl_name(const AstStmt *st) {
    switch (st->kind) {
    case AST_STMT_FUNCTION:
        return st->as.function.object ? NULL : st->as.function.name;
    case AST_STMT_SHAPE:
        return st->as.shape.name;
    case AST_STMT_MODIFIER:
        return st->as.modifier.name;
    case AST_STMT_WINDOW:
        return st->as.window.name;
    case AST_STMT_SERVER:
        return st->as.server.name;
    case AST_STMT_DATABASE:
        return st->as.database.name;
    case AST_STMT_SQL:
        return st->as.sql.name;
    case AST_STMT_LIBRARY:
        return st->as.library.name;
    default:
        return NULL;
    }
}

/* lines `from`..`to` (1-based) of `code`, each ending in a newline */
static char *code_lines(const char *code, int from, int to) {
    KBuf b = {0};
    int line = 1;
    const char *p = code;
    while (*p && line <= to) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (line >= from) {
            kb_put(&b, p, len);
            kb_put(&b, "\n", 1);
        }
        if (!nl) {
            break;
        }
        p = nl + 1;
        line++;
    }
    if (!b.p) {
        kb_put(&b, "", 0);
    }
    return b.p;
}

/* every declaration a chunk holds, its text taken from the chunk's own lines */
static void decls_record(AstStmtList program, const char *code, int first) {
    for (size_t i = 0; i < program.count; i++) {
        const AstStmt *st = program.items[i];
        const char *name = decl_name(st);
        if (!name || st->end_line <= 0) {
            continue;
        }
        int from = st->line - first + 1;
        int to = st->end_line - first + 1;
        if (st->end_column <= 1 && st->end_line > st->line) {
            to--;   /* the end is exclusive: a span ending at a line's start */
        }
        if (from < 1 || to < from) {
            continue;
        }
        char *text = code_lines(code, from, to);
        decl_put((int)st->kind, name, text);
        free(text);
    }
}

static void actor_file_write(void) {
    if (!*actor_file) {
        return;
    }
    char tmp[4300];
    snprintf(tmp, sizeof tmp, "%s.tmp", actor_file);
    /* GB_O_BINARY: this file is gBASIC SOURCE a child reads, so its bytes are
     * its own and Windows' text mode must not turn each "\n" into "\r\n"
     * (platform.h names the session cache that came back with a CR a line). */
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | GB_O_BINARY, 0600);
    if (fd < 0) {
        return;
    }
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmp);
        return;
    }
    fputs("' What a spawned actor of this gbasic --kernel session re-reads: the\n"
          "' session's declarations and the libraries it loaded. Its statements are\n"
          "' not here; an actor runs none.\n", f);
    char *loads = gb_session_loads_source();
    fputs(loads, f);
    free(loads);
    for (size_t i = 0; i < ndecls; i++) {
        fputs(decls[i].text, f);
    }
    /* gb_rename_replace, not rename(): the CRT's refuses a name that exists,
     * and this file is rewritten after every declaration. */
    if (fclose(f) != 0 || gb_rename_replace(tmp, actor_file) != 0) {
        unlink(tmp);
    }
}

static void actor_file_open(void) {
    /* gb_make_temp_dir, not mkdtemp: one call that is private on both platforms
     * -- 0700 on POSIX, an owner-only DACL on Windows, where mkdtemp does not
     * exist at all.
     *
     * TMPDIR IS READ HERE, as this function always read it. Passing NULL lets
     * the platform pick, and on Windows that is GetTempPathW, which reads TMP
     * and TEMP and NOT TMPDIR -- so the actor directory went to the user's
     * temporary folder instead of the one the caller named, and run_kernel's
     * check that the file is the kernel's own found an empty directory
     * (measured on the win11 VM, 2026-12-12; a regression this file introduced
     * the day before, when gb_make_temp_dir replaced mkdtemp). Naming the
     * directory keeps the old behaviour on POSIX exactly and gives Windows the
     * same one, without touching what temp_dir() means for a program. */
    const char *tmp = getenv("TMPDIR");
    if (gb_make_temp_dir(tmp && *tmp ? tmp : NULL, "gbasic-kernel-",
                         actor_dir, sizeof actor_dir) != 0) {
        actor_dir[0] = '\0';
        /* Never the document: a path no child can open, so spawn refuses and
           names it rather than running whatever is on disk. */
        gb_set_reexec_path("<the kernel could not write a file for actors>");
        return;
    }
    snprintf(actor_file, sizeof actor_file, "%s/session.bas", actor_dir);
    actor_file_write();
    gb_set_reexec_path(actor_file);
}

static void actor_file_close(void) {
    if (*actor_file) {
        unlink(actor_file);
        actor_file[0] = '\0';
    }
    if (*actor_dir) {
        rmdir(actor_dir);
        actor_dir[0] = '\0';
    }
    for (size_t i = 0; i < ndecls; i++) {
        free(decls[i].name);
        free(decls[i].text);
    }
    free(decls);
    decls = NULL;
    ndecls = 0;
}

/* ---- running a chunk ----------------------------------------------------- */

static volatile sig_atomic_t kernel_running = 0;

/* SIGUSR2 wakes the main thread from a call that sleeps, so it sees the flag
 * an interrupt request set; it asks for nothing itself */
static void kernel_on_wake(int sig) {
    (void)sig;
}

static void kernel_on_interrupt(int sig) {
    (void)sig;
    if (kernel_running) {
        gb_session_interrupt();
    }
}

/* the chunk with the newline that ends its last line, which the parser needs
 * and a notebook's cell often lacks */
static char *chunk_text(const char *code, const char *before, const char *after) {
    KBuf b = {0};
    kb_str(&b, before);
    kb_str(&b, code);
    if (!b.n || b.p[b.n - 1] != '\n') {
        kb_put(&b, "\n", 1);
    }
    kb_str(&b, after);
    return b.p;
}

/* 1 when the chunk ran to its end; *exit_code set when it asked to leave */
/* whether the chunk just run ended by an interrupt, read by answer_interrupt */
static int chunk_was_interrupted = 0;

static int run_chunk(const Request *r, int *exit_code) {
    const char *path = r->path && *r->path ? r->path : KERNEL_DEFAULT_PATH;
    int first = r->has_line ? (int)r->line : 1;
    gb_diagnostics diags;
    gb_diagnostics_init(&diags);
    AstStmtList program = ast_stmt_list_empty();
    char *text = chunk_text(r->code, "", "");
    int parsed = gb_parse_at(text, path, first, &program, &diags) == 0;
    free(text);
    if (!parsed) {
        /* A QUESTION, as at the prompt: `x + 1` is no statement, so it is
           asked as `print (...)`, on lines of its own so the cell's own lines
           keep their numbers and a trailing comment stays a comment. When that
           does not parse either, the cell's OWN diagnostic is the answer. */
        AstStmtList question = ast_stmt_list_empty();
        gb_diagnostics qd;
        gb_diagnostics_init(&qd);
        char *wrapped = chunk_text(r->code, "print (\n", ")\n");
        int asked = gb_parse_at(wrapped, path, first - 1, &question, &qd) == 0;
        free(wrapped);
        gb_diagnostics_free(&qd);
        if (asked) {
            ast_free_program(program);
            program = question;
            parsed = 1;
            gb_diagnostics_free(&diags);
            gb_diagnostics_init(&diags);
        } else {
            ast_free_program(question);
        }
    }
    if (!parsed) {
        ast_free_program(program);
        send_diagnostics(&diags);
        gb_diagnostics_free(&diags);
        return 0;
    }
    /* parse-time warnings, then the run's own diagnostics: the session owns
       the chunk from here (a function declared in it is called later) */
    send_diagnostics(&diags);
    gb_diagnostics_free(&diags);

    gb_diagnostics run_diags;
    gb_diagnostics_init(&run_diags);
    eval_set_source_path(path);
    gb_set_active_sink(&run_diags);
    kernel_running = 1;
    int failed = gb_session_run(program) != 0;
    /* The session owns `program` now and keeps it, so it is still whole here.
       A chunk that failed still registered its declarations, which were
       hoisted before its first statement, so they are recorded either way. */
    decls_record(program, r->code, first);
    actor_file_write();
    kernel_running = 0;
    gb_set_active_sink(NULL);
    output_drain();
    send_diagnostics(&run_diags);
    for (size_t i = 0; i < gb_diagnostics_count(&run_diags); i++) {
        const char *m = gb_diagnostics_at(&run_diags, i)->message;
        if (m && strcmp(m, "interrupted") == 0) {
            chunk_was_interrupted = 1;
        }
    }
    gb_diagnostics_free(&run_diags);
    *exit_code = gb_session_exit_code();
    return !failed;
}

/* One request line from the protocol's descriptor, NULL at its end. Read
 * through no FILE: the reader blocks here for as long as nothing is sent, and
 * a FILE's lock held that long would stop the exit's flush of every stream. */
static char *read_request_line(int fd) {
    static char buf[4096];
    static size_t have = 0, at = 0;
    static int ended = 0;
    KBuf b = {0};
    for (;;) {
        if (at == have) {
            if (ended) {
                break;
            }
            ssize_t got = read(fd, buf, sizeof buf);
            if (got < 0 && errno == EINTR) {
                continue;
            }
            if (got <= 0) {
                ended = 1;
                break;
            }
            have = (size_t)got;
            at = 0;
        }
        char *nl = memchr(buf + at, '\n', have - at);
        size_t take = nl ? (size_t)(nl - (buf + at)) : have - at;
        kb_put(&b, buf + at, take);
        at += take;
        if (nl) {
            at++;
            if (!b.p) {
                kb_put(&b, "", 0);
            }
            return b.p;
        }
    }
    if (b.n == 0) {
        free(b.p);
        return NULL;
    }
    return b.p;
}


/* ---- vars ------------------------------------------------------------------ */

/* At most this much of a value's text goes in a `vars` reply, cut at a whole
 * character and marked: a million-row frame's rendering is no listing. */
#define KERNEL_VAR_TEXT_MAX 200

static void var_one(const char *name, const char *kind, const char *text, size_t len, void *ctx) {
    KBuf *b = ctx;
    if (b->p[b->n - 1] != '[') {
        kb_put(b, ",", 1);
    }
    kb_str(b, "{\"name\":");
    kb_json(b, name, strlen(name));
    kb_str(b, ",\"kind\":");
    kb_json(b, kind, strlen(kind));
    size_t take = len > KERNEL_VAR_TEXT_MAX ? KERNEL_VAR_TEXT_MAX : len;
    int bad = 0;
    size_t whole = utf8_whole((const unsigned char *)text, take, &bad);
    if (bad) {
        kb_str(b, ",\"bytes\":");
        kb_base64(b, (const unsigned char *)text, take);
    } else {
        take = whole;
        kb_str(b, ",\"text\":");
        kb_json(b, text, take);
    }
    if (take < len) {
        char n[48];
        snprintf(n, sizeof n, ",\"cut\":true,\"length\":%zu", len);
        kb_str(b, n);
    }
    kb_str(b, "}");
}

static void send_vars(void) {
    KBuf b = {0};
    kb_str(&b, "[");
    gb_session_each_var(var_one, &b);
    kb_str(&b, "]");
    KBuf member = {0};
    kb_str(&member, "\"vars\":");
    kb_put(&member, b.p, b.n);
    send_reply(NULL, 1, NULL, -1, member.p);
    free(member.p);
    free(b.p);
}

/* ---- the requests, read by a thread of their own ------------------------- */

/* `interrupt` is answered by the reader itself, which is the point of having
 * one: the main thread is busy with the chunk it would stop. Every other
 * request is queued for the main thread in order, and a byte on the wake pipe
 * ends its wait, in the event loop or out of it. */
typedef struct KRequest {
    char *text;                 /* NULL: the end of input */
    struct KRequest *next;
} KRequest;

static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static KRequest *queue_head, *queue_tail;
static int wake_pipe[2] = { -1, -1 };

/* whether a chunk runs, and how many have finished, for an interrupt to wait on */
static pthread_mutex_t run_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t run_cond = PTHREAD_COND_INITIALIZER;
static int chunk_running = 0;
/* Whether each finished chunk ended by an interrupt, by its ordinal (the
 * value chunks_done took when it finished, less one) modulo the ring. Kept
 * apart from the running chunk's flag because the next chunk may start, and
 * clear that flag, before an interrupt waiting on this one gets the lock back
 * (six runs at once: a stopped chunk reported as not stopped, 5 in 18). */
#define KERNEL_OUTCOMES 256
static unsigned char chunk_outcome[KERNEL_OUTCOMES];
static char running_id[256] = "null";   /* the running chunk's id, as JSON */
static unsigned long chunks_done = 0;

/* How long an interrupt waits for the chunk to stop before saying it did not.
 * An interrupt is seen at a loop's next pass or a block's start, and by
 * `sleep`; a call into C that does not return (a child waited for, a read that
 * blocks) does not see it. */
#define KERNEL_INTERRUPT_GRACE_MS 2000

static void queue_push(char *text) {
    KRequest *r = calloc(1, sizeof *r);
    if (!r) {
        abort();
    }
    r->text = text;
    pthread_mutex_lock(&queue_lock);
    if (queue_tail) {
        queue_tail->next = r;
    } else {
        queue_head = r;
    }
    queue_tail = r;
    pthread_mutex_unlock(&queue_lock);
    kern_wake_poke(wake_pipe[1]);
}

/* 1 with *text set (NULL at the end of input), 0 when nothing is queued */
static int queue_pop(char **text) {
    pthread_mutex_lock(&queue_lock);
    KRequest *r = queue_head;
    if (r) {
        queue_head = r->next;
        if (!queue_head) {
            queue_tail = NULL;
        }
    }
    pthread_mutex_unlock(&queue_lock);
    if (!r) {
        return 0;
    }
    *text = r->text;
    free(r);
    return 1;
}

static void wake_drain(void) {
    kern_wake_drain(wake_pipe[0]);
}

static void ts_add_ms(struct timespec *t, long ms) {
    t->tv_sec += ms / 1000;
    t->tv_nsec += (ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) {
        t->tv_sec++;
        t->tv_nsec -= 1000000000L;
    }
}

static int ts_before(const struct timespec *a, const struct timespec *b) {
    return a->tv_sec < b->tv_sec || (a->tv_sec == b->tv_sec && a->tv_nsec < b->tv_nsec);
}

static void answer_interrupt(const char *id) {
    pthread_mutex_lock(&run_lock);
    if (!chunk_running) {
        pthread_mutex_unlock(&run_lock);
        send_reply(id, 1, NULL, -1, "\"interrupted\":false");
        return;
    }
    unsigned long seq = chunks_done;
    /* The chunk running when the interrupt was READ, which need not be the
       one sent just before it: requests queue, so a notebook that sends
       `run` then `interrupt` without waiting can stop an earlier chunk. The
       reply names the one it stopped. */
    char target[256];
    snprintf(target, sizeof target, "%s", running_id);
    struct timespec end;
    clock_gettime(CLOCK_REALTIME, &end);
    ts_add_ms(&end, KERNEL_INTERRUPT_GRACE_MS);
    /* Asked again every 100 ms while the grace lasts: one asked while the
       chunk is still being parsed, before it can be seen, is not lost.

       THE ASKING AND THE WAKING ARE APART. The flag is set here, under
       run_lock, and only while the chunk it is for still runs: main marks a
       chunk ended under the same lock, and a flag left from it is cleared
       when the next one starts. The signal only wakes a call that sleeps
       (`sleep`, a poll) and asks for nothing. It used to be SIGINT, whose
       handler set the flag, so a SIGINT delivered late could have set it for
       the NEXT chunk. That was suspected, never seen: the failures under
       load were the outcome race chunk_outcome closes. */
    int stopped = 0, ended = 0;
    for (;;) {
        if (chunk_running && chunks_done == seq) {
            gb_session_interrupt();
            kern_wake_main();
        }
        struct timespec step;
        clock_gettime(CLOCK_REALTIME, &step);
        ts_add_ms(&step, 100);
        if (ts_before(&end, &step)) {
            step = end;
        }
        int rc = 0;
        while (chunks_done == seq && rc != ETIMEDOUT) {
            rc = pthread_cond_timedwait(&run_cond, &run_lock, &step);
        }
        if (chunks_done != seq) {
            ended = 1;
            /* the chunk that was running is the one that finished as number
               seq; more than the ring finishing since cannot be told apart */
            stopped = chunks_done - seq <= KERNEL_OUTCOMES && chunk_outcome[seq % KERNEL_OUTCOMES];
            break;
        }
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        if (!ts_before(&now, &end)) {
            break;
        }
    }
    pthread_mutex_unlock(&run_lock);
    if (stopped) {
        char member[300];
        snprintf(member, sizeof member, "\"interrupted\":true,\"stopped\":%s", target);
        send_reply(id, 1, NULL, -1, member);
    } else if (ended) {
        /* it finished on its own before the interrupt was seen */
        send_reply(id, 1, NULL, -1, "\"interrupted\":false");
    } else {
        char msg[400];
        snprintf(msg, sizeof msg,
                 "the chunk did not stop within %d ms: it is inside a call that does not look for an "
                 "interrupt (a child waited for, a read that blocks). The interrupt stays asked for, so "
                 "once that call returns the chunk stops at its next loop pass or block, or runs to its "
                 "end if none is left; if the call never returns the session is lost, and restarting "
                 "the kernel is the way out",
                 KERNEL_INTERRUPT_GRACE_MS);
        send_reply(id, 0, msg, -1, "\"interrupted\":false");
    }
}

static char *read_request_line(int fd);

static void *request_loop(void *arg) {
    int fd = *(int *)arg;
    char *text;
    while ((text = read_request_line(fd)) != NULL) {
        Request r;
        if (request_parse(text, &r) && r.op && strcmp(r.op, "interrupt") == 0) {
            char id[256];
            snprintf(id, sizeof id, "%s", r.id && *r.id ? r.id : "null");
            request_free(&r);
            free(text);
            answer_interrupt(id);
            continue;
        }
        request_free(&r);
        queue_push(text);
    }
    queue_push(NULL);
    return NULL;
}

/* Between chunks: serve the event loop until a request arrives, or wait for
 * one when there is nothing to serve. What a handler or watcher reports here
 * belongs to no request, so it goes out with id null. 1 when a handler asked
 * the kernel to leave, with *exit_code set. */
static int wait_for_request(int *exit_code) {
    for (;;) {
        pthread_mutex_lock(&queue_lock);
        int queued = queue_head != NULL;
        pthread_mutex_unlock(&queue_lock);
        if (queued) {
            return 0;
        }
        if (gb_session_loop_has_work()) {
            gb_diagnostics diags;
            gb_diagnostics_init(&diags);
            gb_set_active_sink(&diags);
            gb_session_serve_until(wake_pipe[0]);
            gb_set_active_sink(NULL);
            if (gb_diagnostics_count(&diags)) {
                output_drain();
                send_diagnostics(&diags);
            }
            gb_diagnostics_free(&diags);
            if (gb_session_exit_code() >= 0) {
                *exit_code = gb_session_exit_code();
                return 1;
            }
        } else if (!kern_wake_wait(wake_pipe[0])) {
            return 0;
        }
        wake_drain();
    }
}

int kernel_main(void) {
    if (!gb_net_init()) {   /* the wake channel is a socket; see the block above */
        fprintf(stderr, "gbasic --kernel: could not start its sockets\n");
        return 2;
    }
    /* the protocol's own ends, kept from the program's */
    int in_fd = dup(STDIN_FILENO);
    proto_fd = dup(STDOUT_FILENO);
    int out_pipe[2], err_pipe[2];
    if (in_fd < 0 || proto_fd < 0 || kern_pipe(out_pipe) != 0 || kern_pipe(err_pipe) != 0) {
        fprintf(stderr, "gbasic --kernel: could not set up its streams: %s\n", strerror(errno));
        return 2;
    }
    kern_no_inherit(in_fd);
    kern_no_inherit(proto_fd);
    kern_no_inherit(out_pipe[0]);
    kern_no_inherit(err_pipe[0]);
    int devnull = open(KERN_DEVNULL, O_RDONLY);
    if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        close(devnull);
        KERN_STD_FOLLOW(STDIN_FILENO, STD_INPUT_HANDLE);
    }
    fflush(stdout);
    fflush(stderr);
    dup2(out_pipe[1], STDOUT_FILENO);
    dup2(err_pipe[1], STDERR_FILENO);
    KERN_STD_FOLLOW(STDOUT_FILENO, STD_OUTPUT_HANDLE);
    KERN_STD_FOLLOW(STDERR_FILENO, STD_ERROR_HANDLE);
    close(out_pipe[1]);
    close(err_pipe[1]);
    gb_stdout_line_buffered();

    readers[0] = (Reader){ out_pipe[0], "out", {0}, 0 };
    readers[1] = (Reader){ err_pipe[0], "err", {0}, 0 };
    pthread_t threads[2];
#ifndef _WIN32
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);   /* SIGINT is the main thread's */
#endif
    for (int i = 0; i < 2; i++) {
        pthread_create(&threads[i], NULL, reader_loop, &readers[i]);
    }
#ifndef _WIN32
    pthread_sigmask(SIG_SETMASK, &old, NULL);
#endif
    /* Ctrl-C ends the running chunk, not the kernel. gb_on_signal has a
     * Windows body of its own (a console handler), so this line is portable. */
    gb_on_signal(SIGINT, kernel_on_interrupt, 1);
    kern_claim_break();   /* and Ctrl-Break on Windows, which can be SENT */
#ifndef _WIN32
    {
        /* no SA_RESTART: a call it lands in returns, as Ctrl-C's would */
        struct sigaction wake;
        memset(&wake, 0, sizeof wake);
        wake.sa_handler = kernel_on_wake;
        sigemptyset(&wake.sa_mask);
        sigaction(SIGUSR2, &wake, NULL);
    }
#else
    (void)kernel_on_wake;   /* nothing to wake a sleeping call here; see kern_wake_main */
#endif

    gb_session_open();
    actor_file_open();
    eval_set_source_path(KERNEL_DEFAULT_PATH);
    eval_set_json_diagnostics(1);

    {
        KBuf ready = {0};
        char head[160];
        snprintf(head, sizeof head, "{\"kernel\":\"gbasic\",\"version\":\"%s\",\"protocol\":%d}",
                 gb_runtime_version(), KERNEL_PROTOCOL);
        kb_str(&ready, head);
        proto_send(&ready);
        free(ready.p);
    }

    if (kern_wake_pair(wake_pipe) != 0) {
        fprintf(stderr, "gbasic --kernel: could not set up its streams: %s\n", strerror(errno));
        return 2;
    }
#ifndef _WIN32
    kern_main_thread = pthread_self();   /* SIGUSR2's target; see kern_wake_main */
#endif
    gb_session_defer_loop(1);
    pthread_t request_thread;
#ifndef _WIN32
    pthread_sigmask(SIG_BLOCK, &all, &old);
#endif
    pthread_create(&request_thread, NULL, request_loop, &in_fd);
#ifndef _WIN32
    pthread_sigmask(SIG_SETMASK, &old, NULL);
#endif

    int status = 0;
    char *text;
    for (;;) {
        int exit_code = -1;
        if (wait_for_request(&exit_code)) {
            set_current_id("null");
            send_done(1, NULL, exit_code);
            status = exit_code;
            break;
        }
        if (!queue_pop(&text)) {
            continue;
        }
        if (!text) {
            break;
        }
        if (!*skip_ws(text)) {
            free(text);
            continue;
        }
        Request r;
        int ok = request_parse(text, &r);
        free(text);
        set_current_id(r.id);
        if (!ok) {
            send_done(0, r.error, -1);
        } else if (!r.op) {
            send_done(0, "a request names its op (run, interrupt, vars or shutdown)", -1);
        } else if (strcmp(r.op, "run") == 0) {
            if (!r.code) {
                send_done(0, "run needs its code, as text", -1);
            } else {
                /* the running chunk owns Ctrl-Break; see kern_claim_break */
                kern_claim_break();
                pthread_mutex_lock(&run_lock);
                chunk_running = 1;
                chunk_was_interrupted = 0;
                snprintf(running_id, sizeof running_id, "%s", r.id && *r.id ? r.id : "null");
                pthread_mutex_unlock(&run_lock);
                int ran = run_chunk(&r, &exit_code);
                /* No longer running BEFORE its done is sent: an interrupt read
                   after that line must not take this chunk's end for its own. */
                pthread_mutex_lock(&run_lock);
                chunk_running = 0;
                pthread_mutex_unlock(&run_lock);
                /* `exit(n)` ended it on purpose, which is no failure */
                send_done(ran || exit_code >= 0, NULL, exit_code);
                pthread_mutex_lock(&run_lock);
                chunk_outcome[chunks_done % KERNEL_OUTCOMES] = (unsigned char)chunk_was_interrupted;
                chunks_done++;
                pthread_cond_broadcast(&run_cond);
                pthread_mutex_unlock(&run_lock);
                if (exit_code >= 0) {
                    status = exit_code;
                    request_free(&r);
                    break;
                }
            }
        } else if (strcmp(r.op, "vars") == 0) {
            send_vars();
        } else if (strcmp(r.op, "shutdown") == 0) {
            send_done(1, NULL, -1);
            request_free(&r);
            break;
        } else {
            char msg[160];
            snprintf(msg, sizeof msg, "unknown op \"%.40s\" (the ops are: run, interrupt, vars, shutdown)", r.op);
            send_done(0, msg, -1);
        }
        request_free(&r);
        set_current_id("null");
    }
    gb_session_close();
    actor_file_close();
    output_drain();
    /* The request thread may still be blocked reading the protocol's
       descriptor; the process's exit ends it. */
    return status;
}

