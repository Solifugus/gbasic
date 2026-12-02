window w( title: "T" )
    table t to edit rows
        field done( label: "Done" )
    end table
end window
rows = [{ done: false }]
ui.open(w)
ui.cell(w, "t", 0, "done", 1)
