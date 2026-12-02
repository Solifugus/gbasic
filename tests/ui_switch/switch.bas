' A switch (docs/ui_widgets_1_0.md §3 #13): a `check` declaring
' `switch: true` is drawn as an on/off switch and is a check in every other
' way -- read and written as true or false, `changed` when it turns, Space
' and a press turn it, bound by a form as a boolean. Run on every backend
' (tests/run_ui_switch.sh).
window w( title: "Switch" )
    form to edit r
        check wifi( label: "Wi-Fi", switch: true )
        check plain( label: "Plain" )
    end form
    on wifi.changed
        print "    wifi changed: " + ui.read(w, "wifi")
    end on
end window

function tried(value)
    on error goto next
    ui.write(w, "wifi", value)
    if error then
        print "  " + string(value) + ": refused: " + error.message
    else
        print "  " + string(value) + ": " + ui.read(w, "wifi") + ", checked " + string(ui.read(w, "wifi", "checked"))
    end if
end function

program main( args )
    r = { wifi: true, plain: false }
    ui.open(w)
    print "opened: " + ui.read(w, "wifi") + ", caption " + ui.label(w, "wifi")
    print "written:"
    tried(false)
    tried(false)
    tried(true)
    print "turned:"
    pressed = ui.key(w, "wifi", "Space")
    print "  Space: " + ui.read(w, "wifi")
    ui.invoke(w, "wifi", "press")
    print "  pressed: " + ui.read(w, "wifi")
    ui.set(w, "wifi", "checked", false)
    print "  set: " + ui.read(w, "wifi")
    ui.set(w, "wifi", "enabled", false)
    print "  disabled: " + string(ui.read(w, "wifi", "enabled"))
    print "bound:"
    s = ui.subject(w, "r")
    print "  r.wifi " + string(s.wifi) + " " + type(s.wifi) + ", r.plain " + string(s.plain)
    ui.close(w)
end program
