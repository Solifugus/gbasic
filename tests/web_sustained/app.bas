' A SERVER THAT ALLOCATES AND RELEASES ON EVERY REQUEST, for the sustained
' workload criterion: strings, arrays, records and the request context itself,
' built and dropped thousands of times, so the question "does memory stabilise
' after warm-up" has something to measure.
'
' Each route is deliberately wasteful in a DIFFERENT shape, because a leak in
' one value kind would otherwise hide behind the others' churn:
'   /text     long strings built, joined, cut and replaced
'   /list     arrays appended to, filtered, sorted and thrown away
'   /record   nested records built field by field and read back
'   /mixed    all three plus the request's own headers and query
'
' Nothing here is kept between requests on purpose. A route that accumulated
' would be a different test (and a real defect); this one asks whether the
' runtime gives back what a handler stops using.
load webserver

function build_text(n)
    parts = []
    for i = 1 to n
        append(parts, "row " + string(i) + ": " + repeat("x", 40))
    end for
    whole = join(parts, chr(10))
    whole = replace(whole, "x", "y")
    return len(whole)
end function

function build_list(n)
    xs = []
    for i = 1 to n
        append(xs, { n: i, label: "item " + string(i), tags: [ "a", "b", "c" ] })
    end for
    keep = []
    for each x in xs
        if mod(x.n, 3) = 0 then
            append(keep, x.n)
        end if
    end for
    return count(sort(keep, { descending: true }))
end function

function build_record(n)
    r = {}
    for i = 1 to n
        r["field" + string(i)] = { depth: { value: i, text: repeat("z", 20) } }
    end for
    total = 0
    for i = 1 to n
        total = total + r["field" + string(i)].depth.value
    end for
    return total
end function

program main( args )
    server = webserver.listen(0)
    print "PORT " + string(server.port)
    ' ITS OWN PID, because the runner cannot work it out: the server is
    ' started under `timeout`, whose pid is the shell's `$!`, and sampling
    ' THAT read a process whose memory never moves -- measured, every
    ' reading identical and the deliberate leak below called flat.
    print "PID " + string(process.self().pid)
    served = 0
    watch(server.requests)
        while count(server.requests) > 0
            req = take_first(server.requests)
            served = served + 1
            answer = 0
            if req.path = "/text" then
                answer = build_text(200)
            else if req.path = "/list" then
                answer = build_list(300)
            else if req.path = "/record" then
                answer = build_record(150)
            else
                ' the request's own context too: its headers and query are
                ' records this handler reads and drops like any other
                seen = []
                for each name in keys(req.headers)
                    append(seen, name + "=" + req.headers[name])
                end for
                answer = build_text(50) + build_list(50) + build_record(50) + count(seen)
            end if
            append(server.responses, { id: req.id, body: string(answer) })
        end while
    end watch
end program
