' Presses and Space in a real terminal (tests/ui_chosen/mouse.py): a press
' toggles a row of a table choosing many, and ticks a check cell.
window w( title: "Mouse" )
    table picks( multi: true ) to show people
        field name( label: "Name" )
    end table
    table checks to edit items
        field done( label: "Done" )
        field what( label: "What" )
    end table
    on picks.chosen
        print to error "picks " + string(ui.selected(w, "picks"))
    end on
    on checks.changed
        ticks = []
        for each r in ui.subject(w, "checks")
            ticks = append(ticks, r.done)
        end for
        print to error "checks " + string(ticks)
    end on
end window

program main( args )
    people = [{ name: "Ada" }, { name: "Brian" }, { name: "Cleo" }]
    items = [{ done: false, what: "outline" }, { done: false, what: "draft" }, { done: false, what: "revise" }]
    ui.open(w)
    print to error "ready"
    ui.run()
end program
