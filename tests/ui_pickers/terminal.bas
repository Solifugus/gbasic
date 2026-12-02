' The pickers on a backend without them (tests/run_ui_pickers.sh, tier [T]
' terminal): each answers unknown and the program goes on, said once a site
' (2129); ui.can says so beforehand.
window w( title: "Pickers" )
    text t( label: "Choose" )
end window

program main( args )
    ui.open(w)
    print "can: " + string(ui.can("pickers"))
    for i = 1 to 2
        print "colour: " + string(ui.choose_color(w, "#336699"))
        print "font: " + string(ui.choose_font(w))
    end for
    print "went on"
    ui.close(w)
end program
