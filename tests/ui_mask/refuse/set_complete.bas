window w( title: "T" )
    field f( label: "F", mask: "999" )
end window
ui.open(w)
ui.set(w, "f", "complete", true)
