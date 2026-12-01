' radios: on a part that is not a choice, and a value it cannot take.
window w( title: "W" )
    column
        field name( label: "Name", radios: true )
    end column
end window

program main( args )
    ui.open(w)
end program
