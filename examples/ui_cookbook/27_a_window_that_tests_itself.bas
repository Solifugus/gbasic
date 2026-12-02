' A WINDOW THAT TESTS ITSELF -- a button starts work that finishes later, a
' word at a time, and the program's own test presses it, WAITS for it, and
' reads the window afterwards. No `ui.run()`, and no sleeping a guessed time.
' Under QT_QPA_PLATFORM=offscreen, so it runs with no screen.
'
' `wait until <condition> for <limit>` RUNS THE EVENT LOOP from where it is
' written until the condition holds, delivering to the watches of every scope
' still running -- here `main`'s timer watch, from inside `self_test`, which
' `main` called. So a test can start something asynchronous, wait for it, and
' check what the window shows, in the order a person would.
'
' THE LIMIT IS WHAT MAKES IT A TEST: a wait whose condition never comes true
' raises when the limit passes, rather than hanging the run that checks it.

window app( title: "Writer", width: 480, height: 300 )
    column
        row
            button write( label: "Write" )
            button halt( label: "Stop" )
        end row
        memo draft()
        text said( label: "ready" )
    end column

    on write.pressed
        ' THE HANDLER ONLY STARTS THE WORK; the timer below does it, a word a
        ' tick, as a model's answer would arrive.
        app.write("draft", "")
        g.next = 0
        g.busy = true
        app.set("said", "text", "writing")
    end on

    on halt.pressed
        g.busy = false
        app.set("said", "text", "stopped after " + string(g.next) + " words")
    end on
end window

function self_test()
    ' ALL OF IT, as a person would do it: press Write, wait, read.
    app.invoke("write", "press")
    wait until not g.busy for 5 seconds
    print "the draft:  " + trim(app.read("draft"))
    print "it says:    " + app.read("said", "text")

    ' AND STOP HALFWAY: wait for three words, then press Stop.
    app.invoke("write", "press")
    wait until g.next >= 3 for 5 seconds
    app.invoke("halt", "press")
    print "the draft:  " + trim(app.read("draft"))
    print "it says:    " + app.read("said", "text")
end function

program main(args)
    g = { busy: false, next: 0,
          words: split("the ship turned slowly toward the pale star", " ") }

    ui.open(app)
    t = timer.every(0.02)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            if g.busy then
                app.append("draft", g.words[g.next] + " ")
                g.next = g.next + 1
                if g.next = count(g.words) then
                    g.busy = false
                    app.set("said", "text", "done")
                end if
            end if
        end while
    end watch

    ' A program people use would call ui.run() here; this one tests itself.
    self_test()

    ' A REPEATING TIMER KEEPS THE PROGRAM RUNNING, so cancel it at the end.
    stopped = timer.cancel(t)
    app.close()
end program
