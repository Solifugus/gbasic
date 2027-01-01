# UNLEARN — gBASIC is not QBasic/VB

Read this before writing gBASIC. Every item below is verified against the current
binary; each shows the **actual** behavior. If your BASIC instinct disagrees, your
instinct is wrong here. The full language reference is `docs/reference.md`; this
file is only the surprises.

Two resolved surprises are noted first (they used to bite and no longer do), then
the standing ones.

## Recently fixed — now works as you'd hope
- **`for each item, i in list` gives you the index** (2026-09-08), and it is how
  you write back into the array you are walking. The loop variable is a **copy**
  — `item.x = 1` is silently discarded — because gBASIC has no references and is
  not getting them (an actor is `fork`+`exec`, so a reference cannot cross
  `spawn`; and `encode` totality is what lets an `agent` run be stored between
  requests). `list[i] = item` is an lvalue *path*, and paths write in place.
  **Mutating the array during the loop is safe**: iteration is over a snapshot,
  so the walk sees the entry values and appending inside the loop does not
  extend it.
  A write to the element that nothing reads is now **reported** (warning
  `2107`) and names the fix; writing to it and then using it stays silent.

- **`program NAME(args)` binds command-line arguments.** The first parameter is a
  0-based array of the strings after the script path (empty when none). Run with
  `gbasic FILE arg1 arg2`. (Previously the parameter was unbound.)
- **Top-level `goto`/`gosub` fails loudly.** They are supported only *inside
  functions*; at the top level they now raise a runtime error instead of silently
  doing nothing.
- **`{upper}=`, `{lower}=` and `{trim}=` work** (2026-08-18). The string
  modifiers accept both the builtin's name and the participle
  (`uppered`/`lowered`/`trimmed`), so the near-miss that used to raise
  `assign modifier not found: upper` — this file's most-hit trap — is gone.
  Both spellings are the same modifier; existing code is untouched.
- **`p = $19.99` now explains itself** (2026-08-18): the lexer error says
  `'$' is not a money literal; write p = {USD}19.99` instead of
  `unexpected token`.

## Assignment

- **Compound assignment exists: `+=`, `-=`, `*=`, `/=`.** `x op= e` is defined
  as `x = x op e` and inherits every rule the operator has, so it covers
  numbers, strings, `date + duration`, money, durations, record fields and
  array indexes — and refuses what the operator refuses (`list += [1]` raises).
  It is STATEMENT-LEVEL: there is no `y = (x += 1)`, and no `++`/`--` at all.

- **`default(value, fallback)` covers a missing value**, and covers BOTH
  shapes: `unknown` (what `env` gives for an unset variable) and `nothing`
  (what `find` gives on a miss). It tests presence, not truthiness — `false`,
  `0` and `""` are values and pass through. Prefer it to the
  `if is_unknown(x) then x = ...` dance.

- **`unknown` is SQL's NULL, so comparing it is not `false`** *(after 0.10.0)*.
  `unknown = 1`, `unknown != 1`, `unknown > 1`, `unknown + 1` and even
  `unknown = unknown` are all `unknown`; `unknown and false` is `false`,
  `unknown or true` is `true`, anything else with an unknown is `unknown`. And an
  `if`/`while`/`until` REFUSES an unknown, so `if env("DEBUG") = "1"` with the
  variable unset RAISES where it used to be quietly false. Write
  `if default(env("DEBUG"), "") = "1"` or `if not is_unknown(x) and x = v` —
  `false and …` never evaluates its right side. The routes (`contains`, `find`,
  `unique`, `consider`, compound `=`) still treat unknown as the same value as
  unknown, and `nothing` is unchanged: `nothing = nothing` is `true`.

## Control flow

- **The counted `for` exists as of 2026-08-16, with BASIC semantics, not C's.**
  `for i = 1 to 5 … end for`: `to` is INCLUSIVE, `step` may be negative or
  fractional, bounds are read ONCE at entry, and afterwards the counter holds
  the last value the body saw (3 after `1 to 3` — QBasic would say 4).
  `for i = 5 to 1` with no step does not run; `step 0` raises. There is also a
  post-test loop, `do … until c` (a STOP condition) — but **no
  `repeat … until`**, because `repeat` is a string builtin. `for each` iterates
  arrays as before. (Older notes saying gBASIC has no numeric `for` predate
  2026-08-16; older notes about O(n²) indexing predate 2026-07-23.)

- **A `for` closes with `end for`, `next`, or `next <name>`** — one statement,
  three spellings, all current. A NAMED terminator must name that loop's own
  variable: unlike classic BASIC, `next x` does NOT close an enclosing `y` loop
  by implicitly closing both; the mismatch is a load-time error. `next` is not
  a reserved word — `next = 5` is still an ordinary assignment.

- **`break` and `continue` take an optional loop name.** `continue x` abandons
  the inner loop and resumes the loop over `x`; `break x` leaves it. The name
  is a loop VARIABLE, so it only ever selects a `for` — a named flow travels
  straight through any `while` or `do` in between, which have no name to match.
  Naming a loop that does not enclose the statement is a located runtime error,
  not a silent exit.

- **`goto`/`gosub` work only inside functions.** At the top level they raise.

- **`0` and `""` are falsy**; any other number or non-empty string is truthy.

  ```basic
  if 0 then
      print("truthy")
  else
      print("falsy")        ' <- this runs
  end if
  ```

## Operators and lexical

- **Not-equal is `!=`, not `<>`.** `<>` is refused, and since 0.5.1 the refusal
  says so: `'<>' is not an operator; not-equal is != -- a != b`. Before that it
  lexed as `<` then `>` and reported `unexpected OP_GT`, naming the second half
  of the operator and never mentioning `!=`. The family `!>`, `!<`, `!>=`,
  `!<=` also exists.
- **The conditional is `a if c else b`, Python's form** (2026-11-20). There is
  no `c ? a : b` (refused, naming this form) and no `IIf(c, a, b)`. Only the
  chosen value is evaluated, and the condition follows `if`'s rule: `unknown`
  raises instead of choosing `b`.
- **`let` and `rem` are not statements**, and both are refused by name since
  0.5.1 — they used to parse as the start of a CALL, so the error said
  `expecting LPAREN` and told you to add a parenthesis, which cannot help.
  Assign directly (`x = 1`); a comment is `'` to the end of the line. Neither
  word is RESERVED, so `let` remains a legal name for your own function.
- **`mod(a, b)` exists** (0.1.0-rc7), and it is **FLOORED** — the result takes
  the sign of the DIVISOR, so `mod(-7, 3)` is `2`, not `-1`. **That differs
  from QBasic's `MOD`**, which truncates. Floored was chosen because it is what
  the workaround this replaces computed (`a - floor(a/b)*b`) and what at least
  four libraries already relied on — `stdlib/forensics.bas`'s civil-date
  algorithm is only correct for negative years under floored semantics.
  The infix `%` is still a lexer error, and `7 mod 2` is still duration syntax
  (`unknown duration unit: mod`) — `mod` is a CALL.
- **String concatenation is `+` only.** `&` is a lexer error. `+` concatenates
  when *either* operand is a string; `-`, `*`, `/` are strict numeric.
- **Comments are `'` only.** `rem` and `//` are parse errors.
- **Keywords are case-insensitive; identifiers are case-sensitive.** `IF`/`THEN`
  are fine, but `Name` and `name` are different variables (reading the wrong case
  raises `undefined variable`).

- **`x(mod) = v` is a modifier clause, and `(` is otherwise just a paren.**
  `if (a - b) > 0` parses normally, as does a qualified or method call in a
  comparison (`lib.f(1) = "x"`, `rec.m(1) = "x"`). **The case that used to
  misfire is gone as of 0.1.0**: `if kind(x) = "record"` where `kind` came from
  a library parsed as a clause and failed at run time with `compare modifier not
  found: x`, naming your own argument. Such a call is now simply an error that
  names the library and spells `lib.kind(x)` — which was already the advised
  workaround, and is now the only spelling. A root-program function with an
  identifier argument was never affected and still is not. Pinned in
  `tests/negative_clause_residual.bas`; analysis in
  `docs/gbasic_clause_recognition.md` §9.

## Strings

- **One rule for 0 and 1:** an index into a value (an array, text, a table's
  rows and cells, tabs) counts from **0**; a line, column or screen cell a
  person reads (diagnostics, the caret and selection, csv's `line`, `term`)
  counts from **1**, as an editor shows it.
- **A string literal HAS escapes**, unlike VB's, where a backslash is an
  ordinary character: `\n`, `\t`, `\r`, `\f`, `\\`, `\"` and `\u{...}` are the
  set (docs/reference.md). An **unknown** one -- `\s`, `\d` -- keeps *both*
  characters and **warns**, which is deliberate so that a regex can be written
  in an ordinary string. Measured 2026-12-30: `"\s"` and `"\\s"` are the same
  two bytes, `5c 73`, and both match a space through `regex()`; the difference
  is only the warning, and `\\s` is how you say you meant the backslash. So a
  warning here is not a broken pattern -- it is the lexer asking you to say
  which you meant.
- **`mid` is 0-based**, and strings are **not indexable**. `s[0]` raises
  (`indexing expected array or record but got string; use mid for part of a
  string`); use `mid(s, 0, 1)`.

  ```basic
  print(mid("hello", 0, 2))   ' he
  ```

- Strings are binary-safe, and `len`, `mid`, `find` and every position count
  CODEPOINTS, not bytes (`len("a—b")` is 3; its bytes are 5) -- this line said
  "length counts bytes" until 2026-12-02, which was wrong. `byte_*` builtins
  count bytes. Case (`upper`, `lower`, `{caseless}`) is Unicode's, in every
  locale: `upper("straße")` is `"STRASSE"`, and `"Émile" {caseless}= "émile"`.

- **Scanning a string per character is fine.** `while i < len(s)` with
  `mid(s, i, 1)` is O(n), forward or backward, ASCII or multibyte. This was
  quadratic until PLAT-STRIDX and is the one place where old advice in older
  notes is now wrong — a 256 000-character scan went from 249 s to 0.30 s. What
  remains proportional to the string is *building* one: `s = s + x` in a loop
  copies both sides each time, so collect pieces in an array and `join` at the
  end.

- **Never read a CSV with `split(line, ",")`**, and never with `for each line in
  f` either: a quoted field holds commas and line breaks, so a record is not a
  line, and both move fields into the wrong column with no error. Use
  `for each item, at in csv.records(f)` (no `load`); it streams and raises on a
  record that does not fit the header, naming the line. Every field is text.

## Variables, records, arrays

- **Do not pass a GROWING collection through a function that changes it and
  hands it back, over and over.** Copy-on-write turns that apparently linear
  loop into a quadratic one: during the call the caller's variable and the
  parameter both hold the array, so the first write inside the function
  detaches it and copies all of it — every call, for the whole length it has
  reached. Return individual values and accumulate them in the scope that owns
  the collection.

  **Measured 2026-12-31**, building a span list two ways. Threaded through a
  function that appends and returns: 1,000 items 0.049 s, 3,000 0.115 s, 10,000
  1.20 s, 30,000 15.2 s — ten times the items for about 130 times the time.
  The same work with the array owned by the calling frame and the function
  answering one record: 10,000 in 0.045 s, 100,000 in 0.23 s. Flat.

  Neither returning only the collection nor appending instead of writing an
  element helps (10,000 cost 1.27 s and 0.93 s): it is not the kind of write,
  it is *any* write to an array the caller also holds. And the obvious repair
  does not exist — a function cannot mutate the caller's array in place,
  because what it was passed is a copy, and it cannot reach a caller's variable
  by name either.

  This is the same shape as `s = s + x` in a loop, one container along.

- **No `dim` / `redim`.** Variables are created by assignment; reading an
  unassigned name raises `undefined variable`. `dim` is reserved for one purpose:
  `dim x` is a located parse error that says to assign instead.
- **A record-literal key may be a quoted string.** `{ "a": 1 }` and
  `{ "Retry-After": 5 }` both parse, so a key that is not an identifier needs
  no ceremony. (This entry said the opposite until 2026-09-23; quoted keys have
  worked since the `field_name` change of 2026-08-12, and a doc sweep closed
  the report as NOT PRESENT by grepping `docs/ai/` for the word *quoted*, which
  the passage did not use.)

  ```basic
  r = { "Retry-After": 5, a: 1 }
  print r["Retry-After"]      ' 5 -- bracket assignment also still works
  ```

- **`sort`, `reverse` and `unique` change the list you give them**, and answer
  it too. Every other function gets a copy, so this is the one place a call
  changes your variable: `for each w in unique(words)` leaves `words` without
  its repeats (a real program's repeated-words count read "none" on every
  draft). Assigning copies, so `s = words` then `s = sort(s)` keeps `words`.

- **`rec.field` on a missing field raises; `rec["field"]` returns `unknown`.**
  Guard optional nested reads with the bracket form.

- **`=` on two records or arrays is a deep, structural comparison** — and field
  order does not matter, because a record is a mapping:

  ```basic
  print({ a: 1, b: 2 } = { b: 2, a: 1 })    ' true
  print([{ x: [1, 2] }] = [{ x: [1, 2] }])  ' true  -- all the way down
  print([1, 2] = [1, 2, 3])                 ' false
  ```

  This was wrong until 2026-08-14: every pair of compound values compared
  **equal**, because they fell through to a numeric coercion where both sides
  became `0`. If you read older code that avoids comparing records, that is why.
  `contains`, `find`, `remove_value` and `consider` all use this comparison, so
  they were wrong in the same way — a search through an array of records
  matched the first element and reported success.

- **Ordering operators refuse compound values.** `{a:1} < {a:2}` raises
  `records support only = and !=`, and likewise for arrays. There is no
  defensible `<` between two records, and the old coercion silently answered one
  anyway. Pinned by `tests/run_equality.sh`.

- **A child dies with the interpreter, even under `kill -9`** (0.1.0-rc7).
  `process.start` and `process.run` children arm a kernel parent-death signal, so
  there is no way to launch a process that outlives the program. That was always
  the documented intent; until rc7 it was enforced by an exit-time pass that a
  SIGKILL skipped. A process that must survive belongs to a service manager.

- **A reported parse error FAILS the parse** (0.1.0-rc7). At top level — a file
  with no `program` block — a token the grammar has no place for used to
  truncate the file silently: the statements before it ran, everything after it
  vanished, and the process exited 0. `dim x` and any byte the lexer cannot read
  both did it. If you have a script that seemed to stop halfway with no
  complaint, this was why.

  ONE BYTE WAS STILL OUTSIDE THAT (1.0.0): a zero byte, which the lexer never
  reaches as a token because it IS its end of input. `print 1\n\0print 2\n`
  printed 1 and exited 0, and `--check` said nothing, through every release
  that carried the paragraph above. A file's bytes are refused now, located, at
  the door that read them -- which is the only place the length is known, and
  so the only place a terminator can be told from damage.

- **A raise inside a watcher body STOPS the program** (0.1.0-rc5). It used to
  be dropped — the watcher never fired, execution continued, and the error only
  surfaced at exit — so results were built on a watcher that had not run.

- **A typed-value modifier RAISES when it cannot construct** (0.1.0-rc5):
  `d{date} = "not-a-date"`, and likewise `time`, `datetime`, `file`, `dir`.
  They used to print an unlocated line and assign `nothing` with exit 0, so a
  bad date became a `nothing` that flowed onward. Validate the string first if
  a bad value is expected rather than exceptional (this is what
  `stdlib/ari.bas` does for imported reports), or arm `on error goto next`.

- **An out-of-range index RAISES, on read as well as write** (0.1.0-rc5). It
  used to print an unlocated line and hand back `nothing` with exit code 0, so
  the failure looked exactly like a legitimate `nothing`. Test with `count(a)`
  before indexing, or arm `on error goto next`.

- **A `goto`/`gosub` to a label that does not exist RAISES** (0.1.0-rc5). It
  used to print and then ABANDON THE REST OF THE FUNCTION, returning `nothing`
  and exiting 0 — a typo'd label silently truncated the function.

- **`find` answers `nothing` for a miss, not `-1`.** Test with `is_nothing`,
  not by comparing to an index — position `0` is a real hit.

## `print`

- **`print` takes a single expression.** `print(a, b)` and `print a; b` are parse
  errors. Concatenate: `print(string(a) + " " + string(b))`.
- **`print` and `string()` render identically** — one renderer, as of
  2026-08-14. Records and arrays show their contents:

  ```basic
  print({ a: 1, b: "two" })     ' {"a":1,"b":"two"}
  print(["a", "b"])             ' ["a","b"]
  print(2 days 3 hours)         ' 2 days 3 hours
  ```

  Before that, `print` had its own renderer that understood only numbers inside
  an array: `["a","b"]` printed as `[?, ?]` and a record printed as the literal
  word `{record}`. If you find older code calling `print(string(x))` to see a
  record, that is why — the wrapper is now redundant. Pinned by
  `tests/run_render.sh`, which requires the two to stay byte-identical.
- **A number renders the same bare or nested**, in display and in JSON alike:
  `print(0.1)` and `print([0.1])` give `0.1` and `[0.1]`, and
  `encode({a: 0.1})` gives `{"a":0.1}`. All of it is shortest-round-trip, so
  `decode(encode(x))` returns exactly `x`. (`encode` emitted 17 digits until
  2026-08-14 — lossless but noisy, and it disagreed with `print`.)
- **Displaying a value never raises, but encoding one can.** `string()` and
  `print` have a text form for every value, including a date or a function
  nested inside a record. `encode` and `json_encode` deliberately **refuse**
  those — a lossy token would produce text `decode` cannot read back. So
  `print({ when: aDate })` is fine and `encode({ when: aDate })` raises.
- **Printed output does not leave the process when you pipe it.** Into a terminal,
  output appears line by line; into a **pipe** (`| less`, a log collector, a parent
  program reading you) stdio switches to block buffering and holds it until ~4 KB
  have accumulated — so a slow-printing program looks hung, and one that is killed
  loses whatever was still buffered. This is standard Unix stdio, not a gBASIC
  quirk, and `print` is not at fault. Run the program with `--line-buffered` (an
  interpreter flag, so it goes *before* the filename) when something is reading the
  output as it is produced. An `input` prompt is the exception: the interpreter
  already flushes those explicitly, so prompts are never withheld.
- **`print` always means standard output; standard error is a separate statement.**
  Write to it with **`print to error <expression>`**. There is no `print #handle`,
  no redirect form, and no builtin under another name — `error` is the only
  destination keyword, and reaching stderr by opening `/dev/stderr` as a file is a
  trap, not a shortcut: `write` on it *truncates* the file your caller was
  appending diagnostics to. `print to error` renders exactly what `print` renders
  (same values, same newline) and is prompt regardless of `--line-buffered`, which
  governs stdout alone. Put anything that is not the program's data there, or a
  caller cannot pipe your program anywhere.

## Numbers on screen

- **`print` shows the number the program actually holds, in full.** Until
  2026-08-14 it rendered about six significant digits, so `265550.75` came out
  as `265551` and a program could compute a total it had no way to display.
  It now prints the **shortest decimal that reads back as the same value** —
  which is exact, and is why `number(string(x)) = x` for every `x`.

- **That means floating-point error is now visible, and that is deliberate.**

  ```basic
  print(1 / 3)          ' 0.3333333333333333
  print(sqrt(2))        ' 1.4142135623730951
  ```

  Division and functions are binary floating point, and the old format hid the
  difference rather than removing it. If you want a tidy display, round for
  display — `round(1 / 3, 2)` prints `0.33` — but do not expect the
  formatter to do it for you. **Decimal literals and decimal text are exact**
  (unreleased): `0.1 + 0.2` prints `0.3` and equals `0.3`, as `+`, `-` and `*`
  of exact numbers stay exact; `1e-1 + 2e-1` is still `0.30000000000000004`.
  And `x * 1.0` no longer makes a double: write `x * 1e0`. For money, use a **money value**, declared with a
  currency modifier, which displays at fixed currency precision:

  ```basic
  a{USD}= 0.1
  b{USD}= 0.2
  print a + b           ' 0.30
  t{USD}= 265550.75
  print t               ' 265550.75
  ```

- **Integers are unaffected** — an integer-valued number below 2^53 still prints
  in full with no exponent and no decimal point, so ids, epoch seconds and
  bitwise results read as you would expect. At or above 2^53 the exponent form
  appears (`1e+20`), because past that point the digits a full form would print
  are not all real.

- **The bitwise builtins are unsigned 32-bit** (`band`, `bor`, `bxor`, `bnot`,
  `shl`, `shr`, `rotl`, `rotr`): an operand outside 0 to 2^32 - 1, or a
  negative one, is refused rather than masked, and `bnot(0)` is 4294967295,
  not -1.

- **Scientific notation is a literal** *(since 0.2.3)* — `1e20`, `6.02e23`,
  `1.5e-3`, `2E10`. Before that it was not, and the failure was worse than a
  missing feature: `1e20` lexed as the number 1 beside the "duration unit"
  `e20`, and an unknown unit **printed an unlocated line and answered
  `0 seconds` with exit 0**. `number("1e20")` still works and is still the way
  to build a value from text you were given.

  At least one digit must follow the `e` (and its optional sign), so `1e` is
  still the number 1 beside an identifier `e` — nothing that parsed before
  stops parsing.

Pinned by `tests/run_numfmt.sh`.

## Regex

- **`match` SCANS; it does not anchor.** It is Python's `re.search`, not
  Python's `re.match`. Reading it as "matches the whole string" gives wrong
  answers with no error:

  ```basic
  print(match("xx 42", "[0-9]+").text)    ' 42  -- found mid-string
  print(is_unknown(match("xx 42", "^[0-9]+")))   ' true -- anchoring is opt-in
  ```

- **There is no `re_find`/`re_replace` family, and no `/pattern/` literal.**
  A pattern is either a plain string or a compiled `regex(p)` value, and the
  verbs you already know are overloaded on it: `contains(s, regex(p))`,
  `replace(s, regex(p), r)`, `split(s, regex(p))`. Only `match`/`match_all` are
  new names, because their return shape (a record, not an index) has no literal
  counterpart. **`find` is NOT overloaded** — it stays literal and returns a
  number.

- **A string pattern means a LITERAL, always.** `contains(s, "b*")` asks whether
  the two characters `b*` occur; `contains(s, regex("b*"))` is the pattern. The
  same split applies to `replace` and `split`. Forgetting `regex(...)` does not
  raise — it silently searches for the pattern text itself.

- **A match record carries `length`, not `end`** (`end` is a reserved word and
  cannot be a record field), and `start`/`length` are **codepoint** measures, so
  `mid(s, m.start, m.length)` composes. A miss is `unknown`, not an error:
  test with `is_unknown`.

- **`\b` does not exist**, nor lookaround, backreferences, or non-greedy
  quantifiers — the engine is POSIX ERE. `\d \D \w \W \s \S` do work (they are
  translated), but `\D \W \S` are rejected *inside* `[...]` because POSIX has no
  negated class there.

- **`contains` now takes a string as well as an array.** `contains("hello",
  "ell")` used to raise `contains expects an array`; it returns `true` now.

## Names and forms that nearly work

Every item here is a case where the obvious guess is *close enough to look
right* and fails on a detail. Four of the five were hit in one sitting writing
five short sample programs, by someone who had been reading this codebase all
day — so assume you will hit them too.

- **Money and dates are modifiers, not literals.** There is no `$19.99` syntax —
  the lexer error tells you the form (`'$' is not a money literal; write
  p = {USD}19.99`). A modifier gives the value its kind at the point of
  assignment, and the result is a real `money`/`datetime`, not a number or a
  string.

  ```basic
  price{USD}= 19.95
  print type(price)              ' money
  print price * 3                ' 59.85
  due {date}= "2026-03-01 09:00:00"
  print due + 45 days            ' 2026-04-15 09:00:00
  ```

- **There is no `today()`.** `now()` exists and returns a `datetime`, so
  `today()` is the natural guess; it fails with `undefined function: today`, and
  `has_builtin("today")` answers `false` without raising if you want to ask
  first.

- **`spawn` needs the call form, even with no arguments of your own.**
  `spawn worker` is a *syntax* error (``expecting `(` ``), not a runtime one.

  <!--fragment: its second line is the syntax error being shown-->
  ```basic
  w = spawn worker(self())   ' right
  w = spawn worker           ' syntax error: unexpected end of line, expecting `(`
  ```

- **`watch(...)` requires its variables to already exist**, and getting this
  wrong fails *late and quietly*. Written first — the natural order, since it
  reads like a declaration — it raises `undefined variable` from inside the
  watcher body, then **carries on**, and the value you expected the watcher to
  compute simply reads as `nothing` later.

  ```basic
  a = 5                  ' declare FIRST
  watch(a)
      b = a * 2
  end watch
  print b                ' 10
  a = 10
  print b                ' 20
  ```

- **`unwatch` is a reserved word (2026-08-20).** It cannot be a variable or
  label name. `watch`, `watchers`, and `without` already were; the named
  watcher form `watch name(a, b)` binds `name` as an ordinary variable, and a
  watcher body runs ONCE at registration — a `print` inside one prints
  immediately, before any change.

- **A keyword may be a field name, both ways, and its case is kept**
  (0.1.0-rc6; case fixed 2026-08-31). `{ on: 1 }` constructs, `r.on` reads it,
  and a field name behaves exactly like an identifier — case-sensitive, whether
  or not it collides with a keyword:

  ```basic
  r = { OR: "upper", or: "lower" }
  print join(sort(keys(r)), ",")    ' OR,or  -- two distinct keys
  print r.OR                        ' upper
  ```

  Until 2026-08-31 the grammar mapped every keyword token to a canonical
  lowercase spelling, so `{ OR: 1 }` stored `"or"`, `r["OR"]` missed, and
  `{ OR: 1, or: 2 }` silently became a record with two fields both named `or`.
  Whether a field name kept its case depended on whether it happened to be a
  keyword. It is now decided in the LEXER: inside an open `{`, or after a `.`,
  an identifier-shaped word is a name. Everywhere else a keyword is still a
  keyword, so `to = 5` is still a parse error. Pinned by
  `tests/run_keyword_fields.sh`.

- **43 of the 47 keywords cannot be a variable name; the full list is in
  `docs/reference.md` under Reserved words (2026-08-26).** Before that there was
  no list anywhere — the docs named reserved words one at a time, scattered
  across pages, so the only way to find out was to hit one. The four that ARE
  usable as ordinary names are `end`, `loop`, `next` and `until`. The ones that
  bite hardest are short and innocuous: **`to`, `in`, `on`, `as`, `step`,
  `stop`, `error`, `new`, `each`, `do`** — `to = 5` and `from`/`to` date ranges
  are the common trap (use `start`/`finish`, or `from_d`/`to_d` as the tests
  do; `from` itself is fine).

- **`dim` is refused as a STATEMENT, and only there** (fixed 2026-08-27). It is
  an ordinary record field like every other keyword — `{ dim: 1 }` and `r.dim`
  both work. Until that date the refusal happened at token delivery, so it
  fired in every position: a record literal was rejected as "not a gBASIC
  statement" at a column where no statement is possible. Writing `dim x` still
  gets the advice it was always meant to give.

- **A variable holding a function value wins a call of its name (2026-11-27).**
  `first = my_fn` then `first(xs)` calls `my_fn`, not the builtin, and a
  parameter `f` holding a function value is what `f()` calls even when the file
  defines a function `f`. Before that date builtins won, then functions, and
  the variable came last: the builtin case warned (2102), the function case ran
  the wrong function silently. A variable holding a NON-function changes
  nothing (`len = 5` still leaves `len(x)` the builtin).

- **A function from another library MUST be qualified** (0.1.0). An unqualified
  name reaches only two things: the library whose code is running, and the root
  program's own functions. `load stats` then `ols(...)` is an error, and the
  error names the library and spells `stats.ols(...)` for you. A library still
  calls its own functions with no prefix — in its own file, declared in the same
  file as the program, and inside a `modifier` body.

- **`x: int = 5` is not gBASIC; `x:number = 5` is, and it LOCKS** (added
  2026-11-03). Unlike a Python annotation, the lock is enforced and converts:
  `x:number = "42"` is 42, a later `x = "5"` is 5, and `x = "abc"` is refused
  naming the lock. Relock by redeclaring (`x:text = ...`). The types are
  gBASIC's: `number` (not `int`/`float`), `string` or `text` (not `str`),
  `boolean` (not `bool`), `money(USD)`, `date`, `time`, `datetime`,
  `duration`, `file`, `dir`. A lens like `{trimmed}` stays in braces.
  Parameters and returns take the same types: `function f(a:number):string`
  converts each argument and every `return`. A loop binds a locked name only
  by naming the type itself, `for each x:number in xs` (after 0.12.0), which
  converts each element the same way and refuses one by its place
  (`element 2 does not convert`); the lock stays after the loop.

- **Text that is no number is never equal to a number** (0.1.0). `0 = "stop"`
  is **false**, and `1 > "stop"` **raises**. Text that IS a number is no
  exception: `1 = "1"` is false, and warns (2122) — convert at the boundary
  with `number()` or `{number}`, or lock the variable (`id:number = form.id`),
  after which `id = "7"` reads the text as a number. A G-SQL query does read it (`id = '7'`). It used to be TRUE: every string became `0` in
  the comparison fallthrough, so only the number zero equalled one, while
  `1 = "1"` was false — not a coercion, an omission. Numbers and booleans still
  coerce (`0 = false` is true, 1,472 uses in the suite). Watch for `x = 0` as a
  test on something that might be text: `if input("n: ") = 0` used to be true
  for any non-numeric answer. Same rule as arrays, records and money —
  **equality answers, ordering refuses**.

- **`load` is position-blind** (0.1.0). Top level or inside the `program` block,
  both work — it is registered before anything runs. It did NOT used to be: a
  top-level `load` was dead code when a program block existed, and warned so.
  **The warning was blind to actors.** A spawned actor is fork+exec and never
  enters the `program` block, so the top-level position was the only one the
  child could see while the block position was the only one the parent could.
  Following the advice made the worker die on its first qualified call while the
  parent waited in `receive()` — a hang, pointing nowhere near the `load`. Only a
  `load` written as a direct child of the file or the block is hoisted;
  `if false then load nosuchlib` still imports nothing.

- **A function declared INSIDE a `program` block is not hoisted**, though one
  declared at the file's top level is. Measured 2027-01-01: a top-level
  `function f` is callable from a function written above it, while

  <!--fragment: the call on its second line is the refusal being shown-->
  ```basic
  program main( args )
      x = f(1)                 ' undefined function: f
      function f( n )
          return n + 1
      end function
  end program
  ```

  raises at the call. So where a declaration SITS changes whether order
  matters, which is not a distinction most languages make — and the repair is
  simply to put helpers after `end program`, where they are hoisted and where
  the rest of this tree keeps them. Found while writing a cookbook recipe whose
  pipeline function sat inside the block; combined with having no closures
  (a helper cannot capture the caller's store), a recipe's pipeline reaches what
  it needs through a program-level variable by name.

- **`load NAME as ALIAS` picks the prefix** (0.1.0). `load statistics_helpers as
  st` and the qualifier is `st.`; both spellings of `load` take one, and the
  alias always goes LAST: `load toolkit from "vendor/toolkit.bas" as tools`
  (`load toolkit as tools from ...` is refused, saying so). The alias
  **replaces** the declared name rather than adding to it, so `statistics_helpers.`
  is then an error — and the error says which name it *was* loaded under, because
  a rename that missed a call site is the easy mistake here. Effective names are
  a flat namespace: an alias may not be another loaded library's name, another
  alias, or a built-in module (`sqlite`, `pg`, `gi`, …), and a built-in may not
  be aliased. **A library does not know it was renamed** — its own unqualified
  calls and the libraries *it* loads are untouched. (The alias adds no second
  name of its own, but a library name is available when *something* loaded the
  library under it, so aliasing one another library also loads plainly gives
  both names.)

- **Two libraries whose own declared name is the same now need an alias, and
  before 0.1.0 could not coexist at all.** The second import used to fail with
  `function 'describe' is defined twice in library 'toolkit'` — naming a function
  neither file defined twice and never mentioning that there are two files. It is
  now one refusal naming both sources and spelling the `as` that resolves it.
  Pinned by `tests/run_alias.sh`.

- **What that replaced** (the own-first rule, fixed 0.1.0-rc9). An unqualified
  call inside a library body used to resolve through the same
  last-registration-wins scan as every other caller, so a library's internals
  were rewired by whatever was **loaded after** it:

  <!--needs-context-->
  ```basic
  ' alpha and beta both define `helper`; alpha.outer() calls it unqualified.
  load alpha from "alpha.bas"
  load beta  from "beta.bas"
  print alpha.outer()      ' used to print beta's answer -- now alpha's
  ```

  Swapping the two `load` lines changed the result, and a library has no
  control over the order a program loads things in. A library calling a name it
  does **not** define still reaches outside, and the root program is
  unaffected. Pinned by `tests/run_library_scope.sh`.

- **The library-override warning is GONE as of 0.1.0**, because there is no
  longer an override to warn about: an unqualified name never reaches another
  library, so two libraries defining one name is simply not a conflict. Calling
  the bare name is an error that names every candidate. `library_collisions()`
  still reports shared names for a whole program, and is still the way to see
  them without a call site. *Historically* the warning was CALL-TRIGGERED, not
  load-triggered (measured 2026-08-30) — two libraries sharing a name produced
  no warning at all while every call was qualified:

  <!--needs-context-->
  ```basic
  load alpha from "alpha.bas"     ' both define ensure_dir
  load beta from "beta.bas"
  print alpha.ensure_dir("x")     ' silent -- qualified
  print beta.ensure_dir("x")      ' silent
  print ensure_dir("x")           ' warns: 'ensure_dir' from 'beta' overrides 'alpha'
  ```

  That is correct for what it is — an override only *matters* where an
  unqualified call has to choose — but it means **the warning cannot be used
  as a namespace audit**. A collision between libraries whose functions are
  always called qualified is invisible, and stays invisible until someone adds
  the first unqualified call. Reported by the gdash session, which had exactly
  this pair: `persist` and its own `gdash_paths` both define `ensure_dir` and
  nothing warned, while a `resolve` colliding with `web.resolve` did — same
  code path, different call sites.

  For reference, `stdlib` itself currently has **seven** such shared public
  names: `at` (dates/grid), `create` (datagrid/sourceeditor), `merge`
  (consolidate/dates), `offline` (edgar/llm/market), `select` (dates/frame),
  `series` (dates/fundamentals), `with_transport` (llm/market). All are
  harmless while callers qualify them, which is why a load-time warning was not
  added: it would fire on every program that loads `dates` and `frame` and
  never writes a bare `select`.

- **`lib.fn` is a function value (2026-08-28).** It used to work only in CALL
  position: `lib.fn(x)` ran, `f = lib.fn` died with "undefined variable: lib",
  so passing a library function as a callback had no direct form. The
  workaround people reached for -- a record carrying state and function
  together, invoked as a method -- drags otherwise-private wiring into the
  caller purely for reachability. Not needed now.

- **`now()` is UTC, not your wall clock** *(since 2026-11-10)*. So are
  `from_epoch(n)`, `file_modified(f)` and a directory entry's `modified`; and
  `to_epoch(dt)`, `number(dt)` and `set_modified` read a datetime as UTC. Store
  that. To show a person a time, convert at that edge: `to_zone(dt, "local")`
  or a named zone, or `now("local")` for the wall clock. `{day}= now()` is
  today's date in UTC, which after 19:00 in New York is tomorrow; use
  `{day}= now("local")` for this machine's calendar. (Before 2026-11-10 all of
  these were LOCAL while `{datetime}` read an offset as UTC, and mixing them
  was wrong by the machine's offset.)

- **A program can set its own exit status: `exit(code)`** (2026-08-28). It
  unwinds out of any function, loop or block — `stop` that names a status.
  0–255; anything wider is refused rather than truncated, because the kernel
  keeps only the low byte and `exit(256)` would report success. Before this
  there was no way at all, and the workaround was printing a sentinel line for
  a wrapper script to exit with — which put the program's most
  externally-visible contract in the shell.

## Error handling — rebuilt in 0.1.0-rc5, so unlearn the old advice too

**`on error resume next` is gone** (`resume` is an ordinary identifier again).
The replacement is `on error goto next`, and it is **frame-scoped**: it governs
the function that executed it and nothing else.

The rule that used to matter most — *a function cannot catch a raise and return
a fallback* — **is no longer true**, and neither is the pre-validate doctrine
built on it:

```basic
function safe_div(a, b)
    on error goto next
    q = a / b
    if error then
        return -1        ' the caller never knows anything happened
    end if
    return q
end function
```

Four things that surprise on the way in:

- **Only bare `error` acknowledges.** `if error then` claims the error and is
  true exactly once; `error.message` reads without claiming. Reading only
  `error.message` leaves it pending — and the next raise then ESCAPES the frame
  rather than being absorbed (one pending error at a time).
- **A pending error survives nothing.** Return with one unacknowledged and it
  re-raises at the call site; end the program with one and it is still reported.
  Forgetting a check makes noise, never silence.
- **A callee is not covered by your handler.** It arms its own frame or its
  raise propagates through it.
- **`on error goto <label>` is acknowledged by the jump.** In the handler,
  bare `error` is already `false`; read `error.message` there, and do not
  test `if error then` first (it skips the handler's body).

See `docs/error_model_design.md`; proof in `examples/on_error_goto_next_test.bas`
and `tests/run_error_model.sh`.

**Warnings are a second channel with the same shape and two differences.**
`on warning print|ignore|goto next|stop`, read with `if warning then` and
`warning.message`. The differences matter:

- **The anti-silence rules do NOT apply.** An unacknowledged warning dies with
  its frame. It is advice.
- **Mode lookup is dynamic, not frame-local.** Your `on warning ignore`
  silences warnings raised inside what you call — the noise budget is the
  caller's, unlike error handling where a callee owns its failures.

`warning` is a SOFT name: a variable of that name shadows it, and `r.warning`
still parses. A typo'd variable called `warning` therefore reads `false` rather
than raising. Raise one with `warning("msg")` — a builtin call, not a statement.

**New in 0.1.0-rc5: `unused-result`.** Discarding a non-`nothing` return from a
gBASIC function now warns, because a function cannot change its caller — so
`pool_tick(p)` for effect does nothing at all. Builtins (`append`) and
`return nothing` are exempt.

## The newer features (2026-11): what surprises

Each checked against the binary on 2026-11-29; each one-line snippet is the
form that works.

- **A missing field raises; a missing key in brackets answers `unknown`.**
  `r.zz` on a record without `zz` raises `unknown record field: zz`;
  `r["zz"]` answers `unknown`, which `is_unknown` tests. Use the brackets (or
  `has(r, "zz")`) when the field may be absent.

  ```basic
  r = { a: 1 }
  print is_unknown(r["zz"])     ' true
  print has(r, "zz")            ' false
  ```

- **A column is not an array under `=`.** `column([1, 2]) = [1, 2]` is
  `false`; compare `array(c)`. `serialize` gives a column its array's bytes,
  so compare `type()` too when that matters.

  ```basic
  c = column([1, 2])
  print array(c) = [1, 2]       ' true
  print type(c)                 ' column
  ```

- **Options come after the parameters**: `gsql.query(db, q, [], { columns: true })`
  answers a frame of columns. A record in the parameters' place, for a
  statement that reads no such `:name`, is refused saying where options go.
- **A parsed XML node takes the xml verbs as methods** (`doc.find("item").text()`,
  `node.attr("id")`), but **a find that matches nothing answers `unknown`**,
  and a method on it is refused: test with `is_unknown` first. A record built
  by hand with the same fields has no methods, nor has a node after
  `serialize` (an actor's message) or `merge`; the module form
  (`xml.find(node, path)`) takes either.

  ```basic
  load xml
  doc = xml.parse("<o><i n='1'>a</i></o>")
  hit = doc.find("i")
  if not is_unknown(hit) then
      print hit.attr("n") + " " + hit.text()   ' 1 a
  end if
  ```

- **Money does not become a number by itself.** `number(m)` is refused and
  says the route: `number(money.text(m))`, every digit. Arithmetic on the
  money itself stays exact, so convert only at the edge.

  ```basic
  m {USD}= 2.50
  print number(money.text(m)) * 2   ' 5
  ```

- **A variable holding a function wins the call** over a builtin or a
  function of the same name (Matthew's ruling, 2026-11-27): after
  `len = double`, `len(4)` calls `double`. Do not name a function-valued
  variable after a builtin you still mean to call.
- **A line continues** inside an open `(`, `[` or `{`, and after a line's
  last binary operator (`x = 1 +` then `2` on the next line). Not after `=`,
  and not after a dot.

  ```basic
  total = 1 +
      2
  print total                   ' 3
  ```

- **`wait until <cond> [for <limit>]`** runs the event loop from inside a
  function until the condition holds; it raises on the limit. It is a
  statement, not a function.
- **Loops: `while ... end while`, `do ... until`, `for i = 1 to n ... next`,
  `for each x in xs ... next`.** `wend`, `endwhile` and `loop` are not
  gBASIC, and each is refused by name: `wend` and `endwhile` with the fix
  `end while`, `loop until c` with the fix `until c`.
- **`llm` prices are per million tokens**, `{ input, output, cache_read,
  cache_write }`, and `llm.cost` answers `unknown` when a count or a needed
  price is missing rather than a cost that is too low. Money keeps 1e-6 USD,
  so price a run from its SUMMED usage (`llm.add_usage`), not by adding
  per-call costs.
- **A SOAP fault's code is `error.details.fault`**, not `error.code`: a raised
  record's `code` field becomes `error.code` itself, so `soap` names it
  `fault` (`subfault`, `reason`, `actor`, `detail`, `status`, `version`
  beside it).
- **`gbasic --gsql DB` is a SQL prompt**, and it handles `BEGIN`, `COMMIT`
  and `ROLLBACK` itself: G-SQL refuses them as SQL text in a program (use
  `db.begin()`, `db.commit()`, `db.rollback()`), and one request is one
  statement.
- **`distance(a, b, metric)` is smaller-is-nearer for all three metrics**,
  `"ip"` included (it is the negative inner product, as pgvector's `<#>`). A
  vector is immutable: build a new one from `array(v)`.

## Performance traps (correctness-adjacent)

- **Building a string by repeated `+` is O(n²)** — each concatenation allocates
  and copies both sides. Collect the pieces in an array and `join` once. This is
  the one that is still real; measured 0.33 s to build 200 000 characters that
  way, 8.11 s for 800 000. Pinned by the negative control in
  `tests/run_arridx.sh`, which requires this to stay quadratic — so if it is ever
  fixed, that test fails and this bullet has to be rewritten rather than left
  standing as a lie.
- **Arrays are not a trap** (they were until 2026-07-23). `arr[i]` inside
  `while i < count(arr)`, and accumulating with `append`, are both **linear** —
  arrays are a shared refcounted store with copy-on-write, so reading a variable,
  indexing and passing an array to a function are O(1), and `append` grows by
  doubling. Measured at 1 000 000 elements: indexed read 1.14 s, append 0.70 s,
  `for each` 0.84 s. `for each` is still the more readable loop and is slightly
  faster, but the O(n²) reason for preferring it is gone. Guarded by
  `tests/run_arridx.sh`, which fails if any of them goes superlinear.
- **Reading a string variable is not a trap** (it used to be). It shares the
  buffer rather than copying it, so passing a large string to a function, or
  touching it inside a loop, costs nothing proportional to its size. Character
  access is O(1) and a full scan is O(n) in either direction — measured in
  `tests/run_stridx.sh`, which fails if that stops being true.
- **Records are not a trap either** (they were until 2026-08-13). Keying data by
  string — `r["k" + string(i)] = v` in a loop, then reading it back — is
  **linear**, so a record is a usable map. Two things changed: field lookup uses
  a hash index once a record is big enough to need one, and the field array is
  shared with copy-on-write instead of being duplicated on every read of the
  variable. Both were needed; either alone leaves the loop quadratic. Measured:
  building 32 000 fields 3.42 s → 0.04 s, and 128 000 fields (previously not
  finishing in useful time) 0.13 s. Reading is flat in the record's size — 300
  000 lookups of one key cost the same against a 1 000-field record as an 8 000
  -field one, where before they cost 0.65 s and 8.41 s. Guarded by
  `tests/run_recidx.sh`, which fails if a lookup ever starts scaling with the
  record again. Still proportional to the field count, by design: assigning a
  record to a name that already holds an equal one compares them field by field
  to decide whether a watcher fires.

---

Negative knowledge in one line each — feature you expect → gBASIC instead:
`wend` → `end while`; `<>` → `!=`; `a % b` → `mod(a, b)` (floored);
`&` → `+`; `rem`/`//` → `'`; `let x = 1` → `x = 1`; `dim x` → just assign; `s[i]` → `mid(s,i,1)`;
`print a, b` → `print(string(a)+" "+string(b))`; exception catch → `on error goto next` + `if error then`;
`print #f` / stderr redirect → `print to error x`.
