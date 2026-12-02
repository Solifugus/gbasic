' A press on a clearable field's × in a real terminal (tests/ui_search/mouse.py).
window w( title: "Mouse" )
    form to edit r
        field q( label: "Find", clearable: true )
    end form
    on q.changed
        print to error "q [" + ui.read(w, "q") + "]"
    end on
end window

program main( args )
    r = { q: "moon" }
    ui.open(w)
    print to error "ready"
    ui.run()
end program
