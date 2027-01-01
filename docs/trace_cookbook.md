# The gBASIC trace cookbook

Six recipes for `stdlib/trace.bas` — spans as values, for any program that
wants to know where its time, tokens and money went: an agent run, a request
through a server, a job across processes. Every code block below is a real
program in `examples/trace_cookbook/`, and every output block is its committed
golden; `tests/run_trace_cookbook.sh` fails while this page disagrees with
either. The page cannot lie.

**There is no trace object, and the reason is a measurement.** A trace record
threaded through `open` and `close` with its spans in an array is quadratic
under gBASIC's value semantics — the first write inside the call copies the
shared array — 10,000 spans 1.2 s, 30,000 15 s. So a span is a self-contained
value carrying its trace id, the parent is the span value you hold, and you
keep your spans in your own array (100,000 measured flat) or write each to a
sink as it closes. `tests/run_trace.sh` holds both figures as a standing
regression check. Every verb answers a **new** span: `s = trace.close(s)` is
the form, and a bare `trace.close(s)` draws warning 2101.

The recipes give their clock readings with `at:` so the figures on this page
are the contract's arithmetic rather than the machine's; leave it out and
`monotonic()` is read. Ids are random, so a recipe prints what is true of them,
never an id. Per-function reference: [reference.md](reference.md#standard-library)
under `trace`.

Run any recipe yourself:

```
./gbasic examples/trace_cookbook/01_spans_are_values.bas
```

## 1. Spans are values

`trace.begin` makes a root with a fresh W3C trace id; `trace.open(parent,
name)` a child of the span you pass, trace id inherited; `trace.close` ends
one. Metrics (token counts, hit counts, cost) are a record of numbers summed
up the tree by `trace.report`; `kind` is OTLP's (`internal`, `client`,
`server`, `producer`, `consumer`). The root's self time is its total less its
children's.

<!--CODE:01_spans_are_values-->

```basic
' Recipe 1 -- A span is a value; the parent is the one you hold; you keep
' the list.
'
' There is no trace object. trace.begin answers a root span with a fresh W3C
' trace id; trace.open(parent, name) a child of the span VALUE you pass;
' trace.close ends one and answers a NEW span -- keep that one, the old one
' is still open. The spans go in your own array, which is what keeps 100,000
' of them flat (a trace record threaded through the verbs measured
' quadratic). `at:` gives the clock reading here so the page is
' deterministic; leave it out and monotonic() is read.
program main(args)
    load trace from "../../stdlib/trace.bas"

    root = trace.begin("request", { at: 0, attributes: { route: "/answer" } })
    spans = []
    s = trace.open(root, "retrieve", { at: 0.2, kind: "client", attributes: { index: "docs" } })
    append(spans, trace.close(s, { at: 0.5, metrics: { hits: 8 } }))
    s = trace.open(root, "llm.chat", { at: 0.5, kind: "client", attributes: { model: "claude-x", provider: "anthropic" } })
    append(spans, trace.close(s, { at: 2.1, metrics: { input_tokens: 1200, output_tokens: 300 } }))
    append(spans, trace.close(root, { at: 2.2 }))

    for each p in trace.report(spans).spans
        print (p.name + ": " + p.duration + " s total, " + p.self + " s self, kind " + p.kind
               + ", metrics " + encode(p.metrics_total) + ", root " + is_nothing(p.parent_span_id))
    end for
    print "trace id is " + len(root.trace_id) + " hex characters; every span carries it: " + (spans[0].trace_id = root.trace_id)
end program
```

<!--OUT:01_spans_are_values-->

```
retrieve: 0.3 s total, 0.3 s self, kind client, metrics {"hits":8}, root false
llm.chat: 1.6 s total, 1.6 s self, kind client, metrics {"input_tokens":1200,"output_tokens":300}, root false
request: 2.2 s total, 0.3 s self, kind internal, metrics {"hits":8,"input_tokens":1200,"output_tokens":300}, root true
trace id is 32 hex characters; every span carries it: true
```

## 2. Self time when children overlap or outlive their parent

`self` is the duration less the **union** of the children's intervals, each
**clipped** to the parent's own. Two concurrent children are not counted
twice; a child that ran past its parent's end does not make self negative;
what was clipped off is reported — `children_outside` on the parent,
`outside_parent` on the child — rather than folded in; and an open child
counts to the parent's end. Here the union is 7 of the root's 10 seconds, so
self is 3 — where a sum of child durations would have said 1, and so would an
unclipped union.

<!--CODE:02_self_time_and_children-->

```basic
' Recipe 2 -- Self time when children overlap, or outlive their parent.
'
' self = duration less the UNION of the children's intervals, each CLIPPED
' to the parent's own. Two concurrent children do not count twice, a child
' that ran past its parent's end does not make self negative, and what was
' clipped off is reported (children_outside on the parent, outside_parent on
' the child) rather than folded in. An open child counts to the parent's end.
program main(args)
    load trace from "../../stdlib/trace.bas"

    root = trace.begin("batch", { at: 0 })
    a = trace.close(trace.open(root, "tool a", { at: 1 }), { at: 4 })
    b = trace.close(trace.open(root, "tool b", { at: 3 }), { at: 6 })   ' overlaps a
    c = trace.close(trace.open(root, "tool c", { at: 8 }), { at: 12 })  ' outlives the root
    d = trace.open(root, "tool d", { at: 9 })                           ' never closed
    root = trace.close(root, { at: 10 })

    x = trace.report([root, a, b, c, d])
    r = x.spans[0]
    print "root: duration " + r.duration + ", self " + r.self + " (children's union is 7: [1,6] and [8,10])"
    print "children's time past the root's end: " + r.children_outside
    print "open when the root ended: " + count(r.open_children) + " child"
    print "tool c's time outside its parent: " + x.spans[3].outside_parent
    print "tool d: ended " + x.spans[4].ended + ", duration " + string(x.spans[4].duration)
    print "report: " + x.unclosed + " unclosed of " + count(x.spans)
end program
```

<!--OUT:02_self_time_and_children-->

```
root: duration 10, self 3 (children's union is 7: [1,6] and [8,10])
children's time past the root's end: 2
open when the root ended: 1 child
tool c's time outside its parent: 2
tool d: ended false, duration unknown
report: 1 unclosed of 5
```

## 3. Errors, and a span nobody closed

A raise caught with `on error goto next` leaves the span open; closing it with
`error:` (or `trace.abandon(s, message)`) ends it as an error. A span nobody
closes stays in the report with `ended: false` and `duration: unknown` — never
0, never an end stamped at report time: **an unfinished span remains
observable.** And a raise's message is a privacy surface — a provider's
refusal quoting the prompt, a body echoed back — so `status.message` is
bounded to `trace.message_limit()` codepoints and truncated with a marker,
never refused, since the error path must still be able to close its span.
That bound is a backstop; a call site builds its message from fields it
controls.

<!--CODE:03_errors_and_unfinished_spans-->

```basic
' Recipe 3 -- Errors, abandonment, and a span nobody closed.
'
' A raise caught with `on error goto next` leaves the span open; closing it
' with `error:` ends it as an error with the message (trace.abandon(s, msg)
' is the same with no other options; `at:` is only for this page's clock). A span nobody closes stays in the report
' with ended false and duration unknown -- never 0, never an end stamped at
' report time: an unfinished span remains observable, which is a requirement.
' And a raise's message is a privacy surface: status.message is bounded to
' trace.message_limit() codepoints and truncated with a marker, never
' refused, since the error path must still be able to close its span.
program main(args)
    load trace from "../../stdlib/trace.bas"

    function flaky(s)
        error "model refused: " + repeat("the whole prompt ", 30)
    end function

    root = trace.begin("run", { at: 0 })
    s = trace.open(root, "call", { at: 1 })
    on error goto next
    flaky(s)
    if error then
        s = trace.close(s, { error: error.message, at: 2 })
    end if
    print "status " + s.status.code + ", message " + len(s.status.message) + " codepoints, truncated " + s.status.truncated
    print "ends with: " + encode(right(s.status.message, 12))

    left_open = trace.open(root, "forgotten", { at: 2 })
    x = trace.report([trace.close(root, { at: 3 }), s, left_open])
    for each p in x.spans
        print p.name + ": ended " + p.ended + ", duration " + string(p.duration) + ", status " + p.status.code
    end for
    print "unclosed: " + x.unclosed
end program
```

<!--OUT:03_errors_and_unfinished_spans-->

```
status error, message 268 codepoints, truncated true
ends with: " [truncated]"
run: ended true, duration 3, status ok
call: ended true, duration 1, status error
forgotten: ended false, duration unknown, status unset
unclosed: 1
```

## 4. Attributes by name, metrics as numbers, a payload on purpose

Attributes are an **admitted** set of keys with scalar values of at most 256
codepoints, refused by name otherwise, so a prompt cannot reach a trace
through them. Metrics are numbers or money, any key, summed on rollup;
attributes never are. `payload` is the one explicit escape, stored as given
and marked in the report.

<!--CODE:04_attributes_metrics_payload-->

```basic
' Recipe 4 -- What a span may carry: attributes by name, metrics as numbers,
' a payload only on purpose.
'
' Attributes are an ADMITTED set of keys (trace.attribute_keys) with scalar
' values of at most 256 codepoints, refused by name otherwise -- so a prompt
' cannot reach a trace through them. Metrics are numbers or money, any key,
' summed on rollup; attributes never are. payload is the one explicit escape,
' stored as given, and the report marks it.
program main(args)
    load trace from "../../stdlib/trace.bas"

    print "admitted: " + join(trace.attribute_keys(), ", ")
    root = trace.begin("run", { at: 0 })
    prompt = "Summarise the attached contract: " + repeat("confidential ", 30)

    on error goto next
    s = trace.open(root, "x", { attributes: { prompt: prompt } })
    if error then
        print "refused: " + left(error.message, 58) + "..."
    end if
    s = trace.open(root, "x", { attributes: { operation: prompt } })
    if error then
        print "refused: " + left(error.message, 70) + "..."
    end if
    s = trace.open(root, "x", { attributes: { model: { name: "m" } } })
    if error then
        print "refused: " + error.message
    end if
    s = trace.open(root, "x", { metrics: { tokens: "12" } })
    if error then
        print "refused: " + error.message
    end if

    cost {USD}= 0.0123
    ok = trace.close(trace.open(root, "llm.chat", { at: 1, attributes: { model: "claude-x", status_code: 200 },
                                                     metrics: { input_tokens: 900, cost: cost } }), { at: 2 })
    kept = trace.close(trace.open(root, "debug", { at: 2, payload: prompt }), { at: 3 })
    x = trace.report([trace.close(root, { at: 3 }), ok, kept])
    print "root metrics_total: " + encode(x.spans[0].metrics_total)
    print "root attributes (never summed): " + encode(x.spans[0].attributes)
    print "payload recorded on: " + x.spans[1].payload_recorded + " / " + x.spans[2].payload_recorded
end program
```

<!--OUT:04_attributes_metrics_payload-->

```
admitted: model, provider, tool, operation, route, method, status_code, index, collection, table, stage, component, version, outcome
refused: trace.open: attribute 'prompt' is not admitted; the attrib...
refused: trace.open: attribute 'operation' is 423 characters; an attribute is a...
refused: trace.open: attribute 'model' is record; an attribute is text, a number or a boolean
refused: trace.open: metric 'tokens' is string; a metric is a number or money
root metrics_total: {"input_tokens":900,"cost":{"money":"0.012300","currency":"USD"}}
root attributes (never summed): {}
payload recorded on: false / true
```

## 5. Across processes

`trace.traceparent(s)` is the W3C header to send with a request;
`trace.adopt(text)` reads the one that arrived and answers a **value** — `ok`
true with a stand-in for the remote parent to open children under, or `ok`
false with a fresh root and the reason, because the spec says to restart on an
invalid header and input from another process is never a raise. A version
above `00` is read by its `00` prefix, as the spec asks of a receiver.
`tracestate` is carried opaque and forwarded unchanged.

<!--CODE:05_across_processes-->

```basic
' Recipe 5 -- A trace across processes: W3C Trace Context.
'
' trace.traceparent(s) is the header to send with an outgoing request;
' trace.adopt(text) reads the one that came in and answers a VALUE -- ok true
' with a stand-in for the remote parent to open children under, or ok false
' with a fresh root and the reason, since the spec says to restart on an
' invalid header and input from another process is never a raise.
' tracestate is carried opaque and forwarded unchanged.
program main(args)
    load trace from "../../stdlib/trace.bas"

    ' process A
    root = trace.begin("checkout", { at: 0 })
    call = trace.open(root, "inventory.reserve", { at: 1, kind: "client" })
    header = trace.traceparent(call)
    print "header: 00-<32 hex>-<16 hex>-01 -> " + len(header) + " characters, flags " + right(header, 2)

    ' process B, given the header and a vendor's tracestate
    got = trace.adopt(header, "vendor=k7")
    print "adopted: ok " + got.ok + ", remote " + got.span.remote + ", same trace " + (got.span.trace_id = root.trace_id)
    work = trace.close(trace.open(got.span, "reserve", { at: 0, kind: "server" }), { at: 0.3 })
    print "B's span is a child of A's call: " + (work.parent_span_id = call.span_id) + "; tracestate forwarded: " + trace.tracestate(got.span)

    ' and what B does with a bad header: restart, and say why
    for each bad in [ "00-00000000000000000000000000000000-b7ad6b7169203331-01",
                      "ff-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-01",
                      "cc-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-01-future-fields",
                      "not a header" ]
        r = trace.adopt(bad)
        print "  " + left(bad, 12) + "...: ok " + r.ok + " (" + r.reason + ")"
    end for
end program
```

<!--OUT:05_across_processes-->

```
header: 00-<32 hex>-<16 hex>-01 -> 55 characters, flags 01
adopted: ok true, remote true, same trace true
B's span is a child of A's call: true; tracestate forwarded: vendor=k7
  00-000000000...: ok false (the trace id is all zero)
  ff-0af765191...: ok false (version ff is invalid)
  cc-0af765191...: ok true ()
  not a header...: ok false (not a traceparent: not a header)
```

## 6. A sink

For a run too long to hold, or spans from several processes reaching one
report: `trace.record` appends one JSON line per span (money and datetimes
rendered so it encodes), `trace.recorded` reads them back typed again, and the
report over them is the same report.

<!--CODE:06_the_sink-->

```basic
' Recipe 6 -- A sink: spans appended to a file as they close.
'
' For a run too long to hold, or spans from several processes reaching one
' report: trace.record appends one JSON line per span (money and datetimes
' rendered so it encodes), trace.recorded reads them back typed again, and
' the report over them is the same report.
program main(args)
    load trace from "../../stdlib/trace.bas"

    f = join_path(temp_dir(), "spans.jsonl")
    cost {USD}= 0.0123
    root = trace.begin("run", { at: 0 })
    trace.record(f, trace.close(trace.open(root, "a", { at: 0, metrics: { cost: cost } }), { at: 1 }))
    trace.record(f, trace.close(trace.open(root, "b", { at: 1, metrics: { cost: cost } }), { at: 2 }))
    trace.record(f, trace.close(root, { at: 2 }))

    back = trace.recorded(f)
    print count(back) + " spans read back; started is a " + type(back[0].started) + ", cost is " + type(back[0].metrics.cost)
    x = trace.report(back)
    print "root cost in total: " + encode(x.spans[2].metrics_total.cost)
    print "fields on a line: " + join(keys(decode(read_lines({file}f)[0])), ", ")
    delete_tree({dir}directory_name(f))
end program
```

<!--OUT:06_the_sink-->

```
3 spans read back; started is a datetime, cost is money
root cost in total: {"money":"0.024600","currency":"USD"}
fields on a line: trace_id, span_id, parent_span_id, name, kind, started, start, end, duration, ended, status, attributes, metrics, payload, sampled, tracestate, parent_ended, remote
```

