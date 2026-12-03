' run_deprecated.sh: `on warning` decides, as for any warning.
program main(args)
    on warning ignore
    print len("quiet")
    on warning stop
    print len("stopped")
    print "not reached"
end program
