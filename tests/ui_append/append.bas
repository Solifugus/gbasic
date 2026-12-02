' Text added to the end of a memo or source, the view kept (scifi-writer's
' findings, 2026-12-01: a draft streamed in by writing the whole text again
' put the view back at the top each time). `win.append(part, text)`: a view
' showing the end follows it, one scrolled away stays where it was; one
' `changed` and one edit each; undone as one step. Run on every backend
' (tests/run_ui_append.sh).
window w( title: "Append" )
    memo m( max_height: 160, edits: true )
    source s( max_height: 160 )
    field f( label: "F" )
    on m.changed
        tally.said = tally.said + 1
    end on
end window

function numbered(from, count)
    out = ""
    for i = from to from + count - 1
        out = out + "line " + string(i) + "\n"
    end for
    return out
end function

function at_end(part)
    ' where the end is: a position past it is held at it
    was = ui.scrolled(w, part)
    ui.scroll_to(w, part, 100000000)
    last = ui.scrolled(w, part)
    ui.scroll_to(w, part, was)
    return last
end function

function tried(part, text)
    on error goto next
    ui.append(w, part, text)
    if error then
        print "  " + part + ": refused: " + error.message
    else
        print "  " + part + ": added"
    end if
end function

program main( args )
    tally = { said: 0 }
    ui.open(w)
    ui.write(w, "m", numbered(1, 100))
    ui.write(w, "s", numbered(1, 100))
    log = ui.edits(w, "m")
    tally.said = 0
    print "following:"
    for each part in ["m", "s"]
        ui.scroll_to(w, part, 100000000)
        before = ui.scrolled(w, part)
        ui.append(w, part, numbered(101, 50))
        after = ui.scrolled(w, part)
        print "  " + part + ": moved down " + string(after > before) + ", at the new end " + string(after = at_end(part))
    end for
    print "  m changed " + string(tally.said) + " time(s)"
    log = ui.edits(w, "m")
    print "  m's edits: " + string(len(log.edits)) + ", the text added at line " + string(log.edits[0].line) + " column " + string(log.edits[0].column) + ", " + string(len(split(log.edits[0].inserted, "\n")) - 1) + " lines"
    print "staying:"
    for each part in ["m", "s"]
        ui.scroll_to(w, part, 7)
        ui.append(w, part, numbered(151, 50))
        print "  " + part + ": still at " + string(ui.scrolled(w, part))
    end for
    print "the text:"
    t = ui.read(w, "m")
    print "  " + string(len(split(t, "\n")) - 1) + " lines, the last " + split(t, "\n")[199]
    print "  rendered as print: " + string(ui.append(w, "m", 42))
    print "  the last line now " + split(ui.read(w, "m"), "\n")[200]
    print "undone:"
    ui.invoke(w, "m", "undo")
    print "  the last line now " + split(ui.read(w, "m"), "\n")[199]
    ui.invoke(w, "m", "undo")
    print "  " + string(len(split(ui.read(w, "m"), "\n")) - 1) + " lines"
    print "refused:"
    tried("f", "x")
    tried("nonesuch", "x")
    ui.close(w)
end program
