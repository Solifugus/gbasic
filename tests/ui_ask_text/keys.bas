' Typing into ui.ask's box in a real terminal (tests/ui_ask_text/keys.py).
window w( title: "Keys" )
    text t( label: "Ask me" )
end window

program main( args )
    ui.open(w)
    print to error "ready"
    print to error "one " + string(ui.ask(w, "Your name?"))
    print to error "two " + string(ui.ask(w, "Your town?", "Austin"))
    print to error "three " + string(ui.ask(w, "Again?", "x"))
    ui.close(w)
end program
