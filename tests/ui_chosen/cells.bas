' Typing into a held `to edit` table's cells in a real terminal
' (tests/ui_chosen/cells.py).
window w( title: "Cells" )
    table items to edit rows
        field what( label: "What" )
        field n( label: "N" )
    end table
    on items.changed
        said = ""
        for each r in ui.subject(w, "items")
            said = said + r.what + "=" + string(r.n) + " "
        end for
        print to error "items " + said
    end on
end window

program main( args )
    rows = [{ what: "outline", n: 1 }, { what: "draft", n: 2 }]
    ui.open(w)
    print to error "ready"
    ui.run()
end program
