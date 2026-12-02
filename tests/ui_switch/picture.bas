' Qt's picture of a switch (tests/run_ui_switch.sh, tier [Q] picture):
' one on and one off, each captured alone for tests/ui_switch/knob.py.
window w( title: "W" )
    column
        check a( label: "On", switch: true )
        check b( label: "Off", switch: true )
    end column
end window

program main( args )
    ui.open(w)
    ui.write(w, "a", true)
    z = ui.capture(w, args[0] + "/on.png", { part: "a" })
    z = ui.capture(w, args[0] + "/off.png", { part: "b" })
end program
