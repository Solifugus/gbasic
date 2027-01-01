' Recipe 6 -- Trace the run: where the time, the tokens and the money went.
'
' A root span for the request; the search and the model call as children.
' llm.with_trace puts the parent span on the handle and llm.chat answers the
' call's span on r.span, with the token counts as metrics and the cost when
' the handle carries prices -- no signature changes, and nothing recorded
' when no trace is carried. The report rolls metrics up the tree and computes
' each span's self time. (docs/trace_cookbook.md has the depth.)
program main(args)
    load stack from "lib/stack.bas"
    load trace from "../../stdlib/trace.bas"
    load llm from "../../stdlib/llm.bas"

    st = stack.build_store(300)
    root = trace.begin("answer", { attributes: { route: "/ask" } })
    spans = []

    s = trace.open(root, "search", { kind: "client", attributes: { index: "chunk" } })
    hits = stack.search(st.db, "Who approves travel over 500 dollars?", ["everyone", "staff"], 2)
    append(spans, trace.close(s, { metrics: { hits: count(hits) } }))

    m = stack.chat_model("Travel over 500 dollars is approved by the department head (policy.md, line 1).")
    m = llm.with_prices(m, { "claude-stand-in": { input: {USD}3, output: {USD}15 } })
    m = llm.with_trace(m, root)
    r = llm.chat(m, "Answer from the passages, and cite them.", [ { role: "user", content: "Who approves travel over 500 dollars?\n\n" + hits[0].text } ])
    append(spans, r.span)
    print "answer: " + r.text
    append(spans, trace.close(root))

    for each p in trace.report(spans).spans
        print (p.name + ": kind " + p.kind + ", status " + p.status.code + ", metrics " + encode(p.metrics_total)
               + ", attributes " + encode(p.attributes))
    end for
    print "the model call's span is a child of the root: " + (r.span.parent_span_id = root.span_id)
    stack.drop_store(st)
end program
