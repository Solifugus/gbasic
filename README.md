# gBASIC — Good BASIC

> *A future, built on the lessons of the past.*

![Byte Beaver, the gBASIC mascot, standing among a ledger, a database, a spreadsheet, a bar chart and a set of service cubes](docs/assets/mascot.png)

gBASIC — **Good BASIC** — is a **modern BASIC for business programming**: familiar control flow,
plus records, first-class functions, watchers, shared-nothing actors, and typed
values for dates, durations and money. Around it sits a working platform —
databases, a hardened web server, spreadsheets, statistics, charts, PDF
documents, native GUI and an AI stack — and seventy-nine pure-gBASIC libraries
covering double-entry accounting, loan servicing, deposits, credit analytics,
securities analysis and more. A gBASIC program is meant to be a real
application, not a demonstration.

This repository holds the C implementation of gBASIC `1.0.0`. The language
surface is finished and **frozen for 1.x**, **301 test suites** gate every
change, goldens are byte-exact, and the claims in this file that can be
measured have been. From 1.0.0 a name that works keeps
working within 1.x; [CHANGELOG.md](CHANGELOG.md) records what changed
and why, and the [documentation index](docs/README.md) marks every document
Shipped, Partial, Proposal or Record so a description of working behaviour is
never mistaken for a design.

One part *is* still experimental and says so everywhere it appears: the
business-automation-reasoning libraries (`reasoning`, `insight`, `decision`,
`automation`), which are a design laboratory rather than a toolkit.

**Platforms: Linux and Windows.** CI builds and runs the full suite on Ubuntu
24.04 LTS and current Ubuntu on x86-64, builds on Ubuntu 22.04 LTS (the oldest
supported toolchain, gcc 11), builds and tests against **musl** as a statically
linked binary, and riscv64 is a supported target.

**Windows is supported as of 0.7.0** — a signed installer and a statically
linked `gbasic.exe` that needs nothing beside it. Two shapes of install: the
**`.appinstaller`** is the one-click front door and brings the build tools with
it (about 132 MB), so `gbasic --build` works the moment it finishes; the plain
**`gbasic-<version>-x64.msix`** on its own is the lean install (about 39 MB)
for someone who only runs programs, and `--build` there names the build-tools
package when you want it. The distinction worth knowing
is that it is **built and tested by hand rather than in CI**, so it is a weaker
guarantee than the Linux figure above; `tests/run_windows_suite.sh` runs on
*every* platform, which is how a Windows-only assumption shows up on Linux too.
Two things are deliberately absent there and say so when called: POSIX
signals and the prompt's line editor. WSL2 still runs the
Linux build unchanged if you prefer it.

**macOS is not supported, and is now measured rather than untested.** The
on-demand `macos-exploration` job has been run and read: everything compiles
there except the actor transport, and of the three blockers it exposed two are
fixed (a Linux-only `recvmsg` flag, and a frame-sizing call that is a Linux
extension and *answered zero* elsewhere — which would have made every receive
look like a clean shutdown). What remains is that `AF_UNIX` has no
`SOCK_SEQPACKET` on macOS and the `SOCK_DGRAM` fallback has **no end-of-file**,
so an actor whose peer exits would hang the reader; that needs the channel layer
to carry an explicit length prefix over a stream socket, as the Windows port
does. The reference's *Platforms* section carries the measurements.

**New here?** [Tutorial](docs/tutorial.md) to learn the language ·
[Reference](docs/reference.md) for every construct and builtin ·
**[Cookbooks](#cookbooks)** for worked, runnable recipes — spreadsheets,
finance, accounting, lending, deposits, credit, charts, dates, ODBC and GUI ·
[Documentation index](docs/README.md) for everything else.

---

## Building from a clone

On Debian/Ubuntu, Fedora or Arch:

```sh
./install.sh
```

It installs the packages gBASIC builds against (asking first, and asking
separately about Qt, which is large), builds it, installs it under `~/.local`,
and runs a program to show the installed `gbasic` works. `--system` installs to
`/usr/local` instead, `--minimal` installs only what the build cannot do
without, and `--help` lists the rest. To see what is present without installing
anything, run `tools/check-deps.sh`. Other distributions, and doing it by hand,
are under [Quick start](#quick-start).

---

## A taste

```basic
people = [
    {name:"Ada", active:true},
    {name:"Grace", active:false}
]

for each person in people
    if not person.active then continue
    print(person.name + " is active")
end for

if count(people) = 2 then print("Two people loaded")
```

Values carry meaning, and modifiers validate or convert on assignment and
comparison:

<!--needs-context-->
```basic
price {USD}= 19.95
due   {date}= "2026-05-15"
name  {trimmed}= input("Name: ")

if command {caseless}= "quit" then print("Goodbye")
```

A modifier is not limited to an assignment clause: stages chain, any modifier
works as a comparison lens, and every shape works **inline** in an expression.
Dates carry a layout notation that reads the way it prints — date parts
uppercase, time parts lowercase, so `MM` is the month and `mm` the minutes — and
the same notation reads text back:

```basic
due {date "DD/MM/YYYY"}= "15/05/2026"
print {string "DDDD, D MMMM YYYY"}due

clean {trimmed; upper}= "  ada  "
print clean
print {split ","}"a,b,c"
```

Watchers are reactive blocks that fire the moment a stored value actually
changes:

```basic
total = 0

watch(total)
    print(total)
end watch

total = 1
```

G-SQL is gBASIC's own database, where a stored value comes back as the value it
was: money with its currency, an exact integer, a date. SQL is written in
blocks, a `:name` reads the variable of that name, and a connection and a block
are handles whose verbs are methods:

```basic
load gsql

database shop( file: "shop.gsql", create: true )

sql make on shop
    create table item (name string primary key, price money)
end sql

sql add on shop
    insert into item (name, price) values (:name, :price)
end sql

sql cheap on shop
    select name, price from item where price < :limit order by price
end sql

make.exec()
add.exec({ name: "apple", price: {USD}"0.50" })
add.exec({ name: "melon", price: {USD}"3.25" })

limit {USD}= 1.00
for each row in cheap
    print(row.name + " costs " + string(row.price))
end for
shop.close()
```

The [tutorial](docs/tutorial.md) covers the language properly; the
[reference](docs/reference.md) documents every construct and builtin.

---

## Status

### The language

Implemented: a hand-written lexer, Bison parser, AST and tree-walking
evaluator; strict expressions; compound assignment (`+=` `-=` `*=` `/=`);
`if`/`else if`/`else`, `consider`, `while`, `do…until`, `for … to`; the
conditional expression `a if c else b`; statements that continue across a line
break inside an unclosed `(`, `[` or `{` or after a line's last operator;
`for each` (with the index, `for each x, i in xs`) with `break`/`continue` that
may name their loop; arrays, records and nested assignment; **typed variables**
(`x:number = e` locks a variable to one type) and **shapes** (`shape account …
end shape`, a declared record type that checks and converts what it holds, and
gives `json_schema`); packed **columns** and **vectors** (float32, with
`nearest` and pgvector's distances) as value kinds; functions with literal default parameter values, programs,
libraries and `load` (with `as` to pick the qualifier); first-class function
values; methods on records and on handles (`db.close()` is `gsql.close(db)`); **prototypal objects** with per-property inheritance policies;
modifiers that validate or convert — as an
assignment clause, inline in any expression, chained with `;`, and any of them
usable as a comparison lens; watchers and locks; frame-scoped
`on error` and a suppressible warning channel; distinct `nothing` and
`unknown`; date, duration, money, file and directory values, with a layout
notation for both rendering and parsing dates; binary-safe
Unicode-aware strings; regular expressions as a value kind; bitwise builtins;
and strict RFC 8259 JSON alongside a round-tripping gBASIC dialect.

Notable absences: **no closures** (a function cannot rebind an enclosing
scalar — see [UNLEARN.md](docs/ai/UNLEARN.md)), no classes (records,
prototypes and shapes instead), and no module system beyond `load`.

### The platform

| Area | State | Needs | Details |
|---|---|---|---|
| **G-SQL** — gBASIC's own database, where a stored value is a gBASIC value | Shipped (Linux and other POSIX) | nothing | [cookbook](docs/gsql_cookbook.md) · [practices](docs/gsql_practices.md) · [reference](docs/reference.md#g-sql-module) |
| **SQLite** | Shipped | sqlite3 | [reference](docs/reference.md#sqlite-module) |
| **PostgreSQL** | Shipped | libpq | [reference](docs/reference.md#postgresql-module) |
| **ODBC** — SQL Server, MySQL, Oracle, DB2, … | Shipped | unixODBC | [cookbook](docs/odbc_cookbook.md) · [reference](docs/reference.md#odbc-module) |
| **WebClient** — synchronous HTTP/HTTPS | Shipped | libcurl | [reference](docs/reference.md#webclient-module) |
| **`http`** — the same requests without blocking, readiness delivered by the event loop | Shipped | libcurl | [reference](docs/reference.md#http-module) |
| **Mail** — RFC 5322 composition, SMTP with TLS and auth | Shipped | libcurl | [design](docs/mail_design.md) |
| **WebServer** — TLS, routing, static files, streaming, worker pool | Shipped | libssl for TLS | [reference](docs/reference.md#webserver-module) |
| **XML** — tree, lenient HTML, constant-memory streaming | Shipped | libxml2 | [reference](docs/reference.md#xml-module) |
| **xlsx** — reads, edits and recalculates real workbooks | Shipped | zlib + libxml2 | [cookbook](docs/xlsx_cookbook.md) |
| **Process** — run a child, or drive a live one | Shipped | — | [reference](docs/reference.md#process-module) |
| **`net`** — TCP and Unix sockets, TLS, UDP; **WebSockets** over it | Shipped | libssl for TLS | [design](docs/networking_design.md) · [reference](docs/reference.md#net-module) |
| **csv** — delimited files streamed a record at a time, or read as columns | Shipped | — | [design](docs/csv_design.md) |
| **zip** — read, extract and write archives | Shipped | zlib | [reference](docs/reference.md#statements) |
| **PDF** — write (`gpdf`, fonts embedded) and read, with OCR on request | Shipped | poppler-utils to read | [reference](docs/reference.md#pdf-documents-gpdf) · [reading](docs/pdf_read_design.md) |
| **SOAP** — a 1.1 and 1.2 client for vendors' services (`load soap`) | Shipped (no server) | libcurl + libxml2 | [design](docs/soap_design.md) |
| **`timer`** — periodic work on the event loop | Shipped | — | [design](docs/timer_design.md) · [reference](docs/reference.md#timer-module) |
| **Actors** — shared-nothing multiprocessing | Shipped | — | [design](docs/multiprocessing_design.md) |
| **LDAP** — bind and search against a directory | Shipped | libldap | [design](docs/ldap_design.md) |
| **Cryptography** — hashing, HMAC, AES-GCM, Ed25519, JWT | Shipped | libcrypto | [reference](docs/reference.md#cryptography) |
| **`ui`** — windows declared as data, drawn by Qt 6 or in a terminal (the `term` module's screen of cells) | Shipped | Qt 6 Widgets for windows | [design](docs/qt_gui_design.md) · [terminal](docs/tui_design.md) · [cookbook](docs/ui_cookbook.md) |

Every optional dependency is detected at build time. **The interpreter always
builds**; a missing library turns its module into a clean runtime error rather
than a build failure.

Three of these deserve a sentence more than a table row:

- **xlsx** *edits* existing spreadsheets rather than only generating new ones.
  The reader keeps every part of a workbook, including parts it does not model,
  so a save does not destroy what it did not understand. It carries a formula
  evaluator, dependency-ordered recalculation across sheets, and `xlsx.check`,
  which scores the engine against the results Excel itself cached in the file.
  Measured against 15,871 real Excel workbooks: **97.38%** of formula cells
  agree, with no disagreement at all in 91.1% of workbooks.

- **`timer`** exists because nothing else could make time pass. Every other
  source the event loop polls is request-, reply- or transfer-driven — a client
  sent something, an actor replied, a transfer moved — so periodic work had one
  spelling, `sleep` in a loop, which on the event loop means the handler never
  returns and its worker never comes back. Ticks are **coalesced, never caught
  up**, because a burst on the event loop is an unbounded queue whose symptom is
  a hang rather than a failure; what is dropped is reported instead.

- **WebServer** began as a queue-based toy and is no longer one. It now has
  TLS with SNI, a declarative `server` block with routing and captures, static
  file serving, streaming responses, a process worker pool with rolling reload,
  and request/idle timeouts with smuggling-resistant framing. A route can
  upgrade to a WebSocket (`websocket.accept`), handing the socket to the `net`
  module. It still does not do chunked request bodies, and it binds loopback
  unless asked otherwise.

### The standard library

Seventy-nine pure-gBASIC libraries in `stdlib/`. Each bullet says what backs it,
because they are not at the same maturity and a uniform list would imply they
are.

- **statistics** (`stats`) — descriptive and inferential statistics, regression
  and the GLM suite, mediation/moderation, time series, econometric
  diagnostics, finance metrics, survival analysis, meta-analysis, factor
  analysis, event studies, and causal inference (DiD, IV/2SLS).
  [Social & behavioral cookbook](docs/cookbook_social_behavioral.md) ·
  [econometrics & finance](docs/cookbook_econometrics_finance.md)
- **finance and accounting** (`finance`, `accounting`, `acctexport`, `lending`,
  `deposits`, `credit`, `scoring`) — time value of money in Excel's argument order,
  double-entry books that refuse to balance wrongly, exports for an outside
  accountant (a general bundle, QuickBooks Online, Xero and QuickBooks Desktop
  IIF, each with a manifest; [acctexport](docs/acctexport_cookbook.md)), loan servicing as an
  auditable fold, deposit interest and certificates, portfolio roll rates and
  vintage curves, and credit scorecards. Seven cookbooks, each on a harness that
  fails if the page and the code disagree: [finance](docs/finance_cookbook.md) ·
  [money](docs/money_cookbook.md) · [accounting](docs/accounting_cookbook.md) ·
  [lending](docs/lending_cookbook.md) · [deposits](docs/deposits_cookbook.md) ·
  [credit](docs/credit_cookbook.md) · [file formats](docs/finio_cookbook.md)
  and its [tutorial](docs/finio_tutorial.md)
- **charts** (`chart`) — line, scatter, area, bar, histogram, pie, heatmap and
  sparkline as deterministic SVG text, in pure gBASIC.
  [Cookbook](docs/chart_cookbook.md)
- **spreadsheet-to-database pipeline** (`grid`, `consolidate`, `dbframe`) —
  `grid` turns a messy worksheet into clean frames and reports how confident it
  is, `consolidate` merges differently-shaped sources onto one schema, and
  `dbframe` loads the result into SQLite with column types inferred from every
  value rather than the first.
- **dates and scheduling** (`dates`, `schedule`) — business calendars, date
  expressions, convention layout, appointment slots.
  [Cookbook](docs/datetime_cookbook.md)
- **EDGAR securities analysis** (`edgar`, `fundamentals`, `forensics`,
  `insiders`, `mdna`, `ownership`, `screener`) — SEC data acquisition,
  fundamentals, a forensic scorecard, ownership and insider analysis, MD&A
  extraction with an LLM analyst panel, a market screener and a watcher
  monitor. [Tutorial](docs/edgar_tutorial.md)
- **market data** (`market`) — daily price history as a frame: the input the
  finance and event-study code always needed and nothing produced.
- **a question over an estate** (`nlq`) — first increment: grounding and the
  refusals, with three pure steps an application drives. 500 tables do not fit in
  a context window, so choosing which to show is a SEARCH — and a search always
  returns a winner, so a grounding carries its own width, its near misses, and
  the words it could not match. Scored with no model and no database: 18 of
  19 benchmark questions on a 127-object estate and 16 of 19 on a 517-object one,
  scored against an answer key computed from the rows rather than from any SQL.
  Everything it will not invent is declared: synonyms, value vocabulary, format
  exemplars, derivation, and the terms an estate does not model
  ([nlq_design.md](docs/nlq_design.md)).
- **a maintenance mechanism for them** (`finio_watch`) — the design said what
  to *record* and what to do *once a revision is discovered*, and never what a
  watch source is, what checking one does, what triggers a check or what it
  emits. **It detects and never updates**: a process that modified an adapter
  would silently change how a file written in 2019 is read, so a check produces
  *work*, never a patch, and a source tripwire enforces that. It performs no
  I/O — checking is a pure function of what the caller fetched, so the whole
  mechanism is testable with no network. **a source that could not be
  retrieved is its own answer**, not a quiet "unchanged", because a watch that
  stopped working and a format that is not moving produce the same silence. And the adapters' preserved
  unknowns are finally **counted**, which is the half that finds a revision
  before any standards body announces it.
- **one list of every adapter** (`finio_all`) — because the list was built by
  hand at every call site and was missed **three times in one day** when a new
  adapter arrived, each failure landing later and separately and reporting a
  count rather than a cause. A tripwire counts what it lists against the
  adapter libraries on disk.
- **a registry of financial formats** (`finio_registry`) — what **exists**,
  how each specification can lawfully be obtained, and therefore what could be
  built next. §9 of the design asks for a *research and acquisition queue*, and
  until this the registry held two entries, both inside the adapter that
  implemented them — it recorded only what had been done. The first tranche's
  finding is the shape of the answer rather than its length: **the formats a
  small business most needs are open** (BAI2 is no longer charged for, OFX
  carries an explicit royalty-free implementation licence, FIX is free from its
  standards body, the ISO 20022 family downloads without registration) **while
  the ones behind a licence are the interchange standards** (the X12
  transaction sets, ISO 8583, Swift's MT reference guide). A blocked format
  must name what is in the way, and every claim carries a source and the date
  it was retrieved.
- **financial-format adapters** (`finio`, `finio_nacha`, `finio_camt`,
  `finio_bai2`, `finio_ofx`, `finio_pain001`, `finio_iso20022`) — the framework
  and five adapters of deliberately different shape: the ACH file
  format (94-byte fixed-width records) and ISO 20022 camt.053 bank statements
  (hierarchical XML). The second exists because §20 argues an abstraction
  surviving only one representation is a generalized parser — and it pushed
  back at once, since a hierarchical source has **no byte range**, which turned
  the location model from `{record, byte_offset, byte_length}` into a value
  with a **kind**. The document shape survived; the *record* did not, and
  should not. The third is **delimited and variable-length**, where a logical
  record spans several physical ones — and its foreign corpus was read **before
  the adapter was written**, which is why its framing is right rather than
  retrofitted. The fourth is OFX, whose 1.x is SGML-like and *not well-formed
  XML* while its 2.x is: **schema drift inside one format**, read by one reader
  over the original bytes because converting 1.x to XML would put every
  location into text the bank never sent. The fifth, pain.001, is **the first
  for a file you send** — an instruction to a bank rather than a report from
  one — which is what finally put weight on §16: a write is classified
  **representable, lossy or impossible** before anything is serialized, a lossy
  one is refused unless the caller says otherwise, and an impossible one has no
  override. The limits checked are the **scheme's, not the schema's**, because
  a file that validates is exactly the one that gets sent and comes back
  refused. The framework RETAINS the source and
  computes a value's provenance on demand, which was measured rather than
  chosen: holding it per value costs 2.79 GB for a 9.5 MB file and is also the
  slowest to answer ([financial_adapters_design.md](docs/financial_adapters_design.md) §21).
  Unknown and invalid are different answers, and the registry refuses a format
  that claims to be implemented while naming no specification. **A NACHA file
  checks itself** — every batch states its own entry count, routing-number hash
  and debit and credit totals — so the reader is held to arithmetic it did not
  supply, and the suite makes that three-way: awk recomputes the totals from
  the bytes, the control records declare them, and `finio` reports them.
  Framing is evidence rather than a setting, so the same file line-framed,
  CRLF-framed and blocked with no separator at all reads identically; and
  offsets are bytes, which Phase 0's were not.
- **a readable typed document** (`notation`) — the JSON dialect is legible and
  refuses a date, money, a duration or a file; the binary serializer keeps every
  type and cannot be read. This is both: open it in an editor, read it, edit it,
  and a date is still a date.
- **fabricated data** (`fake`) — realistic populations that are pure functions
  of (seed, index), so a fixture cannot silently rot, plus `fake.plant` for a
  clean population with a known defect in a known place.
- **business automation reasoning** (`reasoning`, `insight`, `decision`,
  `automation`) — **experimental, and more so than anything else here.** A
  design laboratory rather than a toolkit: *did anything happen, does it mean
  anything, what should be done about it, and may the software do it*. The
  architecture is closed end to end and is one function or so per layer, its
  default significance threshold is measurably anti-conservative, and every
  measurement behind it is on generated data. Read the
  [caveats in the reference](docs/reference.md) before depending on it.
  [Design](docs/automation_reasoning_design.md)
- **business rules as data** (`rules`) — **first increment, and a vertical
  slice rather than a finished library.** Typed conditions and ordered
  overrides built, validated, evaluated, condensed into one expression and
  expanded back, with a decision explanation that comes out of the same walk
  that made the decision. The point is the ordering: *when this condition
  holds, replace this target with this expression; otherwise keep what came
  before*, so an amendment can replace one named component of a contract. A
  missing fact is an answer — unresolved, naming what it waits for — while a
  rule that cannot work is an error, and the two are deliberately not the same
  state. A rule reaches only a registered whitelist of pure functions and only
  the context it was handed, so it cannot name anything in gBASIC. Not built
  yet: the textual authoring layer, live variable bindings, persistence, and
  controlled English templates.
  [Proposal](docs/gbasic-rules-library-proposal.md)
- **calling a model, and letting it call you back** (`llm`, `tools`, `agent`, `mcp`, `retrieval`) — chat
  against Anthropic, OpenAI or a local endpoint, and `tools`: one declaration
  of what a model may call, from which the published schema and the argument
  validation are both derived, so they cannot disagree. A tool that raises
  comes back as a result the model can read instead of ending the run, and tool
  bodies run in a pre-spawned worker pool rather than on the event loop. And
  `agent`, where a conversation in progress is a *value* and the loop is a pure
  step — so a run can be stored between requests and an approval can arrive ten
  minutes later on a different one.
  And `mcp`, which publishes a toolset to any Model Context Protocol client
  over stdio or HTTP through one dispatcher.
  And `estate`, a fabricated business estate whose truth is written down — one
  declaration produces both the database and the answer key, so a fixture
  cannot certify a tool for being wrong.
  And `discovery`, which reads what a database estate says about itself —
  declared facts only, across several databases at once, inferring nothing
  because an inferred relationship is a search and a search always returns a
  winner.
  And `oidc`, the OAuth 2.0 / OpenID Connect client's protocol — PKCE, the
  authorization request and ID-token validation — every function pure, so the
  attacks it refuses can be built in a test rather than waited for.
  And `identity`, G-Integrator's authority — opaque revocable sessions, a login
  transaction bound to the browser that began it, and an external sign-in
  performed *inside* the authority so no application ever holds a client secret.
  `identity.authorize` takes session evidence and derives the principal itself: taking
  one from the caller is merely redundant in-process and an authorization
  bypass the moment the authority is a service. Its storage is behind a driver
  (`identity_store_gsql` is the first), its policy is in `identity_authority`,
  and the library an application loads names no table at all — it loads one
  thing, `identity_deployment`, and reaches every verb through a single door,
  so the same program is an embedded authority or a client of
  `identity_service` over a Unix socket (`identity_local`) according to a
  configuration file and nothing else. Local credentials are `accounts`,
  which sits inside the authority as `oidc` does: registration, password
  verification, per-attempt rate limiting on two ceilings — one per account,
  one per source, because either alone is a way to lock somebody out — and one
  uniform answer for a wrong password and an unknown account, which the suite
  compares as bytes AND as time, since an answer that comes back a hundred
  times faster is an account oracle whatever it says. The suite runs the same sign-in both
  ways and diffs the two transcripts byte for byte, with the application's
  access to the database directory taken away for the socket run. A configured
  service that is not running is a refusal naming the socket, never a quiet
  fall back to a local store: what the suite measures afterwards is that no
  database exists. The second factor is TOTP and ten single-use recovery
  codes, and what the suite proves about them is the write at the end: two
  processes presenting one code, exactly one of which may win, because
  *read the counter, compare, write it back* is correct in one process and
  wrong in two. A factor's secret is sealed with AES-256-GCM before it reaches
  storage, under a key from `identity_keys_local` — a key file beside the
  database and never inside it, so a backup of one is not a backup of the
  other — and a key file that others can read, a key version a sealed secret
  names and the file does not hold, or a freshly minted key beside credentials
  that are already encrypted are each refused by name rather than worked
  around. Replacing a factor needs fresh proof of the factor being replaced, or
  a recovery code: a recently authenticated session is what having the password
  buys, and a password is what a second factor exists to be more than.
  And `otp`, one-time passwords as a second factor, where the replay guard is
  structural — `otp.check` requires the last counter accepted and returns the one it
  matched, because the argument easiest to forget is the one that must not be
  optional.
  And `retrieval`, where the permission filter and the nearest-neighbour
  ranking are one pgvector query — because ranking first and filtering after
  hands a narrowly permitted user an empty result that reads as "nothing
  matched".
  And `trace`, spans as values for any program, distributed ones included: a
  span carries its W3C trace id, the parent is the span you hold, and the caller
  keeps the list or writes each to a sink. Self time is the duration less the
  clipped union of the children's intervals, so concurrent steps cannot make it
  negative, and metrics roll up where attributes never do — attributes being an
  admitted set, so a prompt cannot reach a trace except as an explicit payload.
  And `evals`, a dataset of cases run through a pipeline, each answer scored
  by exact match, by a function or by a model as judge — the judge itself held
  to people by kappa, and two versions compared paired on the same cases. A run
  is data and a recorded run is a fixture: the judge's answers replay, so
  nothing calls a model to test one.
  And `chunk`, which cuts a document into the pieces that get embedded —
  by structure (a heading starts a chunk; a table or a code block is never
  split) and by size with overlap — every chunk carrying its file, page, line
  and byte range — and the bytes at that range are exactly the chunk's text,
  so a citation can be checked against the file it names rather than taken on
  trust. A size in tokens is a ratio the program measured, never a
  built-in constant.
  [tools](docs/tools_design.md) · [agent](docs/agent_design.md) ·
  [llm](docs/llm_design.md) · [mcp](docs/mcp_design.md) ·
  [retrieval](docs/retrieval_design.md) ·
  [the AI gap survey](docs/ai_engineering_gaps.md)
- **PDF documents** (`gpdf`, `gpdf_metrics`) — phase 1: the document, the
  core-14 fonts, text measured against the published Adobe widths, and word
  wrap that is a *measurement* rather than a character count. Written clean
  from ISO 32000. The output is **byte-deterministic** — a PDF carries a
  CreationDate and an `/ID`, and taking either from the clock would make a
  golden impossible, so a document given no creation date carries none at all.
  An unrepresentable character is **refused by name, never substituted**:
  phase 1 is WinAnsi, and putting a wrong customer name on a posted invoice is
  worse than refusing to write it. Validated by three independent readers —
  mupdf, ghostscript and poppler — because a PDF writer checked by its own
  reader proves only self-consistency.
- **benchmark and reference rates** — `finio_rates`: SOFR, EFFR, OBFR and US
  Treasury average interest rates, from the institutions that publish them, with
  no API key. A rate is kept as the publisher's own decimal text because a
  double loses padding, and the the revision field field is three-valued because "this publisher
  does not report revisions" is not "this value was not revised".
- **text out of an image** — `ocr` over the tesseract CLI. Returns words with
  boxes and confidence, never a bare string: plain OCR of a columnar report
  reorders it so an account number and its amount end up twelve lines apart,
  with the text still reading like a document. `ocr.grid` puts the rows back
  together, and what comes out is a print-image report `ari` already parses.
- **text out of a PDF** — `pdf` over poppler's programs. Every page says how
  it was read: the PDF's own text, a scan, a scan read by OCR (only when
  asked), or blank. Its words are `ocr`'s shape, so `ocr.grid` lays out both.
- **print-image reports** — `ari` parses them against a hand-written
  anchor-relative specification; `ari_advisor` is its optional Phase 4, which
  proposes better field names and never adopts one;
  `ari_discover` is the other direction: its
  **Phase 0** measures a corpus so a person can see whether a specification can
  be written for it at all, and **Phase 1** generates one and lets `ari` judge
  it — over 230 planted rows an anchor-relative field recovers **230/230** while
  a positional one recovers **147/230** and says nothing, which is the design's
  "relative structure before columns" as a measurement. Phase 0 proposes
  nothing: inference is a search, and a
  search always returns a winner, so the load-bearing check is a **null corpus**
  of structureless-but-report-shaped text where the right answer is a refusal —
  it caught 18 false positives on the first working version. Furniture detection
  scores precision and recall **1.0** against an answer key the generator
  planted, and **refuses with a reason** on a single-page report, where a header
  cannot be told from a first heading.
- **odds and ends** — `web` (routing), `frame` (data frames), `matrix`,
  `persist` (crash-safe versioned storage), `intake` (idempotent file intake —
  what arrived, what was taken), `gsql_shell` (the SQL prompt `gbasic --gsql`
  runs), `soap` (a SOAP 1.1/1.2 client for vendors' services), `filetree`,
  `crypto`, `mail`, `websocket`
  (RFC 6455 client and server over the net module).

A worked AI application lives in
[examples/steward](examples/steward/steward.bas): one route per thing a user
does, a conversation held as a value between HTTP requests, tool calls and model
calls dispatched to the same worker pool, and an approval that arrives minutes
later on a different request. It answers from recorded fixtures, so it runs with
no network and no API key.

Two larger example programs live in the repository:
[Adventure](examples/adventure/adventure.bas), a small text adventure, and
[BAG](examples/bag/README.md), a menu-driven BASIC Adventure Generator.

---

## Quick start

`./install.sh` does all of this on Debian/Ubuntu, Fedora and Arch (see
[Building from a clone](#building-from-a-clone)); this is the same by hand.
[tools/deps.list](tools/deps.list) names each dependency's package on those
three, which is where to start on another distribution.

On Linux, with a C11 compiler, `make`, `bison` and PCRE2 (`libpcre2-dev`, the
regex engine). Everything else is optional:

| Dependency | Enables |
| --- | --- |
| sqlite3 | `load sqlite` |
| libpq | `load pg` |
| unixODBC | `load odbc` |
| libcurl | `load webclient`, `load smtp` |
| libldap | `load ldap` |
| libxml2 | `load xml` (and, with zlib, `xlsx`) |
| zlib | `compress` / `uncompress` builtins, `xlsx`, compressed PDF streams |
| libcrypto (OpenSSL) | cryptography builtins, `load crypto` |
| libssl | TLS in the WebServer |
| libxcrypt | `password_hash` / `password_verify` — **optional**: where it is absent the vendored yescrypt (`third_party/yescrypt`) provides them instead, writing and reading the same `$y$` hashes. That is what the Windows build and **both Linux downloads** use; a from-source build prefers libxcrypt when it finds it. The one difference is that only libxcrypt reads the legacy `$6$`/`$2b$` schemes, and the vendored backend refuses them by name rather than answering `false` |
| Qt 6 Widgets + `moc` | the `ui` module's backend — rendering a `window` declaration. Needs **both**: Qt's signal/slot syntax is not C++, so a QObject subclass needs a generated translation unit, and Qt6 can be installed without its tools. Dynamically linked, unlike the statically linked libraries above, because Qt is LGPL-3 |
| KSyntaxHighlighting (KF6) | syntax highlighting in a `source` widget — **optional**: without it a `source` is still a working code editor and warns once (2115) that it is not highlighting, since an absent definition is invisible rather than obviously broken. Rides Qt's switch, having nothing to attach to otherwise. Detected by header and library, not `pkg-config`: KDE Frameworks ship CMake config files and no `.pc` at all |
| QtSvg (`Qt6Svg`) | `ui.render_svg`, an SVG figure as a PNG — **optional**: rides Qt's switch, and without it the verb refuses, naming the module |
| LLVM 18 or later (`llvm-config`, headers included) | `GBASIC_COMPILE=all`: each function compiled to machine code on its first call (`docs/llvm_backend_design.md` §4) — **optional and experimental**: without it the variable is accepted and every function is interpreted, which `GBASIC_COMPILE=report` says. Found by `llvm-config` under its plain or versioned name (`llvm-config-20`), not `pkg-config`, which LLVM does not ship. Dynamically linked |

```sh
make                                    # build ./gbasic
./gbasic examples/adventure/adventure.bas
```

A gBASIC source file is **`.gbas`** — a program or a library. `.bas` is read
too, for good: it is what the books teach and what every program written before
2026-12-12 is called, and `load util` finds `util.gbas` first and then
`util.bas`. `.gbas` is the default because `.bas` belongs to several BASIC
dialects at once, so an editor, a file manager and a web search all guess wrong
about it (`.gb`, gBASIC's earlier alternative, still runs, but it is the Game
Boy ROM extension).

Install it so `gbasic` is on your `PATH` and finds its standard library with no
environment setup:

```sh
sudo make install                       # /usr/local/bin + /usr/local/share/gbasic/stdlib
make install PREFIX=$HOME/.local        # or without root
```

The install path is baked in at build time, so changing `PREFIX` rebuilds only
the two objects that carry it — no `make clean` needed. `GBASIC_PATH` still
takes precedence when you want a different stdlib, which is how you work in the
source tree: `GBASIC_PATH=stdlib ./gbasic program.gbas`. Remove with
`sudo make uninstall`.

### Shipping an application

`make install` is for a developer. To hand an application to someone else,
`packaging/build-deb.sh <app-dir>` builds a `.deb` carrying **its own**
interpreter and standard library, built lean — a server application drops the GUI
toolkit, PostgreSQL, libxml2 and libcurl (measured at 48 shared libraries down to
10 while GTK was still one of them) — while using the system's OpenSSL, SQLite and
zlib rather than vendoring them, so an auditor can see them.
`packaging/example-app` is a working loopback service you can build and run.

**[docs/shipping_applications.md](docs/shipping_applications.md)** is the
guide, and it opens with the hazard worth knowing before you start: a bare
`load NAME` searches the program's own directory tree *first*, so a stray
`stats.gbas` under your application silently replaces the real one.

### Building an executable

`./gbasic --build app.gbas -o app` writes one executable: the program, every
library it loads and each library's data directory, with the functions it
reaches compiled to machine code. It answers as `gbasic app.gbas` does, starts as
fast, and is never measurably slower -- up to 3.6x faster on loops. Every
argument is the program's; gbasic's flags become environment variables
(`GBASIC_LINE_BUFFERED=1`, ...). Ship `gbasic --licenses`' text with it, and know
that **its source can be read out of it**. **[docs/aot_design.md](docs/aot_design.md)**
has the details.

- **Where it builds:** a gbasic built from source, or by `./install.sh`, on a
  machine with LLVM 18 or later (`install.sh` installs it where the system
  packages it; Ubuntu 22.04 and Debian 12 need https://apt.llvm.org). **The
  prebuilt downloads have no `--build`**, and say so.
- **Where it runs:** Linux x86-64 with the glibc gbasic was compiled against
  or newer (compile gbasic on the oldest system you ship to), and the shared
  libraries of every module that gbasic has. `make LEAN=1` builds a gbasic whose
  programs need only libc, libm and PCRE2.

---

## Command line

```sh
./gbasic program.gbas
./gbasic --tokens program.gbas       # dump lexer tokens
./gbasic --ast program.gbas          # dump the parsed AST
./gbasic --add-loads program.gbas    # print source with suggested `load` lines
./gbasic --json-diagnostics prog.gbas # diagnostics as JSON on stderr
./gbasic --check prog.gbas           # parse it and what it loads, run nothing; JSON on stdout
./gbasic --build prog.gbas -o prog   # an executable of the program (needs LLVM 18+ at build time)
./gbasic --licenses                  # the notices to ship with gbasic and what it builds
./gbasic --doc starts_with           # a builtin's, verb's or library function's entry, from this build
./gbasic --explain 1003              # what a diagnostic, error or warning code means
./gbasic --rules                     # the sixteen traps a model writing gBASIC meets first
./gbasic --line-buffered program.gbas # flush stdout per completed line
./gbasic --full-trace program.gbas   # list every frame inside a library
./gbasic --profile program.gbas      # each function's and line's runs and share of the time
./gbasic --version
```

`--line-buffered` exists for the standard Unix pipe-buffering surprise, not a
gBASIC quirk: stdio line-buffers a terminal but *block*-buffers a pipe, so a
program printing a line every few seconds looks silent until it exits, and one
killed before exiting loses whatever was still buffered. Pass the flag when
something is reading your output as it is produced. It costs roughly one
`write` syscall per line.

Flags are order-independent and imply nothing about each other. A flag-looking
argument *after* the file belongs to the program, so
`./gbasic prog.gbas --line-buffered` passes that text to `program main(args)`.

The older `use` / `--add-uses` syntax remains supported for compatibility;
prefer `load` / `--add-loads`.

A separate diagnostics language server, `gbasic-lsp`, speaks LSP over stdio and
publishes diagnostics on document sync. It is deliberately kept out of the
default target: build it with `make dev` and install it with
`sudo make install-lsp`.

---

## Tests

```sh
./tests/run_all.sh                  # the gate: every suite, discovered by glob
./tests/run_all.sh web              # or filter by substring
```

**Use `run_all.sh` rather than naming suites.** It discovers all 301 suites by
glob, and that is the whole point: a hand-maintained list is a gate that
silently shrinks. Four suites in this repository sat broken across two releases
because every list anyone ran happened not to name them. It reports a suite
that skipped *entirely* separately from one that passed, since a green line
that ran no assertions is the other way a gate quietly narrows.

Suites needing an optional dependency, a display or a service skip cleanly
rather than fail. Two are opt-in because they need a live PostgreSQL:

```sh
GBASIC_POSTGRES_TEST=1 PGDATABASE=my_test_db ./tests/run_postgres.sh
```

Tests are golden-file based — a source file beside an `.out` holding expected
stdout, compared byte for byte — except where a golden would be the wrong
instrument. Where a plausible-but-wrong answer is the failure mode, fixtures
state their own expected values and report a mismatch, because a golden records
whatever the binary said *as* the expectation and then defends it.

GUI testing beyond the headless tiers is manual, because it needs a display.

---

## Documentation

**[Full documentation index →](docs/README.md)** — every document, each marked
**Shipped**, **Proposal**, **Partial** or **Record**, so a description of
working behaviour is distinguishable from a design for something that does not
exist yet. `tests/run_docs_gate.sh` fails if a document is missing from that
index, or if the index links to something that is not there.

**Learn the language**

- [Tutorial](docs/tutorial.md) — learn gBASIC by writing programs
- [Reference](docs/reference.md) — syntax, semantics and every builtin
- [Language design](docs/gbasic-design.md) — the reasoning behind the language

<a id="cookbooks"></a>

**Cookbooks** — task-oriented, with runnable examples. Every code block and
every output block on these pages is owned by a file that is executed by the
test suite and compared byte for byte, so a page cannot drift from the product
without a test going red. Twenty-two of them:

*Money and business*

- [Money](docs/money_cookbook.md) — exact currency, 178 currencies with their
  own minor units, allocation that sums back exactly, dated FX
- [Finance](docs/finance_cookbook.md) — time value of money in Excel's argument
  order, amortization, NPV/IRR, day counts
- [Accounting](docs/accounting_cookbook.md) — a chart of accounts, a
  consultancy's month end to end, and why closing a period twice is refused
- [Accounting export](docs/acctexport_cookbook.md) — a month of invoices,
  payments, fees and payouts handed to an accountant: a general bundle,
  QuickBooks Online, Xero and IIF, with a manifest per batch
- [Lending](docs/lending_cookbook.md) — a loan's conventions, servicing as an
  auditable fold, payoff, underwriting, posting to a ledger
- [Deposits](docs/deposits_cookbook.md) — compounding versus crediting, the
  three balance methods, tiered rates, certificates
- [Credit analytics](docs/credit_cookbook.md) — delinquency, roll rates,
  vintage triangles, charge-offs and recoveries
- [Financial file formats](docs/finio_tutorial.md) — a morning's files from a
  counterparty, worked end to end — and its
  [cookbook](docs/finio_cookbook.md): ACH, BAI2, ISO 20022 and OFX through one
  framework — what a value came from, what was not claimed, and why a write is
  refused

*Data and presentation*

- [Spreadsheets](docs/xlsx_cookbook.md) — read, edit, recalculate and save real
  workbooks
- [G-SQL](docs/gsql_cookbook.md) — gBASIC's own database, from a first table
  to the practices a production program needs
- [Databases over ODBC](docs/odbc_cookbook.md) — SQL Server, MySQL, Oracle and
  the rest through one module
- [Charts](docs/chart_cookbook.md) — line, bar, pie, heatmap and sparkline as
  deterministic SVG text
- [Dates, durations and scheduling](docs/datetime_cookbook.md) — business
  calendars, date expressions, appointment slots

- [Database discovery](docs/discovery_cookbook.md) — what an estate says about
  itself: impact, lineage across hops, and the facts a person writes down
- [Questions in English](docs/nlq_cookbook.md) — grounding a question against a
  catalog, its near misses, and what it refuses to guess

*The AI stack*

- [The AI stack, end to end](docs/ai_cookbook.md) — a folder of documents
  chunked, embedded and stored in G-SQL's vector column, searched with the
  permission filter in the ranking, answered by an agent with tools and over
  MCP, traced, evaluated, and two versions compared; no recipe calls a model
- [Chunking with provenance](docs/chunk_cookbook.md) — a document cut by
  structure and by size, every chunk the bytes its range names, pages, a size
  in tokens by a measured ratio, what to embed and what to cite
- [Evaluation](docs/evals_cookbook.md) — cases, a run with each raise kept,
  scores by exact match, a function or a recorded judge, kappa against people,
  two versions paired by case
- [Tracing](docs/trace_cookbook.md) — spans as values, self time by the
  clipped union of children, errors and unfinished spans kept visible, the
  admitted attributes, a trace across processes, a sink

*Applications and analysis*

- [Windows with Qt](docs/ui_cookbook.md) — a declarative `window` block
  rendered with Qt 6: a form bound to a record, a list feeding it, menus,
  layout, tabs, theming, a code editor, a window built from data, and the
  event loop that keeps gBASIC's own work running while Qt holds the thread
- [EDGAR securities analysis](docs/edgar_tutorial.md) — build a forensic
  dossier on a filer
- Statistics: [social & behavioral](docs/cookbook_social_behavioral.md) ·
  [econometrics & finance](docs/cookbook_econometrics_finance.md)

**Ship it**

- [Shipping applications](docs/shipping_applications.md) — turning a `.gbas`
  program into a `.deb` a customer installs

**Writing gBASIC with an AI agent**

gBASIC diverges from QBasic/VB intuition in ways that fail *silently*. Start at
[docs/ai/START-HERE.md](docs/ai/START-HERE.md), then
[UNLEARN.md](docs/ai/UNLEARN.md).

**What shipped, and what bit us**

- [CHANGELOG.md](CHANGELOG.md) — what is in each release
- [DOGFOOD.md](DOGFOOD.md) — every limitation and surprise hit while actually
  using gBASIC, with the workaround

---

## Limitations

Known edges, stated plainly rather than discovered later:

- the evaluator is tree-walking and not optimized — fast enough for business
  workloads, not a JIT
- there are no closures; a function cannot rebind a variable in an enclosing
  scope, and doing so silently creates a local instead (it warns)
- the WebServer does not do chunked request bodies, and WebSockets offer no
  extensions (no `permessage-deflate`)
- the business-automation-reasoning libraries are a design laboratory, and
  every measurement behind them is on generated data
- `nlq` is a first increment: grounding scores 18 of 19 benchmark questions on a
  127-object estate and 16 of 19 on a 517-object one, and a real 4B model's SQL
  answers 7 of 10 correctly. That is **not enough to render a figure
  unattended** — it is enough to propose a query for a person to confirm, which
  is what the disclosed alternatives and the returned SQL are for
- optional modules depend on platform libraries, and a missing one turns its
  module into a clean runtime error rather than a build failure
- diagnostics and tooling are still developing
- pre-1.0: module APIs and language details may still change

[DOGFOOD.md](DOGFOOD.md) is the running log of every limitation and surprise
hit while actually writing gBASIC, with the workaround — and its accepted
limitations are executable, so a bullet that stops being true fails a test.
Check a document's status in the [index](docs/README.md) before relying on a
design proposal as an available feature.

---

## Version

```sh
./gbasic --version        # gBASIC (Good BASIC) 1.0.0
```

That is a release built from its tag. Any other build names its revision, so
it cannot be mistaken for the release: `gBASIC (Good BASIC) 1.0.0+99341ab`. A build from a
source tarball, which has no git history, says the version alone. Uncommitted
changes are not marked: the revision is the commit the tree was built from.

## Contributing

Issues, bug reports, questions and **code contributions** are welcome.
Contributions are inbound=outbound under Apache-2.0 — you offer a change under
the same license the file already carries, and no separate agreement is needed.
See [CONTRIBUTING.md](CONTRIBUTING.md) for how to build and test, and the house
rules the codebase is held to.

## License

gBASIC is **Apache-2.0**, all of it. Every file declares that in its own header;
the map is **[LICENSING.md](LICENSING.md)**.

| | License |
|---|---|
| The language, the interpreter, and the whole standard library | **[Apache-2.0](LICENSE)** |

**Write gBASIC programs, embed the interpreter, build a product on any of it and
ship it closed-source — nothing here restricts you.** That includes the entire
xlsx engine (reading, writing, evaluating and recalculating spreadsheets), the
spreadsheet-to-database pipeline, and the EDGAR securities suite.

Ten libraries were AGPL until 2026-09-27, with a commercial license offered
beside them. That split is retired, not adjusted: copyleft on a library in an
interpreted language's standard library reaches into the *caller's* program,
which is the direction only the caller can see. [LICENSING.md](LICENSING.md)
records the argument.

    Copyright 2026 Matthew C. Tedder

See [NOTICE](NOTICE).
