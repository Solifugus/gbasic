' STUDIO'S FIND-AND-REPLACE REQUESTS (docs/qt_gui_design.md §0.36): a part's
' caption, whitespace shown, a range selected, edits as one undo step, every
' match marked, and a left click. Under QT_QPA_PLATFORM=offscreen.
'
' THE ORACLE IS QT, never the call's own arguments: `ui.label` finds the QLabel
' whose buddy is the part, `ui.read(..., "whitespace")` reads the document's
' text option, `ui.selection` and `ui.highlights` read the cursor and the extra
' selections back, an undo is Qt's own `undo` slot, and a click is a mouse
' press Qt turns into `itemClicked` itself. Each claim sits beside a control.

function check(what, got, want)
    g.checks = g.checks + 1
    if string(got) = string(want) then
        print "ok   " + what
    else
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

function refusal(win, verb, part, a)
    on error goto handle
    if verb = "select_text" then
        r = ui.set(win, part, "selection", { line: a[0], column: a[1], line2: a[2], column2: a[3] })
    end if
    if verb = "replace_text" then
        r = ui.replace_text(win, part, a)
    end if
    if verb = "highlight_text" then
        r = ui.highlight_text(win, part, a)
    end if
    if verb = "whitespace" then
        r = ui.set(win, part, "whitespace", true)
    end if
    if verb = "click" then
        r = ui.click(win, part, a)
    end if
    return "ACCEPTED"
handle:
    m = error.message
    error.clear()
    return m
end function

window app( title: "Find", width: 640, height: 640 )
    column( margin: 8 )
        form to edit person
            field who( label: "Name" )
            choice licence( label: "Licence", options: ["Apache-2.0", "MIT"] )
            memo about( label: "About" )
            check agree( label: "I agree" )
            field bare()
        end form
        row
            choice pick( label: "Pick", options: ["a", "b"] )
            field near( label: "Near" )
        end row
        cells
            row
                choice cell_pick( label: "Cell", options: ["x"] )
            end row
        end cells
        memo log( label: "You are in the cellar." )
        source ed( language: "gBASIC" )
        memo notes()
        button go( text: "Go" )
        tree files to show rows
            field name( label: "File" )
        end tree
        table grid to show rows
            field name( label: "File" )
        end table
    end column

    on grid.activated
        g.cell_clicked = g.cell_clicked + 1
        g.cell_row = ui.selected(app, "grid")
    end on

    on files.activated
        g.item_clicked = g.item_clicked + 1
        g.clicked_row = ui.selected(app, "files")
    end on

    on go.pressed
        g.go = g.go + 1
    end on
end window

program main()
    if not ui.can_display() then
        print "NODISPLAY"
        return
    end if
    g = { checks: 0, bad: 0, item_clicked: 0, clicked_row: -1, go: 0, cell_clicked: 0, cell_row: -1 }
    person = { who: "", licence: "MIT", about: "", agree: false, bare: "" }
    rows = [ { name: "a.bas" }, { name: "b.bas" }, { name: "c.bas" } ]
    ui.open(app)

    print "-- CAPTIONS: the label beside a part, read from Qt"
    check("a field in a form has its row label", ui.label(app, "who"), "Name")
    check("a CHOICE in a form has its row label (Studio's licence)",
          ui.label(app, "licence"), "Licence")
    check("a memo in a form: the label is the row's caption", ui.label(app, "about"), "About")
    check("  and not the memo's text", ui.read(app, "about"), "")
    check("a check keeps its label as its own text, no caption",
          is_unknown(ui.label(app, "agree")), true)
    check("  (control: that text is there)", ui.read(app, "agree", "text"), "I agree")
    check("a field with no label has none", is_unknown(ui.label(app, "bare")), true)
    check("a choice in a row has its caption", ui.label(app, "pick"), "Pick")
    check("a field in a row has its caption", ui.label(app, "near"), "Near")
    check("a choice in cells has its caption", ui.label(app, "cell_pick"), "Cell")
    check("a memo outside a form keeps its label as text",
          ui.read(app, "log"), "You are in the cellar.")
    check("  with no caption", is_unknown(ui.label(app, "log")), true)

    print ""
    print "-- WHITESPACE: a setting read back from the document's text option"
    check("off by default", ui.read(app, "ed", "whitespace"), false)
    r = ui.set(app, "ed", "whitespace", true)
    check("on, on a source", ui.read(app, "ed", "whitespace"), true)
    check("  control: another editor is untouched", ui.read(app, "notes", "whitespace"), false)
    r = ui.set(app, "notes", "whitespace", true)
    check("on, on a memo", ui.read(app, "notes", "whitespace"), true)
    r = ui.set(app, "ed", "whitespace", false)
    check("and off again", ui.read(app, "ed", "whitespace"), false)
    check("refused on a field",
          refusal(app, "whitespace", "who", nothing),
          "ui.set: `whitespace` is a setting of a `source` or a `memo`, and `who` is neither")

    print ""
    print "-- SELECTING A RANGE"
    nl = chr(10)
    ui.write(app, "ed", "let x = 1" + nl + "print x" + nl + "x = x + 1")
    check("nothing is selected at first", is_unknown(ui.read(app, "ed", "selection")), true)
    r = ui.set(app, "ed", "selection", { line: 2, column: 7, line2: 2, column2: 8 })
    s = ui.read(app, "ed", "selection")
    check("the selected text is Qt's", s.text, "x")
    check("  and the range reads back", [s.line, s.column, s.line2, s.column2], [2, 7, 2, 8])
    c = ui.read(app, "ed", "caret")
    check("the caret is at the range's end, selecting", [c.line, c.column, c.selecting], [2, 8, true])
    r = ui.set(app, "ed", "selection", { line: 1, column: 5, line2: 2, column2: 6 })
    check("a range across lines reads with a line feed",
          ui.read(app, "ed", "selection").text, "x = 1" + nl + "print")
    r = ui.set(app, "ed", "selection", { line: 1, column: 1, line2: 1, column2: 999 })
    check("a column past its line clamps to the line's end",
          ui.read(app, "ed", "selection").text, "let x = 1")
    check("a line past the end is refused, with the real length",
          refusal(app, "select_text", "ed", [9, 1, 9, 2]),
          "ui.set of \"selection\": that line is past the end -- this editor holds 3")
    check("a range ending before it starts is refused",
          refusal(app, "select_text", "ed", [2, 3, 1, 1]),
          "ui.set of \"selection\": a range ends before it starts -- give the earlier position first")
    check("refused on a button",
          refusal(app, "select_text", "go", [1, 1, 1, 2]),
          "ui.set of \"selection\": only a `source` or a `memo` holds text to select, and `go` is neither")

    print ""
    print "-- COLUMNS COUNT CODEPOINTS, as len and regex do"
    star = chr(127775)
    ui.write(app, "notes", star + "ab")
    r = ui.set(app, "notes", "selection", { line: 1, column: 2, line2: 1, column2: 3 })
    check("column 2 is after the emoji (Qt counts it as two)", ui.read(app, "notes", "selection").text, "a")
    r = ui.set(app, "notes", "caret", { line: 1, column: 3 })
    check("and the caret agrees", ui.read(app, "notes", "caret").column, 3)

    print ""
    print "-- REPLACING AS AN EDIT: one undo step"
    original = "let x = 1" + nl + "print x" + nl + "x = x + 1"
    ui.write(app, "ed", original)
    r = ui.replace_text(app, "ed", { line: 2, column: 7, line2: 2, column2: 8, text: "total" })
    check("one edit", ui.read(app, "ed"), "let x = 1" + nl + "print total" + nl + "x = x + 1")
    u = ui.invoke(app, "ed", "undo")
    check("  and Qt's undo restores it", ui.read(app, "ed"), original)
    all = [ { line: 1, column: 5, line2: 1, column2: 6, text: "count" },
            { line: 2, column: 7, line2: 2, column2: 8, text: "count" },
            { line: 3, column: 1, line2: 3, column2: 2, text: "count" },
            { line: 3, column: 5, line2: 3, column2: 6, text: "count" } ]
    r = ui.replace_text(app, "ed", all)
    replaced = "let count = 1" + nl + "print count" + nl + "count = count + 1"
    check("four edits, every position in the text BEFORE the call", ui.read(app, "ed"), replaced)
    u = ui.invoke(app, "ed", "undo")
    check("  and ONE undo restores all four", ui.read(app, "ed"), original)
    u = ui.invoke(app, "ed", "redo")
    check("  and one redo puts them back", ui.read(app, "ed"), replaced)
    ui.write(app, "ed", original)
    r = ui.replace_text(app, "ed", [ { line: 2, column: 1, line2: 2, column2: 1, text: "' " } ])
    check("an empty range inserts", ui.read(app, "ed"), "let x = 1" + nl + "' print x" + nl + "x = x + 1")
    ui.write(app, "ed", original)
    check("overlapping edits are refused, and nothing changes",
          refusal(app, "replace_text", "ed",
                  [ { line: 1, column: 1, line2: 1, column2: 4, text: "a" },
                    { line: 1, column: 3, line2: 1, column2: 6, text: "b" } ]),
          "ui.replace_text: edits 1 and 2 overlap, so the result would depend on their order -- nothing was changed")
    check("  (the text is as it was)", ui.read(app, "ed"), original)
    check("a bad line in edit 2 refuses all of them",
          refusal(app, "replace_text", "ed",
                  [ { line: 1, column: 1, line2: 1, column2: 2, text: "L" },
                    { line: 7, column: 1, line2: 7, column2: 2, text: "Z" } ]),
          "ui.replace_text: edit 2: that line is past the end -- this editor holds 3")
    check("  (and edit 1 did not happen)", ui.read(app, "ed"), original)
    check("an edit with no text is refused",
          refusal(app, "replace_text", "ed", { line: 1, column: 1, line2: 1, column2: 2 }),
          "ui.replace_text: item 1 has no `text` to put in the range")

    print ""
    print "-- MARKING EVERY MATCH: Qt's extra selections, one list per call"
    check("none at first", ui.highlights(app, "ed"), [])
    found = [ { line: 1, column: 5, line2: 1, column2: 6 },
              { line: 3, column: 1, line2: 3, column2: 2 } ]
    r = ui.highlight_text(app, "ed", found)
    check("two marked, read back from Qt", ui.highlights(app, "ed"), found)
    check("  control: the text is unchanged", ui.read(app, "ed"), original)
    check("  and the selection is untouched", is_unknown(ui.read(app, "ed", "selection")), true)
    r = ui.highlight_text(app, "ed", [ { line: 2, column: 7, line2: 2, column2: 8 } ])
    check("a second call replaces the list", ui.highlights(app, "ed"),
          [ { line: 2, column: 7, line2: 2, column2: 8 } ])
    r = ui.highlight_text(app, "ed", [])
    check("[] clears it", ui.highlights(app, "ed"), [])
    check("a bad range refuses the whole list",
          refusal(app, "highlight_text", "ed", [ { line: 5, column: 1, line2: 5, column2: 2 } ]),
          "ui.highlight_text: range 1: that line is past the end -- this editor holds 3")

    print ""
    print "-- A LEFT CLICK: a mouse press Qt turns into itemClicked"
    check("nothing clicked yet", g.item_clicked, 0)
    r = ui.click(app, "files", 2)
    check("clicking row 2 fired itemClicked", g.item_clicked, 1)
    check("  about row 2", g.clicked_row, 2)
    r = ui.click(app, "files", 0)
    check("clicking row 0 fired it again, about row 0", [g.item_clicked, g.clicked_row], [2, 0])
    r = ui.click(app, "grid", 1)
    check("clicking a TABLE row fired cellClicked, about row 1", [g.cell_clicked, g.cell_row], [1, 1])
    r = ui.click(app, "go")
    check("clicking a button fires clicked", g.go, 1)
    r = ui.right_click(app, "files", 1)
    check("control: a right-click does not fire itemClicked", g.item_clicked, 2)
    check("a row past the end is refused",
          refusal(app, "click", "files", 9), "ui.click: that tree has no such row")

    ui.close(app)
    print ""
    print "ok " + string(g.checks) + " checks, " + string(g.bad) + " mismatches"
end program
