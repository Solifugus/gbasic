' Recipe 3 -- A size, an overlap, and a table kept whole.
'
' `size` is in codepoints (what `len` counts). Consecutive units pack up to
' it; a heading always starts a chunk; a paragraph too long is cut where it
' breaks best (a paragraph gap, a line, a sentence, a word) with the next
' chunk starting `overlap` codepoints back, on a word; and a table or a code
' block is kept whole however long, because half a table is not a table.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each c in chunk.text(text, { size: 90, overlap: 20 })
        print "-- " + c.kind + ", " + len(c.text) + " codepoints [" + chunk.describe(c) + "]"
        print c.text
    end for
end program
