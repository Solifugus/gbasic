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
