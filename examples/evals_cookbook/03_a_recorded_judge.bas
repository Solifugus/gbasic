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
