# LLM Client Library (`llm.bas`) — Design

Status: **IMPLEMENTED.** Ships as `stdlib/llm.bas` (1,182 lines) behind four
example goldens — `examples/llm_{adapter,retry,ask_json,tools}_test.bas` —
delivered as WP-LLM-1/2 (`docs/PROGRESS.md`). Pure gBASIC over `webclient`, as
argued below; the compositions rule held and no core change was needed. Tests
run against offline fixtures, never the network. This line read "design
proposal; nothing built" until 2026-08-15.

A general chat-completion client
for gBASIC. First customer is `mdna.bas` (the analyst panel in
`edgar_design.md`), but the module is general: an LLM call is JSON over
HTTPS, nothing more, so this is **pure gBASIC over `webclient`** — the
compositions rule holds with no core changes expected.

---

## 1. Two wire formats cover the provider space

The stated targets — OpenAI, Anthropic, Ollama, vLLM — reduce to **two
adapters**, because vLLM serves the OpenAI chat-completions format natively
and Ollama exposes an OpenAI-compatible endpoint alongside its own API:

| Format | Reaches |
|---|---|
| `anthropic` (Messages API) | Anthropic |
| `openai` (chat completions) | OpenAI, vLLM, Ollama, and most other hosts (Groq, Together, …) |

Local inference is therefore not a third adapter — it is the `openai` adapter
with a `base_url` pointed at your own machine. An adapter is a small internal
record of functions (build request record, extract response record); adding a
genuinely new wire format later is additive.

---

## 2. Model handles

A model handle is a plain record — inspectable, copyable, tweakable by
ordinary field assignment:

```basic
load llm

m1 = llm.anthropic("claude-sonnet-4-6", key)
m2 = llm.openai("gpt-4o", key)
m3 = llm.local("http://localhost:11434", "llama3.3:70b")       ' Ollama
m4 = llm.local("http://gpubox:8000/v1", "qwen2.5-72b")        ' vLLM

m1.temperature = 0        ' fields: format, base_url, model, key,
m1.max_tokens  = 2000     '         temperature, max_tokens, timeout, retries
```

Key sourcing: the constructor's `key` argument, else the conventional
environment variable (`ANTHROPIC_API_KEY` / `OPENAI_API_KEY`), else error at
first call. Keys are never written to disk by this module. **Possible core
need:** an `env(name)` builtin if gBASIC lacks environment access — a
one-liner, and useful far beyond this library; verified before Phase 1.

---

## 3. Calls

```basic
text = llm.ask(m, system, prompt)          ' the 90% case -> string

r = llm.chat(m, system, messages)          ' full form
' messages: [ {role:"user", content:"..."}, {role:"assistant", ...}, ... ]
' r: { text, usage: {input, output, cache_read, cache_write}, stop_reason, model, raw }
'    plus `cost` when the handle has prices (§11)
```

**The request and the answer apart from the send** (2026-12-05,
docs/compatibility_1_0.md §5.2 question 34): `chat` sends through `webclient`,
which blocks, so a window froze and a server worker stalled for a model
request, and two applications copied this file's request building to send over
`http`. Now there is one copy:

```basic
h = http.start(llm.request(m, system, messages))   ' { method, url, headers, body, timeout }
' ... when the http watch says it finished ...
out = llm.answer(m, { status: h.poll().status, body: h.read().body })
```

`llm.answer` answers exactly what `chat` does (`chat` is built on it), and
refuses a status other than 200, naming it and what the provider said, with
the same `error.details` as `chat`'s raise (§4). Retries
and keyed replay stay `chat`'s, since they are about sending.

- Conversation state is the caller's message list — the module is stateless,
  matching how the API actually works and how the project already thinks
  about context (`anthropic_api` patterns): resend history each call.
- `usage` is always populated when the provider reports it, so cost tracking
  is a fold over response records — no hidden ledger in the module
  (`llm.add_usage` is the fold, `llm.cost` the price; §11).
- `raw` carries the decoded provider response for anything the common shape
  omits; the common shape is the contract, `raw` is the escape hatch.

### Structured output

```basic
rec = llm.ask_json(m, system, prompt)      ' -> record/list, or unknown
```

Owns the sloppiness handling (this settles the open question recorded in
`edgar_design.md`): strip markdown fences, attempt `decode`; on failure, issue
**one** corrective retry ("your previous reply was not valid JSON; reply with
only the JSON"), then return `unknown`. Local models are the sloppy ones and
also the cheap ones, so one retry is proportionate. Callers wanting schema
*validation* check fields themselves — `unknown`-on-missing-field is already
idiomatic via dynamic record reads.

---

## 4. Failure policy

Two failure classes, handled differently on principle:

- **Transport / provider failures raise** (structured error, source `llm`):
  connection refused, timeout, auth rejection, and 429/5xx *after* the retry
  budget. Retries: automatic on 429 and 5xx with exponential backoff
  (1s, 2s, 4s…, capped, honoring `Retry-After` when present), budget from
  `m.retries` (default 3). These are environment problems; `on error` is the
  right tool. A refused request's raise carries **what the provider said**
  (2026-12-07, Studio: "Your credit balance is too low" had been dropped, and
  an account that cannot pay, a key refused and a request malformed are all a
  400 or 401): the message ends with the provider's reason, and
  `error.details` holds `status`, `reason` (Anthropic's and OpenAI's
  `error.message`, Ollama's `error`, else the body's first 300 characters),
  `kind` (the provider's `error.type`, or empty) and `body` as it came.
- **Model-output problems return `unknown`** (bad JSON after the corrective
  retry, empty completion). These are data problems; NA-policy is the right
  tool, consistent with the statistics library.

---

## 5. Economics note (why `local` is a first-class constructor)

Panel-style workloads (N analysts × many filings) are volume work. The
intended shape — and the reason `mdna.bas` takes a model handle *per
panelist* — is free local models (Ollama/vLLM on the 3090) for the volume
passes and a paid frontier model as the referee. The module makes that a
configuration choice, not an architecture choice.

---

## 6. Non-goals (v1)

- **Token streaming** — analysis workloads read complete responses; also
  depends on `webclient` streaming support. Revisit if an interactive
  customer appears.
- ~~**Tool use / function calling**~~ — **SHIPPED (NAP-13)**, see §9.
- **Images / documents in requests** — deferred.
- ~~**Embeddings**~~ — **SHIPPED (2026-09-07)**, see §10.3. Batch is the
  primitive, and the ordering trap is the reason it needed a suite.
- Prompt caching, batch APIs, provider-side JSON mode flags — later
  optimizations behind the same call surface.

---

## 7. Open questions

1. Whether `ask_json`'s corrective retry should count against `m.retries`
   or be its own single-shot budget (leaning: separate, always exactly one).
2. Timeout default — panels over large MD&A sections on local hardware can
   legitimately run minutes; proposal: 120s default, per-handle field.
3. Whether provider-side structured-output modes (Anthropic/OpenAI JSON
   modes) should be used when available under the same `ask_json` surface
   (leaning: yes, transparently — the contract is the returned record, not
   the mechanism).

---

## 8. Roadmap

Testing note: unit goldens run against **recorded fixtures** (request records
in, canned responses out — the adapter layer is pure functions over records,
so it tests without a network). One live smoke script per provider format is
kept in `examples/` and run manually, never in CI.

### Phase 1 — Core
Both adapters; `anthropic`/`openai`/`local` constructors; `ask`/`chat`;
usage extraction; failure policy + backoff. Verified against fixture goldens
plus a manual live smoke on Ollama (free) and Anthropic.

### Phase 2 — Structured output
`ask_json` with fence-stripping and the corrective retry; `mdna.bas` verdict
decoding is the acceptance case.

### Phase 3 — (as earned)
~~Embeddings~~ (shipped, §10.3); provider JSON modes; streaming if a
customer appears; then
graduation of anything the finance panel proves generally useful (e.g. a
generic N-models-one-referee helper, *if* a second panel-shaped customer
ever exists — until then it stays in `mdna.bas`).

---

## 9. Tool / function calling (NAP-13, shipped)

A tool is a gBASIC function the model may ask you to run. Both wire formats are
normalized to one internal shape, so programs never see provider field names.

### Public API

| Call | Purpose |
| --- | --- |
| `llm.tool(name, description, schema, fn)` | Build a tool definition (validates). |
| `llm.tool_error(message)` | Build the failure record a tool returns. |
| `llm.with_tools(m, tools)` | Attach the registry; raises on duplicate/invalid. |
| `llm.with_trace(m, parent)` | Record a span per call under that parent span (§12); `nothing` stops recording. |
| `llm.with_max_tool_rounds(m, n)` | Cap tool-executing rounds (default 8). |
| `llm.run_tools(m, system, messages)` | Automatic loop → final response. |
| `llm.tool_calls(response)` | Normalized calls on a response (possibly `[]`). |
| `llm.execute_tools(m, calls)` | Run calls → normalized results. |
| `llm.append_tool_results(m, messages, response, results)` | Next message list. |

`chat`/`ask`/`ask_json` are unchanged; `chat` simply gains a `tool_calls` field.
Use `run_tools` for the automatic loop, or `chat` + the last three calls to drive
it manually.

### Normalized representation

```
tool definition : { name, description, schema, fn }
tool call       : { id, name, arguments, error }
tool result     : { id, name, content, is_error }
```

`run_tools` returns the final response plus `rounds` and `messages` (the full
transcript, including tool turns).

### Callable signature

A tool takes exactly ONE argument — a record of decoded arguments:

```basic
function get_customer(args)
    return { id: args.id, name: lookup(args.id) }
end function
```

### Tools must be TOTAL

A tool must RETURN, never `error`. This began as a hard constraint — a library
could not catch a raise from a function it called, so a raising tool aborted the
whole program — and PLAT-ERR (`error_model_design.md`) turned it into an API
rule: the loop *could* now contain a raising tool by arming its dispatch.
Keeping the rule is deliberate. A tool result is data the MODEL reads, so a
failure has to be expressible in that data, and a caught raise would have to be
converted into exactly this shape anyway. Report failure by returning
`llm.tool_error("...")` (a constructor, because `error` is a reserved word and
`{ error: ... }` will not parse). Everything the library *can* check —
arguments, required fields, result serializability — is pre-validated before the
call, matching the `_json_valid`-before-`decode` rule used by `ask_json`.

### Schema

A JSON-Schema-subset record passed through to the provider:

```basic
{ type: "object", properties: { id: { type: "integer" } }, required: ["id"] }
```

Locally checked: `required` presence, and property types `string`, `number`,
`integer`, `boolean`, `array`, `object`. Anything else is accepted unchecked —
this is a practical guard, not a complete JSON Schema validator (the provider
validates too).

### Security

The registry is the sole authority over what is callable. A call naming an
unregistered tool yields a controlled error result; arguments are parsed as JSON
into records and passed as VALUES — never evaluated as gBASIC source, and no
dynamic name lookup occurs. Prose that merely names a tool is not dispatched.

### Provider mapping

| Normalized | anthropic | openai |
| --- | --- | --- |
| definition | `tools[].input_schema` | `tools[].function.parameters` |
| call | `content[].type="tool_use"` (`id`,`name`,`input`) | `message.tool_calls[]` (`id`, `function.arguments` — a JSON *string*) |
| result | user msg, `tool_result` block w/ `tool_use_id`, `is_error` | `{role:"tool", tool_call_id, content}` |

Ids and order are preserved exactly; multiple calls in one turn are executed
sequentially.

### Errors

| Class | Behavior |
| --- | --- |
| network/provider, retries exhausted | raises (existing §4 policy) |
| unknown tool | controlled `is_error` result |
| malformed tool arguments | controlled `is_error` result |
| invalid arguments (missing/typed) | controlled `is_error` result, tool NOT called |
| tool failure (`llm.tool_error`) | controlled `is_error` result |
| unserializable tool result | controlled `is_error` result, pre-checked |
| max tool rounds exceeded | raises |
| tool that RAISES | aborts the program — not containable (see above) |

### JSON on the wire — RESOLVED

The whole wire path now uses **`json_encode`** (strict RFC 8259), never `encode`
(gBASIC's dialect, which spells the empty values `nothing`/`unknown` and is not
valid JSON — see "Three serializers, three jobs" in `docs/reference.md`).

`nothing` therefore serializes as `null` on its own, so the openai assistant
tool-call turn carries `"content": null` exactly as the provider sent it, rather
than having the field dropped to dodge the dialect. The earlier `_json_safe`
workaround is gone. What remains is `_drop_unknown`, whose narrower job is to
remove `unknown` — gBASIC's NA, the one value strict JSON genuinely cannot
express, and which reaches the message path only from `_field` on a key the
provider omitted, so dropping the field is the faithful reading. Tool results are
gated by `json_encodable` and fall back to `null`.

This is PREFLIGHT, not catch: `json_encode` raises on a value it cannot
represent. Containing that is possible since PLAT-ERR, but dropping the unknown
field is not error handling — it is the faithful reading of an absent value, and
it keeps the payload valid rather than merely reporting that it is not.

Every request body the tool path emits is parsed by an independent JSON parser in
`tests/run_json_strict.sh` — gBASIC's own `decode` accepts the dialect and so
cannot prove standards compliance.

### Async / cancellation

`chat`, `ask` and the tool loop BLOCK, exactly as before NAP-13 — the tool
loop adds rounds, not concurrency. A program that must stay responsive sends
`llm.request` over `http` and reads it with `llm.answer` (§3). `llm.bas` creates no threads and no actors. A native GTK application
that must stay responsive should run the conversation the way it already runs any
blocking work (the established actor / main-loop architecture); NAP-13 does not
change that and does not add UI orchestration. There is no cancellation token:
the existing surface has none, and the bounded round cap plus the injectable
transport are the control points. A transport that raises stops the loop
immediately.

---

End of LLM client library design.

---

## 10. The canonical transcript and keyed replay (shipped 2026-09-07)

Step 4 of [the AI reference proposal](gbasic_ai_reference_and_primitives.md).
Two additions, both required before an agent loop can exist, and both testable
entirely offline.

### 10.1 A message is not `{role, content}`

After a tool call the assistant turn carries text **and** one or more tool-call
parts, and the reply carries tool-result parts. Providers shape those
differently — Anthropic nests blocks inside a user turn, OpenAI gives a tool
result its own `tool` role message and puts the call's arguments in a JSON
*string* — so a transcript re-sent in the wrong shape is rejected. Until now the
transcript **was** the provider's shape, which means a conversation built for
one provider cannot be replayed against the other, and anything that builds its
own transcript has to know which provider it is talking to.

The canonical shape is `{ role, parts: [...] }` with three part kinds:

```basic
llm.text("Looking that up.")
llm.tool_call("call_1", "get_balance", { id: 7 })
llm.tool_result("call_1", "42.00", false)

turn = llm.message("assistant", [ llm.text("Looking that up."),
                                  llm.tool_call("call_1", "get_balance", { id: 7 }) ])
```

| Call | What it does |
| --- | --- |
| `llm.text(s)` / `llm.tool_call(id, name, args)` / `llm.tool_result(id, content, is_error)` | part constructors |
| `llm.message(role, parts)` | a canonical message, validated |
| `llm.parts_of(msg)` | the parts — a legacy `{role, content}` message reads as one text part, and a provider-shaped turn (OpenAI `tool_calls` and `role: "tool"`, Anthropic content blocks), as `run_tools` keeps them, reads as its text, calls and results (since 0.11.0, book gap G60); `from_response` gives a call's `args` as the arguments, with `args_error` when they do not parse |
| `llm.text_of(msg)` | the text parts joined |
| `llm.to_wire(m, messages)` | the transcript in the provider's own shape |
| `llm.from_response(m, response)` | the assistant turn from a response, as canonical parts |

**Every part keeps `raw`**, the provider block it was parsed from, because an
assistant turn must be echoed back verbatim for tool-call ids to line up.
`to_wire` uses `raw` when it has one and synthesises otherwise — portable where
it can be, faithful where it must be.

A provider-shaped message passes through `to_wire` untouched, so existing
programs keep working and a transcript can be migrated one message at a time.

### 10.2 Keyed replay

`llm.offline(m, dir)` returns one fixed `<format>_response.json` for **every**
request. That is enough to test a single turn and cannot replay a conversation,
since every turn gets the same answer. Keyed replay is therefore a different
thing rather than a better one, and `tests/run_llm_transcript.sh` asserts the
difference rather than claiming it.

```basic
m = llm.with_volatile(llm.anthropic("claude-x", key), ["system"])
m = llm.replay(m, "tests/fixtures/session")
r = llm.chat(m, system, messages)     ' answered from <key>-<attempt>.json
```

| Call | What it does |
| --- | --- |
| `llm.replay(m, dir)` | answer from recorded fixtures in `dir` |
| `llm.with_volatile(m, paths)` | dotted paths excluded from the key |
| `llm.fingerprint(m, request)` | the key, so an application can name a fixture |
| `llm.canonical_request(m, request)` | the exact text the key hashes |

**The key is a canonical rendering with sorted keys**, so it does not depend on
the order a caller happened to build a record in: two equal requests written
differently must fingerprint the same. It is computed from the *canonical*
request rather than the wire body, so a conversation recorded against one
provider replays against the other — the transcript is what is being
identified, not its encoding.

**Volatile paths** answer the first failure this design hits: a system prompt
that includes today's date never matches a recorded key. `["system"]` removes
it from the key; a path descends records by name and arrays by index, so
`messages.0.content` works too. Declaring a path too broadly is the author
saying they do not care about that field, and the library cannot second-guess
it.

**The occurrence index is the retry attempt**, which answers the second failure:
a retried request must replay the *second* recorded response or retry logic is
untestable. The retry loop already counts attempts, so a fixture is
`<key>-<attempt>.json`. Occurrence is therefore attempts *within* a call, not
calls within a run — a later turn of a conversation carries the earlier turns in
its messages and so already has a different key.

**The hash is only a file name.** It is 32-bit FNV-1a, written here rather than
taken from `crypto` because `crypto` needs libcrypto and this library's whole
test story is offline and dependency-free. A 32-bit key can collide, and a
collision would silently serve another request's answer — so each fixture
records the canonical text it was made from and replay **refuses** when it does
not match. That protects against collisions; it cannot protect against a
volatile path declared too broadly, which is by construction the author's call.

A fixture is a record:

```json
{
  "request": "{messages:[...],model:s11:claude-test,tools:unknown}",
  "status": 200,
  "body": { "content": [ { "type": "text", "text": "Hi there." } ] }
}
```

### 10.3 Embeddings (shipped 2026-09-07)

**Batch is the primitive** and one text is the special case: an embedding API
charges and rate-limits per request, so a chunked document embedded one chunk at
a time is the same work at many times the cost.

```basic
m = llm.with_embed_model(llm.openai("gpt-4o", key), "text-embedding-3-small")
vectors = llm.embed(m, ["first chunk", "second chunk"])
```

Two things it refuses rather than guesses. **An embedding model is a different
model from a chat model**, so `embed` requires `with_embed_model` rather than
reaching for `m.model` and letting the provider answer with an error about a
model that does not do this. And **Anthropic has no embeddings endpoint** —
refused by name, pointing at `llm.openai` or `llm.local`.

**The order is what goes silently wrong.** The API returns a `data` array whose
entries carry an `index`, and nothing in the protocol promises they arrive
sorted. Read positionally, every chunk is paired with another chunk's vector —
and the result still looks like a list of vectors, the store still fills, and
retrieval returns the wrong documents forever. Vectors are placed **by index**,
and the suite feeds a deliberately shuffled response.

`embed` goes through the same transport seam as `chat`, so it replays.

### 10.4 Not built here

`llm.start`/`poll`/`read`/`wait`/`stop`/`release` over the `http` handle
surface. An agent loop can be built and tested without them — `agent.apply`
returns an *action* saying to call the model rather than calling it — so they
follow the step that needs them rather than preceding it.

## 11. Usage, cost and counting tokens (built 2026-11-29)

docs/ai_engineering_gaps.md §2.5 and §2.9, as Matthew ruled them on
2026-11-28: prices are the caller's, a table per model (input, output, cache
read, cache write); with no price a cost is `unknown`, never estimated; the
tokens are the response's own counts, recorded either way; a cost is exact
`money`; the providers' count endpoints first, no vocabulary in the tree.

### 11.1 One usage shape

`r.usage` is `{ input, output, cache_read, cache_write }`, four DISJOINT
counts, each billed at its own rate, so a cost is a sum with no overlap:

| | Anthropic | OpenAI-style |
|---|---|---|
| `input` | `input_tokens` | `prompt_tokens` less `prompt_tokens_details.cached_tokens` |
| `output` | `output_tokens` | `completion_tokens` |
| `cache_read` | `cache_read_input_tokens` | `prompt_tokens_details.cached_tokens` |
| `cache_write` | `cache_creation_input_tokens` | 0 (no priced cache write) |

OpenAI's `prompt_tokens` INCLUDES its cached tokens, so `input` would count
them twice at two prices if taken as it comes. A cache count the response
leaves out is 0 (a local server reports none); a response with no usage at
all gives four `unknown`s, never an estimate.

### 11.2 Prices and cost

```basic
price = { input: {USD}3, output: {USD}15, cache_read: {USD}0.30, cache_write: {USD}3.75 }
c = llm.cost(r.usage, price)          ' money per MILLION tokens -> the call's money
m = llm.with_prices(m, { "claude-opus-5-5": price })   ' each response carries .cost
run = llm.add_usage(run, r.usage)     ' exact sums, field by field
total = llm.cost(run, price)          ' a run priced once
```

- A price is money per million tokens, one currency, from the closed set of
  four kinds; anything else is refused by name (`with_prices` checks every
  price when it is given, not at the first call).
- `cost` is `unknown` when a count is unknown, or when tokens of a kind were
  used that the price does not name: a missing cache price is not free. A
  usage with none of that kind is priced without it.
- **Rounding.** Each count times its price is exact; the sum is divided by a
  million once and rounded half-even to money's resolution, the minor unit
  and four guard digits (a millionth of a dollar). A single cheap call can
  cost less than that: 3 tokens at $0.75 a million is $0.00000225, kept as
  $0.000002. So **price a run from its summed usage** (`add_usage` is exact)
  rather than summing its calls' `cost`, each rounded alone; the test holds
  the two apart (1000 such calls: $0.00225 against $0.002).
- `agent.bas` sums a run's usage with `add_usage`, the cache counts included.

### 11.3 Counting before sending

`llm.count_tokens(m, system, messages)` asks Anthropic's
`/v1/messages/count_tokens` (exact for that model; the handle's tools
included) through the same transport, so `replay` records it, keyed apart
from a chat of the same messages. An OpenAI-style API has no such endpoint,
and the call is refused saying so.

### 11.4 Not built yet

- A calibrated estimate for chunking and fitting (characters a token learned
  from the program's own reported usage, per provider, in place of nlq's
  fixed 2.5) — §2.5's second half.
- Traces: each model call, tool call and retrieval of a run with its time,
  tokens and cost, as data (§2.9's first half). Time is at seconds
  resolution by design, so a latency would need its own clock.

Tests: `tests/run_llm_transcript.sh` tiers cost (tests/llm_cost_test.bas, by
hand) and the oracle (tests/llm/cost_cases.bas priced by Python's decimal
from the text of each case, with a control rounding each kind alone that must
disagree); six perturbations of llm.bas each found, one only after a check
put an unknown on add_usage's first argument.

## 12. Tracing (docs/ai_engineering_gaps.md §2.9, built 2026-12-31)

`llm.with_trace(m, parent)` puts a **span value** on the handle — one from
`trace.begin` or `trace.open` — and from then on `chat` opens a span per call
and answers it as `r.span`, closed, with the token counts and cost as
**metrics**. A handle without a trace takes the path it always took: **no
signature changed, and nothing is paid when nothing is traced.** `nothing`
stops recording on a handle that was.

**The span's failure message is constructed, never the provider's words.**
`trace` bounds a status message to 256 codepoints, but that is a backstop, not
the wall: `llm`'s own `error.message` embeds `reason`, which
`_provider_reason` extracts **from the refused body** and which falls back to
"the start of the body as it came" when it matches nothing — so a provider that
quotes the prompt in its refusal would put the prompt in the message. What
reaches the span is built from the HTTP status alone. `kind` is excluded for
the same reason: it too comes from the provider's own error type.

The provider's words stay in the raise, where a caller wants them. **On a raise
the span rides on the raised record** as `span`, already abandoned, because a
raise is the one path that cannot answer `r.span` — and an unobservable failed
span would defeat the point. `message` and `source` are promoted out of
`error.details` by the runtime, so the re-raise restores them by name; every
other field the raise carried is preserved.

`tests/run_llm_transcript.sh`'s tracing tier holds it, and its control is the
"improvement" somebody would make: passing `error.message` through to the span
must make the absence check fail.
