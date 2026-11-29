/* --- frame.bas's native internals (docs/columnar_analytics_design.md §8.6) ---
 *
 * `_frame.group`, `_frame.take`, `_frame.join_index` and `_frame.order`:
 * the work frame.summarize, frame.join and frame.sort_by did a row at a time
 * in gBASIC, done in C (Matthew, 2026-11-28, option b: native internals only
 * frame.bas calls, so a program's vocabulary is frame.bas's verbs). The `_`
 * says they are not promised. Each answers what the gBASIC it replaced
 * answered, in the same order:
 *
 *   _frame.group(frame, by)        { keys: [...], rows: [[i, ...], ...] }, the
 *                                  keys in first-seen order, two keys one
 *                                  group exactly when frame.bas's _sig says so
 *   _frame.take(frame, rows)       the frame of those rows, in that order;
 *                                  a column stays a column
 *   _frame.join_index(lk, rk)      { left: [...], right: [...] }: every pair
 *                                  of rows with one signature, in left order,
 *                                  each left row's matches in right order
 *   _frame.order(column)           the stable ascending order of a field's
 *                                  values, by sort's own comparison and gate
 *
 * #included by src/eval.c after column.c. */

/* frame.bas's _sig in C: a number its double holds without loss is signed by
 * that double (an exact 3 and a computed 3.0 are one group, as `=` says), any
 * other value by its serialize bytes. *out is malloc'd; 0 having raised. */
static int frame_sig(const Value *v, char **out, size_t *len) {
    Value use = *v;
    if (v->kind == VALUE_NUMBER && !number_is_nan(v)) {
        Value d = value_number(v->as.num.value);
        if (number_compare_exactly(v, &d) == 0) {
            use = d;
        }
    }
    return serialize_to_buffer(use, out, len);
}

/* a field's values: a column's elements or an array's, as an array would
 * hold them; NULL with a refusal for anything else */
static Value frame_field_values(Value field, const char *verb, const char *name) {
    if (field.kind == VALUE_COLUMN) {
        Value items = column_to_array(field.as.column);
        value_free(field);
        return items;
    }
    if (field.kind == VALUE_ARRAY) {
        return field;
    }
    char phrase[48];
    raise_fmt(1003, "frame", "%s: `%s` is %s, not a column or an array", verb, name,
              kind_phrase(field.kind, phrase, sizeof phrase));
    value_free(field);
    return value_null();
}

/* --- a hash of signatures to a group's number -------------------------------- */

typedef struct {
    char **sig;
    size_t *sig_len;
    size_t *group;          /* the group number of slot k, valid when sig[k] */
    size_t nslot;
    size_t used;
} SigTable;

static void sig_table_init(SigTable *t, size_t expect) {
    size_t n = 64;
    while (n < expect * 2) {
        n *= 2;
    }
    t->sig = calloc(n, sizeof *t->sig);
    t->sig_len = calloc(n, sizeof *t->sig_len);
    t->group = calloc(n, sizeof *t->group);
    if (!t->sig || !t->sig_len || !t->group) {
        abort();
    }
    t->nslot = n;
    t->used = 0;
}

static void sig_table_free(SigTable *t) {
    for (size_t k = 0; k < t->nslot; k++) {
        free(t->sig[k]);
    }
    free(t->sig);
    free(t->sig_len);
    free(t->group);
}

static void sig_table_grow(SigTable *t) {
    SigTable bigger;
    sig_table_init(&bigger, t->nslot);
    for (size_t k = 0; k < t->nslot; k++) {
        if (!t->sig[k]) {
            continue;
        }
        size_t h = (size_t)(column_hash(t->sig[k], t->sig_len[k]) & (bigger.nslot - 1));
        while (bigger.sig[h]) {
            h = (h + 1) & (bigger.nslot - 1);
        }
        bigger.sig[h] = t->sig[k];
        bigger.sig_len[h] = t->sig_len[k];
        bigger.group[h] = t->group[k];
        bigger.used++;
        t->sig[k] = NULL;
    }
    sig_table_free(t);
    *t = bigger;
}

/* the group of a signature, or -1 when it has none and `add` is 0; with
 * `add`, a new one numbered `next`. Takes ownership of `sig`. */
static long sig_table_find(SigTable *t, char *sig, size_t len, int add, size_t next) {
    if (add && (t->used + 1) * 2 > t->nslot) {
        sig_table_grow(t);
    }
    size_t h = (size_t)(column_hash(sig, len) & (t->nslot - 1));
    while (t->sig[h]) {
        if (t->sig_len[h] == len && memcmp(t->sig[h], sig, len) == 0) {
            free(sig);
            return (long)t->group[h];
        }
        h = (h + 1) & (t->nslot - 1);
    }
    if (!add) {
        free(sig);
        return -1;
    }
    t->sig[h] = sig;
    t->sig_len[h] = len;
    t->group[h] = next;
    t->used++;
    return (long)next;
}

/* --- the verbs ------------------------------------------------------------------ */

static Value frame_native_group(Value keys_field) {
    Value values = frame_field_values(keys_field, "frame.summarize", "by");
    if (error_action_pending()) {
        return value_null();
    }
    const ArrayStorage *st = values.as.array.store;
    size_t n = st ? st->count : 0;
    SigTable t;
    sig_table_init(&t, n / 4 + 1);
    Value keys = value_array(NULL, 0);
    Value rows = value_array(NULL, 0);
    for (size_t i = 0; i < n; i++) {
        char *sig;
        size_t len;
        if (!frame_sig(&st->items[i], &sig, &len)) {
            sig_table_free(&t);
            value_free(values);
            value_free(keys);
            value_free(rows);
            return value_null();
        }
        size_t groups = keys.as.array.store ? keys.as.array.store->count : 0;
        long g = sig_table_find(&t, sig, len, 1, groups);
        if ((size_t)g == groups) {
            Value grown = append_to_array_ref(&keys, value_copy(st->items[i]), 0);
            value_free(grown);
            grown = append_to_array_ref(&rows, value_array(NULL, 0), 0);
            value_free(grown);
        }
        array_ensure_unique(&rows);
        Value *list = &rows.as.array.store->items[g];
        Value grown = append_to_array_ref(list, value_number_exact((long long)i), 0);
        value_free(grown);
    }
    sig_table_free(&t);
    value_free(values);
    Value out = value_record(NULL, 0);
    record_set(&out, "keys", keys);
    record_set(&out, "rows", rows);
    return out;
}

/* the row numbers in `rows`, checked against n; NULL having raised */
static size_t *frame_row_numbers(const Value *rows, size_t n, size_t *count, const char *verb) {
    if (rows->kind != VALUE_ARRAY) {
        raise_fmt(1003, "frame", "%s: the rows are an array of row numbers", verb);
        return NULL;
    }
    const ArrayStorage *st = rows->as.array.store;
    size_t m = st ? st->count : 0;
    size_t *at = malloc((m ? m : 1) * sizeof *at);
    if (!at) {
        abort();
    }
    for (size_t i = 0; i < m; i++) {
        const Value *e = &st->items[i];
        double d = e->kind == VALUE_NUMBER ? e->as.num.value : -1;
        if (!(d >= 0) || d != floor(d) || d >= (double)n) {
            free(at);
            raise_fmt(1003, "frame", "%s: row %zu is not a row of a frame of %zu", verb, i, n);
            return NULL;
        }
        at[i] = (size_t)d;
    }
    *count = m;
    return at;
}

/* a field's rows `at`, as the kind it was */
static Value frame_gather(const Value *field, const size_t *at, size_t m) {
    if (field->kind == VALUE_ARRAY) {
        Value *items = malloc((m ? m : 1) * sizeof *items);
        if (!items) {
            abort();
        }
        for (size_t i = 0; i < m; i++) {
            items[i] = value_copy(field->as.array.store->items[at[i]]);
        }
        return value_array(items, m);
    }
    const GbColumn *c = field->as.column;
    GbColumn *k = column_new(c->type);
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
    k->v = malloc((m ? m : 1) * sizeof *k->v);
    if (!k->v) {
        abort();
    }
    if (c->type == GB_COL_NUMBER) {
        k->tag = malloc(m ? m : 1);
        if (!k->tag) {
            abort();
        }
    }
    for (size_t i = 0; i < m; i++) {
        k->v[i] = c->v[at[i]];
        if (c->type == GB_COL_NUMBER) {
            k->tag[i] = c->tag[at[i]];
        }
    }
    k->count = k->cap = m;
    return value_column(k);
}

static Value frame_native_take(Value frame, Value rows) {
    long n = frame_rows(&frame);
    if (n < 0) {
        value_free(frame);
        value_free(rows);
        raise_fmt(1003, "frame", "frame internals: a frame is a record of columns or arrays of one length");
        return value_null();
    }
    size_t m = 0;
    size_t *at = frame_row_numbers(&rows, (size_t)n, &m, "frame internals");
    value_free(rows);
    if (!at) {
        value_free(frame);
        return value_null();
    }
    Value out = value_record(NULL, 0);
    for (size_t k = 0; k < frame.as.record.count; k++) {
        const RecordField *f = &frame.as.record.fields[k];
        record_set_n(&out, f->name, string_length(f->name), frame_gather(f->value, at, m));
    }
    free(at);
    value_free(frame);
    return out;
}

static Value frame_native_join_index(Value left_keys, Value right_keys) {
    Value lv = frame_field_values(left_keys, "frame.join", "the key");
    if (error_action_pending()) {
        value_free(right_keys);
        return value_null();
    }
    Value rv = frame_field_values(right_keys, "frame.join", "the key");
    if (error_action_pending()) {
        value_free(lv);
        return value_null();
    }
    const ArrayStorage *ls = lv.as.array.store, *rs = rv.as.array.store;
    size_t ln = ls ? ls->count : 0, rn = rs ? rs->count : 0;
    /* the right rows by signature: group g's rows in right order */
    SigTable t;
    sig_table_init(&t, rn / 2 + 1);
    size_t ngroups = 0;
    size_t *first = malloc((rn ? rn : 1) * sizeof *first);   /* group -> first row */
    size_t *next = malloc((rn ? rn : 1) * sizeof *next);     /* row -> next row of its group, or rn */
    size_t *last = malloc((rn ? rn : 1) * sizeof *last);
    if (!first || !next || !last) {
        abort();
    }
    int ok = 1;
    for (size_t j = 0; j < rn && ok; j++) {
        char *sig;
        size_t len;
        if (!frame_sig(&rs->items[j], &sig, &len)) {
            ok = 0;
            break;
        }
        long g = sig_table_find(&t, sig, len, 1, ngroups);
        next[j] = rn;
        if ((size_t)g == ngroups) {
            first[ngroups] = last[ngroups] = j;
            ngroups++;
        } else {
            next[last[g]] = j;
            last[g] = j;
        }
    }
    Value lout = value_array(NULL, 0), rout = value_array(NULL, 0);
    for (size_t i = 0; i < ln && ok; i++) {
        char *sig;
        size_t len;
        if (!frame_sig(&ls->items[i], &sig, &len)) {
            ok = 0;
            break;
        }
        long g = sig_table_find(&t, sig, len, 0, 0);
        if (g < 0) {
            continue;
        }
        for (size_t j = first[g]; j < rn; j = next[j]) {
            Value grown = append_to_array_ref(&lout, value_number_exact((long long)i), 0);
            value_free(grown);
            grown = append_to_array_ref(&rout, value_number_exact((long long)j), 0);
            value_free(grown);
        }
    }
    free(first);
    free(next);
    free(last);
    sig_table_free(&t);
    value_free(lv);
    value_free(rv);
    if (!ok) {
        value_free(lout);
        value_free(rout);
        return value_null();
    }
    Value out = value_record(NULL, 0);
    record_set(&out, "left", lout);
    record_set(&out, "right", rout);
    return out;
}

/* the stable ascending order of a field's values, as sort(rows, { by: name })
 * orders the rows: the same gate (values_all_sort_comparable, its words), the
 * same comparison (sort_value_compare), a merge that takes the left run on a
 * tie */
static Value frame_native_order(Value field, Value name) {
    const char *nm = name.kind == VALUE_STRING ? name.as.string : "?";
    Value values = frame_field_values(field, "frame.sort_by", nm);
    if (error_action_pending()) {
        value_free(name);
        return value_null();
    }
    const ArrayStorage *st = values.as.array.store;
    size_t n = st ? st->count : 0;
    char what[160];
    snprintf(what, sizeof what, "sort by `%s`", nm);
    if (n && !values_all_sort_comparable(st->items, n, what)) {
        value_free(values);
        value_free(name);
        return value_null();
    }
    size_t *a = malloc((n ? n : 1) * sizeof *a), *b = malloc((n ? n : 1) * sizeof *b);
    if (!a || !b) {
        abort();
    }
    for (size_t i = 0; i < n; i++) {
        a[i] = i;
    }
    size_t *src = a, *dst = b;
    for (size_t width = 1; width < n; width *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * width) {
            size_t mid = lo + width < n ? lo + width : n;
            size_t hi = lo + 2 * width < n ? lo + 2 * width : n;
            size_t x = lo, y = mid, o = lo;
            while (x < mid && y < hi) {
                dst[o++] = sort_value_compare(&st->items[src[x]], &st->items[src[y]]) <= 0 ? src[x++] : src[y++];
            }
            while (x < mid) { dst[o++] = src[x++]; }
            while (y < hi)  { dst[o++] = src[y++]; }
        }
        size_t *swap = src; src = dst; dst = swap;
    }
    Value *items = malloc((n ? n : 1) * sizeof *items);
    if (!items) {
        abort();
    }
    for (size_t i = 0; i < n; i++) {
        items[i] = value_number_exact((long long)src[i]);
    }
    free(a);
    free(b);
    value_free(values);
    value_free(name);
    return value_array(items, n);
}

/* _frame.order_by(df, by, options) -> the row order of sort(rows, { by,
 * descending }) over the frame's rows, without making them: `by` a name or a
 * list of names, `options` nothing or { descending: true | [names] }, read by
 * core sort's own sort_spec_from_options, so the refusals and the order are
 * sort's. Each key compares as sort_record_compare does (a missing column is
 * every row unknown), in a stable merge sort over row numbers. */
static Value frame_native_order_by(Value df, Value by, Value options) {
    Value spec_rec = value_record(NULL, 0);
    record_set(&spec_rec, "by", by);
    if (options.kind == VALUE_RECORD) {
        for (size_t i = 0; i < options.as.record.count; i++) {
            const char *f = options.as.record.fields[i].name;
            if (strcmp(f, "descending") != 0) {
                raise_fmt(1003, "frame", "frame.sort_by: unknown option '%s' (known: descending)", f);
                value_free(spec_rec);
                value_free(options);
                value_free(df);
                return value_null();
            }
        }
        const RecordField *d = record_find_const(&options, "descending");
        if (d) {
            record_set(&spec_rec, "descending", value_copy(*d->value));
        }
    } else if (options.kind != VALUE_NULL) {
        char phrase[48];
        raise_fmt(1003, "frame", "frame.sort_by: options are a record, such as { descending: true }; got %s",
                  kind_phrase(options.kind, phrase, sizeof phrase));
        value_free(spec_rec);
        value_free(options);
        value_free(df);
        return value_null();
    }
    value_free(options);
    SortSpec spec;
    if (!sort_spec_from_options(spec_rec, &spec)) {
        value_free(spec_rec);
        value_free(df);
        return value_null();
    }
    long rows = frame_rows(&df);
    size_t nk = spec.key_count;
    Value keys[SORT_MAX_KEYS];
    for (size_t k = 0; k < nk; k++) {
        keys[k] = value_null();
    }
    int ok = 1;
    for (size_t k = 0; ok && k < nk; k++) {
        RecordField *f = record_find(&df, spec.keys[k]);
        if (!f) {
            continue;       /* every row's key is unknown: no effect, as in sort */
        }
        keys[k] = frame_field_values(value_copy(*f->value), "frame.sort_by", spec.keys[k]);
        if (error_action_pending()) {
            ok = 0;
            break;
        }
        char what[160];
        snprintf(what, sizeof what, "sort by `%s`", spec.keys[k]);
        const ArrayStorage *st = keys[k].as.array.store;
        if (st && st->count && !values_all_sort_comparable(st->items, st->count, what)) {
            ok = 0;
        }
    }
    /* a frame's row count; frame.bas's frames may carry a ragged column, so
     * then the longest key column's, as frame.take reads them */
    size_t n = rows > 0 ? (size_t)rows : 0;
    if (rows < 0) {
        for (size_t k = 0; k < nk; k++) {
            if (keys[k].kind == VALUE_ARRAY && keys[k].as.array.store &&
                keys[k].as.array.store->count > n) {
                n = keys[k].as.array.store->count;
            }
        }
    }
    Value result = value_null();
    if (ok) {
        size_t *a = malloc((n ? n : 1) * sizeof *a), *b = malloc((n ? n : 1) * sizeof *b);
        if (!a || !b) {
            abort();
        }
        for (size_t i = 0; i < n; i++) {
            a[i] = i;
        }
        Value unknown = value_unknown();
        size_t *src = a, *dst = b;
        for (size_t width = 1; width < n; width *= 2) {
            for (size_t lo = 0; lo < n; lo += 2 * width) {
                size_t mid = lo + width < n ? lo + width : n;
                size_t hi = lo + 2 * width < n ? lo + 2 * width : n;
                size_t x = lo, y = mid, o = lo;
                while (x < mid && y < hi) {
                    int cmp = 0;
                    for (size_t k = 0; k < nk && cmp == 0; k++) {
                        if (keys[k].kind != VALUE_ARRAY) {
                            continue;
                        }
                        const Value *items = keys[k].as.array.store->items;
                        size_t cnt = keys[k].as.array.store->count;
                        const Value *l = src[x] < cnt ? &items[src[x]] : &unknown;
                        const Value *r = src[y] < cnt ? &items[src[y]] : &unknown;
                        cmp = sort_value_compare(l, r);
                        if (spec.descending[k]) {
                            cmp = -cmp;
                        }
                    }
                    dst[o++] = cmp <= 0 ? src[x++] : src[y++];
                }
                while (x < mid) { dst[o++] = src[x++]; }
                while (y < hi)  { dst[o++] = src[y++]; }
            }
            size_t *swap = src; src = dst; dst = swap;
        }
        Value *items = malloc((n ? n : 1) * sizeof *items);
        if (!items) {
            abort();
        }
        for (size_t i = 0; i < n; i++) {
            items[i] = value_number_exact((long long)src[i]);
        }
        free(a);
        free(b);
        result = value_array(items, n);
    }
    for (size_t k = 0; k < nk; k++) {
        value_free(keys[k]);
    }
    value_free(spec_rec);
    value_free(df);
    return result;
}

static Value frame_native_eval_call(AstExpr *expr) {
    size_t argc = expr->as.call.args.count;
    Value args[3] = { value_null(), value_null(), value_null() };
    size_t want = CALL_IS(expr, group) ? 1 : CALL_IS(expr, order_by) ? 3 : 2;
    if (argc != want) {
        raise_fmt(1003, "frame", "_frame.%s takes %zu argument%s", expr->as.call.name, want,
                  want == 1 ? "" : "s");
        return value_null();
    }
    for (size_t i = 0; i < argc; i++) {
        args[i] = eval_expr(expr->as.call.args.items[i]);
        if (error_action_pending()) {
            for (size_t k = 0; k <= i; k++) {
                value_free(args[k]);
            }
            return value_null();
        }
    }
    if (CALL_IS(expr, group)) {
        return frame_native_group(args[0]);
    }
    if (CALL_IS(expr, take)) {
        return frame_native_take(args[0], args[1]);
    }
    if (CALL_IS(expr, join_index)) {
        return frame_native_join_index(args[0], args[1]);
    }
    if (CALL_IS(expr, order_by)) {
        return frame_native_order_by(args[0], args[1], args[2]);
    }
    if (CALL_IS(expr, order)) {
        return frame_native_order(args[0], args[1]);
    }
    value_free(args[0]);
    value_free(args[1]);
    value_free(args[2]);
    char message[200];
    module_unknown_verb(message, sizeof message, "_frame", expr->as.call.name);
    raise_fmt(1003, "frame", "%s", message);
    return value_null();
}
