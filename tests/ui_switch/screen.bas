' What the terminal draws (tests/run_ui_switch.sh's screen tier): a switch
' on, one off, and a plain check beside them.
window w( title: "Switch" )
    column
        check a( label: "Wi-Fi", switch: true )
        check b( label: "Bluetooth", switch: true )
        check c( label: "Plain" )
    end column
end window

program main( args )
    ui.open(w)
    ui.write(w, "a", true)
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "a", "x")
end program
