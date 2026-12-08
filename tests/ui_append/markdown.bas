' Markdown added to the end of a `markdown` part, the view kept (gBASIC
' Studio, DOGFOOD 2026-12-07: an assistant's reply streamed in by writing the
' whole text, and each write put the view back at the top). `win.append(part,
' text)` on a markdown part: the text is what was written plus what was
' added, and a view showing the end follows it, one scrolled away stays. Qt
' sets the scroll range after a new text only when its layout timer fires on
' a later tick, so the end read at once was an estimate: Studio's view at the
' end read 332 of a range of 391 a tick later, and here 300 paragraphs read
' 40890 then 34012. The end read at once is held to the end five ticks on,
' from a timer in the running loop, which a move either way fails; after an
' append and after a whole write.
' Where there is no notebook a markdown part is a read-only memo, whose
' append is a memo's. Run on every backend (tests/run_ui_append.sh).
window w( title: "Markdown" )
    markdown d( max_height: 200 )
end window

function paragraphs(from, count)
    out = ""
    for i = from to from + count - 1
        out = out + "Paragraph " + string(i) + " says *something* about **the matter** at hand, at some length, so that it wraps.\n\n"
    end for
    return out
end function

function at_end()
    was = ui.scrolled(w, "d")
    ui.scroll_to(w, "d", 100000000)
    last = ui.scrolled(w, "d")
    ui.scroll_to(w, "d", was)
    return last
end function

program main( args )
    g = { ticks: 0, written: paragraphs(1, 300), end: 0 }
    ui.open(w)
    beat = timer.every(0.1)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            g.ticks = g.ticks + 1
            ' a window up and running, as a reply streams into one
            if g.ticks = 2 then
                ui.write(w, "d", g.written)
                ui.scroll_to(w, "d", 100000000)
                before = ui.scrolled(w, "d")
                ui.append(w, "d", paragraphs(301, 200))
                g.written = g.written + paragraphs(301, 200)
                g.end = at_end()
                print "following:"
                print "  moved down " + string(ui.scrolled(w, "d") > before) + ", at the new end " + string(ui.scrolled(w, "d") = g.end)
            end if
            if g.ticks = 7 then
                print "  five ticks on, the end is where it was read at once " + string(at_end() = g.end) + ", and the view at it " + string(ui.scrolled(w, "d") = g.end)
                print "staying:"
                ui.scroll_to(w, "d", 7)
                ui.append(w, "d", paragraphs(501, 100))
                g.written = g.written + paragraphs(501, 100)
                print "  still at " + string(ui.scrolled(w, "d"))
            end if
            if g.ticks = 12 then
                print "  five ticks on, still at " + string(ui.scrolled(w, "d"))
                print "the text:"
                print "  as written and added " + string(ui.read(w, "d") = g.written)
                ui.append(w, "d", 42)
                print "  rendered as print: ends " + right(ui.read(w, "d"), 2)
                print "a whole write:"
                ui.write(w, "d", paragraphs(1, 400))
                ui.scroll_to(w, "d", 100000000)
                g.end = at_end()
                print "  scrolled to its end at once " + string(ui.scrolled(w, "d") = g.end)
            end if
            if g.ticks = 17 then
                print "  five ticks on, the end is where it was read at once " + string(at_end() = g.end)
                x = ui.close(w)
            end if
        end while
    end watch
    rc = ui.run()
    cancelled = timer.stop(beat)
end program
