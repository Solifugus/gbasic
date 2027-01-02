# gBASIC 1.1: the compiler and testing proposal (Blood comparison)

**Status:** Matthew's proposal, parked for 1.1 review. Not a specification and
nothing here is built. Received 2026-12-27, filed 2027-01-01 after Matthew asked
where it was — it had been sitting in `~/Downloads` under a title that does not
say "Blood", which is why neither of us could find it. §10 below is this
project's assessment, added on filing; everything above it is the proposal as
received, unedited.

---


**Design proposal for review · 27 December 2026 · Draft 1**  
For gBASIC, gBASIC Studio and coding assistants

## The decision in brief

Give a programmer the ability to point to a function and ask four questions in plain English.

1. Where is this defined, and who calls it?
2. What might it read, change or send?
3. Which tests would exercise my change, and why?
4. How certain is the answer?

**I recommend shipping the first question in 1.1, along with an explanation of what the compiler could and could not determine.** Add a small experiment for the second and third questions. Keep every existing release check. Decide whether to save analysis between sessions after measuring what actually takes time.

This is a narrower recommendation than the initial Blood comparison. Reviewing the gBASIC 1.0.0 release revealed two important facts. Much of the machinery already exists, and the project promises a stable language surface throughout 1.x. All new commands, reports, screens and file formats below are proposals. None require a new keyword.

### What to take from Blood

Blood gives developers quick feedback by reusing earlier checks. It also makes outside services visible, lets tests substitute those services, and helps find small examples of incorrect behavior. Those ideas can be adopted independently. A new memory management system, a replacement compiler or a port of Blood would contribute little to the first four questions.

**Reading guide.** Sections 1–2 show the experience and explain what already exists. Sections 3–6 unpack the ideas. Sections 7–9 describe how to implement, measure and review the proposal.

## 1. A change you can follow from beginning to end

Imagine a gBASIC program that imports invoices, creates statements and sends them to customers. It also has a preview button. A customer reports that an invoice for exactly $100 received no discount. The business rule says invoices of **$100 or more** qualify for $5 off.

The developer changes “greater than $100” to “greater than or equal to $100” in a function called Discount. Here is what a proposed **Show impact** action in Studio would display. All names and results in this example are fictional.

> **Discount · pricing.gbas, line 18**  
> Called directly by InvoiceTotal.  
> Used indirectly by PreviewStatement and SendStatement.  
> Discount itself has no known external operations. SendStatement can send mail.  
> Suggested tests cover $99.99, $100.00, $100.01 and the statement preview.  
> One custom report chooses a pricing function at runtime. Its use of Discount is uncertain. Include all custom report tests.

Three details matter. The user sees why a preview could change. The user can distinguish calculating a price from sending a message. And the tool admits when it cannot establish the complete list of callers.

| Invoice amount | Old total | Required total | What the example catches |
|---|---:|---:|---|
| $99.99 | $99.99 | $99.99 | Applying the discount too early |
| $100.00 | $100.00 | $95.00 | Excluding the exact threshold |
| $100.01 | $95.01 | $95.01 | Breaking previously eligible invoices |

These expected values come from the business rule. The compiler cannot deduce whether the business meant “over” or “at least.” A human supplies the rule. The tools help find affected code and check the examples repeatedly.

## 2. What gBASIC already knows

The following are documented in the **v1.0.0** release. You can try the commands today with the appropriate program file or installed executable.

| Existing facility | What it means in everyday use | Proposed extension |
|---|---|---|
| `gbasic --check app.gbas` | Reads the program and its loaded code, checks calls and reports findings in JSON without running the application. | Retain the relationships discovered while checking and make them searchable. |
| `gbasic --json-diagnostics` | Supplies structured error information that another program can read. | Keep today's output stable. Give new queries their own versioned response. |
| `--doc starts_with`, `--explain 1003`, `--rules` | Explain built-ins, diagnostic codes and common mistakes. | Extend discovery to the user's own functions and callers. |
| `gbasic-lsp` and `libgbasic` | The editor can report problems as you type using the language library. | Let the editor navigate relationships using that same analysis. |
| `--profile` | Measures which functions and lines actually ran and where time went. | Investigate whether test runs can export just the identities of functions reached. |
| `./tests/run_all.sh` | Finds the project's test suites automatically and can filter them by substring. | Add a separate development recommendation. Preserve automatic discovery and the full gate. |

**Why preserve discovery?** The test runner records a real incident in which three suites stayed broken because a maintained list missed them. A clever test selector could recreate that problem. The full runner must continue to discover every suite independently.

There are two audiences here. A gBASIC application author needs to test invoices. A gBASIC maintainer changing the C implementation of the compiler needs to test the language itself. A map of calls between invoice functions cannot tell us which programs a C parser change might break. Keep those decisions separate.

## 3. A searchable map of the program

### What is a semantic index?

Think of the difference between searching SQL scripts for the word Customer and asking a database which views depend on a particular Customer table. A text search also finds comments, strings and unrelated objects with the same spelling. A **semantic index** records what a name means at each place it is used.

A **symbol** is a named thing, such as a function. A **reference** is a place that uses it. A **call graph** is the collection of links from functions to the functions they call. Reading those links backwards answers “Who calls me?”

For the invoice program, the compiler could expose these facts as rows.

| Caller | Calls | Evidence |
|---|---|---|
| InvoiceTotal | Discount | Direct call at billing.gbas line 42 |
| PreviewStatement | InvoiceTotal | Direct call at preview.gbas line 11 |
| SendStatement | InvoiceTotal | Direct call at mail.gbas line 29 |
| CustomReport | Function chosen by a plug-in | Target unknown until execution |

**A direct caller** is one step away. **An indirect caller** reaches the function through one or more intermediate calls. Studio should show the steps so a user can inspect the reasoning.

gBASIC can pass functions around as values. Watchers can react to changes, and actors can receive messages. A simple list of named calls will miss some of those relationships. Start with directly resolved calls. Mark uncertain links explicitly and show which forms of behavior the report covers. Never turn “no resolved callers found” into “safe to delete.”

### Does this need a database?

A persistent index simply means that the map survives closing Studio. Its value is faster reopening and less repeated work. It also creates a new failure mode. Yesterday's answer can look perfectly credible today.

Start with an in-memory map for the open workspace. If measurements justify persistence, try a disposable local GSQL database per workspace. Store definitions, references, source locations, file fingerprints, analysis settings and the compiler version. A fingerprint is a compact way to detect whether content has changed. Source files remain authoritative. Deleting the database must only cost time to rebuild it.

Keep unsaved text in a private editor snapshot. A command reading saved files should identify its own snapshot. If the two differ, Studio should say so before displaying results together.

## 4. Describing what a function can do

### Effects, services and failures

An **effect** is an interaction beyond calculating a result from arguments. Reading a file, consulting the clock, updating a table and sending mail are effects. A **service** supplies the operation, such as a clock or mail sender. A **failure** describes how an operation can go wrong, such as a missing file or a refused connection.

| Function | What it may do | What could go wrong |
|---|---|---|
| Discount | Arithmetic on the amount supplied | Invalid input under the application's rules |
| LoadPrices | Read a file | Missing file or malformed amount |
| PreviewStatement | Call LoadPrices and format output | May inherit the price-loading failure |
| SendStatement | Load prices and submit mail | May also encounter a mail delivery error |

If PreviewStatement calls LoadPrices, its file dependency is **transitive**. It comes through another function. A useful report would show the path to the file operation. It should distinguish a possible failure inside a helper from one the helper handles and passes back as an ordinary result.

**Recommendation for 1.1.** Annotate a small set of known library operations internally. Begin with file reads, file writes, database reads, database changes and network operations. Propagate possible effects through known calls. Mark unclassified operations unknown. Start failure reporting with documented possibilities at the operation itself. Defer claims about which errors escape a function until the analysis understands handlers.

Blood lets authors declare required services and possible failures in source. The earlier suggestions for new gBASIC words such as `requires` and `mayfail` were conceptual. I would first see how much useful information can be inferred while leaving existing source untouched.

### How would a test replace a service?

Suppose SendStatement sends real email. To test it safely, separate preparing the message from sending it. Pass the sending function as a value. The real application supplies its mail routine. A test supplies a recording routine that saves the recipient and body in memory. This is called **dependency injection**. The caller chooses which implementation to use.

A useful test then checks that exactly one message was recorded, addressed to a fictional customer, with a total of $95.00. A second replacement can simulate delivery failure to check the retry behavior. This can be explored with ordinary gBASIC functions before considering dedicated syntax.

A report about effects is advisory. It cannot prevent real mail from leaving the machine. Keep inspection read-only. Run tests separately with isolated fixtures, no production credentials and external access disabled where the test environment supports it. A replacement mail routine alone cannot control an unrelated library that opens a network connection.

## 5. Faster feedback without losing tests

There are three different ways to save time. They require different evidence.

| Technique | Work saved | Example |
|---|---|---|
| Incremental checking | Repeating analysis of unchanged code | Reuse a parsed, unchanged pricing file when editing a report. |
| Test selection | Running unrelated tests | Suggest invoice tests before spreadsheet tests. |
| Result reuse | Running a selected test again | Reuse a prior pass only if every relevant input is known and unchanged. |

**For 1.1, recommend tests and run them fresh.** A clock, configuration file, database row or environment variable can change even when the source stays the same. Saving a previous pass as if it were a new result is the riskiest optimization.

### Where do the test relationships come from?

Start with ordinary test programs in a sample application. Discover the available tests by convention in a designated test directory. Record their entry points. Follow known calls to build the first map. Later, observe which functions each test actually executes. That observation is called **coverage**.

A test run yesterday might never have entered the discount branch. Today's edit might make it reachable for the first time. Observed coverage can add useful evidence, but lack of coverage cannot rule a test out.

### What happens after an edit?

1. Compare the previous and current source snapshots. Keep the old relationships long enough to detect removed or renamed functions.
2. Find callers in both maps. Include relevant test entry points and any tests known to have executed the changed code.
3. Expand the selection for uncertain calls, changed shared data or incomplete information. If the boundary is unclear, recommend the entire application suite.
4. Explain each selection. Show counts for discovered, recommended, executed, failed and unrun tests separately.
5. During evaluation, run the full suite anyway and compare outcomes. Investigate every failure outside the recommendation.

A change to a function's name or arguments can invalidate callers even before execution. A change to its calculation can leave every call valid while changing customer totals. That is why successful checking and passing tests answer different questions.

**Example display**  
“12 tests discovered. 4 recommended. 4 ran and passed. 8 have not run. Full verification pending.”

## 6. Three ways to describe correct behavior

### Example tests

An example gives a specific input and an expected answer. Start with the three invoice amounts in section 1. Put the cases in a small table and have a normal gBASIC program compare expected and actual values. Report the inputs and both values on failure. A small library and runner can provide the convenience of integrated tests without reserving a new word such as `test`.

### Property-based tests

A **property** is a rule that should hold for many inputs. Generate nonnegative amounts in whole cents within a stated range, then check that the total never exceeds the original amount and that the reduction is always either zero or exactly $5.

Both rules still pass with the original threshold bug. Add a stronger rule for every eligible amount, including exactly $100, and explicitly include boundary cases. Keep the example tests too.

When a generated case fails, the runner can try simpler inputs until it finds a small case that still fails. This is **shrinking**. If a bug affects all eligible amounts, a failure at $8,291.36 might shrink to $100.00. Save the final input and the **seed**, the number used to reproduce the sequence of generated examples.

**Suggested scope.** Prototype this as a library for integers and money. A general generator for nested records can wait.

### Model checking

Suppose a statement moves from Draft to Approved to Sent. A reviewer can cancel it before sending. The rule is that a cancelled statement must never be sent. A **model** is a simplified description of the allowed states and actions. A model checker explores the reachable combinations in that description.

Include a pending mail queue and it may find this sequence. A user approves the statement, a worker queues it, the user cancels it, then the worker sends the queued message without rechecking. That sequence becomes a useful regression test.

A model that leaves out the queue cannot uncover this bug. The guarantee applies only to the states, actions and limits represented in the model. I would defer general model checking and first try a small, separate workflow experiment.

## 7. How the pieces fit into Studio

Build one read-only analysis interface in or beside `libgbasic`. Reuse the checker's decisions about names and calls. The command line, editor and assistant should ask the same implementation for answers. The prototype must first determine which facts the checker retains and which it currently discards.

| Consumer | What the programmer sees |
|---|---|
| Command line | A concise explanation, with optional structured JSON for scripts |
| Language Server Protocol (LSP) | Editor actions such as go to definition and find references |
| gBASIC Studio | A Show impact panel with clickable source locations and reasons for uncertainty |
| Model Context Protocol (MCP) | A workspace-scoped assistant query returning the same facts in small, ordered batches |

LSP lets editors ask language tools questions. MCP lets an assistant ask an application for tools or information. Neither needs its own gBASIC parser.

### Proposed command line for discussion

The following commands illustrate the interface. They do not ship in 1.0.0.

```sh
gbasic --inspect Discount app.gbas
gbasic --callers Discount app.gbas
gbasic --impact Discount --json app.gbas
```

Keep all options before the program file, as required by the existing argument convention. If two libraries define Discount, return the matching definitions and let the user choose. Studio can use the symbol under the cursor to avoid ambiguity.

A compact, illustrative response for the invoice example follows.

```json
{
  "schema": 1,
  "snapshot": "saved-42",
  "symbol": {"name": "Discount", "file": "pricing.gbas", "line": 18},
  "directCallers": ["InvoiceTotal"],
  "indirectCallers": ["PreviewStatement", "SendStatement"],
  "complete": false,
  "unknowns": ["CustomReport selects a function at runtime"],
  "testPlan": {"mode": "recommendation", "executed": false}
}
```

A real response should include qualified identities and source locations for callers, reasons for each proposed test and a way to fetch additional results. Keep requests inside the selected workspace roots. Return only the requested information. A query must never run application code, launch tests or change a file.

**A useful first Studio interaction.** Select Discount, choose Show impact, expand PreviewStatement, then click InvoiceTotal to inspect the call. The assistant should be able to explain those same steps and point to the same lines. Running tests remains a separate action governed by Studio's existing execution settings.

## 8. Implementation order and release criteria

| Stage | Deliverable | How to decide whether it works |
|---|---|---|
| 1.1 core | In-memory definitions and resolved calls, reverse lookup, source locations and explicit uncertainty | Check known answers for duplicate names, recursion, broken edits, deleted functions, watchers and function values. Inspection runs no user code. |
| 1.1 core | Command-line query plus one Studio view and a read-only assistant adapter | The same saved snapshot produces the same locations and uncertainty across clients. Older diagnostics and command behavior remain compatible. |
| 1.1 pilot | A small application test harness, sample service replacements, effect summaries and test recommendations | Demonstrate the invoice change, introduce deliberate errors and compare recommendations with every full run. |
| Conditional | Disposable GSQL index and reuse of unchanged analysis | Measure reopening and edit times before and after. Verify that deleting or corrupting the index produces a correct rebuild. |
| Later review | Source declarations, cached test verdicts, general model checking and broader generators | Require evidence that the simpler tools leave an important problem unresolved. Review source compatibility separately. |

### What to measure

Use a small script, a multi-file business application and a large workspace. Record the machine, build, file count and test count. Compare a fresh start, reopening, editing a function body, renaming a function and changing a shared library. Measure time to first useful answer, memory use, tests suggested, full-suite duration and failures missed.

Report the median and the slowest five percent of interactions so an occasional long pause is visible. Blood's reported incremental timing is an example of what to measure. It is not a performance target for gBASIC.

For correctness, compare each incremental answer to analysis rebuilt from scratch. Test stale editor buffers, changed library search paths and compiler upgrades. If the answers disagree, discard the cached result. If a recommendation misses a failing test, preserve that case and broaden the fallback before relying on the selector.

For changes to gBASIC itself, retain the repository's complete release process, including automatic suite discovery and byte-exact expected output checks. No pilot result authorizes a skipped release check.

## 9. Decisions for review

| Decision | My recommendation | Reason |
|---|---|---|
| Should 1.1 introduce new syntax? | Keep source unchanged. | Preserve the existing 1.x commitment and learn from actual use. |
| Which feature should come first? | Show callers with evidence and uncertainty. | Useful immediately to a person reading unfamiliar code and an agent preparing an edit. |
| Should the compiler require a running database? | No. Start in memory. | Keep single-file use simple and measure the value of persistence. |
| Should tests be skipped automatically? | Keep recommendations advisory. | Early call maps will be incomplete, especially for dynamic behavior. |
| What should be cut if time is short? | Defer persistent storage, effect inference and generators before cutting accurate source locations or uncertainty reporting. | A smaller, trustworthy answer is easier to use and verify. |

**My proposed first milestone** is a demonstration in which a programmer opens the invoice example, changes one comparison, sees both affected statements, runs a failing boundary test, corrects the comparison and sees the test pass. A second demonstration changes the pricing function indirectly through a function value. The tool should explain the uncertainty and widen its recommendation. Both demonstrations matter.

## Sources and limits

The baseline comes from the tagged gBASIC release. The Blood references describe a moving pre-alpha project. This proposal draws on documentation and repository review. It does not report a compiled prototype, a full audit of compiler internals or local benchmark results.

- [gBASIC 1.0.0 README](https://github.com/Solifugus/gbasic/blob/v1.0.0/README.md) — compatibility, commands, language server and test process.
- [gBASIC 1.0.0 changelog](https://github.com/Solifugus/gbasic/blob/v1.0.0/CHANGELOG.md) — call resolution and diagnostics.
- [gBASIC test runner](https://github.com/Solifugus/gbasic/blob/v1.0.0/tests/run_all.sh) and [build file](https://github.com/Solifugus/gbasic/blob/v1.0.0/Makefile) — suite discovery and the relationship between the language library and editor server.
- [Blood project overview](https://github.com/anomalyco/blood/blob/dev/README.md) — incremental checks, service substitution, generated tests and finite models.
- [Blood language guide](https://github.com/anomalyco/blood/blob/dev/skills/blood/SKILL.md) — service and failure signatures, local store and the distinction between focused testing and full checks.

---

## 10. Assessment against the tree (added 2027-01-01 on filing)

The proposal's §2 claims "much of the machinery already exists." **That is
checkable, and it understates the case in three places and overstates it in
none.** Measured against this commit, not read from the release notes.

### Already built, in pieces

| The proposal asks for | What exists today |
|---|---|
| "Retain the relationships discovered while checking" | `--check` **already resolves every call** — `tests/run_check.sh`'s *calls* and *corpus* tiers hold all 1,410 files to it. It prints nothing when clean, so the facts are computed and **discarded**, which is exactly where the proposal guesses the prototype must start. |
| "definitions, references, source locations" | **`source_outline(text)` is a builtin**, answering every declaration with kind, name, byte range, line and column, and a parent id — not a plan, a shipped value any gBASIC program can read (`tests/run_outline.sh`). `source_sections` and `source_comments` sit beside it. |
| "Investigate whether test runs can export just the identities of functions reached" | **No investigation needed.** `GBASIC_PROFILE_HZ=0 gbasic --profile=FILE.json` already writes each function reached with its call count and no sampling thread at all. Measured on a two-function program while filing this: `[("discount", 1), ("invoice_total", 1)]`. Per-test observed coverage is available now, for the cost of one environment variable. |
| "Extend discovery to the user's own functions" | `--doc NAME` already answers for **a library function**, reading its signature and comment from the file a `load` would read. Callers are the missing half, not functions. |
| "Add a separate development recommendation [to the test runner]" | `run_all.sh --changed` has done derived test selection since 2026-10-18, calibrated on a real miss, and `--library` (2027-01-01) is the stamping narrow gate. The proposal's own warning — that a clever selector could recreate the three-suites-missed incident — is why `--changed` is **derived from `git diff` rather than listed**, and why it never stamped until the allowlist in `tools/library_only.sh` made the narrow case decidable. |

So the genuinely missing pieces of stage 1 are narrower than the proposal
assumes: **the reverse edge ("who calls me") and the marking of uncertainty.**
Definitions, locations, call resolution and observed coverage are all present;
none of them is joined up, and `--check` throws its half away at exit.

### Where I think it is right

- **"Recommend tests and run them fresh."** Result reuse is the one technique
  whose failure is invisible: a cached pass is indistinguishable from a real
  one, and the thing that changed may be a clock, a row or an environment
  variable. This project has the mirror of that lesson written down already —
  a golden that was wrong when it was recorded never fails — so a cached
  verdict would inherit the same blind spot without the golden's one virtue of
  being readable.
- **"No pilot result authorizes a skipped release check."** Exactly the
  standing rule: `tools/push_ready.sh` is the only thing that authorizes a
  push, and it reads stamps that only a full gate — or, now, a narrow gate over
  a history it can prove is library-only — can write.
- **Inference over existing source, not new keywords.** `requires`/`mayfail`
  would spend the 1.x compatibility promise on a guess about what annotation
  people will want. The effects table in §4 can be derived from the module
  surface this repo already publishes (`gbasic --capabilities` lists it) and
  marked unknown elsewhere, which costs no syntax and can be wrong safely.
- **"Never turn 'no resolved callers found' into 'safe to delete'."** gBASIC
  passes functions as values, dispatches methods on records and spawns actors
  by bare name; `tests/run_jit.sh`'s *values* tier exists because a call
  through a value resolves by a different road from a plain call. A caller
  index that did not say so would be most confident exactly where it is least
  reliable.

### Where I would push back

- **The invoice example's `$100.01` row is wrong as written.** It gives the old
  total as `$95.01` and the required total as `$95.01`, calling it "breaking
  previously eligible invoices" — but under both the old rule (`> 100`) and the
  new one (`>= 100`) that invoice is eligible and the answer is unchanged. It is
  a *control*, not a catch: the row that proves the fix did not break what
  already worked. Worth relabelling, because a table of three boundary cases
  whose middle row is the only real one is the shape that teaches people to
  write two tests and call it a boundary.
- **The persistent index is a bigger risk than "a new failure mode."** The
  proposal already says "yesterday's answer can look perfectly credible today",
  and that is the same defect class as a cached test verdict, which it
  recommends against. I would hold the index in memory for 1.1 and revisit
  only with a measurement that reopening actually hurts.
- **"One read-only analysis interface in or beside `libgbasic`"** is right, but
  "beside" is doing a lot of work. `libgbasic.a` is the front end — lexer,
  parser, AST, and `eval.c`'s reporting sink — and the call resolution the
  proposal wants to harvest happens in `src/eval.c`, which is the runtime and is
  not reentrant. Whether these facts can be produced *without running anything*
  is the first question the prototype must answer, and `--check`'s existence
  suggests the answer is yes, since `--check` resolves calls and runs nothing.

### Suggested first step, if it is taken up

Have `--check` **emit what it already computes**: one JSON line per resolved
call site with caller, callee, file, line and a `resolved` flag. No index, no
database, no new analysis — only the discarding removed. That is measurable in
a day, it makes the reverse edge a `sort` away, and it would tell us what share
of real call sites resolve statically before anybody designs a schema for them.
