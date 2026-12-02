' A notice (docs/ui_widgets_1_0.md §3 #17): `ui.notify(win, text[,
' seconds])` shows a text at the window's foot for that long (3 seconds when
' not said), nothing stopped for it and nothing to answer; a second replaces
' the first. `ui.read(win, its name, "notice")` answers the one showing, ""
' once it has gone. A timer reads it while the loop runs. Run on every
' backend (tests/run_ui_notify.sh).
window w( title: "Notify" )
    text t( label: "Working" )
end window

program main( args )
    g = { ticks: 0 }
    ui.open(w)
    print "before: [" + ui.read(w, "w", "notice") + "]"
    ok = ui.notify(w, "Saved", 0.3)
    print "shown: [" + ui.read(w, "w", "notice") + "]"
    ' the second outlasts the first's time: that timer must not take it
    ok = ui.notify(w, 42, 30)
    print "replaced, rendered as print: [" + ui.read(w, "w", "notice") + "]"
    beat = timer.every(0.1)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            g.ticks = g.ticks + 1
            if g.ticks = 6 then
                print "past the first one's time: [" + ui.read(w, "w", "notice") + "]"
                ok = ui.notify(w, "Brief", 0.3)
                print "another: [" + ui.read(w, "w", "notice") + "]"
            end if
            if g.ticks = 12 then
                print "after its time: [" + ui.read(w, "w", "notice") + "]"
                ok = ui.notify(w, "For the default time")
                print "the default time: [" + ui.read(w, "w", "notice") + "]"
                x = ui.close(w)
            end if
        end while
    end watch
    rc = ui.run()
    cancelled = timer.cancel(beat)
    print "refused:"
    ui.open(w)
    on error goto next
    ok = ui.notify(w, "x", 0)
    print "  " + error.message
    error.clear()
    ok = ui.notify(w, "x", "soon")
    print "  " + error.message
    error.clear()
    ui.set(w, "w", "notice", "x")
    print "  " + error.message
    error.clear()
    ui.close(w)
end program
