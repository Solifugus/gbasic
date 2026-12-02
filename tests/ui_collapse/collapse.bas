' A collapsible group (docs/ui_widgets_1_0.md §3 #10): a `group` declaring
' `collapsible: true` opens and shuts, `collapsed: true` starting it shut; a
' named one (`group extra "Extra"( ... )`) is read and turned by `collapsed`,
' says `changed` when it moves, and shut it is as small as its title, its
' parts gone until it opens -- a part the program hid stays hidden. Run on
' every backend (tests/run_ui_collapse.sh).
window w( title: "Collapse" )
    column
        group extra "Extra"( collapsible: true )
            field a( label: "A" )
            button b( label: "B" )
        end group
        group other "Other"( collapsible: true, collapsed: true )
            field c( label: "C" )
        end group
        group plain "Plain"
            field d( label: "D" )
        end group
    end column
    on extra.changed
        print "    extra changed: collapsed " + string(ui.read(w, "extra", "collapsed"))
    end on
end window

function tried(part, value)
    on error goto next
    ui.set(w, part, "collapsed", value)
    if error then
        print "  " + part + " " + string(value) + ": refused: " + error.message
    else
        print "  " + part + " " + string(value) + ": collapsed " + string(ui.read(w, part, "collapsed"))
    end if
end function

program main( args )
    ui.open(w)
    print "opened: extra " + string(ui.read(w, "extra", "collapsed")) + ", other " + string(ui.read(w, "other", "collapsed")) + ", plain " + string(ui.read(w, "plain", "collapsed"))
    open_height = ui.read(w, "extra", "height")
    print "set:"
    tried("extra", true)
    shut_height = ui.read(w, "extra", "height")
    print "  shut is smaller: " + string(shut_height < open_height)
    print "  declared shut, as small: " + string(ui.read(w, "other", "height") = shut_height)
    tried("extra", true)
    tried("extra", false)
    print "  open is taller than shut: " + string(ui.read(w, "extra", "height") > shut_height)
    tried("plain", true)
    print "hidden by the program:"
    ui.set(w, "b", "visible", false)
    tried("extra", true)
    tried("extra", false)
    print "  a " + string(ui.read(w, "a", "visible")) + ", b " + string(ui.read(w, "b", "visible"))
    print "keys:"
    pressed = ui.key(w, "extra", "Space")
    print "  Space: collapsed " + string(ui.read(w, "extra", "collapsed"))
    pressed = ui.key(w, "extra", "Space")
    print "  Space again: collapsed " + string(ui.read(w, "extra", "collapsed"))
    ui.close(w)
end program
