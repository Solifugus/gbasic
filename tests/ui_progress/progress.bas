' The `progress` part (docs/ui_widgets_1_0.md §3 #6): how far a piece of work
' has gone, a number of steps out of `max`; no `max` (or 0) is work of a
' length not known. Read as the steps done (nothing while the length is not
' known), written as a number: a fraction dropped towards zero, below 0 or
' past `max` the bar's end. Run on every backend (tests/run_ui_progress.sh).
window w( title: "Progress" )
    form to edit r
        progress files( label: "Loading", max: 200 )
        progress busy( label: "Working" )
    end form
end window

function shown(part)
    return "reads [" + ui.read(w, part) + "] says [" + ui.read(w, part, "text") + "] of " + string(ui.read(w, part, "max"))
end function

function tried(part, value)
    on error goto next
    ui.write(w, part, value)
    if error then
        print "  " + string(value) + ": refused: " + error.message
    else
        print "  " + string(value) + ": " + shown(part)
    end if
end function

function tried_max(part, value)
    on error goto next
    ui.set(w, part, "max", value)
    if error then
        print "  max " + string(value) + ": refused: " + error.message
    else
        print "  max " + string(value) + ": " + shown(part)
    end if
end function

program main( args )
    r = {}
    ui.open(w)
    print "opened: files " + shown("files") + ", busy " + shown("busy") + ", caption " + ui.label(w, "files")
    print "files:"
    tried("files", 50)
    tried("files", 99.9)
    tried("files", 1)
    tried("files", -3)
    tried("files", 250)
    tried("files", "120")
    tried("files", "half")
    tried("files", "")
    tried_max("files", 100)
    tried_max("files", 400)
    tried_max("files", 2.5)
    tried_max("files", -1)
    print "busy:"
    tried("busy", 5)
    tried_max("busy", 10)
    tried("busy", 7)
    tried_max("busy", 0)
    ui.write(w, "files", 52)
    ui.set(w, "busy", "max", 0)
    ' a place is the layout's, so asking for one draws a frame (the
    ' terminal's screen tier reads it)
    x = ui.read(w, "files", "x")
    on error goto next
    ui.set(w, "files", "hint", "x")
    if error then
        print "  hint: refused: " + error.message
    end if
end program
