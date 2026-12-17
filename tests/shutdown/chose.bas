' AN APPLICATION'S OWN STATUS SURVIVES ITS SHUTDOWN. A program that decides,
' while stopping, that the shutdown did not go well must be able to say so --
' and neither the orderly 0 nor the grace period's 124 may overrule it.
program main( args )
    print "ready"
    watch(process.stopping)
        print "stopping, and this run failed"
        exit(3)
    end watch
    wait until process.stopping
end program
