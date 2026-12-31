' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' `evals` -- an evaluation harness for a pipeline that answers questions:
' a dataset of cases, a run of each through the pipeline, a score for each
' answer, and two versions compared on the same cases
' (docs/ai_engineering_gaps.md §2.8).
'
' A RUN IS DATA. `evals.run` answers a record holding every case with its
' output (or the message of the raise that stopped it), `evals.score` adds a
' score and a reason to each, and `evals.compare` reads two such records.
' Nothing here calls a model except a JUDGE (`evals.judge`), and a judge is
' an `llm` handle the program made -- so a run is reproducible exactly where
' the program's model calls are: through `llm.replay`, a RECORDED run is a
' fixture, and a live model is never needed to test one
' (tests/evals/make_fixtures.bas records the judge's answers).
'
' THREE WAYS TO SCORE, one shape of answer. `"exact"` is gBASIC's own `=`
' between the output and the case's `expected` (deep, so a record or a list
' compares as a value); a FUNCTION of the case answers a number from 0 to 1
' (a boolean is 1 or 0); a JUDGE asks a model to grade the output against a
' rubric and answer JSON on a declared scale. A score is `unknown` when the
' judge's answer is not a score on that scale, and the case counts as
' UNSCORED, not as wrong: the judge failed, not the pipeline. A case whose
' pipeline RAISED scores 0 with the raise as its reason: a version that
' crashes more is worse, and a comparison must see it.
'
' THE JUDGE IS CHECKED AGAINST PEOPLE, not trusted: `evals.agreement` is
' Cohen's kappa (stats.cohens_kappa) between the judge's scores and labels a
' person gave the same cases, with every disagreement named by case. The
' scores are treated as CATEGORIES, which is what kappa measures, so a judge
' is given a scale (0 or 1 by default; `scale: [1, 2, 3, 4, 5]` for a Likert
' rubric) and a person labels on the same one.
'
' TWO VERSIONS ARE COMPARED PAIRED, case by case, because the cases are the
' same and the pairing is the information: the exact sign test (how many
' cases got better against how many got worse, binomial, two-sided), the
' paired t-test and the Wilcoxon signed-rank test (stats), each `unknown`
' where its arithmetic has nothing to say (no case changed, or fewer than
' two), and the changed cases named. The pairing is BY ID, never by position:
' two runs may hold the cases in any order.
'
' WHAT IS NOT HERE: writing a run to disk (`encode(run)` does it when every
' output encodes; `notation.to_text` when a typed value is in one), parallel
' runs, and any timing of the pipeline (the clock here has second resolution;
' `--profile` is the tool for that).
library evals
    load llm from "llm.bas"
    load stats from "stats.bas"

    ' ------------------------------------------------------------- the cases

    function _check_case(c, i)
        if type(c) != "record" then
            error "evals: case " + string(i) + " is " + type(c) + ", not a record"
        end if
        if not has(c, "id") then
            error "evals: case " + string(i) + " has no id"
        end if
        if type(c.id) != "string" and type(c.id) != "number" then
            error "evals: case " + string(i) + "'s id is " + type(c.id) + "; an id is text or a number"
        end if
        if not has(c, "input") then
            error "evals: case " + string(i) + " (" + string(c.id) + ") has no input"
        end if
        return nothing
    end function

    ' `evals.cases(list)` -> the list, checked: every case is a record with an
    ' `id` (text or a number, unique across the list) and an `input`; an
    ' `expected` is optional (exact scoring needs it) and any other field is
    ' the program's own, passed to the pipeline and the scorer untouched.
    function cases(list)
        if type(list) != "array" then
            error "evals.cases: expected an array of cases, got " + type(list)
        end if
        seen = {}
        out = []
        for each c, i in list
            _check_case(c, i)
            k = string(c.id)
            if has(seen, k) then
                error "evals.cases: two cases have the id " + k
            end if
            seen[k] = true
            append(out, c)
        end for
        return out
    end function

    ' `evals.read_cases(path)` -> the cases in a JSON Lines file, one record a
    ' line (a blank line skipped), checked as `evals.cases` checks them; a
    ' line that is not a JSON record is refused naming its line.
    function read_cases(path)
        out = []
        for each line, i in read_lines({file}string(path))
            if trim(line) = "" then
                continue
            end if
            d = try_decode(line)
            if not d.ok then
                error "evals.read_cases: line " + string(i + 1) + " is not JSON: " + d.message
            end if
            if type(d.value) != "record" then
                error "evals.read_cases: line " + string(i + 1) + " is not a record"
            end if
            append(out, d.value)
        end for
        return cases(out)
    end function

    ' ---------------------------------------------------------------- the run

    ' The pipeline on one case, with a raise caught in this frame and
    ' answered as a value. `on error goto next` is frame-scoped, so the
    ' pipeline's own frames are not covered: a raise anywhere below comes
    ' here, and `error` claims it so nothing is left pending.
    function _attempt(pipeline, c)
        on error goto next
        out = pipeline(c)
        if error then
            return { ok: false, output: nothing, message: error.message }
        end if
        return { ok: true, output: out, message: "" }
    end function

    ' `evals.run(cases, pipeline [, options])` -> `{ name, cases: [ { id,
    ' input, expected, output, error, ...the case's own fields } ] }`: every
    ' case through `pipeline(case)`, in order. A raise in the pipeline is
    ' caught: that case's `output` is nothing and `error` the message, and
    ' the run goes on. `expected` is nothing where the case has none;
    ' `error` is "" where nothing was raised. Options: `name` (text, "" by
    ' default), kept on the run for reports.
    function run(list, pipeline, options = nothing)
        cs = cases(list)
        if type(pipeline) != "function" then
            error "evals.run: the pipeline is a function of a case, got " + type(pipeline)
        end if
        name = ""
        if not is_nothing(options) then
            if type(options) != "record" then
                error "evals.run: options must be a record, got " + type(options)
            end if
            for each k in keys(options)
                if k != "name" then
                    error "evals.run: unknown option '" + k + "'; the option is name"
                end if
            end for
            if has(options, "name") then
                name = string(options.name)
            end if
        end if
        out = []
        for each c in cs
            a = _attempt(pipeline, c)
            r = c
            if not has(r, "expected") then
                r.expected = nothing
            end if
            r.output = a.output
            r.error = a.message
            append(out, r)
        end for
        return { name: name, cases: out }
    end function

    function _check_run(r, verb)
        if type(r) != "record" or not has(r, "cases") or type(r.cases) != "array" then
            error "evals." + verb + ": expected a run (what evals.run answers), got " + type(r)
        end if
        return nothing
    end function

    ' -------------------------------------------------------------- the judge

    ' `evals.judge(m, rubric [, options])` -> a scorer that asks the model `m`
    ' (an llm handle) to grade each output against `rubric` (text) and answer
    ' JSON `{ "score": S, "reason": "..." }` with S on `scale`, an array of
    ' the scores allowed, `[0, 1]` by default. Through `llm.replay` the
    ' judge's answers are recorded fixtures (`evals.judge_prompt` is what it
    ' sends, so a program can record them); a score the judge gives that is
    ' not on the scale, or no JSON at all, leaves the case unscored.
    function judge(m, rubric, options = nothing)
        if type(m) != "record" or not has(m, "model") or not has(m, "format") then
            error "evals.judge: the judge is an llm handle (llm.anthropic, llm.openai, llm.local), got " + type(m)
        end if
        if type(rubric) != "string" or trim(rubric) = "" then
            error "evals.judge: the rubric is the text the judge grades by"
        end if
        scale = [0, 1]
        if not is_nothing(options) then
            if type(options) != "record" then
                error "evals.judge: options must be a record, got " + type(options)
            end if
            for each k in keys(options)
                if k != "scale" then
                    error "evals.judge: unknown option '" + k + "'; the option is scale"
                end if
            end for
            if has(options, "scale") then
                scale = options.scale
                if type(scale) != "array" or count(scale) < 2 then
                    error "evals.judge: scale is an array of at least two scores, such as [0, 1]"
                end if
                for each s in scale
                    if type(s) != "number" then
                        error "evals.judge: every score on the scale is a number, got " + type(s)
                    end if
                end for
            end if
        end if
        return { kind: "judge", model: m, rubric: rubric, scale: scale }
    end function

    function _scale_text(scale)
        parts = []
        for each s in scale
            append(parts, string(s))
        end for
        return join(parts, ", ")
    end function

    ' `evals.judge_prompt(judge, case)` -> `{ system, user }`, exactly what the
    ' judge sends for a scored case (`input`, `expected` and `output` rendered
    ' as `string` renders them), so a program can record the answers as
    ' `llm.replay` fixtures: the request is `{ model: m.model, system,
    ' messages: [ { role: "user", content: user } ], tools: m.tools }`, and
    ' `llm.fingerprint(m, request)` names the file.
    function judge_prompt(j, c)
        if type(j) != "record" or not has(j, "kind") or j.kind != "judge" then
            error "evals.judge_prompt: expected a judge (evals.judge), got " + type(j)
        end if
        sys = ("You grade the output of a program against a rubric. Answer with JSON only, "
               + "{\"score\": S, \"reason\": \"why\"}, where S is one of: " + _scale_text(j.scale)
               + ". Rubric: " + j.rubric)
        expected = nothing
        if has(c, "expected") then
            expected = c.expected
        end if
        user = ("Input:" + chr(10) + string(c.input) + chr(10) + chr(10)
                + "Expected:" + chr(10) + string(expected) + chr(10) + chr(10)
                + "Output:" + chr(10) + string(c.output))
        return { system: sys, user: user }
    end function

    ' The judge's text read as a verdict: fences stripped, JSON decoded, the
    ' score one of the scale's. Answers { ok, score, reason }.
    function _verdict(j, text)
        t = trim(string(text))
        f = match(t, "^```[a-zA-Z]*\\s*")
        if not is_unknown(f) then
            t = mid(t, f.length)
            g = match(t, "\\s*```$")
            if not is_unknown(g) then
                t = mid(t, 0, g.start)
            end if
        end if
        d = try_decode(t)
        if not d.ok or type(d.value) != "record" or not has(d.value, "score") then
            return { ok: false, score: unknown, reason: "the judge answered: " + string(text) }
        end if
        s = d.value.score
        if type(s) != "number" or not contains(j.scale, s) then
            return { ok: false, score: unknown,
                     reason: "the judge scored " + string(s) + ", not one of " + _scale_text(j.scale) }
        end if
        reason = ""
        if has(d.value, "reason") then
            reason = string(d.value.reason)
        end if
        return { ok: true, score: s, reason: reason }
    end function

    ' ------------------------------------------------------------- the scores

    function _score_value(v, c)
        if type(v) = "boolean" then
            if v then
                return 1
            end if
            return 0
        end if
        if type(v) != "number" or v < 0 or v > 1 then
            error ("evals.score: the scorer answered " + string(v) + " for case " + string(c.id)
                   + "; a score is a number from 0 to 1, or a boolean")
        end if
        return v
    end function

    ' `evals.score(run, scorer)` -> the run with `score` (a number, or unknown
    ' where the judge gave none) and `reason` (text) on every case, and a
    ' `summary` `{ scorer, n, scored, unscored, errors, mean, perfect }`:
    ' `mean` over the scored cases (unknown with none), `perfect` how many
    ' scored 1. The scorer is `"exact"` (output = expected, gBASIC's deep
    ' equality: 1 or 0), a function of the case (answering 0 to 1, or a
    ' boolean), or a judge (`evals.judge`). A case whose pipeline raised
    ' scores 0 with the raise as its reason, whatever the scorer; with a
    ' judge, `usage` is the judge's summed token usage (llm.add_usage).
    function score(r, scorer)
        _check_run(r, "score")
        kind = ""
        if type(scorer) = "string" then
            if scorer != "exact" then
                error "evals.score: the scorers are \"exact\", a function of the case, or evals.judge(...); not \"" + scorer + "\""
            end if
            kind = "exact"
        else if type(scorer) = "function" then
            kind = "function"
        else if type(scorer) = "record" and has(scorer, "kind") and scorer.kind = "judge" then
            kind = "judge"
        else
            error "evals.score: the scorers are \"exact\", a function of the case, or evals.judge(...); got " + type(scorer)
        end if
        out = []
        scored = 0
        unscored = 0
        errors = 0
        total = 0
        perfect = 0
        usage = { input: 0, output: 0, cache_read: 0, cache_write: 0 }
        for each c in r.cases
            s = c
            if has(c, "error") and c.error != "" then
                s.score = 0
                s.reason = "the pipeline raised: " + c.error
                errors = errors + 1
            else if kind = "exact" then
                if is_nothing(c.expected) then
                    error "evals.score: case " + string(c.id) + " has no expected value for exact scoring"
                end if
                if c.output = c.expected then
                    s.score = 1
                    s.reason = "the output is the expected value"
                else
                    s.score = 0
                    s.reason = "the output differs from the expected value"
                end if
            else if kind = "function" then
                s.score = _score_value(scorer(c), c)
                s.reason = "scored by " + string(scorer)
            else
                p = judge_prompt(scorer, c)
                reply = llm.chat(scorer.model, p.system, [ { role: "user", content: p.user } ])
                if has(reply, "usage") and type(reply.usage) = "record" then
                    usage = llm.add_usage(usage, reply.usage)
                end if
                v = _verdict(scorer, reply.text)
                s.score = v.score
                s.reason = v.reason
            end if
            if is_unknown(s.score) then
                unscored = unscored + 1
            else
                scored = scored + 1
                total = total + s.score
                if s.score = 1 then
                    perfect = perfect + 1
                end if
            end if
            append(out, s)
        end for
        mean = unknown
        if scored > 0 then
            mean = total / scored
        end if
        result = { name: r.name, cases: out,
                   summary: { scorer: kind, n: count(out), scored: scored, unscored: unscored,
                              errors: errors, mean: mean, perfect: perfect } }
        if kind = "judge" then
            result.usage = usage
        end if
        return result
    end function

    function _check_scored(r, verb)
        _check_run(r, verb)
        if not has(r, "summary") then
            error "evals." + verb + ": expected a scored run (what evals.score answers)"
        end if
        return nothing
    end function

    ' The scores of a scored run by case id (as text), unknown scores left out.
    function _by_id(r)
        out = {}
        for each c in r.cases
            if not is_unknown(c.score) then
                out[string(c.id)] = c.score
            end if
        end for
        return out
    end function

    ' ---------------------------------------------------------- the judge, judged

    ' `evals.agreement(scored, labels)` -> `{ kappa, po, pe, n, disagreements:
    ' [ { id, judge, human } ], unlabelled: [id], unscored: [id] }`: Cohen's
    ' kappa (stats.cohens_kappa) between the run's scores and `labels`, an
    ' array of `{ id, score }` a person gave the same cases on the same scale.
    ' Only cases both scored are compared; `unlabelled` names the run's cases
    ' with no label and `unscored` the labelled ones the judge left unscored.
    ' A label for an id the run does not have is refused. `kappa` is unknown
    ' with fewer than two cases compared, or when the raters agree on one
    ' category throughout (stats answers unknown: pe is 1).
    function agreement(r, labels)
        _check_scored(r, "agreement")
        if type(labels) != "array" then
            error "evals.agreement: labels is an array of { id, score }, got " + type(labels)
        end if
        scores = _by_id(r)
        ids = {}
        for each c in r.cases
            ids[string(c.id)] = true
        end for
        human = {}
        for each l, i in labels
            if type(l) != "record" or not has(l, "id") or not has(l, "score") then
                error "evals.agreement: label " + string(i) + " is not { id, score }"
            end if
            k = string(l.id)
            if not has(ids, k) then
                error "evals.agreement: label " + string(i) + " names case " + k + ", which the run does not have"
            end if
            if type(l.score) != "number" then
                error "evals.agreement: the label for case " + k + " is " + type(l.score) + ", not a number"
            end if
            if has(human, k) then
                error "evals.agreement: case " + k + " is labelled twice"
            end if
            human[k] = l.score
        end for
        js = []
        hs = []
        dis = []
        unlabelled = []
        unscored = []
        for each c in r.cases
            k = string(c.id)
            if not has(human, k) then
                append(unlabelled, c.id)
                continue
            end if
            if not has(scores, k) then
                append(unscored, c.id)
                continue
            end if
            append(js, scores[k])
            append(hs, human[k])
            if scores[k] != human[k] then
                append(dis, { id: c.id, judge: scores[k], human: human[k] })
            end if
        end for
        kappa = unknown
        po = unknown
        pe = unknown
        if count(js) >= 2 then
            kr = stats.cohens_kappa(js, hs)
            if not is_unknown(kr) then
                kappa = kr.kappa
                po = kr.po
                pe = kr.pe
            end if
        end if
        return { kappa: kappa, po: po, pe: pe, n: count(js), disagreements: dis,
                 unlabelled: unlabelled, unscored: unscored }
    end function

    ' -------------------------------------------------------- two versions

    ' The exact two-sided sign test: of the cases that changed, `better` went
    ' up and `worse` went down; under no difference each is a coin, so the
    ' p-value is twice the binomial tail at the smaller count, capped at 1.
    function _sign_test(better, worse)
        n = better + worse
        if n = 0 then
            return { better: better, worse: worse, p_value: unknown }
        end if
        k = better
        if worse < better then
            k = worse
        end if
        p = 2 * stats.binom_cdf(k, n, 0.5)
        if p > 1 then
            p = 1
        end if
        return { better: better, worse: worse, p_value: p }
    end function

    ' `evals.compare(a, b)` -> how scored run `b` differs from scored run `a`
    ' on the same cases, paired BY ID: `{ n, mean_a, mean_b, mean_diff (b
    ' less a), improved, regressed, unchanged, dropped, sign_test: { better,
    ' worse, p_value }, paired_t, wilcoxon, changed: [ { id, a, b } ] }`.
    ' `dropped` counts the cases unscored in either run, which the pairing
    ' leaves out; a case in one run and not the other is refused, since two
    ' versions are compared on one dataset. `paired_t` and `wilcoxon` are
    ' stats' records, or unknown where the test has nothing to work on (fewer
    ' than two pairs, or no pair differs); the sign test's p_value is unknown
    ' when no case changed.
    function compare(a, b)
        _check_scored(a, "compare")
        _check_scored(b, "compare")
        ida = {}
        for each c in a.cases
            ida[string(c.id)] = true
        end for
        idb = {}
        for each c in b.cases
            idb[string(c.id)] = true
        end for
        for each k in keys(ida)
            if not has(idb, k) then
                error "evals.compare: case " + k + " is in the first run and not the second; compare two runs over one dataset"
            end if
        end for
        for each k in keys(idb)
            if not has(ida, k) then
                error "evals.compare: case " + k + " is in the second run and not the first; compare two runs over one dataset"
            end if
        end for
        sa = _by_id(a)
        sb = _by_id(b)
        xs = []
        ys = []
        changed = []
        improved = 0
        regressed = 0
        unchanged = 0
        dropped = 0
        for each c in a.cases
            k = string(c.id)
            if not has(sa, k) or not has(sb, k) then
                dropped = dropped + 1
                continue
            end if
            append(xs, sa[k])
            append(ys, sb[k])
            if sb[k] > sa[k] then
                improved = improved + 1
                append(changed, { id: c.id, a: sa[k], b: sb[k] })
            else if sb[k] < sa[k] then
                regressed = regressed + 1
                append(changed, { id: c.id, a: sa[k], b: sb[k] })
            else
                unchanged = unchanged + 1
            end if
        end for
        n = count(xs)
        mean_a = unknown
        mean_b = unknown
        if n > 0 then
            mean_a = mean(xs)
            mean_b = mean(ys)
        end if
        mean_diff = unknown
        if n > 0 then
            mean_diff = mean_b - mean_a
        end if
        pt = unknown
        wx = unknown
        if n >= 2 and improved + regressed > 0 then
            pt = stats.t_test_paired(ys, xs)
            wx = stats.wilcoxon(ys, xs)
        end if
        return { n: n, mean_a: mean_a, mean_b: mean_b, mean_diff: mean_diff,
                 improved: improved, regressed: regressed, unchanged: unchanged, dropped: dropped,
                 sign_test: _sign_test(improved, regressed), paired_t: pt, wilcoxon: wx,
                 changed: changed }
    end function

    ' --------------------------------------------------------------- reports

    function _num(v, places)
        if is_unknown(v) then
            return "unknown"
        end if
        return string(round(v, places))
    end function

    ' `evals.describe(x)` -> one line for a scored run (`NAME: mean 0.75 over
    ' 4 scored of 4, 3 perfect, 1 error, 0 unscored`) or for a comparison
    ' (`b - a: +0.25 mean over 4 pairs; 2 improved, 1 regressed, 1 unchanged;
    ' sign test p 1, paired t p 0.5`), for a report or a log.
    function describe(x)
        if type(x) = "record" and has(x, "summary") then
            s = x.summary
            name = "run"
            if has(x, "name") and x.name != "" then
                name = x.name
            end if
            return (name + ": mean " + _num(s.mean, 3) + " over " + string(s.scored) + " scored of "
                    + string(s.n) + ", " + string(s.perfect) + " perfect, " + string(s.errors)
                    + " error" + ("" if s.errors = 1 else "s") + ", " + string(s.unscored) + " unscored")
        end if
        if type(x) = "record" and has(x, "sign_test") then
            d = _num(x.mean_diff, 3)
            if not is_unknown(x.mean_diff) and x.mean_diff >= 0 then
                d = "+" + d
            end if
            tp = "unknown"
            if not is_unknown(x.paired_t) then
                tp = _num(x.paired_t.p_value, 3)
            end if
            return ("b - a: " + d + " mean over " + string(x.n) + " pairs; " + string(x.improved)
                    + " improved, " + string(x.regressed) + " regressed, " + string(x.unchanged)
                    + " unchanged; sign test p " + _num(x.sign_test.p_value, 3) + ", paired t p " + tp)
        end if
        error "evals.describe: expected a scored run or a comparison"
    end function

end library
