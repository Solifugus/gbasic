' What the terminal draws (tests/run_ui_notify.sh's screen tier): a notice
' over the window's last line, centred.
window w( title: "Notify" )
    text t( label: "Working" )
end window

program main( args )
    ui.open(w)
    ok = ui.notify(w, "Saved to disk", 30)
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "t", "x")
end program
