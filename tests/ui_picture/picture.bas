' A picture (docs/ui_widgets_1_0.md §3 #9): `picture logo( file: ... )`, or
' SVG text (`svg:`, a chart's), set at run time as here: `file` and `svg`
' read back as given (the other emptied), `ui.read` answers the file and
' `ui.write` sets it, "" empties it, and a file that is not there is refused.
' args[0] is a folder holding red.png (tests/ui_picture/make_png.py). Run on
' every backend (tests/run_ui_picture.sh); a terminal shows a placeholder.
window w( title: "Picture" )
    column
        picture logo()
        picture chart( svg: "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><rect width='10' height='10' fill='blue'/></svg>" )
    end column
end window

function tried(part, prop, value)
    on error goto next
    ui.set(w, part, prop, value)
    if error then
        print "  " + part + "." + prop + ": refused: " + replace(error.message, args_dir(), "DIR")
    else
        print "  " + part + "." + prop + ": file [" + replace(ui.read(w, part, "file"), args_dir(), "DIR") + "], svg " + string(len(ui.read(w, part, "svg")) > 0)
    end if
end function

function args_dir()
    return g.dir
end function

program main( args )
    g = { dir: args[0] }
    ui.open(w)
    print "opened: logo [" + ui.read(w, "logo") + "], chart's svg " + string(len(ui.read(w, "chart", "svg")) > 0)
    print "set:"
    tried("logo", "file", join_path(args[0], "red.png"))
    print "  read: [" + replace(ui.read(w, "logo"), args[0], "DIR") + "]"
    tried("chart", "file", join_path(args[0], "red.png"))
    tried("logo", "svg", "<svg xmlns='http://www.w3.org/2000/svg' width='4' height='4'/>")
    tried("logo", "file", "")
    tried("logo", "file", join_path(args[0], "nonesuch.png"))
    ui.write(w, "logo", join_path(args[0], "red.png"))
    print "  written: [" + replace(ui.read(w, "logo"), args[0], "DIR") + "]"
    ui.close(w)
end program
