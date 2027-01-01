# The gBASIC evals cookbook

Five recipes for `stdlib/evals.bas` — an evaluation harness for a pipeline
that answers questions: a dataset of cases, a run of each, a score for each
answer, a judge checked against people, and two versions compared on the same
cases. Every code block below is a real program in `examples/evals_cookbook/`,
and every output block is its committed golden; `tests/run_evals_cookbook.sh`
fails while this page disagrees with either. The page cannot lie.

**A run is data, and a recorded run is a fixture.** Nothing here calls a model
except a judge, and a judge is an `llm` handle the program made — so through
`llm.replay` the judge's answers are files, and recipe 3 records them before it
replays them. No recipe on this page reaches the network.

Two rules shape every score. A case whose pipeline **raised** scores 0, with
the raise as its reason: a version that crashes more is worse, and a comparison
must see it. A judge whose answer is off its scale, or not JSON, leaves the
case **unscored**: the judge failed, not the pipeline. Per-function reference:
[reference.md](reference.md#standard-library) under `evals`.

Run any recipe yourself:

```
./gbasic examples/evals_cookbook/01_cases_and_a_run.bas
```

## 1. Cases, and a run

A case is a record with an `id` (text or a number, unique) and an `input`;
`expected` is optional and every other field is yours, passed through to the
pipeline and the scorer. `evals.read_cases` reads JSON Lines. `evals.run`
calls your pipeline once per case and keeps what came back — and when the
pipeline raises, the run keeps the message as that case's `error` and goes
on.

<!--CODE:01_cases_and_a_run-->

```basic
' Recipe 1 -- A dataset of cases, and a run of each through a pipeline.
'
' A case is a record with an id and an input; expected is optional, and any
' other field is yours. evals.read_cases reads JSON Lines; evals.run calls
' your pipeline once per case and keeps what came back -- and when the
' pipeline RAISES, the run keeps the message as that case's `error` and goes
' on, so one bad case never costs you the other four.
program main(args)
    load evals from "../../stdlib/evals.bas"

    function answer(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "cap" then
            return "paris"
        end if
        if c.id = "year" then
            return "1968"
        end if
        if c.id = "div" then
            return "3.5"
        end if
        error "cannot answer " + string(c.input)
    end function

    cases = evals.read_cases("examples/evals_cookbook/cases.jsonl")
    print count(cases) + " cases, the first " + encode(cases[0])
    r = evals.run(cases, answer, { name: "v1" })
    for each c in r.cases
        print c.id + ": output " + encode(c.output) + ", error " + encode(c.error)
    end for
end program
```

<!--OUT:01_cases_and_a_run-->

```
5 cases, the first {"id":"add","input":"2 + 2","expected":"4"}
add: output "4", error ""
cap: output "paris", error ""
year: output "1968", error ""
div: output "3.5", error ""
crash: output nothing, error "cannot answer crash"
```

## 2. Exact, or by a function

`"exact"` is gBASIC's `=` between output and expected — deep, so a record or a
list compares as a value. A function of the case answers 0 to 1, or a boolean,
and can be as lenient as the task needs; here caseless equality is full marks
and a number within one of the answer is half. `evals.describe` is the report
line, and the summary counts the scored, the unscored and the errors apart.

<!--CODE:02_exact_and_by_function-->

```basic
' Recipe 2 -- Scoring: exact, or by a function of the case.
'
' "exact" is gBASIC's own `=` between output and expected, deep, so a record
' or a list compares as a value. A function of the case answers 0 to 1 (or a
' boolean) and can be as lenient as your task needs. Either way a case whose
' pipeline raised scores 0 with the raise as its reason: a version that
' crashes more is worse, and the summary must see it. evals.describe is the
' one-line report.
program main(args)
    load evals from "../../stdlib/evals.bas"

    function answer(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "cap" then
            return "paris"
        end if
        if c.id = "year" then
            return "1968"
        end if
        if c.id = "div" then
            return "3.5"
        end if
        error "cannot answer " + string(c.input)
    end function

    ' caseless equality is full marks; two numbers within one of each other
    ' half marks; anything else none
    function lenient(c)
        if lower(string(c.output)) = lower(string(c.expected)) then
            return true
        end if
        on error goto next
        a = number(string(c.output))
        b = number(string(c.expected))
        if error then
            return 0
        end if
        if abs(a - b) <= 1 then
            return 0.5
        end if
        return 0
    end function

    r = evals.run(evals.read_cases("examples/evals_cookbook/cases.jsonl"), answer, { name: "v1" })
    e = evals.score(r, "exact")
    print evals.describe(e)
    for each c in e.cases
        print "  " + c.id + " " + c.score + ": " + c.reason
    end for
    f = evals.score(r, lenient)
    print evals.describe(f)
    for each c in f.cases
        print "  " + c.id + " " + c.score
    end for
end program
```

<!--OUT:02_exact_and_by_function-->

```
v1: mean 0.4 over 5 scored of 5, 2 perfect, 1 error, 0 unscored
  add 1: the output is the expected value
  cap 0: the output differs from the expected value
  year 0: the output differs from the expected value
  div 1: the output is the expected value
  crash 0: the pipeline raised: cannot answer crash
v1: mean 0.7 over 5 scored of 5, 3 perfect, 1 error, 0 unscored
  add 1
  cap 1
  year 0.5
  div 1
  crash 0
```

## 3. A model as judge, recorded once

`evals.judge(m, rubric)` asks the model `m` to grade each output against the
rubric and answer JSON `{ "score": S, "reason": "..." }` with S on a declared
scale (`[0, 1]` by default; `{ scale: [1, 2, 3, 4, 5] }` for a Likert rubric).
`evals.judge_prompt` is exactly what it sends, so a program can record a live
model's replies as `llm.replay` fixtures named by `llm.fingerprint` — done by
hand below, where a real program would do it once against the model — and
from then on the judge replays. The case the pipeline raised on is never put to
the judge, and the reply of `3` on a scale of 0 or 1 leaves `div` unscored.
`usage` is the judge's summed tokens, priced with `llm.cost` if you want the
bill.

<!--CODE:03_a_recorded_judge-->

```basic
' Recipe 3 -- A model as judge, recorded once and replayed forever.
'
' evals.judge asks an llm handle to grade each output against a rubric and
' answer JSON { "score": S, "reason": "..." } on a declared scale. Through
' llm.replay the judge's answers are files named by llm.fingerprint, so a
' test never calls a model. This recipe RECORDS the answers first -- what a
' program does once against a live model, here written by hand -- using
' evals.judge_prompt, the exact prompt the scorer sends; then it scores
' through replay. A reply off the scale, or no JSON, leaves the case
' UNSCORED: the judge failed, not the pipeline.
program main(args)
    load evals from "../../stdlib/evals.bas"
    load llm from "../../stdlib/llm.bas"

    function answer(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "cap" then
            return "paris"
        end if
        if c.id = "year" then
            return "1968"
        end if
        if c.id = "div" then
            return "3.5"
        end if
        error "cannot answer " + string(c.input)
    end function

    dir = temp_dir()
    m = llm.anthropic("judge-model", "no-key-needed-for-replay")
    rubric = "The output answers the input as the expected value does. Capitalisation does not matter."
    j = evals.judge(m, rubric)
    r = evals.run(evals.read_cases("examples/evals_cookbook/cases.jsonl"), answer)

    ' --- record: what the judge said, by case (a live model said it once)
    said = { add: "{\"score\": 1, \"reason\": \"four\"}",
             cap: "{\"score\": 1, \"reason\": \"Paris, case aside\"}",
             year: "{\"score\": 0, \"reason\": \"1968 is the wrong year\"}",
             div: "{\"score\": 3, \"reason\": \"off the scale\"}" }
    for each c in r.cases
        if c.error != "" then
            continue
        end if
        p = evals.judge_prompt(j, c)
        req = { model: m.model, system: p.system, messages: [ { role: "user", content: p.user } ], tools: m.tools }
        fixture = { request: llm.canonical_request(m, req), status: 200,
                    body: { model: m.model, stop_reason: "end_turn",
                            usage: { input_tokens: 40, output_tokens: 12 },
                            content: [ { type: "text", text: said[c.id] } ] } }
        write({file}join_path(dir, llm.fingerprint(m, req) + "-0.json"), encode(fixture))
    end for
    print count(files(dir)) + " replies recorded"

    ' --- replay: the same judge, answered from the files
    g = evals.score(r, evals.judge(llm.replay(m, dir), rubric))
    print evals.describe(g)
    for each c in g.cases
        print "  " + c.id + " " + string(c.score) + ": " + c.reason
    end for
    print "judge usage: " + encode(g.usage)
    delete_tree({dir}dir)
end program
```

<!--OUT:03_a_recorded_judge-->

```
4 replies recorded
run: mean 0.5 over 4 scored of 5, 2 perfect, 1 error, 1 unscored
  add 1: four
  cap 1: Paris, case aside
  year 0: 1968 is the wrong year
  div unknown: the judge scored 3, not one of 0, 1
  crash 0: the pipeline raised: cannot answer crash
judge usage: {"input":160,"output":48,"cache_read":0,"cache_write":0}
```

## 4. The judge against people

A judge is checked, not trusted. `evals.agreement` is Cohen's kappa
(`stats.cohens_kappa`) between the run's scores and `[ { id, score } ]` labels
a person gave the same cases on the same scale, with every disagreement named
and the cases with no label listed. Here the judge is a caseless-equality
function standing in for a model, and the person is strict on case: four cases
compared, observed agreement 3/4, expected by chance 1/2, kappa 0.5.

<!--CODE:04_the_judge_against_people-->

```basic
' Recipe 4 -- Is the judge any good? Kappa against a person's labels.
'
' A judge is checked, not trusted: evals.agreement is Cohen's kappa
' (stats.cohens_kappa) between the judge's scores and labels a person gave
' the same cases on the same scale, with every disagreement named by case.
' Scores are categories here, which is what kappa measures; a Likert rubric
' would use scale: [1, 2, 3, 4, 5] on the judge and the same on the labels.
program main(args)
    load evals from "../../stdlib/evals.bas"

    ' the judge here is a function (caseless equality), standing in for a
    ' model so the recipe needs none; the check is the same for either
    function lenient(c)
        if lower(string(c.output)) = lower(string(c.expected)) then
            return 1
        end if
        return 0
    end function

    ' a run as the pipeline left it (the judge scores it below)
    g = evals.score({ name: "judged", cases: [
            { id: "add", input: "2 + 2", expected: "4", output: "4", error: "" },
            { id: "cap", input: "capital", expected: "Paris", output: "paris", error: "" },
            { id: "year", input: "year", expected: "1969", output: "1968", error: "" },
            { id: "div", input: "7 / 2", expected: "3.5", output: "3.5", error: "" },
            { id: "crash", input: "crash", expected: "never", output: "ok", error: "" } ] },
        lenient)
    ' the person: strict on case, and nothing for `div`
    labels = [ { id: "add", score: 1 }, { id: "cap", score: 0 }, { id: "year", score: 0 }, { id: "crash", score: 0 } ]
    a = evals.agreement(g, labels)
    print "kappa " + round(a.kappa, 3) + " (observed agreement " + a.po + ", expected by chance " + a.pe + ") over " + a.n + " cases"
    print "disagreements: " + encode(a.disagreements)
    print "unlabelled: " + encode(a.unlabelled)
end program
```

<!--OUT:04_the_judge_against_people-->

```
kappa 0.5 (observed agreement 0.75, expected by chance 0.5) over 4 cases
disagreements: [{"id":"cap","judge":1,"human":0}]
unlabelled: ["div"]
```

## 5. Two versions, paired

`evals.compare` pairs two scored runs **by case id**, in whatever order each
holds its cases, and answers the exact two-sided sign test (cases that got
better against cases that got worse), stats' paired t-test and Wilcoxon where
they have something to work on, and the changed cases by name. Here version 2
fixes the capital and the year and breaks the division: two better, one worse,
a sign test that cannot tell that from chance, and a t-test that agrees.

<!--CODE:05_two_versions-->

```basic
' Recipe 5 -- Two versions compared on the same cases, paired by id.
'
' evals.compare pairs two scored runs BY CASE ID, in whatever order each
' holds its cases, and answers the exact sign test (how many cases got
' better against how many got worse), stats' paired t-test and Wilcoxon, and
' the changed cases by name. A case unscored in either run is dropped from
' the pairing and counted; a case present in one run only is refused, since
' two versions are compared on one dataset.
program main(args)
    load evals from "../../stdlib/evals.bas"

    function v1(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "cap" then
            return "paris"
        end if
        if c.id = "year" then
            return "1968"
        end if
        if c.id = "div" then
            return "3.5"
        end if
        error "cannot answer " + string(c.input)
    end function

    function v2(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "cap" then
            return "Paris"
        end if
        if c.id = "year" then
            return "1969"
        end if
        if c.id = "div" then
            return "3"
        end if
        return "ok"
    end function

    cases = evals.read_cases("examples/evals_cookbook/cases.jsonl")
    a = evals.score(evals.run(cases, v1, { name: "v1" }), "exact")
    b = evals.score(evals.run(cases, v2, { name: "v2" }), "exact")
    print evals.describe(a)
    print evals.describe(b)
    d = evals.compare(a, b)
    print evals.describe(d)
    print "changed: " + encode(d.changed)
    print "sign test: " + encode(d.sign_test)
    print "paired t: n " + d.paired_t.n + ", mean difference " + round(d.paired_t.mean_diff, 3) + ", p " + round(d.paired_t.p_value, 3)
end program
```

<!--OUT:05_two_versions-->

```
v1: mean 0.4 over 5 scored of 5, 2 perfect, 1 error, 0 unscored
v2: mean 0.6 over 5 scored of 5, 3 perfect, 0 errors, 0 unscored
b - a: +0.2 mean over 5 pairs; 2 improved, 1 regressed, 2 unchanged; sign test p 1, paired t p 0.621
changed: [{"id":"cap","a":0,"b":1},{"id":"year","a":0,"b":1},{"id":"div","a":1,"b":0}]
sign test: {"better":2,"worse":1,"p_value":1}
paired t: n 5, mean difference 0.2, p 0.621
```

