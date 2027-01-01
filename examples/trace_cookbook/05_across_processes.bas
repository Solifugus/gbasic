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
