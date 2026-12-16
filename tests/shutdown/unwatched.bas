' `unwatch` hands the process back: after it, death by the signal again.
program main( args )
    watch w(process.stopping)
        print "MUST NOT RUN"
    end watch
    t = timer.every(60)
    watch(timer.ticks)
        print "tick"
    end watch
    unwatch w
    print "ready"
end program
