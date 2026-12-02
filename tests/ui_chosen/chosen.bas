' A list with one or many chosen (docs/ui_widgets_1_0.md §3 #7), and a table
' as a checklist (scifi-writer's findings, 2026-11-28): a table declared
' `multi: true` keeps a set of chosen rows, `ui.selected` answering them as a
' list and `ui.select` taking one; Space or a press toggles a row. A boolean
' is a check box in its cell; a cell reads back as its column's kind, a
' program puts one with `ui.cell(win, table, row, column, value)`, a table
' says `changed` when a cell moves, and `ui.subject` takes a table's name.
' Run on every backend (tests/run_ui_chosen.sh).
window w( title: "Chosen" )
    table picks( multi: true ) to show people
        field name( label: "Name" )
        field age( label: "Age" )
    end table
    table one to show people
        field name( label: "Name" )
    end table
    table checks to edit items
        field done( label: "Done" )
        field what( label: "What" )
        field n( label: "N" )
    end table
    table seen to show items
        field done( label: "Done" )
        field what( label: "What" )
    end table
    ' the `to show` table declared FIRST: the subject is still edited
    table tview to show tasks
        field what( label: "What" )
    end table
    table tedit to edit tasks
        field what( label: "What" )
    end table
    on picks.chosen
        print "    picks chosen: " + string(ui.selected(w, "picks"))
    end on
    on checks.changed
        print "    checks changed"
    end on
end window

function tried_select(table, rows)
    on error goto next
    ui.select(w, table, rows)
    if error then
        print "  " + table + " " + string(rows) + ": refused: " + error.message
    else
        print "  " + table + " " + string(rows) + ": " + string(ui.selected(w, table))
    end if
end function

function tried_put(table, row, column, value)
    on error goto next
    ui.cell(w, table, row, column, value)
    if error then
        print "  put " + table + "[" + string(row) + "]." + column + ": refused: " + error.message
    else
        v = ui.cell(w, table, row, column)
        print "  put " + table + "[" + string(row) + "]." + column + " " + string(value) + ": " + string(v) + " (" + type(v) + ")"
    end if
end function

function press(table, ks)
    for each k in ks
        pressed = ui.key(w, table, k)
    end for
    print "  " + table + " after " + join(ks, " ") + ": " + string(ui.selected(w, table))
end function

program main( args )
    people = [{ name: "Ada", age: 36 }, { name: "Brian", age: 41 }, { name: "Cleo", age: 29 }, { name: "Dev", age: 50 }]
    items = [{ done: false, what: "outline", n: 1 }, { done: true, what: "draft", n: 2 }, { done: false, what: "revise", n: 3 }]
    tasks = [{ what: "plan" }]
    ui.open(w)
    print "many:"
    print "  multi: " + string(ui.read(w, "picks", "multi")) + ", one's: " + string(ui.read(w, "one", "multi"))
    print "  none chosen: " + string(ui.selected(w, "picks"))
    tried_select("picks", [2, 0])
    tried_select("picks", [0, 2])
    tried_select("picks", [])
    tried_select("picks", [3, 9])
    tried_select("picks", [1.5])
    tried_select("one", [1])
    ui.select(w, "picks", 1)
    print "  one row chosen: " + string(ui.selected(w, "picks"))
    print "keys:"
    press("picks", ["Down", "Space"])
    press("picks", ["Down"])
    press("picks", ["Space"])
    press("picks", ["Up", "Space"])
    print "clicked:"
    ui.click(w, "picks", 0)
    print "  after a click on 0: " + string(ui.selected(w, "picks"))
    print "turned:"
    ui.set(w, "picks", "multi", false)
    print "  off: " + string(ui.selected(w, "picks"))
    ui.set(w, "picks", "multi", true)
    print "  on: " + string(ui.selected(w, "picks"))
    print "cells by kind:"
    for each c in ["done", "what", "n"]
        v = ui.cell(w, "checks", 0, c)
        print "  checks[0]." + c + ": " + string(v) + " (" + type(v) + ")"
    end for
    v = ui.cell(w, "picks", 1, "age")
    print "  picks[1].age: " + string(v) + " (" + type(v) + ")"
    print "put:"
    tried_put("checks", 0, "done", true)
    tried_put("checks", 0, "done", true)
    tried_put("checks", 2, "what", "rewrite")
    tried_put("checks", 2, "n", 30)
    tried_put("seen", 1, "done", false)
    tried_put("checks", 7, "done", true)
    print "ticked:"
    ui.select(w, "checks", 1, 0)
    pressed = ui.key(w, "checks", "Space")
    print "  checks[1].done: " + string(ui.cell(w, "checks", 1, "done"))
    ui.select(w, "seen", 0, 0)
    pressed = ui.key(w, "seen", "Space")
    print "  seen[0].done, not editable: " + string(ui.cell(w, "seen", 0, "done"))
    print "subject:"
    for each r in ui.subject(w, "checks")
        print "  " + string(r.done) + " " + type(r.done) + " " + r.what + " " + string(r.n) + " " + type(r.n)
    end for
    print "  by its subject: " + string(len(ui.subject(w, "items")))
    tasks_now = ui.cell(w, "tedit", 0, "what", "edited")
    print "  shown first, edited after: " + ui.subject(w, "tasks")[0].what
    print "refreshed:"
    items[0].done = false
    ui.refresh(w, "checks")
    print "  checks[0].done: " + string(ui.cell(w, "checks", 0, "done"))
    ui.select(w, "picks", [0, 3])
    people = [people[0], people[1]]
    ui.refresh(w, "picks")
    print "  picks after two rows went: " + string(ui.selected(w, "picks"))
    ui.close(w)
end program
