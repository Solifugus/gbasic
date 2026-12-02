' A number stepped or slid (docs/ui_widgets_1_0.md §3 #4, #5): a `field`
' declaring `step:` is a spin box, one declaring `slider: true` a slider, each
' holding a number between `min` and `max` to the decimals they were written
' with, `changed` when it moves (a program's move too), bound as a number.
' Run on every backend (tests/run_ui_steps.sh).
window w( title: "Steps" )
    form to edit r
        field qty( label: "Quantity", step: 1, min: 0, max: 10 )
        field rate( label: "Rate", step: 0.25, min: -1, max: 2 )
        field vol( label: "Volume", slider: true )
        field pan( label: "Pan", slider: true, step: 5, min: -50, max: 52 )
        field big( label: "Any", step: 1 )
        field price( label: "Price", type: {USD}, step: 0.25, min: 0 )
    end form
    on qty.changed
        print "    qty changed: " + ui.read(w, "qty")
    end on
    on pan.changed
        print "    pan changed: " + ui.read(w, "pan")
    end on
end window

function shown(part)
    return part + " " + ui.read(w, part) + " in " + string(ui.read(w, part, "min")) + ".." + string(ui.read(w, part, "max")) + " by " + string(ui.read(w, part, "step"))
end function

function tried(part, value)
    on error goto next
    ui.write(w, part, value)
    if error then
        print "  " + part + " " + string(value) + ": refused: " + error.message
    else
        print "  " + part + " " + string(value) + ": " + ui.read(w, part)
    end if
end function

function press(part, ks)
    for each k in ks
        pressed = ui.key(w, part, k)
    end for
    print "  " + part + " after " + join(ks, " ") + ": " + ui.read(w, part)
end function

program main( args )
    ' `big` held as nothing: the form reads it back as the number it shows
    r = { qty: 3, rate: 0.5, vol: 40, pan: -12, big: nothing, price: {USD}"9.99" }
    ui.open(w)
    print "opened:"
    for each p in ["qty", "rate", "vol", "pan"]
        print "  " + shown(p)
    end for
    print "caption: " + ui.label(w, "vol")
    print "written:"
    tried("qty", 7)
    tried("qty", 11)
    tried("qty", -2)
    tried("qty", 2.6)
    tried("rate", 0.3)
    tried("rate", 1.234)
    tried("rate", "fast")
    tried("vol", 33.3)
    tried("pan", 13)
    tried("pan", 99)
    tried("big", 5000)
    tried("big", -3)
    print "keys:"
    press("qty", ["Up", "Up"])
    press("qty", ["PgDown"])
    press("rate", ["Down", "PgUp"])
    press("vol", ["Right", "PgUp"])
    press("vol", ["End"])
    press("vol", ["Home", "Up"])
    press("pan", ["Left", "Down"])
    print "typed:"
    ui.write(w, "qty", 3)
    press("qty", ["End", "Backspace", "8"])
    press("qty", ["9"])
    print "bounds moved:"
    ui.set(w, "qty", "max", 5)
    print "  " + shown("qty")
    ui.set(w, "pan", "step", 20)
    print "  " + shown("pan")
    s = ui.subject(w, "r")
    print "subject: qty " + string(s.qty) + " (" + type(s.qty) + "), rate " + string(s.rate) + ", vol " + string(s.vol) + ", pan " + string(s.pan) + ", big " + string(s.big) + " (" + type(s.big) + ")"
    print "money:"
    print "  opened " + ui.read(w, "price") + " by " + string(ui.read(w, "price", "step"))
    press("price", ["Up", "Up"])
    ui.write(w, "price", {USD}"3.10")
    print "  written {USD}3.10: " + ui.read(w, "price")
    ui.write(w, "price", 12.345)
    print "  written 12.345: " + ui.read(w, "price")
    s = ui.subject(w, "r")
    print "  bound: " + string(s.price) + " (" + type(s.price) + ")"
end program
