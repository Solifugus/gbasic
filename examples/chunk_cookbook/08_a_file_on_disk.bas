' Recipe 8 -- A folder of documents, each chunk naming its file.
'
' `file:` is whatever the program wants a citation to name: a path, a
' document id, a URL. Here each file under the folder is read and chunked,
' and a count per file says how much each contributed -- the shape of an
' ingestion step, before embedding.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    folder = "examples/chunk_cookbook"
    total = 0
    for each f in files(folder, "*.md")
        chunks = chunk.text(read({file}f.path), { file: f.name, size: 200, overlap: 30 })
        total = total + count(chunks)
        print f.name + ": " + count(chunks) + " chunks; first at " + chunk.describe(chunks[0])
    end for
    print total + " chunks in all"
end program
