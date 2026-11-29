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

/* numbers, money and datetimes keep a tag per element; text and booleans an
   index or 0/1 with the absences negative */
static int column_tagged(const GbColumn *c) {
    return c->type != GB_COL_TEXT && c->type != GB_COL_BOOL;
}

/* an empty column of c's type, with its currency and its texts at the same
   indices (taking rows from c) */
static GbColumn *column_new_like(const GbColumn *c) {
    GbColumn *k = column_new(c->type);
    k->currency = c->currency;
    k->exponent = c->exponent;
    if (c->type == GB_COL_TEXT && c->ntext) {
        k->text = malloc(c->ntext * sizeof *k->text);
        k->text_len = malloc(c->ntext * sizeof *k->text_len);
        if (!k->text || !k->text_len) {
            abort();
        }
        for (size_t t = 0; t < c->ntext; t++) {
            k->text[t] = malloc(c->text_len[t] + 1);
            if (!k->text[t]) {
                abort();
            }
            memcpy(k->text[t], c->text[t], c->text_len[t] + 1);
            k->text_len[t] = c->text_len[t];
        }
        k->ntext = k->text_cap = c->ntext;
    }
    return k;
}

/* A date or time as one integer, its fields from the year down in bit fields
 * (month 4 bits, day 5, hour 5, minute 6, second 6), so the integers order as
 * the fields do; its precision and whether it is a time of day alone are the
 * tag. 0 when a field is outside what the packing holds: such a value is not
 * put in a column (it stays an array), so every element reads back exactly. */
#define GB_DT_YEAR_UNIT (INT64_C(1) << 26)
static int column_datetime_pack(const DateTime *d, int64_t *v, unsigned char *tag) {
    if (d->month < 0 || d->month > 15 || d->day < 0 || d->day > 31 || d->hour < 0 || d->hour > 31 ||
        d->minute < 0 || d->minute > 63 || d->second < 0 || d->second > 63 ||
        d->precision < PREC_YEAR || d->precision > PREC_SECOND || (d->time_only != 0 && d->time_only != 1)) {
        return 0;
    }
    *v = (int64_t)d->year * GB_DT_YEAR_UNIT + ((int64_t)d->month << 22) + ((int64_t)d->day << 17) +
         ((int64_t)d->hour << 12) + ((int64_t)d->minute << 6) + d->second;
    *tag = (unsigned char)(d->precision + (d->time_only ? 8 : 0));
    return 1;
}

static DateTime column_datetime_unpack(int64_t v, unsigned char tag) {
    DateTime d;
    memset(&d, 0, sizeof d);
    int64_t rest = v & (GB_DT_YEAR_UNIT - 1);
    d.year = (int)((v - rest) / GB_DT_YEAR_UNIT);
    d.month = (int)(rest >> 22);
    d.day = (int)((rest >> 17) & 31);
    d.hour = (int)((rest >> 12) & 31);
    d.minute = (int)((rest >> 6) & 63);
    d.second = (int)(rest & 63);
    d.time_only = tag >= 8;
    d.precision = (DateTimePrecision)(tag & 7);
    return d;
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
    if (column_tagged(c)) {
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
    if (column_tagged(c)) {
        c->v[c->count] = 0;
        c->tag[c->count] = nothing ? GB_CN_NOTHING : GB_CN_UNKNOWN;
    } else {
        c->v[c->count] = nothing ? GB_COL_NOTHING : GB_COL_UNKNOWN;
    }
    c->count++;
}

static const char *column_type_word(const GbColumn *c, char *buf, size_t n) {
    if (c->type == GB_COL_MONEY) {
        snprintf(buf, n, "money in %s", currency_alpha_of(c->currency));
        return buf;
    }
    return c->type == GB_COL_NUMBER ? "numbers" : c->type == GB_COL_TEXT ? "text"
         : c->type == GB_COL_BOOL ? "true and false" : "dates and times";
}

/* what an element is, as a refusal names it: money by its currency */
static const char *column_element_phrase(const Value *e, char *buf, size_t n) {
    if (e->kind == VALUE_MONEY) {
        snprintf(buf, n, "money in %s", currency_alpha_of(e->as.money.currency));
        return buf;
    }
    return kind_phrase(e->kind, buf, n);
}

/* the column type a value goes in, and whether it goes in `c` (NULL: a new
   column): 1 it fits, 0 it is of another type, -1 no column holds it */
static int column_fits(const GbColumn *c, const Value *e, GbColumnType *want) {
    int64_t v;
    unsigned char tag;
    switch (e->kind) {
    case VALUE_NUMBER: *want = GB_COL_NUMBER; break;
    case VALUE_STRING: *want = GB_COL_TEXT; break;
    case VALUE_BOOL: *want = GB_COL_BOOL; break;
    case VALUE_MONEY: *want = GB_COL_MONEY; break;
    case VALUE_DATETIME:
        if (!column_datetime_pack(&e->as.datetime, &v, &tag)) {
            return -1;
        }
        *want = GB_COL_DATETIME;
        break;
    default:
        return -1;
    }
    if (!c) {
        return 1;
    }
    if (c->type != *want) {
        return 0;
    }
    if (*want == GB_COL_MONEY &&
        (c->currency != e->as.money.currency || c->exponent != e->as.money.exponent)) {
        return 0;
    }
    return 1;
}

/* One more element. Takes ownership of `e`. Answers 0 having raised. */
static int column_builder_put(ColumnBuilder *b, Value e, size_t index) {
    char phrase[48], held[48];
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
    int fits = column_fits(b->c, &e, &want);
    if (fits < 0) {
        if (e.kind == VALUE_DATETIME) {
            raise_fmt(1003, "column", "%s: the element at index %zu is a datetime outside what a "
                      "column holds (a year beyond 2^37); an array holds it", b->verb, index);
        } else {
            raise_fmt(1003, "column", "%s: the element at index %zu is %s; a column holds numbers, "
                      "text, true and false, money, or dates and times", b->verb, index,
                      kind_phrase(e.kind, phrase, sizeof phrase));
        }
        value_free(e);
        return 0;
    }
    if (!b->c) {
        b->c = column_new(want);
        if (want == GB_COL_MONEY) {
            b->c->currency = e.as.money.currency;
            b->c->exponent = e.as.money.exponent;
        }
        for (size_t i = 0; i < b->absences; i++) {
            column_put_absent(b->c, b->pending[i]);
        }
        free(b->pending);
        b->pending = NULL;
    } else if (!fits) {
        raise_fmt(1003, "column", "%s: the element at index %zu is %s, and this column holds %s; "
                  "a column holds one type", b->verb, index, column_element_phrase(&e, phrase, sizeof phrase),
                  column_type_word(b->c, held, sizeof held));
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
    } else if (want == GB_COL_MONEY) {
        c->v[c->count] = e.as.money.units;
        c->tag[c->count] = 0;
    } else if (want == GB_COL_DATETIME) {
        column_datetime_pack(&e.as.datetime, &c->v[c->count], &c->tag[c->count]);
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
    if (c->type == GB_COL_MONEY || c->type == GB_COL_DATETIME) {
        unsigned char t = c->tag[i];
        if (t == GB_CN_UNKNOWN) {
            return value_unknown();
        }
        if (t == GB_CN_NOTHING) {
            return value_null();
        }
        if (c->type == GB_COL_DATETIME) {
            return value_datetime(column_datetime_unpack(c->v[i], t));
        }
        MoneyValue m;
        memset(&m, 0, sizeof m);
        m.units = c->v[i];
        m.currency = c->currency;
        m.exponent = c->exponent;
        return value_money(m);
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
    ArrayStorage *st = value.as.array.store;
    size_t n = st ? st->count : 0;
    /* an array held by nothing else gives its elements up rather than having
       each copied and then freed with it (csv.columns' packing) */
    int sole = st && st->ref_count == 1;
    for (size_t i = 0; i < n; i++) {
        Value e = sole ? st->items[i] : value_copy(st->items[i]);
        if (sole) {
            st->items[i] = value_null();
        }
        if (!column_builder_put(&b, e, i)) {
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
static void column_gather_put_parts(ColumnGather *g, unsigned char tag, int64_t bits);
static void column_gather_abandon(ColumnGather *g);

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
    /* the answers as a column when they fit one, as the array they form when
       they do not (a date less a date is a duration, which no column holds) */
    ColumnGather *out = column_gather_new(expr->as.binary.op);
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
                column_gather_put_parts(out, rt, rv);
                continue;
            }
        }
        Value x = lc ? column_get(a, i) : value_copy(left);
        Value y = rc ? column_get(b, i) : value_copy(right);
        Value r = binary_apply(expr, x, y, previous_line, previous_column);
        if (error_action_pending()) {
            value_free(r);
            column_gather_abandon(out);
            value_free(left);
            value_free(right);
            return value_null();
        }
        column_gather_put(out, r);
    }
    value_free(left);
    value_free(right);
    return column_gather_finish(out);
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

/* --- Frames: rows chosen in brackets (increment 2, columnar §8.3) -----------
 *
 * A FRAME is a record whose fields are all columns or arrays of one length.
 * `t[.region = "West", .qty >= 10]` is the frame of the rows that pass, the
 * condition meaning exactly what it means for an array of records: where its
 * shape allows -- a comparison of a field with something that names no field,
 * a field alone, and `and`, `or`, `not` of those -- it is a mask worked a
 * column at a time, each comparison eval_comparison itself (the expression's
 * own operator and lens), with no row built; anything else is worked a row at
 * a time through filter_row, the arrays' own. */
static int filter_row(const Value *row, const AstExpr *at);
static int expr_has_column(const AstExpr *e);

/* the frame's row count, or -1 when the record is no frame */
static long frame_rows(const Value *rec) {
    if (rec->kind != VALUE_RECORD) {
        return -1;
    }
    long n = -1;
    for (size_t i = 0; i < rec->as.record.count; i++) {
        const RecordField *f = &rec->as.record.fields[i];
        long len;
        if (f->value->kind == VALUE_COLUMN) {
            len = (long)f->value->as.column->count;
        } else if (f->value->kind == VALUE_ARRAY) {
            len = f->value->as.array.store ? (long)f->value->as.array.store->count : 0;
        } else {
            return -1;
        }
        if (n >= 0 && len != n) {
            return -1;
        }
        n = len;
    }
    return n;
}

/* a field's element i, as an array of records would hold it */
static Value frame_cell(const Value *field, size_t i) {
    if (field->kind == VALUE_COLUMN) {
        return column_get(field->as.column, i);
    }
    return value_copy(field->as.array.store->items[i]);
}

enum { MASK_FALSE = 0, MASK_TRUE = 1, MASK_UNKNOWN = 2 };

/* One comparison of a column with one value, done without a value per row
 * where that cannot change the answer: 1 done, 0 not (the caller compares
 * each element by the operator), -1 raised. TEXT AND BOOLEANS are compared a
 * distinct value at a time, by the operator itself, and each row looks its
 * answer up; NUMBERS against a number are compared as the operator compares
 * two numbers, exact against exact exactly (decimal_compare) and anything
 * with a double as doubles. An absent element is the operator's, one by one. */
static int frame_compare_fast(AstExpr *cond, int opc, int column_left, const Value *field,
                              const Value *other, size_t n, unsigned char *mask) {
    if (field->kind != VALUE_COLUMN) {
        return 0;
    }
    const GbColumn *c = field->as.column;
    if (c->type == GB_COL_TEXT || c->type == GB_COL_BOOL) {
        size_t distinct = c->type == GB_COL_TEXT ? c->ntext : 2;
        unsigned char *answer = malloc(distinct ? distinct : 1);
        if (!answer) {
            abort();
        }
        for (size_t k = 0; k < distinct; k++) {
            Value cell = c->type == GB_COL_TEXT ? value_string_n(c->text[k], c->text_len[k])
                                               : value_bool(k == 1);
            Value got = column_left ? eval_comparison(cond, cell, value_copy(*other))
                                    : eval_comparison(cond, value_copy(*other), cell);
            if (error_action_pending()) {
                value_free(got);
                free(answer);
                return -1;
            }
            if (got.kind != VALUE_BOOL && got.kind != VALUE_UNKNOWN) {
                value_free(got);
                free(answer);
                return 0;
            }
            answer[k] = got.kind == VALUE_BOOL ? (got.as.boolean ? MASK_TRUE : MASK_FALSE) : MASK_UNKNOWN;
            value_free(got);
        }
        for (size_t i = 0; i < n; i++) {
            if (c->v[i] >= 0) {
                mask[i] = answer[c->v[i]];
                continue;
            }
            Value cell = column_get(c, i);
            Value got = column_left ? eval_comparison(cond, cell, value_copy(*other))
                                    : eval_comparison(cond, value_copy(*other), cell);
            if (error_action_pending()) {
                value_free(got);
                free(answer);
                return -1;
            }
            mask[i] = got.kind == VALUE_BOOL ? (got.as.boolean ? MASK_TRUE : MASK_FALSE) : MASK_UNKNOWN;
            value_free(got);
        }
        free(answer);
        return 1;
    }
    if (c->type != GB_COL_NUMBER || other->kind != VALUE_NUMBER) {
        return 0;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char t = c->tag[i];
        if (t == GB_CN_UNKNOWN || t == GB_CN_NOTHING) {
            Value cell = column_get(c, i);
            Value got = column_left ? eval_comparison(cond, cell, value_copy(*other))
                                    : eval_comparison(cond, value_copy(*other), cell);
            if (error_action_pending()) {
                value_free(got);
                return -1;
            }
            mask[i] = got.kind == VALUE_BOOL ? (got.as.boolean ? MASK_TRUE : MASK_FALSE) : MASK_UNKNOWN;
            value_free(got);
            continue;
        }
        /* the operator's own comparison of two numbers, so exact against
           double past 2^53 is exact, a decimal against a double is doubles
           (number_compare_exactly), and a NaN is unordered */
        Value cell = column_get(c, i);
        int cmp = column_left ? number_compare_exactly(&cell, other) : number_compare_exactly(other, &cell);
        int unordered = cmp == 2;
        int yes;
        if (unordered) {
            yes = opc == OP_NE;   /* IEEE: a NaN is equal to nothing and ordered against nothing */
        } else {
            yes = opc == OP_EQ ? cmp == 0 : opc == OP_NE ? cmp != 0 : opc == OP_GT ? cmp > 0
                : opc == OP_LT ? cmp < 0 : opc == OP_GE ? cmp >= 0 : cmp <= 0;
        }
        mask[i] = yes ? MASK_TRUE : MASK_FALSE;
    }
    return 1;
}

/* the condition over every row into mask[]: 1 done, 0 not of a shape done
 * here (the caller goes a row at a time), -1 raised */
static int frame_mask(const Value *frame, size_t n, AstExpr *cond, unsigned char *mask) {
    if (cond->kind == AST_EXPR_BINARY && !cond->as.binary.modifier.name) {
        int opc = op_code(cond->as.binary.op);
        if (opc == OP_AND || opc == OP_OR) {
            unsigned char *other = malloc(n ? n : 1);
            if (!other) {
                abort();
            }
            int a = frame_mask(frame, n, cond->as.binary.left, mask);
            int b = a == 1 ? frame_mask(frame, n, cond->as.binary.right, other) : a;
            if (b == 1) {
                for (size_t i = 0; i < n; i++) {   /* Kleene's tables */
                    unsigned char x = mask[i], y = other[i];
                    if (opc == OP_AND) {
                        mask[i] = (x == MASK_FALSE || y == MASK_FALSE) ? MASK_FALSE
                                : (x == MASK_TRUE && y == MASK_TRUE) ? MASK_TRUE : MASK_UNKNOWN;
                    } else {
                        mask[i] = (x == MASK_TRUE || y == MASK_TRUE) ? MASK_TRUE
                                : (x == MASK_FALSE && y == MASK_FALSE) ? MASK_FALSE : MASK_UNKNOWN;
                    }
                }
            }
            free(other);
            return b;
        }
        int compare = opc == OP_EQ || opc == OP_NE || opc == OP_GT || opc == OP_LT || opc == OP_GE ||
                      opc == OP_LE;
        if (!compare) {
            return 0;
        }
        AstExpr *l = cond->as.binary.left, *r = cond->as.binary.right;
        int lcol = l->kind == AST_EXPR_COLUMN, rcol = r->kind == AST_EXPR_COLUMN;
        if (lcol == rcol || expr_has_column(lcol ? r : l)) {
            return 0;
        }
        const RecordField *f = record_find_const(frame, (lcol ? l : r)->as.ident);
        if (!f) {
            return 0;   /* the arrays' answer for a missing field, row by row */
        }
        Value other = eval_expr(lcol ? r : l);
        if (error_action_pending()) {
            value_free(other);
            return -1;
        }
        int fast = frame_compare_fast(cond, opc, lcol, f->value, &other, n, mask);
        if (fast != 0) {
            value_free(other);
            return fast;
        }
        for (size_t i = 0; i < n; i++) {
            Value cell = frame_cell(f->value, i);
            Value got = lcol ? eval_comparison(cond, cell, value_copy(other))
                             : eval_comparison(cond, value_copy(other), cell);
            if (error_action_pending()) {
                value_free(got);
                value_free(other);
                return -1;
            }
            mask[i] = got.kind == VALUE_BOOL ? (got.as.boolean ? MASK_TRUE : MASK_FALSE) : MASK_UNKNOWN;
            if (got.kind != VALUE_BOOL && got.kind != VALUE_UNKNOWN) {
                value_free(got);
                value_free(other);
                return 0;
            }
            value_free(got);
        }
        value_free(other);
        return 1;
    }
    if (cond->kind == AST_EXPR_UNARY && strcmp(cond->as.unary.op, "not") == 0) {
        int a = frame_mask(frame, n, cond->as.unary.expr, mask);
        if (a == 1) {
            for (size_t i = 0; i < n; i++) {
                mask[i] = mask[i] == MASK_UNKNOWN ? MASK_UNKNOWN : (mask[i] == MASK_TRUE ? MASK_FALSE : MASK_TRUE);
            }
        }
        return a;
    }
    if (cond->kind == AST_EXPR_COLUMN) {
        const RecordField *f = record_find_const(frame, cond->as.ident);
        if (!f) {
            return 0;
        }
        for (size_t i = 0; i < n; i++) {
            Value cell = frame_cell(f->value, i);
            if (cell.kind == VALUE_BOOL) {
                mask[i] = cell.as.boolean ? MASK_TRUE : MASK_FALSE;
            } else if (cell.kind == VALUE_UNKNOWN) {
                mask[i] = MASK_UNKNOWN;
            } else {
                value_free(cell);
                return 0;   /* the row-by-row refusal says what it is */
            }
            value_free(cell);
        }
        return 1;
    }
    return 0;
}

/* a field's kept rows, as the kind it was */
static Value frame_keep(const Value *field, const unsigned char *keep, size_t n) {
    if (field->kind == VALUE_ARRAY) {
        Value out = value_array(NULL, 0);
        for (size_t i = 0; i < n; i++) {
            if (keep[i]) {
                Value grown = append_to_array_ref(&out, value_copy(field->as.array.store->items[i]), 0);
                value_free(grown);
            }
        }
        return out;
    }
    const GbColumn *c = field->as.column;
    GbColumn *k = column_new_like(c);   /* the same texts, the same indices */
    for (size_t i = 0; i < n; i++) {
        if (keep[i]) {
            column_grow(k);
            k->v[k->count] = c->v[i];
            if (column_tagged(c)) {
                k->tag[k->count] = c->tag[i];
            }
            k->count++;
        }
    }
    return value_column(k);
}

/* `frame[cond]`: the frame of the rows the condition keeps. Takes ownership
 * of `frame`; answers nothing having raised. */
static Value frame_filter(Value frame, long rows, AstExpr *expr) {
    size_t n = (size_t)rows;
    AstExpr *one = expr->as.index.index;
    size_t nconds = expr->as.index.list ? one->as.array.count : 1;
    AstExpr **conds = expr->as.index.list ? one->as.array.items : &one;
    unsigned char *keep = malloc(n ? n : 1), *mask = malloc(n ? n : 1);
    if (!keep || !mask) {
        abort();
    }
    memset(keep, 1, n);
    int whole = 1;
    for (size_t c = 0; c < nconds && whole == 1; c++) {
        whole = frame_mask(&frame, n, conds[c], mask);
        if (whole == 1) {
            for (size_t i = 0; i < n; i++) {
                keep[i] = keep[i] && mask[i] == MASK_TRUE;
            }
        }
    }
    if (whole < 0) {
        free(keep);
        free(mask);
        value_free(frame);
        return value_null();
    }
    size_t nf = frame.as.record.count;
    if (whole == 0) {
        /* a row at a time, the condition as an array of records has it */
        for (size_t i = 0; i < n; i++) {
            Value row = value_record(NULL, 0);
            for (size_t k = 0; k < nf; k++) {
                const RecordField *f = &frame.as.record.fields[k];
                record_set_n(&row, f->name, string_length(f->name), frame_cell(f->value, i));
            }
            int got = filter_row(&row, expr);
            value_free(row);
            if (got < 0) {
                free(keep);
                free(mask);
                value_free(frame);
                return value_null();
            }
            keep[i] = (unsigned char)got;
        }
    }
    Value out = value_record(NULL, 0);
    for (size_t k = 0; k < nf; k++) {
        const RecordField *f = &frame.as.record.fields[k];
        record_set_n(&out, f->name, string_length(f->name), frame_keep(f->value, keep, n));
    }
    free(keep);
    free(mask);
    value_free(frame);
    return out;
}

/* --- Gathering a column a value at a time (csv.columns) -----------------------
 * The values as a column when every one is a kind a column holds and all one
 * kind (absences anywhere), and otherwise as the array they form, with nothing
 * raised: csv.columns packs what it can (a column of money in two currencies
 * stays an array). A builder while the values fit, and the array from the
 * first that does not, the built part read back into it, so the answer is
 * what packing the whole array would give; no array is made for a column. */
struct ColumnGather {
    ColumnBuilder b;
    Value array;          /* VALUE_NULL until the values stop fitting */
    size_t count;
};

static ColumnGather *column_gather_new(const char *verb) {
    ColumnGather *g = calloc(1, sizeof *g);
    if (!g) {
        abort();
    }
    column_builder_init(&g->b, verb);
    g->array = value_null();
    return g;
}

/* the built part as an array, and the gather an array from here on */
static void column_gather_spill(ColumnGather *g) {
    GbColumn *c = column_builder_finish(&g->b);
    g->array = column_to_array(c);
    column_release(c);
}

static void column_gather_put(ColumnGather *g, Value v) {
    g->count++;
    if (g->array.kind == VALUE_NULL) {
        GbColumnType want;
        int fits = v.kind == VALUE_NULL || v.kind == VALUE_UNKNOWN || column_fits(g->b.c, &v, &want) == 1;
        if (fits) {
            column_builder_put(&g->b, v, g->count - 1);
            return;
        }
        column_gather_spill(g);
    }
    Value grown = append_to_array_ref(&g->array, v, 0);
    value_free(grown);
}

static void column_gather_put_text(ColumnGather *g, const char *s, size_t n) {
    if (g->array.kind == VALUE_NULL && (!g->b.c || g->b.c->type == GB_COL_TEXT)) {
        g->count++;
        if (!g->b.c) {
            g->b.c = column_new(GB_COL_TEXT);
            for (size_t i = 0; i < g->b.absences; i++) {
                column_put_absent(g->b.c, g->b.pending[i]);
            }
            free(g->b.pending);
            g->b.pending = NULL;
        }
        GbColumn *c = g->b.c;
        column_grow(c);
        c->v[c->count++] = column_intern(c, s, n);
        return;
    }
    column_gather_put(g, value_string_n(s, n));
}

/* a number's parts, as column_put_parts puts them */
static void column_gather_put_parts(ColumnGather *g, unsigned char tag, int64_t bits) {
    if (g->array.kind == VALUE_NULL && (!g->b.c || g->b.c->type == GB_COL_NUMBER)) {
        g->count++;
        column_put_parts(&g->b, tag, bits);
        return;
    }
    Value v;
    if (tag == GB_CN_INT) {
        v = value_number_exact(bits);
    } else if (tag == GB_CN_DOUBLE) {
        double d;
        memcpy(&d, &bits, sizeof d);
        v = value_number(d);
    } else {
        v = value_number_decimal(bits, tag);
    }
    column_gather_put(g, v);
}

static void column_gather_abandon(ColumnGather *g) {
    column_builder_abandon(&g->b);
    value_free(g->array);
    free(g);
}

/* the column, or the array when the values did not fit one; frees g */
static Value column_gather_finish(ColumnGather *g) {
    Value out = g->array.kind == VALUE_NULL ? value_column(column_builder_finish(&g->b)) : g->array;
    if (g->array.kind != VALUE_NULL) {
        column_builder_abandon(&g->b);
    }
    free(g);
    return out;
}

