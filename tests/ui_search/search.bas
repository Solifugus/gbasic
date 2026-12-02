' A search field (docs/ui_widgets_1_0.md §3 #12): a `field` declaring
' `clearable: true` has a clear button at its end while it holds text (Qt's,
' the terminal's ×), and Escape empties it too -- an empty one leaves Escape
' to the window. `changed` when it is emptied, as when typed into. Run on
' every backend (tests/run_ui_search.sh).
window w( title: "Search" )
    form to edit r
        field q( label: "Find", clearable: true )
        field plain( label: "Plain" )
    end form
    on q.changed
        print "    q changed: [" + ui.read(w, "q") + "]"
    end on
end window

function tried(part, value)
    on error goto next
    ui.set(w, part, "clearable", value)
    if error then
        print "  " + part + " " + string(value) + ": refused: " + error.message
    else
        print "  " + part + " " + string(value) + ": clearable " + string(ui.read(w, part, "clearable"))
    end if
end function

program main( args )
    r = { q: "moon", plain: "x" }
    ui.open(w)
    print "opened: [" + ui.read(w, "q") + "], clearable " + string(ui.read(w, "q", "clearable")) + ", plain's " + string(ui.read(w, "plain", "clearable"))
    print "escape:"
    pressed = ui.key(w, "q", "Escape")
    print "  q now [" + ui.read(w, "q") + "]"
    pressed = ui.key(w, "q", "Escape")
    print "  empty, Escape again: [" + ui.read(w, "q") + "]"
    pressed = ui.key(w, "plain", "Escape")
    print "  plain keeps [" + ui.read(w, "plain") + "]"
    print "set:"
    tried("plain", true)
    ui.write(w, "plain", "y")
    pressed = ui.key(w, "plain", "Escape")
    print "  plain now [" + ui.read(w, "plain") + "]"
    tried("plain", false)
    ui.write(w, "plain", "z")
    pressed = ui.key(w, "plain", "Escape")
    print "  plain keeps [" + ui.read(w, "plain") + "]"
    print "bound:"
    ui.write(w, "q", "sun")
    pressed = ui.key(w, "q", "Escape")
    s = ui.subject(w, "r")
    print "  r.q [" + s.q + "]"
    ui.close(w)
end program
