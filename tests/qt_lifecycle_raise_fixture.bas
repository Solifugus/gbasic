' A raise inside a `ui` handler ends that handler and not the program
' (tests/run_ui_lifecycle.sh, tier [C] raise): the error is printed on
' standard error, the rest of the handler is skipped, and the window goes on
' answering. With `outside` as its argument the same raise is made by `main`
' itself, the control: an uncaught raise there ends the program, exit 1.
window w( title: "Raise" )
    column
        button b( label: "Go" )
    end column
    on b.pressed
        G.presses = G.presses + 1
        print "handler runs " + string(G.presses)
        x = [1][5]
        print "not reached"
    end on
end window

program main( args )
    G = { presses: 0 }
    ui.open(w)
    ui.invoke(w, "b", "press")
    print "after the first press"
    ui.invoke(w, "b", "press")
    print "after the second press, still open: " + string(ui.is_open(w))
    if count(args) > 0 and args[0] = "outside" then
        x = [1][5]
    end if
    ui.close(w)
    print "the end"
end program
