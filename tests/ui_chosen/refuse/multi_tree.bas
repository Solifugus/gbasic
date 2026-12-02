window w( title: "T" )
    tree t( multi: true ) to show rows
        field name( label: "Name" )
    end tree
end window
rows = [{ name: "a" }]
ui.open(w)
