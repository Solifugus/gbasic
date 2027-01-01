' Recipe 8 -- Two versions of the pipeline, compared on the same questions.
'
' Version 1 chunks at 300 codepoints, version 2 at 120. evals.compare pairs
' the two scored runs by case id and answers how many questions got better,
' how many worse, the exact sign test and the changed cases by name -- a
' measurement of a retrieval change, not an impression of it. Here the
' smaller chunks cut one answer in half: the passage that says who approves
' travel is split across two windows and the top hit is the half without
' the answer.
program main(args)
    load stack from "lib/stack.bas"
    load evals from "../../stdlib/evals.bas"

    cases = evals.cases([
        { id: "revenue", input: "How did revenue do this quarter?", expected: "nine percent" },
        { id: "lease", input: "What is the lease now?", expected: "14000" },
        { id: "approval", input: "Who approves travel over 500 dollars?", expected: "department head" },
        { id: "meals", input: "How much is reimbursed for meals?", expected: "60 dollars" },
        { id: "board", input: "When does the board meet?", expected: "February" },
        { id: "hires", input: "How many hires were made?", expected: "two hires" } ])

    ' two stores, two pipelines: a function reaches a program-level variable
    ' by name, so each pipeline names its own store (gBASIC has no closures)
    st_a = stack.build_store(300)
    st_b = stack.build_store(120)
    function top_a(c)
        return stack.search(st_a.db, c.input, ["everyone", "staff"], 1)[0].text
    end function
    function top_b(c)
        return stack.search(st_b.db, c.input, ["everyone", "staff"], 1)[0].text
    end function
    function holds_answer(c)
        return contains(c.output, c.expected)
    end function

    a = evals.score(evals.run(cases, top_a, { name: "v1, size 300" }), holds_answer)
    b = evals.score(evals.run(cases, top_b, { name: "v2, size 120" }), holds_answer)
    print evals.describe(a)
    print evals.describe(b)
    d = evals.compare(a, b)
    print evals.describe(d)
    print "changed: " + encode(d.changed)
    for each c in b.cases
        if c.id = "approval" then
            print "v2's top hit for approval: " + encode(c.output)
        end if
    end for
    stack.drop_store(st_a)
    stack.drop_store(st_b)
end program
