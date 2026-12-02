' What the terminal draws (tests/run_ui_picture.sh's screen tier): a picture
' is a placeholder saying what it would show.
window w( title: "Picture" )
    column
        picture logo()
        picture chart( svg: "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'/>" )
    end column
end window

program main( args )
    ui.open(w)
    ui.set(w, "logo", "file", args[0])
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "logo", "x")
end program
