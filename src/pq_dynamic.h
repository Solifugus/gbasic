/* SPDX-License-Identifier: Apache-2.0 */
#ifndef GBASIC_PQ_DYNAMIC_H
#define GBASIC_PQ_DYNAMIC_H

/* LIBPQ IS OPENED, NOT LINKED, ON WINDOWS -- and the reason is not libpq.
 *
 * MSYS2 builds libpq as a DLL only, so a link-time -lpq must sit after
 * -Wl,-Bdynamic with Qt. That much would be a link line. The consequence is
 * not: AOT_LDLIBS_NOQT, the link `gbasic --build` uses for a program that
 * opens no window, strips Qt and adds -static, where there is no libpq.a to
 * resolve -- and striking -lpq off instead leaves EVERY built program with
 * undefined PQ* symbols, since libgbasic.a's eval.o carries the pg module
 * whether a program calls it or not. Every executable --build makes would need
 * libpq.dll, libssl, libcrypto, libintl and libiconv beside it, batch jobs and
 * servers included. docs/windows_port_status.md §50.3 rules the other way: a
 * standalone application carries only the dependencies it really needs, which
 * is Qt-only-when-used applied to a database.
 *
 * So the DLL is opened on first use. docs/dependency_linking_design.md said
 * `dlopen` for exactly this library before the port began, and src/jit.c has
 * done it for LLVM at ninety functions since: the shape here is its shape.
 * Each signature comes from libpq-fe.h through __typeof__(&f), so no prototype
 * is written twice and a libpq that changed one would fail to COMPILE rather
 * than crash. The #defines below send every existing call site through the
 * table without touching one of them.
 *
 * Linux links libpq the ordinary way, from the distribution's package, and
 * this header defines nothing there.
 */

#if HAVE_LIBPQ && defined(_WIN32)

#define GB_PQ_FUNCTIONS(X) \
    X(PQcancel) \
    X(PQclear) \
    X(PQcmdStatus) \
    X(PQcmdTuples) \
    X(PQconnectdbParams) \
    X(PQdescribePrepared) \
    X(PQerrorMessage) \
    X(PQescapeIdentifier) \
    X(PQexec) \
    X(PQexecParams) \
    X(PQexecPrepared) \
    X(PQfinish) \
    X(PQfname) \
    X(PQfreeCancel) \
    X(PQfreemem) \
    X(PQftype) \
    X(PQgetCancel) \
    X(PQgetisnull) \
    X(PQgetResult) \
    X(PQgetvalue) \
    X(PQhost) \
    X(PQhostaddr) \
    X(PQnfields) \
    X(PQnparams) \
    X(PQntuples) \
    X(PQparamtype) \
    X(PQprepare) \
    X(PQputCopyData) \
    X(PQputCopyEnd) \
    X(PQresultErrorField) \
    X(PQresultErrorMessage) \
    X(PQresultStatus) \
    X(PQsendQuery) \
    X(PQsendQueryParams) \
    X(PQsendQueryPrepared) \
    X(PQsetSingleRowMode) \
    X(PQsslInUse) \
    X(PQstatus) \
    X(PQtransactionStatus)

#define GB_PQ_MEMBER(f) __typeof__(&f) f;
static struct {
    GB_PQ_FUNCTIONS(GB_PQ_MEMBER)
    void *handle;
    const char *missing;   /* the first name not found, for the message */
} gb_pq;

/* Opened once, on the first pg.connect. A failure is remembered rather than
 * retried: a program that connects in a loop would otherwise pay a failed
 * LoadLibrary every time, and the answer will not have changed.
 *
 * THE MESSAGE NAMES THE FILE, because this is a state neither the Linux build
 * nor the compiled-out one can reach: pg support IS in this binary, and the
 * library it needs is not on this machine. "pg is not in this build" would be
 * a lie and "could not load" tells nobody what to do. */
static const char *gb_pq_load(void) {
    if (gb_pq.handle) {
        return NULL;
    }
    if (gb_pq.missing) {
        return gb_pq.missing;
    }
    void *h = gb_dl_open("libpq.dll");
    if (!h) {
        return gb_pq.missing =
            "libpq.dll could not be loaded, so PostgreSQL is unavailable: this "
            "gbasic was built with pg support, but the PostgreSQL client "
            "library is not beside it or on the PATH";
    }
    GbDlFn sym;
#define GB_PQ_BIND(f) \
    if (!(sym = gb_dl_sym(h, #f))) { \
        gb_dl_close(h); \
        return gb_pq.missing = "libpq.dll is missing " #f \
            ", so it is too old for this gbasic"; \
    } \
    gb_pq.f = (__typeof__(&f))sym;
    GB_PQ_FUNCTIONS(GB_PQ_BIND)
#undef GB_PQ_BIND
    gb_pq.handle = h;
    return NULL;
}

/* Every call site, redirected. Written out because a macro cannot emit a
 * #define; the list above is the one that must stay in step. */
#define PQcancel gb_pq.PQcancel
#define PQclear gb_pq.PQclear
#define PQcmdStatus gb_pq.PQcmdStatus
#define PQcmdTuples gb_pq.PQcmdTuples
#define PQconnectdbParams gb_pq.PQconnectdbParams
#define PQdescribePrepared gb_pq.PQdescribePrepared
#define PQerrorMessage gb_pq.PQerrorMessage
#define PQescapeIdentifier gb_pq.PQescapeIdentifier
#define PQexec gb_pq.PQexec
#define PQexecParams gb_pq.PQexecParams
#define PQexecPrepared gb_pq.PQexecPrepared
#define PQfinish gb_pq.PQfinish
#define PQfname gb_pq.PQfname
#define PQfreeCancel gb_pq.PQfreeCancel
#define PQfreemem gb_pq.PQfreemem
#define PQftype gb_pq.PQftype
#define PQgetCancel gb_pq.PQgetCancel
#define PQgetisnull gb_pq.PQgetisnull
#define PQgetResult gb_pq.PQgetResult
#define PQgetvalue gb_pq.PQgetvalue
#define PQhost gb_pq.PQhost
#define PQhostaddr gb_pq.PQhostaddr
#define PQnfields gb_pq.PQnfields
#define PQnparams gb_pq.PQnparams
#define PQntuples gb_pq.PQntuples
#define PQparamtype gb_pq.PQparamtype
#define PQprepare gb_pq.PQprepare
#define PQputCopyData gb_pq.PQputCopyData
#define PQputCopyEnd gb_pq.PQputCopyEnd
#define PQresultErrorField gb_pq.PQresultErrorField
#define PQresultErrorMessage gb_pq.PQresultErrorMessage
#define PQresultStatus gb_pq.PQresultStatus
#define PQsendQuery gb_pq.PQsendQuery
#define PQsendQueryParams gb_pq.PQsendQueryParams
#define PQsendQueryPrepared gb_pq.PQsendQueryPrepared
#define PQsetSingleRowMode gb_pq.PQsetSingleRowMode
#define PQsslInUse gb_pq.PQsslInUse
#define PQstatus gb_pq.PQstatus
#define PQtransactionStatus gb_pq.PQtransactionStatus

#endif   /* HAVE_LIBPQ && _WIN32 */

#endif   /* GBASIC_PQ_DYNAMIC_H */
