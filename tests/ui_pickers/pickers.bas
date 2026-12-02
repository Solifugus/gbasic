' The pickers (docs/ui_widgets_1_0.md §3 #15, #16): `ui.choose_color(win[,
' start])` answers a colour as "#rrggbb", `ui.choose_font(win[, start])` a
' font as { family, size, bold, italic }, or `unknown` when cancelled. A
' timer answers each, as a program can: `ui.answer` with a colour's text or
' a font record, `true` to take what it shows, `false` to cancel; ui.dialog()
' says `color` or `font`. Run where the backend has `pickers`
' (tests/run_ui_pickers.sh); a terminal answers unknown, saying so.
window w( title: "Pickers" )
    text t( label: "Choose" )
end window

function font_said(f)
    if is_unknown(f) then
        return "unknown"
    end if
    return "size " + string(f.size) + ", bold " + string(f.bold) + ", italic " + string(f.italic) + ", family " + f.family
end function

program main( args )
    g = { want: true, kinds: [] }
    ui.open(w)
    beat = timer.every(0.05)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            if not is_unknown(ui.dialog()) then
                g.kinds = append(g.kinds, ui.dialog().kind)
                on error goto next
                ok = ui.answer(g.want)
                if error then
                    print "  refused: " + error.message
                    error.clear()
                    ok = ui.answer(false)
                end if
            end if
        end while
    end watch
    print "colour:"
    g.want = true
    print "  as it started: " + string(ui.choose_color(w, "#336699"))
    g.want = "#FF8000"
    print "  answered: " + string(ui.choose_color(w))
    g.want = false
    print "  cancelled: " + string(ui.choose_color(w, "#000000"))
    g.want = "nope"
    print "  a word that is no colour: " + string(ui.choose_color(w))
    print "font:"
    g.want = true
    ' only the size: whether a family has a bold style is its font's business
    print "  as it started: size " + string(ui.choose_font(w, { size: 14 }).size)
    g.want = { family: "Serif", size: 20, italic: true, bold: true }
    print "  answered: " + font_said(ui.choose_font(w))
    g.want = false
    print "  cancelled: " + font_said(ui.choose_font(w))
    g.want = "Serif"
    print "  a text: " + font_said(ui.choose_font(w))
    print "open were: " + join(g.kinds, " ")
    print "refused:"
    on error goto next
    z = ui.choose_color(w, "blue")
    print "  " + error.message
    error.clear()
    z = ui.choose_font(w, { size: -1 })
    print "  " + error.message
    error.clear()
    cancelled = timer.cancel(beat)
    ui.close(w)
end program
