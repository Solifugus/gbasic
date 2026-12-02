' What the terminal draws (tests/run_ui_collapse.sh's screen tier): an open
' collapsible group (▾), a shut one (▸, its parts not drawn), a plain one.
window w( title: "Collapse" )
    column
        group extra "Extra"( collapsible: true )
            field a( label: "A" )
        end group
        group other "Other"( collapsible: true, collapsed: true )
            field c( label: "C" )
        end group
        group plain "Plain"
            field d( label: "D" )
        end group
    end column
end window

program main( args )
    ui.open(w)
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "a", "x")
end program
