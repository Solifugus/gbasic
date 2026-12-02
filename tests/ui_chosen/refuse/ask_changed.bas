window w( title: "T" )
    table t to ask cell_of
        field name( label: "Name" )
    end table
    on t.changed
        print "no"
    end on
end window
function cell_of(row, column)
    return "x"
end function
ui.open(w)
