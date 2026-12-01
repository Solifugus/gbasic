window w( title: "W" )
    column
        choice mode( options: ["a", "b"], radios: "sideways" )
    end column
end window

program main( args )
    ui.open(w)
end program
