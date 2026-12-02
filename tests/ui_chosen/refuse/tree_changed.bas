window w( title: "T" )
    tree t to show rows
        field name( label: "Name" )
    end tree
    on t.changed
        print "no"
    end on
end window
rows = [{ name: "a" }]
ui.open(w)
