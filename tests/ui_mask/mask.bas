' A masked field (docs/ui_widgets_1_0.md §3 #11): a `field` declaring
' `mask:` takes Qt's input-mask language (9 a digit, 0 one permitted, A a
' letter, > upper case, ;_ the blank shown, anything else a literal). It reads
' as Qt's does -- every place filled and every literal, empty places left out
' -- a write puts each character in the next place it fits, a key typed goes
' in the next place that takes it or nowhere, and `complete` says whether
' every place it needs is filled. Run on every backend (tests/run_ui_mask.sh).
window w( title: "Mask" )
    form to edit r
        field ssn( label: "SSN", mask: "999-99-9999" )
        field code( label: "Code", mask: ">AA-0000;_" )
        field tag( label: "Tag", mask: "XX-XX" )
        field free( label: "Free" )
    end form
    on ssn.changed
        print "    ssn changed: [" + ui.read(w, "ssn") + "]"
    end on
    on free.changed
        print "    free changed (one): [" + ui.read(w, "free") + "]"
    end on
    on free.changed
        print "    free changed (two): [" + ui.read(w, "free") + "]"
    end on
end window

function shown(part)
    return "[" + ui.read(w, part) + "] complete " + string(ui.read(w, part, "complete"))
end function

function wrote(part, text)
    ui.write(w, part, text)
    print "  " + part + " <- " + text + ": " + shown(part)
end function

function press(part, ks)
    for each k in ks
        pressed = ui.key(w, part, k)
    end for
    print "  " + part + " after " + join(ks, " ") + ": " + shown(part)
end function

program main( args )
    r = { ssn: "", code: "", tag: "", free: "x" }
    ui.open(w)
    print "opened: " + shown("ssn") + ", mask " + ui.read(w, "ssn", "mask") + ", free " + shown("free")
    print "written:"
    wrote("ssn", "123456789")
    wrote("ssn", "123-45-6789")
    wrote("ssn", "12")
    wrote("ssn", "12a34")
    wrote("ssn", "1234567890123")
    wrote("code", "ab12")
    wrote("code", "ab-1")
    wrote("code", "a")
    ' a separator its places would take, met where it belongs, is its own
    wrote("tag", "ab-cd")
    print "typed:"
    ui.write(w, "ssn", "")
    press("ssn", ["Home", "1", "a", "2", "3", "4"])
    press("ssn", ["Backspace"])
    press("ssn", ["-", "5", "6", "7", "8", "9"])
    print "mask changed:"
    ui.set(w, "free", "mask", "999")
    print "  free with 999: " + shown("free")
    ui.set(w, "free", "mask", "")
    ui.write(w, "free", "anything")
    print "  free without: " + shown("free")
    print "bound:"
    ui.write(w, "code", "zz9")
    s = ui.subject(w, "r")
    print "  r.ssn [" + s.ssn + "], r.code [" + s.code + "]"
    ui.close(w)
end program
