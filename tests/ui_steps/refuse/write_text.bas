window w( title: "S" )
    field f( step: 1 )
end window
program main( args )
    ui.open(w)
    ui.write(w, "f", "many")
end program
