' Recipe 2 -- Embed the chunks in one batch, store them with their
' provenance in G-SQL's VECTOR column.
'
' llm.embed takes the batch (one request, which is how an embeddings API
' charges) and answers one vector per text, placed by the provider's index,
' not by arrival. The embedder here is a stand-in handed to llm through
' llm.with_transport -- keyword counts, so the page runs with no model -- and
' the vectors go into a `vector(10)` column beside the chunk's file, line,
' bytes and ACL. Retrieval needs no second database: the store is G-SQL.
program main(args)
    load stack from "lib/stack.bas"
    load chunk from "../../stdlib/chunk.bas"
    load llm from "../../stdlib/llm.bas"
    load gsql

    chunks = stack.ingest(300)
    texts = []
    for each c in chunks
        append(texts, chunk.context(c))       ' embed the heading trail too; cite c.text
    end for
    vectors = llm.embed(stack.embed_model(), texts)
    print count(vectors) + " vectors of " + len(vectors[0]) + " dimensions, one per chunk"

    path = join_path(temp_dir(), "store.gsql")
    db = gsql.connect(path, { create: true })
    db.exec("create table chunk (id integer primary key, file text, line integer, byte_offset integer, byte_length integer, acl text, text text, e vector(10))")
    rows = []
    for each c, i in chunks
        append(rows, { id: i, file: c.source.file, line: c.source.line, byte_offset: c.source.byte_offset,
                       byte_length: c.source.byte_length, acl: c.acl, text: c.text, e: vectors[i] })
    end for
    gsql.insert(db, "chunk", rows)
    print db.query("select count(*) as n from chunk")[0].n + " chunks stored"
    print "the first: " + encode(db.query("select file, line, acl from chunk where id = 0")[0])
    db.close()
    delete_tree({dir}directory_name(path))
end program
