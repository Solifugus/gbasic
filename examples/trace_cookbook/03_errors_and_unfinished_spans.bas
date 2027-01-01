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
