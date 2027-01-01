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
