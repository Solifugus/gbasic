/* --- Columns: making one, reading one, its arithmetic ------------------------
 * (docs/columnar_analytics_design.md §8, increment 1)
 *
 * #included by src/eval.c, as the other modules are, for its static helpers.
 * The struct and its release are eval.c's, beside the vector's, because
 * value_copy and value_free need them first. A column is built once, by a
 * builder that takes values one at a time and refuses the first that is not
 * the column's type, and never changed after: every holder shares it.
 * Every refusal is code 1003 from source "column" and names what it got. */

static GbColumn *column_new(GbColumnType type) {
    GbColumn *c = calloc(1, sizeof *c);
    if (!c) {
        abort();
    }
    c->ref_count = 1;
    c->type = type;
    return c;
}

static void column_grow(GbColumn *c) {
    if (c->count < c->cap) {
        return;
    }
    size_t cap = c->cap ? c->cap * 2 : 16;
    int64_t *v = realloc(c->v, cap * sizeof *v);
    if (!v) {
        abort();
    }
    c->v = v;
    if (c->type == GB_COL_NUMBER) {
        unsigned char *t = realloc(c->tag, cap);
        if (!t) {
            abort();
        }
        c->tag = t;
    }
    c->cap = cap;
}

static uint64_t column_hash(const char *s, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    }
    return h;
}

/* the index of text s in the column's table, added when new */
static int64_t column_intern(GbColumn *c, const char *s, size_t n) {
    if (c->ntext * 2 >= c->nslot) {
        size_t nslot = c->nslot ? c->nslot * 2 : 64;
        size_t *slot = calloc(nslot, sizeof *slot);
        if (!slot) {
            abort();
        }
        for (size_t i = 0; i < c->ntext; i++) {
            size_t k = (size_t)(column_hash(c->text[i], c->text_len[i]) & (nslot - 1));
            while (slot[k]) {
                k = (k + 1) & (nslot - 1);
            }
            slot[k] = i + 1;
        }
        free(c->slot);
        c->slot = slot;
        c->nslot = nslot;
    }
    size_t k = (size_t)(column_hash(s, n) & (c->nslot - 1));
    while (c->slot[k]) {
        size_t i = c->slot[k] - 1;
        if (c->text_len[i] == n && memcmp(c->text[i], s, n) == 0) {
            return (int64_t)i;
        }
        k = (k + 1) & (c->nslot - 1);
    }
    if (c->ntext == c->text_cap) {
        size_t cap = c->text_cap ? c->text_cap * 2 : 16;
        char **t = realloc(c->text, cap * sizeof *t);
        size_t *l = realloc(c->text_len, cap * sizeof *l);
        if (!t || !l) {
            abort();
        }
        c->text = t;
        c->text_len = l;
        c->text_cap = cap;
    }
    char *copy = malloc(n + 1);
    if (!copy) {
        abort();
    }
    memcpy(copy, s, n);
    copy[n] = '\0';
    c->text[c->ntext] = copy;
    c->text_len[c->ntext] = n;
    c->slot[k] = c->ntext + 1;
    return (int64_t)c->ntext++;
}

/* --- Building -------------------------------------------------------------- */

typedef struct {
    GbColumn *c;          /* NULL until the first element that is not an absence */
    size_t absences;      /* absences before the type was known */
    unsigned char *pending;  /* their kinds: 0 unknown, 1 nothing */
    const char *verb;
} ColumnBuilder;

static void column_builder_init(ColumnBuilder *b, const char *verb) {
    memset(b, 0, sizeof *b);
    b->verb = verb;
}

static void column_put_absent(GbColumn *c, int nothing) {
    column_grow(c);
    if (c->type == GB_COL_NUMBER) {
        c->v[c->count] = 0;
        c->tag[c->count] = nothing ? GB_CN_NOTHING : GB_CN_UNKNOWN;
    } else {
        c->v[c->count] = nothing ? GB_COL_NOTHING : GB_COL_UNKNOWN;
    }
    c->count++;
}

static const char *column_type_word(GbColumnType t) {
    return t == GB_COL_NUMBER ? "numbers" : t == GB_COL_TEXT ? "text" : "true and false";
}

/* One more element. Takes ownership of `e`. Answers 0 having raised. */
static int column_builder_put(ColumnBuilder *b, Value e, size_t index) {
    char phrase[48];
    if (e.kind == VALUE_UNKNOWN || e.kind == VALUE_NULL) {
        int nothing = e.kind == VALUE_NULL;
        if (b->c) {
            column_put_absent(b->c, nothing);
        } else {
            unsigned char *p = realloc(b->pending, b->absences + 1);
            if (!p) {
                abort();
            }
            b->pending = p;
            b->pending[b->absences++] = (unsigned char)nothing;
        }
        return 1;
    }
    GbColumnType want;
    if (e.kind == VALUE_NUMBER) {
        want = GB_COL_NUMBER;
    } else if (e.kind == VALUE_STRING) {
        want = GB_COL_TEXT;
    } else if (e.kind == VALUE_BOOL) {
        want = GB_COL_BOOL;
    } else {
        raise_fmt(1003, "column", "%s: the element at index %zu is %s; a column holds numbers, "
                  "text, or true and false", b->verb, index, kind_phrase(e.kind, phrase, sizeof phrase));
        value_free(e);
        return 0;
    }
    if (!b->c) {
        b->c = column_new(want);
        for (size_t i = 0; i < b->absences; i++) {
            column_put_absent(b->c, b->pending[i]);
        }
        free(b->pending);
        b->pending = NULL;
    } else if (b->c->type != want) {
        raise_fmt(1003, "column", "%s: the element at index %zu is %s, and this column holds %s; "
                  "a column holds one type", b->verb, index, kind_phrase(e.kind, phrase, sizeof phrase),
                  column_type_word(b->c->type));
        value_free(e);
        return 0;
    }
    GbColumn *c = b->c;
    column_grow(c);
    if (want == GB_COL_NUMBER) {
        if (e.as.num.is_exact) {
            c->v[c->count] = e.as.num.exact;
            c->tag[c->count] = GB_CN_INT;
        } else if (e.as.num.scale > 0 && e.as.num.scale < GB_CN_NOTHING) {
            c->v[c->count] = e.as.num.exact;
            c->tag[c->count] = (unsigned char)e.as.num.scale;
        } else {
            memcpy(&c->v[c->count], &e.as.num.value, sizeof(double));
            c->tag[c->count] = GB_CN_DOUBLE;
        }
    } else if (want == GB_COL_TEXT) {
        c->v[c->count] = column_intern(c, e.as.string, string_length(e.as.string));
    } else {
        c->v[c->count] = e.as.boolean ? 1 : 0;
    }
    c->count++;
    value_free(e);
    return 1;
}

/* A number's parts put straight into a number column, normalised as
 * value_number_decimal normalises a decimal (the smallest scale of at least
 * 1; a whole one brought to scale 1, or the double when that does not fit),
 * so the element reads back as the operator's own answer would. */
static void column_put_parts(ColumnBuilder *b, unsigned char tag, int64_t bits) {
    if (!b->c) {
        b->c = column_new(GB_COL_NUMBER);
        for (size_t i = 0; i < b->absences; i++) {
            column_put_absent(b->c, b->pending[i]);
        }
        free(b->pending);
        b->pending = NULL;
    }
    GbColumn *c = b->c;
    if (tag != GB_CN_INT && tag != GB_CN_DOUBLE) {
        long long m = bits;
        int sc = tag;
        while (sc > 1 && m % 10 == 0) {
            m /= 10;
            sc--;
        }
        tag = (unsigned char)sc;
        bits = m;
    }
    column_grow(c);
    c->v[c->count] = bits;
    c->tag[c->count] = tag;
    c->count++;
}

/* The column built. A builder given only absences, or nothing, makes a column
 * of numbers: the type with the most uses and nothing to contradict it. */
static GbColumn *column_builder_finish(ColumnBuilder *b) {
    if (!b->c) {
        b->c = column_new(GB_COL_NUMBER);
        for (size_t i = 0; i < b->absences; i++) {
            column_put_absent(b->c, b->pending[i]);
        }
    }
    free(b->pending);
    b->pending = NULL;
    free(b->c->slot);   /* the hash is for building only */
    b->c->slot = NULL;
    b->c->nslot = 0;
    GbColumn *c = b->c;
    b->c = NULL;
    return c;
}

static void column_builder_abandon(ColumnBuilder *b) {
    column_release(b->c);
    b->c = NULL;
    free(b->pending);
    b->pending = NULL;
}

/* --- Reading ----------------------------------------------------------------- */

/* element i, exactly the value it was made from */
static Value column_get(const GbColumn *c, size_t i) {
    if (c->type == GB_COL_NUMBER) {
        unsigned char t = c->tag[i];
        if (t == GB_CN_INT) {
            return value_number_exact(c->v[i]);
        }
        if (t == GB_CN_DOUBLE) {
            double d;
            memcpy(&d, &c->v[i], sizeof d);
            return value_number(d);
        }
        if (t == GB_CN_UNKNOWN) {
            return value_unknown();
        }
        if (t == GB_CN_NOTHING) {
            return value_null();
        }
        return value_number_decimal(c->v[i], t);
    }
    if (c->v[i] == GB_COL_UNKNOWN) {
        return value_unknown();
    }
    if (c->v[i] == GB_COL_NOTHING) {
        return value_null();
    }
    if (c->type == GB_COL_TEXT) {
        return value_string_n(c->text[c->v[i]], c->text_len[c->v[i]]);
    }
    return value_bool(c->v[i] != 0);
}

static Value column_to_array(const GbColumn *c) {
    Value *items = malloc((c->count ? c->count : 1) * sizeof *items);
    if (!items) {
        abort();
    }
    for (size_t i = 0; i < c->count; i++) {
        items[i] = column_get(c, i);
    }
    return value_array(items, c->count);
}

/* `column(values)`: an array packed, or a column shared. Takes ownership. */
static Value column_from_value(Value value, const char *verb) {
    char phrase[48];
    if (value.kind == VALUE_COLUMN) {
        return value;
    }
    if (value.kind != VALUE_ARRAY) {
        raise_fmt(1003, "column", "%s expects an array, and this is %s", verb,
                  kind_phrase(value.kind, phrase, sizeof phrase));
        value_free(value);
        return value_null();
    }
    ColumnBuilder b;
    column_builder_init(&b, verb);
    const ArrayStorage *st = value.as.array.store;
    size_t n = st ? st->count : 0;
    for (size_t i = 0; i < n; i++) {
        if (!column_builder_put(&b, value_copy(st->items[i]), i)) {
            column_builder_abandon(&b);
            value_free(value);
            return value_null();
        }
    }
    value_free(value);
    return value_column(column_builder_finish(&b));
}

/* elementwise by the column's own reading: the same answer as two arrays */
static int column_storage_equal(const GbColumn *a, const GbColumn *b) {
    if (a == b) {
        return 1;
    }
    if (a->count != b->count || a->type != b->type) {
        return 0;
    }
    for (size_t i = 0; i < a->count; i++) {
        Value x = column_get(a, i), y = column_get(b, i);
        int same = value_storage_equal(&x, &y);
        value_free(x);
        value_free(y);
        if (!same) {
            return 0;
        }
    }
    return 1;
}

/* --- Arithmetic: elementwise, each element by the operator itself ------------
 *
 * `qty * price` over two columns of one length, or a column and one value,
 * is the column of what the operator answers for each pair: binary_apply is
 * called with the same expression, so exactness, unknown propagating and
 * every refusal are the operator's own, never a copy that could drift. */
static Value binary_apply(AstExpr *expr, Value left, Value right, int previous_line, int previous_column);

/* a number as the column holds one: 1, or 0 for anything else */
static int column_number_parts(Value v, unsigned char *tag, int64_t *bits) {
    if (v.kind != VALUE_NUMBER) {
        return 0;
    }
    if (v.as.num.is_exact) {
        *tag = GB_CN_INT;
        *bits = v.as.num.exact;
    } else if (v.as.num.scale > 0 && v.as.num.scale < GB_CN_NOTHING) {
        *tag = (unsigned char)v.as.num.scale;
        *bits = v.as.num.exact;
    } else {
        *tag = GB_CN_DOUBLE;
        memcpy(bits, &v.as.num.value, sizeof(double));
    }
    return 1;
}

static double column_number_double(unsigned char tag, int64_t bits) {
    if (tag == GB_CN_INT) {
        return (double)bits;
    }
    if (tag == GB_CN_DOUBLE) {
        double d;
        memcpy(&d, &bits, sizeof d);
        return d;
    }
    return gb_decimal_to_double(bits, tag);
}

/* One element pair done here, as the operator does it, when the answer is
 * one it gives with no warning and no refusal: 1 with *out, or 0 when the
 * operator itself must answer (an absence, an overflow it warns of, a
 * division by zero, a result that is not finite). The decimals are
 * decimal_arith, the operator's own. */
static int column_pair_fast(int opc, unsigned char ta, int64_t va, unsigned char tb, int64_t vb,
                            unsigned char *rt, int64_t *rv) {
    if (ta >= GB_CN_NOTHING && ta != GB_CN_DOUBLE) {
        return 0;
    }
    if (tb >= GB_CN_NOTHING && tb != GB_CN_DOUBLE) {
        return 0;
    }
    int exact_a = ta != GB_CN_DOUBLE, exact_b = tb != GB_CN_DOUBLE;
    if (opc != OP_DIV && exact_a && exact_b) {
        if (ta == GB_CN_INT && tb == GB_CN_INT) {
            long long r = 0;
            int over = opc == OP_ADD ? __builtin_add_overflow((long long)va, (long long)vb, &r)
                     : opc == OP_SUB ? __builtin_sub_overflow((long long)va, (long long)vb, &r)
                                     : __builtin_mul_overflow((long long)va, (long long)vb, &r);
            if (over) {
                return 0;
            }
            *rt = GB_CN_INT;
            *rv = r;
            return 1;
        }
        char op = opc == OP_ADD ? '+' : opc == OP_SUB ? '-' : '*';
        long long m = 0;
        int sc = 0;
        if (!decimal_arith_parts(op, va, ta == GB_CN_INT ? 0 : ta, vb, tb == GB_CN_INT ? 0 : tb, &m, &sc) ||
            sc < 1 || sc >= GB_CN_NOTHING) {
            return 0;
        }
        *rt = (unsigned char)sc;
        *rv = m;
        return 1;
    }
    double x = column_number_double(ta, va), y = column_number_double(tb, vb);
    if (opc == OP_DIV && y == 0.0) {
        return 0;
    }
    double r = opc == OP_ADD ? x + y : opc == OP_SUB ? x - y : opc == OP_MUL ? x * y : x / y;
    if (!isfinite(r)) {
        return 0;
    }
    *rt = GB_CN_DOUBLE;
    memcpy(rv, &r, sizeof r);
    return 1;
}

static Value column_binary(AstExpr *expr, int opc, Value left, Value right, int previous_line,
                           int previous_column) {
    char lp[48], rp[48];
    if (opc != OP_ADD && opc != OP_SUB && opc != OP_MUL && opc != OP_DIV) {
        raise_fmt(1003, "column", "a column takes + - * / elementwise, and %s is not one of them; "
                  "for other work, array(c)", expr->as.binary.op);
        value_free(left);
        value_free(right);
        return value_null();
    }
    int lc = left.kind == VALUE_COLUMN, rc = right.kind == VALUE_COLUMN;
    const GbColumn *a = lc ? left.as.column : NULL, *b = rc ? right.as.column : NULL;
    if (lc && rc && a->count != b->count) {
        raise_fmt(1003, "column", "%s between columns of %zu and %zu elements; elementwise needs one "
                  "length", expr->as.binary.op, a->count, b->count);
        value_free(left);
        value_free(right);
        return value_null();
    }
    Value scalar = lc ? right : left;
    if (!(lc && rc) && (scalar.kind == VALUE_ARRAY || scalar.kind == VALUE_RECORD)) {
        raise_fmt(1003, "column", "%s between a column and %s; elementwise takes a column or one "
                  "value on each side", expr->as.binary.op,
                  kind_phrase(lc ? right.kind : left.kind, lc ? rp : lp, 48));
        value_free(left);
        value_free(right);
        return value_null();
    }
    size_t n = lc ? a->count : b->count;
    ColumnBuilder out;
    column_builder_init(&out, expr->as.binary.op);
    /* numbers on both sides: the packed parts, each side's scalar read once */
    int numeric = (!lc || a->type == GB_COL_NUMBER) && (!rc || b->type == GB_COL_NUMBER);
    unsigned char st = 0;
    int64_t sv = 0;
    if (numeric && !(lc && rc)) {
        numeric = column_number_parts(scalar, &st, &sv);
    }
    for (size_t i = 0; i < n; i++) {
        if (numeric) {
            unsigned char rt;
            int64_t rv;
            if (column_pair_fast(opc, lc ? a->tag[i] : st, lc ? a->v[i] : sv,
                                 rc ? b->tag[i] : st, rc ? b->v[i] : sv, &rt, &rv)) {
                column_put_parts(&out, rt, rv);
                continue;
            }
        }
        Value x = lc ? column_get(a, i) : value_copy(left);
        Value y = rc ? column_get(b, i) : value_copy(right);
        Value r = binary_apply(expr, x, y, previous_line, previous_column);
        if (error_action_pending()) {
            value_free(r);
            column_builder_abandon(&out);
            value_free(left);
            value_free(right);
            return value_null();
        }
        if (!column_builder_put(&out, r, i)) {
            column_builder_abandon(&out);
            value_free(left);
            value_free(right);
            return value_null();
        }
    }
    value_free(left);
    value_free(right);
    return value_column(column_builder_finish(&out));
}

/* --- The aggregates, without the array: fast where every element agrees ----
 *
 * sum over exact integers or decimals of one scale is the integer sum, as the
 * fold of `+` gives; over doubles, the doubles added left to right, as `+`
 * adds them. Anything else, mixed tags or an absence, answers -1 and the
 * caller reads the column as the array it is, so the general path decides. */
static int column_sum_fast(const GbColumn *c, Value *out) {
    if (c->type != GB_COL_NUMBER || c->count == 0) {
        return -1;
    }
    int any_double = 0, any_exact = 0, scale = 0;
    for (size_t i = 0; i < c->count; i++) {
        unsigned char t = c->tag[i];
        if (t == GB_CN_UNKNOWN || t == GB_CN_NOTHING) {
            return -1;
        }
        if (t == GB_CN_DOUBLE) {
            any_double = 1;
        } else {
            any_exact = 1;
            if (t != GB_CN_INT && t > scale) {
                scale = t;
            }
        }
    }
    if (any_double) {
        if (any_exact) {
            return -1;   /* exact beside double: the fold decides when each turns */
        }
        double s = 0.0;
        for (size_t i = 0; i < c->count; i++) {
            double d;
            memcpy(&d, &c->v[i], sizeof d);
            s += d;
        }
        *out = value_number(s);
        return 1;
    }
    /* every element exact: the mantissas at the widest scale, which is the
       fold of `+` (each step exact at the wider of its two scales) */
    long long total = 0;
    for (size_t i = 0; i < c->count; i++) {
        unsigned char t = c->tag[i];
        long long m = c->v[i];
        int have = t == GB_CN_INT ? 0 : t;
        if (!decimal_rescale(m, scale - have, &m) || __builtin_add_overflow(total, m, &total)) {
            return -1;   /* the general path degrades and warns, as `+` does */
        }
    }
    *out = scale == 0 ? value_number_exact(total) : value_number_decimal(total, scale);
    return 1;
}
