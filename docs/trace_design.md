# The trace library: spans as values

Status: **Shipped** (2026-12-31; `stdlib/trace.bas`, `tests/run_trace.sh`,
`docs/trace_cookbook.md`). The contract was proposed by one session, reviewed
and revised by another against a measurement, and then given three
requirements by Matthew; this page records the result and the reasons, which
until now lived in commit messages — the one place nobody looks when changing
the thing they describe.

The library is general-purpose and dependency-free: a span for any program
that wants to know where its time, tokens and money went. The first consumer
is the AI stack ([ai_engineering_gaps.md](ai_engineering_gaps.md) §2.9): `llm`
answers a span for every model call when its handle carries one, and `agent`
carries a trace on its run. Per-function reference:
[reference.md](reference.md#standard-library) under `trace`.

## 1. Why there is no trace object

The obvious shape — `t = trace.begin(name)`, `r = trace.open(t, name)`,
`t = trace.close(r.trace, r.span)`, a trace record threaded through the verbs
with its spans in an array — is **quadratic under gBASIC's value semantics**,
and the measurement is what decided the contract:

| spans | threaded trace object | spans as values, caller accumulates |
|---|---|---|
| 1,000 | 0.049 s | 0.024 s |
| 3,000 | 0.115 s | |
| 10,000 | 1.20 s | 0.045 s |
| 30,000 | 15.2 s | |
| 100,000 | | 0.23 s |

The cause: during the call the caller's variable and the parameter both hold
the spans array, so the first write inside the verb detaches and copies all
N. Returning only the trace, or appending instead of indexing, changes
nothing. And the repair a C programmer reaches for — the caller owns an array
the verbs mutate in place — does not exist: a passed array is a copy (rules
card 14), and a library cannot reach a caller's variable by name.

So a span is a **self-contained value** carrying its trace id; the parent is
the span value the caller holds; the caller keeps its spans in its own array
or writes each to a sink as it closes. `tests/run_trace.sh`'s shape tier holds
build, report and tree at 100,000 spans to four times the cost of 25,000, as
a standing regression check, and UNLEARN carries the rule for every library:
never thread a growing collection through a function that modifies and
returns it.

That the parent is a value you hold has a second consequence: "a parent id
not in this trace" is not refused, it is **unrepresentable**. The class of
error is gone rather than guarded. What can happen — opening a child under a
parent that has already ended — is recorded on the child (`parent_ended`),
not refused, because a late child is a fact about the program worth seeing.

## 2. The span

```text
{ trace_id,          32 lowercase hex (random_bytes(16)), never all zero
  span_id,           16 lowercase hex (random_bytes(8)), never all zero
  parent_span_id,    the parent's, or nothing for a root
  name, kind,        kind: internal | client | server | producer | consumer (OTLP's)
  started,           a datetime, UTC, the wall clock: display and cross-process order only
  start, end,        monotonic() seconds; end nothing while open
  duration,          end - start, or UNKNOWN while open -- never 0
  ended, status,     status: { code: unset | ok | error, message (at most 256 codepoints), truncated }
  attributes,        the admitted keys only (§4), never summed
  metrics,           numbers or money, any key, summed on rollup
  payload,           nothing unless the caller attached one explicitly
  sampled,           the W3C flag, carried and propagated, never acted on here
  tracestate,        text carried opaque from adopt
  parent_ended,      the parent had ended when this opened
  remote }           a stand-in for a span another process opened
```

`start` and `end` compare **within one process only**: `monotonic()` has an
unspecified origin per process, so a child process's spans cannot be placed on
the parent's timeline by subtraction. Cross-process order is `started`, at
second resolution, which is the resolution this runtime's clock has by design.

Every verb answers a **new** span. `trace.close(s)` leaves the `s` the caller
held open; `s = trace.close(s)` is the form, and a bare call draws warning 2101
(a result discarded), the one mitigation the language offers. The same span id
twice in a list — an open and a closed version of one span — is refused by
`report`, since two versions of one span cannot both be the truth about it.

## 3. Completion stated, never implied

An open span's duration is unknown, never 0; closing twice is refused. Closing
a parent whose children are still open is **permitted**, and the reason is a
fact about the language: there is no `finally`. A raise caught with `on error
goto next` leaves child spans open, and the parent must still be closable
without first walking its children — so the close is permitted, and the
report records `open_children` on the parent. `trace.abandon(s, reason)` is
how the caught-raise path closes its span, as an error.

**An unfinished span remains observable** (Matthew's requirement): it is in
the report with `ended: false`, `duration` and `self` unknown, counted in
`unclosed`, named by any ended parent; never given a zero or an end stamped at
report time. A check holds it and a control plants a zero.

## 4. Privacy enforced, not intended

"Metadata only, payloads by explicit act" is a slogan until something refuses.
Three surfaces:

- **Attributes** are an admitted set of keys — model, provider, tool,
  operation, route, method, status_code, index, collection, table, stage,
  component, version, outcome (`trace.attribute_keys()`) — with values that
  are text of at most 256 codepoints, a number or a boolean; a record, an
  array, a longer text or another key is refused naming the list. So a prompt
  cannot reach a trace through an attribute, and the suite plants one to show
  it. `llm`'s call sites validate through `trace.attributes`, so the
  enforcement lives in one place.
- **Metrics** are kept apart from attributes because nothing in a free record
  says which keys are summable: metrics are numbers or money (one currency a
  key) and are summed on rollup; attributes never are. A control plants a
  rollup that sums both.
- **`status.message`** is a privacy surface too, and it was the hole in the
  first agreement: a raise's message is where a payload travels in practice — a
  provider's refusal quoting the prompt, a 400 body echoed back, a tool's
  argument in an exception. The message is bounded to `trace.message_limit()`
  (256) codepoints and **truncated** with a marker and `status.truncated:
  true`, never refused, because the error path must still be able to close its
  span. The bound is a backstop, not the wall: `llm`'s own `error.message`
  embeds text extracted from the provider's body, so its call sites construct
  the span's message from fields they control (see §7).

`payload` is the one explicit escape: stored as given, and the report marks
the span `payload_recorded`.

## 5. The accounting

`trace.report(spans)` adds to each span: `self`, `children` (in start order),
`children_outside`, `outside_parent`, `open_children`, `metrics_total`,
`payload_recorded`, `orphan`.

`self = duration - |union of the children's intervals, each clipped to the
parent's|`. A sum of child durations is wrong with concurrent children (two
children covering the parent would give self -2); an unclipped union is wrong
with a child that outlives its parent, which §3 permits. Clip, then union
(sort by start, merge, sum), and self is never negative. The clipped-off time
is not lost: `children_outside` on the parent, `outside_parent` on the child.
An open child runs to the parent's end. Tokens and cost are counts, not
intervals: `metrics_total` is the span's own metrics plus every descendant's,
key by key. `trace.tree` nests the same report.

Money in metrics is rendered as `{ money, currency }` and `started` as text,
so the report **encodes** (`encode` refuses money and datetimes); `trace.record`
appends a span as one JSON line and `trace.recorded` reads the lines back
typed, which is how a long run keeps memory flat and how several processes'
spans reach one report.

## 6. Across processes: W3C Trace Context

`trace.traceparent(s)` emits `00-<trace_id>-<span_id>-<flags>`; `trace.adopt(text
[, tracestate])` reads the header another process sent and answers a
**value**, `{ ok, span, reason }`, because the header came from outside and
input from another process is never a raise (the `try_decode` rule). Version
`00` must be exactly 55 characters; a version above `00` is read by its `00`
prefix and must continue with `-` if longer, as the spec asks of a receiver;
`ff` is invalid; uppercase hex is invalid; an all-zero trace or span id is
invalid and the spec's instruction is to **restart**, so `ok` is false with a
fresh root in `span` and the reason. `tracestate` is carried opaque and handed
back by `trace.tracestate` for forwarding unchanged — dropping it would break
other vendors' correlation silently.

Sampling is policy above this library. A span opened is a span recorded,
whatever the flag says: opening is an explicit act, and whoever exports
decides what to keep, which `sampled` carried unchanged lets them do.

## 7. The call sites

<!-- gbasic-21 fills this section at integration: the span's failure message
constructed from the HTTP status alone; `kind` excluded as well as `reason`
because it too is provider text wearing a tidy name; on a raise the span rides
on the raised record already abandoned, since a raise cannot answer r.span;
`message` and `source` promoted out of error.details so a re-raise restores
them by name; the control that asserts an ABSENCE and perturbs the improvement
somebody would make. -->

## 8. The OTLP mapping (documented, not emitted)

| ours | OTLP Span |
| --- | --- |
| trace_id, span_id, parent_span_id | traceId, spanId, parentSpanId |
| name | name |
| kind | kind: internal 1, server 2, client 3, producer 4, consumer 5 |
| started | startTimeUnixNano (second resolution); end is started plus duration |
| status | status.code: unset 0, ok 1, error 2; status.message |
| attributes, metrics | both into attributes (OTLP has no metrics on a span); the rollup is ours |
| tracestate | traceState |
| sampled | flags bit 0 |
| self, children_*, outside_parent, open_children, metrics_total, orphan, payload | ours only |

## 9. Names the language decided

`export` is a reserved word, so the accounting verb is `report`. `write` and
`read` are builtins and a library function of either name would shadow the
builtin inside the library by the own-first rule, so the sink pair is
`record` and `recorded`.
