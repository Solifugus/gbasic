' A table's current cell (Studio, for Matthew's data view, 2026-12-01):
' ui.current answers { row, column } from 0, or unknown; ui.select with a
' column moves it; a move along a row is a `chosen`, as a row's is. Run on
' every backend (tests/run_ui_current.sh).
window w( title: "Ship" )
    table grid to show rows
        field id( label: "id" )
        field name( label: "name" )
        field ship_date( label: "ship_date" )
    end table
    on grid.chosen
        c = ui.current(w, "grid")
        if is_unknown(c) then
            print "  chosen: no cell"
        else
            print "  chosen: row " + string(c.row) + ", column " + string(c.column) + " \"" + ui.heading(w, "grid", c.column) + "\""
        end if
    end on
end window

function at(label)
    c = ui.current(w, "grid")
    if is_unknown(c) then
        print label + ": unknown"
    else
        print label + ": row " + string(c.row) + " column " + string(c.column)
    end if
end function

program main( args )
    rows = [{ id: 1, name: "ann", ship_date: "2026-12-01" },
            { id: 2, name: "bob", ship_date: "2026-12-02" },
            { id: 3, name: "cy", ship_date: "2026-12-03" }]
    ui.open(w)
    at("opened")
    ui.select(w, "grid", 1, 2)
    at("select 1, 2")
    ui.select(w, "grid", 1, 0)
    at("the same row, column 0")
    k = ui.key(w, "grid", "Right")
    at("Right")
    k = ui.key(w, "grid", "Down")
    at("Down")
    on error goto next
    ui.select(w, "grid", 1, 9)
    if error then
        print "refused: " + error.message
    end if
    x = ui.current(w, "nope")
    if error then
        print "refused: " + error.message
    end if
    on error stop
end program
