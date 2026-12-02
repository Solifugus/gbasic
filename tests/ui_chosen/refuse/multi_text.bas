window w( title: "T" )
    table t( multi: "yes" ) to show rows
        field name( label: "Name" )
    end table
end window
rows = [{ name: "a" }]
ui.open(w)
