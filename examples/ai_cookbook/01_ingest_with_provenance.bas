' Recipe 1 -- Ingest: a folder of documents into chunks that know where they
' came from.
'
' chunk.text cuts each document by structure and size and every chunk
' carries its file, line and byte range -- so an answer built on a chunk can
' cite the bytes it came from. The ACL is added here because the store will
' filter on it: who may see a document is decided at ingest, not at search.
' (docs/chunk_cookbook.md has the depth.)
program main(args)
    load stack from "lib/stack.bas"
    load chunk from "../../stdlib/chunk.bas"

    chunks = stack.ingest(300)
    print count(chunks) + " chunks from " + count(files(stack.corpus(), "*.md")) + " documents"
    for each c in chunks
        print "  " + c.acl + "  " + chunk.describe(c) + "  " + encode(c.headings)
    end for
end program
