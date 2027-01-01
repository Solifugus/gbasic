' Recipe 7 -- What to embed, what to cite, what to store.
'
' c.text is the bytes to CITE (the slice). What you EMBED may carry more: the
' heading trail above it, which chunk.context prepends -- built from the
' chunk, never written into it, so the invariant holds. What you STORE is the
' chunk plus whatever the store keys on; retrieval.store keys on a content
' hash, which belongs where the store is (sha256 is a libcrypto builtin), not
' in the chunk.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    chunks = chunk.text(text, { file: "report.md", size: 120 })
    c = chunks[2]
    print "to embed:"
    print chunk.context(c)
    print ""
    print "to cite: " + chunk.describe(c)
    print ""
    row = { id: c.source.file + ":" + c.source.byte_offset, source: chunk.describe(c),
            text: c.text, headings: c.headings }
    print "to store: " + encode(row)
end program
