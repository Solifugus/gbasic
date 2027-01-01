# AI-stack documentation: the registry rows to apply

Status: **hand-off, 2027-01-01.** Branch `ai/aidocs` from origin/master
2b2c691a adds, all on the shared four-tier harness (tests/cookbook_harness.sh):
three per-library cookbooks -- docs/chunk_cookbook.md (8 recipes),
docs/evals_cookbook.md (5; recipe 3 records the judge's replies as llm.replay
fixtures and scores through them; skips without webclient),
docs/trace_cookbook.md (6; clock readings given as `at:`, ids never printed)
-- and the stack-wide docs/ai_cookbook.md (8 recipes: chunk, embed and store
in G-SQL's vector column, search with the permission filter, an agent with
tools, the toolset over MCP, the run traced, the answers evaluated, two
versions compared; the embedder and the chat model are stand-ins in
examples/ai_cookbook/lib/stack.bas handed to llm through llm.with_transport,
so no recipe calls a model; skips without webclient or G-SQL). 24, 15, 18 and
24 harness checks pass, both lanes. Plus three design pages recording the
contracts that lived only in commit messages: docs/trace_design.md (§7, the
call sites, is a marked placeholder for gbasic-21 to fill), docs/chunk_design.md,
docs/evals_design.md. The integrating session applies the rows below and
deletes this file or indexes it.

Until applied, `run_docs_gate` reports: the seven pages not indexed in
docs/README.md, this file not indexed, the README cookbook section's count
(18 to 22) and missing links, and the suite count (296 to 300) in README.md
and examples/gbasic_site/site.bas.

## README.md

Lines 17 and 697: **296** suites becomes **300**. In the **Cookbooks** section
(line 737), "Eighteen of them" becomes "Twenty-two of them", and a new group
after *Data and presentation*:

```markdown
*The AI stack*

- [The AI stack, end to end](docs/ai_cookbook.md) — a folder of documents
  chunked, embedded and stored in G-SQL's vector column, searched with the
  permission filter in the ranking, answered by an agent with tools and over
  MCP, traced, evaluated, and two versions compared; no recipe calls a model
- [Chunking with provenance](docs/chunk_cookbook.md) — a document cut by
  structure and by size, every chunk the bytes its range names, pages, a size
  in tokens by a measured ratio, what to embed and what to cite
- [Evaluation](docs/evals_cookbook.md) — cases, a run with each raise kept,
  scores by exact match, a function or a recorded judge, kappa against people,
  two versions paired by case
- [Tracing](docs/trace_cookbook.md) — spans as values, self time by the
  clipped union of children, errors and unfinished spans kept visible, the
  admitted attributes, a trace across processes, a sink
```

## examples/gbasic_site/site.bas

Line 280: `suites: "296"` becomes `"300"`.

## docs/README.md

Seven rows in the documents table -- the cookbooks beside the other
cookbooks, the design pages beside retrieval_design.md and agent_design.md:

```markdown
| [ai_cookbook.md](ai_cookbook.md) | Shipped | 8 recipes for the AI stack fitting together: ingest with provenance, embed in one batch and store in a G-SQL vector column, search with the permission filter in the ranking, an agent with tools and the approval gate, the same toolset over MCP, the run traced with self time and cost, the answers evaluated, two chunk sizes compared paired. The embedder and the chat model are stand-ins through llm.with_transport, so no recipe calls a model. `tests/run_ai_cookbook.sh`. |
| [trace_design.md](trace_design.md) | Shipped | `stdlib/trace.bas` -- spans as values, and why there is no trace object: a threaded one measured quadratic (10,000 spans 1.2 s, 30,000 15 s) and the repair a C programmer reaches for does not exist under value semantics. Completion stated never implied (no `finally`, so a parent closes over open children and the report records it; an unfinished span stays observable), self by the clipped union of children, privacy enforced on three surfaces (attributes an admitted set, metrics apart and summed, status.message bounded and truncated), W3C Trace Context adoption as a value. §7, the llm call sites, is the integrating session's. |
| [chunk_design.md](chunk_design.md) | Shipped | `stdlib/chunk.bas` -- the slice invariant (a chunk's text IS the bytes at its range), what a unit is, how the cut is made (a heading starts a chunk, a table or code block is never split, the best break past the window's half, a window begins on text), pages, tokens by a measured ratio, what is deliberately not here, and the control that did not control. |
| [evals_design.md](evals_design.md) | Shipped | `stdlib/evals.bas` -- a run is data and a recorded run is a fixture; a raised case scores 0 and an off-scale judge leaves a case unscored; the judge checked by kappa; two versions paired by id, never by position, with the control that had to move to where the pairing is. |
| [chunk_cookbook.md](chunk_cookbook.md) | Shipped | 8 recipes for `chunk`: the parse, chunks by structure, a size with a table kept whole, the slice invariant checked, pages with the heading trail carried across them, a size in tokens by a measured ratio, what to embed against what to cite, a folder of documents. `tests/run_chunk_cookbook.sh`. |
| [evals_cookbook.md](evals_cookbook.md) | Shipped | 5 recipes for `evals`: cases and a run with a raise kept, exact and function scoring, a judge recorded once as llm.replay fixtures and replayed (no recipe calls a model), kappa against a person's labels, two versions paired by case id. `tests/run_evals_cookbook.sh`. |
| [trace_cookbook.md](trace_cookbook.md) | Shipped | 6 recipes for `trace`: spans as values, self time when children overlap or outlive their parent, errors and a span nobody closed, the admitted attributes and a payload on purpose, W3C Trace Context across processes, a sink. `tests/run_trace_cookbook.sh`. |
```

And, only if this file is kept:

```markdown
| [ai/FINDINGS-aidocs.md](ai/FINDINGS-aidocs.md) | Record | The registry rows the three AI-stack cookbooks needed. |
```

## CLAUDE.md (the suite list)

```text
./tests/run_ai_cookbook.sh   # Checks docs/ai_cookbook.md on the shared cookbook harness (RUN/CODE/OUTPUT/COVER over examples/ai_cookbook/*.bas): the stack fitting together -- chunk, embed and store in G-SQL's vector column, search with the ACL in the ranking, an agent with tools, the toolset over MCP (mcp.handle in process), the run traced through llm.with_trace, the answers evaluated, two chunk sizes compared (the smaller cuts one answer in half: a real regression, measured). NO MODEL IS CALLED: the embedder (ten word stems, 1 or 0) and the chat model are stand-ins in examples/ai_cookbook/lib/stack.bas through llm.with_transport, the seam a live provider takes. Skips without webclient (llm) or G-SQL (the store).
./tests/run_chunk_cookbook.sh # Checks docs/chunk_cookbook.md on the shared cookbook harness (RUN/CODE/OUTPUT/COVER over examples/chunk_cookbook/*.bas); every recipe reads examples/chunk_cookbook/report.md. Pure gBASIC; never skips.
./tests/run_evals_cookbook.sh # Checks docs/evals_cookbook.md on the shared cookbook harness (RUN/CODE/OUTPUT/COVER over examples/evals_cookbook/*.bas). No model is called: recipe 3 records the judge's replies as llm.replay fixtures in a scratch directory and scores through them. Skips without webclient, which llm loads.
./tests/run_trace_cookbook.sh # Checks docs/trace_cookbook.md on the shared cookbook harness (RUN/CODE/OUTPUT/COVER over examples/trace_cookbook/*.bas); clock readings given as `at:` so the page's figures are the contract's, ids never printed. Never skips.
```

## Nothing for DOGFOOD.md

No language or runtime defect met. One note for recipe writers, measured: a
function is callable only once its declaration has run, at a file's top level
and inside a `program` block alike (`x = f(1)` above `function f` is
`undefined function: f` in both); the declarations that are hoisted are the
ones written OUTSIDE a program block, which eval_program pre-registers. So
declare a recipe's helpers above their first use.
