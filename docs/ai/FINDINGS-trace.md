# `trace`: the contract, and the registry rows the integrating session applies

Status: **contract agreed 2026-12-31** (gbasic-21's proposal, reviewed and
revised in this session, the revision accepted with three additions), built on
branch `ai/trace` from origin/master 3b4051a1. Ownership: stdlib/trace.bas,
tests/run_trace.sh and tests/trace/ here; llm.bas and agent.bas call sites
gbasic-21's (§5 below says their exact shape); registry rows in §6. The
integrating session applies the rows and deletes this file, or indexes it.

## 1. Why this shape: the measurement

A trace OBJECT threaded through `open` and `close`, holding its spans in an
array, is quadratic under gBASIC's value semantics: during the call the
caller's variable and the parameter both hold the array, so the first write
detaches and copies all N. Measured on this binary (x86, wall seconds,
~0.02 s of it startup): 1,000 spans 0.049 s; 3,000 0.115 s; 10,000 1.20 s;
30,000 15.2 s. Returning only the trace or appending only does not change it.
"The caller owns an array the verbs mutate in place" is impossible: a passed
array is a copy (rules card 14) and a library cannot reach a caller's variable.

So there is NO TRACE OBJECT. A span is a self-contained VALUE carrying its
trace id; the parent is the span value the caller holds; the caller keeps the
spans in its own array, or writes each to a sink as it closes. Measured:
1,000 spans 0.024 s, 10,000 0.045 s, 100,000 0.23 s, flat. That the parent is
the value you hold makes "a parent id not in this trace" unrepresentable
rather than refused.

## 2. The span

```text
{ trace_id,          32 lowercase hex, random_bytes(16); never all zero
  span_id,           16 lowercase hex, random_bytes(8); never all zero
  parent_span_id,    the parent's span_id, or nothing for a root
  name,              text
  kind,              "internal" | "client" | "server" | "producer" | "consumer"
  started,           a datetime, the wall clock (UTC) when the span opened: DISPLAY ONLY
  start,             monotonic() seconds when the span opened
  end,               monotonic() seconds when it closed, or nothing
  duration,          end - start in seconds, or UNKNOWN while open (never 0)
  ended,             boolean
  status,            { code: "unset" | "ok" | "error", message: text (at most 256 codepoints), truncated: boolean }
  attributes,        descriptive, NEVER summed: a record over the admitted keys (§3)
  metrics,           numbers (or money), SUMMED on rollup (§4)
  payload,           nothing, or whatever the caller EXPLICITLY attached (§3)
  sampled,           boolean, the W3C flag as given or adopted; recording does not depend on it
  tracestate,        text, carried opaque from adopt, "" otherwise
  parent_ended,      boolean: the parent had already ended when this span opened
  remote }           boolean: a stand-in for a span another process opened (adopt)
```

`start`/`end` compare only WITHIN ONE PROCESS: `monotonic()` has an unspecified
origin per process, so a child process's spans cannot be placed on the
parent's timeline by subtraction. Cross-process order is the wall `started`,
at second resolution. A span adopted from another process has its own clock.

## 3. The verbs

```basic
load trace
root  = trace.begin(name [, options])         ' a root span: fresh trace id
s     = trace.open(parent, name [, options])  ' a child: trace id inherited, parent_span_id = parent.span_id
s     = trace.annotate(s, options)            ' attributes, metrics or payload added while open
s     = trace.close(s [, options])            ' ended; options as annotate, plus status: "ok" | "error", error: text
s     = trace.abandon(s, reason)              ' close with status error and that message
spans = [root, s, ...]                        ' THE CALLER'S array; or trace.record(f, s) as each closes
x     = trace.report(spans)                   ' the flat list with the accounting (§4), JSON-encodable
                                              ' (`export` is a reserved word; `write`/`read` are builtins, so `record`/`recorded`)
t     = trace.tree(spans)                     ' the nesting, roots with children, derived from the list
h     = trace.traceparent(s)                  ' "00-<trace_id>-<span_id>-<flags>", flags 01 sampled / 00 not
w     = trace.tracestate(s)                   ' the carried text, to forward unchanged
a     = trace.adopt(text [, tracestate])      ' { ok, span, reason }: a remote parent to open children under
trace.record(f, s)                             ' one JSON line appended to a file
spans = trace.recorded(f)                         ' the lines back as spans
```

**Options** (begin, open, annotate, close), each checked by name and refused
with the list otherwise: `kind`, `attributes`, `metrics`, `payload`, `sampled`
(begin only), `status` and `error` (close only).

**VALUE SEMANTICS: `close` answers a NEW span.** The one the caller held is
still open. `trace.close(s)` as a bare statement draws warning 2101 (the
result discarded), which is the mitigation; `s = trace.close(s)` is the form.
The same holds for `annotate` and `abandon`. Keep the value `close` answers
and only that one: the same span id twice in a list (an open and a closed
version of one span) is refused by `report`, since two versions of one span
cannot both be the truth about it.

**Attributes are constrained, not advised.** A key must be one of: `model`,
`provider`, `tool`, `operation`, `route`, `method`, `status_code`, `index`,
`collection`, `table`, `stage`, `component`, `version`, `outcome`. A value must
be text of at most 256 codepoints, a number or a boolean; a record, an array
or longer text is refused. Anything else is refused naming the key and the
admitted list, as `otp` and `accounts` refuse an unknown option. So a prompt
cannot reach a trace through attributes, and the suite plants one to show it.
The ONE escape is `payload`: `{ payload: value }` on any verb stores the value
as given, and the export marks the span `payload_recorded: true`.

**Metrics** are a record of numbers or money (one currency per key), any key
name, summed on rollup. Token counts and cost go here, never in attributes.

**status.message is a privacy surface** (Matthew, 2026-12-31). A raise's
message is where a payload travels in practice: a provider's refusal quoting
the prompt, a 400 body echoed back, a tool's argument in an exception. So the
message is bounded to `trace.message_limit()` (256) codepoints and TRUNCATED
with a ` [truncated]` marker and `status.truncated: true` -- never refused,
since the error path must still be able to close its span. The bound is a
backstop, not the wall: a CALL SITE builds the message from fields it controls
(a status code, a retry count) and never passes provider text through --
llm's own `error.message` embeds text extracted from the provider's body, so
at llm's call sites the span's message is constructed and the provider's
words stay in the raise. The suite plants a prompt inside a raise (through
`close` with `error:` and through `abandon`) and shows it does not reach the
span whole; the control removes the truncation.

**REQUIREMENT: an unfinished span remains observable** (Matthew, 2026-12-31).
A span not closed is in the report with `ended: false`, `duration` and `self`
unknown, and counted in `unclosed`; it is never given a zero duration or an
end stamped at report time, and a parent that ended over it names it in
`open_children`. A check of its own holds it and a control plants a zero.

**Completion is stated, never implied.** Closing twice is refused (`s.ended`).
Closing a parent whose children are still open is permitted: there is no
`finally`, so a raise caught by `on error goto next` leaves child spans open
and the parent must still be closable; the export records it (`open_children`).
An unclosed span exports with `ended: false` and `duration: unknown`, never a
zero or an end stamped at export time. `abandon` is how the caught-raise path
closes.

**Sampling is policy above this library.** `open` records whether or not the
span is sampled: opening a span is an explicit act, and whoever exports
decides what to keep; `sampled` is carried and propagated unchanged so they
can. (gbasic-21 asked to be told if building changed this view; it did not.)

## 4. The accounting (`trace.report`)

Each exported span is the span with these added:

```text
self              duration less the UNION of its children's intervals, each CLIPPED to
                  this span's own interval; unknown while open. Never negative.
children          the children's span ids, in start order
children_outside  seconds of the children's time outside this span's interval (the
                  clipped-off part), so it is reported rather than folded in
outside_parent    seconds of THIS span outside its parent's interval
open_children     the children still open when this span had ended
metrics_total     this span's metrics plus every descendant's metrics_total, key by key
payload_recorded  boolean
orphan            boolean: parent_span_id names a span not in the list
```

Why union, clipped: two concurrent children of one parent overlap, so the sum
of their durations exceeds the parent's and `total - sum` goes negative; a
child that outlives its parent (permitted, §3) makes even an unclipped union
too large. Attributes are never summed, metrics always are; a metric that is
money sums as money (one currency per key, refused otherwise) and is rendered
in the export as `{ money: "<amount>", currency: "<code>" }`, and `started` as
its text, so the export is JSON-encodable (`encode` refuses money and
datetimes). `export` answers `{ spans: [...], traces: [trace ids], unclosed: n,
orphans: n }`; `tree` answers the roots (an orphan counts as one) each with
`children` nested.

## 5. The call sites (gbasic-21's, at integration)

No signature changes. The parent rides on the handle and the span comes back
on the response:

```basic
m = llm.<with_trace>(m, parent_span)       ' gbasic-21's verb to add: m.trace = parent_span (a span value); absent: nothing recorded
r = llm.chat(m, system, messages)          ' r.span present iff m carries a trace:
                                           '   trace.open(m.trace, "llm.chat", { kind: "client",
                                           '     attributes: { model: m.model, provider: m.format } })
                                           '   ... closed after the reply with
                                           '     metrics: { input_tokens, output_tokens, cache_read, cache_write [, cost] }
                                           '     status "ok", or abandon(s, error.message) on a raise before re-raising
spans = append(spans, r.span)              ' the caller's array
```

`ask`, `ask_json`, `embed` and the tool round-trips the same way (`with_trace` is named in angle brackets above because it does not exist yet: run_stdlib_docs refuses a call to a function no library defines, and this file is deleted at integration), each its own
span under `m.trace`. For `agent`: `agent.begin(ctx, ...)` takes `ctx.trace`
(a parent span) and the run carries `run.trace`; `apply` opens a span per model
call, tool call and retrieval under it and appends the closed span to
`run.spans` -- the same value-threading the run already does for its messages,
tens of steps, so the quadratic term is in the class the run already accepts;
a server flushes `run.spans` to a sink between requests.

## 6. The OTLP mapping (documented, not emitted)

| ours | OTLP Span |
| --- | --- |
| trace_id, span_id, parent_span_id | traceId, spanId, parentSpanId (hex as given) |
| name | name |
| kind | kind: internal 1, server 2, client 3, producer 4, consumer 5 |
| started | startTimeUnixNano (second resolution: ×1e9) ; endTimeUnixNano = started + duration |
| status | status.code: unset 0, ok 1, error 2; status.message |
| attributes, metrics | both into attributes (OTLP has no metrics on a span); the rollup is ours and is not exported |
| tracestate | traceState |
| sampled | flags bit 0 |
| self, children_*, outside_parent, open_children, metrics_total, orphan, payload | ours only |

## 7. Registry rows

README.md: lines 11 and 267, **seventy-eight** to **seventy-nine**; lines 17
and 686, **295** to **296** suites. examples/gbasic_site/site.bas line 280:
`"295"` to `"296"`. LICENSING.md: `all 78` to `all 79` (lines 20 and 36), and
`` `trace` `` in the list after `` `tools` ``. No LIBNEEDS row: `trace` has no
`load` and uses only unconditional builtins (`monotonic`, `random_bytes`,
`hex_encode`; gbasic-21 confirmed on a `make LIBCRYPTO_AVAILABLE=0` build).

README.md, the standard-library section:

```markdown
- **tracing** (`trace`) — spans as values for any program, distributed ones
  included: a span carries its W3C trace id, the parent is the span you hold,
  the caller keeps the list or writes each to a sink, and `trace.report`
  computes self time by the clipped union of the children's intervals and
  rolls metrics up (never attributes). Attributes are an admitted set, so a
  prompt cannot reach a trace except as an explicit `payload`.
  `trace.traceparent` and `trace.adopt` carry a trace across processes.
  `tests/run_trace.sh`.
```

docs/project_state.md, the roster:

```markdown
- **tracing** — `trace`, spans as self-contained values (no trace object: a
  threaded one measured quadratic), W3C Trace Context ids, explicit parentage,
  completion stated never implied, self by clipped interval union, metrics
  summed and attributes constrained, `adopt`/`traceparent` across processes.
  First consumer: docs/ai_engineering_gaps.md §2.9 (2026-12-31).
```

docs/reference.md, the Standard Library catalog, beside `evals`:

```markdown
- `trace` — spans as values (`docs/ai_engineering_gaps.md` §2.9 is the first
  consumer; `tests/run_trace.sh`). There is no trace object: a threaded one is
  quadratic under value semantics (measured: 10,000 spans 1.2 s, 30,000
  15 s), so `trace.begin(name [, options])` answers a ROOT span carrying a
  fresh W3C trace id, `trace.open(parent, name [, options])` a child of the
  span VALUE you hold (trace id inherited), `trace.annotate(s, options)`
  adds to it, `trace.close(s [, options])` ends it and `trace.abandon(s,
  reason)` ends it as an error -- each answering a NEW span: keeping the old
  one leaves it open with no error (a bare `trace.close(s)` draws 2101), so
  write `s = trace.close(s)`. The caller keeps the spans in its own array
  (100,000 measured flat) or appends each to a JSON Lines sink with
  `trace.record(f, s)` (`trace.recorded(f)` gives them back). A span is `{
  trace_id, span_id, parent_span_id, name, kind, started, start, end,
  duration, ended, status, attributes, metrics, payload, sampled,
  tracestate, parent_ended, remote }`; `duration` is unknown while open,
  never 0; `start`/`end` are `monotonic()` seconds and compare only within
  one process (the origin differs per process), `started` the wall clock for
  display and for cross-process order at second resolution. Closing a parent
  with open children is permitted (there is no `finally`) and the export
  records it. **Attributes are an admitted set** -- model, provider, tool,
  operation, route, method, status_code, index, collection, table, stage,
  component, version, outcome (`trace.attribute_keys()`; the kinds
  `trace.kinds()`); text of at most 256 codepoints, a number or a boolean --
  and anything else is refused naming the list (`trace.attributes(rec)`
  checks a record beforehand), so a prompt cannot reach a trace except
  through `payload`, the one explicit escape, which the report marks. A
  raise's message is a privacy surface too: `status.message` is kept to
  `trace.message_limit()` (256) codepoints, truncated with a marker and
  `status.truncated: true`, never refused, since the error path must close
  its span; a call site builds it from fields it controls and never passes
  provider text through. **Metrics** (token counts, cost as money) are numbers summed
  on rollup; attributes never are. `trace.report(spans)` answers `{ spans,
  traces, unclosed, orphans }`, each span with `self` (duration less the
  union of its children's intervals clipped to its own, never negative),
  `children`, `children_outside`, `outside_parent`, `open_children`,
  `metrics_total` and `payload_recorded`, money and datetimes rendered so the
  result encodes; `trace.tree(spans)` nests it. `trace.traceparent(s)` is the
  W3C header (`00-<trace>-<span>-<flags>`), `trace.tracestate(s)` the carried
  state to forward unchanged, and `trace.adopt(text [, tracestate])` answers
  `{ ok, span, reason }` -- a value, since the header came from another
  process: a remote parent to open children under, or ok false with a fresh
  root and the reason (an all-zero id, version `ff`, uppercase hex, a short
  header), a version above `00` read by its `00` prefix as the spec asks.
  Sampling is not this library's: a span opened is a span recorded, and
  `sampled` is carried for whoever exports to decide.
```

docs/ai_engineering_gaps.md §2.9: *Tracing built 2026-12-31 as `stdlib/trace.bas`
(run_trace), general-purpose: spans as values, W3C ids, self by clipped union,
metrics rolled up; the llm and agent call sites at integration.*

docs/ai/COOKBOOK.md, beside evals':

```markdown
- **Tracing a run** — `load trace`; `root = trace.begin("request")`, then for
  each step `s = trace.open(root, "llm.chat", { kind: "client", attributes: {
  model: m.model } })` ... `s = trace.close(s, { metrics: { input_tokens: n }
  })` and `append(spans, s)` -- a span is a value, and the parent is the one
  you hold; `trace.report(spans)` gives self time (children's overlap and
  overrun accounted) and metric totals; `trace.traceparent(s)` goes in an
  outgoing header, `trace.adopt(header)` continues a trace another process
  began. A prompt cannot go in attributes (refused by name) and a raise's
  message is bounded; `payload:` is the explicit way. Keep the spans in the
  OWNING scope: a trace object threaded through a function that appends to
  it and returns it is quadratic under copy-on-write (10,000 spans 1.2 s,
  30,000 15 s), where spans returned one at a time and accumulated where
  they are owned are flat (100,000 spans, build, report and tree each
  linear) -- asserted by `tests/run_trace.sh`'s shape tier.
  → `tests/trace/trace_test.bas`, `tests/trace/shape.bas`
```

CLAUDE.md suite line:

```text
./tests/run_trace.sh         # stdlib/trace.bas (docs/ai_engineering_gaps.md §2.9 the first consumer; contract agreed 2026-12-31): spans as VALUES -- no trace object, because a trace record threaded through open and close with its spans in an array measured QUADRATIC under value semantics (10,000 spans 1.2 s, 30,000 15 s; the first write inside the call copies the shared array, and "the caller owns an array the verbs mutate" is impossible, a passed array being a copy). A span carries its W3C trace id, the parent is the span the caller holds, the caller keeps the list (100,000 measured flat) or writes each to a JSON Lines sink (trace.record/recorded). trace.report computes self as duration less the UNION of the children's intervals CLIPPED to the parent's (never negative; an open child runs to the parent's end; the clipped-off time reported as children_outside/outside_parent), rolls METRICS up (numbers or money, one currency a key) and never attributes, names open children of an ended parent, and reports an open span's duration as unknown, never 0. Attributes are an ADMITTED key set (model, provider, tool, operation, route, method, status_code, index, collection, table, stage, component, version, outcome; scalars, text at most 256 codepoints), so a prompt cannot reach a trace except as an explicit payload, which the report marks. trace.traceparent/tracestate/adopt carry W3C Trace Context across processes; adopt answers a VALUE (an all-zero id restarts, as the spec says; version ff invalid; a later version read by its 00 prefix). Tiers: fixture (every figure by hand with time given as at:; a prompt planted inside a raise), controls (eight defects planted where the arithmetic or the refusal lives: self by sum, no clip, an all-zero id accepted, tracestate dropped, the allowlist removed, an open span with duration 0, the message truncation removed, attributes rolled up), shape (4x the spans under 8x: build, report and tree at 100,000), check, valgrind. No module: monotonic, random_bytes and hex_encode are unconditional builtins (confirmed on a LIBCRYPTO_AVAILABLE=0 build). Traps: `export` is a reserved word and `write`/`read` are builtins, hence report/record/recorded; every verb answers a NEW span, so `s = trace.close(s)`.
```

docs/README.md row only if this file is kept.
