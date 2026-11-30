/* `gbasic --kernel`: a live session as a protocol (docs/kernel_design.md).
 *
 * The prompt's session (gb_session_open/run/close) with a machine at the other
 * end instead of a person: newline-delimited JSON requests on stdin, replies on
 * stdout, so a notebook (gBASIC Studio's live mode, first) can run one section
 * against the state the sections before it left. Increment 1: run, output
 * framing, the document's line numbers, SIGINT.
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

#define _POSIX_C_SOURCE 200809L

#include "kernel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

int kernel_main(void) {
    fprintf(stderr, "gbasic --kernel is not available on Windows yet\n");
    return 2;
}

#else

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "ast.h"
#include "diagnostics.h"
#include "eval.h"
#include "gbasic.h"
#include "platform.h"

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
    if (ioctl(r->fd, FIONREAD, &avail) < 0) {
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
        struct pollfd p = { r->fd, POLLIN, 0 };
        int rc = poll(&p, 1, -1);
        if (rc < 0 && errno == EINTR) {
            continue;
        }
        pthread_mutex_lock(&proto_lock);
        int alive = rc > 0 && reader_pump(r);
        int avail = 0;
        if (alive && (p.revents & (POLLHUP | POLLERR)) && ioctl(r->fd, FIONREAD, &avail) == 0 && avail == 0) {
            alive = 0;
        }
        pthread_mutex_unlock(&proto_lock);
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
    struct timespec nap = { 0, 1000000 };
    for (int tries = 0; tries < 5000; tries++) {
        pthread_mutex_lock(&proto_lock);
        int pending = 0;
        for (int i = 0; i < 2; i++) {
            int avail = 0;
            if (ioctl(readers[i].fd, FIONREAD, &avail) == 0 && avail > 0) {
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
        nanosleep(&nap, NULL);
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

static void send_done(int ok, const char *error, int exit_code) {
    KBuf line = {0};
    kb_str(&line, "{\"id\":");
    kb_str(&line, current_id);
    kb_str(&line, ok ? ",\"done\":true,\"ok\":true" : ",\"done\":true,\"ok\":false");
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
    proto_send(&line);
    free(line.p);
}

/* each diagnostic as --json-diagnostics writes it, inside a reply */
static void send_diagnostics(const gb_diagnostics *diags) {
    for (size_t i = 0; i < gb_diagnostics_count(diags); i++) {
        char *json = NULL;
        size_t len = 0;
        FILE *m = open_memstream(&json, &len);
        if (!m) {
            continue;
        }
        gb_diag_write_json(m, gb_diagnostics_at(diags, i));
        fclose(m);
        while (len && (json[len - 1] == '\n' || json[len - 1] == '\r')) {
            json[--len] = '\0';
        }
        KBuf line = {0};
        kb_str(&line, "{\"id\":");
        kb_str(&line, current_id);
        kb_str(&line, ",\"diagnostic\":");
        kb_put(&line, json, len);
        kb_str(&line, "}");
        proto_send(&line);
        free(line.p);
        free(json);
    }
}

/* ---- running a chunk ----------------------------------------------------- */

static volatile sig_atomic_t kernel_running = 0;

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
    kernel_running = 0;
    gb_set_active_sink(NULL);
    output_drain();
    send_diagnostics(&run_diags);
    gb_diagnostics_free(&run_diags);
    *exit_code = gb_session_exit_code();
    return !failed;
}

static char *read_request_line(FILE *in) {
    KBuf b = {0};
    int c;
    while ((c = getc(in)) != EOF) {
        if (c == '\n') {
            break;
        }
        char ch = (char)c;
        kb_put(&b, &ch, 1);
    }
    if (c == EOF && b.n == 0) {
        free(b.p);
        return NULL;
    }
    if (!b.p) {
        kb_put(&b, "", 0);
    }
    return b.p;
}

static void set_cloexec(int fd) {
    int flags = fcntl(fd, F_GETFD);
    if (flags >= 0) {
        fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
}

int kernel_main(void) {
    /* the protocol's own ends, kept from the program's */
    int in_fd = dup(STDIN_FILENO);
    proto_fd = dup(STDOUT_FILENO);
    int out_pipe[2], err_pipe[2];
    if (in_fd < 0 || proto_fd < 0 || pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
        fprintf(stderr, "gbasic --kernel: could not set up its streams: %s\n", strerror(errno));
        return 2;
    }
    set_cloexec(in_fd);
    set_cloexec(proto_fd);
    set_cloexec(out_pipe[0]);
    set_cloexec(err_pipe[0]);
    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        close(devnull);
    }
    fflush(stdout);
    fflush(stderr);
    dup2(out_pipe[1], STDOUT_FILENO);
    dup2(err_pipe[1], STDERR_FILENO);
    close(out_pipe[1]);
    close(err_pipe[1]);
    gb_stdout_line_buffered();

    readers[0] = (Reader){ out_pipe[0], "out", {0}, 0 };
    readers[1] = (Reader){ err_pipe[0], "err", {0}, 0 };
    pthread_t threads[2];
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);   /* SIGINT is the main thread's */
    for (int i = 0; i < 2; i++) {
        pthread_create(&threads[i], NULL, reader_loop, &readers[i]);
    }
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    gb_on_signal(SIGINT, kernel_on_interrupt, 1);

    gb_session_open();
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

    FILE *in = fdopen(in_fd, "r");
    int status = 0;
    char *text;
    while (in && (text = read_request_line(in)) != NULL) {
        if (!*skip_ws(text)) {
            free(text);
            continue;
        }
        Request r;
        int ok = request_parse(text, &r);
        free(text);
        snprintf(current_id, sizeof current_id, "%s", r.id && *r.id ? r.id : "null");
        if (!ok) {
            send_done(0, r.error, -1);
        } else if (!r.op) {
            send_done(0, "a request names its op (run or shutdown)", -1);
        } else if (strcmp(r.op, "run") == 0) {
            if (!r.code) {
                send_done(0, "run needs its code, as text", -1);
            } else {
                int exit_code = -1;
                int ran = run_chunk(&r, &exit_code);
                /* `exit(n)` ended it on purpose, which is no failure */
                send_done(ran || exit_code >= 0, NULL, exit_code);
                if (exit_code >= 0) {
                    status = exit_code;
                    request_free(&r);
                    break;
                }
            }
        } else if (strcmp(r.op, "shutdown") == 0) {
            send_done(1, NULL, -1);
            request_free(&r);
            break;
        } else {
            char msg[160];
            snprintf(msg, sizeof msg, "unknown op \"%.40s\" (the ops are: run, shutdown)", r.op);
            send_done(0, msg, -1);
        }
        request_free(&r);
        snprintf(current_id, sizeof current_id, "null");
    }
    gb_session_close();
    output_drain();
    if (in) {
        fclose(in);
    }
    return status;
}

#endif
