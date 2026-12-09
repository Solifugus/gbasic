' FOLLOWING THE END THROUGH LATER CHANGES (gBASIC Studio, 2026-12-08): a
' view ui.append left at the end stays there when the range moves afterwards --
' here the part sits on a tab that is not showing when it is appended to, and
' takes its real size only when the tab is shown, as Studio's Assistant does
' -- until it is moved up; a whole write puts it at the top and does not
' follow. Read from a timer in the running loop. A markdown part and a memo.
' Run on every backend (tests/run_ui_append.sh).
window w( title: "Follow", width: 500, height: 400 )
    tabs book
        tab "Code"
            memo code( text: "x" )
        end tab
        tab "Chat"
            markdown d( max_height: 160 )
            markdown written( max_height: 160 )
            memo m( max_height: 160 )
        end tab
    end tabs
end window

function paragraphs(from, count)
    out = ""
    for i = from to from + count - 1
        out = out + "Paragraph " + string(i) + " says something about the matter at hand, at some length, so that it wraps.\n\n"
    end for
    return out
end function

function at_end(part)
    was = ui.scrolled(w, part)
    ui.scroll_to(w, part, 100000000)
    last = ui.scrolled(w, part)
    ui.scroll_to(w, part, was)
    return last
end function

function both(what)
    for each part in ["d", "m"]
        print "  " + part + ": " + what + " " + string(ui.scrolled(w, part) = at_end(part))
    end for
    return nothing
end function

program main( args )
    g = { ticks: 0 }
    ui.open(w)
    beat = timer.every(0.1)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            g.ticks = g.ticks + 1
            if g.ticks = 2 then
                ' appended while its tab is not the one showing
                for k = 0 to 5
                    ui.append(w, "d", paragraphs(k * 40 + 1, 40))
                    ui.append(w, "m", paragraphs(k * 40 + 1, 40))
                next
                ' only ever written, then scrolled to the end: it follows too
                ui.write(w, "written", paragraphs(1, 240))
                ui.scroll_to(w, "written", 100000000)
            end if
            if g.ticks = 3 then
                ui.set(w, "book", "index", 1)
            end if
            if g.ticks = 7 then
                print "appended on a hidden tab, then shown:"
                both("at the end")
                print "  written, then scrolled to the end: at the end " + string(ui.scrolled(w, "written") = at_end("written"))
                ' a person scrolls up; more arrives; the tabs change and back
                ui.scroll_to(w, "d", 7)
                ui.scroll_to(w, "m", 7)
                ui.append(w, "d", paragraphs(241, 40))
                ui.append(w, "m", paragraphs(241, 40))
                ui.set(w, "book", "index", 0)
            end if
            if g.ticks = 9 then
                ui.set(w, "book", "index", 1)
            end if
            if g.ticks = 12 then
                print "moved up, more appended, the tab hidden and shown:"
                print "  d: still at " + string(ui.scrolled(w, "d"))
                print "  m: still at " + string(ui.scrolled(w, "m"))
                ' back to the end, then a whole write: the top, not following
                ui.scroll_to(w, "d", 100000000)
                ui.scroll_to(w, "m", 100000000)
                ui.write(w, "d", paragraphs(1, 120))
                ui.write(w, "m", paragraphs(1, 120))
            end if
            if g.ticks = 15 then
                print "a whole write:"
                print "  d: at " + string(ui.scrolled(w, "d"))
                print "  m: at " + string(ui.scrolled(w, "m"))
                x = ui.close(w)
            end if
        end while
    end watch
    rc = ui.run()
    stopped = timer.stop(beat)
end program
