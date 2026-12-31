# `evals`: the registry rows the integrating session applies

Status: **hand-off, 2026-12-31.** The `evals` library (stdlib/evals.bas,
tests/run_evals.sh, tests/evals/) was built on branch `ai/evals` from
origin/master 33cdce40 under a brief that forbade touching the shared registry
files. The rows those files need are below, in each file's own form, so the
integrating session can apply them and then **delete this file** (as was done
for chunk's) or index it in docs/README.md.

Until they are applied, `run_docs_gate` reports the library by design (the
stdlib roster in docs/project_state.md and README.md; the library count 77 to
78 in README.md and LICENSING.md; the suite count 294 to 295 in README.md and
examples/gbasic_site/site.bas; the LICENSING list; this file not indexed) and
`run_library_tiers` reports the missing LIBNEEDS row: `evals` loads `llm`,
which loads `webclient`, so it needs libcurl, and the table is held to that
derivation in both directions. `run_stdlib_docs` is satisfied by the entries
below once this file exists.

## In one paragraph

`evals` is an evaluation harness for a pipeline that answers questions: a
dataset of cases (`evals.cases`, `evals.read_cases` for JSON Lines), a run of
each through the pipeline (`evals.run`, a raise caught per case and kept as
its `error`), a score for each answer (`evals.score`: `"exact"`, gBASIC's deep
equality against `expected`; a function of the case answering 0 to 1; or a
JUDGE, `evals.judge(m, rubric [, { scale }])`, an llm handle asked for JSON on
a declared scale), the judge checked against a person's labels by Cohen's
kappa (`evals.agreement`, stats.cohens_kappa, every disagreement named), and
two versions compared PAIRED BY ID on the same cases (`evals.compare`: the
exact two-sided sign test, stats' paired t-test and Wilcoxon, the changed
cases named), with `evals.describe` for a report line and `evals.judge_prompt`
for recording a judge's replies as `llm.replay` fixtures. A run is data; a
RECORDED run is a fixture and no live model is needed to test one. A raised
case scores 0 (a version that crashes more is worse); a judge's answer off the
scale leaves the case UNSCORED, not wrong. Closes docs/ai_engineering_gaps.md
§2.8.

## README.md

Line 11 and line 267: **seventy-seven** becomes **seventy-eight**. Lines 17
and 686: **294 test suites** / **all 294 suites** become **295**.

A bullet in the standard-library section, beside chunk's:

```markdown
- **evaluation** (`evals`) — a dataset of cases run through a pipeline, each
  answer scored by exact match, by a function or by a model as judge, the
  judge held to people by kappa, and two versions compared paired on the
  same cases (a sign test, a paired t-test, Wilcoxon). A run is data, and a
  recorded run is a fixture: the judge's answers replay through `llm.replay`,
  so no live model is needed to test one. `tests/run_evals.sh`.
```

## examples/gbasic_site/site.bas

Line 280: `suites: "294"` becomes `"295"`.

## LICENSING.md

Line 20: `all 77 standard libraries` becomes `all 78`. Line 36: `All 77` becomes
`All 78`, and `` `evals` `` joins the list after `` `estate` `` (alphabetical).
The library carries the standard header.

## docs/project_state.md

A bullet in the stdlib roster, beside chunk's (line 186):

```markdown
- **evaluation** — `evals`, a harness for a pipeline that answers questions:
  cases, a run (a raise per case caught and kept), scores by exact match, a
  function or a model as judge on a declared scale, the judge checked against
  people by kappa, two versions compared paired by case id (sign test, paired
  t, Wilcoxon). Replay makes a run reproducible. Closes
  docs/ai_engineering_gaps.md §2.8 (2026-12-31).
```

## docs/reference.md

A catalog entry in **Standard Library**, beside `chunk`'s (line 13569):

```markdown
- `evals` — an evaluation harness (`docs/ai_engineering_gaps.md` §2.8;
  `tests/run_evals.sh`). `evals.cases(list)` checks a dataset: every case a
  record with an `id` (text or number, unique) and an `input`, `expected`
  optional, every other field the program's own; `evals.read_cases(path)`
  reads one from JSON Lines. `evals.run(cases, pipeline [, { name }])` runs
  `pipeline(case)` on each and answers `{ name, cases: [ { id, input,
  expected, output, error, ... } ] }`: a raise is caught, that case's
  `output` nothing and `error` the message, and the run goes on.
  `evals.score(run, scorer)` adds `score` and `reason` to each case and a
  `summary` `{ scorer, n, scored, unscored, errors, mean, perfect }`; the
  scorer is `"exact"` (output `=` expected, gBASIC's deep equality: 1 or 0),
  a function of the case answering 0 to 1 or a boolean, or a judge. A case
  whose pipeline raised scores 0 with the raise as its reason, whatever the
  scorer. `evals.judge(m, rubric [, { scale }])` makes a judge from an `llm`
  handle: it asks for JSON `{ "score": S, "reason": "..." }` with S on
  `scale` (`[0, 1]` by default); a reply that is no JSON or off the scale
  leaves the case **unscored** (unknown), since the judge failed and not the
  pipeline; `usage` on the scored run is the judge's summed tokens.
  `evals.judge_prompt(judge, case)` is `{ system, user }`, exactly what the
  judge sends, so a program can record replies as `llm.replay` fixtures
  (`llm.fingerprint(m, { model: m.model, system, messages: [ { role:
  "user", content: user } ], tools: m.tools })` names the file).
  `evals.agreement(scored, labels)` is Cohen's kappa between the judge and
  `labels`, `[ { id, score } ]` a person gave on the same scale: `{ kappa,
  po, pe, n, disagreements: [ { id, judge, human } ], unlabelled, unscored
  }`; a label for a case the run lacks is refused. `evals.compare(a, b)`
  pairs two scored runs BY ID (any order) and answers `{ n, mean_a, mean_b,
  mean_diff, improved, regressed, unchanged, dropped, sign_test: { better,
  worse, p_value }, paired_t, wilcoxon, changed: [ { id, a, b } ] }`: the
  sign test is exact and two-sided, `paired_t` and `wilcoxon` stats' own
  records or unknown where fewer than two pairs or none differ, `dropped`
  the cases unscored in either run, and a case in one run only is refused.
  `evals.describe(x)` is one line for a scored run or a comparison. Needs
  libcurl (it loads `llm`).
```

And a row in the `<!--LIBNEEDS:loads-->` table, in alphabetical order:

```markdown
| `evals` | libcurl |
```

(`run_library_tiers` derives it: `evals` loads `llm`, which loads `webclient`.)

## docs/ai_engineering_gaps.md

§2.8's paragraph gains a status line, matching §2.7's:

```markdown
*Built 2026-12-31: `stdlib/evals.bas`, run_evals. Cases, a run with each
raise kept, scores by exact match, a function or a judge on a declared
scale, the judge against people by kappa (stats.cohens_kappa), two versions
paired by case id (sign test, paired t, Wilcoxon). The judge's answers are
`llm.replay` fixtures, so a recorded run is the test.*
```

And §4's item 7: `evaluation (2.8)` is built.

## docs/ai/COOKBOOK.md

Beside chunk's idiom (line 477):

```markdown
- **Evaluating a pipeline, and comparing two versions** — `load evals`;
  `r = evals.run(evals.read_cases("cases.jsonl"), my_pipeline)`, then
  `s = evals.score(r, "exact")` (or a function of the case, or
  `evals.judge(llm.replay(m, "fixtures"), rubric)`); `evals.describe(s)` is
  the report line. Check the judge against people:
  `evals.agreement(s, [ { id, score }, ... ]).kappa`. Compare versions on the
  same cases: `evals.compare(s_old, s_new)` pairs by id and answers the
  sign test, the paired t and the changed cases. A raised case scores 0; a
  judge's off-scale answer leaves the case unscored. Record the judge with
  `evals.judge_prompt` and `llm.fingerprint` so the test never calls a
  model. → `tests/evals/evals_test.bas`, `tests/evals/make_fixtures.bas`
```

## docs/README.md

Only if this file is kept:

```markdown
| [ai/FINDINGS-evals.md](ai/FINDINGS-evals.md) | Record | The registry rows the `evals` library needed, written by the session that could not edit the registry files. |
```

## CLAUDE.md (the suite list)

```text
./tests/run_evals.sh         # stdlib/evals.bas (docs/ai_engineering_gaps.md §2.8, 2026-12-31): an evaluation harness -- cases, a run of each through a pipeline with a raise caught and kept per case, scores by exact match (deep `=`), by a function (0 to 1) or by a model as judge on a declared scale (off the scale or no JSON: UNSCORED, not wrong; a raised case: 0), the judge against people by Cohen's kappa with every disagreement named, two versions compared PAIRED BY ID (the exact two-sided sign test, stats' paired t and Wilcoxon, the changed cases). NO MODEL IS CALLED: the judge's replies are llm.replay fixtures tests/evals/make_fixtures.bas records from the scorer's own prompt (evals.judge_prompt), held to the committed set byte for byte (tier recorded), and a raised case has no fixture, so the judge tier passing is the proof it is never sent. Tiers: fixture (87 checks, every figure by hand -- kappa 8/13, sign test 2 of 3 as p 1 and 4 of 0 as p 1/8 -- the second run over the cases in REVERSE order so pairing by position would pair add with boom), recorded, controls (five defects planted in a copy: pairing by position -- the first plant re-paired only the t-test's vector and stayed green, so it is planted in the by-id map every comparison reads -- a raised case unknown, an off-scale score accepted, the disagreement list silent, a one-sided sign test), check, valgrind. No timing tier: nothing waits. Skips without webclient (llm loads it).
```

## Nothing for DOGFOOD.md or tests/run_limitations.sh

No language or runtime defect was met. Two notes for whoever writes the next
library: `mean` is a builtin and not `stats.mean` (`--check` says so before
anything runs); and a test library under tests/ loads the stdlib by bare name
(`load llm`), since `load llm from "llm.bas"` resolves beside the LOADING
file, which is how the stdlib's own libraries reach each other.
