' Radio buttons (docs/ui_widgets_1_0.md §3 #1; Studio's Find window): a
' `choice` with `radios:` is a choice drawn as one radio per item -- the same
' text, index, list, event and binding -- across by default, `"down"` to
' stack them. Run on every backend (tests/run_ui_radios.sh).
window find( title: "Find" )
    form to edit settings
        choice mode( label: "Search mode", options: ["Normal", "Extended", "Regular expression"], radios: true )
        choice op( label: "Do", radios: "down" )
        choice plain( label: "Plain", options: ["a", "b"] )
    end form
    on mode.changed
        print "  changed: mode is " + ui.read(find, "mode", "text")
    end on
    on op.changed
        print "  changed: op is " + ui.read(find, "op", "text")
    end on
end window

function state(label)
    print label + ": mode [" + ui.read(find, "mode", "text") + "] index " + string(ui.read(find, "mode", "index")) + " checked [" + ui.read(find, "mode", "checked") + "] " + ui.read(find, "mode", "direction") + "; op [" + ui.read(find, "op", "text") + "] checked [" + replace(ui.read(find, "op", "checked"), "\n", "|") + "] " + ui.read(find, "op", "direction")
end function

program main( args )
    settings = { mode: "Regular expression", op: "", plain: "b" }
    ui.open(find)
    state("bound")
    n = ui.options(find, "op", ["Next", "All", "Count", "Mark"])
    print "op filled with " + string(n)
    state("filled")
    ui.write(find, "mode", "Normal")
    state("written")
    k = ui.key(find, "mode", "Right")
    k = ui.key(find, "mode", "Right")
    k = ui.key(find, "mode", "Right")
    state("three Rights, the last past the end")
    k = ui.key(find, "op", "Down")
    k = ui.key(find, "op", "Down")
    k = ui.key(find, "op", "Up")
    state("Down, Down, Up")
    on error goto next
    ui.write(find, "mode", "Fuzzy")
    if error then
        print "refused: " + error.message
    end if
    on error stop
    print "subject: " + json_encode(ui.subject(find, "settings"))
    print "plain choice is no radio group: " + ui.read(find, "plain", "text")
    print "caption: " + ui.label(find, "mode")
end program
