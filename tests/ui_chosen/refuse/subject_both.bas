window w( title: "T" )
    form to edit rows
        field name( label: "Name" )
    end form
    table rows to show items
        field name( label: "Name" )
    end table
end window
rows = { name: "a" }
items = [{ name: "b" }]
ui.open(w)
s = ui.subject(w, "rows")
