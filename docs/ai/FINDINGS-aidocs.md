# Three cookbooks (chunk, evals, trace): the registry rows to apply

Status: **hand-off, 2027-01-01.** Branch `ai/aidocs` from origin/master
2b2c691a adds three cookbook pages on the shared four-tier harness
(tests/cookbook_harness.sh): docs/chunk_cookbook.md (8 recipes,
examples/chunk_cookbook/, tests/run_chunk_cookbook.sh,
tools/sync_chunk_cookbook.sh), docs/evals_cookbook.md (5 recipes; recipe 3
records the judge's replies as llm.replay fixtures in a scratch directory and
scores through them, so no recipe calls a model; the suite skips without
webclient), docs/trace_cookbook.md (6 recipes; clock readings given as `at:`
so the figures are the contract's; ids never printed). 24, 15 and 18 harness
checks pass. The integrating session applies the rows below and deletes this
file or indexes it.

Until applied, `run_docs_gate` reports: the three pages not indexed in
docs/README.md, this file not indexed, the README cookbook section's count
(18 to 21) and missing links, and the suite count (296 to 299) in README.md
and examples/gbasic_site/site.bas.

## README.md

Lines 17 and 697: **296** suites becomes **299**. In the **Cookbooks** section
(line 737), "Eighteen of them" becomes "Twenty-one of them", and a new group
after *Data and presentation*:

```markdown
*The AI stack*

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

Line 280: `suites: "296"` becomes `"299"`.

## docs/README.md

Three rows in the documents table, beside the other cookbooks:

```markdown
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
