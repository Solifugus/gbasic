# COOKBOOK — one blessed gBASIC idiom per task

Each entry names the idiom, states the one thing to get right, and points at a
**wired, suite-verified** file you can read and run. The cookbook references code;
it never contains it (an executable-docs gate, `tests/run_docs_gate.sh`, asserts
every referenced file exists and is wired into a suite). Read the referenced file
for the exact, working form. For what will surprise you, read `UNLEARN.md` first;
for error handling, `ERRORS.md`.

## Language constructs

- **Convert at the boundary with a type lock** *(added 2026-11-03)* — where
  text comes in (a form field, a CSV cell, a query string, a parameter), write
  `qty:number = form.qty` rather than `qty = number(form.qty)`. The lock keeps
  converting on every later `=`, refuses what does not convert (naming the
  lock), and makes `qty = "3"` compare as numbers. Parameters and returns take
  the same types: `function line_total(qty:number, price:money(USD)):money(USD)`.
  The types are gBASIC's (`number`, `string`/`text`, `boolean`, `date`, `time`,
  `datetime`, `duration`, `money(USD)`, `file`, `dir`), never `int` or `str`.
  → `tests/typed_lock_test.bas`, `tests/typed_function_test.bas`
- **Branch** — `if/else` blocks; one inline statement may follow `then`/`else`.
  → `examples/if_else_test.bas`, `examples/inline_if_test.bas`
- **Chain conditions** — `else if`, closed by a SINGLE `end if` however many
  rungs. Rungs may be inline or blocks; a trailing `else` is optional. Prefer
  `consider` when every branch tests the same subject — it names the subject
  once. → `examples/else_if_test.bas`
- **Dispatch on a value** — `consider` evaluates the subject once and runs the
  first matching `if <value> then` branch; `break` exits the consider, not an
  enclosing loop. → `examples/consider_test.bas`
- **Loop** — counted `for i = a to b [step c]` (inclusive `to`, bounds read
  once, counter keeps its last value), `while`, and post-test
  `do … until c` (a STOP condition; there is no continue-condition form,
  because it is `until not c`) — all with `break`/`continue`. No `repeat … until`
  (`repeat` is a builtin). → `examples/for_range_test.bas`,
  `examples/do_loop_test.bas`, `examples/while_break_continue_test.bas`
- **Iterate a collection** — `for each x in coll … end for` (or `next x`).
  Preferred for
  readability; indexing in a `while` loop is linear too, and has been since
  arrays became copy-on-write (cost pinned by `tests/run_arridx.sh`).
  → `examples/for_each_test.bas`
- **Array value semantics** — assignment, argument passing and mutation are
  independent at any depth, over a shared refcounted store; indexing and
  `append` are linear, which `tests/run_arridx.sh` fails if it stops being true.
  → `tests/arridx_test.bas`
- **Large integers are exact** *(0.6.0; completed 0.8.1)* — a decimal or hex
  integer literal that fits int64 is EXACT, and so is `number("…")` on integer
  text and a count from `len`/`count`/`byte_count`/`find`/`epoch`. ONE RULE
  carries it: a function that **picks** a value preserves exactness, one that
  **calculates** is exact when both operands are exact and the answer is an
  integer that fits. So `+ - *`, unary minus, `sum`, `pow` (non-negative
  exponent) and `mod` are exact; `min`, `max`, an odd `median` and a
  `percentile` on a data point hand back **your own element**; `abs`, `floor`,
  `ceil`, `round` and `sign` are the identity on an integer; and `sort` ORDERS
  two exact integers that round to the same double.
  INEXACT by decision: a fraction, an EXPONENT literal (`1e16`), any mixed
  expression, and **anything that divides** — `/`, `mean`, an even `median`, an
  interpolated `percentile` — plus the roots and logarithms. Comparison is
  mathematical, so `9007199254740993 = 9007199254740992.0` is false. Overflow
  degrades with warning 2112 rather than refusing.
  → `tests/exact/exact_test.bas`
- **An aggregate over ragged data** — `sum(rows.amount)` SKIPS absences and warns
  (2111); `mean` divides by the PRESENT count; all-absent answers `unknown`, not
  0; `sum([])` still raises. `count` is COUNT(*) and `count(present(x))` is
  COUNT(col). `present(x)` is also the warning's opt-out — it leaves nothing to
  skip, so it is silent without disabling other warnings.
  → `tests/absence/absence_test.bas`
- **`mode` answers a LIST** — every tied value, or `unknown` when nothing repeats.
  It used to return the first element, which on money or any price list is always
  "an answer". Accepts text, which is the case it is actually wanted for.
  `first(mode(x))` if you want one. → `tests/absence/absence_test.bas`
- **An absence sorts LAST**, and the two absences are not ordered against each
  other (ruled 2026-10-07; `frame.sort_by` and core `sort` agree now).
  → `tests/run_absence.sh`
- **Set operations on lists** — `a excluding b` and `a intersecting b`, infix
  word operators since 0.6.0 (both words are now reserved). Filters over the LEFT
  side, so its order and duplicates survive; membership is the same `=` that
  `contains` uses, so records compare by value. Two lists required — text is
  refused rather than read as characters. Cost is the product of the lengths.
  → `tests/set_ops/set_ops_test.bas`
- **Read the end of a list / take a window** — `last(a)` (not `a[count(a) - 1]`)
  and `slice(a, at [, count])`, 0-based like `byte_slice` and clamped past the
  end. `take_last` pops; `last` reads. → `tests/set_ops/set_ops_test.bas`
- **Sort a list of records** — `sort(rows, { by: "amount", descending: true })`,
  `sort(rows, { by: ["last", "first"] })`, and `descending: ["score"]` to turn
  only some keys around. Stable, mutates in place through an assignable path, and
  an unknown option is refused by name. There is no comparator-function form by
  decision; `by` covers every record sort measured in this tree.
  → `tests/sort_records/sort_records_test.bas`
- **Total a field across rows** — `sum(rows.amount)`, not a loop. A dotted
  access on an array of records is a **projection**: the array of that field
  from every element, so `sum`/`mean`/`count`/`min`/`max`/`sort` and
  `any(rows.paid)`/`all(rows.paid)` all reach business data. Works over money
  and durations as well as numbers. A missing field is `unknown` for that
  element and the element is **kept**, so the projection is always the same
  length as the array. A projection is a **value, not a place**: `append(rows.a,
  x)` is refused by name — change the array itself, or assign the projection to
  a name first. → `tests/projection/projection_test.bas`
- **Several fields of every row** — `rows{ item, amount }`, not a loop building
  records: braces choose fields, as a G-SQL path's do, giving one record per row
  (`r{ a, b }` on one record). A step goes on: `rows{ item }.customer{ name }` is
  one FLAT record per row, `{item, name}`, and a step into an array field gives a
  row per element. A missing field is `unknown` in a row of many (row kept) and
  raises for one record; a name two levels both give is refused. No renaming and
  no computed fields: build those in a loop. A dot straight after the braces is a
  step, so read one field as `(r{ item }).item`.
  → `tests/projection/braces_test.bas`
- **The rows a condition holds for** — `rows[.paid, .amount > 20]`, not a loop
  with an `if`: `.field` is the row's field and the rest is your program's own
  (`rows[.amount > limit]`); commas are `and`. A row is kept only when every
  condition is TRUE, so `unknown` drops it where a hand-written `if` would
  raise. Chains with braces and projection: `rows[.paid]{ item, amount }`,
  `rows[.amount > 10].item`. Brackets with no `.field` are an index as before.
  → `tests/projection/brackets_test.bas`
- **Display any value** — `print v` and `string(v)` use one renderer and always
  agree, so a record shows its fields (`{"a":1}`), an array its elements
  (`["a","b"]`) and a duration its units (`2 days 3 hours`). Display is total —
  it never raises, even for a date or function nested in a record — whereas
  `encode`/`json_encode` refuse those, because a lossy token would not survive
  `decode`. → `tests/render_parity_test.bas`
- **Compare or search compound values** — `=` and `!=` on records and arrays are
  deep and structural, and record field order is irrelevant. `contains`, `find`,
  `remove_value` and `consider` all use the same comparison, so dispatching on a
  record's shape works; `find` answers `nothing` on a miss. Ordering operators
  (`<`, `>`) refuse compound operands rather than guessing.
  → `tests/equality_test.bas`, `tests/equality_dispatch_test.bas`
- **Show a number** — `print` renders the shortest decimal that reads back as
  the same value, so nothing is truncated and `number(string(x)) = x` always
  holds. That makes floating-point error visible (`1 / 3` shows
  `0.3333333333333333`; decimal literals are exact, so `0.1 + 0.2` shows
  `0.3`, `tests/run_exact_decimal.sh`): round for display with `round(x, 2)`, or use a money
  value (`t{USD}= 265550.75`) for figures that must read exactly. Integers below
  2^53 print plainly, and scientific notation is a literal since 0.2.3
  (`1e20`, `6.02e23`, `1.5e-3`); `number("1e20")` still builds one from text. → `tests/numfmt_test.bas`
- **Functions** — definition, params, `return`. → `examples/function_test.gb`
- **Function values** — a bare function name is a value you can store, pass, and
  call; equality is same-reference. → `examples/first_class_function_test.bas`
- **Methods** — a function in a record field, called through the record, with the
  receiver bound to `this` at the call site. → `examples/method_test.bas`
- **Construction** — a `constructor` field is auto-invoked by `new … with { … }`;
  read inputs from `this`. → `examples/constructor_test.bas`
- **Prototypal objects (PBI)** — `new <prototype>` derives an instance; policies
  govern inheritance/copy-on-write. → `examples/pbi_derive_test.bas`
- **Records** — literals (identifier keys only), nested access, bracket keys for
  non-identifier fields. → `examples/record_test.gb`
- **Arrays** — build and mutate: `append`/`prepend` extend in place,
  `insert`/`remove` shift. Cost story is the value-semantics entry above.
  → `examples/array_append_prepend_test.bas`
- **Modifiers** — assignment/comparison modifier clauses. A string literal in a
  clause means what it means anywhere else: `p{split "\n"} = s` splits on a
  newline. → `examples/modifier_test.gb`, `examples/modifier_escape_test.bas`
- **Watchers** — `watch(...)` runs once at registration, then synchronously on
  storage-changing mutations. → `examples/watch_test.gb`
- **Named watchers** — `watch name(a, b)` binds `name` to a first-class handle:
  `unwatch name` turns it off, re-declaring the same name REPLACES (setup is
  safe to re-run), `watchers()` lists live handles, `.name`/`.targets`
  identify one. Top-level only. → `examples/watch_named_test.bas`
- **Persisting application state** — `load persist`; `write_atomic` swaps a
  temp file in with a single rename so a crash never truncates it, and
  `read_status` returns `missing`/`corrupt`/`loaded` as a value instead of
  raising. → `examples/persist_test.bas`
- **Walking a directory as a tree** — `load filetree`; `scan(path, expanded)`
  builds a value tree (caller controls which directories expand), `flatten`
  gives display rows with depth. → `examples/filetree_test.bas`
- **File locks** — `with lock(f) … end with` unlocks on exit and on error.
  → `examples/lock_test.gb`
- **Program arguments** — declare `program main(args)`; `args` is the 0-based
  string array after the script path. → `examples/args_test.bas`
- **Libraries** — `library`/`load` (and `load NAME from "file"`). A function from
  ANOTHER library must be qualified (`stats.ols(...)`); a library calls its own
  unqualified. → `examples/library_test.bas`, `tests/run_scope.sh`
- **Naming a library yourself** — `load NAME as ALIAS`, on both forms of `load`
  (with a file the alias is last: `load NAME from "path" as ALIAS`).
  The alias is what you qualify by and REPLACES the declared name; it is a
  distinct import identity, so two libraries whose own declared name is the same
  can be loaded at once. → `tests/alias_test.bas`
- **Optional arguments** — literal defaults in the declaration:
  `function pmt(rate, nper, pv, fv = 0, timing = "end")`. Literals only — gBASIC
  has no closures, so a default has nothing to see. → `stdlib/finance.bas`
- **Unicode-aware strings** — codepoint iteration and byte access.
  → `examples/unicode_chars_test.bas`
- **Date/time, duration, money** — the specialized value types and their
  comparisons. → `examples/datetime_test.gb`, `examples/duration_test.gb`,
  `examples/money_test.bas`
- **A library that depends on another library** — declare it INSIDE the
  `library` block (`load frame from "frame.bas"`), never at file top level. The
  top-level form works only while the CALLER also loads the dependency, so the
  library passes its own tests and breaks for the first program that loads it
  alone. → `stdlib/stats.bas` over `matrix.bas`
- **Serialize/deserialize** — `encode`/`decode` round-trips values through text,
  including `nothing`, `unknown` and the non-finite numbers, which is what makes
  it a gBASIC DIALECT and not JSON.
  → `examples/serialization_test.bas`, `examples/encode_roundtrip_test.bas`
- **Opening a workbook that might be bad** — `path.try_open()` returns
  `{ok, workbook, message}` and never raises on a bad FILE, so one malformed
  workbook does not end a batch. `xlsx.open` still raises; both give the same
  verdict for the same file. → `examples/xlsx_try_open_test.bas`
- **Walking a directory tree** — `list_files` reports FILES ONLY and does not
  recurse, so it cannot drive a walk: a subdirectory is invisible to it. Use
  `list(path)`, which answers `{name, path, type}` for every entry including
  folders, and keep your own worklist. It takes a plain string or a `{dir}`
  reference, so no `d {dir}= p` line is needed. Take `e.path` from the record
  rather than reassembling `here + "/" + e.name`. NOTE `list`/`files`/`folders`
  return an EMPTY ARRAY for a directory they cannot open, where `list_files`
  RAISES -- ask `file_type(p)` first if you need to tell empty from missing.
  → `stdlib/filetree.bas`
- **Taking a path apart — do NOT write your own splitter** — `file_name(p)`,
  `directory_name(p)`, `extension(p)` and `join_path(a, b)` all exist, and all
  take a file/dir REFERENCE or a plain string, so an entry straight out of
  `list_files` needs no conversion. `file_name` is the one people reinvent:
  `list_files` yields FILE REFERENCES, not strings, and `file_name(e)` is the
  bare name. `extension` drops the dot and returns the LAST suffix only
  (`"c.tar.gz"` → `"gz"`, `".hidden"` → `""`), and `join_path` takes exactly
  two components and always joins, so `join_path("a", "/b")` is `"a/b"` and not
  `"/b"`. → `stdlib/filetree.bas`
- **JSON for anything leaving gBASIC** — `json_encode(value)`, strict RFC 8259;
  `json_encodable(value)` asks the same question without raising. Reach for this
  and NOT `encode` for an HTTP body, a file another program reads, or a queue
  message: `encode` writes `nothing`/`unknown`/`inf`/`nan` as bare words that no
  other parser accepts, and the receiving end is where you find out.
  → `examples/json_strict_test.bas`
- **Reading JSON you did not write** — `try_decode(text)` returns
  `{ok, value, message, offset, line, column}` and never raises, so there is no
  pre-validate pass. Use it rather than hand-writing a JSON scanner: the C parser
  is far faster than an interpreted per-character loop, and it reports *where* the
  input went wrong. (The scanner it replaced took 92 s on a 116 KB store, most of
  it a quadratic per-character walk that PLAT-STRIDX has since fixed — the walk is
  linear now (`tests/run_stridx.sh` guards that), but a gBASIC-level scanner is
  still much slower than the builtin.) → `tests/try_decode_test.bas`
- **Walking text character by character** — `while i < len(s)` with
  `mid(s, i, 1)` is linear, in either direction, for ASCII and multibyte alike —
  asserted by `tests/run_stridx.sh`. Build strings with an array plus `join`, not
  repeated `+`. → `tests/stridx_test.bas`
- **Timing an operation** — `monotonic()` returns fractional seconds from an
  arbitrary origin; subtract two readings. Never `now()` arithmetic for this,
  which is whole seconds and can step backwards when the wall clock is corrected.
- **Days, hours, weeks between two times** — subtract them for a duration and
  divide by a duration: `(b - a) / 1 days`, `(b - a) / 1 hours`. Never
  `total_seconds / 86400`. Months and years between two dates are calendar
  questions: `dates.between(a, b, "months")`. The epoch (`to_epoch`,
  `from_epoch`) is only for storing or exchanging a time as a number.
  → `examples/monotonic_test.bas`
- **Bitwise** — `band`/`bor`/`bxor`/`bnot`/`shl`/`shr`/`rotl`/`rotr` on 32-bit
  unsigned integers. → `examples/bitwise_test.bas`
- **Match a pattern** — `match(s, p)` for the first match, `match_all(s, p)` for
  every one; a miss is `unknown`, so test with `is_unknown` — or take a
  fallback with `default(v, fallback)`, which covers `unknown` and `nothing`
  alike. The record is
  `{text, start, length, groups}` with `start`/`length` in codepoints, so
  `mid(s, m.start, m.length)` composes. `match` scans rather than anchoring —
  it is Python's `re.search`, not `re.match`. → `tests/regex_test.bas`
- **Search, replace or split by pattern** — pass `regex(p)` where the verb takes
  a literal: `contains(s, regex(p))`, `replace(s, regex(p), "$1")`,
  `split(s, regex(p))`. A plain string argument stays literal, so omitting
  `regex(...)` silently searches for the pattern text itself. `find` is not
  overloaded. → `tests/regex_test.bas`
- **Reuse a pattern** — `regex(p)` compiles once and is an immutable value; hoist
  it out of a loop rather than passing the string each time. Flags belong to
  `regex(p, "ims")`: `i` ignore case, `m` `^`/`$` per line, `s` dot matches
  newline. → `tests/regex_test.bas`
- **Tolerate bad input** — arm the frame with `on error goto next` and check
  with `if error then`; a function may catch and return a fallback, so callers
  never see it. Only bare `error` acknowledges (`error.message` reads without
  claiming), and an unacknowledged error escapes the frame rather than being
  shadowed by the next one. See `ERRORS.md`. →
  `examples/on_error_goto_next_test.bas`
- **Modulo, array join, record compose** — `mod(a, b)` (FLOORED: the sign
  follows the divisor, unlike QBasic), `concat(a, b, …)` for arrays and
  `merge(a, b, …)` for records, later winning on a duplicate key. All three are
  builtins; `%`, array `+` and record `+` are separate decisions. →
  `examples/mod_concat_merge_test.bas`
- **Make advice enforceable** — `on warning stop` in `main` turns every warning
  into a raise (the `-Werror` of a language with no build step); `on warning
  ignore` in one function says "I meant that" without silencing anyone else.
  Mode lookup runs OUTWARD, so a caller's setting governs its callees. →
  `tests/warning_model/dynamic_scope.bas`
- **Never call an update API for effect** — a gBASIC function cannot change its
  caller, so `pool_tick(p)` discards the new pool and does nothing. Assign it.
  Since 0.1.0-rc5 this warns (`unused-result`). →
  `tests/warning_model/unused_result.bas`

## Dates, durations, calendars

- **UTC** — `now()`. Every instant gBASIC makes is UTC (since 2026-11-10):
  `now()`, `from_epoch`, file times; `to_epoch(dt)` and `number(dt)` read UTC.
  → `tests/run_utc_clock.sh`
- **A time for a person** — `to_zone(dt, "local")` (this machine) or
  `to_zone(dt, "Europe/Berlin")`; `now("local")` for the wall clock. Civil
  time from elsewhere goes on the timeline with `to_epoch(dt, zone)` or
  `from_zone(dt, zone)`. → `examples/datetime_zone_test.bas`
- **Exit status** — `exit(code)`, 0-255, unwinds out of everything. Wider
  values are refused, not truncated. → `tests/run_core.sh`

- **Month arithmetic clamps** — `jan31 + 1 month` is Feb 28 (accountant's
  rule); the round trip does not hold at month-end. → `examples/datetime_arithmetic_test.bas`
- **Extract with dot fields, truncate with lenses** — `d.year` is a number,
  `{month}= d` is a coarser datetime; a field finer than the value's precision
  is `unknown`, a misspelled field raises. ISO weekday, Monday=1. →
  `examples/datetime_fields_test.bas`
- **Durations: exact vs calendar, never blurred** — ordering month-bearing
  durations raises; `1 month = 30 days` is false; algebra is signed and
  canonical. → `examples/datetime_arithmetic_test.bas`
- **Business calendars are data** — `dates.calendar(spec)`, pass `cal`
  explicitly; `dates.merge` unions constraints for mutual availability. →
  `examples/dates_calendar_test.bas`
- **Date expressions** — one spec record, three verbs
  (`matches`/`select`/`series`); miss → `unknown`, malformed → raise. NOTE the
  keyword-after-dot renames: the sub-rule is `when:` not `on:`, bounds are
  `{from:, through:}` not `to:`. → `examples/dates_select_test.bas`
- **Scheduling** — `schedule.slots` / `schedule.layout`; unplaceable sessions
  reported by name, never dropped. → `examples/schedule_test.bas`
- Full tutorial: `docs/datetime_cookbook.md`, enforced over
  `examples/datetime_cookbook/01_dates_and_durations.bas` and its siblings by
  `tests/run_datetime_cookbook.sh`.

## Concurrency

- **Actors** — `spawn`/`send`/`receive`/`self`; shared-nothing, message-copying.
  Pair `receive()` with `consider` for dispatch. → `examples/actor_loopback_test.bas`

## Shipping

- **Turning a program into an installable package** — `packaging/build-deb.sh
  <app-dir>` builds a .deb carrying its OWN interpreter and stdlib under
  `/usr/lib/<app>/`, built lean (optional modules are compile-time gated: a
  server build drops the GUI toolkit, PostgreSQL, libxml2 and libcurl — measured
  at 48 shared libraries down to 10 while GTK was still one of them). System libssl/libcrypto/sqlite3
  are used, NOT vendored. Full guide: `docs/shipping_applications.md`.
  → `packaging/example-app/app/notesd.bas`
- **A shipped app must load stdlib by ABSOLUTE PATH** — bare `load NAME`
  searches the source file's own directory tree RECURSIVELY and FIRST, ahead of
  GBASIC_PATH and the compiled-in stdlib, so any `NAME.bas` beneath the app
  silently replaces the shipped library. Write `load stats from
  "@RUNTIME@/stdlib/stats.bas"`; the packager substitutes the token and fails
  the build if one survives. Native modules (`sqlite`, `pg`, `odbc`, `webclient`,
  `webserver`, `xml`, `gui`, `gi`) are compiled in and exempt.
  → `docs/shipping_applications.md`
- **Bind the result of `serve`** — `h = serve(app)`. A bare call discards a
  non-`nothing` return, so unused-result warns on every service start; and
  `h.port` is how you learn the port after binding `port: 0`.
  → `packaging/example-app/app/notesd.bas`

## Modules

- **A database (G-SQL)** — `load gsql`; a `database` block names the file
  (a literal), `sql` blocks hold the SQL, and values reach it only as `:name`
  parameters read from the variables in scope or a record's fields. `x.query()`
  answers rows, `x.exec()` what happened; `for each row in block` streams.
  A comparison reads text as the other side's kind (`where id = $1` with a
  form's text works); arithmetic converts nothing. Refusals raise with
  `error.details.code`. Read `docs/ai/GSQL.md` before writing any.
  → `examples/gsql_cookbook/01_first_database.bas`,
  `examples/gsql_cookbook/04_database_and_sql_blocks.bas`,
  `examples/gsql_cookbook/10_when_sql_says_no.bas`
- **The latest row per key, a running total, a hierarchy, subtotals (G-SQL)** —
  a window can't stand in `WHERE`, so number the rows in a derived table and
  filter outside it; `WITH RECURSIVE ... CYCLE` walks a hierarchy and stops at a
  loop; `GROUP BY ROLLUP(...)` gives subtotals in report order.
  → `examples/gsql_cookbook/16_window_functions.bas`,
  `examples/gsql_cookbook/17_recursive_queries.bas`,
  `examples/gsql_cookbook/18_subtotals_with_rollup.bas`
- **Process (run)** — `process.run`; unconditional builtin, no `load`. Synchronous,
  argv passed literally (no shell). → `tests/native_platform/nap6_streams.bas`
- **Process (supervise)** — `process.start` returns a handle;
  `poll`/`read`/`wait`/`stop`/`release` control a LIVE child. `read` never blocks
  and never frames lines — concatenate the reads. `stop(h)` is SIGTERM only;
  escalation to SIGKILL requires `stop(h, {force_after: N})`. Dropping the last
  handle copy reaps the child, so `release` is optional.
  → `tests/native_platform/plat_proc_basic.bas`
- **A child cannot outlive the interpreter** — every child arms a kernel
  parent-death signal, so it gets SIGTERM the moment the parent dies, including
  a `kill -9` no cleanup code survives. There is no opt-out: `process.start` is
  not a way to launch a daemon, and a process that must survive belongs to a
  service manager. → `tests/run_process_lifetime.sh`
- **Supervising a child from a GUI loop** — compose the two: `process.start`,
  then a `timer.every` watcher that polls and reads each tick; a gBASIC timer
  keeps firing while `ui.run()` holds the thread. No actor and no mailbox are
  needed, because `start`/`poll`/`read` never block, so a GUI loop can drive a
  live child without a worker. → `tests/native_platform/plat_proc_basic.bas`
  (the non-blocking primitives), `examples/ui/clock.bas` (a timer under
  `ui.run()`)
- **Seeing a child's output while it runs** — a gBASIC child's stdout is BLOCK-buffered
  on a pipe, so short output only appears when it exits, and output still buffered when
  the child is killed is lost outright. Start the child with `--line-buffered` as its
  FIRST argument and every completed `print` arrives immediately. Opt-in only; nothing
  implies it. → `tests/native_platform/plat_stream_stream.bas`
- **Writing to standard error** — `print to error <expression>`. Everything that is
  not the program's data (progress, warnings, usage) goes there, so a caller can
  pipe the program somewhere and receive the data alone. Renders exactly what
  `print` renders, and is prompt with or without `--line-buffered` (which governs
  stdout only). `error` is the only destination keyword — there is no file-handle
  or redirect form. → `tests/native_platform/plat_stderr_streams.bas`,
  `tests/native_platform/plat_stderr_parity.bas`
- **SQLite** — `load sqlite`; parameterized query/exec. → `examples/sqlite_module_test.bas`
- **PostgreSQL** — `load pg`; opt-in suite. → `tests/postgres_integration.bas`
- **ODBC** — `load odbc`; one connection string reaches SQL Server, MySQL,
  Oracle, DB2 and the rest. `BIGINT`/`DECIMAL`/`NUMERIC` come back as STRINGS
  (a double loses the cents), and money binds as exact decimal text.
  → `tests/odbc_test.bas`, `docs/odbc_cookbook.md`
- **WebClient** — `load webclient`; synchronous HTTP against a loopback fixture.
  → `tests/webclient_integration.bas`
- **WebServer** — `load webserver`; single request/connection.
  → `tests/webserver_integration.bas`
- **CSV and other delimited files** — no `load`. `for each item, at in
  csv.records(f)` streams, `item` keyed by the header and `at.line` the line the
  record started on (from 1). Never `split(line, ",")`: a quoted comma or line
  break silently moves fields. A record that does not fit raises naming its line;
  `problems: "deliver"` hands it over with `at.ok` false. `csv.line`/`csv.write`
  write. → `tests/csv/rules.bas`, `tests/csv/writing.bas`
- **XML** — `load xml`; parse and navigate by path; streaming reader for large
  files. → `examples/xml_parse_test.bas`
- **Spreadsheets (`xlsx`)** — no `load`; needs zlib + libxml2. Read, EDIT and
  save an existing workbook (unmodelled parts survive byte-for-byte), evaluate
  formulas, and check our engine against Excel's own cached values with
  `xlsx.check` before trusting anything computed. Rows are 1-based, columns
  0-based; cells are SPARSE, so loop the cells you were given rather than
  rows × columns. Full tutorial in `docs/xlsx_cookbook.md`, whose code and
  output blocks are checked against these files by `tests/run_xlsx_cookbook.sh`.
  → `examples/xlsx_cookbook/01_open_and_look.bas`,
  `examples/xlsx_cookbook/06_check_the_oracle.bas`
- **Spreadsheet → table** — `grid.extract` a sheet into a frame,
  `consolidate.merge` several differently-shaped sheets onto one schema,
  `dbframe.to_table` into SQLite. Column types are inferred from EVERY value,
  not the first; a source missing a required column is rejected by name rather
  than filled with blanks. → `examples/xlsx_cookbook/09_messy_sheet.bas`,
  `examples/xlsx_cookbook/11_frame_to_sqlite.bas`
- **Statistics (`load stats`)** — descriptive and inferential statistics,
  regression and the GLM suite, time series, finance metrics, survival
  (Kaplan-Meier / log-rank / Cox), meta-analysis, factor analysis, event
  studies and causal inference. Every function returns a RECORD, or `ok: false`
  with a `message`, or `unknown` on degenerate input — check before reading a
  field. Task-first guides: `docs/cookbook_social_behavioral.md` and
  `docs/cookbook_econometrics_finance.md`.
  → `examples/cookbook_social_test.bas`, `examples/cookbook_econ_test.bas`
- **Causal inference is where the trap is** — `did` and `iv_2sls` can be RIGHT
  IN THE COEFFICIENT and wrong in the standard error, and the wrong one is the
  flattering one. Never hand-roll 2SLS as two `ols` calls: same estimate,
  residuals measured against the fitted x instead of the real one, error off by
  up to 2.7x in the direction that manufactures significance. On panel data
  pass `cluster:` — conventional DiD errors are understated. `pre_trends` does
  NOT test parallel trends (nothing can); it tests whether the groups moved
  together beforehand, and its `note` says so. → `tests/causal_test.bas`
- **Market data (`load market`)** — daily price history as a frame:
  `market.daily(m, symbol, from, to)` → `{ok, frame, adjusted, message}`.
  Failure is a VALUE, not a raise. Rows are always ascending by date, because a
  reversed series yields NEGATED returns that look like ordinary data; and
  `adjusted` reports what the provider supplies rather than being assumed,
  because unadjusted prices across a split read as a -50% day. Use
  `market.offline(m, dir)` in tests — never the network. → `tests/market_test.bas`
- **Language models (`load llm`)** — `llm.anthropic(model, key)` /
  `llm.openai(...)` / `llm.local(base_url, model)` build a handle, and
  `llm.ask(m, system, prompt)` answers the assistant's TEXT (`unknown` for an
  empty completion), and `llm.chat(m, system, messages)` the record `{ text,
  usage, stop_reason, model, raw }`. A transport or provider failure (refused,
  timed out, a bad key, a 429 or 5xx after the retries) RAISES, source `llm`,
  for `on error`; a problem with the model's OUTPUT answers `unknown`
  (docs/llm_design.md §4). (This line said `llm.ask(m, prompt)` returned
  `{ok, text, message}` until 2026-12-02: never true of the library.) `base_url`
  is an ORIGIN with no path (Ollama is `http://localhost:11434`, not
  `.../v1` — the adapter appends the path, and the doubled form was in the
  design doc until 2026-09-19). `llm.ask_json(m, system, prompt)` is the one to
  reach for when you want a RECORD back: it asks for JSON, parses it, and
  reports a parse failure rather than handing you prose. **In a window or a
  server handler, never `chat`**: it blocks for the whole request. Send
  `llm.request(m, system, messages)` (a record `http.start` takes) over `http`
  and read the finished response with `llm.answer(m, { status, body })`,
  which answers exactly what `chat` would (docs/llm_design.md §3).
  NEVER the network in a test — `llm.offline(m, file)` replays one fixed
  response for every request, and `llm.replay(m, dir)` keys each recording by a
  canonical hash of the request, so a two-turn conversation gets two different
  answers. → `examples/llm_ask_json_test.bas`, `tests/llm_transcript_test.bas`
- **A tool a model may call (`load tools`)** — one declaration produces BOTH
  the schema the model sees and the validation `tools.dispatch` performs, so
  they cannot disagree; a tool body that raises is caught and returned as an
  error result rather than ending the run. → `tests/tools_test.bas`
- **Cryptography (builtins)** — password hashing and random tokens.
  → `examples/password_hash_test.bas`, `examples/secure_token_test.bas`
- **Accumulating in the owning scope, not through a function** — when a loop
  builds a collection, have the helper answer ONE value and append it where the
  collection lives. Passing the collection in and taking it back is the shape to
  avoid, and the reason it matters — with the measurements, and the two obvious
  repairs that turn out not to exist in this language — is in
  `docs/ai/UNLEARN.md`, *Variables, records, arrays*.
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
- **Evaluating a pipeline, and comparing two versions** — `load evals`;
  `r = evals.run(evals.read_cases("cases.jsonl"), my_pipeline)`, then
  `s = evals.score(r, "exact")` (or a function of the case, or
  `evals.judge(llm.replay(m, "fixtures"), rubric)`); `evals.describe(s)` is the
  report line. Check the judge against people:
  `evals.agreement(s, [ { id, score }, ... ]).kappa`. Compare versions on the
  same cases: `evals.compare(s_old, s_new)` pairs BY ID and answers the sign
  test, the paired t and the changed cases. A raised case scores 0; a judge's
  off-scale answer leaves the case unscored, since the judge failed and not the
  pipeline. Record the judge with `evals.judge_prompt` and `llm.fingerprint` so
  the test never calls a model.
  → `tests/evals/evals_test.bas`, `tests/evals/make_fixtures.bas`
- **Cutting a document into chunks with provenance** — `load chunk`;
  `chunk.text(text, { size: 1200, overlap: 100, file: path })` cuts by
  structure (a heading starts a chunk, a table or code block is never split)
  and size; every chunk's `source` has `file`, `page`, `line`, `byte_offset`,
  `byte_length`, and `byte_slice(text, byte_offset, byte_length)` IS `c.text`
  — embed `chunk.context(c)` (the heading trail on top), cite
  `chunk.describe(c)`. A PDF goes in as pages: `chunk.pages(pages, options)`
  with `{ n, text: pdf.text(path, n) }` per page. A size in tokens needs the
  ratio YOU measured: `chunk.calibrate([{ text, tokens }, ...])` from a
  provider's reported usage, then `{ tokens: 500, chars_per_token: r }`.
  → `tests/chunk/pdf_pages.bas`, `tests/chunk/misc.bas`
- **Cryptography (`load crypto`)** — signed cookies, CSRF, JWT/HS256, flat JSON.
  → `examples/crypto_compose_test.bas`
- **Desktop UI, where to start** — a `window` declaration opened with
  `ui.open`, which is what gBASIC Studio is built on. A window is a record, so
  the same thing can be declared or built from data. Recipes:
  `docs/ui_cookbook.md`. → `examples/ui_cookbook/01_first_window.bas`
- **STATE IN A GUI HANDLER MUST LIVE IN A RECORD** — gBASIC has no closures,
  so a handler can READ a variable in `main` and cannot REBIND one: assigning
  makes a function-local and the outer value never changes (warning 2104 names
  the remedy). Keep the program's state in one record and mutate its fields.
  This is the single most common way gBASIC GUI code fails.
  → `examples/ui_cookbook/03_state_in_handlers.bas`
- **Testing GUI code** — `QT_QPA_PLATFORM=offscreen` builds real widgets with
  nothing on screen, and `ui.invoke`, `ui.key`, `ui.right_click` and
  `ui.scroll` drive them the way a person would, so a suite asserts behaviour
  without a display. → `examples/ui_cookbook/13_the_event_loop.bas`
