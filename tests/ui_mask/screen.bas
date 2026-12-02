' What the terminal draws (tests/run_ui_mask.sh's screen tier): masks with
' places filled, empty ones shown as the blank (a space, or `;_`'s `_`).
window w( title: "Mask" )
    form to edit r
        field ssn( label: "SSN", mask: "999-99-9999" )
        field code( label: "Code", mask: ">AA-0000;_" )
    end form
end window

program main( args )
    r = { ssn: "1234", code: "ab1" }
    ui.open(w)
    ' a read of where a part is draws the frame the dump keeps
    x = ui.read(w, "ssn", "x")
end program
