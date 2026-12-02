' Presses on a stepped field in a real terminal (tests/ui_steps/mouse.py):
' ▲ and ▼ step a spin box, a press on a slider's track puts the knob there.
window w( title: "Mouse" )
    form to edit r
        field qty( label: "Qty", step: 2, min: 0, max: 10 )
        field vol( label: "Vol", slider: true, step: 10 )
    end form
    on qty.changed
        print to error "qty " + ui.read(w, "qty")
    end on
    on vol.changed
        print to error "vol " + ui.read(w, "vol")
    end on
end window

program main( args )
    r = { qty: 4, vol: 50 }
    ui.open(w)
    print to error "ready"
    ui.run()
end program
