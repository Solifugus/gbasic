# The gBASIC AI cookbook

Eight recipes for the AI stack fitting together — `chunk`, `llm`, G-SQL's
vector column, `tools`, `agent`, `mcp`, `trace` and `evals` — from a folder of
documents to a traced, evaluated answer. Every code block below is a real
program in `examples/ai_cookbook/`, and every output block is its committed
golden; `tests/run_ai_cookbook.sh` fails while this page disagrees with
either. The page cannot lie.

**No recipe calls a model.** The embedder and the chat model are stand-ins in
`examples/ai_cookbook/lib/stack.bas`, handed to `llm` through
`llm.with_transport` — the seam a live provider takes — so `llm.embed` and
`llm.chat` are called exactly as a program calls them and swapping in
`llm.openai(...)` or `llm.anthropic(...)` changes one line. The embedder is
ten word stems, 1 or 0 each, so nearness is shared vocabulary; it is
arithmetic, not a model, which is what lets the page run anywhere and is why
its mistakes (recipe 8) are instructive rather than embarrassing. The store is
G-SQL, so retrieval needs no second database.

This page shows the pieces meeting. Each has its own page with the depth:
[chunk](chunk_cookbook.md), [evals](evals_cookbook.md), [trace](trace_cookbook.md),
[G-SQL](gsql_cookbook.md); the design of the stack is
[ai_engineering_gaps.md](ai_engineering_gaps.md).

Run any recipe yourself:

```
./gbasic examples/ai_cookbook/01_ingest_with_provenance.bas
```

## 1. Ingest with provenance

`chunk.text` cuts each document by structure and size, and every chunk
carries its file, line and byte range, so an answer built on it can cite the
bytes it came from. The ACL is attached here, at ingest: who may see a
document is decided when it arrives, not at search. The corpus is two files
under `examples/ai_cookbook/corpus/`: a quarterly report for staff and a
travel policy for everyone.

<!--CODE:01_ingest_with_provenance-->

```basic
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
```

<!--OUT:01_ingest_with_provenance-->

```
5 chunks from 2 documents
  everyone  policy.md, line 1, bytes 0-206  ["Travel Policy","Approval"]
  everyone  policy.md, line 9, bytes 208-353  ["Travel Policy","Expenses"]
  staff  report.md, line 1, bytes 0-127  ["Quarterly Report"]
  staff  report.md, line 6, bytes 129-338  ["Quarterly Report","Costs"]
  staff  report.md, line 15, bytes 340-453  ["Quarterly Report","Outlook"]
```

## 2. Embed in one batch, store in a vector column

`llm.embed` takes the whole batch — one request, which is how an embeddings
API charges — and answers one vector per text, placed by the provider's
`index` and never by arrival. Embed `chunk.context(c)` (the heading trail on
top) and cite `c.text`. The vectors go into a G-SQL `vector(10)` column beside
the chunk's file, line, bytes and ACL, through `gsql.insert`.

<!--CODE:02_embed_and_store-->

```basic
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
```

<!--OUT:02_embed_and_store-->

```
5 vectors of 10 dimensions, one per chunk
5 chunks stored
the first: {"file":"policy.md","line":1,"acl":"everyone"}
```

## 3. Search with the permission filter

The question is embedded the same way and the store is asked for the nearest
by `<->`, **with the ACL in the same WHERE**, so the filter narrows before the
ranking. Ranking first and filtering after fails in a way that looks like an
ordinary empty result: the globally nearest chunks belong to someone else,
every one is dropped, and the reader is told nothing matched while their own
best match was never considered. A reader in `everyone` alone never sees the
report; the nearest thing they may see is far (distance 1.73), which is its
own signal.

<!--CODE:03_search_with_permissions-->

```basic
' Recipe 3 -- Search: the permission filter and the ranking in one statement.
'
' A question is embedded the same way the chunks were and the store is asked
' for the nearest by `<->`, WITH the ACL in the same WHERE: the filter
' narrows before the ranking. Ranking first and filtering after fails in a
' way that looks like an ordinary empty result -- the globally nearest chunks
' belong to someone else, every one is dropped, and the reader is told
' nothing matched while their own best match was never considered. Each hit
' carries its provenance, so the answer can cite it.
program main(args)
    load stack from "lib/stack.bas"

    st = stack.build_store(300)
    for each who in [ ["everyone", "staff"], ["everyone"] ]
        print "-- a reader in " + encode(who)
        for each q in [ "How did revenue do this quarter?", "Who approves travel over 500 dollars?", "How many hires were made?" ]
            hits = stack.search(st.db, q, who, 1)
            if count(hits) = 0 then
                print "  " + q + " -> nothing they may see"
            else
                h = hits[0]
                print "  " + q + " -> " + h.file + " line " + h.line + " (distance " + h.distance + ")"
            end if
        end for
    end for
    stack.drop_store(st)
end program
```

<!--OUT:03_search_with_permissions-->

```
-- a reader in ["everyone","staff"]
  How did revenue do this quarter? -> report.md line 1 (distance 1)
  Who approves travel over 500 dollars? -> policy.md line 1 (distance 0)
  How many hires were made? -> report.md line 6 (distance 1)
-- a reader in ["everyone"]
  How did revenue do this quarter? -> policy.md line 1 (distance 1.7320508075688772)
  Who approves travel over 500 dollars? -> policy.md line 1 (distance 0)
  How many hires were made? -> policy.md line 1 (distance 1.7320508075688772)
```

## 4. An agent with tools

`tools.define` declares what the model may call and what each tool reads or
mutates. `agent.begin` makes a run; `agent.apply(run, event)` is a pure step
answering the new run and the **actions** the caller must perform — start the
model, dispatch a tool, ask a person. A read-only tool is dispatched at once;
a mutating one produces `ask_approval` and nothing else until the approval
event arrives, which may be on another request in another process: between
events the run is a value that encodes, and stepping the revived run gives the
same actions. The model's replies here are constructed with `llm.message`; a
live one would answer the `start_model` action and be fed back the same way.

<!--CODE:04_an_agent_with_tools-->

```basic
' Recipe 4 -- An agent with tools: the run is data, the step is pure, and a
' tool that changes the world waits for a person.
'
' tools.define declares what the model may call and what each tool reads or
' mutates; agent.begin makes a run; agent.apply(run, event) answers the new
' run and the ACTIONS the caller must perform -- start the model, dispatch a
' tool, ask a person. A read-only tool is dispatched at once; a mutating one
' produces ask_approval and nothing else until the approval event arrives,
' which may be on another request in another process: between events the
' run is a value that encodes. The model's replies here are constructed with
' llm.message, so no model is called; a live one would answer the
' start_model action and its reply would be fed back the same way.
program main(args)
    load agent from "../../stdlib/agent.bas"
    load tools from "../../stdlib/tools.bas"
    load llm from "../../stdlib/llm.bas"

    function search_docs(a)
        return "policy.md line 1: travel over 500 dollars is approved by the department head"
    end function
    function file_ticket(a)
        return "ticket " + a.title + " filed"
    end function

    ts = tools.define("helpdesk", [
        { name: "search_docs", describe: "search the documents",
          params: [ { name: "q", type: "string", describe: "the question", required: true } ],
          reads: ["docs"], mutates: [], fn: search_docs },
        { name: "file_ticket", describe: "file a ticket",
          params: [ { name: "title", type: "string", describe: "its title", required: true } ],
          reads: [], mutates: ["tickets"], fn: file_ticket } ])

    function kinds(actions)
        out = []
        for each a in actions
            append(out, a.kind)
        end for
        return join(out, ", ")
    end function

    run = agent.begin({ user: "alice" }, "You are a helpdesk assistant.", ts)
    s = agent.apply(run, agent.user_event("Who approves my 800 dollar trip, and file a ticket for it"))
    print "user turn -> " + kinds(s.actions) + "; stage " + s.run.stage

    reply1 = llm.message("assistant", [ llm.text("Let me check."), llm.tool_call("c1", "search_docs", { q: "travel approval" }) ])
    s = agent.apply(s.run, agent.model_event(reply1, { input: 200, output: 20 }))
    print "model asks to read -> " + kinds(s.actions) + "; stage " + s.run.stage
    result = tools.dispatch(ts, "search_docs", { q: "travel approval" })
    s = agent.apply(s.run, agent.tool_result_event("c1", result))
    print "tool result -> " + kinds(s.actions)

    reply2 = llm.message("assistant", [ llm.tool_call("c2", "file_ticket", { title: "Trip approval for alice" }) ])
    s = agent.apply(s.run, agent.model_event(reply2, { input: 260, output: 15 }))
    print "model asks to WRITE -> " + kinds(s.actions) + "; stage " + s.run.stage

    stored = encode(s.run)
    later = agent.apply(decode(stored), agent.approval_event("c2", true))
    print "after a person says yes (on a revived run) -> " + kinds(later.actions)
    print "tokens so far: " + encode(later.run.usage)
end program
```

<!--OUT:04_an_agent_with_tools-->

```
user turn -> start_model; stage calling_model
model asks to read -> emit_text, dispatch_tool; stage awaiting_tool
tool result -> start_model
model asks to WRITE -> ask_approval; stage awaiting_approval
after a person says yes (on a revived run) -> dispatch_tool
tokens so far: {"input":460,"output":35,"cache_read":0,"cache_write":0}
```

## 5. The same toolset over MCP

`mcp.handle` turns one JSON-RPC request into one response, in process; the
stdio and HTTP transports both call it, so a toolset published to an outside
client is the toolset the agent used, its schema generated from the same
declaration. `mcp.serve_stdio(ts, opts)` is the one-line server.

<!--CODE:05_publish_over_mcp-->

```basic
' Recipe 5 -- The same toolset published over the Model Context Protocol.
'
' mcp.handle turns one JSON-RPC request into one response, in process: the
' stdio and HTTP transports both call it, so a toolset published to an
' outside client is the toolset the agent used, with its schema generated
' from the same declaration. initialize, tools/list and tools/call are shown
' here as the client would send them; mcp.serve_stdio(ts, opts) is the
' one-line server.
program main(args)
    load mcp from "../../stdlib/mcp.bas"
    load tools from "../../stdlib/tools.bas"

    function search_docs(a)
        return "policy.md line 1: travel over 500 dollars is approved by the department head"
    end function

    ts = tools.define("helpdesk", [
        { name: "search_docs", describe: "search the documents",
          params: [ { name: "q", type: "string", describe: "the question", required: true } ],
          reads: ["docs"], mutates: [], fn: search_docs } ])
    opts = { name: "helpdesk-mcp", version: "1.0.0" }

    function ask(ts, opts, req)
        return decode(mcp.handle(ts, opts, json_encode(req)))
    end function

    i = ask(ts, opts, { jsonrpc: "2.0", id: 1, method: "initialize", params: { protocolVersion: "2025-06-18" } })
    print "initialize -> protocol " + i.result.protocolVersion + ", server " + i.result.serverInfo.name
    l = ask(ts, opts, { jsonrpc: "2.0", id: 2, method: "tools/list" })
    print "tools/list -> " + l.result.tools[0].name + ": " + l.result.tools[0].description
    print "  input schema: " + encode(l.result.tools[0].inputSchema)
    c = ask(ts, opts, { jsonrpc: "2.0", id: 3, method: "tools/call", params: { name: "search_docs", arguments: { q: "travel" } } })
    print "tools/call -> " + c.result.content[0].text
    u = ask(ts, opts, { jsonrpc: "2.0", id: 4, method: "tools/call", params: { name: "nosuch", arguments: {} } })
    print "an unknown tool -> isError " + u.result.isError
end program
```

<!--OUT:05_publish_over_mcp-->

```
initialize -> protocol 2025-06-18, server helpdesk-mcp
tools/list -> search_docs: search the documents
  input schema: {"type":"object","properties":{"q":{"type":"string","description":"the question"}},"required":["q"]}
tools/call -> policy.md line 1: travel over 500 dollars is approved by the department head
an unknown tool -> isError true
```

## 6. Trace the run

A root span for the request, the search and the model call as children.
`llm.with_trace` puts the parent span on the handle and `llm.chat` answers the
call's span on `r.span`, token counts as metrics and the cost when the handle
carries prices — no signature changes, and nothing recorded when no trace is
carried. `trace.report` rolls metrics up the tree and computes each span's
self time. Notice what the model call's span does not carry: no prompt, no
reply, only the admitted attributes and the counts.

<!--CODE:06_trace_the_run-->

```basic
' Recipe 6 -- Trace the run: where the time, the tokens and the money went.
'
' A root span for the request; the search and the model call as children.
' llm.with_trace puts the parent span on the handle and llm.chat answers the
' call's span on r.span, with the token counts as metrics and the cost when
' the handle carries prices -- no signature changes, and nothing recorded
' when no trace is carried. The report rolls metrics up the tree and computes
' each span's self time. (docs/trace_cookbook.md has the depth.)
program main(args)
    load stack from "lib/stack.bas"
    load trace from "../../stdlib/trace.bas"
    load llm from "../../stdlib/llm.bas"

    st = stack.build_store(300)
    root = trace.begin("answer", { attributes: { route: "/ask" } })
    spans = []

    s = trace.open(root, "search", { kind: "client", attributes: { index: "chunk" } })
    hits = stack.search(st.db, "Who approves travel over 500 dollars?", ["everyone", "staff"], 2)
    append(spans, trace.close(s, { metrics: { hits: count(hits) } }))

    m = stack.chat_model("Travel over 500 dollars is approved by the department head (policy.md, line 1).")
    m = llm.with_prices(m, { "claude-stand-in": { input: {USD}3, output: {USD}15 } })
    m = llm.with_trace(m, root)
    r = llm.chat(m, "Answer from the passages, and cite them.", [ { role: "user", content: "Who approves travel over 500 dollars?\n\n" + hits[0].text } ])
    append(spans, r.span)
    print "answer: " + r.text
    append(spans, trace.close(root))

    for each p in trace.report(spans).spans
        print (p.name + ": kind " + p.kind + ", status " + p.status.code + ", metrics " + encode(p.metrics_total)
               + ", attributes " + encode(p.attributes))
    end for
    print "the model call's span is a child of the root: " + (r.span.parent_span_id = root.span_id)
    stack.drop_store(st)
end program
```

<!--OUT:06_trace_the_run-->

```
answer: Travel over 500 dollars is approved by the department head (policy.md, line 1).
search: kind client, status ok, metrics {"hits":2}, attributes {"index":"chunk"}
llm.chat: kind client, status ok, metrics {"input_tokens":120,"output_tokens":30,"cache_read":0,"cache_write":0,"cost":{"money":"0.000810","currency":"USD"}}, attributes {"model":"claude-stand-in","provider":"anthropic"}
answer: kind internal, status ok, metrics {"hits":2,"input_tokens":120,"output_tokens":30,"cache_read":0,"cache_write":0,"cost":{"money":"0.000810","currency":"USD"}}, attributes {"route":"/ask"}
the model call's span is a child of the root: true
```

## 7. Evaluate the answers

A dataset of questions, each with the phrase its answer must contain; the
pipeline answers the text of its top hit; a scoring function asks whether the
text holds the phrase. One question fails — "What is the lease now?" — because
the stand-in embedder finds `lease` in the first report chunk and the table
alike and breaks the tie by id. Then a judge grades the same passages against
a rubric, its token usage summed.

<!--CODE:07_evaluate_the_answers-->

```basic
' Recipe 7 -- Evaluate: does the passage the search finds hold the answer?
'
' A dataset of questions, each with the phrase its answer must contain; the
' pipeline is the search of recipe 3, answering the TEXT of its top hit; a
' scoring function asks whether that text holds the phrase. Then a judge
' grades the same passages against a rubric -- a stand-in model here,
' answering through the same transport seam, so the recipe runs without one
' -- and its token usage is summed. (docs/evals_cookbook.md has the depth.)
program main(args)
    load stack from "lib/stack.bas"
    load evals from "../../stdlib/evals.bas"

    st = stack.build_store(300)
    cases = evals.cases([
        { id: "revenue", input: "How did revenue do this quarter?", expected: "nine percent" },
        { id: "lease", input: "What is the lease now?", expected: "14000" },
        { id: "approval", input: "Who approves travel over 500 dollars?", expected: "department head" },
        { id: "meals", input: "How much is reimbursed for meals?", expected: "60 dollars" },
        { id: "board", input: "When does the board meet?", expected: "February" },
        { id: "hires", input: "How many hires were made?", expected: "two hires" } ])

    function top_text(c)
        return stack.search(st.db, c.input, ["everyone", "staff"], 1)[0].text
    end function
    function holds_answer(c)
        return contains(c.output, c.expected)
    end function

    r = evals.run(cases, top_text, { name: "search, size 300" })
    e = evals.score(r, holds_answer)
    print evals.describe(e)
    for each c in e.cases
        print "  " + c.id + " " + c.score + ": top hit begins " + encode(left(c.output, 36))
    end for

    j = evals.judge(stack.chat_model("{\"score\": 1, \"reason\": \"the passage holds the answer\"}"),
                    "The output passage answers the input question.")
    g = evals.score(r, j)
    print evals.describe(g) + "; judge tokens " + encode(g.usage)
    stack.drop_store(st)
end program
```

<!--OUT:07_evaluate_the_answers-->

```
search, size 300: mean 0.833 over 6 scored of 6, 5 perfect, 0 errors, 0 unscored
  revenue 1: top hit begins "# Quarterly Report\n\nRevenue grew nin"
  lease 0: top hit begins "# Quarterly Report\n\nRevenue grew nin"
  approval 1: top hit begins "# Travel Policy\n\n## Approval\n\nTravel"
  meals 1: top hit begins "## Expenses\n\nMeals are reimbursed at"
  board 1: top hit begins "## Outlook\n\nWe expect the services l"
  hires 1: top hit begins "## Costs\n\n| Item      | Q3    | Q4  "
search, size 300: mean 1 over 6 scored of 6, 6 perfect, 0 errors, 0 unscored; judge tokens {"input":720,"output":180,"cache_read":0,"cache_write":0}
```

## 8. Two versions, compared

Version 1 chunks at 300 codepoints, version 2 at 120. `evals.compare` pairs
the two runs by case id and answers how many questions got better, how many
worse, the exact sign test and the changed cases by name. The smaller chunks
cut one answer in half: the passage that says who approves travel is split
across two windows, and the top hit is the half without the answer. That is a
measurement of a retrieval change, which is what the harness is for.

<!--CODE:08_compare_two_versions-->

```basic
' Recipe 8 -- Two versions of the pipeline, compared on the same questions.
'
' Version 1 chunks at 300 codepoints, version 2 at 120. evals.compare pairs
' the two scored runs by case id and answers how many questions got better,
' how many worse, the exact sign test and the changed cases by name -- a
' measurement of a retrieval change, not an impression of it. Here the
' smaller chunks cut one answer in half: the passage that says who approves
' travel is split across two windows and the top hit is the half without
' the answer.
program main(args)
    load stack from "lib/stack.bas"
    load evals from "../../stdlib/evals.bas"

    cases = evals.cases([
        { id: "revenue", input: "How did revenue do this quarter?", expected: "nine percent" },
        { id: "lease", input: "What is the lease now?", expected: "14000" },
        { id: "approval", input: "Who approves travel over 500 dollars?", expected: "department head" },
        { id: "meals", input: "How much is reimbursed for meals?", expected: "60 dollars" },
        { id: "board", input: "When does the board meet?", expected: "February" },
        { id: "hires", input: "How many hires were made?", expected: "two hires" } ])

    ' two stores, two pipelines: a function reaches a program-level variable
    ' by name, so each pipeline names its own store (gBASIC has no closures)
    st_a = stack.build_store(300)
    st_b = stack.build_store(120)
    function top_a(c)
        return stack.search(st_a.db, c.input, ["everyone", "staff"], 1)[0].text
    end function
    function top_b(c)
        return stack.search(st_b.db, c.input, ["everyone", "staff"], 1)[0].text
    end function
    function holds_answer(c)
        return contains(c.output, c.expected)
    end function

    a = evals.score(evals.run(cases, top_a, { name: "v1, size 300" }), holds_answer)
    b = evals.score(evals.run(cases, top_b, { name: "v2, size 120" }), holds_answer)
    print evals.describe(a)
    print evals.describe(b)
    d = evals.compare(a, b)
    print evals.describe(d)
    print "changed: " + encode(d.changed)
    for each c in b.cases
        if c.id = "approval" then
            print "v2's top hit for approval: " + encode(c.output)
        end if
    end for
    stack.drop_store(st_a)
    stack.drop_store(st_b)
end program
```

<!--OUT:08_compare_two_versions-->

```
v1, size 300: mean 0.833 over 6 scored of 6, 5 perfect, 0 errors, 0 unscored
v2, size 120: mean 0.667 over 6 scored of 6, 4 perfect, 0 errors, 0 unscored
b - a: -0.167 mean over 6 pairs; 0 improved, 1 regressed, 5 unchanged; sign test p 1, paired t p 0.363
changed: [{"id":"approval","a":1,"b":0}]
v2's top hit for approval: "# Travel Policy\n\n## Approval\n\nTravel under 500 dollars needs no approval. Travel over 500 dollars is"
```

