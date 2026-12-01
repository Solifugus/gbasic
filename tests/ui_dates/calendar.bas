' The terminal's calendar for a date field: F4 opens the month, the arrows
' move by a day and a week, PgDn by a month, Enter picks, Escape leaves it.
window w( title: "Calendar" )
    form to edit r
        field due( label: "Due", type: {date} )
        field sent( label: "Sent", type: {datetime} )
    end form
    on due.changed
        print "  changed: due " + ui.read(w, "due")
    end on
end window

program main( args )
    r = { due: {date}"2026-12-01", sent: {datetime}"2026-12-01 14:02:11" }
    ui.open(w)
    k = ui.key(w, "due", "F4")
    k = ui.key(w, "due", "Right")
    k = ui.key(w, "due", "Right")
    k = ui.key(w, "due", "Down")
    k = ui.key(w, "due", "PageDown")
    print "before Enter: [" + ui.read(w, "due") + "]"
    k = ui.key(w, "due", "Enter")
    print "picked: [" + ui.read(w, "due") + "]"
    k = ui.key(w, "due", "F4")
    k = ui.key(w, "due", "Left")
    k = ui.key(w, "due", "Escape")
    print "after Escape: [" + ui.read(w, "due") + "]"
    k = ui.key(w, "sent", "F4")
    k = ui.key(w, "sent", "Up")
    k = ui.key(w, "sent", "Enter")
    print "a datetime keeps its time of day: [" + ui.read(w, "sent") + "]"
    if args[0] = "open" then
        k = ui.key(w, "due", "F4")
    end if
end program
