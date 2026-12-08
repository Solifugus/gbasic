' llm.request and llm.answer (docs/compatibility_1_0.md §5.2 question 34):
' the request `chat` would send and what `chat` answers, apart from the send,
' so a window or a server handler can carry the request over `http`. Each is
' held to `chat` itself through a transport that records what it was sent, so
' the two cannot drift from the copy they replace. No network.
'
' Self-checking; run by tests/run_llm_transcript.sh.

load llm

tally = { checks: 0, mismatches: 0 }
seen = { url: "", headers: {}, body: "", reply: "" }

function check(label, got, want)
    tally.checks = tally.checks + 1
    if type(got) = type(want) and string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + " (" + type(got) + "), want " + string(want) + " (" + type(want) + ")"
    end if
    return nothing
end function

function recorder(m, req)
    seen.url = req.url
    seen.headers = req.headers
    seen.body = req.body
    return { status: 200, headers: {}, body: seen.reply }
end function

function refusal(m, response)
    on error goto next
    x = llm.answer(m, response)
    if error then
        return error.message
    end if
    return "no refusal"
end function

' the whole raise, details and all, from llm.answer or (with a transport
' answering `status`) from chat's own request
function raised(m, response)
    on error goto next
    x = llm.answer(m, response)
    e = error
    if e then
        return e
    end if
    return "no refusal"
end function

function refused_by_provider(m, req)
    return { status: seen.status, headers: {}, body: seen.reply }
end function

function raised_by_chat(m)
    on error goto next
    x = llm.chat(m, "", say)
    e = error
    if e then
        return e
    end if
    return "no refusal"
end function

say = [ llm.message("user", [ llm.text("hello") ]) ]
a = llm.with_transport(llm.anthropic("claude-opus-5-5", "k"), recorder)
o = llm.with_transport(llm.openai("gpt-test", "k"), recorder)

print "-- llm.request is what chat sends"
seen.reply = "{\"content\":[{\"type\":\"text\",\"text\":\"hi\"}],\"usage\":{\"input_tokens\":3,\"output_tokens\":1}}"
via = llm.chat(a, "be brief", say)
r = llm.request(a, "be brief", say)
check("anthropic: the url", r.url, seen.url)
check("  the headers", r.headers, seen.headers)
check("  the body", r.body, seen.body)
check("  a POST with the model's timeout", r.method + " " + string(r.timeout), "POST 60")
seen.reply = "{\"choices\":[{\"message\":{\"content\":\"hi\"},\"finish_reason\":\"stop\"}]}"
x = llm.chat(o, "", say)
r = llm.request(o, "", say)
check("openai: the url", r.url, seen.url)
check("  the bearer key", r.headers.authorization, "Bearer k")
check("  the body", r.body, seen.body)

print "-- llm.answer is what chat answers"
body = "{\"model\":\"claude-opus-5-5\",\"content\":[{\"type\":\"text\",\"text\":\"hi\"},{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"look\",\"input\":{\"q\":1}}],\"stop_reason\":\"tool_use\",\"usage\":{\"input_tokens\":1200,\"output_tokens\":300}}"
seen.reply = body
via = llm.chat(a, "", say)
got = llm.answer(a, { status: 200, body: body })
check("anthropic: the same record as chat's", got, via)
check("  its tool call read", got.tool_calls[0].name, "look")
check("  a webclient response, headers and all, read alike",
      llm.answer(a, { status: 200, headers: { "content-type": "application/json" }, body: body }), via)
priced = llm.with_prices(a, { "claude-opus-5-5": { input: {USD}3, output: {USD}15 } })
check("  with prices, the cost chat would give", llm.answer(priced, { status: 200, body: body }).cost,
      {USD}0.0081)
body = "{\"choices\":[{\"message\":{\"content\":\"yo\"},\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":4,\"completion_tokens\":2}}"
seen.reply = body
check("openai: the same record as chat's", llm.answer(o, { status: 200, body: body }), llm.chat(o, "", say))

print "-- refusals, each beside the call that works"
check("a status not 200 is refused, naming it and what the provider said",
      refusal(a, { status: 429, body: "{\"error\":\"slow down\"}" }), "llm.answer: the model answered HTTP 429: slow down")
' what the provider said, which alone tells an account that cannot pay from a
' key refused or a request malformed (Studio, 2026-12-07)
broke = "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"Your credit balance is too low\"}}"
e = raised(a, { status: 400, body: broke })
check("  Anthropic's { error: { type, message } }: its message", e.message,
      "llm.answer: the model answered HTTP 400: Your credit balance is too low")
check("  error.details.status", e.details.status, 400)
check("  error.details.reason", e.details.reason, "Your credit balance is too low")
check("  error.details.kind", e.details.kind, "invalid_request_error")
check("  error.details.body, as it came", e.details.body, broke)
check("  a body that is not JSON: its start", refusal(a, { status: 502, body: "  Bad Gateway\n" }),
      "llm.answer: the model answered HTTP 502: Bad Gateway")
seen.status = 400
seen.reply = broke
e = raised_by_chat(llm.with_transport(llm.anthropic("claude-opus-5-5", "k"), refused_by_provider))
check("chat's own request refused: the provider's words after the status", e.message,
      "llm: request failed (HTTP 400) after 0 retries: Your credit balance is too low")
check("  error.details alike", e.details.reason + " " + e.details.kind + " " + string(e.details.status),
      "Your credit balance is too low invalid_request_error 400")
seen.reply = "{\"error\":{\"message\":\"Incorrect API key provided\",\"type\":\"invalid_request_error\",\"code\":\"invalid_api_key\"}}"
seen.status = 401
e = raised_by_chat(llm.with_transport(llm.openai("gpt-test", "k"), refused_by_provider))
check("  OpenAI's shape alike", e.message, "llm: request failed (HTTP 401) after 0 retries: Incorrect API key provided")
check("a response with no body is refused, saying what to pass",
      contains(refusal(a, { status: 200 }), "a record with `status` and `body`"), true)
check("and not a record", contains(refusal(a, "hi"), "a record with `status` and `body`"), true)

print "checks: " + string(tally.checks)
print "mismatches: " + string(tally.mismatches)
