window w( title: "T" )
    table t to edit rows
        field n( label: "N" )
    end table
end window
rows = [{ n: 1 }]
ui.open(w)
ui.cell(w, "t", 0, "n", "lots")
v = ui.cell(w, "t", 0, "n")
