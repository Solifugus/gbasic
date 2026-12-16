' The same stop asked for the way an OPERATOR asks on either platform:
' process.stop's polite form, which is SIGTERM on POSIX and CTRL_BREAK on
' Windows. The child never learns which, and that is the facility being tested.
program main( args )
    h = process.start({ command: args[0],
                        args: [ "--line-buffered", args[1] ],
                        stdout: {file}args[2],
                        stderr: {file}args[2] })
    waited = 0
    while not exists(args[2]) and waited < 300
        sleep(0.1)
        waited = waited + 1
    end while
    sleep(0.5)
    r = process.stop(h, { force_after: 10 })
    print "exit_code=" + string(r.exit_code)
    print "signal=" + string(r.signal)
end program
