#include "ast.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *xmalloc(size_t size) {
    void *ptr = malloc(size);
    if (!ptr) {
        abort();
    }
    return ptr;
}

/* THE NODE REGISTRY (ast.h, docs/aot_design.md). A segment is one parse:
 * its nodes in the order made, each with its size, so an address inside one
 * (a list held in a statement) is found too. */
typedef struct {
    void *at;
    unsigned size;
    unsigned seg;
    unsigned ord;
    unsigned long serial;     /* made after every node with a smaller one */
} AstNodeRef;
typedef struct {
    unsigned long long hash;
    AstNodeRef *nodes;
    size_t count, cap;
    char *text;               /* kept only when recording is 2 (a build) */
    int first_line;
} AstSegment;
static int ast_recording;
static AstSegment *ast_segments;
static size_t ast_segment_total;
static unsigned ast_open;          /* the open segment plus one, or 0 */
static unsigned long ast_serial;
static AstNodeRef *ast_sorted;     /* every node by address, made when asked */
static size_t ast_sorted_count;

void ast_record_nodes(int on) {
    ast_recording = on;
}

unsigned ast_segment_begin(const char *source, int first_line) {
    unsigned saved = ast_open;
    if (!ast_recording) {
        return saved;
    }
    /* FNV-1a over the text and the line it starts at */
    unsigned long long h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)source; *p; p++) {
        h = (h ^ *p) * 1099511628211ULL;
    }
    h = (h ^ (unsigned)first_line) * 1099511628211ULL;
    AstSegment *grown = realloc(ast_segments, sizeof *grown * (ast_segment_total + 1));
    if (!grown) {
        abort();
    }
    ast_segments = grown;
    ast_segments[ast_segment_total].hash = h;
    ast_segments[ast_segment_total].nodes = NULL;
    ast_segments[ast_segment_total].count = 0;
    ast_segments[ast_segment_total].cap = 0;
    ast_segments[ast_segment_total].text = NULL;
    if (ast_recording == 2) {
        size_t n = strlen(source) + 1;
        ast_segments[ast_segment_total].text = malloc(n);
        if (!ast_segments[ast_segment_total].text) {
            abort();
        }
        memcpy(ast_segments[ast_segment_total].text, source, n);
    }
    ast_segments[ast_segment_total].first_line = first_line;
    ast_open = (unsigned)++ast_segment_total;
    return saved;
}

void ast_segment_end(unsigned saved) {
    ast_open = saved;
}

/* answers the node's ordinal plus one in the open segment, or 0 */
static unsigned ast_note(void *at, size_t size) {
    if (!ast_open) {
        return 0;
    }
    AstSegment *s = &ast_segments[ast_open - 1];
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 256;
        AstNodeRef *grown = realloc(s->nodes, sizeof *grown * s->cap);
        if (!grown) {
            abort();
        }
        s->nodes = grown;
    }
    AstNodeRef *r = &s->nodes[s->count];
    r->at = at;
    r->size = (unsigned)size;
    r->seg = ast_open - 1;
    r->ord = (unsigned)s->count;
    r->serial = ++ast_serial;
    s->count++;
    free(ast_sorted);
    ast_sorted = NULL;
    return (unsigned)s->count;
}

AstStmt *ast_segment_stmt(unsigned seg, unsigned ord) {
    if (seg >= ast_segment_total || ord >= ast_segments[seg].count ||
        ast_segments[seg].nodes[ord].size != sizeof(AstStmt)) {
        return NULL;
    }
    return ast_segments[seg].nodes[ord].at;
}

const char *ast_segment_text(unsigned seg, int *first_line) {
    if (seg >= ast_segment_total) {
        return NULL;
    }
    *first_line = ast_segments[seg].first_line;
    return ast_segments[seg].text;
}

size_t ast_segment_count(void) {
    return ast_segment_total;
}

unsigned long long ast_segment_hash(unsigned seg) {
    return seg < ast_segment_total ? ast_segments[seg].hash : 0;
}

size_t ast_segment_nodes(unsigned seg) {
    return seg < ast_segment_total ? ast_segments[seg].count : 0;
}

void *ast_segment_node(unsigned seg, unsigned ord) {
    if (seg >= ast_segment_total || ord >= ast_segments[seg].count) {
        return NULL;
    }
    return ast_segments[seg].nodes[ord].at;
}

static int ast_ref_order(const void *a, const void *b) {
    const AstNodeRef *x = a, *y = b;
    if (x->at != y->at) {
        return (uintptr_t)x->at < (uintptr_t)y->at ? -1 : 1;
    }
    return x->serial < y->serial ? -1 : x->serial > y->serial;
}

int ast_locate(const void *p, unsigned *seg, unsigned *ord, size_t *off) {
    if (!ast_sorted) {
        size_t n = 0;
        for (size_t i = 0; i < ast_segment_total; i++) {
            n += ast_segments[i].count;
        }
        ast_sorted = malloc(sizeof *ast_sorted * (n ? n : 1));
        if (!ast_sorted) {
            abort();
        }
        ast_sorted_count = 0;
        for (size_t i = 0; i < ast_segment_total; i++) {
            for (size_t k = 0; k < ast_segments[i].count; k++) {
                if (ast_segments[i].nodes[k].at) {
                    ast_sorted[ast_sorted_count++] = ast_segments[i].nodes[k];
                }
            }
        }
        qsort(ast_sorted, ast_sorted_count, sizeof *ast_sorted, ast_ref_order);
    }
    /* the last node starting at or before p: a freed node's address made
     * again is the later one, which sorts after it */
    size_t lo = 0, hi = ast_sorted_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if ((uintptr_t)ast_sorted[mid].at <= (uintptr_t)p) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo == 0) {
        return 0;
    }
    const AstNodeRef *r = &ast_sorted[lo - 1];
    if ((uintptr_t)p >= (uintptr_t)r->at + r->size) {
        return 0;
    }
    *seg = r->seg;
    *ord = r->ord;
    *off = (size_t)((uintptr_t)p - (uintptr_t)r->at);
    return 1;
}

/* A statement node starts zeroed, so a field added later (the profiler's
 * counts) needs no line in each of the constructors below. */
static AstStmt *stmt_alloc(void) {
    AstStmt *stmt = calloc(1, sizeof(*stmt));
    if (!stmt) {
        abort();
    }
    unsigned ord = ast_note(stmt, sizeof *stmt);
    if (ord) {
        stmt->aot_seg = ast_open;
        stmt->aot_ord = ord - 1;
    }
    return stmt;
}

static void *xrealloc(void *ptr, size_t size) {
    void *next = realloc(ptr, size);
    if (!next) {
        abort();
    }
    return next;
}

AstStmtList ast_stmt_list_empty(void) {
    AstStmtList list = {0};
    return list;
}

AstStmtList ast_stmt_list_append(AstStmtList list, AstStmt *stmt) {
    list.items = xrealloc(list.items, sizeof(AstStmt *) * (list.count + 1));
    list.items[list.count++] = stmt;
    return list;
}

AstExprList ast_expr_list_empty(void) {
    AstExprList list = {0};
    return list;
}

AstExprList ast_expr_list_append(AstExprList list, AstExpr *expr) {
    list.items = xrealloc(list.items, sizeof(AstExpr *) * (list.count + 1));
    list.items[list.count++] = expr;
    return list;
}

AstRecordFieldList ast_record_field_list_empty(void) {
    AstRecordFieldList list = {0};
    return list;
}

AstRecordFieldList ast_record_field_list_append(AstRecordFieldList list, char *name, AstExpr *value) {
    return ast_record_field_list_append_policy(list, name, value, AST_FIELD_POLICY_COPY, NULL);
}

AstRecordFieldList ast_record_field_list_append_policy(AstRecordFieldList list, char *name, AstExpr *value, AstFieldPolicy policy, AstExpr *reset_expr) {
    list.items = xrealloc(list.items, sizeof(AstRecordField) * (list.count + 1));
    list.items[list.count].name = name;
    list.items[list.count].value = value;
    list.items[list.count].policy = policy;
    list.items[list.count].reset_expr = reset_expr;
    list.count++;
    return list;
}

AstConsiderBranchList ast_consider_branch_list_empty(void) {
    AstConsiderBranchList list = {0};
    return list;
}

AstConsiderBranchList ast_consider_branch_list_append(AstConsiderBranchList list, AstExpr *match, AstStmtList body) {
    list.items = xrealloc(list.items, sizeof(AstConsiderBranch) * (list.count + 1));
    list.items[list.count].match = match;
    list.items[list.count].body = body;
    list.count++;
    return list;
}

AstNameList ast_name_list_empty(void) {
    AstNameList list = {0};
    return list;
}

static AstNameList name_list_push(AstNameList list, char *name, AstExpr *dflt) {
    list.items = xrealloc(list.items, sizeof(char *) * (list.count + 1));
    list.defaults = xrealloc(list.defaults, sizeof(AstExpr *) * (list.count + 1));
    list.items[list.count] = name;
    list.defaults[list.count] = dflt;
    if (list.locks) {
        list.locks = xrealloc(list.locks, sizeof(AstTypeLock) * (list.count + 1));
        list.locks[list.count] = ast_type_lock_none();
    }
    list.count++;
    if (!dflt) {
        /* `required` is the count of leading parameters with no default. A
         * default followed by a required parameter is a gap, and the caller
         * checks for it by comparing this against the position. */
        if (list.required == list.count - 1) {
            list.required = list.count;
        }
    }
    return list;
}

AstNameList ast_name_list_append(AstNameList list, char *name) {
    return name_list_push(list, name, NULL);
}

/* Lock the parameter just appended. The lock array is created on the first
 * lock, so a list with none -- every list but a typed function's -- carries
 * NULL and costs nothing. */
AstNameList ast_name_list_lock_last(AstNameList list, AstTypeLock lock) {
    if (!list.locks) {
        list.locks = xmalloc(sizeof(AstTypeLock) * list.count);
        for (size_t i = 0; i < list.count; i++) {
            list.locks[i] = ast_type_lock_none();
        }
    }
    list.locks[list.count - 1] = lock;
    return list;
}

AstNameList ast_name_list_append_default(AstNameList list, char *name,
                                         AstExpr *default_value) {
    return name_list_push(list, name, default_value);
}

static AstExpr *ast_expr_new(AstExprKind kind) {
    AstExpr *expr = xmalloc(sizeof(*expr));
    memset(expr, 0, sizeof *expr);   /* every flag a kind does not set is off */
    expr->kind = kind;
    ast_note(expr, sizeof *expr);
    return expr;
}

AstExpr *ast_number(double value, long long exact, int is_exact, int scale) {
    AstExpr *expr = ast_expr_new(AST_EXPR_NUMBER);
    expr->as.num.value = value;
    expr->as.num.exact = exact;
    expr->as.num.is_exact = is_exact;
    expr->as.num.scale = scale;
    return expr;
}

AstExpr *ast_string(char *value) {
    AstExpr *expr = ast_expr_new(AST_EXPR_STRING);
    expr->as.string = value;
    return expr;
}

AstExpr *ast_ident(char *name) {
    AstExpr *expr = ast_expr_new(AST_EXPR_IDENT);
    expr->as.ident = name;
    return expr;
}

AstExpr *ast_bool(int value) {
    AstExpr *expr = ast_expr_new(AST_EXPR_BOOL);
    expr->as.boolean = value;
    return expr;
}

AstExpr *ast_null(void) {
    AstExpr *expr = ast_expr_new(AST_EXPR_NULL);
    return expr;
}

AstExpr *ast_unknown(void) {
    AstExpr *expr = ast_expr_new(AST_EXPR_UNKNOWN);
    return expr;
}

AstExpr *ast_array(AstExprList items) {
    AstExpr *expr = ast_expr_new(AST_EXPR_ARRAY);
    expr->as.array = items;
    return expr;
}

AstExpr *ast_record(AstRecordFieldList fields) {
    AstExpr *expr = ast_expr_new(AST_EXPR_RECORD);
    expr->as.record = fields;
    return expr;
}

AstExpr *ast_duration(AstDuration duration) {
    AstExpr *expr = ast_expr_new(AST_EXPR_DURATION);
    expr->as.duration = duration;
    return expr;
}

AstExpr *ast_index(AstExpr *array, AstExpr *index) {
    AstExpr *expr = ast_expr_new(AST_EXPR_INDEX);
    expr->as.index.array = array;
    expr->as.index.index = index;
    return expr;
}

AstExpr *ast_index_list(AstExpr *array, AstExprList items) {
    AstExpr *expr = ast_index(array, ast_array(items));
    expr->as.index.list = 1;
    return expr;
}

AstExpr *ast_column(char *name) {
    AstExpr *expr = ast_expr_new(AST_EXPR_COLUMN);
    expr->as.ident = name;
    return expr;
}

AstExpr *ast_project(AstExpr *object, AstNameList names) {
    AstExpr *expr = ast_expr_new(AST_EXPR_PROJECT);
    expr->as.project.object = object;
    expr->as.project.names = names;
    return expr;
}

AstExpr *ast_field(AstExpr *object, char *field) {
    AstExpr *expr = ast_expr_new(AST_EXPR_FIELD);
    expr->as.field.object = object;
    expr->as.field.field = field;
    return expr;
}

AstExpr *ast_call(char *name, AstExprList args) {
    AstExpr *expr = ast_expr_new(AST_EXPR_CALL);
    expr->as.call.library = NULL;
    expr->as.call.name = name;
    expr->as.call.args = args;
    expr->as.call.receiver = NULL;
    return expr;
}

AstExpr *ast_qualified_call(char *library, char *name, AstExprList args) {
    AstExpr *expr = ast_call(name, args);
    expr->as.call.library = library;
    return expr;
}

/* A method call whose receiver is an arbitrary expression (a.b.method(),
 * make().method()). library stays NULL; the evaluator evaluates `receiver` once
 * and dispatches by runtime kind. */
AstExpr *ast_method_call(AstExpr *receiver, char *name, AstExprList args) {
    AstExpr *expr = ast_call(name, args);
    expr->as.call.receiver = receiver;
    return expr;
}

AstModifierUse ast_modifier_none(void) {
    AstModifierUse modifier = {0};
    return modifier;
}

AstModifierUse ast_modifier_use(char *name, AstExprList args) {
    AstModifierUse modifier;
    modifier.library = NULL;
    modifier.name = name;
    modifier.args = args;
    modifier.next = NULL;   /* one stage unless the clause says otherwise */
    return modifier;
}

AstModifierSignature ast_modifier_signature(char *name, AstNameList params) {
    AstModifierSignature signature;
    signature.name = name;
    signature.params = params;
    return signature;
}

AstExpr *ast_binary(char *op, AstModifierUse modifier, AstExpr *left, AstExpr *right) {
    AstExpr *expr = ast_expr_new(AST_EXPR_BINARY);
    expr->as.binary.op = op;
    expr->as.binary.modifier = modifier;
    expr->as.binary.left = left;
    expr->as.binary.right = right;
    return expr;
}

AstExpr *ast_unary(char *op, AstExpr *child) {
    AstExpr *expr = ast_expr_new(AST_EXPR_UNARY);
    expr->as.unary.op = op;
    expr->as.unary.expr = child;
    return expr;
}

AstExpr *ast_conditional(AstExpr *condition, AstExpr *then_value, AstExpr *else_value) {
    AstExpr *expr = ast_expr_new(AST_EXPR_CONDITIONAL);
    expr->as.conditional.condition = condition;
    expr->as.conditional.then_value = then_value;
    expr->as.conditional.else_value = else_value;
    return expr;
}

AstExpr *ast_modifier_apply(AstModifierUse modifier, AstExpr *value) {
    AstExpr *expr = ast_expr_new(AST_EXPR_MODIFIER_APPLY);
    expr->as.modifier_apply.modifier = modifier;
    expr->as.modifier_apply.value = value;
    return expr;
}

AstExpr *ast_new(AstExpr *proto, AstExpr *with) {
    AstExpr *expr = ast_expr_new(AST_EXPR_NEW);
    expr->as.derive.proto = proto;
    expr->as.derive.with = with;
    return expr;
}

AstExpr *ast_spawn(char *name, AstExprList args) {
    /* spawn reuses the call shape: a named entry function plus its arguments. */
    AstExpr *expr = ast_expr_new(AST_EXPR_SPAWN);
    expr->as.call.library = NULL;
    expr->as.call.name = name;
    expr->as.call.args = args;
    return expr;
}

AstExpr *ast_expr_position(AstExpr *expr, int line, int column) {
    if (!expr) {
        return NULL;
    }
    expr->line = line;
    expr->column = column;
    return expr;
}

AstStmt *ast_assign(AstExpr *target, AstModifierUse modifier, AstExpr *value) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_ASSIGN;
    stmt->as.assign.target = target;
    stmt->as.assign.modifier = modifier;
    stmt->as.assign.value = value;
    stmt->as.assign.op = 0;
    stmt->as.assign.lock = ast_type_lock_none();
    return stmt;
}

AstTypeLock ast_type_lock_none(void) {
    AstTypeLock lock = { NULL, NULL, 0, 0, 0 };
    return lock;
}

AstTypeLock ast_type_lock(char *name, char *arg, int line, int column) {
    AstTypeLock lock = { name, arg, line, column, 0 };
    return lock;
}

void ast_type_lock_free(AstTypeLock lock) {
    free(lock.name);
    free(lock.arg);
}

AstStmt *ast_assign_locked(AstExpr *target, AstTypeLock lock, AstExpr *value) {
    AstStmt *stmt = ast_assign(target, ast_modifier_none(), value);
    stmt->as.assign.lock = lock;
    return stmt;
}

AstStmt *ast_assign_op(AstExpr *target, AstModifierUse modifier, AstExpr *value, char op) {
    AstStmt *stmt = ast_assign(target, modifier, value);
    stmt->as.assign.op = op;
    return stmt;
}

AstStmt *ast_print(AstExpr *expr) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_PRINT;
    stmt->as.print.expr = expr;
    stmt->as.print.to_stderr = 0;
    return stmt;
}

/* PLAT-STDERR: `print to error <expression>` -- the same statement with standard
 * error as its destination. */
AstStmt *ast_print_error(AstExpr *expr) {
    AstStmt *stmt = ast_print(expr);
    stmt->as.print.to_stderr = 1;
    return stmt;
}

AstStmt *ast_expr_stmt(AstExpr *expr) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_EXPR;
    stmt->as.expr_stmt = expr;
    return stmt;
}

AstStmt *ast_with_lock(AstExpr *file, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WITH_LOCK;
    stmt->as.with_lock.file = file;
    stmt->as.with_lock.body = body;
    return stmt;
}

AstStmt *ast_with_principal(AstExpr *value, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WITH_PRINCIPAL;
    stmt->as.with_principal.value = value;
    stmt->as.with_principal.body = body;
    return stmt;
}

AstStmt *ast_for_each(char *name, char *index_name, AstExpr *iterable,
                      AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_FOR_EACH;
    stmt->as.for_each.name = name;
    stmt->as.for_each.index_name = index_name;
    stmt->as.for_each.lock = ast_type_lock_none();
    stmt->as.for_each.dead_checked = 0;
    stmt->as.for_each.dead_line = 0;
    stmt->as.for_each.dead_column = 0;
    stmt->as.for_each.iterable = iterable;
    stmt->as.for_each.body = body;
    return stmt;
}

AstStmt *ast_for_each_locked(char *name, AstTypeLock lock, char *index_name,
                             AstExpr *iterable, AstStmtList body) {
    AstStmt *stmt = ast_for_each(name, index_name, iterable, body);
    stmt->as.for_each.lock = lock;
    return stmt;
}

AstStmt *ast_do_loop(AstStmtList body, AstExpr *condition) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_DO_LOOP;
    stmt->as.do_loop.body = body;
    stmt->as.do_loop.condition = condition;
    return stmt;
}

AstStmt *ast_for_range(char *name, AstExpr *start, AstExpr *limit,
                       AstExpr *step, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_FOR_RANGE;
    stmt->as.for_range.name = name;
    stmt->as.for_range.start = start;
    stmt->as.for_range.limit = limit;
    stmt->as.for_range.step = step;   /* NULL means 1 */
    stmt->as.for_range.body = body;
    return stmt;
}

AstStmt *ast_function(char *name, AstNameList params, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_FUNCTION;
    stmt->as.function.params = params;
    stmt->as.function.body = body;
    stmt->as.function.object = NULL;
    stmt->as.function.field = NULL;
    stmt->as.function.source_path = NULL;   /* stamped at registration, see ast.h */
    stmt->as.function.library = NULL;       /* likewise */
    stmt->as.function.returns = ast_type_lock_none();
    stmt->as.function.param_dead = NULL;
    stmt->as.function.param_dead_checked = 0;
    /* A dotted name (`function obj.method()`) is the define-and-attach sugar: an
     * executable statement, not a hoisted declaration (first_class_functions_design
     * §6-7). Split it now; the internal registered name is generated lazily at
     * eval time from source position (it must be deterministic for §10). */
    char *dot = strchr(name, '.');
    if (dot) {
        size_t object_len = (size_t)(dot - name);
        char *object = xmalloc(object_len + 1);
        memcpy(object, name, object_len);
        object[object_len] = '\0';
        stmt->as.function.object = object;
        size_t field_len = strlen(dot + 1);
        char *field = xmalloc(field_len + 1);
        memcpy(field, dot + 1, field_len + 1);
        stmt->as.function.field = field;
        stmt->as.function.name = NULL;   /* filled in at registration time */
        free(name);
    } else {
        stmt->as.function.name = name;
    }
    return stmt;
}

AstStmt *ast_function_returning(char *name, AstNameList params, AstTypeLock returns, AstStmtList body) {
    AstStmt *stmt = ast_function(name, params, body);
    stmt->as.function.returns = returns;
    return stmt;
}

AstStmt *ast_return(AstExpr *expr) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_RETURN;
    stmt->as.return_expr = expr;
    return stmt;
}

AstStmt *ast_label(char *name) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_LABEL;
    stmt->as.label = name;
    return stmt;
}

AstStmt *ast_goto(char *name) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_GOTO;
    stmt->as.goto_label = name;
    return stmt;
}

AstStmt *ast_gosub(char *name) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_GOSUB;
    stmt->as.gosub_label = name;
    return stmt;
}

AstStmt *ast_watch(char *name, AstNameList names, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WATCH;
    stmt->as.watch.name = name;          /* NULL for the anonymous form */
    stmt->as.watch.names = names;
    stmt->as.watch.body = body;
    return stmt;
}

AstWindowItemList ast_window_item_list_empty(void) {
    AstWindowItemList list = {NULL, 0};
    return list;
}

AstWindowItemList ast_window_item_list_append(AstWindowItemList list, AstWindowItem *item) {
    AstWindowItem **items = realloc(list.items, sizeof(*items) * (list.count + 1));
    if (!items) {
        abort();
    }
    items[list.count] = item;
    list.items = items;
    list.count = list.count + 1;
    return list;
}

static AstWindowItem *window_item_new(AstWindowItemKind kind, int line, int column) {
    AstWindowItem *item = calloc(1, sizeof(*item));
    if (!item) {
        abort();
    }
    item->kind = kind;
    item->options = ast_record_field_list_empty();
    item->entries = ast_window_item_list_empty();
    item->body = ast_stmt_list_empty();
    item->line = line;
    item->column = column;
    return item;
}

AstWindowItem *ast_window_leaf(char *word, char *name, AstRecordFieldList options,
                               int line, int column) {
    AstWindowItem *item = window_item_new(AST_WINDOW_LEAF, line, column);
    item->word = word;
    item->name = name;
    item->options = options;
    return item;
}

AstWindowItem *ast_window_container(char *word, char *label, AstRecordFieldList options,
                                    AstWindowItemList entries, char *close_word,
                                    int line, int column) {
    AstWindowItem *item = window_item_new(AST_WINDOW_CONTAINER, line, column);
    item->word = word;
    item->label = label;
    item->options = options;
    item->entries = entries;
    item->close_word = close_word;
    return item;
}

AstWindowItem *ast_window_form(char *word, char *verb, char *direction, char *subject,
                               AstWindowItemList entries, char *close_word,
                               int line, int column) {
    AstWindowItem *item = window_item_new(AST_WINDOW_CONTAINER, line, column);
    item->word = word;
    item->subject_verb = verb;
    item->subject_direction = direction;
    item->subject = subject;
    item->entries = entries;
    item->close_word = close_word;
    return item;
}

/* A CONTAINER THAT CARRIES BOTH A NAME AND A SUBJECT -- `table orders to show
 * lines`. Separate from ast_window_form rather than giving that one an extra
 * NULL at every call site, since the two shapes are different productions and
 * a reader of the grammar should see which is which. */
/* A CONTAINER WITH A NAME AND A CAPTION -- `dock branches "Branches"`, the one
 * shape in this vocabulary carrying both (§0.30). §0.8's one-slot rule is a
 * fact about the two shapes of a head that END IN `NEWLINE`, and this head has
 * a STRING between them, so the parser never has to choose: measured at ZERO
 * bison conflicts before the word existed.
 *
 * A DOCK NEEDS BOTH FOR DIFFERENT REASONS. The caption is what a person reads
 * on the pane's title bar; the NAME is what `ui.set` and `ui.dock` address and
 * what Qt's own `saveState` keys a stored layout by -- measured, a dock with
 * no `objectName` makes saveState WARN and omit it, so "restore my layout"
 * would come back silently partial. */
AstWindowItem *ast_window_named_container(char *word, char *name, char *label,
                                          AstWindowItemList entries,
                                          char *close_word, int line,
                                          int column) {
    AstWindowItem *item = window_item_new(AST_WINDOW_CONTAINER, line, column);
    item->word = word;
    item->name = name;
    item->label = label;
    item->options = ast_record_field_list_empty();
    item->entries = entries;
    item->close_word = close_word;
    return item;
}

AstWindowItem *ast_window_named_form(char *word, char *name, char *verb,
                                     char *direction, char *subject,
                                     AstWindowItemList entries,
                                     char *close_word, int line, int column) {
    AstWindowItem *item = window_item_new(AST_WINDOW_CONTAINER, line, column);
    item->word = word;
    item->name = name;
    item->subject_verb = verb;
    item->subject_direction = direction;
    item->subject = subject;
    item->entries = entries;
    item->close_word = close_word;
    return item;
}

AstWindowItem *ast_window_handler(char *target, char *signal, AstStmtList body,
                                  int line, int column) {
    AstWindowItem *item = window_item_new(AST_WINDOW_HANDLER, line, column);
    item->event_target = target;
    item->event_signal = signal;
    item->body = body;
    return item;
}

AstStmt *ast_window(char *name, AstRecordFieldList options, AstWindowItemList items,
                    char *close_word, char *verb, char *direction, char *subject,
                    int line, int column) {
    AstStmt *stmt = stmt_alloc();
    memset(stmt, 0, sizeof(*stmt));
    stmt->kind = AST_STMT_WINDOW;
    stmt->as.window.name = name;
    stmt->as.window.options = options;
    stmt->as.window.items = items;
    stmt->as.window.close_word = close_word;
    stmt->as.window.subject_verb = verb;
    stmt->as.window.subject_direction = direction;
    stmt->as.window.subject = subject;
    stmt->line = line;
    stmt->column = column;
    return stmt;
}

AstShapeFieldList ast_shape_field_list_empty(void) {
    AstShapeFieldList list = { NULL, 0 };
    return list;
}

AstShapeFieldList ast_shape_field_list_append(AstShapeFieldList list, AstShapeField field) {
    AstShapeField *grown = realloc(list.items, sizeof(AstShapeField) * (list.count + 1));
    if (!grown) {
        abort();
    }
    grown[list.count] = field;
    list.items = grown;
    list.count++;
    return list;
}

AstShapeBody ast_shape_body_empty(void) {
    AstShapeBody body = { { NULL, 0 }, NULL, 0 };
    return body;
}

AstShapeBody ast_shape_body_add_field(AstShapeBody body, AstShapeField field) {
    body.fields = ast_shape_field_list_append(body.fields, field);
    return body;
}

AstShapeBody ast_shape_body_add_method(AstShapeBody body, AstStmt *method) {
    AstStmt **grown = realloc(body.methods, sizeof(AstStmt *) * (body.method_count + 1));
    if (!grown) {
        abort();
    }
    grown[body.method_count++] = method;
    body.methods = grown;
    return body;
}

AstStmt *ast_shape(char *name, AstShapeFieldList fields, AstStmt **methods,
                   size_t method_count, int line, int column) {
    AstStmt *stmt = stmt_alloc();
    memset(stmt, 0, sizeof(*stmt));
    stmt->kind = AST_STMT_SHAPE;
    stmt->as.shape.name = name;
    stmt->as.shape.fields = fields;
    stmt->as.shape.methods = methods;
    stmt->as.shape.method_count = method_count;
    stmt->line = line;
    stmt->column = column;
    return stmt;
}

AstStmt *ast_database(char *name, AstRecordFieldList options, int line, int column) {
    AstStmt *stmt = stmt_alloc();
    memset(stmt, 0, sizeof(*stmt));
    stmt->kind = AST_STMT_DATABASE;
    stmt->as.database.name = name;
    stmt->as.database.options = options;
    stmt->line = line;
    stmt->column = column;
    return stmt;
}

AstStmt *ast_sql(char *name, char *database, char *text, int text_line, int text_column,
                 int line, int column) {
    AstStmt *stmt = stmt_alloc();
    memset(stmt, 0, sizeof(*stmt));
    stmt->kind = AST_STMT_SQL;
    stmt->as.sql.name = name;
    stmt->as.sql.database = database;
    stmt->as.sql.text = text;
    stmt->as.sql.text_line = text_line;
    stmt->as.sql.text_column = text_column;
    stmt->line = line;
    stmt->column = column;
    return stmt;
}

AstServerItemList ast_server_item_list_empty(void) {
    AstServerItemList list = {NULL, 0};
    return list;
}

AstServerItemList ast_server_item_list_append(AstServerItemList list, AstServerItem *item) {
    AstServerItem **items = realloc(list.items, sizeof(*items) * (list.count + 1));
    if (!items) {
        abort();
    }
    items[list.count] = item;
    list.items = items;
    list.count = list.count + 1;
    return list;
}

static AstServerItem *server_item_new(AstServerItemKind kind, int line, int column) {
    AstServerItem *item = xmalloc(sizeof(*item));
    memset(item, 0, sizeof(*item));
    item->kind = kind;
    item->line = line;
    item->column = column;
    return item;
}

AstServerItem *ast_server_directive(char *word, AstNameList strings, int line, int column) {
    AstServerItem *item = server_item_new(AST_SERVER_DIRECTIVE, line, column);
    item->word = word;
    item->strings = strings;
    return item;
}

AstServerItem *ast_server_handler(char *word, char *path, AstNameList params,
                                  AstStmtList body, char *close_word, int line, int column) {
    AstServerItem *item = server_item_new(AST_SERVER_HANDLER, line, column);
    item->word = word;
    item->path = path;
    item->params = params;
    item->body = body;
    item->close_word = close_word;
    return item;
}

AstServerItem *ast_server_site(char *word, char *name, AstRecordFieldList options,
                               AstServerItemList entries, char *close_word, int line, int column) {
    AstServerItem *item = server_item_new(AST_SERVER_SITE, line, column);
    item->word = word;
    item->name = name;
    item->options = options;
    item->entries = entries;
    item->close_word = close_word;
    return item;
}

AstServerItem *ast_server_hook(char *word, AstStmtList body, int line, int column) {
    AstServerItem *item = server_item_new(AST_SERVER_HOOK, line, column);
    item->word = word;
    item->body = body;
    return item;
}

AstStmt *ast_server(char *word, char *name, AstRecordFieldList options,
                    AstServerItemList items, char *close_word) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_SERVER;
    stmt->as.server.word = word;
    stmt->as.server.name = name;
    stmt->as.server.options = options;
    stmt->as.server.items = items;
    stmt->as.server.close_word = close_word;
    return stmt;
}

AstStmt *ast_unwatch(AstExpr *expr) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_UNWATCH;
    stmt->as.unwatch_expr = expr;
    return stmt;
}

AstStmt *ast_wait(AstExpr *condition, AstExpr *limit) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WAIT;
    stmt->as.wait.condition = condition;
    stmt->as.wait.limit = limit;
    return stmt;
}

AstStmt *ast_without_watchers(AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WITHOUT_WATCHERS;
    stmt->as.without_watchers = body;
    return stmt;
}

AstStmt *ast_on_error_goto(char *label) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_ON_ERROR_GOTO;
    stmt->as.on_error_label = label;
    return stmt;
}

AstStmt *ast_on_error_goto_next(void) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_ON_ERROR_GOTO_NEXT;
    return stmt;
}

AstStmt *ast_on_error_stop(void) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_ON_ERROR_STOP;
    return stmt;
}

AstStmt *ast_on_warning(int mode) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_ON_WARNING;
    stmt->as.warn_mode = mode;
    return stmt;
}

AstStmt *ast_warning(AstExpr *message) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WARNING;
    stmt->as.error_message = message;
    return stmt;
}

AstStmt *ast_error(AstExpr *message) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_ERROR;
    stmt->as.error_message = message;
    return stmt;
}

AstStmt *ast_modifier(char *name, AstNameList params, char *context, int exported, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_MODIFIER;
    stmt->as.modifier.name = name;
    stmt->as.modifier.params = params;
    stmt->as.modifier.context = context;
    stmt->as.modifier.exported = exported;
    stmt->as.modifier.body = body;
    return stmt;
}

AstStmt *ast_program(char *name, AstNameList args, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_PROGRAM;
    stmt->as.program.name = name;
    stmt->as.program.args = args;
    stmt->as.program.body = body;
    return stmt;
}

AstStmt *ast_library(char *name, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_LIBRARY;
    stmt->as.library.name = name;
    stmt->as.library.body = body;
    return stmt;
}

AstStmt *ast_use(char *name, char *path, char *alias) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_USE;
    stmt->as.use_stmt.name = name;
    stmt->as.use_stmt.path = path;
    stmt->as.use_stmt.alias = alias;
    return stmt;
}

AstStmt *ast_if(AstExpr *condition, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_IF;
    stmt->as.if_stmt.condition = condition;
    stmt->as.if_stmt.body = body;
    stmt->as.if_stmt.else_body = ast_stmt_list_empty();
    return stmt;
}

AstStmt *ast_while(AstExpr *condition, AstStmtList body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_WHILE;
    stmt->as.while_stmt.condition = condition;
    stmt->as.while_stmt.body = body;
    return stmt;
}

AstStmt *ast_consider(AstExpr *subject, AstConsiderBranchList branches, AstStmtList else_body) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_CONSIDER;
    stmt->as.consider.subject = subject;
    stmt->as.consider.branches = branches;
    stmt->as.consider.else_body = else_body;
    return stmt;
}

AstStmt *ast_break(char *target) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_BREAK;
    stmt->as.loop_target = target;
    return stmt;
}

AstStmt *ast_continue(char *target) {
    AstStmt *stmt = stmt_alloc();
    stmt->kind = AST_STMT_CONTINUE;
    stmt->as.loop_target = target;
    return stmt;
}

AstStmt *ast_stmt_position(AstStmt *stmt, int line, int column) {
    stmt->line = line;
    stmt->column = column;
    stmt->end_line = 0;
    stmt->end_column = 0;
    return stmt;
}

AstStmt *ast_stmt_span(AstStmt *stmt, int line, int column,
                       int end_line, int end_column) {
    stmt->line = line;
    stmt->column = column;
    stmt->end_line = end_line;
    stmt->end_column = end_column;
    return stmt;
}

static void dump_indent(int indent) {
    for (int i = 0; i < indent; i++) {
        printf("  ");
    }
}

static void dump_expr(AstExpr *expr, int indent) {
    if (!expr) {
        dump_indent(indent);
        printf("(null)\n");
        return;
    }

    dump_indent(indent);
    switch (expr->kind) {
    case AST_EXPR_NUMBER:
        printf("Number %g\n", expr->as.num.value);
        break;
    case AST_EXPR_STRING:
        printf("String \"%s\"\n", expr->as.string);
        break;
    case AST_EXPR_IDENT:
        printf("Identifier %s\n", expr->as.ident);
        break;
    case AST_EXPR_BOOL:
        printf("Boolean %s\n", expr->as.boolean ? "true" : "false");
        break;
    case AST_EXPR_NULL:
        printf("Nothing\n");
        break;
    case AST_EXPR_UNKNOWN:
        printf("Unknown\n");
        break;
    case AST_EXPR_ARRAY:
        printf("Array\n");
        for (size_t i = 0; i < expr->as.array.count; i++) {
            dump_expr(expr->as.array.items[i], indent + 1);
        }
        break;
    case AST_EXPR_RECORD:
        printf("Record\n");
        for (size_t i = 0; i < expr->as.record.count; i++) {
            AstRecordField *field = &expr->as.record.items[i];
            dump_indent(indent + 1);
            /* COPY is the default and prints no suffix, so existing AST dumps
             * for un-annotated records stay byte-for-byte unchanged. */
            const char *policy_suffix =
                field->policy == AST_FIELD_POLICY_LINK ? " (link)" :
                field->policy == AST_FIELD_POLICY_RESET ? " (reset)" :
                field->policy == AST_FIELD_POLICY_EXCLUDE ? " (exclude)" : "";
            printf("Field %s%s\n", field->name, policy_suffix);
            if (field->policy == AST_FIELD_POLICY_RESET && field->reset_expr) {
                dump_indent(indent + 2);
                printf("ResetValue\n");
                dump_expr(field->reset_expr, indent + 3);
            }
            dump_expr(field->value, indent + 2);
        }
        break;
    case AST_EXPR_DURATION:
        printf("Duration years=%d months=%d weeks=%d days=%d hours=%d minutes=%d seconds=%d\n",
               expr->as.duration.years,
               expr->as.duration.months,
               expr->as.duration.weeks,
               expr->as.duration.days,
               expr->as.duration.hours,
               expr->as.duration.minutes,
               expr->as.duration.seconds);
        break;
    case AST_EXPR_INDEX:
        printf("Index\n");
        dump_indent(indent + 1);
        printf("Array\n");
        dump_expr(expr->as.index.array, indent + 2);
        dump_indent(indent + 1);
        printf(expr->as.index.list ? "Subscripts\n" : "Subscript\n");
        dump_expr(expr->as.index.index, indent + 2);
        break;
    case AST_EXPR_COLUMN:
        printf("Column %s\n", expr->as.ident);
        break;
    case AST_EXPR_PROJECT:
        printf("Project");
        for (size_t i = 0; i < expr->as.project.names.count; i++) {
            printf("%s%s", i ? ", " : " ", expr->as.project.names.items[i]);
        }
        printf("\n");
        dump_expr(expr->as.project.object, indent + 1);
        break;
    case AST_EXPR_FIELD:
        printf("FieldAccess %s\n", expr->as.field.field);
        dump_expr(expr->as.field.object, indent + 1);
        break;
    case AST_EXPR_CALL:
        if (expr->as.call.receiver) {
            printf("MethodCall .%s\n", expr->as.call.name);
            dump_expr(expr->as.call.receiver, indent + 1);
        } else if (expr->as.call.library) {
            printf("Call %s.%s\n", expr->as.call.library, expr->as.call.name);
        } else {
            printf("Call %s\n", expr->as.call.name);
        }
        for (size_t i = 0; i < expr->as.call.args.count; i++) {
            dump_expr(expr->as.call.args.items[i], indent + 1);
        }
        break;
    case AST_EXPR_BINARY:
        if (expr->as.binary.modifier.name) {
            if (expr->as.binary.modifier.library) {
                printf("Binary %s modifier(%s.%s)\n",
                       expr->as.binary.op,
                       expr->as.binary.modifier.library,
                       expr->as.binary.modifier.name);
            } else {
                printf("Binary %s modifier(%s)\n", expr->as.binary.op, expr->as.binary.modifier.name);
            }
            for (size_t i = 0; i < expr->as.binary.modifier.args.count; i++) {
                dump_expr(expr->as.binary.modifier.args.items[i], indent + 1);
            }
        } else {
            printf("Binary %s\n", expr->as.binary.op);
        }
        dump_expr(expr->as.binary.left, indent + 1);
        dump_expr(expr->as.binary.right, indent + 1);
        break;
    case AST_EXPR_UNARY:
        printf("Unary %s\n", expr->as.unary.op);
        dump_expr(expr->as.unary.expr, indent + 1);
        break;
    case AST_EXPR_CONDITIONAL:
        printf("Conditional\n");
        dump_expr(expr->as.conditional.condition, indent + 1);
        dump_expr(expr->as.conditional.then_value, indent + 1);
        dump_expr(expr->as.conditional.else_value, indent + 1);
        break;
    case AST_EXPR_HELD:
        printf("Held\n");
        break;
    case AST_EXPR_MODIFIER_APPLY:
        printf("ModifierApply %s\n", expr->as.modifier_apply.modifier.name);
        dump_expr(expr->as.modifier_apply.value, indent + 1);
        break;
    case AST_EXPR_NEW:
        printf("New\n");
        dump_indent(indent + 1);
        printf("Prototype\n");
        dump_expr(expr->as.derive.proto, indent + 2);
        if (expr->as.derive.with) {
            dump_indent(indent + 1);
            printf("With\n");
            dump_expr(expr->as.derive.with, indent + 2);
        }
        break;
    case AST_EXPR_SPAWN:
        printf("Spawn %s\n", expr->as.call.name);
        for (size_t i = 0; i < expr->as.call.args.count; i++) {
            dump_expr(expr->as.call.args.items[i], indent + 1);
        }
        break;
    }
}

static void dump_stmt(AstStmt *stmt, int indent);

static void dump_server_items(AstServerItemList items, int indent) {
    for (size_t i = 0; i < items.count; i++) {
        AstServerItem *item = items.items[i];
        dump_indent(indent);
        switch (item->kind) {
        case AST_SERVER_DIRECTIVE:
            printf("Directive %s", item->word);
            for (size_t j = 0; j < item->strings.count; j++) {
                printf(" \"%s\"", item->strings.items[j]);
            }
            printf("\n");
            break;
        case AST_SERVER_HANDLER:
            printf("Handler %s \"%s\"", item->word, item->path);
            for (size_t j = 0; j < item->params.count; j++) {
                const AstTypeLock *lock = item->params.locks ? &item->params.locks[j] : NULL;
                if (lock && lock->name) {
                    printf(lock->arg ? " %s:%s(%s)" : " %s:%s", item->params.items[j],
                           lock->name, lock->arg);
                } else {
                    printf(" %s", item->params.items[j]);
                }
            }
            printf("\n");
            if (item->returns.name) {
                dump_indent(indent + 1);
                printf(item->returns.arg ? "Returns %s(%s)\n" : "Returns %s\n",
                       item->returns.name, item->returns.arg);
            }
            for (size_t j = 0; j < item->body.count; j++) {
                dump_stmt(item->body.items[j], indent + 1);
            }
            break;
        case AST_SERVER_SITE:
            printf("Site %s \"%s\"\n", item->word, item->name);
            dump_server_items(item->entries, indent + 1);
            break;
        case AST_SERVER_HOOK:
            printf("Hook %s\n", item->word);
            for (size_t j = 0; j < item->body.count; j++) {
                dump_stmt(item->body.items[j], indent + 1);
            }
            break;
        }
    }
}

static void dump_stmt(AstStmt *stmt, int indent);

static void dump_window_items(AstWindowItemList items, int indent) {
    for (size_t i = 0; i < items.count; i++) {
        AstWindowItem *item = items.items[i];
        dump_indent(indent);
        switch (item->kind) {
        case AST_WINDOW_LEAF:
            printf("Leaf %s%s%s\n", item->word, item->name ? " " : "",
                   item->name ? item->name : "");
            break;
        case AST_WINDOW_CONTAINER:
            printf("Container %s", item->word);
            if (item->label) {
                printf(" \"%s\"", item->label);
            }
            if (item->subject) {
                printf(" to %s %s", item->subject_direction, item->subject);
            }
            printf("\n");
            dump_window_items(item->entries, indent + 1);
            break;
        case AST_WINDOW_HANDLER:
            printf("Handler %s.%s\n", item->event_target, item->event_signal);
            for (size_t j = 0; j < item->body.count; j++) {
                dump_stmt(item->body.items[j], indent + 1);
            }
            break;
        }
    }
}

static void dump_stmt(AstStmt *stmt, int indent) {
    dump_indent(indent);
    switch (stmt->kind) {
    case AST_STMT_ASSIGN:
        if (stmt->as.assign.modifier.name) {
            if (stmt->as.assign.modifier.library) {
                printf("Assign modifier(%s.%s)\n",
                       stmt->as.assign.modifier.library,
                       stmt->as.assign.modifier.name);
            } else {
                printf("Assign modifier(%s)\n", stmt->as.assign.modifier.name);
            }
            dump_indent(indent + 1);
            printf("Target\n");
            dump_expr(stmt->as.assign.target, indent + 2);
            for (size_t i = 0; i < stmt->as.assign.modifier.args.count; i++) {
                dump_expr(stmt->as.assign.modifier.args.items[i], indent + 1);
            }
        } else if (stmt->as.assign.lock.name) {
            if (stmt->as.assign.lock.arg) {
                printf("Assign lock(%s(%s))\n", stmt->as.assign.lock.name,
                       stmt->as.assign.lock.arg);
            } else {
                printf("Assign lock(%s)\n", stmt->as.assign.lock.name);
            }
            dump_indent(indent + 1);
            printf("Target\n");
            dump_expr(stmt->as.assign.target, indent + 2);
        } else {
            printf("Assign\n");
            dump_indent(indent + 1);
            printf("Target\n");
            dump_expr(stmt->as.assign.target, indent + 2);
        }
        dump_expr(stmt->as.assign.value, indent + 1);
        break;
    case AST_STMT_PRINT:
        printf("%s\n", stmt->as.print.to_stderr ? "PrintToError" : "Print");
        dump_expr(stmt->as.print.expr, indent + 1);
        break;
    case AST_STMT_EXPR:
        printf("ExpressionStatement\n");
        dump_expr(stmt->as.expr_stmt, indent + 1);
        break;
    case AST_STMT_WITH_PRINCIPAL:
        printf("WithPrincipal\n");
        dump_indent(indent + 1);
        printf("Principal\n");
        dump_expr(stmt->as.with_principal.value, indent + 2);
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.with_principal.body.count; i++) {
            dump_stmt(stmt->as.with_principal.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_WITH_LOCK:
        printf("WithLock\n");
        dump_indent(indent + 1);
        printf("File\n");
        dump_expr(stmt->as.with_lock.file, indent + 2);
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.with_lock.body.count; i++) {
            dump_stmt(stmt->as.with_lock.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_WAIT:
        printf("WaitUntil\n");
        dump_indent(indent + 1);
        printf("Condition\n");
        dump_expr(stmt->as.wait.condition, indent + 2);
        if (stmt->as.wait.limit) {
            dump_indent(indent + 1);
            printf("Limit\n");
            dump_expr(stmt->as.wait.limit, indent + 2);
        }
        break;
    case AST_STMT_DO_LOOP:
        printf("DoLoop until\n");
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.do_loop.body.count; i++) {
            dump_stmt(stmt->as.do_loop.body.items[i], indent + 2);
        }
        dump_indent(indent + 1);
        printf("Condition\n");
        dump_expr(stmt->as.do_loop.condition, indent + 2);
        break;
    case AST_STMT_FOR_RANGE:
        printf("ForRange %s\n", stmt->as.for_range.name);
        dump_indent(indent + 1);
        printf("Start\n");
        dump_expr(stmt->as.for_range.start, indent + 2);
        dump_indent(indent + 1);
        printf("Limit\n");
        dump_expr(stmt->as.for_range.limit, indent + 2);
        if (stmt->as.for_range.step) {
            dump_indent(indent + 1);
            printf("Step\n");
            dump_expr(stmt->as.for_range.step, indent + 2);
        }
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.for_range.body.count; i++) {
            dump_stmt(stmt->as.for_range.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_FOR_EACH:
        printf("ForEach %s", stmt->as.for_each.name);
        if (stmt->as.for_each.lock.name) {
            if (stmt->as.for_each.lock.arg) {
                printf(" lock(%s(%s))", stmt->as.for_each.lock.name, stmt->as.for_each.lock.arg);
            } else {
                printf(" lock(%s)", stmt->as.for_each.lock.name);
            }
        }
        if (stmt->as.for_each.index_name) {
            printf(" index %s", stmt->as.for_each.index_name);
        }
        printf("\n");
        dump_indent(indent + 1);
        printf("Iterable\n");
        dump_expr(stmt->as.for_each.iterable, indent + 2);
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.for_each.body.count; i++) {
            dump_stmt(stmt->as.for_each.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_FUNCTION:
        if (stmt->as.function.object) {
            printf("Function %s.%s (attach)\n",
                   stmt->as.function.object, stmt->as.function.field);
        } else {
            printf("Function %s\n", stmt->as.function.name);
        }
        dump_indent(indent + 1);
        printf("Parameters");
        for (size_t i = 0; i < stmt->as.function.params.count; i++) {
            const AstTypeLock *lock = stmt->as.function.params.locks
                ? &stmt->as.function.params.locks[i] : NULL;
            if (lock && lock->name) {
                printf(lock->arg ? " %s:%s(%s)" : " %s:%s", stmt->as.function.params.items[i],
                       lock->name, lock->arg);
            } else {
                printf(" %s", stmt->as.function.params.items[i]);
            }
        }
        printf("\n");
        if (stmt->as.function.returns.name) {
            dump_indent(indent + 1);
            printf(stmt->as.function.returns.arg ? "Returns %s(%s)\n" : "Returns %s\n",
                   stmt->as.function.returns.name, stmt->as.function.returns.arg);
        }
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.function.body.count; i++) {
            dump_stmt(stmt->as.function.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_RETURN:
        printf("Return\n");
        if (stmt->as.return_expr) {
            dump_expr(stmt->as.return_expr, indent + 1);
        }
        break;
    case AST_STMT_LABEL:
        printf("Label %s\n", stmt->as.label);
        break;
    case AST_STMT_GOTO:
        printf("Goto %s\n", stmt->as.goto_label);
        break;
    case AST_STMT_GOSUB:
        printf("Gosub %s\n", stmt->as.gosub_label);
        break;
    case AST_STMT_UNWATCH:
        printf("Unwatch\n");
        dump_expr(stmt->as.unwatch_expr, indent + 1);
        break;
    case AST_STMT_WATCH:
        printf("Watch");
        if (stmt->as.watch.name) {
            printf(" \"%s\"", stmt->as.watch.name);
        }
        for (size_t i = 0; i < stmt->as.watch.names.count; i++) {
            printf(" %s", stmt->as.watch.names.items[i]);
        }
        printf("\n");
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.watch.body.count; i++) {
            dump_stmt(stmt->as.watch.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_WITHOUT_WATCHERS:
        printf("WithoutWatchers\n");
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.without_watchers.count; i++) {
            dump_stmt(stmt->as.without_watchers.items[i], indent + 2);
        }
        break;
    case AST_STMT_SERVER:
        printf("Server %s \"%s\"\n", stmt->as.server.word, stmt->as.server.name);
        dump_server_items(stmt->as.server.items, indent + 1);
        break;
    case AST_STMT_WINDOW:
        printf("Window \"%s\"", stmt->as.window.name);
        if (stmt->as.window.subject) {
            printf(" to %s %s", stmt->as.window.subject_direction,
                   stmt->as.window.subject);
        }
        printf("\n");
        dump_window_items(stmt->as.window.items, indent + 1);
        break;
    case AST_STMT_DATABASE:
        printf("Database \"%s\"\n", stmt->as.database.name);
        break;
    case AST_STMT_SHAPE:
        printf("Shape \"%s\"\n", stmt->as.shape.name);
        for (size_t i = 0; i < stmt->as.shape.fields.count; i++) {
            const AstShapeField *f = &stmt->as.shape.fields.items[i];
            dump_indent(indent + 1);
            printf("Field %s", f->name);
            if (f->lock.name) {
                if (f->lock.arg) {
                    printf(" lock(%s(%s))", f->lock.name, f->lock.arg);
                } else {
                    printf(" lock(%s)", f->lock.name);
                }
            }
            static const char *const policy_word[] = { "copy", "link", "reset", "exclude" };
            if (f->policy != AST_FIELD_POLICY_COPY && (int)f->policy < 4) {
                printf(" policy(%s)", policy_word[f->policy]);
            }
            printf("\n");
            if (f->value) {
                dump_expr(f->value, indent + 2);
            }
        }
        for (size_t i = 0; i < stmt->as.shape.method_count; i++) {
            dump_stmt(stmt->as.shape.methods[i], indent + 1);
        }
        break;
    case AST_STMT_SQL:
        printf("Sql \"%s\" on \"%s\"\n", stmt->as.sql.name, stmt->as.sql.database);
        break;
    case AST_STMT_ON_ERROR_GOTO:
        printf("OnErrorGoto %s\n", stmt->as.on_error_label);
        break;
    case AST_STMT_ON_ERROR_GOTO_NEXT:
        printf("OnErrorGotoNext\n");
        break;
    case AST_STMT_ON_WARNING:
        printf("OnWarning %d\n", stmt->as.warn_mode);
        break;
    case AST_STMT_WARNING:
        printf("Warning\n");
        dump_expr(stmt->as.error_message, indent + 1);
        break;
    case AST_STMT_ON_ERROR_STOP:
        printf("OnErrorStop\n");
        break;
    case AST_STMT_ERROR:
        printf("Error\n");
        dump_expr(stmt->as.error_message, indent + 1);
        break;
    case AST_STMT_MODIFIER:
        printf("%sModifier %s for %s\n",
               stmt->as.modifier.exported ? "Export " : "",
               stmt->as.modifier.name,
               stmt->as.modifier.context);
        dump_indent(indent + 1);
        printf("Parameters");
        for (size_t i = 0; i < stmt->as.modifier.params.count; i++) {
            printf(" %s", stmt->as.modifier.params.items[i]);
        }
        printf("\n");
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.modifier.body.count; i++) {
            dump_stmt(stmt->as.modifier.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_PROGRAM:
        printf("ProgramBlock %s\n", stmt->as.program.name);
        dump_indent(indent + 1);
        printf("Args");
        for (size_t i = 0; i < stmt->as.program.args.count; i++) {
            printf(" %s", stmt->as.program.args.items[i]);
        }
        printf("\n");
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.program.body.count; i++) {
            dump_stmt(stmt->as.program.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_LIBRARY:
        printf("Library %s\n", stmt->as.library.name);
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.library.body.count; i++) {
            dump_stmt(stmt->as.library.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_USE:
        if (stmt->as.use_stmt.path && stmt->as.use_stmt.alias) {
            printf("Use %s from \"%s\" as %s\n", stmt->as.use_stmt.name,
                   stmt->as.use_stmt.path, stmt->as.use_stmt.alias);
        } else if (stmt->as.use_stmt.alias) {
            printf("Use %s as %s\n", stmt->as.use_stmt.name, stmt->as.use_stmt.alias);
        } else if (stmt->as.use_stmt.path) {
            printf("Use %s from \"%s\"\n", stmt->as.use_stmt.name, stmt->as.use_stmt.path);
        } else {
            printf("Use %s\n", stmt->as.use_stmt.name);
        }
        break;
    case AST_STMT_IF:
        printf("If\n");
        dump_indent(indent + 1);
        printf("Condition\n");
        dump_expr(stmt->as.if_stmt.condition, indent + 2);
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.if_stmt.body.count; i++) {
            dump_stmt(stmt->as.if_stmt.body.items[i], indent + 2);
        }
        if (stmt->as.if_stmt.else_body.count > 0) {
            dump_indent(indent + 1);
            printf("Else\n");
            for (size_t i = 0; i < stmt->as.if_stmt.else_body.count; i++) {
                dump_stmt(stmt->as.if_stmt.else_body.items[i], indent + 2);
            }
        }
        break;
    case AST_STMT_WHILE:
        printf("While\n");
        dump_indent(indent + 1);
        printf("Condition\n");
        dump_expr(stmt->as.while_stmt.condition, indent + 2);
        dump_indent(indent + 1);
        printf("Body\n");
        for (size_t i = 0; i < stmt->as.while_stmt.body.count; i++) {
            dump_stmt(stmt->as.while_stmt.body.items[i], indent + 2);
        }
        break;
    case AST_STMT_CONSIDER:
        printf("Consider\n");
        dump_indent(indent + 1);
        printf("Subject\n");
        dump_expr(stmt->as.consider.subject, indent + 2);
        for (size_t i = 0; i < stmt->as.consider.branches.count; i++) {
            dump_indent(indent + 1);
            printf("Case\n");
            dump_expr(stmt->as.consider.branches.items[i].match, indent + 2);
            dump_indent(indent + 1);
            printf("Body\n");
            for (size_t j = 0; j < stmt->as.consider.branches.items[i].body.count; j++) {
                dump_stmt(stmt->as.consider.branches.items[i].body.items[j], indent + 2);
            }
        }
        if (stmt->as.consider.else_body.count > 0) {
            dump_indent(indent + 1);
            printf("Else\n");
            for (size_t i = 0; i < stmt->as.consider.else_body.count; i++) {
                dump_stmt(stmt->as.consider.else_body.items[i], indent + 2);
            }
        }
        break;
    case AST_STMT_BREAK:
        printf("Break%s%s\n",
               stmt->as.loop_target ? " " : "",
               stmt->as.loop_target ? stmt->as.loop_target : "");
        break;
    case AST_STMT_CONTINUE:
        printf("Continue%s%s\n",
               stmt->as.loop_target ? " " : "",
               stmt->as.loop_target ? stmt->as.loop_target : "");
        break;
    }
}

void ast_dump(AstStmtList program) {
    printf("Program\n");
    for (size_t i = 0; i < program.count; i++) {
        dump_stmt(program.items[i], 1);
    }
}

static void free_expr(AstExpr *expr) {
    if (!expr) {
        return;
    }

    switch (expr->kind) {
    case AST_EXPR_STRING:
        free(expr->as.string);
        break;
    case AST_EXPR_IDENT:
        free(expr->as.ident);
        break;
    case AST_EXPR_BINARY:
        free(expr->as.binary.op);
        /* THROUGH THE HELPER, because a modifier use is no longer two strings:
         * it is a chain, and a hand-rolled pair of `free`s leaks every stage
         * past the first. Measured by valgrind the moment stages shipped -- 8
         * blocks, 320 direct bytes -- and the shape is PLAT-OPTPARAM's lesson
         * again: three storage sites for one value, one of which used the
         * helper and two of which open-coded it, so a change to the shape was
         * applied once and missed twice. */
        ast_free_modifier_use(expr->as.binary.modifier);
        for (size_t i = 0; i < expr->as.binary.modifier.args.count; i++) {
            free_expr(expr->as.binary.modifier.args.items[i]);
        }
        free(expr->as.binary.modifier.args.items);
        free_expr(expr->as.binary.left);
        free_expr(expr->as.binary.right);
        break;
    case AST_EXPR_ARRAY:
        for (size_t i = 0; i < expr->as.array.count; i++) {
            free_expr(expr->as.array.items[i]);
        }
        free(expr->as.array.items);
        break;
    case AST_EXPR_RECORD:
        for (size_t i = 0; i < expr->as.record.count; i++) {
            free(expr->as.record.items[i].name);
            free_expr(expr->as.record.items[i].value);
            free_expr(expr->as.record.items[i].reset_expr);
        }
        free(expr->as.record.items);
        break;
    case AST_EXPR_DURATION:
        break;
    case AST_EXPR_INDEX:
        free_expr(expr->as.index.array);
        free_expr(expr->as.index.index);
        break;
    case AST_EXPR_COLUMN:
        free(expr->as.ident);
        break;
    case AST_EXPR_PROJECT:
        free_expr(expr->as.project.object);
        ast_free_name_list(expr->as.project.names);
        break;
    case AST_EXPR_FIELD:
        free_expr(expr->as.field.object);
        free(expr->as.field.field);
        break;
    case AST_EXPR_CALL:
        free(expr->as.call.library);
        free(expr->as.call.name);
        free_expr(expr->as.call.receiver);
        for (size_t i = 0; i < expr->as.call.args.count; i++) {
            free_expr(expr->as.call.args.items[i]);
        }
        free(expr->as.call.args.items);
        break;
    case AST_EXPR_UNARY:
        free(expr->as.unary.op);
        free_expr(expr->as.unary.expr);
        break;
    case AST_EXPR_CONDITIONAL:
        free_expr(expr->as.conditional.condition);
        free_expr(expr->as.conditional.then_value);
        free_expr(expr->as.conditional.else_value);
        break;
    case AST_EXPR_HELD:
        break;
    case AST_EXPR_MODIFIER_APPLY:
        ast_free_modifier_use(expr->as.modifier_apply.modifier);
        free_expr(expr->as.modifier_apply.value);
        break;
    case AST_EXPR_NEW:
        free_expr(expr->as.derive.proto);
        free_expr(expr->as.derive.with);
        break;
    case AST_EXPR_SPAWN:
        free(expr->as.call.name);
        for (size_t i = 0; i < expr->as.call.args.count; i++) {
            free_expr(expr->as.call.args.items[i]);
        }
        free(expr->as.call.args.items);
        break;
    case AST_EXPR_NUMBER:
    case AST_EXPR_BOOL:
    case AST_EXPR_NULL:
    case AST_EXPR_UNKNOWN:
        break;
    }

    free(expr);
}

static void free_stmt(AstStmt *stmt) {
    if (!stmt) {
        return;
    }

    switch (stmt->kind) {
    case AST_STMT_ASSIGN:
        free_expr(stmt->as.assign.target);
        ast_type_lock_free(stmt->as.assign.lock);
        ast_free_modifier_use(stmt->as.assign.modifier);
        for (size_t i = 0; i < stmt->as.assign.modifier.args.count; i++) {
            free_expr(stmt->as.assign.modifier.args.items[i]);
        }
        free(stmt->as.assign.modifier.args.items);
        free_expr(stmt->as.assign.value);
        break;
    case AST_STMT_PRINT:
        free_expr(stmt->as.print.expr);
        break;
    case AST_STMT_EXPR:
        free_expr(stmt->as.expr_stmt);
        break;
    case AST_STMT_WITH_LOCK:
        free_expr(stmt->as.with_lock.file);
        ast_free_program(stmt->as.with_lock.body);
        break;
    case AST_STMT_WITH_PRINCIPAL:
        free_expr(stmt->as.with_principal.value);
        ast_free_program(stmt->as.with_principal.body);
        break;
    case AST_STMT_DO_LOOP:
        ast_free_program(stmt->as.do_loop.body);
        free_expr(stmt->as.do_loop.condition);
        break;
    case AST_STMT_FOR_RANGE:
        free(stmt->as.for_range.name);
        free_expr(stmt->as.for_range.start);
        free_expr(stmt->as.for_range.limit);
        free_expr(stmt->as.for_range.step);
        ast_free_program(stmt->as.for_range.body);
        break;
    case AST_STMT_FOR_EACH:
        free(stmt->as.for_each.name);
        free(stmt->as.for_each.index_name);
        ast_type_lock_free(stmt->as.for_each.lock);
        free_expr(stmt->as.for_each.iterable);
        ast_free_program(stmt->as.for_each.body);
        break;
    case AST_STMT_FUNCTION:
        free(stmt->as.function.name);
        free(stmt->as.function.object);
        free(stmt->as.function.field);
        free(stmt->as.function.source_path);
        free(stmt->as.function.library);
        free(stmt->as.function.param_dead);
        ast_free_name_list(stmt->as.function.params);
        ast_type_lock_free(stmt->as.function.returns);
        ast_free_program(stmt->as.function.body);
        break;
    case AST_STMT_RETURN:
        free_expr(stmt->as.return_expr);
        break;
    case AST_STMT_LABEL:
        free(stmt->as.label);
        break;
    case AST_STMT_GOTO:
        free(stmt->as.goto_label);
        break;
    case AST_STMT_GOSUB:
        free(stmt->as.gosub_label);
        break;
    case AST_STMT_WATCH:
        free(stmt->as.watch.name);
        for (size_t i = 0; i < stmt->as.watch.names.count; i++) {
            free(stmt->as.watch.names.items[i]);
        }
        free(stmt->as.watch.names.items);
        free(stmt->as.watch.names.defaults);
        ast_free_program(stmt->as.watch.body);
        break;
    case AST_STMT_UNWATCH:
        ast_free_expr(stmt->as.unwatch_expr);
        break;
    case AST_STMT_WAIT:
        ast_free_expr(stmt->as.wait.condition);
        if (stmt->as.wait.limit) {
            ast_free_expr(stmt->as.wait.limit);
        }
        break;
    case AST_STMT_WITHOUT_WATCHERS:
        ast_free_program(stmt->as.without_watchers);
        break;
    case AST_STMT_ON_ERROR_GOTO:
        free(stmt->as.on_error_label);
        break;
    case AST_STMT_ON_ERROR_GOTO_NEXT:
    case AST_STMT_ON_ERROR_STOP:
    case AST_STMT_ON_WARNING:
        break;
    case AST_STMT_WARNING:
    case AST_STMT_ERROR:
        free_expr(stmt->as.error_message);
        break;
    case AST_STMT_MODIFIER:
        free(stmt->as.modifier.name);
        ast_free_name_list(stmt->as.modifier.params);
        free(stmt->as.modifier.context);
        ast_free_program(stmt->as.modifier.body);
        break;
    case AST_STMT_PROGRAM:
        free(stmt->as.program.name);
        for (size_t i = 0; i < stmt->as.program.args.count; i++) {
            free(stmt->as.program.args.items[i]);
        }
        free(stmt->as.program.args.items);
        free(stmt->as.program.args.defaults);
        ast_free_program(stmt->as.program.body);
        break;
    case AST_STMT_LIBRARY:
        free(stmt->as.library.name);
        ast_free_program(stmt->as.library.body);
        break;
    case AST_STMT_USE:
        free(stmt->as.use_stmt.name);
        free(stmt->as.use_stmt.path);
        free(stmt->as.use_stmt.alias);
        break;
    case AST_STMT_IF:
        free_expr(stmt->as.if_stmt.condition);
        ast_free_program(stmt->as.if_stmt.body);
        ast_free_program(stmt->as.if_stmt.else_body);
        break;
    case AST_STMT_WHILE:
        free_expr(stmt->as.while_stmt.condition);
        ast_free_program(stmt->as.while_stmt.body);
        break;
    case AST_STMT_CONSIDER:
        free_expr(stmt->as.consider.subject);
        for (size_t i = 0; i < stmt->as.consider.branches.count; i++) {
            free_expr(stmt->as.consider.branches.items[i].match);
            ast_free_program(stmt->as.consider.branches.items[i].body);
        }
        free(stmt->as.consider.branches.items);
        ast_free_program(stmt->as.consider.else_body);
        break;
    case AST_STMT_BREAK:
    case AST_STMT_CONTINUE:
        free(stmt->as.loop_target);
        break;
    case AST_STMT_SERVER:
        free(stmt->as.server.word);
        free(stmt->as.server.name);
        free(stmt->as.server.close_word);
        ast_free_record_field_list(stmt->as.server.options);
        ast_free_server_item_list(stmt->as.server.items);
        break;
    /* EVERY FIELD, AND THE LESSON IS WHY THIS IS WRITTEN OUT RATHER THAN
     * SKIMMED: PLAT-OPTPARAM's per-parameter-list array had to be freed in SIX
     * places and missing three turned 22 SUITES RED on their own valgrind
     * tiers -- a few bytes per parse, invisible to every functional test. */
    case AST_STMT_WINDOW:
        free(stmt->as.window.name);
        free(stmt->as.window.close_word);
        free(stmt->as.window.subject_verb);
        free(stmt->as.window.subject_direction);
        free(stmt->as.window.subject);
        ast_free_record_field_list(stmt->as.window.options);
        ast_free_window_item_list(stmt->as.window.items);
        break;
    case AST_STMT_DATABASE:
        free(stmt->as.database.name);
        ast_free_record_field_list(stmt->as.database.options);
        break;
    case AST_STMT_SHAPE: {
        free(stmt->as.shape.name);
        AstShapeBody body = { stmt->as.shape.fields, stmt->as.shape.methods,
                              stmt->as.shape.method_count };
        ast_free_shape_body(body);
        break;
    }
    case AST_STMT_SQL:
        free(stmt->as.sql.name);
        free(stmt->as.sql.database);
        free(stmt->as.sql.text);
        break;
    }

    /* gone from the registry too: its address may be made again */
    if (stmt->aot_seg && stmt->aot_seg <= ast_segment_total &&
        stmt->aot_ord < ast_segments[stmt->aot_seg - 1].count &&
        ast_segments[stmt->aot_seg - 1].nodes[stmt->aot_ord].at == stmt) {
        ast_segments[stmt->aot_seg - 1].nodes[stmt->aot_ord].at = NULL;
        free(ast_sorted);
        ast_sorted = NULL;
    }
    free(stmt);
}

void ast_free_window_item_list(AstWindowItemList list) {
    for (size_t i = 0; i < list.count; i++) {
        AstWindowItem *item = list.items[i];
        free(item->word);
        free(item->name);
        free(item->label);
        free(item->subject_verb);
        free(item->subject_direction);
        free(item->subject);
        free(item->close_word);
        free(item->event_target);
        free(item->event_signal);
        free(item->fn_name);
        if (item->fn_stmt) {
            /* The registration shell: its name is its own copy, the body is
             * THIS item's and is freed below. PLAT-OPTPARAM's lesson is why
             * this is here at all -- one unfreed parser field turned 22 suites
             * red on their own valgrind tiers. */
            free(item->fn_stmt->as.function.name);
            free(item->fn_stmt->as.function.source_path);
            free(item->fn_stmt->as.function.library);
            free(item->fn_stmt->as.function.param_dead);
            /* the interned parameter names' array is the shell's own: its
               params are a copy of the item's, filled in by a call */
            free(item->fn_stmt->as.function.params.keys);
            free(item->fn_stmt);
        }
        ast_free_record_field_list(item->options);
        ast_free_window_item_list(item->entries);
        ast_free_program(item->body);
        free(item);
    }
    free(list.items);
}

void ast_free_server_item_list(AstServerItemList list) {
    for (size_t i = 0; i < list.count; i++) {
        AstServerItem *item = list.items[i];
        free(item->word);
        free(item->path);
        free(item->name);
        free(item->close_word);
        free(item->fn_name);
        if (item->fn_stmt) {
            /* the registration shell: its name (and stamped source path) are
             * its own copies; params/body are THIS item's and are freed below.
             * The AST outlives every call, so the registry's pointer is dead
             * weight by the time this runs. */
            free(item->fn_stmt->as.function.name);
            free(item->fn_stmt->as.function.source_path);
            free(item->fn_stmt->as.function.library);
            free(item->fn_stmt->as.function.param_dead);
            /* the interned parameter names' array is the shell's own: its
               params are a copy of the item's, filled in by a call */
            free(item->fn_stmt->as.function.params.keys);
            free(item->fn_stmt);
        }
        ast_free_name_list(item->strings);
        ast_free_record_field_list(item->options);
        ast_free_name_list(item->params);
        ast_type_lock_free(item->returns);
        ast_free_program(item->body);
        ast_free_server_item_list(item->entries);
        free(item);
    }
    free(list.items);
}

void ast_free_program(AstStmtList program) {
    for (size_t i = 0; i < program.count; i++) {
        free_stmt(program.items[i]);
    }
    free(program.items);
}

/* Public single-node frees + aggregate frees, used by the parser's %destructor
 * rules to release semantic values discarded during error recovery (they mirror
 * the internal free_expr/free_stmt/ast_free_program above). All accept the empty/
 * NULL case. */
void ast_free_expr(AstExpr *expr) {
    free_expr(expr);
}

void ast_free_stmt(AstStmt *stmt) {
    free_stmt(stmt);
}

void ast_free_expr_list(AstExprList list) {
    for (size_t i = 0; i < list.count; i++) {
        free_expr(list.items[i]);
    }
    free(list.items);
}

void ast_free_name_list(AstNameList list) {
    for (size_t i = 0; i < list.count; i++) {
        free(list.items[i]);
        if (list.defaults && list.defaults[i]) {
            free_expr(list.defaults[i]);
        }
    }
    if (list.locks) {
        for (size_t i = 0; i < list.count; i++) {
            ast_type_lock_free(list.locks[i]);
        }
    }
    free(list.items);
    free(list.defaults);
    free(list.locks);
    free(list.keys);   /* the interned names themselves are not the list's */
}

void ast_free_record_field_list(AstRecordFieldList list) {
    for (size_t i = 0; i < list.count; i++) {
        free(list.items[i].name);
        free_expr(list.items[i].value);
        free_expr(list.items[i].reset_expr);
    }
    free(list.items);
}

void ast_free_consider_branch_list(AstConsiderBranchList list) {
    for (size_t i = 0; i < list.count; i++) {
        free_expr(list.items[i].match);
        ast_free_program(list.items[i].body);
    }
    free(list.items);
}

void ast_free_modifier_use(AstModifierUse modifier) {
    free(modifier.library);
    free(modifier.name);
    ast_free_expr_list(modifier.args);
    /* The chain is heap-allocated per stage past the first; the first is held
     * by value in the node that owns the clause. */
    AstModifierUse *stage = modifier.next;
    while (stage) {
        AstModifierUse *next = stage->next;
        free(stage->library);
        free(stage->name);
        ast_free_expr_list(stage->args);
        free(stage);
        stage = next;
    }
}

void ast_free_modifier_signature(AstModifierSignature sig) {
    free(sig.name);
    ast_free_name_list(sig.params);
}

/* See ast.h. The remedy clause is the half that earns this function: `sub`,
 * `def`, `procedure` and friends are what somebody arriving from another
 * language types for "define a subroutine", and every one of them lands here
 * because the server block's head is a generic `IDENT IDENT ( ... )` with zero
 * reserved words. Naming `function` is the difference between a refusal and an
 * answer. `sub` is NOT reserved and must not be -- it is a variable in
 * `forensics`, `ari` and `mdna`. */
void gb_format_unknown_block(char *out, size_t size, const char *word) {
    static const char *means_function[] = { "sub", "def", "procedure",
                                            "method", "func", NULL };
    const char *remedy = "";
    for (size_t i = 0; word && means_function[i]; i++) {
        if (strcmp(word, means_function[i]) == 0) {
            remedy = " -- gBASIC has no such statement; a subroutine is a `function`";
            break;
        }
    }
    snprintf(out, size, "unknown declarative block '%s' (only 'server' exists)%s",
             word ? word : "?", remedy);
}

void ast_free_shape_field(AstShapeField field) {
    free(field.name);
    ast_type_lock_free(field.lock);
    free_expr(field.value);
    free_expr(field.reset_expr);
}

void ast_free_shape_body(AstShapeBody body) {
    for (size_t i = 0; i < body.fields.count; i++) {
        ast_free_shape_field(body.fields.items[i]);
    }
    free(body.fields.items);
    for (size_t i = 0; i < body.method_count; i++) {
        free_stmt(body.methods[i]);
    }
    free(body.methods);
}
