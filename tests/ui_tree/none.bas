' A tree choosing nothing (tests/run_ui_tree.sh, tier none): `ui.select(win,
' tree, unknown)` chooses no row, as the reference says of a table and a tree
' alike -- it was refused as "no such row" (scifi-writer's findings) -- and
' says `chosen` once, only when a row was chosen. Run on every backend.
window w( title: "T" )
    tree t to show rows
        field name( label: "N" )
    end tree
    on t.chosen
        print "  chosen: " + string(ui.selected(w, "t"))
    end on
end window
rows = [{ name: "a" }, { name: "b" }]
ui.open(w)
ui.select(w, "t", 1)
print "picked: " + string(ui.selected(w, "t"))
ui.select(w, "t", unknown)
print "none: " + string(ui.selected(w, "t"))
ui.select(w, "t", unknown)
print "none again: " + string(ui.selected(w, "t"))
