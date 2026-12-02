' Qt's picture of a picture (tests/run_ui_picture.sh, tier [Q] drawn): the
' red file and the blue SVG, each captured alone for tests/ui_picture/drawn.py,
' and a file that is not an image refused in Qt's words. args[0] is the
' folder holding red.png and not_image.txt.
window w( title: "Drawn" )
    column
        picture logo()
        picture chart( svg: "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><rect width='10' height='10' fill='blue'/></svg>" )
    end column
end window

program main( args )
    ui.open(w)
    ui.set(w, "logo", "file", join_path(args[0], "red.png"))
    z = ui.capture(w, join_path(args[0], "logo.png"), { part: "logo" })
    z = ui.capture(w, join_path(args[0], "chart.png"), { part: "chart" })
    on error goto next
    ui.set(w, "logo", "file", join_path(args[0], "not_image.txt"))
    if error then
        print replace(error.message, args[0], "DIR")
    end if
    ui.close(w)
end program
