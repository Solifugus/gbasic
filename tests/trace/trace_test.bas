' `trace` end to end, self-checking, every figure worked by hand in the
' comments before it was run. Time is given with `at:` so the arithmetic is
' the contract's and not the clock's. Prints `ok`/`MISMATCH` lines, then
' `checks: N` and `mismatches: M`.
load trace

tally = { checks: 0, mismatches: 0 }

function check(label, got, want)
    tally.checks = tally.checks + 1
    if string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

function said2(f, a, b)
    on error goto next
    r = f(a, b)
    if error then
        return error.message
    end if
    return "no raise"
end function

function said3(f, a, b, c)
    on error goto next
    r = f(a, b, c)
    if error then
        return error.message
    end if
    return "no raise"
end function

function said1(f, a)
    on error goto next
    r = f(a)
    if error then
        return error.message
    end if
    return "no raise"
end function

function refused(label, msg, words)
    tally.checks = tally.checks + 1
    if contains(msg, words) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": '" + msg + "' does not say '" + words + "'"
    end if
    return nothing
end function

' ---- spans as values ----------------------------------------------------------
root = trace.begin("run", { at: 0, attributes: { component: "test" }, metrics: { tokens: 1 } })
check("a root has a 32-hex trace id", len(root.trace_id) + " " + is_unknown(match(root.trace_id, "^[0-9a-f]{32}$")), "32 false")
check("and a 16-hex span id, no parent, open", len(root.span_id) + " " + is_nothing(root.parent_span_id) + " " + root.ended, "16 true false")
check("open: duration is unknown, never 0", is_unknown(root.duration), true)
check("a root's default kind and status", root.kind + " " + encode(root.status), "internal {\"code\":\"unset\",\"message\":\"\",\"truncated\":false}")
check("sampled by default", root.sampled, true)
check("the wall clock is a datetime, display only", type(root.started), "datetime")
a = trace.open(root, "a", { at: 1, kind: "client", attributes: { model: "m" }, metrics: { tokens: 10 } })
check("a child inherits the trace id and names its parent", (a.trace_id = root.trace_id) + " " + (a.parent_span_id = root.span_id), "true true")
check("a child's own id differs", a.span_id != root.span_id, true)
check("a child of an open parent", a.parent_ended, false)
old = a
a = trace.close(a, { at: 4 })
check("close answers a NEW span: the old one is still open", old.ended + " " + a.ended, "false true")
check("duration is end less start", a.duration, 3)
check("a closed span is ok", encode(a.status), "{\"code\":\"ok\",\"message\":\"\",\"truncated\":false}")
b = trace.open(root, "b", { at: 3, metrics: { tokens: 5 } })
b = trace.annotate(b, { attributes: { outcome: "partial" }, metrics: { retries: 2 } })
check("annotate merges", encode(b.attributes) + " " + encode(b.metrics), "{\"outcome\":\"partial\"} {\"tokens\":5,\"retries\":2}")
b = trace.close(b, { at: 6, error: "boom" })
check("close with an error is status error with the message", encode(b.status), "{\"code\":\"error\",\"message\":\"boom\",\"truncated\":false}")
c = trace.open(root, "c", { at: 8 })
c = trace.close(c, { at: 12 })
d = trace.open(root, "d", { at: 9 })
' d stays open
root = trace.close(root, { at: 10 })
check("a parent closes over open children", root.ended, true)
late = trace.open(root, "late", { at: 11 })
check("a child of an ended parent records it", late.parent_ended, true)
ab = trace.abandon(trace.open(root, "ab", { at: 11 }), "gave up")
check("abandon ends as an error", ab.ended + " " + encode(ab.status), "true {\"code\":\"error\",\"message\":\"gave up\",\"truncated\":false}")

' ---- the accounting ---------------------------------------------------------
' root [0,10] with a [1,4], b [3,6], c [8,12], d [9, open):
'   clipped to root: a [1,4], b [3,6], c [8,10] (2 outside), d [9,10] (open: runs to the parent's end)
'   union: [1,6] = 5, [8,10] = 2 -> 7; self = 10 - 7 = 3; children_outside 2; open_children [d]
'   a sum instead would give 10 - (3+3+2+1) = 1; no clipping 10 - (5 + 4) = 1
'   tokens: root 1 + a 10 + b 5 = 16; retries: b's 2 (an annotated metric rolls up too)
spans = [root, a, b, c, d]
x = trace.report(spans)
r = x.spans[0]
check("self = duration less the clipped union of children", r.self, 3)
check("children's time past the parent's end is reported, not folded in", r.children_outside, 2)
check("children in start order", encode(r.children), encode([a.span_id, b.span_id, c.span_id, d.span_id]))
check("open children when the parent ended", encode(r.open_children), encode([d.span_id]))
check("metrics roll up", encode(r.metrics_total), "{\"tokens\":16,\"retries\":2}")
check("attributes do not roll up", encode(r.attributes), "{\"component\":\"test\"}")
check("a child's time past its parent", x.spans[3].outside_parent, 2)
check("a leaf's self is its duration", x.spans[1].self, 3)
check("REQUIREMENT: an unfinished span remains observable -- an open span: self and duration unknown, ended false", is_unknown(x.spans[4].self) + " " + is_unknown(x.spans[4].duration) + " " + x.spans[4].ended, "true true false")
check("and the report counts it", x.unclosed, 1)
check("the report counts", x.unclosed + " " + x.orphans + " " + count(x.traces), "1 0 1")
check("started is rendered as text", type(r.started), "string")
check("the report encodes", len(encode(x)) > 100, true)
' an orphan: its parent is not in the list
x2 = trace.report([a, b])
check("orphans counted and marked", x2.orphans + " " + x2.spans[0].orphan + " " + x2.spans[0].outside_parent, "2 true 0")
' overlapping children alone: self never negative
p = trace.close(trace.begin("p", { at: 0 }), { at: 2 })
q1 = trace.close(trace.open(p, "q1", { at: 0 }), { at: 2 })
q2 = trace.close(trace.open(p, "q2", { at: 0 }), { at: 2 })
x3 = trace.report([p, q1, q2])
check("two children covering the parent: self 0, not -2", x3.spans[0].self, 0)
' money metrics: summed as money, rendered as { money, currency }
m1 {USD}= 0.0123
m2 {USD}= 0.0200
pm = trace.begin("pm", { at: 0, metrics: { cost: m1 } })
cm = trace.close(trace.open(pm, "cm", { at: 0, metrics: { cost: m2 } }), { at: 1 })
pm = trace.close(pm, { at: 1 })
x4 = trace.report([pm, cm])
check("money sums as money and renders for encode", encode(x4.spans[0].metrics_total), "{\"cost\":{\"money\":\"0.032300\",\"currency\":\"USD\"}}")
e1 {EUR}= 1
function two_currencies(unused)
    za = trace.begin("za", { at: 0, metrics: { cost: m1 } })
    zb = trace.close(trace.open(za, "zb", { at: 0, metrics: { cost: e1 } }), { at: 1 })
    return trace.report([trace.close(za, { at: 1 }), zb])
end function
refused("a metric in two currencies across parent and child is refused", said1(two_currencies, 0), "one currency throughout")
' the tree
t = trace.tree(spans)
check("one root, four children nested", count(t) + " " + count(t[0].children) + " " + t[0].children[2].name, "1 4 c")
check("a nested child is the exported span", t[0].children[2].outside_parent, 2)

' ---- privacy ------------------------------------------------------------------
prompt = "Summarise the attached contract: " + repeat("confidential ", 40)
refused("a prompt under an unadmitted key is refused naming the list", said3(trace.open, root, "x", { attributes: { prompt: prompt } }), "not admitted; the attributes are model, provider")
refused("a prompt under an admitted key is refused by length", said3(trace.open, root, "x", { attributes: { operation: prompt } }), "at most 256")
refused("a record under an admitted key is refused", said3(trace.open, root, "x", { attributes: { model: { a: 1 } } }), "an attribute is text, a number or a boolean")
refused("a metric that is text is refused", said3(trace.open, root, "x", { metrics: { tokens: "10" } }), "a metric is a number or money")
with_payload = trace.close(trace.open(root, "w", { at: 1, payload: prompt }), { at: 2 })
xp = trace.report([with_payload])
check("a payload is stored as given and the report marks it", (xp.spans[0].payload = prompt) + " " + xp.spans[0].payload_recorded, "true true")
check("and a span without one is not marked", x.spans[0].payload_recorded, false)
check("attributes() checks a record for a program", encode(trace.attributes({ model: "m", status_code: 200 })), "{\"model\":\"m\",\"status_code\":200}")
' a prompt planted INSIDE A RAISE: status.message is bounded to message_limit
' codepoints, truncated with a marker, never refused (the error path must
' still close its span); the prompt as a whole never reaches the span
leak = trace.close(trace.open(root, "leak", { at: 1 }), { at: 2, error: "model refused: " + prompt })
check("a prompt planted in a raise: the message is bounded", len(leak.status.message) <= trace.message_limit() + 12, true)
check("and marked truncated, and the prompt is not in it", leak.status.truncated + " " + contains(leak.status.message, prompt), "true false")
check("and the marker says so", ends_with(leak.status.message, " [truncated]"), true)
leak2 = trace.abandon(trace.open(root, "leak2", { at: 1 }), "tool failed on: " + prompt)
check("the same through abandon", leak2.status.truncated + " " + (len(leak2.status.message) <= trace.message_limit() + 12) + " " + contains(leak2.status.message, prompt), "true true false")
short = trace.abandon(trace.open(root, "short", { at: 1 }), "timed out")
check("a short message is kept whole and not marked", short.status.message + " " + short.status.truncated, "timed out false")
check("the limit is 256", trace.message_limit(), 256)

' ---- completion ---------------------------------------------------------------
refused("closing twice is refused", said2(trace.close, root, nothing), "has already ended")
refused("annotating an ended span is refused", said2(trace.annotate, root, { metrics: { n: 1 } }), "has already ended")
refused("an unknown option is refused with the list", said3(trace.open, root, "x", { parent: 1 }), "unknown option 'parent'; the options are kind, attributes, metrics, payload, at")
refused("a kind outside the five", said3(trace.open, root, "x", { kind: "batch" }), "not one of internal, client, server, producer, consumer")
refused("a status outside ok and error", said2(trace.close, trace.open(root, "x"), { status: "meh" }), "status is \"ok\" or \"error\"")
refused("a parent that is not a span", said3(trace.open, { id: 1 }, "x", nothing), "expected a span")
refused("a report over something else", said1(trace.report, [1]), "element 0 is not a span")
refused("a span twice in one report", said1(trace.report, [a, a]), "appears twice")

' ---- correlation ----------------------------------------------------------------
h = trace.traceparent(a)
check("traceparent is 00-trace-span-flags", h, "00-" + a.trace_id + "-" + a.span_id + "-01")
un = trace.begin("un", { sampled: false })
check("an unsampled root emits flags 00", mid(trace.traceparent(un), 53, 2), "00")
check("and its children are recorded anyway, unsampled", trace.open(un, "c").sampled + " " + trace.open(un, "c").ended, "false false")
ad = trace.adopt(h, "vendor=abc,other=1")
check("adopt answers ok and a remote stand-in", ad.ok + " " + ad.span.remote + " " + ad.span.ended, "true true false")
check("with the trace and span ids the header carried", (ad.span.trace_id = a.trace_id) + " " + (ad.span.span_id = a.span_id), "true true")
check("and the sampled flag", ad.span.sampled, true)
check("tracestate carried opaque", trace.tracestate(ad.span), "vendor=abc,other=1")
rc = trace.close(trace.open(ad.span, "remote child", { at: 0 }), { at: 1 })
check("a child of the remote parent continues the trace", (rc.trace_id = a.trace_id) + " " + (rc.parent_span_id = a.span_id), "true true")
check("and a report of it alone marks the parent missing", trace.report([rc]).spans[0].orphan, true)
xr = trace.report([ad.span, rc])
check("a report with the remote stand-in: it has no duration, the child is its child", is_unknown(xr.spans[0].duration) + " " + encode(xr.spans[0].children), "true " + encode([rc.span_id]))
refused("a remote span cannot be closed here", said2(trace.close, ad.span, nothing), "closed by the process that opened it")
bad0 = trace.adopt("00-00000000000000000000000000000000-b7ad6b7169203331-01")
check("an all-zero trace id: restart, with the reason", bad0.ok + " " + bad0.reason + " " + bad0.span.remote + " " + is_nothing(bad0.span.parent_span_id), "false the trace id is all zero false true")
check("an all-zero span id: restart", trace.adopt("00-0af7651916cd43dd8448eb211c80319c-0000000000000000-01").reason, "the parent span id is all zero")
check("version ff is invalid", trace.adopt("ff-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-01").reason, "version ff is invalid")
check("version 00 with extra bytes is invalid", trace.adopt("00-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-01-x").ok, false)
check("a later version is read by its 00 prefix", trace.adopt("cc-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-00-future").ok + " " + trace.adopt("cc-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-00-future").span.sampled, "true false")
check("a later version must continue with a dash", trace.adopt("cc-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-00x").ok, false)
check("uppercase hex is invalid", trace.adopt("00-0AF7651916CD43DD8448EB211C80319C-b7ad6b7169203331-01").ok, false)
check("not text", trace.adopt(5).reason, "traceparent is not text")
check("garbage", trace.adopt("hello").ok, false)
check("the flags' other bits leave sampled to bit 0", trace.adopt("00-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-03").span.sampled + " " + trace.adopt("00-0af7651916cd43dd8448eb211c80319c-b7ad6b7169203331-02").span.sampled, "true false")

' ---- the sink ---------------------------------------------------------------------
f = "tests/trace/_sink.jsonl"
write({file}f, "")
trace.record(f, pm)
trace.record(f, cm)
trace.record(f, d)
back = trace.recorded(f)
check("three lines, three spans, in order", count(back) + " " + back[0].name + " " + back[2].name, "3 pm d")
check("started is a datetime again", type(back[0].started), "datetime")
check("money is money again, equal", type(back[0].metrics.cost) + " " + (back[0].metrics.cost = m1), "money true")
check("an open span survives the trip open", back[2].ended + " " + is_unknown(back[2].duration), "false true")
check("the read-back spans report as the originals did", encode(trace.recorded(f)[0].span_id = pm.span_id) + " " + encode(trace.report(trace.recorded(f)).spans[0].metrics_total), "true {\"cost\":{\"money\":\"0.032300\",\"currency\":\"USD\"}}")
delete({file}f)
dt = now()
refused("a payload encode refuses is refused by name", said2(trace.record, f, trace.begin("z", { payload: { when: dt } })), "does not encode")

print "checks: " + tally.checks
print "mismatches: " + tally.mismatches
