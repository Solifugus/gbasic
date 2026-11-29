' Usage, cost and token counting (docs/llm_design.md §11): the provider's own
' counts in one shape from both wire formats, a cost priced from the caller's
' table and unknown whenever a count or a needed price is missing, usage added
' exactly, the two ways of pricing a run told apart, and Anthropic's count
' endpoint through the transport. Every answer worked by hand; no network.
'
' Self-checking; run by tests/run_llm_transcript.sh.

load llm

tally = { checks: 0, mismatches: 0 }
canned = { body: "", url: "", sent: "" }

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

' a transport answering whatever `canned.body` holds, keeping what was sent
function answer(m, req)
    canned.url = req.url
    canned.sent = req.body
    canned.fp = req.fingerprint
    return { status: 200, headers: {}, body: canned.body }
end function

function refusal(f)
    on error goto next
    x = f()
    if error then
        return error.message
    end if
    return "no refusal"
end function

say = [ llm.message("user", [ llm.text("hello") ]) ]
a = llm.with_transport(llm.anthropic("claude-opus-5-5", "k"), answer)
o = llm.with_transport(llm.openai("gpt-test", "k"), answer)
price = { input: {USD}3, output: {USD}15, cache_read: {USD}0.30, cache_write: {USD}3.75 }

print "-- usage: the provider's own counts, one shape"
canned.body = "{\"model\":\"claude-opus-5-5\",\"content\":[{\"type\":\"text\",\"text\":\"hi\"}],\"stop_reason\":\"end_turn\",\"usage\":{\"input_tokens\":1200,\"output_tokens\":300,\"cache_read_input_tokens\":5000,\"cache_creation_input_tokens\":800}}"
r = llm.chat(a, "", say)
check("anthropic: four disjoint counts", r.usage, { input: 1200, output: 300, cache_read: 5000, cache_write: 800 })
check("  and no cost without prices", has(r, "cost"), false)
canned.body = "{\"content\":[],\"usage\":{\"input_tokens\":7,\"output_tokens\":2}}"
check("anthropic without cache counts: they are 0", llm.chat(a, "", say).usage, { input: 7, output: 2, cache_read: 0, cache_write: 0 })
canned.body = "{\"choices\":[{\"message\":{\"content\":\"hi\"},\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":1500,\"completion_tokens\":200,\"prompt_tokens_details\":{\"cached_tokens\":1000}}}"
check("openai: cached tokens taken out of input", llm.chat(o, "", say).usage, { input: 500, output: 200, cache_read: 1000, cache_write: 0 })
canned.body = "{\"choices\":[{\"message\":{\"content\":\"hi\"}}],\"usage\":{\"prompt_tokens\":40,\"completion_tokens\":9}}"
check("openai without details (a local server): input is all of it", llm.chat(o, "", say).usage, { input: 40, output: 9, cache_read: 0, cache_write: 0 })
canned.body = "{\"choices\":[{\"message\":{\"content\":\"hi\"}}]}"
nou = llm.chat(o, "", say).usage
check("no usage at all: every count unknown, never estimated", nou, { input: unknown, output: unknown, cache_read: unknown, cache_write: unknown })

print ""
print "-- cost: money, or unknown"
' 3 x 1200 + 15 x 300 + 0.30 x 5000 + 3.75 x 800 = 3600 + 4500 + 1500 + 3000
' = 12600 dollar-tokens per million tokens = $0.0126
c = llm.cost({ input: 1200, output: 300, cache_read: 5000, cache_write: 800 }, price)
check("four kinds priced", c = {USD}0.0126, true)
check("  it is money", type(c), "money")
check("  shown to the cent", c, {USD}0.01)
check("a count unknown: cost unknown", llm.cost(nou, price), unknown)
check("no price: cost unknown", llm.cost({ input: 10, output: 1 }, unknown), unknown)
check("tokens of a kind the price leaves out: unknown, not 0", llm.cost({ input: 10, output: 1, cache_write: 5 }, { input: {USD}3, output: {USD}15 }), unknown)
check("the control: none of that kind, priced", llm.cost({ input: 10, output: 1, cache_write: 0 }, { input: {USD}3, output: {USD}15 }) = {USD}0.000045, true)
check("a usage leaving out the cache counts: they are 0", llm.cost({ input: 1000000, output: 0 }, price), {USD}3.00)
check("no tokens: nothing, in the price's currency", llm.cost({ input: 0, output: 0 }, { input: {EUR}1 }), {EUR}0)
check("another currency", llm.cost({ input: 2000000, output: 1000000 }, { input: {JPY}450, output: {JPY}2250 }), {JPY}3150)

print ""
print "-- a run is priced once, from its summed usage"
' 1000 calls of 3 input tokens at $0.75 a million: $0.00225 in all, while
' each call alone is $0.00000225, which money (a millionth of a dollar
' below the cent's guard digits) rounds to $0.000002
cheap = { input: {USD}0.75, output: {USD}3 }
run = { input: 0, output: 0 }
calls = {USD}0
for i = 1 to 1000
    run = llm.add_usage(run, { input: 3, output: 0 })
    calls = calls + llm.cost({ input: 3, output: 0 }, cheap)
next
check("the summed usage", run, { input: 3000, output: 0, cache_read: 0, cache_write: 0 })
check("priced once: exact", llm.cost(run, cheap) = {USD}0.00225, true)
check("the calls' costs summed differ: each was rounded", calls = {USD}0.00225, false)
check("  by the rounding of each, 1000 x $0.00000025", (llm.cost(run, cheap) - calls) * 1000000, {USD}250)

print ""
print "-- add_usage"
check("field by field", llm.add_usage({ input: 1, output: 2, cache_read: 3, cache_write: 4 }, { input: 10, output: 20, cache_read: 30, cache_write: 40 }), { input: 11, output: 22, cache_read: 33, cache_write: 44 })
check("an unknown count makes its field unknown", llm.add_usage({ input: 1, output: 2 }, nou), { input: unknown, output: unknown, cache_read: unknown, cache_write: unknown })
check("  on either side", llm.add_usage(nou, { input: 1, output: 2 }), { input: unknown, output: unknown, cache_read: unknown, cache_write: unknown })
check("a field left out counts 0", llm.add_usage({ input: 5 }, { output: 6 }), { input: 5, output: 6, cache_read: 0, cache_write: 0 })

print ""
print "-- with_prices: each response carries its call's cost"
pa = llm.with_prices(a, { "claude-opus-5-5": price })
canned.body = "{\"content\":[],\"usage\":{\"input_tokens\":1200,\"output_tokens\":300,\"cache_read_input_tokens\":5000,\"cache_creation_input_tokens\":800}}"
check("the call's cost", llm.chat(pa, "", say).cost = {USD}0.0126, true)
other = llm.with_prices(a, { "some-other-model": price })
check("a model the table does not name: unknown", llm.chat(other, "", say).cost, unknown)

print ""
print "-- refusals, each beside a price that is accepted above"
function not_money()
    return llm.cost({ input: 1 }, { input: 3 })
end function
function unknown_kind()
    return llm.cost({ input: 1 }, { input: {USD}3, reasoning: {USD}1 })
end function
function two_currencies()
    return llm.cost({ input: 1 }, { input: {USD}3, output: {EUR}15 })
end function
function negative()
    return llm.cost({ input: 1 }, { input: {USD}-3 })
end function
function not_a_record()
    return llm.cost({ input: 1 }, {USD}3)
end function
function bad_table()
    return llm.with_prices(a, { "m": { input: "3" } })
end function
check("a price that is a number", refusal(not_money), "llm.cost: the input price must be money per million tokens, such as {USD}3, not number")
check("a kind of price there is none of", refusal(unknown_kind), "llm.cost: unknown price 'reasoning' (the prices are: input, output, cache_read, cache_write)")
check("two currencies", refusal(two_currencies), "llm.cost: the prices are in USD and EUR; a price is in one currency")
check("a negative price", refusal(negative), "llm.cost: the input price is negative")
check("a price that is not a record", refusal(not_a_record), "llm.cost: a price is a record of money per million tokens, such as { input: {USD}3, output: {USD}15 }, not money")
check("with_prices checks every price at once", refusal(bad_table), "llm.cost: the input price must be money per million tokens, such as {USD}3, not string")

print ""
print "-- count_tokens: Anthropic's count endpoint"
canned.body = "{\"input_tokens\":42}"
check("the count", llm.count_tokens(a, "be brief", say), 42)
check("  from the count endpoint", canned.url, "https://api.anthropic.com/v1/messages/count_tokens")
sent = decode(canned.sent)
check("  sending the model, system and messages", keys(sent), ["model", "system", "messages"])
count_fp = canned.fp
canned.body = "{\"content\":[],\"usage\":{\"input_tokens\":1,\"output_tokens\":1}}"
r0 = llm.chat(a, "be brief", say)
check("  keyed apart from a chat of the same messages (replay)", count_fp = canned.fp, false)
function count_openai()
    return llm.count_tokens(o, "", say)
end function
check("an OpenAI-style API has no count endpoint", refusal(count_openai), "llm.count_tokens: only Anthropic's API counts a request's tokens; an OpenAI-style endpoint has no count endpoint, so a request's tokens are known from its response's usage")

print "checks: " + string(tally.checks)
print "mismatches: " + string(tally.mismatches)
