window w( title: "T" )
    table t to ask cell_of
        field name( label: "Name" )
    end table
end window
function cell_of(row, column)
    return "x"
end function
ui.open(w)
ui.rows(w, "t", 3)
ui.cell(w, "t", 0, "name", "y")
