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
