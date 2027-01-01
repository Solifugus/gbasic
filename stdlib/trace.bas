' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' `trace` -- spans as values, for any program that wants to know where its
' time, tokens and money went: an agent run (docs/ai_engineering_gaps.md
' §2.9, the first consumer), a request through a server, a job across
' processes. The contract is docs/ai/FINDINGS-trace.md (agreed 2026-12-31).
'
' THERE IS NO TRACE OBJECT, and the reason is a measurement. A trace record
' threaded through open and close with its spans in an array is QUADRATIC
' under gBASIC's value semantics -- during the call the caller's variable and
' the parameter both hold the array, so the first write copies all N: 10,000
' spans 1.2 s, 30,000 15 s. And "the caller owns an array the verbs mutate"
' is impossible here, a passed array being a copy. So a span is a
' SELF-CONTAINED VALUE carrying its trace id; the parent is the span value
' the caller holds; the caller keeps its spans in its own array (100,000
' measured flat) or writes each to a sink as it closes. That the parent is
' a value you hold makes "a parent not in this trace" unrepresentable.
'
' EVERY VERB ANSWERS A NEW SPAN. `trace.close(s)` leaves the `s` the caller
' held open; `s = trace.close(s)` is the form, and a bare call draws warning
' 2101 (a result discarded), which is the one mitigation the language gives.
'
' COMPLETION IS STATED, NEVER IMPLIED. An open span's duration is unknown,
' never 0; closing twice is refused; closing a parent whose children are open
' is permitted -- there is no `finally`, so a raise caught with `on error
' goto next` leaves child spans open and the parent must still close -- and
' the export records it.
'
' PRIVACY IS ENFORCED, NOT INTENDED. Attributes are an admitted set of keys
' with scalar values of bounded length, refused by name otherwise, so a
' prompt cannot reach a trace through them; `payload` is the one explicit
' escape, and the export marks it. Metrics (token counts, cost as money) are
' numbers summed on rollup; attributes are never summed.
'
' TIME: `start`/`end` are monotonic() seconds, whose origin differs per
' process, so they compare only within one process; `started` is the wall
' clock (UTC, second resolution), for display and for cross-process order.
' Correlation across processes is W3C Trace Context: `traceparent`, `adopt`.
library trace

    ' ------------------------------------------------------------- admitted

    function attribute_keys()
        return ["model", "provider", "tool", "operation", "route", "method", "status_code",
                "index", "collection", "table", "stage", "component", "version", "outcome"]
    end function

    function kinds()
        return ["internal", "client", "server", "producer", "consumer"]
    end function

    ' `trace.attributes(record)` -> the record, checked: every key admitted
    ' (`trace.attribute_keys()`), every value text of at most 256 codepoints,
    ' a number or a boolean. Refused by name otherwise. The verbs call it;
    ' a program may, to check before it opens.
    function attributes(rec)
        _attributes(rec, "attributes")
        return rec
    end function

    function _attributes(rec, verb)
        if type(rec) != "record" then
            error "trace." + verb + ": attributes must be a record, got " + type(rec)
        end if
        ok = attribute_keys()
        for each k in keys(rec)
            if not contains(ok, k) then
                error ("trace." + verb + ": attribute '" + k + "' is not admitted; the attributes are "
                       + join(ok, ", ") + " (a value to keep whole goes in payload, explicitly)")
            end if
            v = rec[k]
            if type(v) = "string" then
                if len(v) > 256 then
                    error ("trace." + verb + ": attribute '" + k + "' is " + string(len(v))
                           + " characters; an attribute is at most 256 (a value to keep whole goes in payload)")
                end if
            else if type(v) != "number" and type(v) != "boolean" then
                error ("trace." + verb + ": attribute '" + k + "' is " + type(v)
                       + "; an attribute is text, a number or a boolean")
            end if
        end for
        return nothing
    end function

    function _metrics(rec, verb)
        if type(rec) != "record" then
            error "trace." + verb + ": metrics must be a record, got " + type(rec)
        end if
        for each k in keys(rec)
            v = rec[k]
            if type(v) != "number" and type(v) != "money" then
                error "trace." + verb + ": metric '" + k + "' is " + type(v) + "; a metric is a number or money"
            end if
        end for
        return nothing
    end function

    ' -------------------------------------------------------------- options

    function _options(given, verb, allowed)
        if is_nothing(given) then
            return {}
        end if
        if type(given) != "record" then
            error "trace." + verb + ": options must be a record, got " + type(given)
        end if
        for each k in keys(given)
            if not contains(allowed, k) then
                error "trace." + verb + ": unknown option '" + k + "'; the options are " + join(allowed, ", ")
            end if
        end for
        if has(given, "attributes") then
            _attributes(given.attributes, verb)
        end if
        if has(given, "metrics") then
            _metrics(given.metrics, verb)
        end if
        if has(given, "kind") and not contains(kinds(), given.kind) then
            error "trace." + verb + ": kind '" + string(given.kind) + "' is not one of " + join(kinds(), ", ")
        end if
        if has(given, "at") and type(given.at) != "number" then
            error "trace." + verb + ": at is a monotonic() reading, a number of seconds"
        end if
        return given
    end function

    function _now(o)
        if has(o, "at") then
            return o.at
        end if
        return monotonic()
    end function

    ' ------------------------------------------------------------------ ids

    ' Lowercase hex of n random bytes, never all zero (which the W3C spec
    ' calls invalid); the odds are 2^-64 at least, and the loop is the proof.
    function _id(n)
        h = hex_encode(random_bytes(n))
        while is_unknown(match(h, "[1-9a-f]"))
            h = hex_encode(random_bytes(n))
        end while
        return h
    end function

    function _is_span(v)
        if type(v) != "record" then
            return false
        end if
        for each f in ["trace_id", "span_id", "parent_span_id", "name", "ended", "start"]
            if not has(v, f) then
                return false
            end if
        end for
        return true
    end function

    function _span_arg(v, verb)
        if not _is_span(v) then
            error "trace." + verb + ": expected a span (what trace.begin, open or adopt answer), got " + type(v)
        end if
        return nothing
    end function

    ' ------------------------------------------------------------ the verbs

    function _make(trace_id, parent_id, name, o, sampled, parent_ended)
        if type(name) != "string" or name = "" then
            error "trace: a span's name is text"
        end if
        kind = "internal"
        if has(o, "kind") then
            kind = o.kind
        end if
        s = { trace_id: trace_id, span_id: _id(8), parent_span_id: parent_id, name: name, kind: kind,
              started: now(), start: _now(o), end: nothing, duration: unknown, ended: false,
              status: { code: "unset", message: "", truncated: false },
              attributes: {}, metrics: {}, payload: nothing,
              sampled: sampled, tracestate: "", parent_ended: parent_ended, remote: false }
        return _apply(s, o)
    end function

    ' attributes, metrics and payload from options onto a span: attributes
    ' and metrics merged key by key, a payload replaced.
    function _apply(s, o)
        if has(o, "attributes") then
            for each k in keys(o.attributes)
                s.attributes[k] = o.attributes[k]
            end for
        end if
        if has(o, "metrics") then
            for each k in keys(o.metrics)
                s.metrics[k] = o.metrics[k]
            end for
        end if
        if has(o, "payload") then
            s.payload = o.payload
        end if
        return s
    end function

    ' `trace.begin(name [, options])` -> a ROOT span: a fresh W3C trace id,
    ' no parent, open from now. Options: `kind` (internal), `attributes`,
    ' `metrics`, `payload`, `sampled` (true), `at` (a monotonic() reading to
    ' use instead of the clock's, for spans rebuilt from a record).
    function begin(name, options = nothing)
        o = _options(options, "begin", ["kind", "attributes", "metrics", "payload", "sampled", "at"])
        sampled = true
        if has(o, "sampled") then
            if type(o.sampled) != "boolean" then
                error "trace.begin: sampled is a boolean"
            end if
            sampled = o.sampled
        end if
        return _make(_id(16), nothing, name, o, sampled, false)
    end function

    ' `trace.open(parent, name [, options])` -> a child of the span VALUE
    ' `parent` (one this program opened, or one `trace.adopt` answered): the
    ' trace id and the sampled flag inherited, `parent_span_id` the parent's.
    ' A parent already ended is not refused: the child records it
    ' (`parent_ended`). Options: `kind`, `attributes`, `metrics`, `payload`,
    ' `at`.
    function open(parent, name, options = nothing)
        _span_arg(parent, "open")
        o = _options(options, "open", ["kind", "attributes", "metrics", "payload", "at"])
        return _make(parent.trace_id, parent.span_id, name, o, parent.sampled, parent.ended)
    end function

    function _open_arg(s, verb)
        _span_arg(s, verb)
        if s.remote then
            error "trace." + verb + ": a span adopted from another process is closed by the process that opened it"
        end if
        if s.ended then
            error "trace." + verb + ": span " + s.span_id + " (" + s.name + ") has already ended"
        end if
        return nothing
    end function

    ' `trace.annotate(s, options)` -> the span with `attributes` and
    ' `metrics` added key by key and `payload` set, while it is open.
    function annotate(s, options)
        _open_arg(s, "annotate")
        o = _options(options, "annotate", ["attributes", "metrics", "payload"])
        return _apply(s, o)
    end function

    ' `trace.close(s [, options])` -> the span ended now: `end`, `duration`
    ' (seconds), `ended` true, `status` ok unless `error: text` (status
    ' error with that message) or `status: "ok" | "error"` says otherwise.
    ' Options as `annotate` too, and `at`. Closing twice is refused; closing
    ' a parent whose children are open is not (the export records it).
    function close(s, options = nothing)
        _open_arg(s, "close")
        o = _options(options, "close", ["attributes", "metrics", "payload", "status", "error", "at"])
        s = _apply(s, o)
        s.end = _now(o)
        s.duration = s.end - s.start
        s.ended = true
        s.status = { code: "ok", message: "", truncated: false }
        if has(o, "status") then
            if o.status != "ok" and o.status != "error" then
                error "trace.close: status is \"ok\" or \"error\", not " + string(o.status)
            end if
            s.status.code = o.status
        end if
        if has(o, "error") then
            s.status = _status_error(string(o.error))
        end if
        return s
    end function

    ' `trace.message_limit()` -> 256: the most codepoints `status.message`
    ' keeps. A raise's message is where a payload travels in practice -- a
    ' provider's refusal quoting the prompt, a 400 body echoed back, a tool's
    ' argument in an exception -- so it is a privacy surface like attributes.
    ' It is TRUNCATED, never refused: the error path must still be able to
    ' close its span. The bound is a backstop; a call site builds the message
    ' from fields it controls (a status code, a retry count) and never passes
    ' provider text through (docs/ai/FINDINGS-trace.md §3).
    function message_limit()
        return 256
    end function

    function _status_error(msg)
        if len(msg) > message_limit() then
            return { code: "error", message: mid(msg, 0, message_limit()) + " [truncated]", truncated: true }
        end if
        return { code: "error", message: msg, truncated: false }
    end function

    ' `trace.abandon(s, reason)` -> the span ended as an error with that
    ' message: how the path that caught a raise closes its span.
    function abandon(s, reason)
        return close(s, { error: string(reason) })
    end function

    ' ---------------------------------------------------------- correlation

    ' `trace.traceparent(s)` -> the W3C header, `00-<trace_id>-<span_id>-<flags>`,
    ' flags `01` sampled and `00` not, to send with an outgoing request.
    function traceparent(s)
        _span_arg(s, "traceparent")
        flags = "00"
        if s.sampled then
            flags = "01"
        end if
        return "00-" + s.trace_id + "-" + s.span_id + "-" + flags
    end function

    ' `trace.tracestate(s)` -> the `tracestate` text adopted with the span,
    ' or "", to forward unchanged (this library never reads it).
    function tracestate(s)
        _span_arg(s, "tracestate")
        return s.tracestate
    end function

    function _adopt_failed(reason)
        return { ok: false, span: begin("trace"), reason: reason }
    end function

    ' `trace.adopt(text [, tracestate])` -> `{ ok, span, reason }`: the
    ' `traceparent` header another process sent, read as the W3C spec reads
    ' it, answered as a VALUE because it came from outside. ok true: `span`
    ' stands for the remote parent (its trace and span id, `remote` true,
    ' `sampled` from the flags), to open children under. ok false: the
    ' header was invalid -- not the form, version `ff`, uppercase hex, an
    ' all-zero trace or span id, version `00` with extra bytes -- and
    ' `span` is a fresh root, since the spec says to restart, with `reason`
    ' saying why. A version above `00` is read by its `00` prefix, as the
    ' spec asks of a receiver. `tracestate` text is kept opaque on the span.
    function adopt(text, tracestate = "")
        if type(text) != "string" then
            return _adopt_failed("traceparent is not text")
        end if
        m = match(text, "^([0-9a-f]{2})-([0-9a-f]{32})-([0-9a-f]{16})-([0-9a-f]{2})")
        if is_unknown(m) then
            return _adopt_failed("not a traceparent: " + text)
        end if
        version = m.groups[0]
        if version = "ff" then
            return _adopt_failed("version ff is invalid")
        end if
        if version = "00" then
            if len(text) != 55 then
                return _adopt_failed("version 00 is exactly 55 characters, got " + string(len(text)))
            end if
        else if len(text) > 55 and mid(text, 55, 1) != "-" then
            return _adopt_failed("version " + version + " must continue with '-' after the flags")
        end if
        tid = m.groups[1]
        sid = m.groups[2]
        if is_unknown(match(tid, "[1-9a-f]")) then
            return _adopt_failed("the trace id is all zero")
        end if
        if is_unknown(match(sid, "[1-9a-f]")) then
            return _adopt_failed("the parent span id is all zero")
        end if
        flags = m.groups[3]
        sampled = mod(_hex_to_number(flags), 2) = 1
        ts = ""
        if not is_nothing(tracestate) then
            ts = string(tracestate)
        end if
        s = { trace_id: tid, span_id: sid, parent_span_id: nothing, name: "remote", kind: "internal",
              started: now(), start: nothing, end: nothing, duration: unknown, ended: false,
              status: { code: "unset", message: "", truncated: false }, attributes: {}, metrics: {}, payload: nothing,
              sampled: sampled, tracestate: ts, parent_ended: false, remote: true }
        return { ok: true, span: s, reason: "" }
    end function

    function _hex_to_number(h)
        n = 0
        digits = "0123456789abcdef"
        i = 0
        while i < len(h)
            n = n * 16 + find(digits, mid(h, i, 1))
            i = i + 1
        end while
        return n
    end function

    ' ------------------------------------------------------------ the sink

    ' A span as a plain value `encode` takes: `started` as its text, money
    ' in metrics as { money, currency }.
    function _plain(s)
        p = s
        p.started = string(s.started)
        p.metrics = _plain_metrics(s.metrics)
        return p
    end function

    function _plain_metrics(m)
        out = {}
        for each k in keys(m)
            v = m[k]
            if type(v) = "money" then
                out[k] = { money: money.text(v), currency: money.currency(v) }
            else
                out[k] = v
            end if
        end for
        return out
    end function

    function _typed_metrics(m)
        out = {}
        for each k in keys(m)
            v = m[k]
            if type(v) = "record" and has(v, "money") and has(v, "currency") then
                out[k] = money.of(v.currency, v.money)
            else
                out[k] = v
            end if
        end for
        return out
    end function

    ' `trace.record(f, s)` -> appends the span as one JSON line to the file
    ' `f` (a path or a file value): the sink for a run too long to hold, and
    ' for spans from several processes to reach one export. A payload that
    ' `encode` refuses (a typed value inside it) is refused here by name.
    function record(f, s)
        _span_arg(s, "write")
        on error goto next
        line = encode(_plain(s))
        if error then
            error "trace.record: span " + s.span_id + " (" + s.name + ") does not encode: " + error.message
        end if
        append({file}string(f), line + chr(10))
        return nothing
    end function

    ' `trace.recorded(f)` -> the spans `trace.record` appended to `f`, typed
    ' again (`started` a datetime, money in metrics money), in file order.
    function recorded(f)
        out = []
        for each line, i in read_lines({file}string(f))
            if trim(line) = "" then
                continue
            end if
            d = try_decode(line)
            if not d.ok or not _is_span(d.value) then
                error "trace.recorded: line " + string(i + 1) + " is not a span"
            end if
            s = d.value
            st {datetime}= s.started
            s.started = st
            s.metrics = _typed_metrics(s.metrics)
            append(out, s)
        end for
        return out
    end function

    ' ------------------------------------------------------- the accounting

    function _spans_arg(spans, verb)
        if type(spans) != "array" then
            error "trace." + verb + ": expected an array of spans, got " + type(spans)
        end if
        for each s, i in spans
            if not _is_span(s) then
                error "trace." + verb + ": element " + string(i) + " is not a span"
            end if
        end for
        return nothing
    end function

    ' The length of the union of intervals [a, b], each a record { a, b }.
    function _union(ivs)
        if count(ivs) = 0 then
            return 0
        end if
        sorted = sort(ivs, { by: "a" })
        total = 0
        ca = sorted[0].a
        cb = sorted[0].b
        for each iv in sorted
            if iv.a > cb then
                total = total + (cb - ca)
                ca = iv.a
                cb = iv.b
            else if iv.b > cb then
                cb = iv.b
            end if
        end for
        return total + (cb - ca)
    end function

    ' A child's interval as the parent sees it: an open child runs to the
    ' parent's end. Answers { a, b, outside } clipped to [ps, pe], or nothing
    ' when the child lies wholly outside or has no start (remote).
    function _clipped(c, ps, pe)
        if is_nothing(c.start) then
            return nothing
        end if
        a = c.start
        b = pe
        outside = 0
        if c.ended then
            b = c.end
            if b > pe then
                outside = outside + (b - pe)
                b = pe
            end if
        end if
        if a < ps then
            outside = outside + (ps - a)
            a = ps
        end if
        if b < a then
            return { a: a, b: a, outside: outside + (a - b) }
        end if
        return { a: a, b: b, outside: outside }
    end function

    function _add_metrics(total, m, verb)
        for each k in keys(m)
            v = m[k]
            if has(total, k) then
                t = total[k]
                if type(t) != type(v) then
                    error ("trace." + verb + ": metric '" + k + "' is " + type(t) + " on one span and "
                           + type(v) + " on another; a metric is one kind throughout")
                end if
                if type(v) = "money" and money.currency(v) != money.currency(t) then
                    error ("trace." + verb + ": metric '" + k + "' is " + money.currency(t) + " on one span and "
                           + money.currency(v) + " on another; a metric is one currency throughout")
                end if
                total[k] = t + v
            else
                total[k] = v
            end if
        end for
        return total
    end function

    ' metrics_total of span `id`: its own plus every descendant's, depth first.
    function _total(id, byid, kids)
        total = _add_metrics({}, byid[id].metrics, "report")
        for each c in kids[id]
            total = _add_metrics(total, _total(c, byid, kids), "report")
        end for
        return total
    end function

    ' `trace.report(spans)` -> `{ spans, traces, unclosed, orphans }`: every
    ' span as a plain value (`started` text, money as { money, currency })
    ' with the accounting added: `self` (duration less the UNION of its
    ' children's intervals, each CLIPPED to its own; an open child runs to
    ' the parent's end; unknown while open; never negative), `children` (ids
    ' in start order), `children_outside` (seconds of children's time past
    ' this span's ends), `outside_parent` (this span's time past its
    ' parent's), `open_children` (children still open when this span
    ' ended), `metrics_total` (its metrics plus every descendant's, summed
    ' key by key; attributes are never summed), `payload_recorded`, and
    ' `orphan` (its parent is not in the list). `traces` names the trace ids
    ' seen; `unclosed` counts spans not ended; `orphans` the orphans.
    function report(spans)
        _spans_arg(spans, "export")
        byid = {}
        kids = {}
        for each s in spans
            if has(byid, s.span_id) then
                error "trace.report: span " + s.span_id + " appears twice"
            end if
            byid[s.span_id] = s
            kids[s.span_id] = []
        end for
        traces = []
        for each s in spans
            if not contains(traces, s.trace_id) then
                append(traces, s.trace_id)
            end if
            if not is_nothing(s.parent_span_id) and has(byid, s.parent_span_id) then
                append(kids[s.parent_span_id], s.span_id)
            end if
        end for
        out = []
        unclosed = 0
        orphans = 0
        for each s in spans
            p = _plain(s)
            p.orphan = not is_nothing(s.parent_span_id) and not has(byid, s.parent_span_id)
            if p.orphan then
                orphans = orphans + 1
            end if
            if not s.ended then
                unclosed = unclosed + 1
            end if
            ' children in start order (a remote child has none; last)
            ch = []
            for each cid in kids[s.span_id]
                c = byid[cid]
                key = c.start
                if is_nothing(key) then
                    key = 1e300
                end if
                append(ch, { id: cid, key: key })
            end for
            ch = sort(ch, { by: "key" })
            p.children = []
            for each e in ch
                append(p.children, e.id)
            end for
            p.open_children = []
            p.children_outside = 0
            p.self = unknown
            if s.ended and not is_nothing(s.start) then
                ivs = []
                for each cid in p.children
                    c = byid[cid]
                    if not c.ended then
                        append(p.open_children, cid)
                    end if
                    cl = _clipped(c, s.start, s.end)
                    if not is_nothing(cl) then
                        append(ivs, { a: cl.a, b: cl.b })
                        p.children_outside = p.children_outside + cl.outside
                    end if
                end for
                p.self = s.duration - _union(ivs)
                if p.self < 0 then
                    p.self = 0
                end if
            end if
            p.outside_parent = 0
            if not p.orphan and not is_nothing(s.parent_span_id) and not is_nothing(s.start) then
                par = byid[s.parent_span_id]
                if par.ended and not is_nothing(par.start) then
                    cl = _clipped(s, par.start, par.end)
                    if not is_nothing(cl) then
                        p.outside_parent = cl.outside
                    end if
                end if
            end if
            p.metrics_total = _plain_metrics(_total(s.span_id, byid, kids))
            p.payload_recorded = not is_nothing(s.payload)
            append(out, p)
        end for
        return { spans: out, traces: traces, unclosed: unclosed, orphans: orphans }
    end function

    ' `trace.tree(spans)` -> the roots (a span with no parent, or an orphan),
    ' each an exported span with `children` replaced by the nested child
    ' records, in start order. Derived from `trace.report`.
    function tree(spans)
        x = report(spans)
        byid = {}
        for each p in x.spans
            byid[p.span_id] = p
        end for
        roots = []
        for each p in x.spans
            if is_nothing(p.parent_span_id) or p.orphan then
                append(roots, _nest(p.span_id, byid))
            end if
        end for
        return roots
    end function

    function _nest(id, byid)
        node = byid[id]
        kids = []
        for each cid in node.children
            append(kids, _nest(cid, byid))
        end for
        node.children = kids
        return node
    end function

end library
