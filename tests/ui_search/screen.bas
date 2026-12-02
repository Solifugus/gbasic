' What the terminal draws (tests/run_ui_search.sh's screen tier): a
' clearable field holding text (× at its end) and an empty one (no ×).
window w( title: "Search" )
    form to edit r
        field q( label: "Find", clearable: true )
        field e( label: "Empty", clearable: true )
    end form
end window

program main( args )
    r = { q: "moon", e: "" }
    ui.open(w)
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "q", "x")
end program
