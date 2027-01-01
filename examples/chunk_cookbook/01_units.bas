' Recipe 1 -- The parse: what the library sees in a text before it cuts.
'
' chunk.units answers one record per structural unit -- heading, paragraph,
' list, table, code -- each with the exact bytes it is, where it starts (the
' line, the byte offset) and the trail of headings in force above it. Nothing
' is cut yet; this is the view the cutting works from.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each u in chunk.units(text)
        print (u.kind + "  line " + u.line + "  bytes " + u.byte_offset + "-" + (u.byte_offset + u.byte_length)
               + "  under " + encode(u.headings))
    end for
end program
