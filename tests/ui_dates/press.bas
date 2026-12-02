' A press on a date field's ▾ in a real terminal (tests/ui_dates/press.py).
window w( title: "Press" )
    form to edit r
        field due( label: "Due", type: {date} )
    end form
    on due.changed
        print to error "due " + ui.read(w, "due")
    end on
end window

program main( args )
    r = { due: {date}"2026-12-01" }
    ui.open(w)
    print to error "ready"
    ui.run()
end program
