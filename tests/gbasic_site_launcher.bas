' Starts examples/gbasic_site/site.bas the way a SUPERVISOR does, and stops it
' with the language's own verb instead of the shell's signal.
'
' WHY: run_gbasic_site asserted that `kill -TERM` makes the site drain and exit
' 0. On POSIX that IS the supported road. On Windows, Cygwin cannot deliver a
' signal to a native .exe, so MSYS2's `kill` calls TerminateProcess and the
' shell sees 128+15 = 143 (measured on win11, 2026-12-16) -- the suite was
' asserting that an UNSUPPORTED stop is graceful. `process.stop` is the road
' that is supported on both, and it is the language's own, so this is the
' assertion that belongs in a suite about gBASIC rather than about the shell.
'
' args: 0 the interpreter, 1 the server's stdout file, 2 its stderr file,
'       3 the marker the suite creates when it wants the stop.
program main( args )
    h = process.start({ command: args[0],
                        args: [ "--line-buffered", "examples/gbasic_site/site.bas" ],
                        stdout: {file}args[1],
                        stderr: {file}args[2] })
    ' The suite polls the server's own port file, so nothing is printed to say
    ' the child is up; what it needs from here is only the stop's status.
    '
    ' A POLL, not `wait until`: a file appearing is not an event source, and
    ' `wait until exists(...)` raises "no event source is left that could make
    ' the condition true" -- correctly, since nothing here listens, transfers or
    ' ticks. The bound is so a suite that dies without writing the marker
    ' cannot leave this process holding a server for ever.
    waited = 0
    while not exists(args[3]) and waited < 1200
        sleep(0.1)
        waited = waited + 1
    end while
    r = process.stop(h, { force_after: 10 })
    print "exit_code=" + string(r.exit_code)
    print "signal=" + string(r.signal)
end program
