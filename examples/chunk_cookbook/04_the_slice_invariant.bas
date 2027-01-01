' Recipe 4 -- The property that makes provenance real: a chunk's text IS the
' bytes at its range.
'
' Nothing is normalised, re-flowed or cleaned, so byte_slice(source, offset,
' length) gives back exactly c.text -- for every chunk, whatever the options.
' A citation built from chunk.describe can therefore be CHECKED against the
' file it names, which is the difference between a citation and a claim.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each o in [ {}, { size: 60 }, { size: 40, overlap: 10 } ]
        chunks = chunk.text(text, o)
        held = 0
        for each c in chunks
            s = c.source
            if byte_slice(text, s.byte_offset, s.byte_length) = c.text then
                held = held + 1
            end if
        end for
        print encode(o) + ": " + held + " of " + count(chunks) + " chunks are the bytes their range names"
    end for
    c = chunk.text(text, { file: "report.md", size: 60 })[2]
    print "cite: " + chunk.describe(c) + " -> " + encode(c.text)
end program
