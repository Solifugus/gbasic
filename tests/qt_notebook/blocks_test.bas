' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' Blocks between a source's lines, folds, and the `block` event (Qt design
' §0.38 A, B2, B3), as a program sees them. Every line number here is read back
' from Qt (ui.blocks, ui.fold), never from what was sent. What gBASIC cannot
' see -- the undo stack, the modified flag, copying across a block, a click
' below a gap -- is tests/qt/blocks_probe.cpp's, linking the real backend.
' args[0] is a scratch directory for pictures the runner decodes.

window nb( title: "Notebook", width: 700, height: 1500 )
    column
        source ed( language: "gBASIC" )
        source dark( language: "gBASIC", theme: "dark" )
        memo notes()
        markdown preview()
    end column

    ' a click on a block, its collapse control, or a link in a markdown block
    on ed.block
        e = ui.event()
        append(g.events, { id: e.id, action: e.action, target: e.target })
    end on

    ' a link pressed in the markdown part: never followed, only reported
    on preview.link
        append(g.links, ui.event().target)
    end on
end window

function lines_of(n)
    out = []
    for i = 1 to n
        append(out, "x" + string(i) + " = " + string(i))
    next
    return join(out, "\n")
end function

' The line each block is on now, as Qt holds it, as "id@line".
function where(part)
    out = []
    for each b in ui.blocks(nb, part)
        append(out, b.id + "@" + string(b.line))
    next
    return out
end function

function one(part, id)
    for each b in ui.blocks(nb, part)
        if b.id = id then
            return b
        end if
    next
    return unknown
end function

program main(args)
    g = { checks: 0, bad: 0, events: [], links: [] }
    if not ui.can_display() then
        print "NODISPLAY"
        return
    end if
    dir = args[0]
    ui.open(nb)
    ui.write(nb, "ed", lines_of(40))

    print "-- kinds, and what Qt holds"
    ui.blocks(nb, "ed", [
        { id: "out", line: 3, kind: "text", content: "3 of 41 tapes rejected\n  indented stays" },
        { id: "doc", line: 6, kind: "markdown", content: "**Rates** are read from [the feed](https://example.com/feed)." },
        { id: "tbl", line: 9, kind: "table", content: { columns: ["date", "rate"], rows: [[{date}"2027-01-02", 4.1], [{date}"2027-01-03", 4.25]] } },
        { id: "fig", line: 12, kind: "image", content: { bytes: "<svg xmlns='http://www.w3.org/2000/svg' width='120' height='40'><rect width='120' height='40' fill='#3366cc'/></svg>", format: "svg" } }
    ])
    check("every block, in order, on its line", where("ed"), ["out@3", "doc@6", "tbl@9", "fig@12"])
    b = one("ed", "out")
    check("a block's kind is read back", b.kind, "text")
    check("and it has a height", b.height > 20, true)
    check("and it is on screen", b.visible, true)
    check("not collapsed, not covering", [b.collapsed, b.covers], [false, false])
    check("an image keeps its aspect inside its block", one("ed", "fig").height < 120, true)
    ui.set(nb, "ed", "caret", { line: 13, column: 1 })
    check("with the caret below it, the image block is on screen", one("ed", "fig").visible, true)
    shot = ui.capture(nb, join_path(dir, "kinds.png"), { part: "ed" })
    ui.set(nb, "ed", "caret", { line: 1, column: 1 })
    check("a capture of the editor includes them (pixels: the runner)", shot.width > 0, true)

    print ""
    print "-- anchored through edits"
    ui.replace_text(nb, "ed", { line: 1, column: 1, line2: 1, column2: 1, text: "' a new first line\n" })
    check("a line typed above moves every block with its line", where("ed"), ["out@4", "doc@7", "tbl@10", "fig@13"])
    ui.replace_text(nb, "ed", { line: 20, column: 1, line2: 20, column2: 1, text: "below\n" })
    check("a line typed below moves none", where("ed"), ["out@4", "doc@7", "tbl@10", "fig@13"])
    ' split line 4 (out's) in two: Enter in its middle. The block follows the
    ' line's END, so it stays under the second half, below the code it ran.
    ui.replace_text(nb, "ed", { line: 4, column: 3, line2: 4, column2: 3, text: "\n" })
    check("a line split in two keeps its block under the second half", where("ed"), ["out@5", "doc@8", "tbl@11", "fig@14"])
    ui.replace_text(nb, "ed", { line: 4, column: 3, line2: 5, column2: 1, text: "" })
    check("and joined again, back where it was", where("ed"), ["out@4", "doc@7", "tbl@10", "fig@13"])
    ' join line 7 (doc's) onto line 6: Backspace at its start
    ui.replace_text(nb, "ed", { line: 6, column: 7, line2: 7, column2: 1, text: "" })
    check("a line joined onto the one above takes its block with it", where("ed"), ["out@4", "doc@6", "tbl@9", "fig@12"])
    ' delete line 9 (tbl's) whole, with its line break
    ui.replace_text(nb, "ed", { line: 9, column: 1, line2: 10, column2: 1, text: "" })
    check("a deleted line drops its block", where("ed"), ["out@4", "doc@6", "fig@11"])
    ' empty line 11 (fig's) but keep it
    line11 = split(ui.read(nb, "ed", "text"), "\n")[10]
    ui.replace_text(nb, "ed", { line: 11, column: 1, line2: 11, column2: len(line11) + 1, text: "" })
    check("an emptied line drops its block too", where("ed"), ["out@4", "doc@6"])
    ui.write(nb, "ed", lines_of(40))
    check("a text replaced whole drops them all", where("ed"), [])

    print ""
    print "-- replace-all, reconciled by id"
    ui.blocks(nb, "ed", [{ id: "a", line: 2, kind: "text", content: "A" }, { id: "b", line: 4, kind: "text", content: "B" }])
    ui.blocks(nb, "ed", [{ id: "b", line: 30, kind: "text", content: "B" }, { id: "c", line: 1, kind: "text", content: "C" }])
    check("a replace is the whole set, at the lines it gives", where("ed"), ["b@30", "c@1"])
    ui.blocks(nb, "ed", [])
    check("an empty list clears them", ui.blocks(nb, "ed"), [])

    print ""
    print "-- collapsed, covers, and the line a block is on"
    ui.blocks(nb, "ed", [
        { id: "open", line: 2, kind: "text", content: "one\ntwo\nthree\nfour" },
        { id: "shut", line: 5, kind: "text", content: "one\ntwo\nthree\nfour", collapsed: true },
        { id: "over", line: 8, kind: "markdown", content: "prose *in place* of a comment", covers: true },
        { id: "tall", line: 10, kind: "text", content: lines_of(200), max_height: 100 },
        { id: "far", line: 39, kind: "text", content: "far down" },
        { id: "prose", line: 12, kind: "markdown", content: "prose *in place* of a comment", covers: true, header: false }
    ])
    check("collapsed shows only its header", one("ed", "shut").height < one("ed", "open").height, true)
    ' the same block with and without its header: the bar's height is the difference
    check("header: false draws no title bar", one("ed", "prose").height < one("ed", "over").height, true)
    check("and the body is all there is", one("ed", "over").height - one("ed", "prose").height > 10, true)
    check("and says so", one("ed", "shut").collapsed, true)
    check("a covering block says so", one("ed", "over").covers, true)
    check("max_height caps a block", one("ed", "tall").height <= 100, true)
    check("a block below the view is not visible", one("ed", "far").visible, false)
    ui.set(nb, "ed", "caret", { line: 40, column: 1 })
    ' The scrollbar's range must include the blocks' heights, or the end of
    ' the text is unreachable: measured, without that this caret_to scrolled
    ' six lines and left line 40 below the view.
    check("until the editor scrolls to it", one("ed", "far").visible, true)
    ui.set(nb, "ed", "caret", { line: 1, column: 1 })

    print ""
    print "-- folds"
    ui.fold(nb, "ed", [{ from: 12, to: 16 }, { from: 20, to: 22 }])
    check("the folds Qt holds", ui.fold(nb, "ed"), [{ from: 12, to: 16 }, { from: 20, to: 22 }])
    ui.replace_text(nb, "ed", { line: 1, column: 1, line2: 1, column2: 1, text: "top\n" })
    check("a fold moves with its lines", ui.fold(nb, "ed"), [{ from: 13, to: 17 }, { from: 21, to: 23 }])
    check("plainText still holds the folded lines", count(split(ui.read(nb, "ed", "text"), "\n")), 41)
    ui.set(nb, "ed", "caret", { line: 15, column: 1 })
    check("a caret placed inside a fold is where it was put (Studio unfolds)", ui.read(nb, "ed", "caret").line, 15)
    ui.fold(nb, "ed", [])
    ui.set(nb, "ed", "caret", { line: 15, column: 1 })
    ui.fold(nb, "ed", [{ from: 13, to: 17 }])
    check("a fold that hides the caret's line moves it to the fold's first line", ui.read(nb, "ed", "caret").line, 13)
    ui.fold(nb, "ed", [])
    check("an empty list unfolds", ui.fold(nb, "ed"), [])

    print ""
    print "-- the block event"
    ui.blocks(nb, "ed", [
        { id: "doc", line: 2, kind: "markdown", content: "see [the feed](https://example.com/feed) now" },
        { id: "tbl", line: 4, kind: "table", content: { columns: ["n"], rows: [[1]] } }
    ])
    ui.block_press(nb, "ed", "tbl", "click")
    ui.block_press(nb, "ed", "doc", "collapse")
    ui.block_press(nb, "ed", "doc", "link", "https://example.com/feed")
    check("a click, a collapse and a link, each with its block's id", g.events,
          [{ id: "tbl", action: "click", target: unknown },
           { id: "doc", action: "collapse", target: unknown },
           { id: "doc", action: "link", target: "https://example.com/feed" }])
    check("a collapse control is Studio's to act on: the block stays open", one("ed", "doc").collapsed, false)
    check("outside a handler there is no event", ui.event().kind, "none")
    ui.blocks(nb, "dark", [{ id: "d", line: 1, kind: "text", content: "dark output" }])
    ui.block_press(nb, "dark", "d", "click")
    check("a source with no block handler fires none", count(g.events), 3)

    print ""
    print "-- theme"
    ui.write(nb, "dark", lines_of(5))
    ui.blocks(nb, "dark", [{ id: "d", line: 2, kind: "text", content: "dark output\nsecond" }])
    shot = ui.capture(nb, join_path(dir, "dark.png"), { part: "dark" })
    check("the dark editor is captured with its block (pixels: the runner)", shot.width > 0, true)
    d = one("dark", "d")
    print "darkblock " + string(d.height)

    print ""
    print "-- the markdown part (B4)"
    ui.set(nb, "preview", "text", "# Rates\n\nRead from [the feed](https://example.com/feed) and [notes](notes.md).\n\n| a | b |\n|---|---|\n| 1 | 2 |\n")
    shown = ui.read(nb, "preview", "shown_text")
    check("markdown is rendered, not shown as markup", contains(shown, "Read from the feed and notes.") and not contains(shown, "]("), true)
    check("a GitHub table is a table", contains(shown, "a") and not contains(shown, "|---|"), true)
    ui.link_press(nb, "preview", "notes.md")
    ui.link_press(nb, "preview", "https://example.com/feed")
    check("each link pressed is reported, with its target", g.links, ["notes.md", "https://example.com/feed"])
    check("and none is followed: the part still shows the same prose", ui.read(nb, "preview", "shown_text"), shown)
    check("outside a handler there is no link", is_unknown(ui.event().target), true)
    ' its text is what was written (scifi-writer's findings): Qt's own
    ' markdown property answered `- - -` for `* * *` and dropped a blank line;
    ' and `write`, refused as "has no `text` option", takes it as `set` does
    src = "# One\n\n* * *\n\nafter the rule\n"
    ui.write(nb, "preview", src)
    check("write puts markdown in, and ui.read answers it as written", ui.read(nb, "preview"), src)
    check("and so does its text", ui.read(nb, "preview", "text"), src)
    check("written, it is rendered", contains(ui.read(nb, "preview", "shown_text"), "after the rule") and not contains(ui.read(nb, "preview", "shown_text"), "* * *"), true)
    ui.set(nb, "preview", "text", "a\n\n\n\nb")
    check("set keeps every blank line it was given", ui.read(nb, "preview", "text"), "a\n\n\n\nb")

    print ""
    print "-- refused by name"
    on error goto next
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", colapsed: true }])
    check("an unknown field, with the near miss", contains(error.message, "has a field `colapsed` -- did you mean `collapsed`?"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "txt", content: "a" }])
    check("an unknown kind, with the near miss", contains(error.message, "`txt` as its kind -- did you mean `text`?"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a" }, { id: "x", line: 2, kind: "text", content: "b" }])
    check("two blocks with one id", contains(error.message, "two blocks are called `x`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 99, kind: "text", content: "a" }])
    check("a line past the end, naming how many there are", contains(error.message, "block `x` is on line 99, and `ed` has 41 lines"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 0, kind: "text", content: "a" }])
    check("line 0", contains(error.message, "line 1 is the first line"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a", "b"], rows: [[1]] } }])
    check("a table row short a cell", contains(error.message, "row 1 does not have 2 cells"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "image", content: join_path(dir, "no-such.png") }])
    check("an image file that is not there", contains(error.message, "could not be read"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "image", content: { bytes: "not an image", format: "png" } }])
    check("bytes that are no image", contains(error.message, "not an image Qt can read"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", max_height: 5000 }])
    check("a max_height out of range", contains(error.message, "from 20 to 2000"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", collapsed: true, header: false }])
    check("collapsed with no header, which is what opens it", contains(error.message, "`collapsed` with `header: false`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", header: "no" }])
    check("header must be true or false", contains(error.message, "`header` must be true or false"), true)
    error.clear()
    ui.blocks(nb, "notes", [])
    check("a memo has no blocks", contains(error.message, "notes"), true)
    error.clear()
    ui.fold(nb, "ed", [{ from: 5, to: 3 }])
    check("a fold that ends before it begins", contains(error.message, "the fold 5 to 3 is not a range"), true)
    error.clear()
    ui.block_press(nb, "ed", "nope", "click")
    check("pressing a block that is not there", contains(error.message, "has no block `nope`"), true)
    error.clear()
    ui.link_press(nb, "preview", "https://nowhere.example")
    check("pressing a link that is not there", contains(error.message, "has no link to `https://nowhere.example`"), true)
    error.clear()
    ui.link_press(nb, "notes", "x")
    check("a memo is not a markdown part", contains(error.message, "`notes` is not a `markdown` part"), true)
    error.clear()
    on error stop
    check("and a refused set left the last good set", where("ed"), ["doc@2", "tbl@4"])

    ui.close(nb)
    print ""
    print "checks: " + string(g.checks)
    print "mismatches: " + string(g.bad)
end program

function check(what, got, want)
    g.checks = g.checks + 1
    if string(got) = string(want) then
        print "ok   " + what
    else
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function
