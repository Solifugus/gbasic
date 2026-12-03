#include <ctype.h>
#include "gbasic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "window_check.h"
#include "lexer.h"
#include "deprecated.h"

/* Reentrant parse core (src/parser.y). Threads the sink and path straight into a
 * stack-allocated per-parse context, touching no file-scope parser state — so
 * concurrent gb_parse calls in one process share nothing. Declared here rather
 * than in a header because it is not yet part of a public interface. */
extern int parse_source_reentrant_at(const char *source, const char *path,
                                     int first_line,
                                     gb_diagnostics *diags, AstStmtList *out_program);
extern int parse_source_reentrant(const char *source, const char *path,
                                  gb_diagnostics *diags, AstStmtList *out_program);

/* ---- PLAT-WEB-5: load-time validation of `server` declarative blocks --------
 *
 * Everything in the design draft's §8 that is diagnosable WITHOUT I/O happens
 * here, on the AST, reported into the same sink as parse errors — which is what
 * puts the whole list into --json-diagnostics and Studio's error attribution
 * for free. Deliberately runtime instead: certificate file existence, port
 * availability, static directory existence.
 *
 * The head-option literal rule is load-bearing: option VALUES must be number /
 * string / true / false literals, and that restriction is what makes duplicate
 * hosts, worker counts and ports statically decidable at all. Computed
 * configuration belongs to the library layer underneath (webserver.listen), not
 * to the block. */

typedef struct {
    gb_diagnostics *diags;
    const char *path;
    int errors;
    /* the code srv_error reports under: 0 is the server block's, and the
       G-SQL check borrows the option checker under its own */
    int code;
} SrvCheck;

static void srv_error(SrvCheck *chk, int line, int column, const char *fmt, ...);

#include <stdarg.h>
static void srv_error(SrvCheck *chk, int line, int column, const char *fmt, ...) {
    char message[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(message, sizeof(message), fmt, ap);
    va_end(ap);
    gb_span span = {line, column, line, column};
    gb_report_to(chk->diags, chk->code ? (gb_diag_code)chk->code : GB_DIAG_SERVER_BLOCK, 0, chk->path,
                 span, message);
    chk->errors++;
}

#if GBASIC_GSQL
#include "gsql/sql.h"
#endif

static void gsq_error(SrvCheck *chk, int line, int column, const char *fmt, ...) {
    char message[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(message, sizeof(message), fmt, ap);
    va_end(ap);
    gb_span span = {line, column, line, column};
    gb_report_to(chk->diags, GB_DIAG_GSQL_BLOCK, 0, chk->path, span, message);
    chk->errors++;
}

static int srv_is_verb(const char *word) {
    static const char *verbs[] = {"get", "post", "put", "delete", "patch",
                                  "head", "options", "stream", NULL};
    for (size_t i = 0; verbs[i]; i++) {
        if (strcmp(word, verbs[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/* The effective method a handler answers: `stream` endpoints are GETs on the
 * wire (an SSE client GETs the path), so a stream and a get on the same path
 * collide and the duplicate check must see them as one method. */
static const char *srv_method_of(const AstServerItem *item) {
    return strcmp(item->word, "stream") == 0 ? "get" : item->word;
}

/* Path pattern shape, mirrored from stdlib/web.bas `_segment_of`: static
 * segments rank 2, `{name}` rank 1, `{name...}` rank 0 and last-only. Two
 * routes tie (can never be told apart) when every position has the same rank
 * and equal static text — web.routes' `_same_shape`, restated in C so the
 * refusal happens at load time with a file:line. */
#define SRV_MAX_SEGMENTS 32

typedef struct {
    int count;
    int rank[SRV_MAX_SEGMENTS];              /* 2 static, 1 param, 0 rest */
    const char *text[SRV_MAX_SEGMENTS];      /* start of segment text */
    int length[SRV_MAX_SEGMENTS];
} SrvShape;

static int srv_ident_span(const char *s, int len) {
    if (len <= 0) {
        return 0;
    }
    if (!((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z') || s[0] == '_')) {
        return 0;
    }
    for (int i = 1; i < len; i++) {
        if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') ||
              (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) {
            return 0;
        }
    }
    return 1;
}

/* Does the route path capture `name`, as {name} or {name...}? */
static int srv_path_captures(const char *path, const char *name) {
    size_t n = strlen(name);
    for (const char *p = path ? strchr(path, '{') : NULL; p; p = strchr(p + 1, '{')) {
        if (strncmp(p + 1, name, n) == 0 &&
            (p[1 + n] == '}' || strncmp(p + 1 + n, "...}", 4) == 0)) {
            return 1;
        }
    }
    return 0;
}

/* A lock naming a data type rather than a shape (the parser's own list; a
 * three-letter capital name is a currency). */
static int srv_lock_is_scalar(const AstTypeLock *lock) {
    static const char *const types[] = {
        "number", "string", "text", "boolean", "date", "time", "datetime",
        "duration", "money", "file", "dir", "vector", NULL
    };
    for (int i = 0; types[i]; i++) {
        if (strcmp(types[i], lock->name) == 0) {
            return 1;
        }
    }
    return strlen(lock->name) == 3 && isupper((unsigned char)lock->name[0]) &&
           isupper((unsigned char)lock->name[1]) && isupper((unsigned char)lock->name[2]);
}

/* A HANDLER'S PARAMETERS (docs/web_openapi_console_design.md §3.1, §6
 * rulings 1 and 2). The first is the request, as it has always been; each
 * after it is filled by the server and converted by its lock as a function's
 * argument is: a name the path captures from the path, `body` from the
 * request's JSON body, any other from the query string, where a literal
 * default makes it optional. What could never take effect is refused. */
static void srv_check_params(SrvCheck *chk, const AstServerItem *item) {
    const AstNameList *ps = &item->params;
    if (ps->count < 1) {
        srv_error(chk, item->line, item->column,
                  "%s \"%s\": a handler takes the request first, as ( req )",
                  item->word, item->path);
        return;
    }
    if ((ps->locks && ps->locks[0].name) || (ps->defaults && ps->defaults[0])) {
        srv_error(chk, item->line, item->column,
                  "%s \"%s\": the first parameter, %s, is the request, so it takes no %s"
                  " -- write ( req, ... ) and put what the request carries after it",
                  item->word, item->path, ps->items[0],
                  ps->locks && ps->locks[0].name ? "type" : "default");
    }
    int has_body = strcmp(item->word, "post") == 0 || strcmp(item->word, "put") == 0 ||
                   strcmp(item->word, "patch") == 0 || strcmp(item->word, "delete") == 0;
    for (size_t i = 1; i < ps->count; i++) {
        const char *name = ps->items[i];
        const AstTypeLock *lock = ps->locks && ps->locks[i].name ? &ps->locks[i] : NULL;
        int has_default = ps->defaults && ps->defaults[i];
        if (strcmp(name, ps->items[0]) == 0) {
            continue;   /* a repeated parameter is the function rule's to refuse */
        }
        if (srv_path_captures(item->path, name)) {
            if (has_default) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": %s is captured from the path, which always has it,"
                          " so it cannot have a default", item->word, item->path, name);
            }
            if (lock && !srv_lock_is_scalar(lock)) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": %s is captured from the path as text, which cannot"
                          " convert into %s, a shape", item->word, item->path, name, lock->name);
            }
        } else if (strcmp(name, "body") == 0) {
            if (!has_body) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": a %s request has no body to give body; a body"
                          " comes with post, put, patch or delete", item->word, item->path,
                          item->word);
            }
        } else if (lock && !srv_lock_is_scalar(lock)) {
            srv_error(chk, item->line, item->column,
                      "%s \"%s\": %s comes from the query string as text, which cannot"
                      " convert into %s, a shape; a shape comes in the body, as body:%s",
                      item->word, item->path, name, lock->name, lock->name);
        }
    }
    if (strcmp(item->word, "stream") == 0 && (item->returns.name || ps->count > 1)) {
        srv_error(chk, item->line, item->column,
                  "stream \"%s\": a stream takes ( req ) and answers what it emits, so it"
                  " declares no other parameters and no type", item->path);
    }
}

/* Parse one handler path into its shape, reporting every malformation. Returns
 * 0 when the path is too broken to shape-check further. */
static int srv_shape_path(SrvCheck *chk, const AstServerItem *item, SrvShape *shape) {
    const char *path = item->path;
    shape->count = 0;
    if (!path || path[0] != '/') {
        srv_error(chk, item->line, item->column,
                  "%s \"%s\": a route path must start with /", item->word,
                  path ? path : "");
        return 0;
    }
    size_t len = strlen(path);
    if (len > 1 && path[len - 1] == '/') {
        srv_error(chk, item->line, item->column,
                  "%s \"%s\": a route path must not end with / "
                  "('%s' and '%.*s' are different paths and this layer rewrites neither)",
                  item->word, path, path, (int)(len - 1), path);
        return 0;
    }
    if (len == 1) {
        return 1;                              /* "/" -- zero segments */
    }

    const char *seen_name[SRV_MAX_SEGMENTS];
    int seen_len[SRV_MAX_SEGMENTS];
    int seen_count = 0;

    const char *p = path + 1;
    while (1) {
        const char *end = strchr(p, '/');
        int seg_len = end ? (int)(end - p) : (int)strlen(p);
        if (shape->count >= SRV_MAX_SEGMENTS) {
            srv_error(chk, item->line, item->column,
                      "%s \"%s\": more than %d path segments", item->word, path,
                      SRV_MAX_SEGMENTS);
            return 0;
        }
        int idx = shape->count++;
        shape->text[idx] = p;
        shape->length[idx] = seg_len;
        if (seg_len > 0 && p[0] == '{') {
            if (p[seg_len - 1] != '}') {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": malformed pattern segment '%.*s' (no closing })",
                          item->word, path, seg_len, p);
                return 0;
            }
            const char *name = p + 1;
            int name_len = seg_len - 2;
            int rest = 0;
            if (name_len > 3 && strncmp(name + name_len - 3, "...", 3) == 0) {
                rest = 1;
                name_len -= 3;
            }
            if (!srv_ident_span(name, name_len)) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": malformed pattern segment '%.*s' "
                          "(the capture name must be an identifier)",
                          item->word, path, seg_len, p);
                return 0;
            }
            if (rest && end) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": puts {%.*s...} before the end; "
                          "a greedy capture may only be the LAST segment",
                          item->word, path, name_len, name);
                return 0;
            }
            for (int i = 0; i < seen_count; i++) {
                if (seen_len[i] == name_len &&
                    strncmp(seen_name[i], name, (size_t)name_len) == 0) {
                    srv_error(chk, item->line, item->column,
                              "%s \"%s\": repeats the capture name '%.*s'",
                              item->word, path, name_len, name);
                    return 0;
                }
            }
            seen_name[seen_count] = name;
            seen_len[seen_count] = name_len;
            seen_count++;
            shape->rank[idx] = rest ? 0 : 1;
        } else if (seg_len == 0) {
            srv_error(chk, item->line, item->column,
                      "%s \"%s\": empty path segment", item->word, path);
            return 0;
        } else {
            if (memchr(p, '{', (size_t)seg_len) || memchr(p, '}', (size_t)seg_len)) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\": malformed pattern segment '%.*s' "
                          "(a capture is a whole segment: /{name}/)",
                          item->word, path, seg_len, p);
                return 0;
            }
            shape->rank[idx] = 2;
        }
        if (!end) {
            break;
        }
        p = end + 1;
    }
    return 1;
}

static int srv_same_shape(const SrvShape *a, const SrvShape *b) {
    if (a->count != b->count) {
        return 0;
    }
    for (int i = 0; i < a->count; i++) {
        if (a->rank[i] != b->rank[i]) {
            return 0;
        }
        if (a->rank[i] == 2 &&
            (a->length[i] != b->length[i] ||
             strncmp(a->text[i], b->text[i], (size_t)a->length[i]) != 0)) {
            return 0;
        }
    }
    return 1;
}

/* One option in a head: name in `allowed`, value the literal kind the name
 * demands. `where` names the head for the message ("server 'edge'" / "web
 * 'store'"). */
typedef struct {
    const char *name;
    AstExprKind kind;                          /* required literal kind */
} SrvOption;

/* `remedy` is the sentence that follows the refusal. It differs by table and
 * that is the point: for a HEAD option the answer is `web.configure` at serve
 * time, and for a SITE option there is none -- `host` is the one option whose
 * literal value a parse-time check actually reads (two sites may not claim one
 * host), so it cannot be deferred without invalidating that check.
 *
 * The message used to say "computed configuration belongs to webserver.listen"
 * for both. True for port/address/timeout/cert/key, and FALSE for `workers`,
 * which is the one a real deployment hit first: webserver.listen binds one
 * socket and has no worker count at all, so following the advice led nowhere. */
static void srv_check_options(SrvCheck *chk, const AstRecordFieldList *options,
                              const SrvOption *allowed, size_t allowed_count,
                              const char *where, const char *remedy,
                              int line, int column) {
    for (size_t i = 0; i < options->count; i++) {
        const AstRecordField *field = &options->items[i];
        const SrvOption *spec = NULL;
        for (size_t j = 0; j < allowed_count; j++) {
            if (strcmp(field->name, allowed[j].name) == 0) {
                spec = &allowed[j];
                break;
            }
        }
        if (!spec) {
            srv_error(chk, line, column, "%s: unknown option '%s'", where, field->name);
            continue;
        }
        for (size_t j = 0; j < i; j++) {
            if (strcmp(options->items[j].name, field->name) == 0) {
                srv_error(chk, line, column, "%s: option '%s' given twice", where, field->name);
                break;
            }
        }
        AstExprKind kind = field->value ? field->value->kind : AST_EXPR_NULL;
        if (kind != spec->kind) {
            const char *want = spec->kind == AST_EXPR_NUMBER ? "a number literal"
                             : spec->kind == AST_EXPR_STRING ? "a string literal"
                             : spec->kind == AST_EXPR_RECORD ? "a record of text literals"
                             : spec->kind == AST_EXPR_IDENT ? "the name of a function, such as my_error_page"
                             : "true or false";
            srv_error(chk, line, column,
                      "%s: option '%s' must be %s -- the block is registered "
                      "before anything runs, so an option here has nowhere "
                      "to evaluate an expression; %s",
                      where, field->name, want, remedy);
        }
    }
}

static const char *srv_option_string(const AstRecordFieldList *options, const char *name) {
    for (size_t i = 0; i < options->count; i++) {
        if (strcmp(options->items[i].name, name) == 0 &&
            options->items[i].value && options->items[i].value->kind == AST_EXPR_STRING) {
            return options->items[i].value->as.string;
        }
    }
    return NULL;
}

/* Validate the items of one site scope (the default site is the server's own
 * bare items). Fills `shapes`/`methods` so the caller cannot be tempted to
 * re-walk. */
static void srv_check_scope(SrvCheck *chk, const char *server_name,
                            const char *scope_name, const AstServerItemList *items,
                            int is_default_scope) {
    int root_seen = 0;
    SrvShape *shapes = calloc(items->count ? items->count : 1, sizeof(SrvShape));
    const AstServerItem **routed = calloc(items->count ? items->count : 1,
                                          sizeof(AstServerItem *));
    int *ok = calloc(items->count ? items->count : 1, sizeof(int));
    size_t route_count = 0;
    if (!shapes || !routed || !ok) {
        abort();
    }

    for (size_t i = 0; i < items->count; i++) {
        const AstServerItem *item = items->items[i];
        switch (item->kind) {
        case AST_SERVER_DIRECTIVE:
            if (strcmp(item->word, "root") == 0) {
                if (item->strings.count != 1) {
                    srv_error(chk, item->line, item->column,
                              "%s: root takes exactly one directory", scope_name);
                }
                if (root_seen) {
                    srv_error(chk, item->line, item->column,
                              "%s: root declared twice", scope_name);
                }
                root_seen = 1;
            } else if (strcmp(item->word, "trust_proxy") == 0) {
                if (!is_default_scope) {
                    srv_error(chk, item->line, item->column,
                              "trust_proxy belongs to the server, not to a site: "
                              "the direct peer is a fact of the listener");
                } else if (item->strings.count < 1) {
                    srv_error(chk, item->line, item->column,
                              "trust_proxy needs at least one proxy address");
                }
            } else {
                srv_error(chk, item->line, item->column,
                          "%s: unknown directive '%s' (root, trust_proxy)",
                          scope_name, item->word);
            }
            break;
        case AST_SERVER_HANDLER: {
            if (!srv_is_verb(item->word)) {
                srv_error(chk, item->line, item->column,
                          "unknown verb '%s' (get, post, put, delete, patch, "
                          "head, options, stream)", item->word);
                break;
            }
            if (item->close_word && strcmp(item->close_word, item->word) != 0) {
                srv_error(chk, item->line, item->column,
                          "%s \"%s\" is closed by 'end %s'", item->word,
                          item->path, item->close_word);
            }
            srv_check_params(chk, item);
            size_t idx = route_count++;
            routed[idx] = item;
            ok[idx] = srv_shape_path(chk, item, &shapes[idx]);
            if (ok[idx]) {
                for (size_t j = 0; j < idx; j++) {
                    if (!ok[j]) {
                        continue;
                    }
                    if (strcmp(srv_method_of(routed[j]), srv_method_of(item)) != 0) {
                        continue;
                    }
                    if (strcmp(routed[j]->path, item->path) == 0) {
                        srv_error(chk, item->line, item->column,
                                  "%s: duplicate route %s \"%s\" (first declared at line %d)",
                                  scope_name, item->word, item->path, routed[j]->line);
                    } else if (srv_same_shape(&shapes[j], &shapes[idx])) {
                        srv_error(chk, item->line, item->column,
                                  "%s: '%s %s' and '%s %s' can never be told apart; "
                                  "dispatch would have to guess",
                                  scope_name, routed[j]->word, routed[j]->path,
                                  item->word, item->path);
                    }
                }
            }
            break;
        }
        case AST_SERVER_SITE:
            if (is_default_scope) {
                /* handled by the caller (srv_check_server) */
            } else {
                srv_error(chk, item->line, item->column,
                          "a web block cannot contain another web block");
            }
            break;
        case AST_SERVER_HOOK:
            if (!is_default_scope) {
                srv_error(chk, item->line, item->column,
                          "an 'on %s' hook belongs to the server, not to a site",
                          item->word);
            } else if (strcmp(item->word, "drain") != 0) {
                srv_error(chk, item->line, item->column,
                          "unknown hook 'on %s' (only 'on drain' exists)", item->word);
            }
            break;
        }
    }
    (void)server_name;
    free(shapes);
    free(routed);
    free(ok);
}

static void srv_check_public(SrvCheck *chk, const AstServerItemList *items, const char *where) {
    for (size_t i = 0; i < items->count; i++) {
        const AstServerItem *item = items->items[i];
        if (item->kind == AST_SERVER_SITE) {
            srv_check_public(chk, &item->entries, where);
        } else if (item->kind == AST_SERVER_HANDLER && item->is_public) {
            srv_error(chk, item->line, item->column,
                      "%s: %s \"%s\" is public, and the server asks for no login (it declares no "
                      "auth:), so every route already is", where, item->word, item->path);
        }
    }
}

static void srv_check_server(SrvCheck *chk, const AstStmt *stmt) {
    static const SrvOption head_options[] = {
        {"port", AST_EXPR_NUMBER},   {"address", AST_EXPR_STRING},
        {"inherit", AST_EXPR_BOOL},  {"workers", AST_EXPR_NUMBER},
        {"timeout", AST_EXPR_NUMBER},{"cert", AST_EXPR_STRING},
        {"key", AST_EXPR_STRING},    {"client_ca", AST_EXPR_STRING},
        {"require_client_cert", AST_EXPR_BOOL},
        {"openapi", AST_EXPR_RECORD},
        {"branding", AST_EXPR_RECORD},  {"error_pages", AST_EXPR_RECORD},
        {"error_page", AST_EXPR_IDENT}, {"auth", AST_EXPR_RECORD},
    };
    static const SrvOption site_options[] = {
        {"host", AST_EXPR_STRING}, {"cert", AST_EXPR_STRING}, {"key", AST_EXPR_STRING},
    };

    if (strcmp(stmt->as.server.word, "server") != 0) {
        /* ONE WORDING, shared with the parser's head check -- see ast.h. The
         * parser catches a block whose BODY does not parse; this catches one
         * that does. Same rule, two moments. */
        char unknown[320];
        gb_format_unknown_block(unknown, sizeof(unknown), stmt->as.server.word);
        srv_error(chk, stmt->line, stmt->column, "%s", unknown);
        return;
    }
    if (stmt->as.server.close_word &&
        strcmp(stmt->as.server.close_word, "server") != 0) {
        srv_error(chk, stmt->line, stmt->column,
                  "server '%s' is closed by 'end %s'", stmt->as.server.name,
                  stmt->as.server.close_word);
    }

    char where[192];
    snprintf(where, sizeof(where), "server '%s'", stmt->as.server.name);
    srv_check_options(chk, &stmt->as.server.options, head_options,
                      sizeof(head_options) / sizeof(head_options[0]), where,
                      "set it from configuration at serve time with "
                      "web.configure(name, { option: value })",
                      stmt->line, stmt->column);

    /* `openapi: { title, version, description, path }`: the document's own
     * words, each text (docs/web_openapi_console_design.md §3.1). */
    for (size_t i = 0; i < stmt->as.server.options.count; i++) {
        const AstRecordField *opt = &stmt->as.server.options.items[i];
        if (strcmp(opt->name, "openapi") != 0 || !opt->value ||
            opt->value->kind != AST_EXPR_RECORD) {
            continue;
        }
        static const char *const words[] = { "title", "version", "description", "path", "ui",
                                             "public", NULL };
        const char *path = NULL;
        const char *ui = NULL;
        for (size_t k = 0; k < opt->value->as.record.count; k++) {
            const AstRecordField *f = &opt->value->as.record.items[k];
            int known = 0;
            for (int w = 0; words[w]; w++) {
                known |= strcmp(words[w], f->name) == 0;
            }
            if (!known) {
                srv_error(chk, stmt->line, stmt->column,
                          "%s: openapi has no option '%s' (title, version, description, path, ui, "
                          "public)", where, f->name);
            } else if (strcmp(f->name, "public") == 0) {
                if (!f->value || f->value->kind != AST_EXPR_BOOL) {
                    srv_error(chk, stmt->line, stmt->column,
                              "%s: openapi's public is true or false", where);
                }
            } else if (!f->value || f->value->kind != AST_EXPR_STRING) {
                srv_error(chk, stmt->line, stmt->column,
                          "%s: openapi's %s must be a string literal", where, f->name);
            } else if (strcmp(f->name, "path") == 0) {
                path = f->value->as.string;
            } else if (strcmp(f->name, "ui") == 0) {
                ui = f->value->as.string;
            }
        }
        /* `ui:` is where Swagger UI is served (§3.2): a path of its own, its
           files below it, so not "/" and not ending in one */
        if (ui && (ui[0] != '/' || !ui[1] || ui[strlen(ui) - 1] == '/' || strchr(ui, '{') ||
                   strcmp(ui, path ? path : "/openapi.json") == 0)) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: openapi's ui is where Swagger UI is served, a path of its own such as "
                      "\"/docs\", not \"%s\"", where, ui);
        }
        if (path && (path[0] != '/' || strchr(path, '{'))) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: openapi's path is where the document is served, such as "
                      "\"/openapi.json\", not \"%s\"", where, path);
        }
    }

    /* `branding: { title, logo, accent }` and `error_pages: { 404: "file",
     * default: "file" }` (§7.2, §7.3): text each; an accent is a colour, so
     * nothing else reaches the page's style sheet. `error_page: fn` names a
     * function, the one head option that is not a literal: a function is
     * declared before anything runs, so naming one evaluates nothing. */
    for (size_t i = 0; i < stmt->as.server.options.count; i++) {
        const AstRecordField *opt = &stmt->as.server.options.items[i];
        int is_brand = strcmp(opt->name, "branding") == 0;
        int is_pages = strcmp(opt->name, "error_pages") == 0;
        if ((!is_brand && !is_pages) || !opt->value || opt->value->kind != AST_EXPR_RECORD) {
            continue;
        }
        for (size_t k = 0; k < opt->value->as.record.count; k++) {
            const AstRecordField *f = &opt->value->as.record.items[k];
            const char *n = f->name;
            if (is_brand && strcmp(n, "title") != 0 && strcmp(n, "logo") != 0 &&
                strcmp(n, "accent") != 0) {
                srv_error(chk, stmt->line, stmt->column,
                          "%s: branding has no option '%s' (title, logo, accent)", where, n);
                continue;
            }
            if (is_pages) {
                int code = 0;
                for (const char *c = n; *c; c++) {
                    code = isdigit((unsigned char)*c) && code < 1000 ? code * 10 + (*c - '0') : -1;
                }
                if (strcmp(n, "default") != 0 && (code < 400 || code > 599)) {
                    srv_error(chk, stmt->line, stmt->column,
                              "%s: error_pages are named by an error status, 400 to 599, or "
                              "default, not '%s'", where, n);
                    continue;
                }
            }
            if (!f->value || f->value->kind != AST_EXPR_STRING) {
                srv_error(chk, stmt->line, stmt->column, "%s: %s%s %s must be a string literal",
                          where, opt->name, is_pages ? "'" : "'s", n);
                continue;
            }
            if (is_brand && strcmp(n, "accent") == 0) {
                const char *a = f->value->as.string;
                size_t len = strlen(a);
                int ok = a[0] == '#' && (len == 4 || len == 7);
                for (size_t c = 1; ok && c < len; c++) {
                    ok = isxdigit((unsigned char)a[c]);
                }
                if (!ok) {
                    srv_error(chk, stmt->line, stmt->column,
                              "%s: branding's accent is a colour written #rgb or #rrggbb, "
                              "such as \"#2563eb\", not \"%s\"", where, a);
                }
            }
        }
    }

    /* `auth: { scheme, check }` (docs/web_openapi_console_design.md §6.4,
     * §11): how a request is logged in. The scheme is one OpenAPI can name;
     * `check` names the function answering a request's principal, a name and
     * not a call, as `error_page` is; a cookie scheme names its cookie. */
    int has_auth = 0;
    for (size_t i = 0; i < stmt->as.server.options.count; i++) {
        const AstRecordField *opt = &stmt->as.server.options.items[i];
        if (strcmp(opt->name, "auth") != 0 || !opt->value || opt->value->kind != AST_EXPR_RECORD) {
            continue;
        }
        has_auth = 1;
        const char *scheme = NULL;
        int has_check = 0, has_cookie = 0;
        for (size_t k = 0; k < opt->value->as.record.count; k++) {
            const AstRecordField *f = &opt->value->as.record.items[k];
            if (strcmp(f->name, "scheme") == 0) {
                if (!f->value || f->value->kind != AST_EXPR_STRING) {
                    srv_error(chk, stmt->line, stmt->column, "%s: auth's scheme must be a string literal", where);
                } else {
                    scheme = f->value->as.string;
                }
            } else if (strcmp(f->name, "check") == 0) {
                has_check = 1;
                if (!f->value || f->value->kind != AST_EXPR_IDENT) {
                    srv_error(chk, stmt->line, stmt->column,
                              "%s: auth's check must be the name of a function, such as who_is, "
                              "which answers the request's principal or unknown", where);
                }
            } else if (strcmp(f->name, "cookie") == 0) {
                has_cookie = 1;
                if (!f->value || f->value->kind != AST_EXPR_STRING || !f->value->as.string[0]) {
                    srv_error(chk, stmt->line, stmt->column,
                              "%s: auth's cookie is the cookie's name, a string literal", where);
                }
            } else {
                srv_error(chk, stmt->line, stmt->column,
                          "%s: auth has no option '%s' (scheme, check, cookie)", where, f->name);
            }
        }
        static const char *const schemes[] = { "bearer", "basic", "cookie", "client_cert", NULL };
        int known = 0;
        for (int k = 0; scheme && schemes[k]; k++) {
            known |= strcmp(scheme, schemes[k]) == 0;
        }
        if (!scheme) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: auth needs its scheme: \"bearer\", \"basic\", \"cookie\" or \"client_cert\"",
                      where);
        } else if (!known) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: auth's scheme is \"bearer\", \"basic\", \"cookie\" or \"client_cert\", "
                      "not \"%s\"", where, scheme);
        }
        if (!has_check) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: auth needs check, the function answering who a request is", where);
        }
        if (scheme && strcmp(scheme, "cookie") == 0 && !has_cookie) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: a cookie scheme names its cookie: auth: { scheme: \"cookie\", "
                      "cookie: \"session\", ... }", where);
        } else if (scheme && strcmp(scheme, "cookie") != 0 && has_cookie) {
            srv_error(chk, stmt->line, stmt->column,
                      "%s: auth's cookie is for the cookie scheme, and this one is \"%s\"",
                      where, scheme);
        }
    }
    /* `public` says a route needs no login; on a server that asks for none
       it would say nothing, so it is refused rather than left misleading */
    if (!has_auth) {
        srv_check_public(chk, &stmt->as.server.items, where);
    }

    /* Bare entries form the implicit default site; `web` blocks are the named
     * ones. Hosts must be unique across the named ones. */
    srv_check_scope(chk, stmt->as.server.name, where, &stmt->as.server.items, 1);

    const AstServerItemList *items = &stmt->as.server.items;
    for (size_t i = 0; i < items->count; i++) {
        const AstServerItem *site = items->items[i];
        if (site->kind != AST_SERVER_SITE) {
            continue;
        }
        if (strcmp(site->word, "web") != 0) {
            srv_error(chk, site->line, site->column,
                      "unknown block '%s' inside server '%s' (only 'web' exists)",
                      site->word, stmt->as.server.name);
            continue;
        }
        if (site->close_word && strcmp(site->close_word, "web") != 0) {
            srv_error(chk, site->line, site->column,
                      "web '%s' is closed by 'end %s'", site->name, site->close_word);
        }
        char site_where[192];
        snprintf(site_where, sizeof(site_where), "web '%s'", site->name);
        srv_check_options(chk, &site->options, site_options,
                          sizeof(site_options) / sizeof(site_options[0]),
                          site_where,
                          "a site option stays in the source: `host` is read "
                          "here to refuse two sites claiming one name",
                          site->line, site->column);
        const char *host = srv_option_string(&site->options, "host");
        if (!host) {
            srv_error(chk, site->line, site->column,
                      "web '%s' needs a host: a named site exists to be told "
                      "apart from its siblings by name", site->name);
        } else {
            for (size_t j = 0; j < i; j++) {
                const AstServerItem *prior = items->items[j];
                if (prior->kind != AST_SERVER_SITE) {
                    continue;
                }
                const char *prior_host = srv_option_string(&prior->options, "host");
                if (prior_host && strcmp(prior_host, host) == 0) {
                    srv_error(chk, site->line, site->column,
                              "web '%s' repeats host \"%s\" (web '%s' already "
                              "answers it)", site->name, host, prior->name);
                }
            }
        }
        for (size_t j = 0; j < i; j++) {
            const AstServerItem *prior = items->items[j];
            if (prior->kind == AST_SERVER_SITE &&
                strcmp(prior->name, site->name) == 0) {
                srv_error(chk, site->line, site->column,
                          "web '%s' declared twice", site->name);
            }
        }
        srv_check_scope(chk, stmt->as.server.name, site_where, &site->entries, 0);
    }
}

/* Walk every statement; server blocks are legal at top level and directly in a
 * program block's body (both run in the global frame), and nowhere that has its
 * own frame or registration semantics. */
static void srv_walk(SrvCheck *chk, const AstStmtList *list, int top_level,
                     const char ***names, size_t *name_count);

static void srv_refuse_nested(SrvCheck *chk, const AstStmtList *list, const char *inside) {
    for (size_t i = 0; i < list->count; i++) {
        const AstStmt *stmt = list->items[i];
        switch (stmt->kind) {
        case AST_STMT_SERVER:
            srv_error(chk, stmt->line, stmt->column,
                      "a server block cannot be declared inside %s", inside);
            break;
        case AST_STMT_DATABASE:
        case AST_STMT_SQL:
            gsq_error(chk, stmt->line, stmt->column,
                      "a `%s` block cannot be declared inside %s -- it is a declaration, "
                      "written at the top level or directly in `program`",
                      stmt->kind == AST_STMT_SQL ? "sql" : "database", inside);
            break;
        case AST_STMT_FUNCTION:
            srv_refuse_nested(chk, &stmt->as.function.body, "a function");
            break;
        case AST_STMT_MODIFIER:
            srv_refuse_nested(chk, &stmt->as.modifier.body, "a modifier");
            break;
        case AST_STMT_LIBRARY:
            srv_refuse_nested(chk, &stmt->as.library.body, "a library");
            break;
        case AST_STMT_IF:
            srv_refuse_nested(chk, &stmt->as.if_stmt.body, inside);
            srv_refuse_nested(chk, &stmt->as.if_stmt.else_body, inside);
            break;
        case AST_STMT_WHILE:
            srv_refuse_nested(chk, &stmt->as.while_stmt.body, inside);
            break;
        case AST_STMT_DO_LOOP:
            srv_refuse_nested(chk, &stmt->as.do_loop.body, inside);
            break;
        case AST_STMT_FOR_EACH:
            srv_refuse_nested(chk, &stmt->as.for_each.body, inside);
            break;
        case AST_STMT_FOR_RANGE:
            srv_refuse_nested(chk, &stmt->as.for_range.body, inside);
            break;
        case AST_STMT_CONSIDER:
            for (size_t j = 0; j < stmt->as.consider.branches.count; j++) {
                srv_refuse_nested(chk, &stmt->as.consider.branches.items[j].body, inside);
            }
            srv_refuse_nested(chk, &stmt->as.consider.else_body, inside);
            break;
        case AST_STMT_WATCH:
            srv_refuse_nested(chk, &stmt->as.watch.body, inside);
            break;
        case AST_STMT_WITH_LOCK:
            srv_refuse_nested(chk, &stmt->as.with_lock.body, inside);
            break;
        case AST_STMT_WITHOUT_WATCHERS:
            srv_refuse_nested(chk, &stmt->as.without_watchers, inside);
            break;
        case AST_STMT_PROGRAM:
            srv_refuse_nested(chk, &stmt->as.program.body, inside);
            break;
        default:
            break;
        }
    }

}
/* ---- the AST adapter over gb_window_check ---------------------------------
 *
 * The rules moved to src/window_check.c so that a window a program BUILDS
 * meets the same ones a window a program DECLARES meets -- see
 * include/window_check.h for why that mattered and what was measured. What is
 * left here is the half that is genuinely about source: the AST shape, a
 * span, and the diagnostics sink that puts every refusal into
 * --json-diagnostics and an editor's error list for nothing. */
typedef struct {
    gb_diagnostics *diags;
    const char *path;
    int errors;
} WinCheck;

static int wa_kind(const void *p) {
    const AstWindowItem *item = (const AstWindowItem *)p;
    switch (item->kind) {
    case AST_WINDOW_HANDLER:   return GB_WIN_HANDLER;
    case AST_WINDOW_CONTAINER: return GB_WIN_CONTAINER;
    default:                   return GB_WIN_LEAF;
    }
}

static const char *wa_word(const void *p) {
    return ((const AstWindowItem *)p)->word;
}
static const char *wa_name(const void *p) {
    return ((const AstWindowItem *)p)->name;
}
static const char *wa_label(const void *p) {
    return ((const AstWindowItem *)p)->label;
}
static const char *wa_subject(const void *p) {
    return ((const AstWindowItem *)p)->subject;
}
static const char *wa_direction(const void *p) {
    return ((const AstWindowItem *)p)->subject_direction;
}
static const char *wa_close_word(const void *p) {
    return ((const AstWindowItem *)p)->close_word;
}
static const char *wa_target(const void *p) {
    return ((const AstWindowItem *)p)->event_target;
}
static const char *wa_signal(const void *p) {
    return ((const AstWindowItem *)p)->event_signal;
}
/* A DECLARED HANDLER ALWAYS CARRIES A BODY, the grammar having given it one,
 * so this answers yes unconditionally -- and that is the whole reason the
 * question is in the model rather than in the rules: it can only be answered
 * no by a window somebody built. */
static int wa_handler_callable(const void *p) {
    (void)p;
    return 1;
}
/* AN ITEM'S OPTION, ANSWERED ONLY FOR A LITERAL `true`. The checker asks this
 * for exactly one option -- `depth:` on a tree's column -- and a declaration
 * rule can only rest on what is DECLARED: `depth: flag` names a place to read
 * when something renders, so there is nothing to decide here, which is the
 * same line §0.5 draws for a non-literal option. */
static int wa_option_true(const void *p, const char *option) {
    const AstWindowItem *it = (const AstWindowItem *)p;
    for (size_t i = 0; i < it->options.count; i++) {
        if (it->options.items[i].name &&
            strcmp(it->options.items[i].name, option) == 0) {
            const AstExpr *v = it->options.items[i].value;
            return (v && v->kind == AST_EXPR_BOOL && v->as.boolean) ? 1 : 0;
        }
    }
    return 0;
}
static size_t wa_option_count(const void *p) {
    return ((const AstWindowItem *)p)->options.count;
}
static const char *wa_option_name(const void *p, size_t i) {
    return ((const AstWindowItem *)p)->options.items[i].name;
}
static const char *wa_option_text(const void *p, const char *option) {
    const AstWindowItem *it = (const AstWindowItem *)p;
    for (size_t i = 0; i < it->options.count; i++) {
        if (it->options.items[i].name &&
            strcmp(it->options.items[i].name, option) == 0) {
            const AstExpr *v = it->options.items[i].value;
            return (v && v->kind == AST_EXPR_STRING) ? v->as.string : NULL;
        }
    }
    return NULL;
}
static size_t wa_entry_count(const void *p) {
    return ((const AstWindowItem *)p)->entries.count;
}
static const void *wa_entry(const void *p, size_t i) {
    return ((const AstWindowItem *)p)->entries.items[i];
}

static const char *wa_win_name(const void *p) {
    return ((const AstStmt *)p)->as.window.name;
}
static const char *wa_win_subject(const void *p) {
    return ((const AstStmt *)p)->as.window.subject;
}
static const char *wa_win_direction(const void *p) {
    return ((const AstStmt *)p)->as.window.subject_direction;
}
static const char *wa_win_close_word(const void *p) {
    return ((const AstStmt *)p)->as.window.close_word;
}
static size_t wa_win_option_count(const void *p) {
    return ((const AstStmt *)p)->as.window.options.count;
}
static const char *wa_win_option_name(const void *p, size_t i) {
    return ((const AstStmt *)p)->as.window.options.items[i].name;
}
static size_t wa_win_item_count(const void *p) {
    return ((const AstStmt *)p)->as.window.items.count;
}
static const void *wa_win_item(const void *p, size_t i) {
    return ((const AstStmt *)p)->as.window.items.items[i];
}

/* THE POSITION IS THE ITEM'S OWN, which is what makes these refusals
 * actionable: a reader is sent to the line they have to edit rather than to
 * the head of the block. A fault in the HEAD reports at the head. */
static void wa_report(void *ctx, const void *win, const void *item,
                      const char *message) {
    WinCheck *chk = (WinCheck *)ctx;
    int line, column;
    if (item) {
        line = ((const AstWindowItem *)item)->line;
        column = ((const AstWindowItem *)item)->column;
    } else {
        line = ((const AstStmt *)win)->line;
        column = ((const AstStmt *)win)->column;
    }
    gb_span span = {line, column, line, column};
    gb_report_to(chk->diags, GB_DIAG_WINDOW_BLOCK, 0, chk->path, span, message);
    chk->errors++;
}

static void win_check_window(WinCheck *chk, const AstStmt *stmt) {
    static const GbWinModel model = {
        wa_win_name, wa_win_subject, wa_win_direction, wa_win_close_word,
        wa_win_option_count, wa_win_option_name, wa_win_item_count,
        wa_win_item,
        wa_kind, wa_word, wa_name, wa_label, wa_subject, wa_direction,
        wa_close_word, wa_target, wa_signal, wa_handler_callable,
        wa_option_true, wa_option_count, wa_option_name, wa_option_text,
        wa_entry_count, wa_entry,
        wa_report, NULL
    };
    GbWinModel m = model;
    m.ctx = chk;
    gb_window_check(&m, stmt);
}

/* ---- G-SQL's `database` and `sql` blocks (docs/gsql_module_design.md §7) ----
 *
 * Everything decidable without a database is decided here, reported into the
 * same sink as parse errors: the head's options (a closed set of literals, the
 * server block's rule and for its reason), that `on NAME` names a `database`
 * block in this file, that the file loads `gsql`, and THE STATEMENT ITSELF --
 * parsed by G-SQL's own parser, so a syntax error in an `sql` block is reported
 * at its line and column in the program before anything runs. */

/* The `database` and `sql` declarations of a file, and whether it loads gsql:
 * collected before checking, so a block may name a database declared below it. */
typedef struct {
    const AstStmt **decls;
    size_t count;
} GsqDecls;

static void gsq_collect(GsqDecls *d, const AstStmtList *list, int depth) {
    for (size_t i = 0; i < list->count; i++) {
        const AstStmt *stmt = list->items[i];
        if (stmt->kind == AST_STMT_DATABASE || stmt->kind == AST_STMT_SQL) {
            const AstStmt **grown = realloc((void *)d->decls, sizeof(*grown) * (d->count + 1));
            if (!grown) {
                abort();
            }
            grown[d->count++] = stmt;
            d->decls = grown;
        } else if (stmt->kind == AST_STMT_PROGRAM && depth == 0) {
            gsq_collect(d, &stmt->as.program.body, 1);
        }
    }
}

static const char *gsq_decl_name(const AstStmt *stmt) {
    return stmt->kind == AST_STMT_SQL ? stmt->as.sql.name : stmt->as.database.name;
}

static const char *gsq_decl_word(const AstStmt *stmt) {
    return stmt->kind == AST_STMT_SQL ? "sql" : "database";
}

static void gsq_check_database(SrvCheck *chk, const AstStmt *stmt) {
    static const SrvOption options[] = {
        {"file", AST_EXPR_STRING}, {"create", AST_EXPR_BOOL}, {"linger", AST_EXPR_NUMBER},
        {"wait", AST_EXPR_NUMBER},
    };
    char where[192];
    snprintf(where, sizeof(where), "database '%s'", stmt->as.database.name);
    int code = chk->code;
    chk->code = GB_DIAG_GSQL_BLOCK;
    srv_check_options(chk, &stmt->as.database.options, options,
                      sizeof(options) / sizeof(options[0]), where,
                      "a database chosen at run time is gsql.connect(path, { create: true })",
                      stmt->line, stmt->column);
    /* THE RANGES gsql.connect holds the same options to. A `linger:` out of
       range was silently the owner's default until 2026-11-15, where
       gsql.connect refused it; `wait:` arrived with this check. */
    for (size_t i = 0; i < stmt->as.database.options.count; i++) {
        const AstRecordField *f = &stmt->as.database.options.items[i];
        if (!f->value || f->value->kind != AST_EXPR_NUMBER) {
            continue;
        }
        double sec = f->value->as.num.is_exact ? (double)f->value->as.num.exact : f->value->as.num.value;
        if (strcmp(f->name, "linger") == 0 && !(sec >= 0 && sec <= 86400)) {
            gsq_error(chk, stmt->line, stmt->column,
                      "%s: `linger:` is the seconds an owner it starts waits after its last connection closes, "
                      "from 0 to 86400", where);
        } else if (strcmp(f->name, "wait") == 0 && !(sec > 0 && sec <= 3600)) {
            gsq_error(chk, stmt->line, stmt->column,
                      "%s: `wait:` is how long to wait for the database's owner to answer, more than 0 and up "
                      "to 3600 seconds", where);
        }
    }
    chk->code = code;
    if (!srv_option_string(&stmt->as.database.options, "file")) {
        int given = 0;
        for (size_t i = 0; i < stmt->as.database.options.count; i++) {
            given |= strcmp(stmt->as.database.options.items[i].name, "file") == 0;
        }
        /* no `file:` at all is a database chosen at run time, a role whose
           blocks are given a connection (gsql_block_connection_design.md);
           creating, lingering and waiting are that connection's options */
        for (size_t i = 0; !given && i < stmt->as.database.options.count; i++) {
            const char *o = stmt->as.database.options.items[i].name;
            if (strcmp(o, "create") == 0 || strcmp(o, "linger") == 0 || strcmp(o, "wait") == 0) {
                gsq_error(chk, stmt->line, stmt->column,
                          "%s: has no `file:`, so it is a database chosen at run time, and `%s:` belongs to the "
                          "connection that is made for it -- gsql.connect(path, { %s: ... })",
                          where, o, o);
            }
        }
    } else if (!*srv_option_string(&stmt->as.database.options, "file")) {
        gsq_error(chk, stmt->line, stmt->column, "%s: `file:` is empty", where);
    }
}

/* Where character `position` (1-based) of an `sql` body is in the file. */
static void gsq_locate(const AstStmt *stmt, long position, int *line, int *column) {
    *line = stmt->as.sql.text_line;
    *column = stmt->as.sql.text_column;
    const char *t = stmt->as.sql.text;
    /* a place at or past the statement's end ("found the end of the
       statement") is shown just after its last character, not on the
       `end sql` line, which is not part of it */
    long last = 0;
    for (long k = 0; t[k]; k++) {
        if (!isspace((unsigned char)t[k])) {
            last = k + 1;
        }
    }
    if (position > last + 1) {
        position = last + 1;
    }
    for (long k = 1; k < position && *t; k++, t++) {
        if (*t == '\n') {
            (*line)++;
            *column = 1;
        } else {
            (*column)++;
        }
    }
}

static void gsq_check_sql(SrvCheck *chk, const AstStmt *stmt, const GsqDecls *d, int in_library) {
    const AstStmt *db = NULL;
    for (size_t i = 0; i < d->count; i++) {
        if (d->decls[i]->kind == AST_STMT_DATABASE &&
            strcmp(d->decls[i]->as.database.name, stmt->as.sql.database) == 0) {
            db = d->decls[i];
        }
    }
    int qualified = strchr(stmt->as.sql.database, '.') != NULL;
    if (qualified && in_library) {
        gsq_error(chk, stmt->line, stmt->column,
                  "sql '%s' is on `%s`, another library's database: a library's blocks are on its own databases",
                  stmt->as.sql.name, stmt->as.sql.database);
    } else if (!db && !qualified && !in_library && gb_parse_database_known &&
               gb_parse_database_known(stmt->as.sql.database)) {
        /* a session's earlier chunk declared it (a prompt line, a kernel
           chunk): the runtime has it, which is all the block needs */
    } else if (!db && !qualified) {
        /* a program's block on a library's database (`store.shop`, gap G6) is
           found in that library when it runs, since libraries load after
           this check */
        gsq_error(chk, stmt->line, stmt->column,
                  "sql '%s' is on `%s`, and there is no `database %s( file: ... )` in this %s",
                  stmt->as.sql.name, stmt->as.sql.database, stmt->as.sql.database,
                  in_library ? "library -- a library's blocks are on its own databases" : "file");
    }
#if GBASIC_GSQL
    /* several statements, split at `;` by G-SQL's own lexer, each parsed
       and located on its own; rows only from the last, since rows anywhere
       else would go nowhere (docs/gsql_multi_statement_design.md) */
    const char *all = stmt->as.sql.text;
    size_t n = strlen(all), at = 0;
    int count = 0;
    while (at < n) {
        size_t end = 0;
        int empty = 1;
        int r = sql_statement_end(all + at, n - at, &end, &empty);
        /* a lexing failure (a character SQL has not, an unclosed string)
           leaves `end` unset: the rest is parsed whole, so the parser
           reports the real fault at its own place */
        if (r < 0) {
            end = n - at;
            empty = 0;
        }
        size_t len = r == 1 ? end - 1 : end;
        int last = r != 1;
        if (r == 1) {
            /* the last is the one with nothing but space after it */
            size_t k = at + end;
            while (k < n && isspace((unsigned char)all[k])) {
                k++;
            }
            last = k >= n;
        }
        if (empty && r == 1) {
            int line, column;
            gsq_locate(stmt, (long)(at + end), &line, &column);
            gsq_error(chk, line, column, "sql '%s': an empty statement -- two `;` with nothing between them",
                      stmt->as.sql.name);
            return;
        }
        if (empty) {
            break;
        }
        count++;
        char *piece = malloc(len + 1);
        if (!piece) {
            abort();
        }
        memcpy(piece, all + at, len);
        piece[len] = 0;
        SqlParsed parsed;
        GsqlError err;
        memset(&err, 0, sizeof err);
        if (sql_parse(piece, len, &parsed, &err) != 0) {
            int line, column;
            gsq_locate(stmt, (long)at + (err.position > 0 ? (long)err.position : 1), &line, &column);
            gsq_error(chk, line, column, "sql '%s': %s", stmt->as.sql.name, err.message);
            free(piece);
            return;
        }
        SqlStmt *x = parsed.stmt;
        int rows = x->kind == SQ_SELECT || x->explain || x->kind == SQ_BACKUP || x->kind == SQ_DUMP;
        if (rows && !last) {
            long first = (long)at + 1;
            while (first <= (long)(at + len) && isspace((unsigned char)all[first - 1])) {
                first++;
            }
            int line, column;
            gsq_locate(stmt, first, &line, &column);
            gsq_error(chk, line, column,
                      "sql '%s': statement %d returns rows, and only a block's last statement may -- rows "
                      "anywhere else would go nowhere", stmt->as.sql.name, count);
        }
        if (x->max_param_index > 0) {
            /* at the first `$n` outside a quoted string */
            long pos = 1;
            int quoted = 0;
            for (long k = 0; piece[k]; k++) {
                if (piece[k] == '\'') {
                    quoted = !quoted;
                } else if (!quoted && piece[k] == '$' && isdigit((unsigned char)piece[k + 1])) {
                    pos = k + 1;
                    break;
                }
            }
            int line, column;
            gsq_locate(stmt, (long)at + pos, &line, &column);
            gsq_error(chk, line, column,
                      "sql '%s': a block's parameters are named, :name, each read from the "
                      "variable of that name where the block runs -- $%u has nothing to supply it",
                      stmt->as.sql.name, x->max_param_index);
        }
        sql_parsed_free(&parsed);
        free(piece);
        if (r != 1) {
            break;
        }
        at += end;
    }
#endif
}

/* An `sql` block runs only when something names it, so one whose name is
 * never used can never run, and a program holding only that does nothing
 * and says nothing (found by Matthew, 2026-11-01, trying blocks out). Asked
 * of the program's TOKENS rather than its tree: the lexer already turns a
 * block's body into one token and skips strings and comments, so an IDENT
 * spelling the name, other than the one right after `sql`, is a use. Erring
 * towards silence, as 2107 does: a field or a parameter of the same name
 * counts as a use too, so a used block is never called unused. */
static void gsq_mark_unused(const GsqDecls *d, const char *source, int first_line) {
    int any = 0;
    for (size_t i = 0; i < d->count && !any; i++) {
        any = d->decls[i]->kind == AST_STMT_SQL;
    }
    if (!any || !source) {
        return;
    }
    size_t n = d->count;
    int *used = calloc(n ? n : 1, sizeof *used);
    if (!used) {
        abort();
    }
    Lexer lx;
    lexer_init_at(&lx, source, first_line);
    TokenType before = TOKEN_NEWLINE;
    for (;;) {
        Token t = lexer_next(&lx);
        if (t.type == TOKEN_EOF || t.type == TOKEN_ERROR) {
            break;
        }
        /* `add.exec()` arrives as one QUALIFIED_IDENT, a method on the block
         * (docs/handle_methods_design.md), so its receiver is a use too. */
        int span = t.length;
        if (t.type == TOKEN_QUALIFIED_IDENT) {
            const char *dot = memchr(t.start, '.', (size_t)t.length);
            span = dot ? (int)(dot - t.start) : t.length;
        }
        if ((t.type == TOKEN_IDENT || t.type == TOKEN_QUALIFIED_IDENT) &&
            before != TOKEN_SQL_OPEN) {
            for (size_t i = 0; i < n; i++) {
                const char *name = gsq_decl_name(d->decls[i]);
                if (d->decls[i]->kind == AST_STMT_SQL && (int)strlen(name) == span &&
                    strncmp(name, t.start, (size_t)span) == 0) {
                    used[i] = 1;
                }
            }
        }
        before = t.type;
    }
    for (size_t i = 0; i < n; i++) {
        if (d->decls[i]->kind == AST_STMT_SQL && !used[i]) {
            ((AstStmt *)d->decls[i])->as.sql.unused = 1;
        }
    }
    free(used);
}

/* `source` is NULL for a library's body, whose blocks are a scope of their own
 * and are not reported unused (a caller may not need every statement). */
static void gsq_validate(SrvCheck *chk, const AstStmtList *program, const char *source, int first_line) {
    GsqDecls d = {NULL, 0};
    gsq_collect(&d, program, 0);
    gsq_mark_unused(&d, source, first_line);
    for (size_t i = 0; i < d.count; i++) {
        const AstStmt *stmt = d.decls[i];
        for (size_t j = 0; j < i; j++) {
            if (strcmp(gsq_decl_name(d.decls[j]), gsq_decl_name(stmt)) == 0) {
                gsq_error(chk, stmt->line, stmt->column,
                          "`%s` is declared twice: a `%s` block on line %d and this `%s` block",
                          gsq_decl_name(stmt), gsq_decl_word(d.decls[j]), d.decls[j]->line,
                          gsq_decl_word(stmt));
                break;
            }
        }
        if (stmt->kind == AST_STMT_DATABASE) {
            gsq_check_database(chk, stmt);
        } else {
            gsq_check_sql(chk, stmt, &d, source == NULL);
        }
    }
    /* WHETHER THE FILE LOADS gsql IS NOT CHECKED HERE: `--add-loads`, the tool
     * that would add the missing load, runs this same pass first, and a file
     * it refused could never be fixed by it. The interpreter checks it once the
     * program's loads are imported, before anything runs (eval.c). */
    free((void *)d.decls);
}

static void gsq_validate(SrvCheck *chk, const AstStmtList *program, const char *source, int first_line);

static void srv_walk(SrvCheck *chk, const AstStmtList *list, int top_level,
                     const char ***names, size_t *name_count) {
    for (size_t i = 0; i < list->count; i++) {
        const AstStmt *stmt = list->items[i];
        switch (stmt->kind) {
        case AST_STMT_SERVER: {
            for (size_t j = 0; j < *name_count; j++) {
                if (strcmp((*names)[j], stmt->as.server.name) == 0) {
                    srv_error(chk, stmt->line, stmt->column,
                              "server '%s' declared twice", stmt->as.server.name);
                }
            }
            const char **grown = realloc((void *)*names,
                                         sizeof(char *) * (*name_count + 1));
            if (!grown) {
                abort();
            }
            grown[*name_count] = stmt->as.server.name;
            *names = grown;
            *name_count = *name_count + 1;
            srv_check_server(chk, stmt);
            /* handler bodies may not declare servers either */
            for (size_t j = 0; j < stmt->as.server.items.count; j++) {
                AstServerItem *item = stmt->as.server.items.items[j];
                if (item->kind == AST_SERVER_HANDLER || item->kind == AST_SERVER_HOOK) {
                    srv_refuse_nested(chk, &item->body, "a handler");
                } else if (item->kind == AST_SERVER_SITE) {
                    for (size_t k = 0; k < item->entries.count; k++) {
                        AstServerItem *entry = item->entries.items[k];
                        if (entry->kind == AST_SERVER_HANDLER || entry->kind == AST_SERVER_HOOK) {
                            srv_refuse_nested(chk, &entry->body, "a handler");
                        }
                    }
                }
            }
            break;
        }
        case AST_STMT_WINDOW: {
            /* Checked in the SAME walk, so one file reports every problem in
             * both kinds of block at once rather than stopping at the first. */
            WinCheck wchk = {chk->diags, chk->path, 0};
            win_check_window(&wchk, stmt);
            chk->errors += wchk.errors;
            break;
        }
        case AST_STMT_PROGRAM:
            /* a program block's body runs in the global frame; a server here
             * binds on reach, so it is legal */
            srv_walk(chk, &stmt->as.program.body, 0, names, name_count);
            break;
        case AST_STMT_FUNCTION:
            srv_refuse_nested(chk, &stmt->as.function.body, "a function");
            break;
        case AST_STMT_MODIFIER:
            srv_refuse_nested(chk, &stmt->as.modifier.body, "a modifier");
            break;
        case AST_STMT_LIBRARY:
            /* A library's OWN `database` and `sql` blocks, written directly in
             * its body, belong to it (docs/gsql_library_blocks_design.md):
             * checked here as a scope of their own, so `on shop` names the
             * library's `shop`. Anything else, and a block nested deeper, is
             * refused as before. */
            for (size_t j = 0; j < stmt->as.library.body.count; j++) {
                AstStmt *inner = stmt->as.library.body.items[j];
                if (inner->kind == AST_STMT_WINDOW) {
                    /* It passed, and nothing could reach it: inside the
                     * library `ui.open(about)` was "undefined variable", from
                     * its loader `panes.about` "no function" (scifi-writer's
                     * findings, 2026-11-28). Refused, as a server is, which
                     * leaves the form free to mean something later. */
                    char message[512];
                    snprintf(message, sizeof message,
                             "a window cannot be declared inside a library: neither the "
                             "library's functions nor the file that loads it can reach "
                             "`%s`. Declare it in the program, and keep the work its "
                             "handlers call in the library's functions",
                             inner->as.window.name);
                    gb_span span = {inner->line, inner->column, inner->line, inner->column};
                    gb_report_to(chk->diags, GB_DIAG_WINDOW_BLOCK, 0, chk->path, span, message);
                    chk->errors++;
                    continue;
                }
                if (inner->kind != AST_STMT_DATABASE && inner->kind != AST_STMT_SQL) {
                    AstStmtList one = { &stmt->as.library.body.items[j], 1 };
                    srv_refuse_nested(chk, &one, "a library");
                }
            }
            gsq_validate(chk, &stmt->as.library.body, NULL, 0);
            break;
        case AST_STMT_IF:
            srv_refuse_nested(chk, &stmt->as.if_stmt.body, "a branch");
            srv_refuse_nested(chk, &stmt->as.if_stmt.else_body, "a branch");
            break;
        case AST_STMT_WHILE:
            srv_refuse_nested(chk, &stmt->as.while_stmt.body, "a loop");
            break;
        case AST_STMT_DO_LOOP:
            srv_refuse_nested(chk, &stmt->as.do_loop.body, "a loop");
            break;
        case AST_STMT_FOR_EACH:
            srv_refuse_nested(chk, &stmt->as.for_each.body, "a loop");
            break;
        case AST_STMT_FOR_RANGE:
            srv_refuse_nested(chk, &stmt->as.for_range.body, "a loop");
            break;
        case AST_STMT_CONSIDER:
            for (size_t j = 0; j < stmt->as.consider.branches.count; j++) {
                srv_refuse_nested(chk, &stmt->as.consider.branches.items[j].body, "a branch");
            }
            srv_refuse_nested(chk, &stmt->as.consider.else_body, "a branch");
            break;
        case AST_STMT_WATCH:
            srv_refuse_nested(chk, &stmt->as.watch.body, "a watch body");
            break;
        case AST_STMT_WITH_LOCK:
            srv_refuse_nested(chk, &stmt->as.with_lock.body, "a lock body");
            break;
        case AST_STMT_WITHOUT_WATCHERS:
            srv_refuse_nested(chk, &stmt->as.without_watchers, "a watch body");
            break;
        default:
            break;
        }
    }
    (void)top_level;
}

/* Returns the number of errors reported (0 = clean). */
/* Warning 2130 under --check (include/deprecated.h): each call of a
 * deprecated name in the file, read from its tokens -- a name, plain or
 * qualified, with `(` next -- with the replacement as a fix where it is a
 * plain rename. A run says the same at the call instead, once a site, where
 * `on warning` decides. A function the file declares under the name is its
 * own and not the deprecated one; neither is a declaration's own header. */
static int dep_declared(const AstStmtList *list, const char *name, size_t len) {
    for (size_t i = 0; i < list->count; i++) {
        const AstStmt *st = list->items[i];
        if (st->kind == AST_STMT_FUNCTION && st->as.function.name &&
            strlen(st->as.function.name) == len && memcmp(st->as.function.name, name, len) == 0) {
            return 1;
        }
        if (st->kind == AST_STMT_LIBRARY && dep_declared(&st->as.library.body, name, len)) {
            return 1;
        }
    }
    return 0;
}

static void dep_scan(gb_diagnostics *diags, const char *path, const AstStmtList *program,
                     const char *source, int first_line) {
    if (gb_deprecated_count == 0 || !gb_deprecated_scan() || !source) {
        return;
    }
    Lexer lx;
    lexer_init_at(&lx, source, first_line);
    TokenType before = TOKEN_NEWLINE;
    Token name = {0};
    int have = 0;
    for (;;) {
        Token t = lexer_next(&lx);
        if (t.type == TOKEN_EOF || t.type == TOKEN_ERROR) {
            break;
        }
        if (have && t.type == TOKEN_LPAREN) {
            const GbDeprecated *d = gb_deprecated_find(name.start, (size_t)name.length);
            if (d && !(memchr(name.start, '.', (size_t)name.length) == NULL &&
                       dep_declared(program, name.start, (size_t)name.length))) {
                char message[512];
                snprintf(message, sizeof message,
                         "`%s` is deprecated: it works in every 1.x release and goes in 2.0 "
                         "-- use `%s` instead",
                         d->name, d->replacement);
                gb_span span = { name.line, name.column, name.line, name.column + name.length };
                gb_diagnostics_add(diags, GB_SEVERITY_WARNING, GB_DIAG_RUNTIME_ERROR, 2130,
                                   path, span, message);
                if (d->certain) {
                    gb_diagnostics_set_fix(diags, span, d->replacement);
                }
            }
        }
        have = (t.type == TOKEN_IDENT || t.type == TOKEN_QUALIFIED_IDENT) &&
               before != TOKEN_FUNCTION;
        if (have) {
            name = t;
        }
        before = t.type;
    }
}

static int server_blocks_validate(const AstStmtList *program, const char *path,
                                  gb_diagnostics *diags, const char *source, int first_line) {
    SrvCheck chk = {diags, path, 0, 0};
    const char **names = NULL;
    size_t name_count = 0;
    srv_walk(&chk, program, 1, &names, &name_count);
    free((void *)names);
    gsq_validate(&chk, program, source, first_line);
    dep_scan(diags, path, program, source, first_line);
    return chk.errors;
}

/* The declaration checks gb_parse runs, for a LIBRARY FILE the interpreter
 * parsed itself. They were never run on one, so a `database` block in a loaded
 * library was accepted and then bound nowhere (gbasic-books volume 3, G3),
 * while the same block in the program's own file was refused by name. Answers
 * the number of errors reported into `diags`. */
int gb_validate_declarations(const AstStmtList *program, const char *path,
                             const char *source, gb_diagnostics *diags) {
    return server_blocks_validate(program, path, diags, source, 1);
}

int gb_parse(const char *source, const char *path,
             AstStmtList *out_program, gb_diagnostics *diags) {
    return gb_parse_at(source, path, 1, out_program, diags);
}

int gb_parse_at(const char *source, const char *path, int first_line,
                AstStmtList *out_program, gb_diagnostics *diags) {
    int status = parse_source_reentrant_at(source, path, first_line,
                                           diags, out_program);
    if (status == 0) {
        if (server_blocks_validate(out_program, path, diags, source, first_line) != 0) {
            status = 1;
        }
    }
    return status;
}
