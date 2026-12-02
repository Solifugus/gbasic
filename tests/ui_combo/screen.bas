' What the terminal draws (tests/run_ui_combo.sh's screen tier): an
' editable choice holding typed text, beside one holding an item.
window w( title: "Combo" )
    form to edit r
        choice city( label: "City", options: ["Austin", "Boston"], editable: true )
        choice town( label: "Town", options: ["Austin", "Boston"], editable: true )
    end form
end window

program main( args )
    r = { city: "Boston", town: "" }
    ui.open(w)
    ui.write(w, "town", "Waco, typed")
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "city", "x")
end program
