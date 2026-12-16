' THE CONTROL. The same shape with no stop watch, so it must still die BY the
' signal. If this ever reports `exit`, the watch has changed the disposition of
' a program that never asked for it, which is the regression the watch form
' exists to prevent.
program main( args )
    print "ready"
    t = timer.every(60)
    watch(timer.ticks)
        print "tick"
    end watch
end program
