' An editable choice (docs/ui_widgets_1_0.md §3 #8): a `choice` declaring
' `editable: true` is typed into as well as picked from its list; its text is
' what is typed or picked, an item of the list making that item the one
' chosen and anything else none. `changed` when the text moves, typing too.
' Run on every backend (tests/run_ui_combo.sh).
window w( title: "Combo" )
    form to edit r
        choice city( label: "City", options: ["Austin", "Boston", "Chicago"], editable: true )
        choice kind( label: "Kind", options: ["a", "b"] )
    end form
    on city.changed
        print "    city changed: " + ui.read(w, "city")
    end on
end window

function shown()
    return "[" + ui.read(w, "city") + "] index " + string(ui.read(w, "city", "index"))
end function

function tried(part, text)
    on error goto next
    ui.write(w, part, text)
    if error then
        print "  " + part + " " + text + ": refused: " + error.message
    else
        print "  " + part + " " + text + ": " + shown()
    end if
end function

program main( args )
    r = { city: "Boston", kind: "a" }
    ui.open(w)
    print "opened: " + shown() + ", count " + string(ui.read(w, "city", "count"))
    print "written:"
    tried("city", "Chicago")
    tried("city", "Denver")
    tried("city", "Denver")
    tried("city", "Austin")
    tried("kind", "Denver")
    print "set:"
    ui.set(w, "city", "text", "El Paso")
    print "  " + shown()
    ui.set(w, "city", "index", 1)
    print "  " + shown()
    print "typed:"
    ui.write(w, "city", "")
    for each k in ["d", "a", "l"]
        pressed = ui.key(w, "city", k)
    end for
    print "  " + shown()
    pressed = ui.key(w, "city", "Backspace")
    print "  after Backspace: " + shown()
    print "keys:"
    pressed = ui.key(w, "city", "Down")
    print "  Down from typed text: " + shown()
    pressed = ui.key(w, "city", "Down")
    pressed = ui.key(w, "city", "Down")
    pressed = ui.key(w, "city", "Down")
    print "  Down past the end: " + shown()
    pressed = ui.key(w, "city", "Up")
    print "  Up: " + shown()
    print "refilled:"
    ui.options(w, "city", ["Miami", "Reno"])
    print "  " + shown()
    ui.options(w, "city", [])
    print "  emptied: " + shown()
    print "bound:"
    ui.write(w, "city", "Tulsa")
    s = ui.subject(w, "r")
    print "  r.city " + s.city + ", r.kind " + s.kind
    ui.close(w)
end program
