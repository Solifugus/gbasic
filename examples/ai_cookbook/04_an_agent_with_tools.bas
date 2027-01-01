' Recipe 4 -- An agent with tools: the run is data, the step is pure, and a
' tool that changes the world waits for a person.
'
' tools.define declares what the model may call and what each tool reads or
' mutates; agent.begin makes a run; agent.apply(run, event) answers the new
' run and the ACTIONS the caller must perform -- start the model, dispatch a
' tool, ask a person. A read-only tool is dispatched at once; a mutating one
' produces ask_approval and nothing else until the approval event arrives,
' which may be on another request in another process: between events the
' run is a value that encodes. The model's replies here are constructed with
' llm.message, so no model is called; a live one would answer the
' start_model action and its reply would be fed back the same way.
program main(args)
    load agent from "../../stdlib/agent.bas"
    load tools from "../../stdlib/tools.bas"
    load llm from "../../stdlib/llm.bas"

    function search_docs(a)
        return "policy.md line 1: travel over 500 dollars is approved by the department head"
    end function
    function file_ticket(a)
        return "ticket " + a.title + " filed"
    end function

    ts = tools.define("helpdesk", [
        { name: "search_docs", describe: "search the documents",
          params: [ { name: "q", type: "string", describe: "the question", required: true } ],
          reads: ["docs"], mutates: [], fn: search_docs },
        { name: "file_ticket", describe: "file a ticket",
          params: [ { name: "title", type: "string", describe: "its title", required: true } ],
          reads: [], mutates: ["tickets"], fn: file_ticket } ])

    function kinds(actions)
        out = []
        for each a in actions
            append(out, a.kind)
        end for
        return join(out, ", ")
    end function

    run = agent.begin({ user: "alice" }, "You are a helpdesk assistant.", ts)
    s = agent.apply(run, agent.user_event("Who approves my 800 dollar trip, and file a ticket for it"))
    print "user turn -> " + kinds(s.actions) + "; stage " + s.run.stage

    reply1 = llm.message("assistant", [ llm.text("Let me check."), llm.tool_call("c1", "search_docs", { q: "travel approval" }) ])
    s = agent.apply(s.run, agent.model_event(reply1, { input: 200, output: 20 }))
    print "model asks to read -> " + kinds(s.actions) + "; stage " + s.run.stage
    result = tools.dispatch(ts, "search_docs", { q: "travel approval" })
    s = agent.apply(s.run, agent.tool_result_event("c1", result))
    print "tool result -> " + kinds(s.actions)

    reply2 = llm.message("assistant", [ llm.tool_call("c2", "file_ticket", { title: "Trip approval for alice" }) ])
    s = agent.apply(s.run, agent.model_event(reply2, { input: 260, output: 15 }))
    print "model asks to WRITE -> " + kinds(s.actions) + "; stage " + s.run.stage

    stored = encode(s.run)
    later = agent.apply(decode(stored), agent.approval_event("c2", true))
    print "after a person says yes (on a revived run) -> " + kinds(later.actions)
    print "tokens so far: " + encode(later.run.usage)
end program
