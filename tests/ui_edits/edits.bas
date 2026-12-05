' A source's edits (Studio, 2026-12-01): `edits: true`, and ui.edits(win,
' part) answers { edits, lost }, each edit { line, column, line2, column2,
' removed, inserted } in the text as it was just before it. THE ORACLE CANNOT
' READ THE OUTPUT: each step's log is applied to the text before the step, by
' this program's own arithmetic, and must give the text the editor holds.
' Run on every backend (tests/run_ui_edits.sh).
window w( title: "Edits" )
    column
        source ed( edits: true )
        memo plain()
    end column
end window

' a 1-based line and codepoint column of `t`, as a 0-based codepoint index
function index_of(t, line, column)
    lines = split(t, "\n")
    at = 0
    i = 1
    while i < line
        at = at + len(lines[i - 1]) + 1
        i = i + 1
    end while
    return at + column - 1
end function

' the edits applied in order, each to the text the one before left
function replay(t, edits)
    for each e in edits
        a = index_of(t, e.line, e.column)
        b = index_of(t, e.line2, e.column2)
        if mid(t, a, b - a) != e.removed then
            return "REMOVED MISMATCH at " + string(e.line) + ":" + string(e.column)
        end if
        t = mid(t, 0, a) + e.inserted + mid(t, b, len(t) - b)
    end for
    return t
end function

' `show`: print the edits themselves where every backend makes one edit of
' the step; else the verdict alone, since a backend may report a step as one
' edit or several (Qt joins ui.replace_text's ranges), each right
function took(label, before, show)
    got = ui.edits(w, "ed")
    now = ui.read(w, "ed")
    r = replay(before, got.edits)
    verdict = "ok"
    if r != now then
        verdict = "MISMATCH: replayed [" + replace(r, "\n", "|") + "] holds [" + replace(now, "\n", "|") + "]"
    end if
    shown = []
    for each e in got.edits
        append(shown, string(e.line) + ":" + string(e.column) + "-" + string(e.line2) + ":" + string(e.column2) + " -[" + replace(e.removed, "\n", "|") + "] +[" + replace(e.inserted, "\n", "|") + "]")
    end for
    if show then
        print label + ": " + join(shown, ", ") + (" LOST" if got.lost else "") + " -- " + verdict
    else
        print label + ": " + verdict
    end if
    return now
end function

program main( args )
    ui.open(w)
    t = took("opened", "", false)
    ui.write(w, "ed", "alpha\nbeta\ngamma")
    t = took("written", t, false)
    ui.replace_text(w, "ed", { line: 2, column: 1, line2: 2, column2: 5, text: "BETA" })
    t = took("a word replaced", t, true)
    ui.replace_text(w, "ed", [{ line: 1, column: 6, line2: 2, column2: 1, text: " " },
                              { line: 3, column: 6, line2: 3, column2: 6, text: "\ndelta" }])
    t = took("two at once, a line joined and one added", t, false)
    ui.replace_text(w, "ed", { line: 1, column: 1, line2: 1, column2: 1, text: "😀é" })
    t = took("outside the BMP and accented, inserted", t, true)
    ui.replace_text(w, "ed", { line: 1, column: 1, line2: 1, column2: 2, text: "" })
    t = took("the emoji removed", t, true)
    ui.set(w, "ed", "caret", { line: 1, column: 1 })
    k = ui.key(w, "ed", "x")
    k = ui.key(w, "ed", "y")
    t = took("typed", t, true)
    k = ui.key(w, "ed", "Backspace")
    t = took("a backspace", t, true)
    ui.invoke(w, "ed", "undo")
    t = took("undone", t, false)
    ui.write(w, "ed", "")
    t = took("emptied", t, false)
    ' more than a log holds: said lost, and the next take starts afresh
    i = 0
    while i < 10050
        ui.replace_text(w, "ed", { line: 1, column: 1, line2: 1, column2: 1, text: "z" })
        i = i + 1
    end while
    got = ui.edits(w, "ed")
    print "10050 edits: " + string(count(got.edits)) + " kept, lost " + string(got.lost)
    got = ui.edits(w, "ed")
    print "then: " + string(count(got.edits)) + " kept, lost " + string(got.lost)
    on error goto next
    got = ui.edits(w, "plain")
    if error then
        print "refused: " + error.message
    end if
    on error stop
end program
