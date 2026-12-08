' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' A block's `tone` (Studio's ask, 2026-11-30): how a block is set apart from
' the code around it. What is set is read back from Qt; how each tone is drawn
' is the runner's, from the pictures this writes (args[0]): with no theme, then
' a dark and a light theme record, each naming its accent and error colours.

load blockcells

window nb( title: "Tones", width: 600, height: 700 )
    column
        source ed( language: "gBASIC" )
    end column

    on ed.block
        e = ui.event()
        append(g.events, e.id + ":" + e.action + (":" + e.target if e.action = "act" else ""))
    end on
end window

function lines_of(n)
    out = []
    for i = 1 to n
        append(out, "x" + string(i) + " = " + string(i))
    next
    return join(out, "\n")
end function

function tones_of(part)
    out = []
    for each b in ui.blocks(nb, part)
        append(out, b.id + ":" + b.tone)
    next
    return out
end function

' an asking table block's cells, each ask counted, so the cost can be seen
function cell_of(row, column)
    g.asked = g.asked + 1
    return "r" + string(row) + "c" + string(column)
end function

' one function serving two asking blocks, told which block asks by a third
' parameter (Studio, 2026-12-08: a function value cannot close over the block
' it serves); the ids it was asked for are kept
function cell_by_block(row, column, block)
    if not contains(g.blocks_asked, block) then
        append(g.blocks_asked, block)
    end if
    return block + " r" + string(row)
end function

function name_by_block(row, block)
    return block + " row " + string(row + 1)
end function

' an asking table block's row names, each ask counted
function name_of(row)
    g.named = g.named + 1
    return "field " + string(row)
end function

' an asked table's column headings and rows' alignment, each ask counted
function col_of(column)
    g.cols = g.cols + 1
    return "record " + string(column + 1)
end function

function align_row(row)
    g.aligned = g.aligned + 1
    return "right" if mod(row, 2) = 0 else "center"
end function

function one_block(id)
    for each b in ui.blocks(nb, "ed")
        if b.id = id then
            return b
        end if
    next
    return unknown
end function

function align_of(id)
    return one_block(id).align
end function

' each picture's block heights, for the runner: a theme draws its own header
function heights(picture)
    out = []
    for each b in ui.blocks(nb, "ed")
        append(out, string(b.height))
    next
    print "heights " + picture + " " + join(out, " ")
    return nothing
end function

' every tone, one block each, with a tall run of lines so each body is wide
' and plain past its text
function all_tones()
    return [
        { id: "plain", line: 2, kind: "text", content: "no tone given" },
        { id: "out", line: 4, kind: "text", content: "42\n43\n44", tone: "output" },
        { id: "err", line: 6, kind: "text", content: "runtime error\nat line 6\n!", tone: "error" },
        { id: "note", line: 8, kind: "text", content: "a note\nsecond", tone: "note" }
    ]
end function

program main(args)
    g = { checks: 0, bad: 0, events: [], asked: 0, named: 0, cols: 0, aligned: 0, blocks_asked: [] }
    if not ui.can_display() then
        print "NODISPLAY"
        return
    end if
    dir = args[0]
    ui.open(nb)
    ui.write(nb, "ed", lines_of(12))

    print "-- tones set and read back"
    ui.blocks(nb, "ed", all_tones())
    check("each block's tone, as Qt holds it; none given reads as plain", tones_of("ed"),
          ["plain:plain", "out:output", "err:error", "note:note"])
    ui.blocks(nb, "ed", [{ id: "p", line: 1, kind: "text", content: "a", tone: "plain" }])
    check("plain may be written, as it is read", tones_of("ed"), ["p:plain"])
    ui.blocks(nb, "ed", [{ id: "p", line: 1, kind: "text", content: "a", tone: "error" }])
    check("a tone changed on a kept id is the new tone", tones_of("ed"), ["p:error"])

    print ""
    print "-- refused by name"
    on error goto next
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", tone: "eror" }])
    check("an unknown tone, with the near miss", contains(error.message, "`tone` is `eror` -- did you mean `error`?"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", tone: 3 }])
    check("a tone that is not text", contains(error.message, "`tone` is not text; the tones are plain, output, error and note"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", tones: "note" }])
    check("a misspelt field names tone", contains(error.message, "did you mean `tone`?"), true)
    error.clear()
    ui.theme({ bg: "#2e3440", base: "#3b4252", ctl: "#434c5e", hi: "#4c566a", fg: "#eceff4", faint: "#7b88a1",
               line: "#4c566a", sel: "#5e81ac", on_sel: "#eceff4", eror: "#bf616a" })
    check("a theme's error colour misspelt, with the near miss", contains(error.message, "did you mean `error`?"), true)
    error.clear()
    ui.theme({ bg: "#2e3440", base: "#3b4252", ctl: "#434c5e", hi: "#4c566a", fg: "#eceff4", faint: "#7b88a1",
               line: "#4c566a", sel: "#5e81ac", on_sel: "#eceff4", error: "not a colour" })
    check("a theme's error that is not a colour", contains(error.message, "`error` is not a colour"), true)
    error.clear()
    on error stop
    check("and the refused set left the last good one", tones_of("ed"), ["p:error"])

    print ""
    print "-- drawn: no theme, a dark theme, a light theme (pixels: the runner)"
    ui.blocks(nb, "ed", all_tones())
    shot = ui.capture(nb, join_path(dir, "none.png"), { part: "ed" })
    check("captured with no theme", shot.width > 0, true)
    heights("none")
    ui.theme({ bg: "#2e3440", base: "#3b4252", ctl: "#434c5e", hi: "#4c566a", fg: "#eceff4", faint: "#7b88a1",
               line: "#4c566a", sel: "#5e81ac", on_sel: "#eceff4", accent: "#88c0d0", error: "#bf616a" })
    ' the same blocks sent again: kept widgets, painted in the new theme
    ui.blocks(nb, "ed", all_tones())
    shot = ui.capture(nb, join_path(dir, "dark.png"), { part: "ed" })
    check("captured in the dark theme", shot.width > 0, true)
    heights("dark")
    ui.theme({ bg: "#eceff4", base: "#ffffff", ctl: "#e5e9f0", hi: "#d8dee9", fg: "#2e3440", faint: "#7b88a1",
               line: "#d8dee9", sel: "#81a1c1", on_sel: "#2e3440", accent: "#5e81ac", error: "#b03a2e" })
    ui.blocks(nb, "ed", all_tones())
    shot = ui.capture(nb, join_path(dir, "light.png"), { part: "ed" })
    check("captured in the light theme", shot.width > 0, true)
    heights("light")

    print ""
    print "-- a table block's columns, aligned (asked of Qt)"
    rates = { columns: ["date", { name: "rate", align: "right" }, { name: "n", align: "center" }],
              rows: [[{date}"2027-01-02", 4.1, 3], [{date}"2027-01-03", 4.25, 12]] }
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: rates }])
    check("each column as Qt draws it", align_of("t"), ["left", "right", "center"])
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: { columns: ["a", "b"], rows: [[1, 2]] } }])
    check("columns given as names are left", align_of("t"), ["left", "left"])
    ui.blocks(nb, "ed", [{ id: "p2", line: 1, kind: "text", content: "x" },
                         { id: "t", line: 3, kind: "table",
                           content: { columns: ["a", { name: "b", align: "right" }], rows: [[1, 2]] } }])
    check("an alignment changed on a kept id is drawn anew", align_of("t"), ["left", "right"])
    check("a text block has no columns to align", has(one_block("p2"), "align"), false)
    on error goto next
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: [{ name: "a", align: "rigth" }], rows: [] } }])
    check("an alignment that is not one", contains(error.message, "column 1: `align:` is \"left\", \"right\" or \"center\""), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: [{ align: "right" }], rows: [] } }])
    check("a column record without its name", contains(error.message, "column 1 needs a `name` as text"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: [{ name: "a", width: 3 }], rows: [] } }])
    check("a column record with a field it has not", contains(error.message, "has a field `width`; a column is its name, or { name, align }"), true)
    error.clear()
    on error stop

    print ""
    print "-- the title bar's event (to pop a table out)"
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", title: "Rates", content: rates },
                         { id: "bare", line: 5, kind: "text", content: "prose", header: false }])
    g.events = []
    ui.block_press(nb, "ed", "t", "title")
    check("a press on the title bar is a title event", g.events, ["t:title"])
    g.events = []
    ui.block_press(nb, "ed", "t", "collapse")
    check("a press on the collapse control is that, not the title", g.events, ["t:collapse"])
    g.events = []
    ui.block_press(nb, "ed", "t", "click")
    check("a press on the body is a click, not the title", g.events, ["t:click"])
    on error goto next
    ui.block_press(nb, "ed", "bare", "title")
    check("a block with no header has no title bar to press", contains(error.message, "`header: false`, so it has no title bar"), true)
    error.clear()
    ui.block_press(nb, "ed", "t", "titel")
    check("an action that is not one names them all", contains(error.message, "the actions are click, collapse, link, title, resize, corner and act"), true)
    error.clear()
    on error stop

    print ""
    print "-- buttons on a block's header (Studio, 2026-12-08: Open Table)"
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", title: "Rates", content: rates,
                           actions: [{ id: "open", label: "Open Table" }, { id: "copy", label: "Copy" }] }])
    g.events = []
    ui.block_press(nb, "ed", "t", "act", "open")
    check("a press on an action is the block event act, its id the target", g.events, ["t:act:open"])
    g.events = []
    ui.block_press(nb, "ed", "t", "act", "copy")
    check("  each action its own", g.events, ["t:act:copy"])
    g.events = []
    ui.block_press(nb, "ed", "t", "title")
    check("  and the title bar beside them is still the title", g.events, ["t:title"])
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", title: "Rates", content: rates,
                           actions: [{ id: "open", label: "Open" }] }])
    g.events = []
    on error goto next
    ui.block_press(nb, "ed", "t", "act", "copy")
    check("sent again with one action, the other is gone", contains(error.message, "has no action `copy`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "x", actions: [{ label: "Go" }] }])
    check("an action with no id", contains(error.message, "is a record { id, label }"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "x", actions: [{ id: "a", label: "A" }, { id: "a", label: "B" }] }])
    check("two actions of one id", contains(error.message, "two actions with the id `a`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "x", header: false, actions: [{ id: "a", label: "A" }] }])
    check("actions with no header", contains(error.message, "the header is where its buttons are"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "x", action: [] }])
    check("a misspelled actions", contains(error.message, "did you mean `actions`?"), true)
    error.clear()
    on error stop

    print ""
    print "-- a block the user drags taller"
    big = { columns: ["n"], rows: [] }
    for i = 1 to 60
        append(big.rows, [i])
    next
    ui.write(nb, "ed", lines_of(12))
    ui.blocks(nb, "ed", [{ id: "r", line: 2, kind: "table", content: big, max_height: 100, resizable: true },
                         { id: "fixed", line: 6, kind: "text", content: "x" }])
    r0 = one_block("r")
    check("its max_height is read back", r0.max_height, 100)
    g.events = []
    ui.block_press(nb, "ed", "r", "resize", "120")
    r1 = one_block("r")
    check("dragged down 120 pixels, its max_height is 120 more", r1.max_height, 220)
    check("and it is drawn taller by as much", r1.height - r0.height, 120)
    check("the release says resize", g.events, ["r:resize"])
    ui.block_press(nb, "ed", "r", "resize", "-5000")
    check("dragged past the least, it stops at 20", one_block("r").max_height, 20)
    ' the same short content with and without a grip: the grip takes room
    ' of its own, so it adds to the block rather than squeezing the body
    ui.blocks(nb, "ed", [{ id: "g1", line: 2, kind: "text", content: "one line", resizable: true },
                         { id: "g0", line: 4, kind: "text", content: "one line" },
                         { id: "fixed", line: 6, kind: "text", content: "x" }])
    check("a grip adds to the block's height, squeezing nothing", one_block("g1").height > one_block("g0").height, true)
    on error goto next
    ui.block_press(nb, "ed", "fixed", "resize", "40")
    check("a block that is not resizable has no grip", contains(error.message, "block `fixed` is not `resizable`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "text", content: "a", resizable: "yes" }])
    check("resizable is true or false", contains(error.message, "`resizable` must be true or false"), true)
    error.clear()
    on error stop

    print ""
    print "-- a table block that asks for its cells"
    ui.write(nb, "ed", lines_of(12))
    asking = { columns: ["a", { name: "b", align: "right" }], count: 1000000, ask: cell_of }
    g.asked = 0
    ui.blocks(nb, "ed", [{ id: "q", line: 2, kind: "table", content: asking, max_height: 200 }])
    shot = ui.capture(nb, join_path(dir, "asking.png"), { part: "ed" })
    first = g.asked
    check("a million rows, and only what is shown is asked for", first > 0 and first < 500, true)
    check("its columns aligned as a held table's are", align_of("q"), ["left", "right"])
    check("and drawn no taller than its max_height", one_block("q").height <= 200, true)
    g.asked = 0
    ui.blocks(nb, "ed", [{ id: "q", line: 2, kind: "table", content: { columns: asking.columns, count: 3, ask: cell_of }, max_height: 200 }])
    shot = ui.capture(nb, join_path(dir, "asking3.png"), { part: "ed" })
    check("sent again with a new count, it asks again, for the rows there are", g.asked > 0 and g.asked <= 6, true)
    ui.blocks(nb, "ed", [{ id: "lib", line: 2, kind: "table", content: { columns: ["x"], count: 2, ask: blockcells.cell } }])
    shot = ui.capture(nb, join_path(dir, "asklib.png"), { part: "ed" })
    ' that it was the library's function that answered is the runner's: it
    ' prints "library asked" each time, which this program cannot see
    check("a library's function asks too (the block is drawn, nothing raised)", one_block("lib").height > 0, true)
    shared = { columns: ["x"], count: 2, ask: cell_by_block, ask_row_name: name_by_block }
    ui.blocks(nb, "ed", [{ id: "q1", line: 1, kind: "table", content: shared },
                         { id: "q2", line: 3, kind: "table", content: shared }])
    shot = ui.capture(nb, join_path(dir, "askboth.png"), { part: "ed" })
    sort(g.blocks_asked)
    check("one ask of three parameters serves two blocks, each asking as itself", g.blocks_asked, ["q1", "q2"])
    check("  and a row's name of two, drawn as each block's", one_block("q1").row_names, ["q1 row 1", "q1 row 2"])
    check("  the other's its own", one_block("q2").row_names, ["q2 row 1", "q2 row 2"])
    on error goto next
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [], count: 1, ask: cell_of } }])
    check("rows and ask both", contains(error.message, "has both `rows` and `ask`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], ask: cell_of } }])
    check("ask with no count", contains(error.message, "says how many rows there are: a `count`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], count: -1, ask: cell_of } }])
    check("a negative count", contains(error.message, "a whole number from 0"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], count: 1, ask: "cell_of" } }])
    check("ask as text, not the function", contains(error.message, "`ask` is the function asked for each cell"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1]], count: 1 } }])
    check("a count with no ask", contains(error.message, "has a `count` and no `ask`"), true)
    error.clear()
    on error stop

    print ""
    print "-- the row header and the corner (Studio's tall view)"
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: rates },
                         { id: "p", line: 5, kind: "text", content: "prose" }])
    check("a table's rows are numbered from 1, as Qt draws them", one_block("t").row_names, ["1", "2"])
    check("a text block has no row header", has(one_block("p"), "row_names"), false)
    g.events = []
    shot = ui.capture(nb, join_path(dir, "corner0.png"), { part: "ed" })
    ui.block_press(nb, "ed", "t", "corner")
    check("a press on the corner is a corner event", g.events, ["t:corner"])
    shot = ui.capture(nb, join_path(dir, "corner1.png"), { part: "ed" })
    ' Qt's own corner selects every cell, which would be drawn
    check("and selects nothing: drawn the same before and after",
          read({file}join_path(dir, "corner0.png")) = read({file}join_path(dir, "corner1.png")), true)
    named = { columns: rates.columns, rows: rates.rows, row_names: ["first", {date}"2027-01-03"] }
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: named }])
    check("row_names name the rows, each through string()", one_block("t").row_names, ["first", "2027-01-03"])
    g.events = []
    ui.block_press(nb, "ed", "t", "corner")
    check("a named table has its corner too", g.events, ["t:corner"])
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: { columns: rates.columns, rows: rates.rows, row_names: ["a", "b"] } }])
    check("names changed on a kept id are drawn anew", one_block("t").row_names, ["a", "b"])
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: rates }])
    check("and taken away, the rows are numbered again", one_block("t").row_names, ["1", "2"])
    big = []
    for i = 1 to 1001
        append(big, [i])
    next
    ui.blocks(nb, "ed", [{ id: "big", line: 3, kind: "table", content: { columns: ["n"], rows: big } }])
    check("past 1000 rows, the rows shown are numbered", one_block("big").row_names[19], "20")
    g.named = 0
    g.asked = 0
    ui.blocks(nb, "ed", [{ id: "q", line: 2, kind: "table", max_height: 200,
                           content: { columns: ["v"], count: 1000000, ask: cell_of, ask_row_name: name_of } }])
    shot = ui.capture(nb, join_path(dir, "asknames.png"), { part: "ed" })
    check("a million rows, and only the names Qt measures and shows are asked for", g.named > 0 and g.named < 500, true)
    check("an asking table's rows are named by its ask_row_name", slice(one_block("q").row_names, 0, 3), ["field 0", "field 1", "field 2"])
    g.named = 0
    shot = ui.capture(nb, join_path(dir, "asknames2.png"), { part: "ed" })
    check("drawn again, no name is asked again (kept until the block is sent again)", g.named, 0)
    ui.blocks(nb, "ed", [{ id: "q", line: 2, kind: "table", content: { columns: ["v"], count: 3, ask: cell_of } }])
    check("an asking table without one numbers its rows", one_block("q").row_names, ["1", "2", "3"])
    g.events = []
    ui.block_press(nb, "ed", "q", "corner")
    check("an asking table has its corner too", g.events, ["q:corner"])
    ui.blocks(nb, "ed", [{ id: "p", line: 5, kind: "text", content: "prose" }])
    on error goto next
    ui.block_press(nb, "ed", "p", "corner")
    check("a text block has no corner", contains(error.message, "block `p` is not a table, so it has no corner"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1], [2]], row_names: ["one"] } }])
    check("row_names short of the rows", contains(error.message, "`row_names` has 1 names for 2 rows; it takes one a row"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1]], row_names: "one" } }])
    check("row_names not an array", contains(error.message, "`row_names` is an array with one name a row"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], count: 1, ask: cell_of, row_names: ["one"] } }])
    check("an asking table given row_names", contains(error.message, "so it asks for its rows' names too: `ask_row_name`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1]], ask_row_name: name_of } }])
    check("a held table given ask_row_name", contains(error.message, "so it holds their names too: `row_names`"), true)
    error.clear()
    ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], count: 1, ask: cell_of, ask_row_name: "name_of" } }])
    check("ask_row_name as text, not the function", contains(error.message, "`ask_row_name` is the function asked for each row's name"), true)
    error.clear()
    on error stop

    print ""
    print "-- asked columns and rows aligned (Studio's tall view of a large table)"
    tall = { column_count: 1000000, ask_column_name: col_of, count: 1000000, ask: cell_of,
             ask_row_name: name_of, ask_row_align: align_row }
    g.cols = 0
    g.aligned = 0
    g.asked = 0
    ui.blocks(nb, "ed", [{ id: "tall", line: 2, kind: "table", max_height: 200, content: tall }])
    shot = ui.capture(nb, join_path(dir, "tall.png"), { part: "ed" })
    b = one_block("tall")
    check("a million columns, as its model says", b.column_count, 1000000)
    check("their headings asked of ask_column_name", slice(b.column_names, 0, 3), ["record 1", "record 2", "record 3"])
    check("each row aligned as ask_row_align says", slice(b.row_align, 0, 3), ["right", "center", "right"])
    check("a million by a million, and only the headings Qt measures and shows are asked for", g.cols > 0 and g.cols <= 250, true)
    check("and the cells shown", g.asked > 0 and g.asked < 500, true)
    check("and the rows' alignments shown", g.aligned > 0 and g.aligned < 500, true)
    g.cols = 0
    ui.blocks(nb, "ed", [{ id: "tall", line: 2, kind: "table", max_height: 200, content: tall }])
    shot = ui.capture(nb, join_path(dir, "tall2.png"), { part: "ed" })
    check("sent again (the data changed), the headings are asked again", g.cols > 0, true)
    ui.blocks(nb, "ed", [{ id: "tall", line: 2, kind: "table", content: { column_count: 3, count: 2, ask: cell_of } }])
    b = one_block("tall")
    check("a column_count alone numbers its headings", [b.column_count, b.column_names], [3, ["1", "2", "3"]])
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: { columns: ["field", "1", "2"],
                           rows: [["price", 1.5, 2], ["name", "a", "b"]], row_align: ["right", "left"] } }])
    b = one_block("t")
    check("a held table's rows aligned by row_align", b.row_align, ["right", "left"])
    check("and its column headings read back", b.column_names, ["field", "1", "2"])
    ui.blocks(nb, "ed", [{ id: "t", line: 3, kind: "table", content: { columns: ["field", "1", "2"],
                           rows: [["price", 1.5, 2], ["name", "a", "b"]], row_align: ["left", "center"] } }])
    check("a new row_align on a kept id is drawn anew", one_block("t").row_align, ["left", "center"])
    on error goto next
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1]], column_count: 1 } }])
    check("a held table given column_count", contains(error.message, "holds its rows, so it names its columns: `columns`, not `column_count`"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], column_count: 1, count: 1, ask: cell_of } }])
    check("columns and column_count both", contains(error.message, "has both `columns` and `column_count`"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { ask_column_name: col_of, count: 1, ask: cell_of } }])
    check("ask_column_name without column_count", contains(error.message, "so it says how many columns there are: a `column_count`"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { column_count: 0, count: 1, ask: cell_of } }])
    check("a column_count of 0", contains(error.message, "`column_count` is a whole number from 1"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { column_count: 2, ask_column_name: "col_of", count: 1, ask: cell_of } }])
    check("ask_column_name as text, not the function", contains(error.message, "`ask_column_name` is the function asked for each column's name"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { column_count: 2, count: 1, ask: cell_of, row_align: ["left"] } }])
    check("an asking table given row_align", contains(error.message, "so it asks how each row is aligned too: `ask_row_align`"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1]], ask_row_align: align_row } }])
    check("a held table given ask_row_align", contains(error.message, "so it holds their alignment too: `row_align`"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: [{ name: "a", align: "right" }], rows: [[1]], row_align: ["left"] } }])
    check("aligned by column and by row", contains(error.message, "aligns its columns and its rows; a table is aligned by one or the other"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1], [2]], row_align: ["left"] } }])
    check("row_align short of the rows", contains(error.message, "`row_align` is an array with one alignment a row (2 rows)"), true)
    error.clear()
    x = ui.blocks(nb, "ed", [{ id: "x", line: 1, kind: "table", content: { columns: ["a"], rows: [[1]], row_align: ["middle"] } }])
    check("an alignment that is not one", contains(error.message, "`row_align` 1 is \"left\", \"right\" or \"center\""), true)
    error.clear()
    on error stop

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
