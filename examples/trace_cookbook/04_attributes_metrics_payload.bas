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
