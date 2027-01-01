' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.

' llm.bas — chat-completion client for gBASIC (llm_design.md §1–§4, WP-LLM-1).
'
' An LLM call is JSON over HTTPS, nothing more, so this is pure gBASIC over the
' webclient module. Two wire formats cover the provider space (§1):
'   - "anthropic" (Messages API)          -> Anthropic
'   - "openai"    (chat completions)      -> OpenAI, vLLM, Ollama, Groq, ...
' Local inference is the openai adapter with base_url pointed at your machine, so
' llm.local() is NOT a third adapter.
'
' STATE MODEL. Like edgar.bas, a model handle is a plain, copyable record; the
' setters (offline / with_transport / with_sleep) return an updated copy. The
' module is stateless — conversation state is the caller's message list (§3).
'
' FAILURE POLICY (§4). Transport/provider failures RAISE (source llm): connection
' refused, timeout, auth rejection, and 429/5xx AFTER the retry budget. Retries
' are automatic on 429/5xx with exponential backoff (1s, 2s, 4s… capped, honoring
' Retry-After when present), budget from m.retries (default 3). Model-output
' problems (empty completion; bad JSON — the latter in WP-LLM-2) return `unknown`.
'
' TESTABILITY. The transport and the backoff sleep are INJECTABLE (with_transport
' / with_sleep) so the retry loop is unit-tested with a failing transport and a
' no-wait sleep — no network, no real waiting. llm.offline(dir) is a fixture
' transport mirroring the edgar seam: it returns {dir}/{format}_response.json.
library llm
    load webclient
    ' Tracing is OPTIONAL at the call site and unconditional as a dependency:
    ' `trace` loads nothing of its own and uses only builtins every build has
    ' (measured on a LIBCRYPTO_AVAILABLE=0 build, 2026-12-31), so loading it
    ' here adds nothing to what `llm` already needs.
    load trace

    ' --- model handles (§2) --------------------------------------------------

    ' A handle carries config only. Tunable fields per §2: temperature,
    ' max_tokens, timeout, retries — plus the injection seams (offline_dir,
    ' transport, sleep_fn) and key sourcing (key, keyless, env_var).
    function _handle(fmt, base_url, model, key, keyless, env_var)
        return {
            format: fmt,
            base_url: base_url,
            model: model,
            key: key,
            keyless: keyless,
            env_var: env_var,
            temperature: 0,
            max_tokens: 1024,
            timeout: 60,
            retries: 3,
            offline_dir: unknown,
            replay_dir: unknown,
            embed_model: unknown,
            volatile: [],
            transport: unknown,
            sleep_fn: unknown,
            tools: unknown,
            max_tool_rounds: 8,
            prices: unknown
        }
    end function

    function anthropic(model, key)
        return _handle("anthropic", "https://api.anthropic.com", model, key, false, "ANTHROPIC_API_KEY")
    end function

    function openai(model, key)
        return _handle("openai", "https://api.openai.com", model, key, false, "OPENAI_API_KEY")
    end function

    ' Local inference (Ollama / vLLM): the openai wire format at your base_url,
    ' no API key. `base_url` is an ORIGIN with no path -- the path is the
    ' adapter's ("/v1/chat/completions"), exactly as for openai() and
    ' anthropic() above -- so Ollama is "http://localhost:11434", NOT
    ' ".../v1", which would put the /v1 in twice. Both llm_design.md and
    ' examples/llm/smoke_ask.bas had the doubled form until 2026-09-19.
    function local(base_url, model)
        return _handle("openai", base_url, model, "", true, "")
    end function

    ' --- config / injection setters (data in, updated copy out) --------------

    function offline(m, dir)
        m.offline_dir = dir
        return m
    end function

    function with_transport(m, fn)
        m.transport = fn
        return m
    end function

    function with_sleep(m, fn)
        m.sleep_fn = fn
        return m
    end function

    ' Attach the tool registry (an array of llm.tool definitions). The registry is
    ' the ONLY authority over what the model may invoke — a tool call naming
    ' anything not in this list is refused, never dispatched dynamically. Raises on
    ' a malformed registry or duplicate tool name (a program bug, caught at
    ' configuration time rather than mid-conversation).
    ' --- tracing (docs/ai_engineering_gaps.md §2.9) -------------------------
    ' THE PARENT RIDES ON THE HANDLE and the span comes back on the answer, so
    ' no signature changes and nothing is paid when no trace is carried: a
    ' handle without `trace` takes the path it always took.
    '
    ' `parent` is a span value from `trace.begin` or `trace.open` -- passed, not
    ' named, because gBASIC has no ambient anything and `trace` is explicit by
    ' construction. Pass `nothing` to stop recording on a handle that was.
    function with_trace(m, parent)
        out = m
        if is_nothing(parent) then
            if has(out, "trace") then
                out.trace = nothing
            end if
            return out
        end if
        if not is_record(parent) or not has(parent, "span_id") then
            error "llm: with_trace takes a span from trace.begin or trace.open, and this was " + type(parent)
        end if
        out.trace = parent
        return out
    end function

    ' WHAT A SPAN MAY SAY ABOUT A REQUEST: the allowlisted metadata of
    ' `trace.attribute_keys()` and nothing else. The model and the wire format
    ' are facts about OUR request, not text a provider handed back.
    function _span_attributes(m)
        return { model: m.model, provider: m.format }
    end function

    ' Token counts and cost are METRICS, never attributes, and are summed on
    ' rollup. An unknown count is left out rather than written as zero: a
    ' provider that reported nothing is not a provider that reported none.
    function _span_metrics(out)
        metrics = {}
        if is_record(out) then
            if has(out, "usage") then
                u = out.usage
                if is_record(u) then
                    metrics = _metric_from(metrics, "input_tokens", u, "input")
                    metrics = _metric_from(metrics, "output_tokens", u, "output")
                    metrics = _metric_from(metrics, "cache_read", u, "cache_read")
                    metrics = _metric_from(metrics, "cache_write", u, "cache_write")
                end if
            end if
            if has(out, "cost") then
                if not is_unknown(out.cost) and not is_nothing(out.cost) then
                    metrics.cost = out.cost
                end if
            end if
        end if
        return metrics
    end function

    function _metric_from(metrics, name, u, field)
        out = metrics
        if has(u, field) then
            v = u[field]
            if is_number(v) then
                out[name] = v
            end if
        end if
        return out
    end function

    ' THE SPAN'S MESSAGE IS CONSTRUCTED, NEVER THE PROVIDER'S WORDS. `trace`
    ' bounds a status message to 256 codepoints as a backstop, but the bound is
    ' not the wall: llm's own `error.message` embeds `reason`, which
    ' `_provider_reason` extracts FROM THE REFUSED BODY -- and when it matches
    ' nothing it falls back to "the start of the body as it came". So a
    ' provider that quotes the prompt in its refusal would put the prompt in
    ' the message. What reaches the span is built from the status alone, a
    ' number we chose to record; the provider's words stay in the raise, where
    ' the caller wants them and where no trace carries them.
    '
    ' `kind` is deliberately NOT included: it too comes from the provider's own
    ' error type, so it is provider-controlled text wearing a tidy name.
    function _span_failure(details)
        if not is_record(details) then
            return "the request failed"
        end if
        if not has(details, "status") then
            return "the request failed"
        end if
        st = details.status
        if not is_number(st) then
            return "the request failed"
        end if
        return "the request failed: HTTP " + string(st)
    end function

    ' The send and the reading, in a FRAME OF THEIR OWN: `on error goto next`
    ' is frame-scoped, so a raise caught where it was armed is recorded and
    ' stepped over rather than raised -- the refusal has to be re-raised by a
    ' caller, which is what `chat` does below.
    function _traced_attempt(m, system, messages)
        on error goto next
        out = _chat_untraced(m, system, messages)
        if error then
            d = error.details
            msg = error.message
            src = error.source
            error.clear()
            return { ok: false, details: d, message: msg, source: src }
        end if
        return { ok: true, value: out }
    end function

    function with_tools(m, tools)
        if not is_array(tools) then
            error "llm: with_tools expects an array of llm.tool definitions"
        end if
        seen = {}
        for each t in tools
            _check_tool(t)
            dup = has(seen, t.name)
            if dup then
                error "llm: duplicate tool name '" + t.name + "'"
            end if
            seen[t.name] = true
        end for
        m.tools = tools
        return m
    end function

    ' Cap on tool-executing rounds in the automatic loop (llm.run_tools).
    function with_max_tool_rounds(m, n)
        if not is_number(n) then
            error "llm: with_max_tool_rounds expects a number"
        end if
        if n < 1 then
            error "llm: with_max_tool_rounds expects at least 1"
        end if
        m.max_tool_rounds = n
        return m
    end function

    ' --- small NA-safe accessors (missing -> unknown, never raise) -----------

    function _field(rec, key)
        if is_record(rec) then
            return rec[key]
        end if
        return unknown
    end function

    function _at(arr, i)
        if is_array(arr) and i < count(arr) then
            return arr[i]
        end if
        return unknown
    end function

    ' --- key sourcing (§2): arg, else env var, else error at first call ------

    function _resolve_key(m)
        if m.keyless then
            return ""
        end if
        if is_string(m.key) and m.key != "" then
            return m.key
        end if
        ev = env(m.env_var)
        if not is_unknown(ev) and ev != "" then
            return ev
        end if
        error "llm: no API key — pass one to llm." + m.format + "() or set " + m.env_var
    end function

    ' --- adapters: request record -> wire (§1) -------------------------------

    function _endpoint(m)
        if m.format = "anthropic" then
            return m.base_url + "/v1/messages"
        end if
        return m.base_url + "/v1/chat/completions"
    end function

    function _headers(m, key)
        h = {}
        h["content-type"] = "application/json"
        if m.format = "anthropic" then
            h["x-api-key"] = key
            h["anthropic-version"] = "2023-06-01"
        else
            if key != "" then
                h["authorization"] = "Bearer " + key
            end if
        end if
        return h
    end function

    ' Build the wire body (a JSON string). Anthropic carries `system` as a
    ' top-level field; openai carries it as a leading system message. A blank
    ' system is omitted. Field insertion order is fixed so the wire is
    ' deterministic (encode preserves it) — the adapter request golden.
    function _build_body(m, system, messages)
        if m.format = "anthropic" then
            b = {}
            b.model = m.model
            b.max_tokens = m.max_tokens
            b.temperature = m.temperature
            if is_string(system) and system != "" then
                b.system = system
            end if
            b.messages = to_wire(m, messages)
            if is_array(m.tools) then
                b.tools = _tools_wire(m, m.tools)
            end if
            return json_encode(b)
        end if
        ' openai: system is the first message
        msgs = []
        if is_string(system) and system != "" then
            append(msgs, { role: "system", content: system })
        end if
        for each mm in to_wire(m, messages)
            append(msgs, mm)
        end for
        b = {}
        b.model = m.model
        b.temperature = m.temperature
        b.max_tokens = m.max_tokens
        b.messages = msgs
        if is_array(m.tools) then
            b.tools = _tools_wire(m, m.tools)
        end if
        return json_encode(b)
    end function

    ' --- adapters: wire -> response record (§3) ------------------------------
    ' Common shape: { text, usage: {input, output}, stop_reason, model, raw }.
    ' Missing pieces degrade to `unknown` (NA policy), never raise.

    function _anthropic_text(content)
        if not is_array(content) then
            return unknown
        end if
        s = ""
        for each block in content
            if _field(block, "type") = "text" then
                s = s + _field(block, "text")
            end if
        end for
        return s
    end function

    function _extract(m, resp)
        d = decode(resp.body)
        out = {}
        out.raw = d
        out.model = _field(d, "model")
        if m.format = "anthropic" then
            out.text = _anthropic_text(_field(d, "content"))
            out.usage = _usage_of(m, _field(d, "usage"))
            out.stop_reason = _field(d, "stop_reason")
        else
            ch0 = _at(_field(d, "choices"), 0)
            out.text = _field(_field(ch0, "message"), "content")
            out.usage = _usage_of(m, _field(d, "usage"))
            out.stop_reason = _field(ch0, "finish_reason")
        end if
        out.tool_calls = _extract_tool_calls(m, d)
        return out
    end function

    ' --- usage: the provider's own counts, one shape (docs/llm_design.md §11) -
    ' { input, output, cache_read, cache_write }: `input` is the tokens billed
    ' at the input rate, so the four are disjoint and each has its own price.
    ' Anthropic reports them so; OpenAI's prompt_tokens INCLUDES its cached
    ' tokens, which are taken out of `input` into `cache_read` (OpenAI writes
    ' no cache at a price, so cache_write is 0). A cache count the response
    ' leaves out is 0; a count the response does not give at all is unknown,
    ' never estimated.
    function _count_or_zero(u, key)
        v = _field(u, key)
        if is_unknown(v) or is_nothing(v) then
            return 0
        end if
        return v
    end function

    function _usage_of(m, u)
        if not is_record(u) then
            return { input: unknown, output: unknown, cache_read: unknown, cache_write: unknown }
        end if
        if m.format = "anthropic" then
            return { input: _field(u, "input_tokens"), output: _field(u, "output_tokens"),
                     cache_read: _count_or_zero(u, "cache_read_input_tokens"),
                     cache_write: _count_or_zero(u, "cache_creation_input_tokens") }
        end if
        cached = _count_or_zero(_field(u, "prompt_tokens_details"), "cached_tokens")
        return { input: _field(u, "prompt_tokens") - cached, output: _field(u, "completion_tokens"),
                 cache_read: cached, cache_write: 0 }
    end function

    ' --- transport (injectable > offline fixture > real http) ----------------

    function _http_transport(m, req)
        resp = webclient.request({ method: "POST", url: req.url, headers: req.headers, body: req.body, timeout: m.timeout })
        return { status: resp.status, headers: resp.headers, body: resp.body }
    end function

    ' Fixture transport mirroring the edgar seam: one response per wire format.
    function _offline_transport(m, req)
        path = m.offline_dir + "/" + m.format + "_response.json"
        pref{file}= path
        if not exists(pref) then
            error "llm: offline fixture missing (expected " + path + ")"
        end if
        return { status: 200, headers: {}, body: join(read_lines(pref), "\n") }
    end function

    function _transport_call(m, req)
        if not is_unknown(m.transport) then
            fn = m.transport
            return fn(m, req)
        end if
        ' Keyed replay before the single-fixture seam: a program that declared
        ' both meant the specific one.
        if not is_unknown(m.replay_dir) then
            return _replay_transport(m, req)
        end if
        if not is_unknown(m.offline_dir) then
            return _offline_transport(m, req)
        end if
        return _http_transport(m, req)
    end function

    function _sleep_call(m, seconds)
        if not is_unknown(m.sleep_fn) then
            fn = m.sleep_fn
            fn(seconds)
        else
            sleep(seconds)
        end if
    end function

    ' WHAT THE PROVIDER SAID WAS WRONG, from a refused request's body: a
    ' request the account cannot pay for, a key refused and a request malformed
    ' are all a 400 or 401, told apart only by these words (Studio, 2026-12-07,
    ' when "Your credit balance is too low" was dropped). Anthropic's and
    ' OpenAI's { error: { type, message } }, Ollama's { error: "..." }, else
    ' the start of the body as it came.
    function _provider_reason(body)
        r = { reason: "", kind: "" }
        if is_unknown(body) or is_nothing(body) then
            return r
        end if
        text = trim(string(body))
        d = try_decode(text)
        if d.ok and type(d.value) = "record" and has(d.value, "error") then
            e = d.value.error
            if type(e) = "record" then
                if has(e, "message") then
                    r.reason = string(e.message)
                end if
                if has(e, "type") then
                    r.kind = string(e.type)
                end if
            else if type(e) = "string" then
                r.reason = e
            end if
        end if
        if r.reason = "" then
            r.reason = left(text, 300)
        end if
        return r
    end function

    ' --- retry / backoff (§4) ------------------------------------------------

    function _is_digits(s)
        if len(s) = 0 then
            return false
        end if
        i = 0
        while i < len(s)
            c = mid(s, i, 1)
            if c < "0" or c > "9" then
                return false
            end if
            i = i + 1
        end while
        return true
    end function

    ' Retry-After (seconds) if the server sent an integer one, else unknown.
    function _retry_after(resp)
        h = resp.headers
        if not is_record(h) then
            return unknown
        end if
        v = h["Retry-After"]
        if is_unknown(v) then
            v = h["retry-after"]
        end if
        if not is_string(v) then
            return unknown
        end if
        if not _is_digits(v) then
            return unknown
        end if
        return number(v)
    end function

    ' Backoff seconds for a given attempt: Retry-After if present, else
    ' exponential 1,2,4,… capped at 30.
    function _backoff_delay(attempt, resp)
        ra = _retry_after(resp)
        if not is_unknown(ra) then
            return ra
        end if
        d = 1
        i = 0
        while i < attempt
            d = d * 2
            i = i + 1
        end while
        if d > 30 then
            d = 30
        end if
        return d
    end function

    ' Perform the request with the retry budget. 200 -> the response; 429/5xx ->
    ' backoff + retry while attempts remain; anything else, or budget exhausted,
    ' raises (§4). m.retries backoffs, then raise.
    function _send(m, endpoint, headers, body, fp, canon)
        attempt = 0
        result = unknown
        done = false
        while not done
            ' `fingerprint` and `canonical` ride along for the replay seam and
            ' are visible to a with_transport function too, which is what lets
            ' a caller record fixtures by name.
            req = { url: endpoint, headers: headers, body: body, attempt: attempt,
                    fingerprint: fp, canonical: canon }
            resp = _transport_call(m, req)
            if resp.status = 200 then
                result = resp
                done = true
            else
                retryable = resp.status = 429 or resp.status >= 500
                if retryable and attempt < m.retries then
                    _sleep_call(m, _backoff_delay(attempt, resp))
                    attempt = attempt + 1
                else
                    why = _provider_reason(resp.body)
                    said = ""
                    if why.reason != "" then
                        said = ": " + why.reason
                    end if
                    error { message: "llm: request failed (HTTP " + string(resp.status) + ") after " + string(attempt) + " retries" + said,
                            source: "llm", status: resp.status, reason: why.reason, kind: why.kind, body: resp.body }
                end if
            end if
        end while
        return result
    end function

    ' ================= canonical transcript (proposal §2 item 3) =============
    '
    ' A MESSAGE IS NOT {role, content:string}. After a tool call the assistant
    ' turn carries text AND one or more tool-call parts, and the reply carries
    ' tool-result parts. Providers shape those differently, and a transcript
    ' re-sent in the wrong shape is REJECTED -- so a conversation built for one
    ' provider cannot be replayed against another, and an agent that builds its
    ' own transcript has to know which provider it is talking to.
    '
    ' The canonical shape is { role, parts: [...] } with three part kinds:
    '   { kind: "text",        text }
    '   { kind: "tool_call",   id, name, args }
    '   { kind: "tool_result", id, content, is_error }
    '
    ' EVERY PART KEEPS `raw`, the provider block it was parsed from, because an
    ' assistant turn must be echoed back VERBATIM for tool-call ids to line up.
    ' `to_wire` uses `raw` when it has one and synthesises otherwise, so a
    ' transcript is portable where it can be and faithful where it must be.

    function text(s)
        return { kind: "text", text: s, raw: unknown }
    end function

    function tool_call(id, name, args)
        return { kind: "tool_call", id: id, name: name, args: args, raw: unknown }
    end function

    function tool_result(id, content, is_error)
        return { kind: "tool_result", id: id, content: content,
                 is_error: is_error, raw: unknown }
    end function

    function message(role, parts)
        if not is_string(role) then
            error "llm: a message needs a role"
        end if
        if not is_array(parts) then
            error "llm: message '" + role + "' needs an array of parts (use llm.text, llm.tool_call, llm.tool_result)"
        end if
        for each p in parts
            if not is_record(p) then
                error "llm: every part of message '" + role + "' must be a record"
            end if
            if not has(p, "kind") then
                error "llm: a part of message '" + role + "' has no kind"
            end if
            known = p.kind = "text" or p.kind = "tool_call" or p.kind = "tool_result"
            if not known then
                error "llm: unknown part kind '" + string(p.kind) + "'; use text, tool_call or tool_result"
            end if
        end for
        return { role: role, parts: parts }
    end function

    function _is_canonical(msg)
        if not is_record(msg) then return false
        if not has(msg, "parts") then return false
        return is_array(msg.parts)
    end function

    ' The parts of a message, whichever shape it arrived in. A legacy
    ' { role, content: "..." } message reads as a single text part, so code
    ' written against the canonical shape works on an old transcript.
    '
    ' A PROVIDER-SHAPED TURN READS AS ITS PARTS TOO (book gap G60): run_tools
    ' keeps each turn as the provider sent it, an OpenAI assistant turn with
    ' `tool_calls`, a `role: "tool"` turn per result, Anthropic content blocks,
    ' and this read the first as one text part and the blocks as nothing, so
    ' the tool calls a caller of the loop wanted to show were lost. Each part
    ' keeps `raw`, the provider's own block.
    function parts_of(msg)
        if _is_canonical(msg) then
            return msg.parts
        end if
        if not is_record(msg) then
            return []
        end if
        out = []
        c = _field(msg, "content")
        if _field(msg, "role") = "tool" then
            ' OpenAI: one result per turn, named by the call it answers
            body = c
            if not is_string(body) then
                body = json_encode(c)
            end if
            r = tool_result(_field(msg, "tool_call_id"), body, false)
            r.raw = msg
            return [ r ]
        end if
        if is_string(c) then
            if c != "" then
                append(out, text(c))
            end if
        end if
        if is_array(c) then
            ' Anthropic: content blocks
            for each b in c
                t = _field(b, "type")
                if t = "text" then
                    append(out, { kind: "text", text: _field(b, "text"), raw: b })
                end if
                if t = "tool_use" then
                    append(out, { kind: "tool_call", id: _field(b, "id"), name: _field(b, "name"),
                                  args: _field(b, "input"), raw: b })
                end if
                if t = "tool_result" then
                    rc = _field(b, "content")
                    if is_array(rc) then
                        joined = ""
                        for each rb in rc
                            if _field(rb, "type") = "text" then
                                joined = joined + _field(rb, "text")
                            end if
                        end for
                        rc = joined
                    end if
                    append(out, { kind: "tool_result", id: _field(b, "tool_use_id"), content: rc,
                                  is_error: _field(b, "is_error") = true, raw: b })
                end if
            end for
        end if
        tc = _field(msg, "tool_calls")
        if is_array(tc) then
            ' OpenAI: an assistant turn's calls
            for each call in tc
                fn = _field(call, "function")
                a = _call_args(_field(fn, "arguments"))
                part = { kind: "tool_call", id: _field(call, "id"), name: _field(fn, "name"),
                         args: {}, raw: call }
                if a.ok then
                    part.args = a.value
                else
                    part.args_error = a.message
                end if
                append(out, part)
            end for
        end if
        return out
    end function

    function text_of(msg)
        out = ""
        for each p in parts_of(msg)
            if p.kind = "text" then
                out = out + p.text
            end if
        end for
        return out
    end function

    ' ---- canonical -> provider ---------------------------------------------

    function _wire_part_anthropic(p)
        if is_record(p.raw) then
            return p.raw
        end if
        if p.kind = "text" then
            return { type: "text", text: p.text }
        end if
        if p.kind = "tool_call" then
            return { type: "tool_use", id: p.id, name: p.name, input: p.args }
        end if
        b = {}
        b["type"] = "tool_result"
        b["tool_use_id"] = p.id
        b["content"] = p.content
        if p.is_error then
            b["is_error"] = true
        end if
        return b
    end function

    function _wire_message_anthropic(msg)
        blocks = []
        for each p in parts_of(msg)
            append(blocks, _wire_part_anthropic(p))
        end for
        return { role: msg.role, content: blocks }
    end function

    ' OpenAI splits one canonical turn into SEVERAL wire messages: tool results
    ' are their own `tool` role, not blocks inside a user turn. That asymmetry
    ' is the reason a transcript cannot simply be handed to either provider.
    function _wire_messages_openai(msg)
        out = []
        said = ""
        calls = []
        for each p in parts_of(msg)
            if p.kind = "text" then
                said = said + p.text
            end if
            if p.kind = "tool_call" then
                if is_record(p.raw) then
                    append(calls, p.raw)
                else
                    f = {}
                    f["name"] = p.name
                    f["arguments"] = json_encode(p.args)
                    append(calls, { id: p.id, type: "function", function: f })
                end if
            end if
            if p.kind = "tool_result" then
                r = {}
                r["role"] = "tool"
                r["tool_call_id"] = p.id
                r["content"] = p.content
                append(out, r)
            end if
        end for
        made_a_turn = said != "" or count(calls) > 0
        if made_a_turn then
            head = {}
            head["role"] = msg.role
            head["content"] = said
            if count(calls) > 0 then
                head["tool_calls"] = calls
            end if
            ' The assistant turn precedes its own results, which is the order
            ' both providers require and the order a reader expects.
            joined = [ head ]
            for each r in out
                append(joined, r)
            end for
            return joined
        end if
        return out
    end function

    ' A canonical transcript in the provider's own shape. A message that is
    ' already provider-shaped passes through untouched, so an existing program
    ' keeps working and a mixed transcript is legal while one is migrated.
    function to_wire(m, messages)
        out = []
        for each msg in messages
            if not _is_canonical(msg) then
                append(out, msg)
            else
                if m.format = "anthropic" then
                    append(out, _wire_message_anthropic(msg))
                else
                    for each w in _wire_messages_openai(msg)
                        append(out, w)
                    end for
                end if
            end if
        end for
        return out
    end function

    ' ---- provider -> canonical ---------------------------------------------

    ' The assistant turn from a response, as canonical parts. Every part keeps
    ' the provider block it came from, so re-sending is byte-faithful.
    function from_response(m, response)
        parts = []
        d = response.raw
        if m.format = "anthropic" then
            content = _field(d, "content")
            if is_array(content) then
                for each b in content
                    t = _field(b, "type")
                    if t = "text" then
                        parts = append(parts, { kind: "text", text: _field(b, "text"), raw: b })
                    end if
                    if t = "tool_use" then
                        parts = append(parts, { kind: "tool_call", id: _field(b, "id"),
                                                name: _field(b, "name"),
                                                args: _field(b, "input"), raw: b })
                    end if
                end for
            end if
            return { role: "assistant", parts: parts }
        end if
        msg = _field(_at(_field(d, "choices"), 0), "message")
        c = _field(msg, "content")
        if is_string(c) then
            if c != "" then
                parts = append(parts, { kind: "text", text: c, raw: unknown })
            end if
        end if
        tc = _field(msg, "tool_calls")
        if is_array(tc) then
            for each call in tc
                fn = _field(call, "function")
                ' THE ARGUMENTS, NOT THE DECODE'S RESULT (book gap G60): `args`
                ' was `{ ok: true, value: {...} }`, and `to_wire` would send
                ' that record as the call's input. A refusal is kept beside.
                a = _call_args(_field(fn, "arguments"))
                part = { kind: "tool_call", id: _field(call, "id"),
                         name: _field(fn, "name"), args: {}, raw: call }
                if a.ok then
                    part.args = a.value
                else
                    part.args_error = a.message
                end if
                parts = append(parts, part)
            end for
        end if
        return { role: "assistant", parts: parts }
    end function

    ' ================= embeddings (proposal §2 item 12) ======================
    '
    ' BATCH IS THE PRIMITIVE and one text is the special case: an embedding API
    ' charges and rate-limits per request, so a chunked document embedded one
    ' chunk at a time is the same work at many times the cost. `embed` takes an
    ' array and returns an array.
    '
    ' AN EMBEDDING MODEL IS A DIFFERENT MODEL FROM A CHAT MODEL, which is the
    ' fact this surface most often meets: `text-embedding-3-small` is not
    ' `gpt-4o`. So `embed` refuses rather than reaching for `m.model`, where the
    ' provider would answer with an error about a model that does not do this.

    function with_embed_model(m, name)
        if not is_string(name) then
            error "llm: with_embed_model expects a model name"
        end if
        m.embed_model = name
        return m
    end function

    function _embed_endpoint(m)
        return m.base_url + "/v1/embeddings"
    end function

    ' The vectors for `texts`, in the SAME ORDER.
    '
    ' THE ORDER IS THE THING THAT GOES SILENTLY WRONG. The API returns a `data`
    ' array whose entries carry an `index`, and nothing in the protocol promises
    ' they arrive sorted. Reading them positionally pairs every chunk with
    ' another chunk's vector -- and the result still looks like a list of
    ' vectors, the store still fills, and retrieval simply returns the wrong
    ' documents forever. So they are placed BY INDEX, and the suite feeds a
    ' deliberately shuffled response.
    function embed(m, texts)
        if not is_array(texts) then
            error "llm: embed expects an array of texts (batch is the primitive; one text is [text])"
        end if
        if count(texts) = 0 then
            error "llm: embed was given nothing to embed"
        end if
        for each t in texts
            if not is_string(t) then
                error "llm: embed expects strings"
            end if
        end for
        if m.format = "anthropic" then
            error "llm: Anthropic has no embeddings endpoint; use llm.openai or llm.local (an OpenAI-compatible server) for embeddings"
        end if
        if is_unknown(m.embed_model) then
            error "llm: embed needs an embedding model -- it is a different model from the chat one (llm.with_embed_model(m, \"text-embedding-3-small\"))"
        end if
        key = _resolve_key(m)
        body = json_encode({ model: m.embed_model, input: texts })
        request = { model: m.embed_model, input: texts }
        canon = canonical_request(m, request)
        resp = _send(m, _embed_endpoint(m), _headers(m, key), body, _fnv1a(canon), canon)
        parsed = _parse_or_unknown(resp.body)
        if is_unknown(parsed) then
            error "llm: the embeddings response was not JSON"
        end if
        data = _field(parsed, "data")
        if not is_array(data) then
            error "llm: the embeddings response carried no data array"
        end if
        if count(data) != count(texts) then
            error "llm: asked for " + string(count(texts)) + " embeddings and got " + string(count(data))
        end if
        ' Placed by the index the provider gave, not by arrival order.
        out = []
        for each t in texts
            append(out, unknown)
        end for
        for each row in data
            i = _field(row, "index")
            v = _field(row, "embedding")
            if not is_number(i) then
                error "llm: an embeddings row carried no index, so its text cannot be identified"
            end if
            if i < 0 or i >= count(texts) then
                error "llm: an embeddings row claims index " + string(i) + ", outside the batch"
            end if
            if not is_array(v) then
                error "llm: the embedding at index " + string(i) + " is not an array"
            end if
            out[i] = v
        end for
        for each v in out
            if is_unknown(v) then
                error "llm: the provider returned no embedding for one of the texts"
            end if
        end for
        return out
    end function

    ' ================= keyed replay (proposal §2 item 4) ====================
    '
    ' `llm.offline(m, dir)` returns ONE fixed file for EVERY request, so it can
    ' test a single turn and cannot replay a conversation: every turn gets the
    ' same answer. Keyed replay is therefore a different thing rather than a
    ' better one.
    '
    ' THE KEY IS A CANONICAL RENDERING WITH SORTED KEYS, so it does not depend
    ' on the order a caller happened to build a record in -- two equal requests
    ' written differently must fingerprint the same, which the suite asserts.
    '
    ' THE HASH IS ONLY A FILE NAME. A 32-bit hash collides, and a collision
    ' would silently replay another request's answer -- so the fixture records
    ' the canonical text it was made from and replay REFUSES when it does not
    ' match. (That protects against collisions; it cannot protect against a
    ' volatile path declared too broadly, which is the author saying they do
    ' not care about that field.)

    function _sorted_keys(r)
        ks = []
        for each k in keys(r)
            append(ks, k)
        end for
        return sort(ks)
    end function

    ' A deterministic rendering of any value, records emitted with their keys
    ' SORTED. Not JSON: it exists to be hashed and compared, and being
    ' unambiguous matters more than being parseable.
    function _canonical(v)
        if is_record(v) then
            out = "{"
            first = true
            for each k in _sorted_keys(v)
                ' `raw` IS EXCLUDED, and it is the one name treated specially.
                ' It holds the provider block a part was parsed from -- a
                ' transport echo kept so an assistant turn can be re-sent
                ' verbatim, not content. Including it would make turn two's key
                ' depend on turn one's exact response BYTES, so a fixture could
                ' only be recorded as a chain and could never replay against a
                ' different provider, which is the property `canonical` exists
                ' to give.
                if k != "raw" then
                    if not first then
                        out = out + ","
                    end if
                    out = out + k + ":" + _canonical(v[k])
                    first = false
                end if
            end for
            return out + "}"
        end if
        if is_array(v) then
            out = "["
            i = 0
            while i < count(v)
                if i > 0 then
                    out = out + ","
                end if
                out = out + _canonical(v[i])
                i = i + 1
            end while
            return out + "]"
        end if
        if is_string(v) then
            return "s" + string(len(v)) + ":" + v
        end if
        if is_nothing(v) then return "nothing"
        if is_unknown(v) then return "unknown"
        return string(v)
    end function

    ' Remove the value at a dotted path. Segments descend records by name and
    ' arrays by index, so both `system` and `messages.0.content` work.
    function _strip_path(v, path)
        segs = split(path, ".")
        return _strip_segs(v, segs, 0)
    end function

    function _strip_segs(v, segs, i)
        if i >= count(segs) then
            return unknown
        end if
        seg = segs[i]
        last = i = count(segs) - 1
        if is_record(v) then
            if not has(v, seg) then
                return v
            end if
            out = {}
            for each k in keys(v)
                if k = seg then
                    if not last then
                        out[k] = _strip_segs(v[k], segs, i + 1)
                    end if
                else
                    out[k] = v[k]
                end if
            end for
            return out
        end if
        if is_array(v) then
            idx = number(seg)
            if is_unknown(idx) then
                return v
            end if
            out = []
            j = 0
            while j < count(v)
                if j = idx then
                    if not last then
                        append(out, _strip_segs(v[j], segs, i + 1))
                    end if
                else
                    append(out, v[j])
                end if
                j = j + 1
            end while
            return out
        end if
        return v
    end function

    ' FNV-1a, 32-bit, in hex. Written here rather than taken from `crypto`
    ' because `crypto` needs libcrypto and this library's whole test story is
    ' offline and dependency-free. It names a file; correctness comes from the
    ' recorded canonical text, which replay verifies.
    function _fnv1a(s)
        h = 2166136261
        i = 0
        n = len(s)
        while i < n
            h = h + 0
            b = byte_at(s, i)
            ' `bxor` IS A BUILTIN, and this library was doing it by hand:
            ' a 32-iteration interpreted loop PER CHARACTER of every
            ' request, paid whether or not anything replays (DOGFOOD 40).
            h = bxor(h, b)
            h = _mul32(h, 16777619)
            i = i + 1
        end while
        return _hex8(h)
    end function


    function _mul32(a, b)
        ' Split so the product never exceeds a double's exact integer range.
        lo = a - floor(a / 65536) * 65536
        hi = floor(a / 65536)
        p = lo * b + (hi * b - floor(hi * b / 65536) * 65536) * 65536
        return p - floor(p / 4294967296) * 4294967296
    end function

    function _hex8(n)
        digits = "0123456789abcdef"
        out = ""
        i = 0
        v = n
        while i < 8
            d = v - floor(v / 16) * 16
            out = mid(digits, d, 1) + out
            v = floor(v / 16)
            i = i + 1
        end while
        return out
    end function

    ' The canonical text a request hashes to, with volatile paths removed.
    function canonical_request(m, request)
        stripped = request
        if is_array(m.volatile) then
            for each path in m.volatile
                stripped = _strip_path(stripped, path)
            end for
        end if
        return _canonical(stripped)
    end function

    ' The replay key for a request. Public so an application can print it and
    ' name a fixture, and override the key if it needs to.
    function fingerprint(m, request)
        return _fnv1a(canonical_request(m, request))
    end function

    ' Paths whose values are excluded from the key. The named failure is a
    ' system prompt carrying today's date, which otherwise never matches.
    function with_volatile(m, paths)
        if not is_array(paths) then
            error "llm: with_volatile expects an array of dotted paths"
        end if
        for each p in paths
            if not is_string(p) then
                error "llm: every volatile path must be a string"
            end if
        end for
        m.volatile = paths
        return m
    end function

    function replay(m, dir)
        m.replay_dir = dir
        return m
    end function

    ' `<key>-<attempt>.json`. THE ATTEMPT IS THE OCCURRENCE INDEX, and it comes
    ' from the retry loop that already counts it -- which is exactly the second
    ' failure the design names: a retried request must replay the SECOND
    ' recorded response or retry logic is untestable. Occurrence is therefore
    ' attempts WITHIN a call, not calls within a run; a later turn of a
    ' conversation carries the earlier turns in its messages and so has a
    ' different key already.
    function _replay_transport(m, req)
        base = m.replay_dir + "/" + req.fingerprint + "-" + string(req.attempt)
        pref{file}= base + ".json"
        if not exists(pref) then
            error "llm: no recorded response for " + req.fingerprint + " attempt " + string(req.attempt) + " (expected " + base + ".json); llm.fingerprint names the file"
        end if
        recorded = decode(join(read_lines(pref), "\n"))
        if not is_record(recorded) then
            error "llm: recorded response " + base + ".json is not a record"
        end if
        ' The recorded canonical text is what makes a hash collision LOUD. A
        ' 32-bit key can collide; two different requests must not silently
        ' share an answer.
        if has(recorded, "request") then
            if recorded.request != req.canonical then
                error "llm: fixture " + base + ".json was recorded for a different request (same key, different content -- a hash collision, or the fixture is stale)"
            end if
        end if
        st = 200
        if has(recorded, "status") then
            st = recorded.status
        end if
        return { status: st, headers: {}, body: json_encode(recorded.body) }
    end function

    ' --- calls (§3) ----------------------------------------------------------

    ' Full form: system prompt + explicit message list. Returns the common
    ' response record { text, usage: {input, output}, stop_reason, model, raw }.
    ' Instrumented when the handle carries a trace, and otherwise exactly the
    ' call it always was -- one branch, at the top, so the untraced path pays
    ' nothing and cannot drift from the traced one: they are the same function
    ' underneath.
    function chat(m, system, messages)
        if not has(m, "trace") then
            return _chat_untraced(m, system, messages)
        end if
        if is_nothing(m.trace) then
            return _chat_untraced(m, system, messages)
        end if
        s = trace.open(m.trace, "llm.chat", { kind: "client",
                                              attributes: _span_attributes(m) })
        got = _traced_attempt(m, system, messages)
        if not got.ok then
            ' ABANDONED WITH A CONSTRUCTED MESSAGE, then re-raised with every
            ' field it came with -- `message` and `source` are promoted out of
            ' `error.details`, so they are put back by name, and the span rides
            ' along so a caller can record the failure rather than lose it. A
            ' raise is the one path where `r.span` cannot be answered.
            ended = trace.abandon(s, _span_failure(got.details))
            raised = got.details
            if not is_record(raised) then
                raised = { }
            end if
            raised.message = got.message
            raised.source = got.source
            raised.span = ended
            error raised
        end if
        out = got.value
        out.span = trace.close(s, { status: "ok", metrics: _span_metrics(out) })
        return out
    end function

    function _chat_untraced(m, system, messages)
        key = _resolve_key(m)
        endpoint = _endpoint(m)
        headers = _headers(m, key)
        body = _build_body(m, system, messages)
        ' The key is computed from the CANONICAL request, not the wire body, so
        ' a conversation recorded against one provider replays against the
        ' other -- the transcript is the thing being identified, not the
        ' encoding of it.
        request = { model: m.model, system: system, messages: messages, tools: m.tools }
        canon = canonical_request(m, request)
        resp = _send(m, endpoint, headers, body, _fnv1a(canon), canon)
        return answer(m, resp)
    end function

    ' --- the request and the answer, apart from the send -------------------
    ' (docs/compatibility_1_0.md §5.2 question 34, scifi-writer's and
    ' gProperties' ask.) `chat` sends through webclient, which blocks: under
    ' ui.run() the window froze for a model request, and in a server handler
    ' the worker did, so each app copied this file's request building to send
    ' over `http`. These two are that building and that reading, so there is
    ' one copy:
    '
    '     h = http.start(llm.request(m, system, messages))
    '     ...when the http watch says it finished...
    '     out = llm.answer(m, { status: h.poll().status, body: h.read().body })
    '
    ' Retries and replay stay `chat`'s: they are about sending.

    ' The HTTP request `chat` would send, as a record http.start and
    ' webclient.request both take.
    function request(m, system, messages)
        return { method: "POST", url: _endpoint(m), headers: _headers(m, _resolve_key(m)),
                 body: _build_body(m, system, messages), timeout: m.timeout }
    end function

    ' What `chat` answers, read from the response that came back: a record
    ' with `status` and `body` (webclient's response is one as it stands).
    ' Anything but 200 is refused, naming the status and the start of the
    ' body, which is where a provider says what was wrong.
    function answer(m, response)
        if not is_record(response) or not has(response, "status") or not has(response, "body") then
            error "llm.answer: the response is a record with `status` and `body`, as webclient.request answers or { status: h.poll().status, body: h.read().body } from http"
        end if
        if response.status != 200 then
            why = _provider_reason(response.body)
            error { message: "llm.answer: the model answered HTTP " + string(response.status) + ": " + why.reason,
                    source: "llm", status: response.status, reason: why.reason, kind: why.kind, body: response.body }
        end if
        out = _extract(m, response)
        if is_record(m.prices) then
            out.cost = cost(out.usage, m.prices[m.model])
        end if
        return out
    end function

    ' --- cost (docs/llm_design.md §11; Matthew 2026-11-28: prices are the
    ' caller's, a table per model; no price, no cost -- unknown, never an
    ' estimate; a cost is exact money) ---------------------------------------

    ' A price: money per MILLION tokens for each kind of token, one currency.
    ' Refused, naming the problem, rather than priced wrong.
    function _check_price(price)
        if not is_record(price) then
            error "llm.cost: a price is a record of money per million tokens, such as { input: {USD}3, output: {USD}15 }, not " + type(price)
        end if
        cur = unknown
        for each k in keys(price)
            if not contains(["input", "output", "cache_read", "cache_write"], k) then
                error "llm.cost: unknown price '" + k + "' (the prices are: input, output, cache_read, cache_write)"
            end if
            v = price[k]
            if type(v) != "money" then
                error "llm.cost: the " + k + " price must be money per million tokens, such as {USD}3, not " + type(v)
            end if
            if v < v * 0 then
                error "llm.cost: the " + k + " price is negative"
            end if
            if is_unknown(cur) then
                cur = money.currency(v)
            else if money.currency(v) != cur then
                error "llm.cost: the prices are in " + cur + " and " + money.currency(v) + "; a price is in one currency"
            end if
        end for
        return nothing
    end function

    ' The cost of `usage` at `price` (money per million tokens of each kind:
    ' input, output, cache_read, cache_write): money, or unknown when a count is unknown
    ' or tokens of a kind were used that the price does not name. Each count
    ' times its price is exact; the sum is divided by a million ONCE, so it is
    ' rounded once, to money's resolution (a ten-thousandth of a cent). Price
    ' a run from its summed usage (add_usage) rather than summing its calls'
    ' costs, each rounded on its own.
    function cost(usage, price)
        if is_unknown(price) then
            return unknown
        end if
        _check_price(price)
        if not is_record(usage) then
            error "llm.cost: usage is a record { input, output, cache_read, cache_write }, not " + type(usage)
        end if
        total = unknown
        for each k in ["input", "output", "cache_read", "cache_write"]
            if has(usage, k) and is_unknown(usage[k]) then
                return unknown
            end if
            n = _count_or_zero(usage, k)
            if n != 0 then
                if is_unknown(price[k]) then
                    return unknown
                end if
                part = price[k] * n
                if is_unknown(total) then
                    total = part
                else
                    total = total + part
                end if
            end if
        end for
        if is_unknown(total) then
            ' no tokens: nothing, in the price's currency (unknown with no price named)
            if count(keys(price)) = 0 then
                return unknown
            end if
            return price[keys(price)[0]] * 0
        end if
        return total / 1000000
    end function

    ' Two usages added field by field; an unknown count makes that field
    ' unknown, and a field either leaves out counts 0.
    function add_usage(a, b)
        out = {}
        for each k in ["input", "output", "cache_read", "cache_write"]
            x = 0
            y = 0
            if is_record(a) then
                x = a[k]
                if is_nothing(x) or (not has(a, k)) then
                    x = 0
                end if
            end if
            if is_record(b) then
                y = b[k]
                if is_nothing(y) or (not has(b, k)) then
                    y = 0
                end if
            end if
            out[k] = x + y
        end for
        return out
    end function

    ' A table of prices by model name; each response of a model it names then
    ' carries `cost`, that one call's, rounded on its own (see cost). A model
    ' it does not name answers cost unknown.
    function with_prices(m, prices)
        if not is_record(prices) then
            error "llm.with_prices expects a record of prices by model name, such as { \"claude-opus-5-5\": { input: {USD}5, output: {USD}25 } }"
        end if
        for each k in keys(prices)
            _check_price(prices[k])
        end for
        m.prices = prices
        return m
    end function

    ' --- counting a request's tokens before sending it -----------------------

    ' The tokens a request would take as input: Anthropic's count endpoint, exact for that model, through the same
    ' transport (so replay records it), keyed apart from a chat of the same
    ' messages. An OpenAI-style API has no such endpoint; refused, by name.
    function count_tokens(m, system, messages)
        if m.format != "anthropic" then
            error "llm.count_tokens: only Anthropic's API counts a request's tokens; an OpenAI-style endpoint has no count endpoint, so a request's tokens are known from its response's usage"
        end if
        key = _resolve_key(m)
        b = {}
        b.model = m.model
        if is_string(system) and system != "" then
            b.system = system
        end if
        b.messages = to_wire(m, messages)
        if is_array(m.tools) then
            b.tools = _tools_wire(m, m.tools)
        end if
        request = { count_tokens: true, model: m.model, system: system, messages: messages, tools: m.tools }
        canon = canonical_request(m, request)
        resp = _send(m, m.base_url + "/v1/messages/count_tokens", _headers(m, key), json_encode(b), _fnv1a(canon), canon)
        n = _field(decode(resp.body), "input_tokens")
        if not is_number(n) then
            error "llm.count_tokens: the response gave no input_tokens"
        end if
        return n
    end function

    ' The 90% case: one user turn -> the assistant's text (a string, or unknown
    ' on an empty completion).
    function ask(m, system, prompt)
        r = chat(m, system, [ { role: "user", content: prompt } ])
        return r.text
    end function

    ' --- structured output: ask_json (§3, §7.1) ------------------------------
    '
    ' llm.ask_json(m, system, prompt) -> record/list, or unknown.
    '
    ' Owns the sloppiness handling: strip markdown fences, then decode. On a decode
    ' failure, issue exactly ONE corrective retry ("your previous reply was not
    ' valid JSON; reply with only the JSON"), then return `unknown` (§3). That
    ' corrective retry is its OWN single-shot budget — it does NOT consume
    ' m.retries (which is the transport-level 429/5xx budget); §7.1 open question,
    ' resolved to "separate, always exactly one".
    '
    ' WHY WE VALIDATE BEFORE decode: `decode` RAISES on malformed JSON, and when
    ' this was written a library function could not catch that raise and still
    ' return cleanly to its caller — `on error resume next` was process-global
    ' and abandoned the caller's assignment regardless. PLAT-ERR (2026-08-23)
    ' ended that: `on error goto next` is frame-scoped and catch-and-return works,
    ' so this preflight is now a CHOICE rather than a workaround. It stays for
    ' two reasons of its own: the scanner reports WHERE the payload is malformed,
    ' which a caught raise would only describe, and a provider returning junk is
    ' an expected condition on this path rather than an exceptional one. The
    ' scanner is standard-JSON strict, so at worst it is stricter than decode (a
    ' spurious retry / unknown), never looser (which would crash).

    function _ch(s, i, n)
        if i >= n then
            return ""
        end if
        return mid(s, i, 1)
    end function

    function _is_digit(c)
        return c >= "0" and c <= "9"
    end function

    function _is_hex(c)
        if c >= "0" and c <= "9" then
            return true
        end if
        if c >= "a" and c <= "f" then
            return true
        end if
        if c >= "A" and c <= "F" then
            return true
        end if
        return false
    end function

    function _skip_ws(s, i, n)
        while i < n
            c = mid(s, i, 1)
            if c = " " or c = chr(9) or c = chr(10) or c = chr(13) then
                i = i + 1
            else
                return i
            end if
        end while
        return i
    end function

    ' i points at the opening quote; return index just past the closing quote, or
    ' -1. Escapes are validated to the JSON set so we never accept what decode
    ' would reject.
    function _scan_string(s, i, n)
        q = chr(34)
        bs = chr(92)
        i = i + 1
        while i < n
            c = mid(s, i, 1)
            if c = q then
                return i + 1
            end if
            if c = bs then
                e = _ch(s, i + 1, n)
                if e = q or e = bs or e = "/" or e = "b" or e = "f" or e = "n" or e = "r" or e = "t" then
                    i = i + 2
                else
                    if e = "u" then
                        ok = true
                        j = 0
                        while j < 4
                            if not _is_hex(_ch(s, i + 2 + j, n)) then
                                ok = false
                            end if
                            j = j + 1
                        end while
                        if not ok then
                            return -1
                        end if
                        i = i + 6
                    else
                        return -1
                    end if
                end if
            else
                i = i + 1
            end if
        end while
        return -1
    end function

    function _scan_number(s, i, n)
        start = i
        if _ch(s, i, n) = "-" then
            i = i + 1
        end if
        c = _ch(s, i, n)
        if c = "0" then
            i = i + 1
        else
            if _is_digit(c) then
                while _is_digit(_ch(s, i, n))
                    i = i + 1
                end while
            else
                return -1
            end if
        end if
        if _ch(s, i, n) = "." then
            i = i + 1
            if not _is_digit(_ch(s, i, n)) then
                return -1
            end if
            while _is_digit(_ch(s, i, n))
                i = i + 1
            end while
        end if
        c = _ch(s, i, n)
        if c = "e" or c = "E" then
            i = i + 1
            c = _ch(s, i, n)
            if c = "+" or c = "-" then
                i = i + 1
            end if
            if not _is_digit(_ch(s, i, n)) then
                return -1
            end if
            while _is_digit(_ch(s, i, n))
                i = i + 1
            end while
        end if
        if i = start then
            return -1
        end if
        return i
    end function

    function _scan_lit(s, i, n, word)
        w = len(word)
        if i + w > n then
            return -1
        end if
        if mid(s, i, w) = word then
            return i + w
        end if
        return -1
    end function

    function _scan_array(s, i, n)
        i = i + 1
        i = _skip_ws(s, i, n)
        if _ch(s, i, n) = "]" then
            return i + 1
        end if
        while true
            i = _scan_value(s, i, n)
            if i < 0 then
                return -1
            end if
            i = _skip_ws(s, i, n)
            c = _ch(s, i, n)
            if c = "," then
                i = i + 1
            else
                if c = "]" then
                    return i + 1
                end if
                return -1
            end if
        end while
    end function

    function _scan_object(s, i, n)
        q = chr(34)
        i = i + 1
        i = _skip_ws(s, i, n)
        if _ch(s, i, n) = "}" then
            return i + 1
        end if
        while true
            i = _skip_ws(s, i, n)
            if _ch(s, i, n) != q then
                return -1
            end if
            i = _scan_string(s, i, n)
            if i < 0 then
                return -1
            end if
            i = _skip_ws(s, i, n)
            if _ch(s, i, n) != ":" then
                return -1
            end if
            i = i + 1
            i = _scan_value(s, i, n)
            if i < 0 then
                return -1
            end if
            i = _skip_ws(s, i, n)
            c = _ch(s, i, n)
            if c = "," then
                i = i + 1
            else
                if c = "}" then
                    return i + 1
                end if
                return -1
            end if
        end while
    end function

    function _scan_value(s, i, n)
        i = _skip_ws(s, i, n)
        c = _ch(s, i, n)
        if c = "" then
            return -1
        end if
        if c = chr(34) then
            return _scan_string(s, i, n)
        end if
        if c = "{" then
            return _scan_object(s, i, n)
        end if
        if c = "[" then
            return _scan_array(s, i, n)
        end if
        if c = "-" or _is_digit(c) then
            return _scan_number(s, i, n)
        end if
        if c = "t" then
            return _scan_lit(s, i, n, "true")
        end if
        if c = "f" then
            return _scan_lit(s, i, n, "false")
        end if
        if c = "n" then
            return _scan_lit(s, i, n, "null")
        end if
        return -1
    end function

    ' True iff `s` is exactly one well-formed JSON value (trailing whitespace ok).
    ' Non-raising — safe to call before decode.
    function _json_valid(s)
        n = len(s)
        i = _scan_value(s, 0, n)
        if i < 0 then
            return false
        end if
        i = _skip_ws(s, i, n)
        return i = n
    end function

    ' Strip a leading ```/```json fence and its closing ``` (a common local-model
    ' sloppiness), returning the trimmed inner text. Leaves unfenced text as-is.
    function _strip_fences(text)
        s = trim(text)
        if find(s, "```") = 0 then
            nl = find(s, chr(10))
            if nl != nothing then
                s = mid(s, nl + 1, len(s) - nl - 1)
            end if
            c = find(s, "```")
            if c != nothing then
                s = left(s, c)
            end if
        end if
        return trim(s)
    end function

    ' Fence-strip + validate + decode; unknown on anything that isn't clean JSON.
    ' decode is only reached on validated input, so it never raises.
    function _parse_or_unknown(text)
        if not is_string(text) then
            return unknown
        end if
        s = _strip_fences(text)
        if _json_valid(s) then
            return decode(s)
        end if
        return unknown
    end function

    function ask_json(m, system, prompt)
        r = chat(m, system, [ { role: "user", content: prompt } ])
        parsed = _parse_or_unknown(r.text)
        if not is_unknown(parsed) then
            return parsed
        end if
        ' one corrective retry — its own single-shot budget (§7.1)
        messages = [
            { role: "user", content: prompt },
            { role: "assistant", content: r.text },
            { role: "user", content: "Your previous reply was not valid JSON. Reply with ONLY the JSON value — no prose, no markdown fences." }
        ]
        r2 = chat(m, system, messages)
        return _parse_or_unknown(r2.text)
    end function

    ' =======================================================================
    ' TOOL / FUNCTION CALLING (NAP-13)
    ' =======================================================================
    '
    ' A tool is a gBASIC function the model may ask you to run. The library
    ' normalizes both wire formats to ONE internal shape, so programs never see
    ' provider field names:
    '
    '   tool definition : { name, description, schema, fn }
    '   tool call       : { id, name, arguments, error }
    '   tool result     : { id, name, content, is_error }
    '
    ' SECURITY. The registry passed to with_tools is the sole authority over what
    ' is callable. A tool call is dispatched only if its name matches a registered
    ' definition; an unknown name yields a controlled error result. Model-supplied
    ' arguments are parsed as JSON into records and passed as VALUES — they are
    ' never evaluated as gBASIC source, and no dynamic name lookup is performed.
    '
    ' CALLABLE SIGNATURE. A tool function takes exactly ONE argument: a record of
    ' the decoded arguments, e.g. `function get_customer(args)` reading `args.id`.
    ' One stable rule, no positional translation.
    '
    ' TOOLS MUST BE TOTAL — they must RETURN, never `error`. This was once a
    ' hard constraint (a raising tool aborted the whole program, because a library
    ' could not catch a raise from a function it called); PLAT-ERR made it an API
    ' RULE instead, and the loop could now contain a raising tool with
    ' `on error goto next` around the dispatch. Keeping the rule is deliberate: a
    ' tool result is data the MODEL reads, so a failure has to be describable in
    ' that data, and a caught raise would have to be converted into exactly this
    ' shape anyway. To report failure, RETURN a failure record built
    ' with `llm.tool_error("no such customer")` (a constructor because `error` is a
    ' reserved word, so `{ error: ... }` will not parse). That becomes a
    ' controlled is_error tool result the model can react to. Everything the
    ' library can check itself (arguments, required fields, result serializability)
    ' is PRE-VALIDATED before the call, matching the _json_valid-before-decode rule
    ' used by ask_json.

    ' ---- tool definitions --------------------------------------------------

    function _valid_tool_name(name)
        n = len(name)
        if n = 0 or n > 64 then
            return false
        end if
        i = 0
        while i < n
            c = mid(name, i, 1)
            ok = false
            if c >= "a" and c <= "z" then ok = true
            if c >= "A" and c <= "Z" then ok = true
            if c >= "0" and c <= "9" then ok = true
            if c = "_" or c = "-" then ok = true
            if not ok then
                return false
            end if
            i = i + 1
        end while
        return true
    end function

    ' Raise unless `t` is a well-formed tool definition (a program bug — surfaced
    ' at configuration time, not mid-conversation).
    function _check_tool(t)
        if not is_record(t) then
            error "llm: tool definition must be a record (use llm.tool)"
        end if
        nameok = false
        if is_string(t.name) then
            nameok = _valid_tool_name(t.name)
        end if
        if not nameok then
            error "llm: tool name must be 1-64 chars of letters, digits, '_' or '-'"
        end if
        if not is_string(t.description) then
            error "llm: tool '" + t.name + "' needs a string description"
        end if
        if not is_record(t.schema) then
            error "llm: tool '" + t.name + "' needs a record parameter schema"
        end if
        k = reflect.kind(t.fn)
        if k != "function" then
            error "llm: tool '" + t.name + "' needs a callable function value"
        end if
        return nothing
    end function

    ' How a tool reports failure: `return llm.tool_error("no such customer")`.
    ' A constructor is provided because `error` is a reserved word in gBASIC, so
    ' the natural literal `{ error: "..." }` will not parse — the key has to be set
    ' dynamically, which this hides.
    function tool_error(message)
        r = {}
        r["error"] = message
        return r
    end function

    ' Build a tool definition. `schema` is a JSON-Schema-subset record, e.g.
    '   { type: "object", properties: { id: { type: "number" } }, required: ["id"] }
    function tool(name, description, schema, fn)
        t = { name: name, description: description, schema: schema, fn: fn }
        _check_tool(t)
        return t
    end function

    ' ---- adapters: tools -> wire ------------------------------------------

    function _tools_wire(m, tools)
        out = []
        for each t in tools
            if m.format = "anthropic" then
                w = {}
                w["name"] = t.name
                w["description"] = t.description
                w["input_schema"] = t.schema
                append(out, w)
            else
                f = {}
                f["name"] = t.name
                f["description"] = t.description
                f["parameters"] = t.schema
                w = {}
                w["type"] = "function"
                w["function"] = f
                append(out, w)
            end if
        end for
        return out
    end function

    ' ---- adapters: wire -> normalized tool calls ---------------------------

    ' A provider argument payload -> a record, or a normalized error string.
    ' OpenAI sends arguments as a JSON *string*; Anthropic sends an object.
    function _call_args(raw)
        if is_record(raw) then
            return { ok: true, value: raw }
        end if
        if is_string(raw) then
            s = trim(raw)
            if s = "" then
                return { ok: true, value: {} }
            end if
            if not _json_valid(s) then
                return { ok: false, message: "malformed tool arguments (not valid JSON)" }
            end if
            v = decode(s)
            if not is_record(v) then
                return { ok: false, message: "tool arguments must be a JSON object" }
            end if
            return { ok: true, value: v }
        end if
        if is_unknown(raw) or is_nothing(raw) then
            return { ok: true, value: {} }
        end if
        return { ok: false, message: "tool arguments must be a JSON object" }
    end function

    function _norm_call(id, name, raw_args)
        p = _call_args(raw_args)
        c = {}
        c["id"] = id
        c["name"] = name
        if p.ok then
            c["arguments"] = p.value
            c["error"] = unknown
        else
            c["arguments"] = {}
            c["error"] = p.message
        end if
        return c
    end function

    ' Normalized tool calls from a provider response body. Order and ids are
    ' preserved exactly as the provider sent them.
    function _extract_tool_calls(m, d)
        calls = []
        if m.format = "anthropic" then
            content = _field(d, "content")
            if is_array(content) then
                for each block in content
                    bt = _field(block, "type")
                    if bt = "tool_use" then
                        append(calls, _norm_call(_field(block, "id"), _field(block, "name"), _field(block, "input")))
                    end if
                end for
            end if
            return calls
        end if
        ch0 = _at(_field(d, "choices"), 0)
        tcs = _field(_field(ch0, "message"), "tool_calls")
        if is_array(tcs) then
            for each tc in tcs
                fn = _field(tc, "function")
                append(calls, _norm_call(_field(tc, "id"), _field(fn, "name"), _field(fn, "arguments")))
            end for
        end if
        return calls
    end function

    ' Public: the normalized tool calls carried by a chat() response (possibly []).
    function tool_calls(response)
        tc = _field(response, "tool_calls")
        if is_array(tc) then
            return tc
        end if
        return []
    end function

    ' ---- argument validation (JSON-Schema subset) --------------------------

    ' Supported: object/properties/required, and property types string, number,
    ' integer, boolean, array, object. Anything else is accepted unchecked — this
    ' is a practical guard against obviously wrong model output, NOT a complete
    ' JSON Schema validator (the provider does its own validation too).
    function _type_ok(v, want)
        k = reflect.kind(v)
        if want = "string" then return k = "string"
        if want = "boolean" then return k = "boolean"
        if want = "array" then return k = "array"
        if want = "object" then return k = "record"
        if want = "number" then return k = "number"
        if want = "integer" then
            if k != "number" then
                return false
            end if
            r = v - floor(v)
            return r = 0
        end if
        return true
    end function

    ' "" when the arguments satisfy the schema, else a human-readable reason.
    function _validate_args(schema, args)
        req = _field(schema, "required")
        if is_array(req) then
            for each rname in req
                if is_string(rname) then
                    present = has(args, rname)
                    if not present then
                        return "missing required field '" + rname + "'"
                    end if
                end if
            end for
        end if
        props = _field(schema, "properties")
        if is_record(props) then
            for each pname in keys(props)
                present = has(args, pname)
                if present then
                    want = _field(_field(props, pname), "type")
                    if is_string(want) then
                        good = _type_ok(args[pname], want)
                        if not good then
                            return "field '" + pname + "' should be " + want
                        end if
                    end if
                end if
            end for
        end if
        return ""
    end function

    ' ---- result serialization ---------------------------------------------

    ' True iff `v` contains only values encode() accepts. Pre-checked rather
    ' than caught: a tool result carrying a function or a handle is a PROGRAMMING
    ' error in the tool, and naming it beats turning it into a caught raise the
    ' model would then read as data. (A library can catch a raise since
    ' PLAT-ERR; this stays a check on purpose.)
    function _serializable(v)
        k = reflect.kind(v)
        if k = "number" or k = "string" or k = "boolean" then return true
        if k = "nothing" or k = "unknown" then return true
        if k = "array" then
            for each e in v
                ok = _serializable(e)
                if not ok then
                    return false
                end if
            end for
            return true
        end if
        if k = "record" then
            for each key in keys(v)
                ok = _serializable(v[key])
                if not ok then
                    return false
                end if
            end for
            return true
        end if
        return false
    end function

    ' Tool return value -> the string carried back to the model. Strings pass
    ' through verbatim (text results shouldn't gain JSON quotes); everything else
    ' is JSON-encoded.
    '
    ' The whole wire path uses `json_encode` (strict RFC 8259), never `encode`
    ' (gBASIC's dialect, which spells the empty values `nothing`/`unknown` and is
    ' not valid JSON). `nothing` therefore serializes as `null` on its own, so no
    ' sanitizing is needed for it — see _drop_unknown for the one value JSON
    ' genuinely cannot express.
    function _result_content(v)
        if is_string(v) then
            return v
        end if
        ok = json_encodable(v)
        if not ok then
            return "null"
        end if
        return json_encode(v)
    end function

    ' Remove `unknown` — gBASIC's NA — from a value bound for the wire. It is the
    ' ONE thing strict JSON cannot represent (json_encode refuses it, correctly:
    ' `nothing`/null means "no value", NA means "value not known"). It reaches here
    ' only from _field on a key the provider omitted, so dropping the field is the
    ' faithful reading. `nothing` is deliberately left alone — it encodes as null,
    ' which is exactly what the openai assistant tool-call turn carries.
    '
    ' PREFLIGHT, not catch: json_encode RAISES on a value it cannot represent.
    ' Containing that is possible since PLAT-ERR (docs/error_model_design.md), but
    ' dropping the unknown field is not error handling — it is the faithful
    ' reading of an absent value, and it is what keeps the payload valid rather
    ' than merely reporting that it is not.
    function _drop_unknown(v)
        k = reflect.kind(v)
        if k = "record" then
            out = {}
            for each key in keys(v)
                e = v[key]
                ek = reflect.kind(e)
                if ek != "unknown" then
                    out[key] = _drop_unknown(e)
                end if
            end for
            return out
        end if
        if k = "array" then
            out = []
            for each e in v
                append(out, _drop_unknown(e))
            end for
            return out
        end if
        return v
    end function

    ' ---- dispatch ----------------------------------------------------------

    function _find_tool(tools, name)
        if is_array(tools) then
            for each t in tools
                if t.name = name then
                    return t
                end if
            end for
        end if
        return unknown
    end function

    function _result(id, name, content, is_error)
        r = {}
        r["id"] = id
        r["name"] = name
        r["content"] = content
        r["is_error"] = is_error
        return r
    end function

    ' Execute one normalized call against the registry. Every failure mode that
    ' the library can detect becomes a controlled is_error RESULT (which the model
    ' can read and react to) rather than a raise.
    function _execute_one(m, c)
        cerr = c["error"]
        if is_string(cerr) then
            return _result(c.id, c.name, cerr, true)
        end if
        t = _find_tool(m.tools, c.name)
        if is_unknown(t) then
            return _result(c.id, c.name, "unknown tool '" + string(c.name) + "'", true)
        end if
        why = _validate_args(t.schema, c.arguments)
        if why != "" then
            return _result(c.id, c.name, "invalid arguments: " + why, true)
        end if
        fn = t.fn
        v = fn(c.arguments)
        ' A tool reports failure by RETURNING { error: "..." } (it must not raise).
        if is_record(v) then
            e = _field(v, "error")
            if is_string(e) then
                return _result(c.id, c.name, e, true)
            end if
        end if
        ok = _serializable(v)
        if not ok then
            return _result(c.id, c.name, "tool result is not serializable", true)
        end if
        return _result(c.id, c.name, _result_content(v), false)
    end function

    ' Public: run every normalized call in order, returning normalized results.
    function execute_tools(m, calls)
        out = []
        for each c in calls
            append(out, _execute_one(m, c))
        end for
        return out
    end function

    ' ---- continuation messages --------------------------------------------

    ' The assistant turn to replay, in the provider's own shape (it must be echoed
    ' back verbatim so tool-call ids line up).
    function _assistant_message(m, response)
        d = response.raw
        if m.format = "anthropic" then
            msg = {}
            msg["role"] = "assistant"
            msg["content"] = _drop_unknown(_field(d, "content"))
            return msg
        end if
        return _drop_unknown(_field(_at(_field(d, "choices"), 0), "message"))
    end function

    ' Provider-shaped tool-result messages for one assistant turn.
    function _tool_result_messages(m, results)
        out = []
        if m.format = "anthropic" then
            blocks = []
            for each r in results
                b = {}
                b["type"] = "tool_result"
                b["tool_use_id"] = r.id
                b["content"] = r.content
                if r.is_error then
                    b["is_error"] = true
                end if
                append(blocks, b)
            end for
            msg = {}
            msg["role"] = "user"
            msg["content"] = blocks
            append(out, msg)
            return out
        end if
        for each r in results
            msg = {}
            msg["role"] = "tool"
            msg["tool_call_id"] = r.id
            msg["content"] = r.content
            append(out, msg)
        end for
        return out
    end function

    ' Public: messages + this assistant turn + its tool results -> the message list
    ' for the next request. Use with chat/tool_calls/execute_tools to drive the
    ' loop manually; run_tools does it for you.
    function append_tool_results(m, messages, response, results)
        out = []
        for each mm in messages
            append(out, mm)
        end for
        append(out, _assistant_message(m, response))
        for each tm in _tool_result_messages(m, results)
            append(out, tm)
        end for
        return out
    end function

    ' ---- the automatic loop ------------------------------------------------

    ' Send, run any requested tools, send again, until the model answers without
    ' calling tools. Returns the final response record with two extra fields:
    '   rounds   — tool-executing rounds performed
    '   messages — the full transcript including tool turns
    ' Raises if the model keeps calling tools past m.max_tool_rounds.
    function run_tools(m, system, messages)
        msgs = []
        for each mm in messages
            append(msgs, mm)
        end for
        rounds = 0
        while true
            r = chat(m, system, msgs)
            calls = tool_calls(r)
            n = count(calls)
            if n = 0 then
                r.rounds = rounds
                r.messages = msgs
                return r
            end if
            if rounds >= m.max_tool_rounds then
                error "llm: tool loop exceeded " + string(m.max_tool_rounds) + " rounds"
            end if
            results = execute_tools(m, calls)
            msgs = append_tool_results(m, msgs, r, results)
            rounds = rounds + 1
        end while
    end function
end library
