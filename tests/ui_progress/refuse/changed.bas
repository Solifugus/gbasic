window w( title: "P" )
    progress p( max: 10 )
    on p.changed
        print "x"
    end on
end window
program main( args )
    ui.open(w)
end program
