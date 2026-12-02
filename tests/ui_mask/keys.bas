' Typing into a masked field in a real terminal (tests/ui_mask/keys.py).
window w( title: "Keys" )
    form to edit r
        field ssn( label: "SSN", mask: "999-99-9999" )
    end form
    on ssn.changed
        print to error "ssn [" + ui.read(w, "ssn") + "] " + string(ui.read(w, "ssn", "complete"))
    end on
end window

program main( args )
    r = { ssn: "" }
    ui.open(w)
    print to error "ready"
    ui.run()
end program
