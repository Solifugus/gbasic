window w( title: "T" )
    tree t to show rows
        field name( label: "Name" )
    end tree
end window
rows = [{ name: "a" }]
ui.open(w)
ui.cell(w, "t", 0, "name", "b")
