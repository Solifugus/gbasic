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
