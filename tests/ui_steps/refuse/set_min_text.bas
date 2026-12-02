window w( title: "S" )
    field f( slider: true )
end window
program main( args )
    ui.open(w)
    ui.set(w, "f", "min", "low")
end program
