' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' Hovering in an editor (Studio's ask, 2026-12-06: rest the pointer on a
' variable and see its value from the last run). `on <part>.hover` runs when
' the pointer rests over a `source` or `memo`; ui.event() says where (line and
' column 1-based, in codepoints, as the caret is) and the word there; ui.tip
' shows a tip at that point. ui.hover rests the pointer for a program driving
' itself and answers the tip shown, "" for none.

window w( title: "Hover", width: 500, height: 300 )
    column
        source ed( text: "total = price * qty\nprint total\nété = \"😀\" + mot" )
        memo notes( text: "a memo has words too" )
        field f( label: "F" )
    end column
    on ed.hover
        e = ui.event()
        g.seen = e
        g.hovers = g.hovers + 1
        if e.word = "total" or e.word = "mot" then
            ui.tip(w, "ed", e.word + " = " + string(g.values[e.word]))
        end if
    end on
    on notes.hover
        g.seen = ui.event()
        ui.tip(w, "notes", 42)
    end on
end window

function check(label, got, want)
    g.checks = g.checks + 1
    if got = want then
        print "ok   " + label
    else
        g.bad = g.bad + 1
        print "MISMATCH " + label + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

function refused(label, which, want)
    on error goto next
    if which = 1 then x = ui.tip(w, "ed", "outside")
    if which = 2 then x = ui.hover(w, "f", 1, 1)
    if which = 3 then x = ui.hover(w, "ed", 9, 1)
    if which = 4 then x = ui.hover(w, "ed", 0, 1)
    if which = 5 then x = ui.hover(w, "nonesuch", 1, 1)
    e = error
    if e then
        check(label, contains(e.message, want), true)
        if not contains(e.message, want) then
            print "     said: " + e.message
        end if
    else
        check(label, "no refusal", want)
    end if
    return nothing
end function

program main( args )
    g = { checks: 0, bad: 0, seen: nothing, hovers: 0, values: { total: 42, mot: "hi" } }
    ui.open(w)
    check("outside a handler, ui.event() is no hover", ui.event().kind, "none")

    tip = ui.hover(w, "ed", 1, 3)
    check("resting on `total` runs the handler", g.hovers, 1)
    check("  its kind is hover", g.seen.kind, "hover")
    check("  at line 1", g.seen.line, 1)
    check("  column 3", g.seen.column, 3)
    check("  the word there", g.seen.word, "total")
    check("  and the tip it showed is answered", tip, "total = 42")

    tip = ui.hover(w, "ed", 1, 10)
    check("resting on `price`: the word", g.seen.word, "price")
    check("  its column", g.seen.column, 10)
    check("  and no tip, since the handler showed none", tip, "")

    tip = ui.hover(w, "ed", 2, 9)
    check("the same name on another line", g.seen.line, 2)
    check("  its tip", tip, "total = 42")

    ' columns count codepoints, as the caret's do: an emoji is one, though
    ' Qt counts it as two
    tip = ui.hover(w, "ed", 3, 14)
    check("past an emoji, the column counts codepoints", g.seen.column, 14)
    check("  and the word after it is found", g.seen.word, "mot")
    check("  a tip rendered as print renders", tip, "mot = hi")
    tip = ui.hover(w, "ed", 3, 2)
    check("inside a word of accented letters, the whole word", g.seen.word, "été")

    tip = ui.hover(w, "notes", 1, 13)
    check("a memo has hover too", g.seen.word, "words")
    check("  and a tip given a number shows it as print does", tip, "42")

    refused("ui.tip outside a hover handler", 1, "from inside an `on <part>.hover` handler")
    refused("ui.hover on a field", 2, "only a `source` or a `memo`")
    refused("a line past the end", 3, "past the end -- this editor holds 3")
    refused("a line before the first", 4, "both start at 1")
    refused("a part not in the window", 5, "nothing called `nonesuch`")

    ui.close(w)
    print "checks: " + string(g.checks)
    print "mismatches: " + string(g.bad)
end program
