' Tracing at llm's call sites (docs/ai_engineering_gaps.md §2.9), and the half
' of privacy that `trace` cannot enforce for itself.
'
' `trace` bounds a status message to 256 codepoints as a BACKSTOP. The bound is
' not the wall, because no library can tell a payload from a sentence by reading
' it -- so the call site's duty is to build the message from fields IT controls.
' llm's own `error.message` embeds `reason`, which `_provider_reason` extracts
' from the refused body, falling back to "the start of the body as it came" when
' it matches nothing. A provider that quotes the prompt in its refusal therefore
' puts the prompt into `error.message`, and a span built from that message would
' carry it.
'
' THE CONTROL RUNS THE OTHER WAY from trace's own: there is nothing to plant,
' because the message is constructed. What is asserted is an ABSENCE -- the
' provider's words reach the raise and do NOT reach the span -- and the thing
' that would regress it is somebody "improving" the span's message by passing
' `error.message` through.
load llm
load trace

program main( args )
    G = { passed: 0, failed: 0 }

    print "-- A HANDLE WITHOUT A TRACE PAYS NOTHING --"
    plain = llm.with_transport(llm.openai("gpt-4o", "k"), good)
    r = llm.chat(plain, "you are brief", [llm.message("user", [llm.text("hi")])])
    G = same(G, "the answer is the answer", r.text, "fine")
    G = same(G, "  and carries no span", has(r, "span"), false)

    print ""
    print "-- WITH ONE, THE SPAN CARRIES ALLOWLISTED METADATA AND METRICS --"
    root = trace.begin("a run")
    traced = llm.with_trace(plain, root)
    r2 = llm.chat(traced, "you are brief", [llm.message("user", [llm.text("hi")])])
    G = same(G, "the answer is unchanged", r2.text, "fine")
    G = same(G, "  and a span comes back", has(r2, "span"), true)
    s = r2.span
    G = same(G, "  closed", s.ended, true)
    G = same(G, "  as a client span", s.kind, "client")
    G = same(G, "  naming the model, which is OUR fact about the request",
             s.attributes.model, "gpt-4o")
    G = same(G, "  and the wire format as the provider", s.attributes.provider, "openai")
    G = same(G, "  with the token counts as METRICS, not attributes",
             s.metrics.input_tokens, 11)
    G = same(G, "    and the output count", s.metrics.output_tokens, 5)
    G = same(G, "  under the parent it was given", s.parent_span_id, root.span_id)
    G = same(G, "  on the same trace", s.trace_id, root.trace_id)
    G = same(G, "  and nothing of the conversation in the attributes",
             contains(join(keys(s.attributes), ","), "message"), false)

    print ""
    print "-- AND WHEN THE PROVIDER REFUSES, IN ITS OWN WORDS --"
    refusing = llm.with_trace(llm.with_transport(llm.openai("gpt-4o", "k"), bad_transport), root)
    got = failed(refusing)
    G = same(G, "the call raises", got.raised, true)
    ' The provider's words are still where the caller needs them.
    G = same(G, "  and the RAISE still carries what the provider said",
             contains(got.message, "SECRET-PROMPT"), true)
    G = same(G, "    and its body", contains(string(got.body), "SECRET-PROMPT"), true)
    ' THE POINT.
    G = same(G, "BUT THE SPAN'S MESSAGE DOES NOT",
             contains(got.span.status.message, "SECRET-PROMPT"), false)
    G = same(G, "  because it is constructed from the status alone",
             got.span.status.message, "the request failed: HTTP 429")
    G = same(G, "  nor does any attribute",
             contains(string(got.span.attributes), "SECRET-PROMPT"), false)
    G = same(G, "  the span is ended, so the failure is observable", got.span.ended, true)
    G = same(G, "    as an error", got.span.status.code, "error")
    ' AND NOT MERELY TRUNCATED: a 256-codepoint bound would also hide a prompt
    ' that began after character 256, so asserting absence rather than length is
    ' what distinguishes a constructed message from a clipped one.
    ' `trace` reports `truncated` on every status rather than only on a clipped
    ' one, so the assertion is its VALUE and not the field's absence -- and the
    ' value is the point: a constructed message had nothing to clip, where a
    ' message passed through from the provider would have been clipped at 256
    ' and still have carried whatever began before that.
    G = same(G, "  and it was never truncated, having nothing to truncate",
             got.span.status.truncated, false)

    print ""
    print "checks: " + string(G.passed + G.failed)
    ' `mismatches`, not `failed`: run_llm_transcript's own run_fixture reads that
    ' word, and a fixture that printed the other would be reported as having
    ' disagreed with itself whatever it found.
    print "mismatches: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' A transport answering one good completion, with counts worth asserting.
function good( m, req )
    return { status: 200, headers: {},
             body: "{\"model\":\"gpt-4o\",\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"fine\"},\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":11,\"completion_tokens\":5}}" }
end function

' A refusal whose body and reason both carry the prompt, which is the shape the
' privacy requirement is about. The prompt is built INSIDE the transport because
' gBASIC has no closures: a transport cannot capture a value from its caller, so
' a parameterised refusal would have to be a second function anyway.
function bad_transport( m, req )
    return { status: 429, headers: {},
             body: "{\"error\":{\"type\":\"rate_limit\",\"message\":\"SECRET-PROMPT-" + repeat("x", 600) + "\"}}" }
end function

' A REFUSAL IS READ IN A FRAME OF ITS OWN: `on error goto next` is frame-scoped.
function failed( m )
    on error goto next
    r = llm.chat(m, "you are brief", [llm.message("user", [llm.text("hi")])])
    if error then
        d = error.details
        msg = error.message
        error.clear()
        return { raised: true, message: msg, body: d.body, span: d.span }
    end if
    return { raised: false, message: "", body: "", span: nothing }
end function

function same( G, what, got, want )
    g = G
    if got = want then
        print "  ok   " + what
        g.passed = g.passed + 1
    else
        print "  FAIL " + what + ": " + string(got) + " != " + string(want)
        g.failed = g.failed + 1
    end if
    return g
end function
