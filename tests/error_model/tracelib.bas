' A raise INSIDE A LIBRARY, so `library` is pinned on both kinds of frame. The
' companion library lives beside this file, which is the only place `load` looks
' (run_library_depth.sh: beside the loading file, never below it).
load tracehelper
function mine()
    return tracehelper.boom()
end function
program main( args )
    on error goto next
    x = mine()
    if error then
        owners = []
        paths = 0
        for each fr in error.trace
            if fr.library = "" then
                append(owners, fr.name + "=root")
            else
                append(owners, fr.name + "=" + fr.library)
            end if
            if fr.path != "" then
                paths = paths + 1
            end if
        end for
        print "owners: " + join(owners, ",")
        print "frames with a path: " + string(paths) + " of " + string(count(error.trace))
        ' EACH FRAME'S FILE AND LINE NAME ONE PLACE (2026-12-02): boom where it
        ' raised, in tracehelper.bas; mine where it called boom and main where
        ' it called mine, both here. A frame used to pair its own file with the
        ' line it was called from, so boom named this file's line in its own.
        places = []
        for each fr in error.trace
            append(places, fr.name + "@" + file_name(fr.path) + ":" + string(fr.line))
        end for
        print "places: " + join(places, ",")
    end if
    ' and called from the program itself: main's frame is in THIS file, at
    ' the call, though the file running when the frame was pushed was the
    ' library's
    y = tracehelper.boom()
    if error then
        places = []
        for each fr in error.trace
            append(places, fr.name + "@" + file_name(fr.path) + ":" + string(fr.line))
        end for
        print "direct: " + join(places, ",")
    end if
end program
