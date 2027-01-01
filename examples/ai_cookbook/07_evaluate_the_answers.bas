' Recipe 7 -- Evaluate: does the passage the search finds hold the answer?
'
' A dataset of questions, each with the phrase its answer must contain; the
' pipeline is the search of recipe 3, answering the TEXT of its top hit; a
' scoring function asks whether that text holds the phrase. Then a judge
' grades the same passages against a rubric -- a stand-in model here,
' answering through the same transport seam, so the recipe runs without one
' -- and its token usage is summed. (docs/evals_cookbook.md has the depth.)
program main(args)
    load stack from "lib/stack.bas"
    load evals from "../../stdlib/evals.bas"

    st = stack.build_store(300)
    cases = evals.cases([
        { id: "revenue", input: "How did revenue do this quarter?", expected: "nine percent" },
        { id: "lease", input: "What is the lease now?", expected: "14000" },
        { id: "approval", input: "Who approves travel over 500 dollars?", expected: "department head" },
        { id: "meals", input: "How much is reimbursed for meals?", expected: "60 dollars" },
        { id: "board", input: "When does the board meet?", expected: "February" },
        { id: "hires", input: "How many hires were made?", expected: "two hires" } ])

    function top_text(c)
        return stack.search(st.db, c.input, ["everyone", "staff"], 1)[0].text
    end function
    function holds_answer(c)
        return contains(c.output, c.expected)
    end function

    r = evals.run(cases, top_text, { name: "search, size 300" })
    e = evals.score(r, holds_answer)
    print evals.describe(e)
    for each c in e.cases
        print "  " + c.id + " " + c.score + ": top hit begins " + encode(left(c.output, 36))
    end for

    j = evals.judge(stack.chat_model("{\"score\": 1, \"reason\": \"the passage holds the answer\"}"),
                    "The output passage answers the input question.")
    g = evals.score(r, j)
    print evals.describe(g) + "; judge tokens " + encode(g.usage)
    stack.drop_store(st)
end program
