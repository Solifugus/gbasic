' Asking for a text (docs/ui_widgets_1_0.md §3 #14): `ui.ask(win, prompt[,
' start])` puts up a box with the prompt and a line (holding `start`), OK and
' Cancel, and answers the text, or `unknown` when it is cancelled. A timer
' answers it here, as a program can: `ui.answer(text)` puts that in and
' accepts, `true` accepts what is in the line, `false` cancels; `ui.dialog()`
' says what is open. Run on every backend (tests/run_ui_ask_text.sh).
window w( title: "Asking" )
    text t( label: "Ask me" )
end window

program main( args )
    g = { want: true, seen: "" }
    ui.open(w)
    beat = timer.every(0.05)
    watch(timer.ticks)
        while count(timer.ticks) > 0
            ev = take_first(timer.ticks)
            if not is_unknown(ui.dialog()) and g.seen = "" then
                d = ui.dialog()
                g.seen = d.kind + ", titled " + d.title + ", asking " + d.text
            end if
            if not is_unknown(ui.dialog()) then
                ok = ui.answer(g.want)
            end if
        end while
    end watch
    g.want = "Ada Lovelace"
    print "a text answered: " + string(ui.ask(w, "Your name?"))
    print "  open was: " + g.seen
    g.want = true
    print "accepted as it started: " + string(ui.ask(w, "Your town?", "Austin"))
    print "a number to start with: " + string(ui.ask(w, "How many?", 42))
    g.want = false
    print "cancelled: " + string(ui.ask(w, "Your name?", "Ada"))
    g.want = ""
    print "an empty text: [" + string(ui.ask(w, "Anything?", "x")) + "]"
    print "refused:"
    on error goto next
    z = ui.ask(w, 42)
    print "  " + error.message
    error.clear()
    z = ui.ask(w)
    print "  " + error.message
    error.clear()
    cancelled = timer.cancel(beat)
    ui.close(w)
end program
