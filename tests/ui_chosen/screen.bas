' What the terminal draws (tests/run_ui_chosen.sh's screen tier): a table
' choosing many, two rows marked and the cursor on a third, and a checklist
' whose booleans are check boxes.
window w( title: "Chosen" )
    row
        table picks( multi: true ) to show people
            field name( label: "Name" )
            field age( label: "Age" )
        end table
        table checks to edit items
            field done( label: "Done" )
            field what( label: "What" )
        end table
    end row
end window

program main( args )
    people = [{ name: "Ada", age: 36 }, { name: "Brian", age: 41 }, { name: "Cleo", age: 29 }]
    items = [{ done: true, what: "outline" }, { done: false, what: "draft" }, { done: false, what: "revise" }]
    ui.open(w)
    ui.select(w, "picks", [0, 2])
    ui.cell(w, "checks", 2, "done", true)
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "picks", "x")
end program
