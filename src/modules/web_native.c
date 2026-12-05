/* --- a server handler's arguments and answer (docs/web_openapi_console_design.md §3.1) ---
 *
 * stdlib/web.bas's internals for a handler written with locks, the way a
 * function is:
 *
 *   get "/invoices/{id}"( req, id:number, limit:number = 50 ):invoice
 *   post "/invoices"( req, body:invoice_in ):invoice
 *
 * Each parameter after the request is filled by the server -- a name the
 * path captures from the path, `body` from the request's JSON body, any other
 * from the query string -- and converted by its lock, the same lock_convert a
 * function's argument goes through, so a handler converts exactly as a
 * function does. What does not convert is a 400 naming the field, and the
 * handler never runs. A body is held to the published schema, not only to
 * what the lock converts: an unknown field and a missing one with no default
 * are refused (the lock would warn and carry on), since the API declared its
 * body and a client sending another one should hear so.
 *
 * What the handler returns converts into its declared type and is written as
 * the JSON its schema describes (json_schema's mapping: a date "2026-12-01",
 * money a decimal string, a datetime RFC 3339 in UTC). A value that does not
 * is the program's fault, a 500, said on stderr by web.bas.
 *
 *   _web.call(handler, req)    { ok: true, value } having run the handler, or
 *                              { ok: false, problem: { status, title, detail,
 *                              field, code } } without running it; a raise in
 *                              the handler propagates
 *   _web.encode(handler, v)    { ok: true, text } or { ok: false, reason }
 *   _web.title(status, 0)      the status's own name, "Not Found"
 *   _web.describe(handler, 0)  what the route declares, for the OpenAPI
 *                              document: { parameters, body, answers, raises,
 *                              source, line }
 *   _web.exists(fn, 0)         whether the function a value names is declared
 *   _web.raised(handler, n)    whether the document lists status n, said
 *                              once on stderr when it does not
 *
 * The `_` says they are not promised. #included by src/eval.c after the
 * shapes, whose fields it reads. */

typedef struct {
    int status;
    const char *code;
    char field[256];
    char detail[700];
} WebProblem;

static Value web_problem_value(const WebProblem *p) {
    Value out = value_record(NULL, 0);
    record_set(&out, "status", value_number_exact(p->status));
    record_set(&out, "title", value_string(webserver_reason(p->status)));
    record_set(&out, "detail", value_string(p->detail));
    if (p->field[0]) {
        record_set(&out, "field", value_string(p->field));
    }
    record_set(&out, "code", value_string(p->code));
    return out;
}

static int web_refuse(WebProblem *p, const char *code, const char *field, const char *fmt, ...) {
    p->status = 400;
    p->code = code;
    snprintf(p->field, sizeof p->field, "%s", field);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->detail, sizeof p->detail, fmt, ap);
    va_end(ap);
    return 0;
}

/* Convert by a lock, the refusal's cause alone in why. Takes ownership. */
static int web_convert(const TypeLock *lock, Value v, Value *out, char *why, size_t cap) {
    int before = error_generation;
    lock_refuse_cause_only = 1;
    Value r = lock_convert(lock, "value", v);
    lock_refuse_cause_only = 0;
    if (error_generation != before) {
        snprintf(why, cap, "%s", current_error.message ? current_error.message
                                                        : "it does not convert");
        raise_in_flight = 0;
        error_clear_state();
        error_generation = before;
        value_free(r);
        return 0;
    }
    *out = r;
    return 1;
}

static const char *web_kind_phrase(const Value *v) {
    switch (v->kind) {
    case VALUE_NULL: return "null";
    case VALUE_ARRAY: return "an array";
    case VALUE_RECORD: return "an object";
    case VALUE_STRING: return "text";
    case VALUE_NUMBER: return "a number";
    case VALUE_BOOL: return "a boolean";
    default: return "not JSON";
    }
}

/* The schema's patterns, compiled once each: a handful of kinds, so a short
 * list is the whole cache, and what it holds lives as long as the run. */
static int web_pattern_matches(const char *pattern, const char *text, size_t len) {
    static struct { char *pattern; RegexValue *re; } cache[32];
    static size_t cached = 0;
    RegexValue *re = NULL;
    for (size_t i = 0; i < cached; i++) {
        if (strcmp(cache[i].pattern, pattern) == 0) {
            re = cache[i].re;
        }
    }
    if (!re) {
        re = regex_compile(pattern, strlen(pattern), "", 0);
        if (!re) {
            return 0;
        }
        if (cached < sizeof cache / sizeof cache[0]) {
            cache[cached].pattern = copy_string(pattern);
            cache[cached++].re = re;
        }
    }
    int hit = regex_matches_anywhere(re, text, len) > 0;
    if (cached == sizeof cache / sizeof cache[0] && cache[cached - 1].re != re) {
        regex_release(re);
    }
    return hit;
}

static const char *web_written_as(const TypeLock *lock) {
    switch (lock->kind) {
    case LOCK_DATE: return "a date, written 2026-12-01";
    case LOCK_DATETIME: return "a date and time, written 2026-12-01T14:02:11Z or with an offset such as +05:00";
    case LOCK_TIME: return "a time of day, written 14:02 or 14:02:11";
    case LOCK_DURATION: return "a duration, written as \"2 days 3 hours\" is";
    case LOCK_MONEY: return "an amount, a decimal such as \"12.50\" within the currency's places";
    default: return "written as its schema says";
    }
}

/* A JSON value held to its lock's schema (lock_json_schema, the one
 * json_schema publishes): its JSON type (stage 1), then, once the lock has
 * converted it, its pattern (stage 2). What the schema
 * admits the lock then converts; what it refuses is refused here, though the
 * lock alone would convert some of it ("12" into a number). */
static int web_schema_check(const TypeLock *lock, const Value *v, const char *where, WebProblem *p,
                            int stage) {
    Value spec = lock_json_schema(lock);
    const RecordField *t = record_find_const_n(&spec, "type", 4);
    const RecordField *pat = record_find_const_n(&spec, "pattern", 7);
    const char *type = t ? t->value->as.string : "string";
    int ok = 1;
    if (stage == 2) {
        /* the pattern, once the value has converted: a refusal the lock words
           itself ("a month is 1 to 12") says more than "not written as" */
    } else if (strcmp(type, "number") == 0) {
        ok = v->kind == VALUE_NUMBER && isfinite(v->as.num.value);
    } else if (strcmp(type, "boolean") == 0) {
        ok = v->kind == VALUE_BOOL;
    } else if (strcmp(type, "array") == 0) {
        ok = v->kind == VALUE_ARRAY;
        for (size_t i = 0; ok && i < v->as.array.store->count; i++) {
            ok = v->as.array.store->items[i].kind == VALUE_NUMBER;
        }
        if (ok) {
            size_t n = v->as.array.store->count;
            ok = n >= 1 && (!lock->dimension || n == lock->dimension);
        }
    } else {
        ok = v->kind == VALUE_STRING;
    }
    if (!ok) {
        const char *want = strcmp(type, "array") == 0 ? "an array of numbers" : type;
        if (strcmp(type, "array") == 0 && lock->dimension) {
            web_refuse(p, "INVALID_FIELD", where, "%s is %s, and its type is %s, %zu of them",
                       where, web_kind_phrase(v), want, lock->dimension);
        } else {
            web_refuse(p, "INVALID_FIELD", where, "%s is %s, and its type is %s", where,
                       web_kind_phrase(v), want);
        }
        value_free(spec);
        return 0;
    }
    if (stage == 2 && pat && pat->value->kind == VALUE_STRING && v->kind == VALUE_STRING) {
        size_t len = string_length(v->as.string);
        if (!web_pattern_matches(pat->value->as.string, v->as.string, len)) {
            web_refuse(p, "INVALID_FIELD", where, "%s: \"%.60s\" is not %s", where,
                       v->as.string, web_written_as(lock));
            value_free(spec);
            return 0;
        }
    }
    value_free(spec);
    return 1;
}

static int web_check_shape(const struct GbShape *shape, const Value *v, const char *where,
                           WebProblem *p, int depth);

/* One field of a request's body, held to its shape field. */
static int web_check_field(const GbShapeField *f, const Value *v, const char *where,
                           WebProblem *p, int depth) {
    if (f->kind == SHAPE_FIELD_UNTYPED) {
        return 1;
    }
    if (v->kind == VALUE_NULL || v->kind == VALUE_UNKNOWN) {
        return web_refuse(p, "INVALID_FIELD", where, "%s is null, and its type is %s", where,
                          f->kind == SHAPE_FIELD_SHAPED ? f->shape->name : lock_word(&f->lock));
    }
    if (f->kind == SHAPE_FIELD_SHAPED) {
        return web_check_shape(f->shape, v, where, p, depth + 1);
    }
    if (!web_schema_check(&f->lock, v, where, p, 1)) {
        return 0;
    }
    char why[600];
    Value out;
    if (!web_convert(&f->lock, value_copy(*v), &out, why, sizeof why)) {
        return web_refuse(p, "INVALID_FIELD", where, "%s: %s", where, why);
    }
    value_free(out);
    return web_schema_check(&f->lock, v, where, p, 2);
}

/* A body is the object its shape's schema describes: every field without a
 * default present, each converting. A field the shape does not declare is
 * passed over here and dropped by web_drop_unknown (docs/compatibility_1_0.md
 * §5.2 question 8, ruled 2026-12-03): it was refused, 400 UNKNOWN_FIELD, so a
 * client one field newer broke every older server. The published schema says
 * so (additionalProperties true on a body's objects, web_open_bodies). */
static int web_check_shape(const struct GbShape *shape, const Value *v, const char *where,
                           WebProblem *p, int depth) {
    if (depth > 64) {
        return web_refuse(p, "INVALID_FIELD", where, "%s nests objects more than 64 deep", where);
    }
    if (v->kind != VALUE_RECORD) {
        return web_refuse(p, "INVALID_FIELD", where, "%s is %s, and it must be an object (%s)",
                          where, web_kind_phrase(v), shape->name);
    }
    char at[300];
    for (size_t i = 0; i < v->as.record.count; i++) {
        const char *name = v->as.record.fields[i].name;
        size_t len = string_length(name);
        if (!shape_field_find(shape, name, len)) {
            continue;   /* dropped after the check, said once (web_drop_unknown) */
        }
    }
    for (size_t i = 0; i < shape->count; i++) {
        const GbShapeField *f = &shape->fields[i];
        const RecordField *got = record_find_const_n(v, f->name, strlen(f->name));
        snprintf(at, sizeof at, "%s.%s", where, f->name);
        if (!got) {
            if (f->has_default) {
                continue;
            }
            return web_refuse(p, "MISSING_FIELD", at, "%s is required", at);
        }
        if (!web_check_field(f, got->value, at, p, depth)) {
            return 0;
        }
    }
    return 1;
}

/* The body as its shape sees it: a copy holding only the fields the shape
 * declares, nested shapes alike, each field dropped said once as 2126 at the
 * handler's own line -- the route and the field named, since the person
 * reading a server's log needs to know which client sent what -- rather than
 * by shape_convert inside web.bas. Called once web_check_shape has passed. */
static Value web_drop_unknown(const struct GbShape *shape, Value v, const char *where,
                              const AstServerItem *item, int depth) {
    if (v.kind != VALUE_RECORD || depth > 64) {
        return v;
    }
    Value out = value_record(NULL, 0);
    char at[300];
    for (size_t i = 0; i < v.as.record.count; i++) {
        const char *name = v.as.record.fields[i].name;
        size_t len = string_length(name);
        const GbShapeField *f = shape_field_find(shape, name, len);
        snprintf(at, sizeof at, "%s.%.*s", where, (int)(len > 100 ? 100 : len), name);
        if (!f) {
            char verb[16];
            size_t k = 0;
            for (; item->word && item->word[k] && k + 1 < sizeof verb; k++) {
                verb[k] = (char)toupper((unsigned char)item->word[k]);
            }
            verb[k] = '\0';
            char message[600];
            snprintf(message, sizeof message,
                     "%s %s: %s is not a field of %s, so it was dropped (a request body may carry "
                     "fields its shape does not name, and the published schema says so)",
                     verb, item->path ? item->path : "", at, shape->name);
            char *held = current_import_path;
            const AstStmt *fn = item->fn_stmt;
            /* the handler's file: a library's carries its path, the program's
               none, and "" names the root (runtime_error_path) */
            current_import_path = fn && fn->as.function.source_path ? fn->as.function.source_path : "";
            warn_key_message = message;
            runtime_warn_at(message, 2126, "web", value_null(), item->line, item->column);
            warn_key_message = NULL;
            current_import_path = held;
            continue;
        }
        Value field = value_copy(*v.as.record.fields[i].value);
        if (f->kind == SHAPE_FIELD_SHAPED) {
            field = web_drop_unknown(f->shape, field, at, item, depth + 1);
        }
        record_set(&out, f->name, field);
    }
    value_free(v);
    return out;
}


/* One argument: its value from where the request carries it, checked, then
 * converted by its lock. *out owned on success. */
static int web_argument(const AstServerItem *item, size_t i, Value *req, Value *out,
                        WebProblem *p) {
    const char *name = item->params.items[i];
    TypeLock lock;
    int locked = item->params.locks && item->params.locks[i].name &&
                 type_lock_resolve(item->params.locks[i], &lock);
    Value got;
    int have = 0;
    int is_body = 0;
    const char *from = "query";
    {
        size_t n = strlen(name);
        for (const char *c = item->path ? strchr(item->path, '{') : NULL; c; c = strchr(c + 1, '{')) {
            if (strncmp(c + 1, name, n) == 0 && (c[1 + n] == '}' || strncmp(c + 1 + n, "...}", 4) == 0)) {
                from = "params";
            }
        }
    }
    if (strcmp(from, "query") == 0 && strcmp(name, "body") == 0) {
        is_body = 1;
        RecordField *json = record_find(req, "json");
        RecordField *body = record_find(req, "body");
        if (json) {
            got = value_copy(*json->value);
            have = 1;
        } else if (body && body->value->kind == VALUE_STRING &&
                   string_length(body->value->as.string) > 0) {
            const char *text = body->value->as.string;
            if (memchr(text, '\0', string_length(text)) || !webserver_decode_json(text, &got)) {
                return web_refuse(p, "INVALID_FIELD", "body", "the body is not JSON");
            }
            have = 1;
        }
    } else {
        RecordField *rec = record_find(req, from);
        if (rec && rec->value->kind == VALUE_RECORD) {
            RecordField *f = record_find(rec->value, name);
            if (f) {
                got = value_copy(*f->value);
                have = 1;
            }
        }
    }
    if (!have) {
        AstExpr *fallback = item->params.defaults ? item->params.defaults[i] : NULL;
        if (!fallback) {
            if (is_body) {
                return web_refuse(p, "MISSING_FIELD", "body", "the body is required");
            }
            return web_refuse(p, "MISSING_FIELD", name, "%s is required", name);
        }
        got = eval_expr(fallback);
    }
    if (!locked) {
        *out = got;
        return 1;
    }
    if (lock.kind == LOCK_SHAPE) {
        if (!web_check_shape(lock.shape, &got, is_body ? "body" : name, p, 0)) {
            value_free(got);
            return 0;
        }
        got = web_drop_unknown(lock.shape, got, is_body ? "body" : name, item, 0);
        if (error_action_pending()) {
            value_free(got);
            return 0;
        }
    } else if (got.kind == VALUE_NULL || got.kind == VALUE_UNKNOWN) {
        value_free(got);
        return web_refuse(p, "INVALID_FIELD", name, "%s is null, and its type is %s", name,
                          lock_word(&lock));
    } else if (is_body && !web_schema_check(&lock, &got, "body", p, 1)) {
        value_free(got);
        return 0;
    }
    Value seen = is_body && lock.kind != LOCK_SHAPE ? value_copy(got) : value_null();
    char why[600];
    if (!web_convert(&lock, got, out, why, sizeof why)) {
        value_free(seen);
        return web_refuse(p, "INVALID_FIELD", is_body ? "body" : name, "%s: %s",
                          is_body ? "body" : name, why);
    }
    if (is_body && lock.kind != LOCK_SHAPE && !web_schema_check(&lock, &seen, "body", p, 2)) {
        value_free(seen);
        value_free(*out);
        return 0;
    }
    value_free(seen);
    return 1;
}

static const AstServerItem *web_handler_item(const Value *handler, const char *verb) {
    if (handler->kind == VALUE_FUNCTION) {
        FunctionDef *fn = function_value_resolve(handler->as.function.library, handler->as.function.name);
        if (fn && fn->stmt->as.function.server_item) {
            return fn->stmt->as.function.server_item;
        }
    }
    raise_fmt(1003, "web", "_web.%s expects a server block's handler", verb);
    return NULL;
}

static Value web_native_call(Value handler, Value req) {
    const AstServerItem *item = web_handler_item(&handler, "call");
    if (!item || req.kind != VALUE_RECORD) {
        if (item) {
            raise_fmt(1003, "web", "_web.call expects the request record");
        }
        value_free(handler);
        value_free(req);
        return value_null();
    }
    size_t n = item->params.count;
    Value *args = malloc(sizeof(Value) * (n ? n : 1));
    if (!args) {
        abort();
    }
    WebProblem problem = { 0 };
    for (size_t i = 1; i < n; i++) {
        if (!web_argument(item, i, &req, &args[i], &problem)) {
            for (size_t k = 1; k < i; k++) {
                value_free(args[k]);
            }
            free(args);
            value_free(handler);
            value_free(req);
            if (error_action_pending()) {
                return value_null();
            }
            Value out = value_record(NULL, 0);
            record_set(&out, "ok", value_bool(0));
            record_set(&out, "problem", web_problem_value(&problem));
            return out;
        }
    }
    args[0] = req;
    Value answer = invoke_function(item->fn_stmt, args, n, NULL);
    value_free(handler);
    if (error_action_pending()) {
        value_free(answer);
        return value_null();
    }
    Value out = value_record(NULL, 0);
    record_set(&out, "ok", value_bool(1));
    record_set(&out, "value", answer);
    return out;
}

/* --- the answer, as its schema describes it ---------------------------------- */

static int web_json_value(StringBuilder *b, const Value *v, char *why, size_t cap, int depth);

static void web_json_text(StringBuilder *b, const char *text) {
    encode_string_literal(b, text, strlen(text));
}

/* A typed value already converted, written as json_schema says its kind is. */
static int web_json_typed(StringBuilder *b, const Value *v, char *why, size_t cap) {
    char buf[96];
    switch (v->kind) {
    case VALUE_DATETIME: {
        const DateTime *dt = &v->as.datetime;
        if (!dt->time_only && (dt->year < 0 || dt->year > 9999)) {
            snprintf(why, cap, "the year %d has no four-digit form", dt->year);
            return 0;
        }
        if (dt->time_only) {
            snprintf(buf, sizeof buf, "%02d:%02d:%02d", dt->hour, dt->minute, dt->second);
        } else if (dt->precision <= PREC_DAY) {
            snprintf(buf, sizeof buf, "%04d-%02d-%02d", dt->year, dt->month, dt->day);
        } else {
            snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", dt->year, dt->month,
                     dt->day, dt->hour, dt->minute, dt->second);
        }
        web_json_text(b, buf);
        return 1;
    }
    case VALUE_MONEY:
        money_render_exact(v->as.money, buf, sizeof buf);
        web_json_text(b, buf);
        return 1;
    case VALUE_DURATION: {
        const Duration *d = &v->as.duration;
        int parts[] = { d->years, d->months, d->weeks, d->days, d->hours, d->minutes, d->seconds };
        for (size_t k = 0; k < sizeof parts / sizeof parts[0]; k++) {
            if (parts[k] > 999999999 || parts[k] < -999999999) {
                snprintf(why, cap, "a duration's part %d has more than nine digits", parts[k]);
                return 0;
            }
        }
        Value text = builtin_string_value(value_copy(*v));
        web_json_text(b, text.kind == VALUE_STRING ? text.as.string : "");
        value_free(text);
        return 1;
    }
    case VALUE_FILE: case VALUE_DIR: {
        Value text = builtin_string_value(value_copy(*v));
        web_json_text(b, text.kind == VALUE_STRING ? text.as.string : "");
        value_free(text);
        return 1;
    }
    default:
        return web_json_value(b, v, why, cap, 0);
    }
}

/* An untyped value: JSON's own kinds as json_encode writes them, a typed one
 * as its kind's schema would. */
static int web_json_value(StringBuilder *b, const Value *v, char *why, size_t cap, int depth) {
    if (depth > 256) {
        snprintf(why, cap, "it nests more than 256 deep");
        return 0;
    }
    switch (v->kind) {
    case VALUE_NULL: case VALUE_UNKNOWN:
        sb_append_text(b, "null");
        return 1;
    case VALUE_NUMBER:
        if (!isfinite(v->as.num.value)) {
            snprintf(why, cap, "%s is not a number JSON can hold",
                     isnan(v->as.num.value) ? "NaN" : "infinity");
            return 0;
        }
        /* fall through */
    case VALUE_BOOL: case VALUE_STRING: case VALUE_VECTOR: {
        int before = error_generation;
        if (!encode_value_to_builder(b, *v, RENDER_JSON) || error_generation != before) {
            snprintf(why, cap, "%s", current_error.message ? current_error.message
                                                            : "it has no JSON form");
            raise_in_flight = 0;
            error_clear_state();
            error_generation = before;
            return 0;
        }
        return 1;
    }
    case VALUE_DATETIME: case VALUE_MONEY: case VALUE_DURATION: case VALUE_FILE: case VALUE_DIR:
        return web_json_typed(b, v, why, cap);
    case VALUE_ARRAY:
        sb_append_char(b, '[');
        for (size_t i = 0; i < v->as.array.store->count; i++) {
            if (i) {
                sb_append_char(b, ',');
            }
            if (!web_json_value(b, &v->as.array.store->items[i], why, cap, depth + 1)) {
                return 0;
            }
        }
        sb_append_char(b, ']');
        return 1;
    case VALUE_RECORD:
        sb_append_char(b, '{');
        for (size_t i = 0; i < v->as.record.count; i++) {
            if (i) {
                sb_append_char(b, ',');
            }
            const char *name = v->as.record.fields[i].name;
            encode_string_literal(b, name, string_length(name));
            sb_append_char(b, ':');
            if (!web_json_value(b, v->as.record.fields[i].value, why, cap, depth + 1)) {
                return 0;
            }
        }
        sb_append_char(b, '}');
        return 1;
    default:
        snprintf(why, cap, "%s has no JSON form", value_kind_name(v->kind));
        return 0;
    }
}

static int web_json_shape(StringBuilder *b, const struct GbShape *shape, const Value *v,
                          const char *where, char *why, size_t cap, int depth);

/* One value by a shape field or a lock: converted, then written. */
static int web_json_by(StringBuilder *b, const TypeLock *lock, const struct GbShape *shape,
                       const Value *v, const char *where, char *why, size_t cap, int depth) {
    if (shape) {
        return web_json_shape(b, shape, v, where, why, cap, depth + 1);
    }
    if (!lock) {
        return web_json_value(b, v, why, cap, depth);
    }
    char cause[600];
    Value c;
    if (!web_convert(lock, value_copy(*v), &c, cause, sizeof cause)) {
        snprintf(why, cap, "%s: %s", where, cause);
        return 0;
    }
    char inner[600];
    int ok = web_json_typed(b, &c, inner, sizeof inner);
    value_free(c);
    if (!ok) {
        snprintf(why, cap, "%s: %s", where, inner);
    }
    return ok;
}

static int web_json_shape(StringBuilder *b, const struct GbShape *shape, const Value *v,
                          const char *where, char *why, size_t cap, int depth) {
    if (depth > 64) {
        snprintf(why, cap, "%s nests shapes more than 64 deep", where);
        return 0;
    }
    if (v->kind != VALUE_RECORD) {
        snprintf(why, cap, "%s is %s %s, not a record of %s", where,
                 strchr("aeiou", value_kind_name(v->kind)[0]) ? "an" : "a",
                 value_kind_name(v->kind), shape->name);
        return 0;
    }
    sb_append_char(b, '{');
    int first = 1;
    char at[300];
    for (size_t i = 0; i < shape->count; i++) {
        const GbShapeField *f = &shape->fields[i];
        const RecordField *got = record_find_const_n(v, f->name, strlen(f->name));
        if (!got && f->has_default) {
            /* as converting into the shape would: the field's default */
            got = record_find_const_n(&shape->proto, f->name, strlen(f->name));
        }
        snprintf(at, sizeof at, "%s.%s", where, f->name);
        int absent = !got || got->value->kind == VALUE_NULL || got->value->kind == VALUE_UNKNOWN;
        if (absent && f->kind != SHAPE_FIELD_UNTYPED) {
            if (!f->has_default) {
                snprintf(why, cap, "%s is %s, which the published schema requires", at,
                         got ? (got->value->kind == VALUE_NULL ? "nothing" : "unknown")
                             : "missing");
                return 0;
            }
            continue;   /* not required: left out, never written as null */
        }
        if (!first) {
            sb_append_char(b, ',');
        }
        first = 0;
        web_json_text(b, f->name);
        sb_append_char(b, ':');
        if (!got) {
            sb_append_text(b, "null");
            continue;
        }
        if (!web_json_by(b, f->kind == SHAPE_FIELD_TYPED ? &f->lock : NULL,
                         f->kind == SHAPE_FIELD_SHAPED ? f->shape : NULL, got->value, at, why,
                         cap, depth)) {
            return 0;
        }
    }
    sb_append_char(b, '}');
    return 1;
}

static Value web_native_encode(Value handler, Value v) {
    const AstServerItem *item = web_handler_item(&handler, "encode");
    value_free(handler);
    if (!item) {
        value_free(v);
        return value_null();
    }
    char why[1000];
    why[0] = '\0';
    StringBuilder b;
    sb_init(&b);
    TypeLock lock;
    int ok;
    if (!item->returns.name || !type_lock_resolve(item->returns, &lock)) {
        snprintf(why, sizeof why, "it declares no type to answer");
        ok = 0;
    } else if (v.kind == VALUE_NULL || v.kind == VALUE_UNKNOWN) {
        snprintf(why, sizeof why, "it answers %s and returned %s", lock_word(&lock),
                 v.kind == VALUE_NULL ? "nothing" : "unknown");
        ok = 0;
    } else {
        char said[800];
        ok = web_json_by(&b, lock.kind == LOCK_SHAPE ? NULL : &lock,
                         lock.kind == LOCK_SHAPE ? lock.shape : NULL, &v, lock_word(&lock), said,
                         sizeof said, 0);
        if (!ok) {
            snprintf(why, sizeof why, "it answers %s, and %s", lock_word(&lock), said);
        }
    }
    value_free(v);
    Value out = value_record(NULL, 0);
    record_set(&out, "ok", value_bool(ok));
    if (ok) {
        char *text = sb_take(&b);
        record_set(&out, "text", value_string(text));
        free(text);
    } else {
        free(b.items);
        record_set(&out, "reason", value_string(why));
    }
    return out;
}

/* --- what a route declares, for the OpenAPI document -------------------------- */

/* A lock's schema, and the shape it names ("" for none): a shape's is
 * json_schema's, which web.bas files under components.schemas by that name. */
static Value web_lock_schema(const TypeLock *lock, const char **shape_name) {
    *shape_name = "";
    if (lock->kind == LOCK_SHAPE) {
        const struct GbShape *seen[64];
        *shape_name = lock->shape->name;
        return shape_json_schema(lock->shape, seen, 0);
    }
    return lock_json_schema(lock);
}

/* A schema a REQUEST is held to, opened: every object in it admits fields it
 * does not name (additionalProperties true), since the server drops them
 * (web_drop_unknown) rather than refusing. An answer's stays closed: the
 * server writes exactly its shape. */
static void web_open_bodies(Value *schema, int depth) {
    if (schema->kind != VALUE_RECORD || depth > 64) {
        return;
    }
    if (record_find(schema, "additionalProperties")) {
        record_set(schema, "additionalProperties", value_bool(1));
    }
    RecordField *props = record_find(schema, "properties");
    if (props && props->value->kind == VALUE_RECORD) {
        for (size_t i = 0; i < props->value->as.record.count; i++) {
            web_open_bodies(props->value->as.record.fields[i].value, depth + 1);
        }
    }
}

static Value web_described(Value schema, const char *shape) {
    Value d = value_record(NULL, 0);
    record_set(&d, "schema", schema);
    record_set(&d, "shape", value_string(shape));
    return d;
}

/* THE STATUSES A HANDLER ANSWERS OF ITS OWN (§6 ruling 3, as Matthew settled
 * it 2026-12-01): every `web.problem(N, ...)` written in its body with a
 * literal N. One raised from a helper, or computed, is not seen here; it is
 * answered all the same and warned of once (_web.raised). */
typedef struct {
    long status[32];
    size_t n;
} WebRaised;

static void web_raised_call(const AstExpr *call, void *ctx) {
    WebRaised *r = ctx;
    if (!call->as.call.library || strcmp(call->as.call.library, "web") != 0 ||
        strcmp(call->as.call.name, "problem") != 0 || call->as.call.args.count < 1) {
        return;
    }
    const AstExpr *a = call->as.call.args.items[0];
    if (a->kind != AST_EXPR_NUMBER || !a->as.num.is_exact || a->as.num.exact < 400 ||
        a->as.num.exact > 599) {
        return;
    }
    for (size_t i = 0; i < r->n; i++) {
        if (r->status[i] == a->as.num.exact) {
            return;
        }
    }
    if (r->n < sizeof r->status / sizeof r->status[0]) {
        size_t at = r->n++;
        while (at > 0 && r->status[at - 1] > a->as.num.exact) {
            r->status[at] = r->status[at - 1];
            at--;
        }
        r->status[at] = a->as.num.exact;
    }
}

static void web_raised_of(const AstServerItem *item, WebRaised *r) {
    r->n = 0;
    DeadScan scan;
    memset(&scan, 0, sizeof scan);
    scan.name = "";
    scan.on_call = web_raised_call;
    scan.call_ctx = r;
    dead_scan_list(item->body, &scan);
}

/* Does the route's document list this status? 400 where a request converts,
 * 500 where an answer is declared, and what the body raises literally. */
static int web_status_listed(const AstServerItem *item, long status) {
    if (status == 400 && item->params.count > 1) {
        return 1;
    }
    if (status == 500 && item->returns.name) {
        return 1;
    }
    WebRaised r;
    web_raised_of(item, &r);
    for (size_t i = 0; i < r.n; i++) {
        if (r.status[i] == status) {
            return 1;
        }
    }
    return 0;
}

/* _web.raised(handler, status): a handler answered `status` by web.problem.
 * When its document does not list it, say so on stderr, once a route and
 * status for the run, so the document's drift is seen. Answers whether it
 * was listed. */
static Value web_native_raised(Value handler, Value status_v) {
    const AstServerItem *item = web_handler_item(&handler, "raised");
    value_free(handler);
    int status = 0;
    webserver_integer(status_v, &status);
    value_free(status_v);
    if (!item) {
        return value_null();
    }
    if (web_status_listed(item, status)) {
        return value_bool(1);
    }
    static struct { const AstServerItem *item; int status; } said[256];
    static size_t said_n = 0;
    for (size_t i = 0; i < said_n; i++) {
        if (said[i].item == item && said[i].status == status) {
            return value_bool(0);
        }
    }
    if (said_n < sizeof said / sizeof said[0]) {
        said[said_n].item = item;
        said[said_n++].status = status;
    }
    fprintf(stderr,
            "web: %s \"%s\" (line %d) answered %d, which its OpenAPI document does not list: "
            "a status is listed when the handler itself raises web.problem(%d, ...)\n",
            item->word, item->path ? item->path : "", item->line, status, status);
    return value_bool(0);
}

/* { parameters: [{ name, in, required, schema, shape }], body, answers,
 *   source, line }: body and answers { schema, shape } or nothing. */
static Value web_native_describe(Value handler) {
    const AstServerItem *item = web_handler_item(&handler, "describe");
    FunctionDef *fn = item ? function_value_resolve(handler.as.function.library,
                                              handler.as.function.name) : NULL;
    value_free(handler);
    if (!item) {
        return value_null();
    }
    Value params = value_array(NULL, 0);
    Value body = value_null();
    for (size_t i = 1; i < item->params.count; i++) {
        const char *name = item->params.items[i];
        TypeLock lock;
        int locked = item->params.locks && item->params.locks[i].name &&
                     type_lock_resolve(item->params.locks[i], &lock);
        const char *shape = "";
        Value schema;
        if (locked) {
            schema = web_lock_schema(&lock, &shape);
            if (error_action_pending()) {
                value_free(params);
                value_free(body);
                return value_null();
            }
            web_open_bodies(&schema, 0);
        } else {
            schema = value_record(NULL, 0);
            record_set(&schema, "type", value_string("string"));
        }
        int in_path = 0;
        size_t n = strlen(name);
        for (const char *c = item->path ? strchr(item->path, '{') : NULL; c; c = strchr(c + 1, '{')) {
            if (strncmp(c + 1, name, n) == 0 && (c[1 + n] == '}' || strncmp(c + 1 + n, "...}", 4) == 0)) {
                in_path = 1;
            }
        }
        if (!in_path && strcmp(name, "body") == 0) {
            value_free(body);
            body = web_described(schema, shape);
            continue;
        }
        AstExpr *fallback = item->params.defaults ? item->params.defaults[i] : NULL;
        if (fallback && schema.kind == VALUE_RECORD) {
            Value d = eval_expr(fallback);
            if (d.kind == VALUE_NUMBER || d.kind == VALUE_STRING || d.kind == VALUE_BOOL) {
                record_set(&schema, "default", d);
            } else {
                value_free(d);
            }
        }
        Value p = web_described(schema, shape);
        record_set(&p, "name", value_string(name));
        record_set(&p, "in", value_string(in_path ? "path" : "query"));
        record_set(&p, "required", value_bool(in_path || !fallback));
        params = append_to_array_value(params, p, 0);
    }
    Value answers = value_null();
    if (item->returns.name) {
        TypeLock lock;
        if (type_lock_resolve(item->returns, &lock)) {
            const char *shape = "";
            Value schema = web_lock_schema(&lock, &shape);
            if (error_action_pending()) {
                value_free(params);
                value_free(body);
                return value_null();
            }
            answers = web_described(schema, shape);
        }
    }
    WebRaised raised;
    web_raised_of(item, &raised);
    Value statuses = value_array(NULL, 0);
    for (size_t i = 0; i < raised.n; i++) {
        statuses = append_to_array_value(statuses, value_number_exact(raised.status[i]), 0);
    }
    Value out = value_record(NULL, 0);
    record_set(&out, "parameters", params);
    record_set(&out, "body", body);
    record_set(&out, "answers", answers);
    record_set(&out, "raises", statuses);
    /* a library's handler carries its file; the program's own, none (the
       root's, as a trace says) */
    const char *source = fn && fn->stmt->as.function.source_path ? fn->stmt->as.function.source_path
                       : root_source_path;
    record_set(&out, "source", value_string(source ? source : ""));
    record_set(&out, "line", value_number_exact(item->line));
    return out;
}

static Value web_native_eval_call(AstExpr *expr) {
    size_t argc = expr->as.call.args.count;
    if (argc != 2) {
        raise_fmt(1003, "web", "_web.%s takes 2 arguments", expr->as.call.name);
        return value_null();
    }
    Value a = eval_expr(expr->as.call.args.items[0]);
    if (error_action_pending()) {
        value_free(a);
        return value_null();
    }
    Value b = eval_expr(expr->as.call.args.items[1]);
    if (error_action_pending()) {
        value_free(a);
        value_free(b);
        return value_null();
    }
    if (CALL_IS(expr, call)) {
        return web_native_call(a, b);
    }
    if (CALL_IS(expr, encode)) {
        return web_native_encode(a, b);
    }
    if (CALL_IS(expr, exists)) {
        /* is the function a value names declared? (error_page: fn, checked
           when the server starts) */
        int known = a.kind == VALUE_FUNCTION &&
                    function_value_resolve(a.as.function.library, a.as.function.name) != NULL;
        value_free(a);
        value_free(b);
        return value_bool(known);
    }
    if (CALL_IS(expr, home)) {
        /* the directory of the file declaring a function: web.bas finds the
           Swagger UI it ships beside itself (web/swagger-ui/), from the tree
           or installed */
        FunctionDef *fn = a.kind == VALUE_FUNCTION
                        ? function_value_resolve(a.as.function.library, a.as.function.name) : NULL;
        const char *path = fn && fn->stmt->as.function.source_path
                         ? fn->stmt->as.function.source_path : root_source_path;
        value_free(a);
        value_free(b);
        if (!path || !path[0]) {
            return value_string(".");
        }
        const char *slash = strrchr(path, '/');
        return slash ? value_string_n(path, (size_t)(slash - path) + (slash == path))
                     : value_string(".");
    }
    if (CALL_IS(expr, all)) {
        /* every value a name has in a query string or a form body, in order,
           through the parser `query` and `form` use, so the two cannot decode
           apart (web.query_all, web.form_all) */
        Value out = a.kind == VALUE_STRING && b.kind == VALUE_STRING
                  ? webserver_query_all(a.as.string, b.as.string, string_length(b.as.string))
                  : value_array(NULL, 0);
        value_free(a);
        value_free(b);
        return out;
    }
    if (CALL_IS(expr, raised)) {
        return web_native_raised(a, b);
    }
    if (CALL_IS(expr, describe)) {
        value_free(b);
        return web_native_describe(a);
    }
    if (CALL_IS(expr, title)) {
        /* a status's own name, the problem's title (the second argument is
           unused, so every verb here takes two) */
        int status = 0;
        webserver_integer(a, &status);
        value_free(a);
        value_free(b);
        return value_string(webserver_reason(status));
    }
    value_free(a);
    value_free(b);
    char message[200];
    module_unknown_verb(message, sizeof message, "_web", expr->as.call.name);
    raise_fmt(1003, "web", "%s", message);
    return value_null();
}
