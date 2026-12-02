' Presses on a collapsible group's title in a real terminal
' (tests/ui_collapse/mouse.py).
window w( title: "Mouse" )
    column
        group extra "Extra"( collapsible: true )
            field a( label: "A" )
        end group
        group other "Other"( collapsible: true, collapsed: true )
            field c( label: "C" )
        end group
    end column
    on extra.changed
        print to error "extra " + string(ui.read(w, "extra", "collapsed"))
    end on
    on other.changed
        print to error "other " + string(ui.read(w, "other", "collapsed"))
    end on
end window

program main( args )
    ui.open(w)
    print to error "ready"
    ui.run()
end program
