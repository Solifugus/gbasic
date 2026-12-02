' Typing and the list in a real terminal (tests/ui_combo/keys.py).
window w( title: "Keys" )
    form to edit r
        choice city( label: "City", options: ["Austin", "Boston", "Chicago"], editable: true )
    end form
    on city.changed
        print to error "city " + ui.read(w, "city")
    end on
end window

program main( args )
    r = { city: "" }
    ui.open(w)
    print to error "ready"
    ui.run()
end program
