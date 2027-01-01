' The pieces every recipe on docs/ai_cookbook.md shares, so a recipe shows
' one step rather than repeating the setup. Nothing here calls a model: the
' embedder and the chat model are STAND-INS handed to llm through
' llm.with_transport, the seam a live provider would take, so swapping in
' llm.openai(...) or llm.anthropic(...) changes one line of a program and
' nothing in how the rest is written.
library stack
    load chunk from "../../../stdlib/chunk.bas"
    load llm from "../../../stdlib/llm.bas"
    load gsql

    ' The documents: a folder under examples/ai_cookbook/corpus.
    function corpus()
        return "examples/ai_cookbook/corpus"
    end function

    ' Every chunk of every document, provenance on each (file, line, bytes),
    ' and the ACL the store will filter on: the report is for staff, the
    ' policy for everyone.
    function ingest(size)
        out = []
        for each f in files(corpus(), "*.md")
            acl = "everyone"
            if f.name = "report.md" then
                acl = "staff"
            end if
            for each c in chunk.text(read({file}f.path), { file: f.name, size: size, overlap: 30 })
                c.acl = acl
                append(out, c)
            end for
        end for
        return out
    end function

    ' The stand-in EMBEDDER: ten dimensions, one per word stem, 1 when the
    ' text has it and 0 when not, so that nearness is shared vocabulary. A
    ' real embedder is a model; this one is arithmetic, which is what lets
    ' the page run anywhere. It answers in the provider's own shape (data
    ' rows with an index), through the transport seam, so llm.embed reads it
    ' exactly as it reads a provider.
    function keywords()
        return ["revenue", "lease", "board", "budget", "hire", "travel", "approv", "meal", "reimburs", "mileage"]
    end function

    function embed_one(text)
        t = lower(text)
        v = []
        for each k in keywords()
            append(v, 1 if contains(t, k) else 0)
        end for
        return v
    end function

    function embedder(m, req)
        texts = decode(req.body).input
        rows = []
        for each t, i in texts
            append(rows, { index: i, embedding: embed_one(t) })
        end for
        return { status: 200, headers: {}, body: json_encode({ data: rows }) }
    end function

    ' An llm handle whose embeddings come from the stand-in.
    function embed_model()
        return llm.with_transport(llm.with_embed_model(llm.openai("gpt-x", "stand-in"), "stand-in-embedder"), embedder)
    end function

    ' The store recipe 2 builds, for the recipes after it: chunks of `size`,
    ' embedded in one batch, in a G-SQL vector column with their provenance
    ' and ACL. Answers { db, path, chunks }; the caller closes and deletes.
    function build_store(size)
        chunks = ingest(size)
        texts = []
        for each c in chunks
            append(texts, chunk.context(c))
        end for
        vectors = llm.embed(embed_model(), texts)
        path = join_path(temp_dir(), "store.gsql")
        db = gsql.connect(path, { create: true })
        db.exec("create table chunk (id integer primary key, file text, line integer, byte_offset integer, byte_length integer, acl text, text text, e vector(10))")
        rows = []
        for each c, i in chunks
            append(rows, { id: i, file: c.source.file, line: c.source.line, byte_offset: c.source.byte_offset,
                           byte_length: c.source.byte_length, acl: c.acl, text: c.text, e: vectors[i] })
        end for
        gsql.insert(db, "chunk", rows)
        return { db: db, path: path, chunks: chunks }
    end function

    function drop_store(st)
        st.db.close()
        delete_tree({dir}directory_name(st.path))
        return nothing
    end function

    ' The k nearest chunks to a question that `who` may see: the permission
    ' filter and the ranking in ONE statement, so the filter narrows before
    ' the ranking and a reader with narrow rights gets THEIR nearest chunks,
    ' never an empty answer because the global nearest belonged to others.
    function search(db, question, groups, k)
        q = llm.embed(embed_model(), [question])[0]
        return db.query("select id, file, line, byte_offset, byte_length, text, e <-> ? as distance from chunk "
                        + "where acl in (" + _placeholders(count(groups)) + ") order by e <-> ?, id limit " + string(k),
                        _params(q, groups, q))
    end function

    function _placeholders(n)
        parts = []
        i = 0
        while i < n
            append(parts, "?")
            i = i + 1
        end while
        return join(parts, ", ")
    end function

    function _params(q, groups, q2)
        out = [q]
        for each g in groups
            append(out, g)
        end for
        append(out, q2)
        return out
    end function

    ' The stand-in CHAT MODEL: answers with whatever text the program put in
    ' `stack.say` before the call, with a usage line, in Anthropic's shape.
    ' A recipe that needs a particular reply sets it; a live model would be
    ' llm.anthropic("claude-...", key) and the rest of the program unchanged.
    function chat_model(reply)
        m = llm.anthropic("claude-stand-in", "stand-in")
        m.stand_in_reply = reply
        return llm.with_transport(m, speaker)
    end function

    function speaker(m, req)
        body = { model: m.model, stop_reason: "end_turn",
                 usage: { input_tokens: 120, output_tokens: 30 },
                 content: [ { type: "text", text: m.stand_in_reply } ] }
        return { status: 200, headers: {}, body: json_encode(body) }
    end function
end library
