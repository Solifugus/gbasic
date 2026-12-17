' THE GRACE PERIOD, ON EITHER PLATFORM. §5's middle row needs three things at
' once: a server with work in flight, a stop asked for the way an operator asks,
' and a grace period short enough to measure without waiting half a minute. A shell
' cannot do the middle one on Windows -- MSYS2 cannot deliver a signal to a
' native process, which is what defeated run_gbasic_site -- so the supervisor is
' a gBASIC program and `process.stop` sends whatever the platform's polite stop
' is.
'   args[0] the gbasic to run      args[2] the child's log
'   args[1] the child program      args[3] "request" to put one in flight
program main( args )
    h = process.start({ command: args[0],
                        args: [ "--line-buffered", args[1] ],
                        stdout: {file}args[2],
                        stderr: {file}args[2] })
    port = ""
    waited = 0
    while port = "" and waited < 600
        if exists(args[2]) then
            for each line in read_lines({file}args[2])
                if starts_with(line, "PORT ") then
                    port = trim(mid(line, 5))
                end if
            end for
        end if
        if port = "" then
            sleep(0.1)
            waited = waited + 1
        end if
    end while
    print "port=" + port
    if count(args) > 3 and port != "" then
        ' NOT waited for: the point is that it is still in flight when the stop
        ' arrives, so the drain has something it can never finish.
        c = process.start({ command: "curl",
                            args: [ "-s", "--max-time", "300",
                                    "http://127.0.0.1:" + port + "/" ],
                            stdout: "null", stderr: "null" })
        sleep(1)
    end if
    force = 20
    if count(args) > 3 and args[3] = "hold" then
        force = 2
    end if
    r = process.stop(h, { force_after: force })
    print "exit_code=" + string(r.exit_code)
    print "signal=" + string(r.signal)
end program
