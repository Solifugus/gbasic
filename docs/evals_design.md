# The evals library: a run is data, a recorded run is a fixture

Status: **Shipped** (2026-12-31; `stdlib/evals.bas`, `tests/run_evals.sh`,
`docs/evals_cookbook.md`). [ai_engineering_gaps.md](ai_engineering_gaps.md)
§2.8 asked for a harness: a dataset of cases, a run of each through a
pipeline, scoring by exact match, by a function, or by a model as judge with
the judge's agreement with people measured by kappa, and two versions compared
with a paired test. This page records the decisions. Per-function reference:
[reference.md](reference.md#standard-library) under `evals`.

## 1. A run is data

`evals.run` answers a record holding every case with its output, or the
message of the raise that stopped it; `evals.score` adds a score and a reason
to each; `evals.compare` reads two such records. Nothing calls a model except a
judge, and a judge is an `llm` handle the program made — so a run is
reproducible exactly where the program's model calls are: through
`llm.replay`, a recorded run is a fixture, and a live model is never needed to
test one. `evals.judge_prompt` is exactly what the judge sends, so a program
can record a live model's replies once, named by `llm.fingerprint`, and replay
them from then on.

## 2. Two rules that shape every score

A case whose pipeline **raised** scores 0, with the raise as its reason,
whatever the scorer: a version that crashes more is worse, and a comparison
must see it. A judge whose answer is off its declared scale, or is not JSON,
leaves the case **unscored** — `unknown`, counted apart from the errors —
because the judge failed and not the pipeline. The summary keeps the scored,
the unscored and the errors apart so neither rule hides inside a mean.

## 3. The judge is checked, not trusted

`evals.agreement` is Cohen's kappa (`stats.cohens_kappa`) between the judge's
scores and labels a person gave the same cases, with every disagreement named
by case and the unlabelled and unscored cases listed. Scores are treated as
categories, which is what kappa measures, so a judge is given a scale (`[0, 1]`
by default; `[1, 2, 3, 4, 5]` for a Likert rubric) and a person labels on the
same one. A label for a case the run does not have is refused.

## 4. Two versions are compared paired, by id

The cases are the same and the pairing is the information, so `evals.compare`
pairs by case id in whatever order each run holds its cases — never by
position — and answers the exact two-sided sign test (how many cases got
better against how many got worse, binomial), stats' paired t-test and
Wilcoxon signed-rank test where they have something to work on (two or more
pairs, at least one differing), and the changed cases by name. A case
unscored in either run is dropped from the pairing and counted; a case in one
run only is refused.

## 5. What building it found

The first control for "paired by position" re-paired only the t-test's
vector, and the fixture stayed green because the means and the changed cases
were computed from the by-id maps by another route. It is planted in the map
every comparison reads now, where it turns thirteen checks red. The general
form of the lesson: a green control is a claim about what the check reads,
and the only way to know is to perturb that exact thing.

Where two versions give the same output, the judge's prompt is the same bytes,
so one recorded reply serves both; the recorder refuses a second, different
reply for one key.
