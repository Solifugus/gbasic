' THE NEGATIVE CONTROL for run_web_sustained, and the tier is worthless
' without it: a harness that watches memory and sees none growing has proved
' nothing until it has been shown growing memory and reported it.
'
' This is app.bas with ONE difference -- every request's work is kept in a
' top-level array instead of being dropped -- so it leaks by construction. If
' the same sampling and the same bound call this flat, the bound is too loose
' and app.bas's green means nothing.
load webserver

program main( args )
    server = webserver.listen(0)
    print "PORT " + string(server.port)
    ' ITS OWN PID, because the runner cannot work it out: the server is
    ' started under `timeout`, whose pid is the shell's `$!`, and sampling
    ' THAT read a process whose memory never moves -- measured, every
    ' reading identical and the deliberate leak below called flat.
    print "PID " + string(process.self().pid)
    kept = []
    watch(server.requests)
        while count(server.requests) > 0
            req = take_first(server.requests)
            rows = []
            for i = 1 to 200
                append(rows, "row " + string(i) + ": " + repeat("x", 40))
            end for
            append(kept, rows)
            append(server.responses, { id: req.id, body: string(count(kept)) })
        end while
    end watch
end program
