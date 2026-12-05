' A table's or form's subject as a FIELD (docs/compatibility_1_0.md §5.2
' question 35, scifi-writer's ask): `table parts to show g.rows`. State lives
' in one record a handler changes, and a handler cannot rebind main's
' variable, so a list in a variable had to be emptied and refilled in place;
' over `g.rows` a handler replaces it, `g.rows = ...`, and refreshes. Output
' compared with tests/qt_subject_path_test.out, read by hand, on every backend.
window w( title: "Subject path" )
    column
        table parts to show g.rows
            field name( label: "Name" )
        end table
        form to edit g.story
            field title( label: "Title" )
        end form
        button other( text: "Open another" )
    end column
    on other.pressed
        g.rows = [ { name: "c" }, { name: "d" }, { name: "e" } ]
        ui.refresh(w, "parts")
    end on
end window

window missing( title: "Missing" )
    column
        table parts to show g.rowz
            field name( label: "Name" )
        end table
    end column
end window

program main()
    if not ui.can_display() then
        print "NODISPLAY"
        return
    end if
    g = { rows: [ { name: "a" }, { name: "b" } ], story: { title: "First" } }
    print "declared: " + string(ui.check(w))
    ui.open(w)
    print "rows " + string(ui.read(w, "parts", "count")) + ", the first " + ui.cell(w, "parts", 0, "name") + ", title " + ui.read(w, "title")
    ui.invoke(w, "other", "press")
    print "after a handler replaced g.rows: " + string(ui.read(w, "parts", "count")) + ", the first " + ui.cell(w, "parts", 0, "name")
    g.rows = [ { name: "z" } ]
    ui.refresh(w, "parts")
    print "after main replaced it: " + string(ui.read(w, "parts", "count")) + ", the first " + ui.cell(w, "parts", 0, "name")
    ui.write(w, "title", "Second")
    print "the form folds back: " + ui.subject(w, "g.story").title
    ui.close(w)

    on error goto next
    ui.open(missing)
    said = "no error"
    if error then
        said = error.message
    end if
    print said
end program
