' 2000 random edits to a source declared `edits: true` -- ranges replaced by
' ui.replace_text with text holding line breaks, an emoji and accents, and
' keys typed -- the log replayed onto the text before each hundred and held
' to the text the editor holds (tests/run_ui_edits.sh, tier random).
window w( title: "Random" )
    column
        source ed( edits: true )
    end column
end window

function index_of(t, line, column)
    lines = split(t, "\n")
    at = 0
    i = 1
    while i < line
        at = at + len(lines[i - 1]) + 1
        i = i + 1
    end while
    return at + column - 1
end function

function replay(t, edits)
    for each e in edits
        a = index_of(t, e.line, e.column)
        b = index_of(t, e.line2, e.column2)
        if mid(t, a, b - a) != e.removed then
            return "REMOVED MISMATCH"
        end if
        t = mid(t, 0, a) + e.inserted + mid(t, b, len(t) - b)
    end for
    return t
end function

' a 1-based line and column of a 0-based codepoint index of t
function place(t, at)
    line = 1
    col = 1
    i = 0
    while i < at
        if mid(t, i, 1) = "\n" then
            line = line + 1
            col = 1
        else
            col = col + 1
        end if
        i = i + 1
    end while
    return { line: line, column: col }
end function

program main( args )
    seed = number(args[0])
    bits = ["a", "bc", "\n", "😀", "é", "x\ny", "", " ", "zz\n\n", "ü"]
    ui.open(w)
    ui.write(w, "ed", "start\ntext")
    got = ui.edits(w, "ed")
    t = ui.read(w, "ed")
    before = t
    bad = 0
    checks = 0
    n = 0
    s = seed
    while n < 2000
        s = mod(s * 1103515245 + 12345, 2147483648)
        size = len(t)
        a = mod(s, size + 1)
        s = mod(s * 1103515245 + 12345, 2147483648)
        b = a + mod(s, 4)
        if b > size then
            b = size
        end if
        s = mod(s * 1103515245 + 12345, 2147483648)
        if mod(s, 5) = 0 then
            ' a key, typed at the caret placed at a
            p = place(t, a)
            ui.set(w, "ed", "caret", { line: p.line, column: p.column })
            k = ui.key(w, "ed", "q")
        else
            p1 = place(t, a)
            p2 = place(t, b)
            ui.replace_text(w, "ed", { line: p1.line, column: p1.column, line2: p2.line, column2: p2.column,
                                       text: bits[mod(s, count(bits))] })
        end if
        t = ui.read(w, "ed")
        n = n + 1
        if mod(n, 100) = 0 then
            got = ui.edits(w, "ed")
            checks = checks + 1
            if got.lost or replay(before, got.edits) != t then
                bad = bad + 1
            end if
            before = t
        end if
    end while
    print "random " + string(seed) + ": 2000 edits, " + string(checks) + " checks, " + string(bad) + " wrong, " + string(len(t)) + " characters at the end"
end program
