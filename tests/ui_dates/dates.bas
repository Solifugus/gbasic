' Date, time and datetime entry (docs/ui_widgets_1_0.md §3 #2): a `field`
' whose `type:` is {date}, {time} or {datetime} is the toolkit's own entry,
' a date's with a calendar, reading and writing gBASIC's text for the kind;
' bound by a form as a typed field is; `nothing` shown empty and kept.
' Run on every backend (tests/run_ui_dates.sh).
window w( title: "Dates" )
    form to edit inv
        field due( label: "Due", type: {date} )
        field at( label: "At", type: {time} )
        field sent( label: "Sent", type: {datetime} )
        field note( label: "Note" )
        field gone( label: "Gone" )
    end form
    on due.changed
        print "  changed: due " + ui.read(w, "due")
    end on
end window

function tried(part, text)
    on error goto next
    ui.write(w, part, text)
    if error then
        print "  refused: " + error.message
    else
        print "  " + part + " <- " + text + " reads [" + ui.read(w, part) + "]"
    end if
end function

program main( args )
    inv = { due: {date}"2026-12-01", at: {time}"09:30:00", sent: nothing, note: "x", gone: nothing }
    ui.open(w)
    print "bound: due [" + ui.read(w, "due") + "] at [" + ui.read(w, "at") + "] sent [" + ui.read(w, "sent") + "] gone [" + ui.read(w, "gone") + "]"
    print "captions: " + ui.label(w, "due") + ", " + ui.label(w, "at") + ", " + ui.label(w, "sent")
    tried("due", "2027-01-15")
    tried("due", "2027-02-30")
    tried("due", "15/01/2027")
    tried("due", "2027-01-15 10:00:00")
    tried("at", "17:05")
    tried("at", "25:00")
    tried("sent", "2026-12-01 14:02:11")
    tried("sent", "2026-12-01T09:00:00")
    tried("sent", "2026-12-01")
    tried("sent", "")
    s = ui.subject(w, "inv")
    print "subject: due " + string(s.due) + " at " + string(s.at) + " sent " + string(s.sent) + " gone " + string(s.gone) + " (" + type(s.gone) + ")"
end program
