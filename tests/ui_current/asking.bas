' The current cell of an asking table (`to ask`), which Studio's data view
' is: a million rows asked for as they are drawn, the cursor's column read
' and moved as a held table's.
window big( title: "Data" )
    table data to ask cell_of
        field id( label: "id" )
        field name( label: "name" )
        field ship_date( label: "ship_date" )
    end table
    on data.chosen
        c = ui.current(big, "data")
        print "  chosen: row " + string(c.row) + ", column " + string(c.column)
    end on
end window

function cell_of(row, column)
    return string(row) + ":" + string(column)
end function

program main( args )
    ui.open(big)
    ui.rows(big, "data", 1000000)
    c = ui.current(big, "data")
    print "opened: " + string(c)
    ui.select(big, "data", 999998, 2)
    c = ui.current(big, "data")
    print "deep down: row " + string(c.row) + " column " + string(c.column)
    k = ui.key(big, "data", "Left")
    k = ui.key(big, "data", "Down")
    c = ui.current(big, "data")
    print "Left, Down: row " + string(c.row) + " column " + string(c.column)
end program
