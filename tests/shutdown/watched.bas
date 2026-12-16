' An orderly stop: the program is told, finishes, and exits 0.
program main( args )
    print "ready"
    watch(process.stopping)
        print "asked to stop"
    end watch
    wait until process.stopping
    print "finished in order"
end program
