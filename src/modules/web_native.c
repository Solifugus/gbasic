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
    char why[600];
    Value out;
    if (!web_convert(&f->lock, value_copy(*v), &out, why, sizeof why)) {
        return web_refuse(p, "INVALID_FIELD", where, "%s: %s", where, why);
    }
    value_free(out);
    return 1;
}

/* A body is the object its shape's schema describes: no field the shape does
 * not declare, every field without a default present, each converting. */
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
            snprintf(at, sizeof at, "%s.%.*s", where, (int)(len > 100 ? 100 : len), name);
            return web_refuse(p, "UNKNOWN_FIELD", at, "%s is not a field of %s", at, shape->name);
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
    } else if (got.kind == VALUE_NULL || got.kind == VALUE_UNKNOWN) {
        value_free(got);
        return web_refuse(p, "INVALID_FIELD", name, "%s is null, and its type is %s", name,
                          lock_word(&lock));
    }
    char why[600];
    if (!web_convert(&lock, got, out, why, sizeof why)) {
        return web_refuse(p, "INVALID_FIELD", is_body ? "body" : name, "%s: %s",
                          is_body ? "body" : name, why);
    }
    return 1;
}

static const AstServerItem *web_handler_item(const Value *handler, const char *verb) {
    if (handler->kind == VALUE_FUNCTION) {
        FunctionDef *fn = function_resolve(handler->as.function.library, handler->as.function.name);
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
