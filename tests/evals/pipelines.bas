' The two versions under evaluation and the judge they are graded by, shared
' by the fixture (evals_test.bas) and the recorder (make_fixtures.bas) so the
' judge's prompts are the same bytes in both.
library pipelines
    load llm
    load evals

    ' Version 1: right on the arithmetic, wrong case on the capital, a year
    ' off by one, and a raise on `crash`.
    function v1(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "mul" then
            return "15"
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
        error "v1 cannot answer " + string(c.input)
    end function

    ' Version 2: the capital and the year fixed, the division now wrong, and
    ' `crash` answered rather than raised.
    function v2(c)
        if c.id = "add" then
            return "4"
        end if
        if c.id = "mul" then
            return "15"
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

    function model()
        return llm.anthropic("judge-test", "not-a-key")
    end function

    function rubric()
        return "The output answers the input as the expected value does. Capitalisation does not matter."
    end function

    function judge(replay_dir)
        return evals.judge(llm.replay(model(), replay_dir), rubric())
    end function

    ' What the recorded judge says about each version's output, by case id:
    ' the text of its reply. v1 `boom` has none, because its pipeline raised
    ' and a raised case is never put to the judge -- which replay enforces,
    ' since a request with no fixture is refused. Where the two versions gave
    ' the SAME output (add, mul) the prompt is the same bytes, so the key and
    ' the recorded reply are one; the recorder refuses a second, different
    ' reply for one key.
    function verdicts()
        return {
            v1: { add: "{\"score\": 1, \"reason\": \"four\"}",
                  mul: "{\"score\": 1, \"reason\": \"fifteen\"}",
                  cap: "{\"score\": 1, \"reason\": \"paris, case aside\"}",
                  year: "{\"score\": 0, \"reason\": \"1968 is the wrong year\"}",
                  div: "{\"score\": 1, \"reason\": \"3.5\"}" },
            v2: { add: "{\"score\": 1, \"reason\": \"four\"}",
                  mul: "{\"score\": 1, \"reason\": \"fifteen\"}",
                  cap: "```json" + chr(10) + "{\"score\": 1, \"reason\": \"fenced\"}" + chr(10) + "```",
                  year: "{\"score\": 1}",
                  div: "{\"score\": 2, \"reason\": \"off the scale\"}",
                  boom: "I cannot grade this one." }
        }
    end function
end library
