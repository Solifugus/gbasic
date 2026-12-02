' The `calendar` part (docs/ui_widgets_1_0.md §3 #3): a month always shown,
' holding a date as a date field does -- read and written as gBASIC writes
' one, `changed` when it moves, bound by a form as a date, today (UTC) until
' told otherwise. Run on every backend (tests/run_ui_calendar.sh).
window w( title: "Calendar" )
    form to edit r
        calendar due( label: "Due" )
    end form
    on due.changed
        print "  changed: " + ui.read(w, "due")
    end on
end window

function tried(text)
    on error goto next
    ui.write(w, "due", text)
    if error then
        print "  refused: " + error.message
    else
        print "  wrote " + text + ", reads " + ui.read(w, "due")
    end if
end function

program main( args )
    r = { due: {date}"2026-12-01" }
    ui.open(w)
    print "bound: " + ui.read(w, "due") + ", caption " + ui.label(w, "due")
    tried("2027-02-28")
    tried("2027-02-30")
    tried("2027-02-28 10:00:00")
    k = ui.key(w, "due", "Right")
    k = ui.key(w, "due", "Down")
    k = ui.key(w, "due", "PgDown")
    print "by keys: " + ui.read(w, "due")
    s = ui.subject(w, "r")
    print "subject: " + string(s.due) + " (" + type(s.due) + ")"
end program
