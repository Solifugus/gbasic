' Recipe 2 -- Chunks by structure alone: one per paragraph, list, table or
' code block, each with the headings written right above it.
'
' With no size given, a heading is never a chunk on its own: it opens the
' chunk of the unit below it, so a chunk never begins under a heading it
' does not show. The chunk's text is the exact bytes of the source between
' its first and last unit -- blank lines between them included.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each c in chunk.text(text, { file: "report.md" })
        print "-- " + c.kind + " [" + chunk.describe(c) + "] under " + encode(c.headings)
        print c.text
    end for
end program
