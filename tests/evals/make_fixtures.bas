' Records the judge's answers as llm.replay fixtures: for every case of each
' version's run, the judge's prompt (evals.judge_prompt, the same bytes the
' scorer sends), its fingerprint, and the reply pipelines.verdicts() gives.
' Run: make_fixtures.bas DIR. tests/run_evals.sh runs it into a scratch
' directory and holds the result to the committed tests/evals/replay byte for
' byte, so a change to the judge's prompt is a deliberate rebaseline.
program main(args)
    load llm
    load evals
    load pipelines from "pipelines.bas"
    dir = args[0]
    cs = evals.read_cases("tests/evals/cases.jsonl")
    m = pipelines.model()
    j = evals.judge(m, pipelines.rubric())
    all = pipelines.verdicts()
    runs = { v1: evals.run(cs, pipelines.v1), v2: evals.run(cs, pipelines.v2) }
    n = 0
    for each v in ["v1", "v2"]
        for each c in runs[v].cases
            if c.error != "" then
                continue
            end if
            p = evals.judge_prompt(j, c)
            req = { model: m.model, system: p.system, messages: [ { role: "user", content: p.user } ], tools: m.tools }
            key = llm.fingerprint(m, req)
            fixture = { request: llm.canonical_request(m, req), status: 200,
                        body: { model: m.model, stop_reason: "end_turn",
                                usage: { input_tokens: 40, output_tokens: 12 },
                                content: [ { type: "text", text: all[v][c.id] } ] } }
            path = join_path(dir, key + "-0.json")
            text = encode(fixture) + chr(10)
            if exists({file}path) then
                if read({file}path) != text then
                    error "two different replies recorded for one request: " + path
                end if
            else
                n = n + 1
            end if
            write({file}path, text)
        end for
    end for
    print "recorded " + n + " fixtures"
end program
