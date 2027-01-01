' The shape tier's fixture: n children under one root, each opened and
' closed, the spans kept in THIS frame's array (the contract's shape), then
' reported and nested. Prints the counts, then the three times. Time is
' given as at: so the clock costs nothing; monotonic() times the work.
' The closed root is appended once: the value close answers is the span,
' and the same span id twice in a list is refused by report.
load trace
program main(args)
    n = number(args[0])
    t0 = monotonic()
    root = trace.begin("run", { at: 0 })
    spans = []
    i = 0
    while i < n
        s = trace.open(root, "s" + i, { at: i, metrics: { tokens: 1 } })
        append(spans, trace.close(s, { at: i + 0.5 }))
        i = i + 1
    end while
    append(spans, trace.close(root, { at: n + 1 }))
    t1 = monotonic()
    x = trace.report(spans)
    t2 = monotonic()
    t = trace.tree(spans)
    t3 = monotonic()
    print string(count(x.spans)) + " " + string(x.spans[count(x.spans) - 1].metrics_total.tokens) + " " + string(count(t[0].children))
    print string(t1 - t0) + " " + string(t2 - t1) + " " + string(t3 - t2)
end program
