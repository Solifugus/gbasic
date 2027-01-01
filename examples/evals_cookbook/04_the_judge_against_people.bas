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
