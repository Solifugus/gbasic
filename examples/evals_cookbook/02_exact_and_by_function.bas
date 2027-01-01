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
