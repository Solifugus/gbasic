' `evals` end to end, self-checking, every expected figure worked by hand
' in the comments before it was run. Two versions (tests/evals/pipelines.bas)
' over six cases (tests/evals/cases.jsonl), scored three ways -- exact, by a
' function, by a judge whose answers are RECORDED llm.replay fixtures -- the
' judge checked against a person's labels by kappa, and the two versions
' compared paired. No model is called: a judge request with no fixture is
' refused, which is also what proves a raised case is never put to the judge.
'
' Prints `ok`/`MISMATCH` lines, then `checks: N` and `mismatches: M`.
load evals
load llm
load pipelines from "pipelines.bas"

tally = { checks: 0, mismatches: 0 }

function check(label, got, want)
    tally.checks = tally.checks + 1
    if string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

function near(label, got, want)
    tally.checks = tally.checks + 1
    if not is_unknown(got) and abs(got - want) < 0.0001 then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + ", want about " + string(want)
    end if
    return nothing
end function

' The message a call raises, or "no raise".
function said(f, a, b)
    on error goto next
    r = f(a, b)
    if error then
        return error.message
    end if
    return "no raise"
end function

function said1(f, a)
    on error goto next
    r = f(a)
    if error then
        return error.message
    end if
    return "no raise"
end function

function refused(label, msg, words)
    tally.checks = tally.checks + 1
    if contains(msg, words) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": '" + msg + "' does not say '" + words + "'"
    end if
    return nothing
end function

' ---- the cases --------------------------------------------------------------
cs = evals.read_cases("tests/evals/cases.jsonl")
check("six cases read from JSON Lines, the blank line skipped", count(cs), 6)
check("in the file's order", cs[2].id, "cap")
check("the same list through evals.cases", count(evals.cases(cs)), 6)

' ---- the runs ---------------------------------------------------------------
r1 = evals.run(cs, pipelines.v1, { name: "v1" })
' version 2 over the cases in REVERSE order, so that a comparison pairing
' by position would pair add with boom
rev = []
i = count(cs) - 1
while i >= 0
    append(rev, cs[i])
    i = i - 1
end while
r2 = evals.run(rev, pipelines.v2, { name: "v2" })
check("a run keeps its name", r1.name, "v1")
check("every case ran", count(r1.cases), 6)
check("an output is the pipeline's", r1.cases[0].output, "4")
check("a case keeps its input and expected", r1.cases[3].input + " -> " + r1.cases[3].expected, "the year of the first moon landing -> 1969")
check("a raise is caught: the output is nothing", is_nothing(r1.cases[5].output), true)
check("and the message kept", r1.cases[5].error, "v1 cannot answer crash")
check("the run went on past it", r1.cases[4].output, "3.5")
check("a case that did not raise has an empty error", r1.cases[0].error, "")
check("v2 answered crash instead of raising", r2.cases[0].output + " " + r2.cases[0].error, "ok ")

' ---- exact ------------------------------------------------------------------
' v1: add 1, mul 1, cap 0 (paris), year 0 (1968), div 1, boom 0 (raised)
' -> 6 scored, mean 3/6, 3 perfect, 1 error
e1 = evals.score(r1, "exact")
check("exact: v1 scores", encode([e1.cases[0].score, e1.cases[1].score, e1.cases[2].score, e1.cases[3].score, e1.cases[4].score, e1.cases[5].score]), "[1,1,0,0,1,0]")
check("exact: v1 summary", encode(e1.summary), "{\"scorer\":\"exact\",\"n\":6,\"scored\":6,\"unscored\":0,\"errors\":1,\"mean\":0.5,\"perfect\":3}")
check("exact: the raised case's reason names the raise", e1.cases[5].reason, "the pipeline raised: v1 cannot answer crash")
check("exact: a wrong answer's reason", e1.cases[2].reason, "the output differs from the expected value")
' v2 (reversed order): boom 0 (ok), div 0 (3), year 1, cap 1, mul 1, add 1
' -> mean 4/6, 4 perfect, 0 errors
e2 = evals.score(r2, "exact")
check("exact: v2 scores in its own order", encode([e2.cases[0].score, e2.cases[1].score, e2.cases[2].score, e2.cases[3].score, e2.cases[4].score, e2.cases[5].score]), "[0,0,1,1,1,1]")
near("exact: v2 mean 4/6", e2.summary.mean, 0.6666667)
check("exact: v2 perfect and errors", string(e2.summary.perfect) + " " + string(e2.summary.errors), "4 0")
check("describe: a scored run", evals.describe(e1), "v1: mean 0.5 over 6 scored of 6, 3 perfect, 1 error, 0 unscored")
' exact is gBASIC's deep equality, so a record compares as a value
rr = evals.score({ name: "", cases: [ { id: 1, input: 0, expected: { a: [1, 2] }, output: { a: [1, 2] }, error: "" },
                                     { id: 2, input: 0, expected: { a: [1, 2] }, output: { a: [1, 3] }, error: "" } ] }, "exact")
check("exact: records compared as values", encode([rr.cases[0].score, rr.cases[1].score]), "[1,0]")

' ---- by a function ----------------------------------------------------------
' caseless equality is 1; two numbers within one of each other 0.5; else 0
function close_enough(c)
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
' v1: add 1, mul 1, cap 1 (caseless), year 0.5, div 1, boom 0 (raised, the
' function never asked) -> mean 4.5/6 = 0.75, 4 perfect
f1 = evals.score(r1, close_enough)
check("function: v1 scores", encode([f1.cases[0].score, f1.cases[1].score, f1.cases[2].score, f1.cases[3].score, f1.cases[4].score, f1.cases[5].score]), "[1,1,1,0.5,1,0]")
check("function: v1 summary", string(f1.summary.mean) + " " + string(f1.summary.perfect) + " " + f1.summary.scorer, "0.75 4 function")
check("function: the raised case was not put to the function", f1.cases[5].reason, "the pipeline raised: v1 cannot answer crash")
function too_big(c)
    return 2
end function
refused("function: a score outside 0 to 1 is refused by case", said(evals.score, r1, too_big), "answered 2 for case add")

' ---- by a judge, recorded ----------------------------------------------------
j = pipelines.judge("tests/evals/replay")
check("a judge is a scorer record on the default scale", encode(j.scale) + " " + j.kind, "[0,1] judge")
p = evals.judge_prompt(j, r1.cases[2])
check("the judge's prompt names the scale", contains(p.system, "one of: 0, 1"), true)
check("and carries the rubric", contains(p.system, pipelines.rubric()), true)
check("and the case, rendered", p.user, "Input:" + chr(10) + "the capital of France" + chr(10) + chr(10) + "Expected:" + chr(10) + "Paris" + chr(10) + chr(10) + "Output:" + chr(10) + "paris")
' v1 judged: add 1, mul 1, cap 1, year 0, div 1, boom 0 (raised: never
' sent; there is no fixture for it, so sending it would be refused)
g1 = evals.score(r1, j)
check("judge: v1 scores", encode([g1.cases[0].score, g1.cases[1].score, g1.cases[2].score, g1.cases[3].score, g1.cases[4].score, g1.cases[5].score]), "[1,1,1,0,1,0]")
check("judge: a reason is the judge's", g1.cases[3].reason, "1968 is the wrong year")
near("judge: v1 mean 4/6", g1.summary.mean, 0.6666667)
check("judge: v1 summary counts", string(g1.summary.scored) + " " + string(g1.summary.unscored) + " " + string(g1.summary.errors) + " " + string(g1.summary.perfect), "6 0 1 4")
check("judge: usage summed over the five calls", encode(g1.usage), "{\"input\":200,\"output\":60,\"cache_read\":0,\"cache_write\":0}")
' v2 judged (reversed order): boom unscored (no JSON), div unscored (2 is
' off the scale), year 1 (no reason), cap 1 (fenced), mul 1, add 1 -- add
' and mul are the same prompt as v1's, so the same recorded reply
g2 = evals.score(r2, j)
check("judge: a reply that is not JSON leaves the case unscored", is_unknown(g2.cases[0].score), true)
check("judge: and says what the judge said", g2.cases[0].reason, "the judge answered: I cannot grade this one.")
check("judge: a score off the scale leaves the case unscored", is_unknown(g2.cases[1].score), true)
check("judge: naming the scale", g2.cases[1].reason, "the judge scored 2, not one of 0, 1")
check("judge: a fenced reply is read", string(g2.cases[3].score) + " " + g2.cases[3].reason, "1 fenced")
check("judge: a reply with no reason has an empty one", string(g2.cases[2].score) + " [" + g2.cases[2].reason + "]", "1 []")
check("judge: the same output gets the same recorded reply", g2.cases[5].reason + " " + g1.cases[0].reason, "four four")
check("judge: v2 summary", encode(g2.summary), "{\"scorer\":\"judge\",\"n\":6,\"scored\":4,\"unscored\":2,\"errors\":0,\"mean\":1,\"perfect\":4}")
check("describe: unscored shown", evals.describe(g2), "v2: mean 1 over 4 scored of 6, 4 perfect, 0 errors, 2 unscored")
' THE REPLAY CONTROL: a judge whose fixtures are elsewhere is refused at the
' first request, naming the key -- which is what makes "no model was
' called" a measurement and not a claim.
nofix = pipelines.judge("tests/evals")
refused("judge: with no recorded answer the request is refused, not sent", said(evals.score, r1, nofix), "no recorded response")

' ---- the judge against a person -------------------------------------------
' labels for five of the six cases (div left out): add 1, mul 1, cap 0 (a
' strict grader), year 0, boom 0. Judge on those five: [1,1,1,0,0], human
' [1,1,0,0,0]: po 4/5; judge 3/5 ones and 2/5 zeros, human 2/5 and 3/5, so
' pe = 6/25 + 6/25 = 0.48; kappa = (0.8 - 0.48) / 0.52 = 8/13 = 0.615385
labels = [ { id: "add", score: 1 }, { id: "mul", score: 1 }, { id: "cap", score: 0 },
           { id: "year", score: 0 }, { id: "boom", score: 0 } ]
ag = evals.agreement(g1, labels)
near("agreement: kappa 8/13", ag.kappa, 0.6153846)
near("agreement: po 4/5", ag.po, 0.8)
near("agreement: pe 0.48", ag.pe, 0.48)
check("agreement: five compared", ag.n, 5)
check("agreement: the one disagreement named", encode(ag.disagreements), "[{\"id\":\"cap\",\"judge\":1,\"human\":0}]")
check("agreement: the unlabelled case named", encode(ag.unlabelled), "[\"div\"]")
check("agreement: nothing unscored in v1", encode(ag.unscored), "[]")
' the same labels against v2's judging, where div and boom were unscored
ag2 = evals.agreement(g2, [ { id: "div", score: 0 }, { id: "boom", score: 0 }, { id: "add", score: 1 }, { id: "mul", score: 1 } ])
check("agreement: labelled but unscored cases named", encode(ag2.unscored), "[\"boom\",\"div\"]")
check("agreement: two compared, both agree on 1", string(ag2.n) + " " + string(is_unknown(ag2.kappa)), "2 true")
refused("agreement: a label for a case the run lacks is refused", said(evals.agreement, g1, [ { id: "zzz", score: 1 } ]), "which the run does not have")
refused("agreement: a case labelled twice is refused", said(evals.agreement, g1, [ { id: "add", score: 1 }, { id: "add", score: 0 } ]), "labelled twice")

' ---- two versions, paired ----------------------------------------------------
' exact, v1 against v2 (v2 in reverse order): add 1->1, mul 1->1, cap 0->1,
' year 0->1, div 1->0, boom 0->0: 2 improved, 1 regressed, 3 unchanged,
' n 6, means 3/6 and 4/6, diff 1/6; sign test k = 1 of 3: 2 * (1 + 3) / 8 = 1
cmp = evals.compare(e1, e2)
check("compare: counts", string(cmp.n) + " " + string(cmp.improved) + " " + string(cmp.regressed) + " " + string(cmp.unchanged) + " " + string(cmp.dropped), "6 2 1 3 0")
near("compare: mean difference 1/6", cmp.mean_diff, 0.1666667)
near("compare: mean of a", cmp.mean_a, 0.5)
check("compare: the sign test", encode(cmp.sign_test), "{\"better\":2,\"worse\":1,\"p_value\":1}")
check("compare: the changed cases, paired by id across the reversed order", encode(cmp.changed), "[{\"id\":\"cap\",\"a\":0,\"b\":1},{\"id\":\"year\",\"a\":0,\"b\":1},{\"id\":\"div\",\"a\":1,\"b\":0}]")
check("compare: the paired t-test ran on six pairs", string(cmp.paired_t.n) + " " + string(cmp.paired_t.p_value > 0 and cmp.paired_t.p_value < 1), "6 true")
near("compare: its mean difference is the same figure", cmp.paired_t.mean_diff, 0.1666667)
check("compare: wilcoxon ran", is_unknown(cmp.wilcoxon), false)
check("describe: a comparison", evals.describe(cmp), "b - a: +0.167 mean over 6 pairs; 2 improved, 1 regressed, 3 unchanged; sign test p 1, paired t p " + string(round(cmp.paired_t.p_value, 3)))
' judged, v1 against v2: div and boom unscored in v2 -> dropped 2; add, mul,
' cap unchanged at 1, year 0 -> 1: 1 improved; sign test k = 0 of 1: p = 1
cj = evals.compare(g1, g2)
check("compare: unscored cases dropped from the pairing", string(cj.n) + " " + string(cj.dropped) + " " + string(cj.improved) + " " + string(cj.unchanged), "4 2 1 3")
check("compare: one change, sign test p 1", encode(cj.sign_test), "{\"better\":1,\"worse\":0,\"p_value\":1}")
' no change at all: every test has nothing to say
same = evals.compare(e1, e1)
check("compare: a run against itself", string(same.improved + same.regressed) + " " + string(is_unknown(same.sign_test.p_value)) + " " + string(is_unknown(same.paired_t)) + " " + string(is_unknown(same.wilcoxon)), "0 true true true")
check("describe: nothing changed", evals.describe(same), "b - a: +0 mean over 6 pairs; 0 improved, 0 regressed, 6 unchanged; sign test p unknown, paired t p unknown")
' one-sided sign test figures by hand: 4 better, 0 worse -> 2 * (1/16) = 0.125
four = evals.score({ name: "", cases: [ { id: 1, input: 0, expected: 1, output: 0, error: "" }, { id: 2, input: 0, expected: 1, output: 0, error: "" },
                                       { id: 3, input: 0, expected: 1, output: 0, error: "" }, { id: 4, input: 0, expected: 1, output: 0, error: "" } ] }, "exact")
four_b = evals.score({ name: "", cases: [ { id: 4, input: 0, expected: 1, output: 1, error: "" }, { id: 3, input: 0, expected: 1, output: 1, error: "" },
                                         { id: 2, input: 0, expected: 1, output: 1, error: "" }, { id: 1, input: 0, expected: 1, output: 1, error: "" } ] }, "exact")
c4 = evals.compare(four, four_b)
near("compare: four better of four, p = 2/16", c4.sign_test.p_value, 0.125)
check("compare: all four improved, paired by id", string(c4.improved) + " " + encode(c4.changed[0]), "4 {\"id\":1,\"a\":0,\"b\":1}")
refused("compare: a case missing from one run is refused", said(evals.compare, e1, rr), "is in the first run and not the second")

' ---- refusals -------------------------------------------------------------------
refused("cases: a case with no id", said1(evals.cases, [ { input: 1 } ]), "has no id")
refused("cases: a case with no input", said1(evals.cases, [ { id: 1 } ]), "has no input")
refused("cases: two cases with one id", said1(evals.cases, [ { id: 1, input: 1 }, { id: 1, input: 2 } ]), "two cases have the id 1")
refused("cases: not a list", said1(evals.cases, "x"), "expected an array of cases")
refused("run: a pipeline that is not a function", said(evals.run, cs, "v1"), "the pipeline is a function of a case")
refused("run: an unknown option", said(evals.run, cs, pipelines.v1) + said1(evals.run, cs), "no raise")
write({file}"tests/evals/_bad.jsonl", "{\"id\": 1, \"input\": 1}" + chr(10) + "not json" + chr(10))
refused("read_cases: a line that is not JSON is refused by line", said1(evals.read_cases, "tests/evals/_bad.jsonl"), "line 2 is not JSON")
delete({file}"tests/evals/_bad.jsonl")
refused("score: an unknown scorer name", said(evals.score, r1, "fuzzy"), "not \"fuzzy\"")
refused("score: something that is no scorer", said(evals.score, r1, 7), "got number")
refused("score: exact needs an expected value", said(evals.score, { name: "", cases: [ { id: 1, input: 1, expected: nothing, output: 1, error: "" } ] }, "exact"), "no expected value for exact scoring")
refused("score: not a run", said(evals.score, [1], "exact"), "expected a run")
refused("judge: not a handle", said(evals.judge, "claude", "rubric"), "the judge is an llm handle")
refused("judge: no rubric", said(evals.judge, pipelines.model(), ""), "the rubric is the text")
function bad_scale(unused)
    return evals.judge(pipelines.model(), "r", { scale: [1] })
end function
refused("judge: a scale of one score", said1(bad_scale, 0), "at least two scores")
refused("agreement: an unscored run", said(evals.agreement, r1, []), "expected a scored run")
refused("describe: something else", said1(evals.describe, 5), "expected a scored run or a comparison")

print "checks: " + tally.checks
print "mismatches: " + tally.mismatches
