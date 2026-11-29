# Columnar analytics: what is slow, measured, and what to build

**Status: Partial.** §5 A and B are built (run_frame, run_csv); C is §8, its increment 1 built (run_columns). Both B and C come before 1.0 (Matthew, 2026-11-28). §2–§4 are measurements, rerun
with `tools/bench_analytics/run.sh WORKDIR`.

Matthew, 2026-11-27: "the item that bothers me most is Numeric speed on large
arrays. We should look into that. Personally, I find pandas has too big of a
learning curve. I feel like gBASIC has good foundations to start address this."
The order agreed: measure first (an analytics benchmark, gBASIC four ways
against pandas and polars), then this note (where the time goes, a packed
column kind, and whether it needs any grammar, which decides before or after
1.0).

## 1. The answer first

- **gBASIC's answers are right and exact**: every task agrees with pandas and
  polars at every size, and gBASIC's sums are exact decimals where theirs are
  floats rounded to the cent.
- **Loading is most of the cost.** Reading 1M rows into columns takes 4.3 s, against pandas'
  0.46 s and polars' 0.045 s. The tasks after it are 6–80 times pandas
  (one, month, is faster than pandas).
- **frame.bas cannot be used past about 10,000 rows** for grouping by
  something with many values, or for a join: its `summarize` and `join` are
  O(n × groups) and O(n × m). That is an algorithm, not the language, and
  it was fixed the same day (§5 A).
- **The time is the interpreter's cost per operation** (about half a
  microsecond a statement), not how a value is stored, and the compiler does
  not change it (§4).
- **No grammar is needed** for any of the fixes (§6). So it can follow 1.0,
  if 1.0 keeps one door open (§6).

## 2. What was measured

Orders, deterministic (tools/bench_analytics/gen.py): `id, customer (1–10000),
region (8), day (2025–2026), qty (1–20), price (1.00–500.00, two decimals)`, and
10,000 customers with one of 5 segments. Tasks, each answered to the cent:

| task | asks |
|---|---|
| filter | region West and qty ≥ 10: count, and sum of qty × price |
| group | per region: count and sum |
| bycust | per customer (10,000 groups): sum, the top 5 |
| top | the 10 largest orders by qty × price |
| join | orders joined to customers: sum per segment |
| month | orders per month of `day` |

Implementations: **loop** (tools/bench_analytics/loop.bas: `csv.records` into
arrays, loops, a record as the hash map), the same compiled
(`GBASIC_COMPILE=all`), **gsql** (gsqlbench.bas: loaded by `db.insert` in
batches of 10,000, each task one query), **frame** (framebench.bas: the verbs
of stdlib/frame.bas), **pandas** 3.0.3 and **polars** 2.2.0 as their users
would write them (py_bench.py). 22-core x86-64, gBASIC at c87c2102,
2026-11-28. A gBASIC task is one process, load included, best of three (one
run at 10M); a Python task is timed in its process, best of three, load apart.

## 3. Results

### 3.1 One million rows

Seconds. For the loop, a task's own cost is its process less `load`'s.

| | load | filter | group | bycust | top | join | month | peak memory |
|---|---|---|---|---|---|---|---|---|
| polars | 0.045 | 0.0013 | 0.0034 | 0.013 | 0.025 | 0.021 | 0.070 | 501 MB |
| pandas | 0.46 | 0.044 | 0.061 | 0.019 | 0.27 | 0.12 | 2.79 | 276 MB |
| loop | 4.34 | 0.27 | 1.61 | 1.48 | 3.53 | 1.70 | 1.56 | 413 MB (906 for top) |
| loop compiled | 5.10 | 0.28 | 1.15 | 0.89 | 3.07 | 0.92 | 0.82 | 482 MB |
| gsql (a query, its process included) | build 14.7 | 0.63 | 0.98 | 1.10 | 1.49 | 3.54 | 1.06 | 32 MB |

Loop against pandas, task by task: 6×, 26×, 78×, 13×, 15×, and 0.56× (pandas'
`strftime` is slow; polars' is not).

### 3.2 Ten million rows (one run each)

| | load | filter | group | bycust | top | join | month | peak memory |
|---|---|---|---|---|---|---|---|---|
| polars | 0.22 | 0.012 | 0.027 | 0.10 | 0.45 | 0.26 | 0.70 | 2.7 GB |
| pandas | 4.70 | 0.46 | 0.60 | 0.12 | 3.25 | 1.35 | 28.6 | 2.0 GB |
| loop (whole process) | 53.4 | 53.9 | 59.0 | 56.7 | 80.3 | 51.2 | 50.1 | 3.9 GB (8.8 for top) |
| gsql | build 144 | 6.35 | 10.4 | 10.9 | 15.5 | 37.8 | 11.2 | 32 MB |

At 10M the loop's own task costs are within one run's noise of its load, so
§3.1 is the place to read them. The loop holds about 390 bytes a row in
columns (six values), about 65 a value; as an array of records, 825 a row.

### 3.3 frame.bas

At 100,000 rows: load 8.51 s (the loop's 0.41: `read_csv` infers each column
by testing every cell), then filter +1.6 s, group +2.6, top +3.1. At 10,000
rows `bycust` took **83 s** and `join` did not finish in **300 s** (pandas: 11 ms
and 12 ms). `summarize` scans every row once per group, and finds a group by
`contains` on a list of keys; `join` compares every pair of rows.

## 4. Where the time goes

`--profile` of the loop's group task at 100,000 rows: 85% loading (43%
`append`, 22% `csv.records`, 9% `number()`), 15% the grouping. `append` is not
slow in itself: a million appends to a local array take 0.48 s, through a
record field 0.53 s. The loader runs six statements a row where a loader of
records runs one, and loading the same file as an array of records takes 2.0 s
at 1M, against 4.3 s as columns (and 825 MB against 413). The existing bracket
filter, `rows[.region = "West" and .qty >= 10]`, is 0.18 s over those 1M
records, faster than the hand loop's 0.27 s.

So the cost is the interpreter's per-operation overhead, paid once per value:
roughly half a microsecond a statement or builtin call. The compiled lane
gains on the grouping loops (bycust 1.48 → 0.89 s, join 1.70 → 0.92, month
1.56 → 0.82) and loses on load (4.34 → 5.10, LLVM's own time and 70 MB), since
what it lowers is control flow and arithmetic on numbers in slots, while a row
here is record lookups, text and exact decimals, which stay runtime calls.

Pandas and polars pay that overhead once per COLUMN: one call sums a million
values in C. That, not a faster interpreter, is the difference to close.

## 5. What to build, in order

**A. frame.bas by hash (library; no grammar; any time). BUILT 2026-11-28**
(tests/run_frame.sh): at 10,000 rows `bycust` 83 s → 1.0 s, `join` past 300 s →
1.3 s, `month` 8.9 s → 1.2 s, each process mostly `read_csv`; at 25,000 →
100,000 rows in as many groups the time grows 3.8x where the scans grew 19x;
the old code answers the suite's 14 checks identically. As proposed: `summarize` keyed by
a record (`groups[sig]`, as loop.bas does) and `join` by an index of the right
frame's keys: both O(n). Expected from loop.bas's own times: `bycust` at 10,000
rows from 83 s to well under a second, and `join` from beyond 300 s to the
same. The smallest change with the largest effect, and it fixes the library
people are told to use.

**B. Reading a file into typed columns natively (builtin; no grammar). BUILT
2026-11-28** as `csv.columns(f, [shape,] options)` (run_csv, tier columns): a
million rows into six typed columns in 1.18 s, where the loop took 4.34 s, and
into text columns in 0.63 s. Building it found that converting any value by a
modifier's name scanned the currency table first: two thirds of the
instructions (callgrind), 3.12 s → 1.18 s once a name that is no code is
refused before a table is read. What is left is the modifier looked up by its
name per cell (strncmp, builtin_modifier_args_text), the next target. As
proposed:
`csv.columns(f, shape)`: a record of columns, each cell converted by the
shape's field in C, one call for the file. Today's load is 55–94% of the loop's
time at 1M (94% for filter, 55% for top). Target: within a few times pandas' 0.46 s. frame.read_csv would
use it.

**C. A packed column kind (value kind; no grammar).** The vector kind
(docs/vectors_design.md) generalised: an immutable, shared, packed column of
one element type, int64, float64, exact decimal at a declared scale (an int64
of the scale's units, as money keeps minor units, so exact at C speed), date,
or text (dictionary-coded, as polars' categorical). Then, each a builtin or an
operator on the kind, the way vectors have them:

- elementwise `+ - * /` between columns and with a scalar (`qty * price`);
- `sum`, `mean`, `min`, `max`, `count` over a column in C (the names exist);
- a TABLE of columns answering the brackets and braces gBASIC already has for
  arrays of records and G-SQL paths: `t[.region = "West", .qty >= 10]` as one
  scan of the two columns, `t{qty, price}` as two shared columns;
- group-by and join by hash, as builtins taking column names and an
  aggregate per output (`{ total: ["sum", "amount"] }`), since gBASIC has no
  inline functions.

With C, the measured gap at 1M is mostly closed for filter, group and the
arithmetic; whether it reaches pandas is a measurement for its increment.

## 6. The grammar question

None of A–C needs new grammar:

- the condition and column forms, `t[.qty >= 10]` and `t{a, b}`, already parse
  and already mean "rows where" and "these columns" (arrays of records, G-SQL
  paths), so a table kind gives them a fast meaning, not a new one;
- elementwise arithmetic is an operator on a value kind, as vectors already do;
- aggregates and group-by are calls.

**One door to keep open at 1.0:** comparison. `col = 5` cannot be elementwise,
because `=` on compound values is a deep comparison everywhere (contains,
find, unique and watchers depend on it). Elementwise comparison therefore lives
only inside brackets, where `.qty >= 10` is already per row. If the 1.0
compatibility inventory says brackets with a `.column` condition are "an
array of records' filter", it should say "a filter of rows", so a table of
columns can answer them after 1.0 without changing what they mean.

So this can come before or after 1.0; that is Matthew's call. A could be done
at any time.

## 7. Observations on the way

- **G-SQL** holds its memory flat at 32 MB at every size, keeps the data, and
  answers a query on 10M rows in 6–16 s; its join, 37.8 s at 10M and 3.5 s at
  1M, is the slowest query. How its planner joins (hash, merge or nested with
  an index) was not looked at here, and is the next thing to look at there.
  A one-off question on a file is faster in the loop (4.6 s at 1M against a
  14.7 s build); a repeated one is faster in G-SQL after the build.
- **Three documentation gaps and a `join` question** were met writing this
  (DOGFOOD 2026-11-28; ledger rows 11 and 12): `--doc` has no `csv.records` and
  no `sort` options, statistics_design.md shows frame calls that do not parse,
  and `join` refuses numbers.
- **No sub-second clock** in gBASIC (by design), so every gBASIC time here is
  measured from outside the process.
## 8. C, designed: the packed column (for review before building)

Matthew, 2026-11-28: B and C both before 1.0. This section is C's shape, with
the choices that are his marked **Q**.

### 8.1 What a column is

A value of its own kind, `column`, holding N elements of ONE element type,
packed, immutable and shared by reference count, as a vector is
(docs/vectors_design.md). Reading an element gives exactly the gBASIC value an
array would hold, so a program that indexes, loops or prints cannot tell a
column from an array except by `type()`; what differs is the cost.

| element type | packed as | an element reads as |
|---|---|---|
| exact integer | int64 | an exact number |
| exact decimal, scale s | int64 of 10^-s units | an exact decimal (`2.50` stays `2.50`) |
| double | float64 | a number |
| money(CCY) | int64 minor units | money |
| date, datetime | int64 days / seconds | a date / datetime |
| boolean | one byte | true / false |
| text | dictionary-coded: int32 into a table of distinct texts | text |

Every type has a missing-value bitmap, so `unknown` and `nothing` survive.

A number column is EXACT when every value it is made from is exact and fits
(the scale is the widest one seen), and DOUBLE otherwise, so `column([1, 2.5])`
is exact decimal, `column([1, 0.1 + 1e0])` double. That is gBASIC's own rule
for arithmetic, applied once per column.

### 8.2 Making one

- `column(array)`: packs it, choosing the element type as above; an array of
  mixed kinds (a number beside text) is refused, naming the first element
  that differs. **Q1**: refuse, or fall back to an ordinary array?
  (recommended: refuse; a column's point is one type)
- `csv.columns(f, shape, { packed: true })`: B's frame with each column packed
  by its field's type. **Q2**: should packing be the DEFAULT for csv.columns
  with a shape (and `packed: false` ask for arrays)? (recommended: yes once C
  ships; B's arrays were the step before)
- G-SQL: `db.query(q, { columns: true })` answering a frame of columns.
  **Q3**: in C's first increment, or after? (recommended: after; read side
  first)

### 8.3 Using one: no new grammar

- `c[i]`, `len(c)`, `for each x in c`, `for each x, i in c`, `print c`
  (renders as an array does), `array(c)` back to an array.
- Elementwise `+ - * /` between two columns of one length, and with a single
  value: `t.qty * t.price` is a column. Exactness as `+ - *` give it, division
  double, as for numbers.
- `sum`, `mean`, `min`, `max`, `count`, `median` and the percentiles take a
  column and work in C, skipping absences as they do for arrays.
- `=` on columns is the deep comparison it is everywhere (never elementwise),
  so contains, find, unique and watchers keep their meaning.
- A FRAME, a record whose fields are columns (or arrays) of one length, answers
  the brackets and braces already in the language: `t[.region = "West", .qty
  >= 10]` is the frame of the rows that pass, evaluated over the columns (a
  comparison of a column with a constant, `and`, `or`, `not`, arithmetic, done
  as one pass each in C; anything else row by row as today); `t{qty, price}` is
  the frame of those columns, shared. **Q4**: today `[.cond]` on a record is
  refused ("chooses rows of an array"); making a record of equal columns answer
  it is the only change of meaning C needs. Acceptable? (recommended: yes; it
  is the "filter of rows" door §6 keeps open)

### 8.4 Grouping and joining

Builtins over frames, by hash, in C:

    g = group_by(t, "region", { total: ["sum", "amount"], n: ["count"] })
    j = join_on(orders, customers, "customer", "id")

**Q5**: names. `join` is text's and `group` reads as a noun; `group_by` and
`join_on` are proposed, or keep them in frame.bas (`frame.summarize` /
`frame.join` taking columns fast), which avoids new builtin names. (recommended:
frame.bas's verbs, made fast for columns, so one vocabulary; builtins only if
measurement says the library call costs too much)

### 8.4a Increment 1, as built (2026-11-28)

- **A number keeps a mantissa and a one-byte tag per element** (exact integer, a
  decimal's scale, a double's bits, unknown, nothing), not one scale for the
  column as §8.1 drafted: `value_number_decimal` normalises a decimal to its
  smallest scale, so a column at one scale would have read `3` back as `3.0`.
  Nine bytes an element; the C loops dispatch per pair, with fast paths for
  integer, decimal (`decimal_arith_parts`, the operator's own arithmetic before
  it builds a value) and double, and `binary_apply` itself for anything with a
  warning or a refusal (an absence, an overflow, a division by zero).
- **`unknown * c` is a column**: the hook sits before `binary_apply` propagates
  `unknown`, which would have answered one unknown for the whole column.
- **Measured**: a million multiplied and summed, ten times, 16.5x the loop.
- **Found on the way**: `contains`, `find` and every route through
  `values_equal` leaked a value met by `unknown` (valgrind, the oracle round);
  and the oracle's first generator wrote a field of a record PARAMETER, so every
  array it made was unknowns and it agreed 2400 times (DOGFOOD, ledger row 13).

### 8.4b Increment 2, as built (2026-11-28)

- **A frame answers `[.cond]`**: a record whose every field is a column or an
  array of one length (`frame_rows`), until then refused. A comparison of a
  field with a value naming no field, a field alone, and `and`/`or`/`not`
  (Kleene's tables) are a mask a column at a time; the rest goes a row at a
  time through `filter_row`, the arrays' own. Braces needed nothing: `t{a, b}`
  already picked a record's fields.
- **Each comparison is the operator's**: a text or boolean column is compared
  a distinct value at a time by `eval_comparison` itself and every row looks
  its answer up; a number column against a number by `number_compare_exactly`,
  the operator's own comparison. The first draft compared an exact integer
  with a double as doubles; the differential (random frames, every condition
  held to the same condition over records) found it in 139 of 3800 answers,
  once NaN and 2^53 + 1 were in what it generated.
- **Measured**: a filter pass over a million rows 11 ms, against 73 ms for
  the same filter over an array of records.

### 8.4c Increment 3, as built (2026-11-28), and what it measured

- `csv.columns` packs each column of numbers, text or booleans (`packed: false`
  for arrays), with or without a shape, a little wider than Q2's "with a
  shape": packing text is as much a win, and one rule is less to remember.
  frame.bas's verbs needed nothing: they read a frame by index and `len`, which
  a column answers as an array does.
- **The benchmark with columns** (tools/bench_analytics/colbench.bas, 1M rows,
  one run each, seconds for the whole process):

  | | load | filter | group | bycust | top | join | month |
  |---|---|---|---|---|---|---|---|
  | columns | 1.26 | 1.27 | 4.78 | 5.64 | 6.67 | 13.51 | 6.16 |
  | loop (§3.1) | 4.34 | 4.61 | 5.95 | 5.82 | 7.87 | 6.04 | 5.90 |
  | pandas, load + task | 0.46 | 0.51 | 0.52 | 0.48 | 0.73 | 0.58 | 3.25 |

  Loading and filtering are now near pandas (a filter's own cost about 0.01 s,
  pandas' 0.044). **Grouping, sorting and joining are not**: frame.bas's
  `summarize` builds each group's rows a row at a time in gBASIC (4.4 s of the
  group task), its `join` builds the joined rows the same way (12 s, slower
  than the hand loop), and the top 10 sorts a million records. That is Q5's
  condition met by measurement: the library calls cost too much, so grouping
  and joining want native help. A decision for Matthew (§8.6).

### 8.6 Grouping and joining natively (Matthew, 2026-11-28: option b; BUILT)

**Built** (run_frame, tier differential): `_frame.group`, `_frame.take`,
`_frame.join_index` and `_frame.order` in src/modules/frame_native.c, a native
qualifier frame.bas alone calls (the `_` says not promised), under
`frame.summarize`, `frame.join` and `frame.sort_by`, whose names and answers
are unchanged. Keys are frame.bas's `_sig` in C (a number its double holds
without loss signed by that double, via `number_compare_exactly`), sorting is
`sort`'s own gate and comparison in a stable merge, and `take` keeps a field's
kind. Held to the scanning frame.bas, kept as tests/frame/frame_reference.bas:
random frames of arrays and of columns, keys of every kind, 1800 checks, 0
differences, every refusal word for word; four perturbations (the key without
its double, a join's matches reversed, an unstable sort, `take` backwards) each
red. At a million rows (colbench, whole process): group 4.78 → 1.35 s, by
customer 5.64 → 1.52, join 13.51 → 1.51, month 6.16 → 2.03; group's own work
is now about pandas' (0.06 s), and loading (1.3 s, pandas 0.46) is the largest
cost left.

**Then reading** (2026-11-28): text into a number lock goes straight to the
builtin `number` modifier when no program's modifier could answer (the lookup
by name was most of a cell; run_typed_locks holds that a program's own
`number` modifier still answers), a shape's typed field converts by its known
lock rather than finding the field by name, and packing moves an array's
elements rather than copying them: a million rows into six typed columns
3.12 s in the morning, 1.18, then 0.75 s. Where the benchmark stands (colbench,
1M rows, whole process, one run each):

| | load | filter | group | bycust | top | join |
|---|---|---|---|---|---|---|
| columns, now | 0.71 | 0.75 | 0.82 | 1.00 | 1.26 | 1.01 |
| loop (§3.1) | 4.34 | 4.61 | 5.95 | 5.82 | 7.87 | 6.04 |
| pandas, load + task | 0.46 | 0.51 | 0.52 | 0.48 | 0.73 | 0.58 |

**Then packing as it reads** (2026-11-28, evening): csv.columns gathers each
column straight into a column (column_gather_*, an array only from a value that
does not fit one), a text cell interned from its bytes and a plain number cell
parsed by exact_from_text from them, with no string, no lock and no array, when
no program's `number` modifier could answer. A million rows into six typed
columns 0.71 s -> 0.28 s, 415 MB -> 78 MB, every answer unchanged (run_csv holds
packed to `packed: false` over every spelling a shortcut could misread). Best
of three, whole process:

| | load | filter | group | bycust | top | join | month |
|---|---|---|---|---|---|---|---|
| columns, now | 0.28 | 0.32 | 0.44 | 0.60 | 0.88 | 0.68 | 1.30 |
| peak memory | 78 MB | 92 | 225 | 194 | 216 | 282 | 300 |
| pandas, load + task | 0.46 | 0.51 | 0.52 | 0.48 | 0.73 | 0.58 | 3.25 |

Faster than pandas on four of seven and within 1.25x on the rest, every sum
exact. pandas' seconds are timed inside its process, so they leave out
starting Python and importing pandas; gBASIC's are the whole process.

Before that, within about 1.5-2x of pandas on each. The top ten was
`sort(frame.to_rows(...))`, a million records made and sorted (5.46 s); it is
now `frame.head(frame.sort_by(t, ["amount", "id"], { descending: ["amount"]
}), 10)`, sort_by taking several keys and `descending` as core sort does
(`_frame.order_by`, core sort's own spec over the columns, no row made; run_frame's
differential judges it by core sort over the same rows).

The design as it was put for decision:

Keeping one vocabulary (Q5's ruling) and getting the speed are not in
conflict: `frame.summarize`, `frame.join` and `frame.sort_by` stay the names,
and over a frame of columns they call native work underneath -- the groups
found by hash in C and each group's rows taken as columns (no row built), the
join's matches found by hash and the joined columns gathered in C, a sort an
index computed in C and the columns gathered by it. The aggregates a program
passes (`{ total: total }`) are still its functions, called once per group,
which is cheap (10,000 groups is 10,000 calls). What needs deciding is where
the native pieces live: builtins with names of their own (`group_index`,
`take`, ...), which a program could call too, or verbs of a native module
frame.bas alone calls.

### 8.5 Increments

1. The kind: number (exact int, exact decimal, double), text, date, boolean;
   `column()`, indexing, loops, printing, `array()`, serialize v3 (as the
   array it reads as, with no tag of its own: a column sent or stored comes
   back an array, and `serialize(c) = serialize(array(c))`; Matthew 2026-11-29
   kept it so, a tag being addable later since every reader takes arrays),
   sum/mean/min/max/count; elementwise arithmetic. Measured against the
   benchmark's `filter` and `group` arithmetic.
2. Frames answering `[.cond]` and `{a, b}` over columns.
3. `csv.columns(..., { packed: true })` and frame.bas's verbs over columns.
4. money, datetime; G-SQL answering columns. *Money and datetimes built
   2026-11-29*: money as its units with the column's one currency (and its
   minor-unit exponent) beside them; a datetime as its fields in bit fields of
   one int64, ordered as the fields are, its precision and "time of day alone"
   the tag (a value whose fields the packing cannot hold stays an array). The
   arithmetic is still each element through the operator: `price * qty`, `p +
   p`, two sums and a filter over a million money rows take about 0.2 s against
   about 1.9 s for the loop, so no money fast path was added. An elementwise
   answer of durations is an array (§8.1 has no duration column). *G-SQL
   answering columns built 2026-11-29*: `gsql.query(db, q, params, { columns:
   true })`, the options AFTER the parameters (as pg's and odbc's `max_rows`;
   Q3's `db.query(q, { columns: true })` cannot be, since a record second is
   the statement's `:name` values, so that spelling is refused saying where
   the options go unless the statement reads `:columns`). Each result column
   gathered from the owner's raw batches by column_gather (src/modules/
   gsql.c, gsql_rows_as_frame), no record per row. Measured at 200,000 rows
   of four columns: 0.29-0.32 s against 0.39-0.46 s for the rows, peak 41 MB
   against 196 MB; the fetch is most of the time. Model test
   tests/gsql/query_columns_test.bas (every G-SQL column kind, against the
   rows packed by `column()`, by type AND bytes, since serialize gives a
   column its array's bytes: a perturbation turning every column into its
   array passed until the type was compared).

Each with a model test against the same program over arrays (every answer
identical), as the vector oracle did.
