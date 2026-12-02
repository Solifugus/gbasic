' Qt's picture of a clearable field (tests/run_ui_search.sh, tier [Q]
' picture): two fields holding the same text, one clearable, each captured
' alone for tests/ui_search/button.py -- inside the running loop, as Qt
' fades its clear button in (a capture straight after the write had none),
' and with a button first so neither field has the focus.
window w( title: "W" )
    form to edit r
        button first( label: "First" )
        field a( clearable: true )
        field b()
    end form
end window

program main( args )
    r = { a: "moon", b: "moon" }
    g = { ticks: 0 }
    ui.open(w)
    beat = timer.every(0.2)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            g.ticks = g.ticks + 1
            if g.ticks = 3 then
                z = ui.capture(w, args[0] + "/with.png", { part: "a" })
                z = ui.capture(w, args[0] + "/without.png", { part: "b" })
                x = ui.close(w)
            end if
        end while
    end watch
    rc = ui.run()
    cancelled = timer.cancel(beat)
end program
