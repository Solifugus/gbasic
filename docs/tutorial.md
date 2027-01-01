# gBASIC Tutorial

gBASIC (Good BASIC) is a modern BASIC for readable, business-style programs. It keeps
BASIC's plain syntax but adds ideas you don't usually find together:
domain-aware **modifiers/lenses**, reactive **watchers**, prototypal objects
with **Policy-Based Inheritance**, shared-nothing **actors**, and first-class
**functions and methods** — over a small, dependency-light C interpreter.

This tutorial teaches gBASIC 1.0 through short, runnable examples. Every
example here runs on the interpreter as written — `tests/run_doc_examples.sh`
executes each one of them. For exhaustive
detail on any topic, see the companion [`reference.md`](reference.md); for
worked programs, see `examples/`.

> **How to read this.** Sections marked **Theory** explain the idea *behind* a
> feature — why it exists and how to think about it. They are the parts most
> worth reading slowly, because several gBASIC features look familiar but behave
> differently from their lookalikes in other languages.

## Your first twenty minutes

Each of these is covered properly further down. They are collected here because
they are the ones people hit *before* they get that far — cases where the
obvious guess is close enough to look right and fails on a detail.

| You'll probably write | It actually is | Why |
|---|---|---|
| `p = $19.99` | `p{USD}= 19.99` | There is no money *literal* — and the error now says so, and shows this form. A modifier gives the value its kind; the result is a real `money`. → [Money & dates](#money-dates-times-and-durations) |
| `d = today()` | `d{day}= now()` | There is deliberately no `today()`; derive a date from `now()` with the `(day)` lens. → [Money & dates](#money-dates-times-and-durations) |
| `w = spawn worker` | `w = spawn worker(self())` | `spawn` needs the call form even when you pass nothing of your own — otherwise it is a *parse* error. → [Actors](#actors-and-concurrency) |
| `watch(a)` before `a` exists | declare `a` first, then `watch(a)` | A watcher reads its variables immediately. Written first it raises `undefined variable`, **carries on**, and the value you expected reads as `nothing` later. → [Watchers](#watchers) |

Two more worth knowing before you start:

- **`!=`, not `<>`**, for "not equal".
- **`mid` is 0-based and strings are not indexable** — `s[0]` raises; use
  `mid(s, 0, 1)`.
- **A missing value has two shapes**, `unknown` and `nothing`, and
  `default(v, fallback)` covers both — `port = default(env("PORT"), "8080")`.

## Contents

- [Running programs](#running-programs)
- [Variables](#variables)
- [Strings, Unicode, and bytes](#strings-unicode-and-bytes)
- [Regular expressions](#regular-expressions)
- [Modifiers and lenses](#modifiers-and-lenses)
- [Arrays and records](#arrays-and-records)
- [Nothing and unknown](#nothing-and-unknown)
- [Control flow](#control-flow)
- [Functions](#functions)
- [First-class functions and methods](#first-class-functions-and-methods)
- [Objects: Policy-Based Inheritance](#objects-policy-based-inheritance)
- [Watchers](#watchers)
- [Actors and concurrency](#actors-and-concurrency)
- [Errors](#errors)
- [Money, dates, times, and durations](#money-dates-times-and-durations)
- [Files and locks](#files-and-locks)
- [Serialization](#serialization)
- [Core builtin functions](#core-builtin-functions)
- [Libraries and load](#libraries-and-load)
- [Databases: SQLite and PostgreSQL](#databases-sqlite-and-postgresql)
- [Calling web APIs (WebClient)](#calling-web-apis-webclient)
- [Serving HTTP requests (WebServer)](#serving-http-requests-webserver)
- [Working with models: the AI stack](#working-with-models-the-ai-stack)
- [Security helpers: passwords and tokens](#security-helpers-passwords-and-tokens)
- [Larger example and where to go next](#larger-example-and-where-to-go-next)

## Running programs

```basic
print("hello, world")
```

Run it:

```sh
./gbasic hello.gbas
```

**`.gbas` is what a gBASIC file is called** — a program or a library. `.bas` is
read too and always will be, since it is what the books teach and what every
program written before 2026-12-12 is named; `.gbas` is the default because
`.bas` belongs to several BASIC dialects at once, so editors and file managers
guess wrong about it.

Programs may be wrapped explicitly in a `program` block:

```basic
program demo(args)
    print("hello from program")
end program
```

If a file has no `program` block, the whole file is treated as an implicit
program. `args` is the array of command-line arguments.

`print` writes to standard output — the program's data. Anything that is *not*
data (progress, warnings, usage text) belongs on standard error, which is what
`print to error` is for:

```basic
print to error "reading input..."
print("the answer is 42")
```

Keeping them apart is what lets your program be used in a pipeline: the reader
downstream gets the data alone, and the messages still reach the terminal.

```sh
./gbasic report.gbas > data.csv      # messages on screen, data in the file
./gbasic report.gbas 2>/dev/null     # or hide the messages entirely
```

Useful CLI flags:
`./gbasic --tokens file.gbas` (dump tokens), `--ast` (dump the parse tree),
`--add-loads` (suggest `load` lines), `--line-buffered` (flush stdout at every
line, so output is visible as it is printed when you pipe it somewhere),
`--version`.

## Variables

Assign with `=`. Types are dynamic; values are typed.

```basic
name = "Ada"
age = 37
ready = true

print(name)
print(age + 1)
print(ready)
```

To change a value using its own, the four compound forms save repeating the
name — `x += e` means exactly `x = x + e`, and works wherever the operator
does:

```basic
total = 0
total += 5          ' numbers
line  = "a"
line += "b"         ' strings
due{date}= "2026-08-25"
due  += 3 days      ' dates and durations
```

`-=`, `*=` and `/=` follow the same rule.

### Locking a variable to a type

A colon and a type after the name **lock** the variable. The value converts
into the type now, and on every later assignment:

```basic
qty:number = "42"     ' text from a form, a file, a command line
print(qty + 1)        ' 43, not "421"
qty = "7"
print(qty * 2)        ' 14: still a number
```

A value that cannot convert is refused, and the message names the line that
locked the variable. To change the type, say so with a new lock:
`qty:text = "many"`. The types are `number`, `string` (or `text`), `boolean`,
`date`, `time`, `datetime`, `duration`, `money(USD)`, `file` and `dir`, and a
locked variable may still hold `nothing`. A variable without a lock behaves as
before. Functions take the same types for their parameters and their result:

```basic
function line_total(qty:number, price:money(USD)):money(USD)
    return price * qty
end function

print(line_total("3", "1.25"))     ' 3.75
```

See [Typed variables](reference.md#typed-variables) for the full rules.

Identifiers are case-sensitive. Strings use double quotes and may contain literal
newlines:

```basic
description = "You are in a stone hall.
Water drips from the ceiling."
print(description)
```

Escapes `\n`, `\t`, `\"`, `\\`, and `\u{...}` work. An unknown escape, or a
string that reaches end-of-file before its closing quote, is an error.

## Strings, Unicode, and bytes

A gBASIC string is a **binary-safe sequence of bytes**, UTF-8 by convention. It
carries an explicit length, so *any* byte — including a NUL (`chr(0)`) — is valid
content. Strings are not NUL-terminated from your program's point of view.

String operations come in two families:

**Character-oriented (Unicode codepoints).** `len`, `left`, `right`, `mid`,
`reverse`, `find`, `chr`, and `code` count and slice by **codepoint**, so they
never split a multibyte character:

<!--fragment: expression/result annotations, not a program -- the last line is a bare literal-->
```basic
len("café")            ' 4   codepoints
mid("café", 3, 1)      ' "é"  (0-based; never splits a codepoint)
chr(233)               ' "é"  one codepoint, 2 UTF-8 bytes
chr(128512)            ' "😀" one codepoint, 4 UTF-8 bytes
code("é")              ' 233
"\u{1F600}"            ' "😀"  codepoint escape by hex value
```

**Byte-oriented (raw).** `byte_count`, `byte_at` (0-based), and `from_bytes`
work on raw bytes, for binary and protocol work:

```basic
byte_count("café")     ' 5   UTF-8 bytes (len is 4)
byte_at("ABC", 0)      ' 65
from_bytes([72, 105])  ' "Hi"
from_bytes([0, 255])   ' a two-byte binary string
```

> **Theory — why two families.** Most languages force one model: either a string
> is "characters" (and binary data is awkward) or it is "bytes" (and Unicode is
> awkward). gBASIC keeps both views over the *same* binary-safe storage. Text
> code stays codepoint-correct without a separate type, while protocol/file code
> can drop to bytes when it needs to. Comparison is by byte sequence (which is
> also correct codepoint order for valid UTF-8). Case (`upper`, `lower`,
> `{caseless}`) is **Unicode's**, the same in every locale: `upper("café")` is
> `"CAFÉ"`, `upper("straße")` is `"STRASSE"`, and `"Émile" {caseless}= "émile"`
> is true. Normalization is future work.

## Regular expressions

A regex is a **value**, made with `regex(pattern [, flags])`, and the string
verbs you already know are overloaded to accept one — there is no parallel
`re_*` family:

```basic
digits = regex("[0-9]+")

print(contains("order 1500", digits))          ' true
print(replace("a1b22c", digits, "#"))          ' a#b#c
print(split("one, two,three", regex(", *")))   ' ["one","two","three"]
```

A plain **string** second argument still means a **literal** — `contains(s,
".")` looks for an actual dot; only a regex value switches the verb into
pattern mode. Matching, which needs to return more than a yes/no, has its own
verbs:

<!--needs-context-->
```basic
m = match("order 1500 shipped", digits)
print(m.text)      ' 1500
print(m.start)     ' 6      — a CODEPOINT offset, so mid(s, m.start, m.length) composes
print(m.length)    ' 4
all = match_all("a1b22c", digits)
print(count(all))  ' 2
```

A miss returns `unknown` — not an error, not an empty string — so a
non-matching line propagates as absence, the same policy misses follow
everywhere else. Capture groups arrive in `m.groups`, where a group that did
not participate is `unknown` while a group that matched the empty string is
`""` (the two are different facts). Flags: `"i"` (caseless), `"s"` (dot
matches newline), `"m"` (`^`/`$` per line). The engine is PCRE2, so Perl's
shorthands such as `\d` and `\w` work as they do there.

## Modifiers and lenses

A **modifier** attaches domain meaning to an *assignment* or a *comparison*. It
is gBASIC's most distinctive everyday feature.

Assignment modifiers transform the value being stored. They are written in
braces before the `=`:

```basic
price{USD}= 19.95          ' money value, stored as cents
due{date}= "2026-05-15"    ' a date value
command{trimmed}= "  Help "
command{lowered}= command
code{uppered}= "abc"
words{split}= "apple banana orange"   ' -> ["apple","banana","orange"]
line{join ", "}= words                ' -> "apple, banana, orange"
n{length}= line
age{number}= "42"
text{string}= age
```

Comparison modifiers (also called **lenses**) transform or implement a
comparison. They use **brace** syntax `{ ... }` between the two sides:

```basic
if "Joe Barnes"{caseless}= "joe barnes" then
    print("match")
end if
```

You can define your own. An assignment modifier receives `value`; a comparison
modifier receives `left`, `right`, and `operator`:

```basic
modifier shout for assign
    return upper(value)
end modifier

modifier rounded(n) for compare
    return compare(round(left, n), operator, round(right, n))
end modifier

a = 1.234
b = 1.235
if a {rounded 2}= b then
    print("rounded match")
end if
```

> **Theory — meaning at the boundary.** A value's *interpretation* often lives
> at the moment you store or compare it, not in a separate type declaration.
> "These are US dollars," "compare these case-insensitively," "truncate this
> timestamp to a day." gBASIC lets you name that interpretation exactly where it
> applies — the assignment or the comparison — instead of wrapping everything in
> classes or helper calls. Built-in modifiers (`USD`, `date`, `trimmed`,
> `caseless`, the date/time lenses, …) cover common cases; libraries can export
> more (`export modifier …`). Both forms are written in **braces** —
> `total{USD} = 19.95` assigns, `if name{caseless} = "joe"` compares — and
> position, not punctuation, is what tells them apart. The older parenthesized
> spelling (`name (caseless)= …`) was retired in rc6 and is now a parse error.

## Arrays and records

Arrays use brackets and are 0-indexed:

```basic
scores = [88, 91, 91, 74, 100]
print(scores[0])
print(len(scores))
print(mean(scores))
print(mode(scores))
```

Array helpers modify or return arrays:

```basic
items = ["banana"]
append(items, "orange")
prepend(items, "apple")
print(join(items, ", "))

if contains(items, "banana") then
    print("has banana")
end if
```

`remove_value(items, value)` removes the first match; `first(items)` /
`rest(items)` split head and tail; `find_by(records, field, value)` returns the
first matching index or `nothing`.

Records use braces. Fields may be written `name = value` or `name: value` —
and a key may be a **quoted string**, which admits names an identifier cannot
spell (`{ "content-type": "text/html" }`, read back as
`r["content-type"]`). That closes a real asymmetry: `decode` has always
produced records with such keys from JSON; now the literal syntax can write
them too.

```basic
customer = {
    name = "Ada",
    age = 37,
    balance = 120.00
}

print(customer.name)
customer.name = "Grace"

field = "age"
print(customer[field])          ' dynamic access; key must be a string
print(customer["nickname"])     ' missing dynamic field reads as unknown
customer["nickname"] = "Amazing Grace"   ' assignment creates it

items = [{name = "lamp", location = "cellar"}]
items[0].location = "inventory"
```

Static field access uses a literal name (`customer.name`); dynamic access
(`customer[field]`) evaluates the key at runtime. Arrays take numeric indexes;
records take string keys.

## Nothing and unknown

gBASIC has **two** absence values, and the distinction matters:

```basic
x = nothing      ' deliberate absence — "there is none"
y = unknown      ' exists, but the value is not known yet

print(x = nothing)    ' true:    nothing is an ordinary value
print(y = unknown)    ' unknown: a fact nobody has equals nothing, not even itself
if is_nothing(x) and is_unknown(y) then
    print("distinct")
end if
```

> **Theory — absence vs. ignorance.** A single `null` conflates two different
> facts: "this has no value" and "we don't know this value." gBASIC separates
> them. `nothing` is a chosen, final absence (an empty result, a removed field).
> `unknown` is a placeholder for information that exists but hasn't arrived —
> a missing dynamic record field reads as `unknown`, and `env(name)` returns
> `unknown` for an unset variable. Keeping them distinct lets you branch on
> "not set yet" without mistaking it for "set to empty." Test with `is_nothing`
> and `is_unknown`.
>
> `unknown` follows SQL's rules for `NULL`: comparing or adding to it answers
> `unknown`, and `unknown and false` is `false` while `unknown and true` is
> `unknown`. An `if` refuses an `unknown` rather than guessing, so
> `if r["b"] = 1` raises when `r` has no `b`. Ask first:
> `if not is_unknown(r["b"]) and r["b"] = 1`.

## Control flow

`if`/`else`:

<!--needs-context-->
```basic
if ready then
    print("ready")
else
    print("waiting")
end if
```

A single statement may follow `then`/`else` on the same line; an inline final
branch ends the conditional without `end if`:

<!--needs-context-->
```basic
if ready then print("ready")
else print("waiting")
```

When the final branch starts on the next line, keep `end if`. Inline branches
hold one simple statement (assignment, `print`, a call, `return`, `goto`,
`break`, `continue`); use the multiline form for nested blocks.

`else if` chains conditions, and the whole chain closes with **one** `end if`:

```basic
score = 72
if score < 50 then
    print("fail")
else if score < 80 then
    print("pass")
else
    print("distinction")
end if
```

A trailing `else` is optional; without one, an unmatched chain simply does
nothing. Rungs may be inline (`else if n = 2 then return "two"`) or blocks, and
the two mix freely.

When every branch tests the **same subject**, `consider` names it once instead
of repeating it per rung — often the better choice:

```basic
grade = "B"
consider grade
if "A" then
    print("excellent")
if "B" then
    print("good")
else
    print("see me")
end consider
```

`consider true` does the same for arbitrary conditions, if you prefer the
decision-table shape to a chain.

`while` with `break`/`continue`:

```basic
i = 0
while i < 5
    i = i + 1
    if i = 3 then continue
    print(i)
end while
```

A counted `for` when you want a number rather than an element. `to` is
**inclusive**, `step` defaults to 1 and may be negative or fractional:

```basic
for i = 1 to 5
    print(i)                ' 1 2 3 4 5
next i

for i = 10 to 0 step -2     ' 10 8 6 4 2 0
    print(i)
end for
```

A `for` closes with **`next`**, **`next <name>`**, or **`end for`** — the same
statement, three spellings. If you name it, the name must be the loop's own
variable; `next y` on a loop over `x` is refused rather than quietly closing
something else, which is what classic BASIC did.

The bounds are read **once**, at the start, so changing them inside the body
does not move the finish line. The counter is an ordinary variable and keeps
its last value after the loop. `for i = 5 to 1` — a limit already passed, with
no negative step — simply does not run; and `step 0` raises rather than looping
forever.

When you want the body to run **at least once** and then decide, use `do`:

```basic
tries = 0
do
    tries += 1
until tries >= 3
```

`while` checks before the body, `do … until` checks after — that is the whole
difference, and it is why there is no pre-test `do while … loop`. `until` is a
**stop** condition: the body repeats until it becomes true. There is no
continue-condition form, because it would just be `until not c` — and `!<`/`!>`
usually save you the `not`:

```basic
' "keep going while attempts < 3"
attempts = 0
do
    attempts += 1
until attempts !< 3
print(attempts)
```

`for each` iterates arrays (and `keys(...)`/`values(...)` of records). The
`each` word is optional — `for v in xs` is the same as `for each v in xs`:

```basic
for each item in ["lamp", "key", "coin"]
    print(item)
end for

player = {name: "Ada", score: 10}
for each k in keys(player)
    print(k + ": " + string(player[k]))
end for
```

`break` leaves the nearest loop and `continue` starts its next iteration.
Either can **name a loop**, which is how you escape an inner loop into an
outer one:

```basic
for x = 1 to 4
    for y = 4 to 1 step -1
        if y = x then continue x    ' abandon y, take the next x
        print(string(x) + "," + string(y))
    next y
next x
```

The name is a loop variable, so it always picks a `for`; a named flow passes
straight through any `while` or `do` in between, because those have no name to
match.

`consider` is a clean multi-way dispatch on one subject:

<!--needs-context-->
```basic
consider command
if "look" then
    look()
if "inventory" then
    show_inventory()
else
    print("I do not understand.")
end consider
```

The subject after `consider` is evaluated once. Each `if expr then` branch at the
same indentation as `consider` compares the subject with `=`; only the first
match runs. `else` runs if nothing matched. `break` exits the `consider`.

## Functions

```basic
function add(a, b)
    return a + b
end function

print(add(2, 3))
```

Parameters and other assignments inside a function are local; globals remain
visible unless shadowed. Function calls are expressions (so they can appear in
comparisons) but **not** assignment targets — `len(words) = 0` is invalid.
Labels with `goto`/`gosub` are available inside functions.

## First-class functions and methods

A bare function name is a **value**: you can store it, pass it, compare it, and
call it.

```basic
function greet(name)
    return "hello, " + name
end function
function double(n)
    return n * 2
end function

g = greet                  ' a function value
print(type(g))             ' "function"
print(g("world"))          ' "hello, world"

function apply_twice(f, x)
    return f(f(x))
end function
print(apply_twice(double, 5))   ' 20

print(g = greet)           ' true  (same-reference equality)
print(g != double)         ' true
```

A function value stored in a **record field** becomes a **method**. When you
call it through the object, `this` is bound to that object at the call site:

```basic
function deposit(amount)
    this.balance = this.balance + amount
    return this.balance
end function
function describe()
    return this.name + ": " + string(this.balance)
end function

account = { name: "checking", balance: 0, deposit: deposit, describe: describe }
print(account.deposit(100))    ' 100
print(account.deposit(50))     ' 150
print(account.describe())      ' "checking: 150"
print(account.balance)         ' 150  — the write persisted
```

Dispatch falls out naturally: two records with the same field name holding
different function values do different things.

```basic
function loud()
    return upper(this.text)
end function
function soft()
    return lower(this.text)
end function
a = { text: "Hello", say: loud }
b = { text: "Hello", say: soft }
print(a.say())     ' "HELLO"
print(b.say())     ' "hello"
```

There is **define-and-attach** sugar for adding a method to an existing record.
`function obj.name(...)` is an executable statement — it is *not* hoisted, so
`obj` must already be a record when the line runs:

```basic
account = { name: "checking", balance: 0 }

function account.deposit(amount)
    this.balance = this.balance + amount
    return this.balance
end function

print(account.deposit(200))    ' 200
print(type(account.deposit))   ' "function"
```

> **Theory — references, not closures (yet).** A gBASIC function value is a
> *reference to a function*, not a closure that captures surrounding variables.
> Its behavior is fixed; its *receiver* is not. Methods get their object from the
> **call site** (`this` is whatever you called the function *through*), which is
> why the same function can serve as a method on many different records, and why
> dynamic dispatch needs no class hierarchy — just "which function value is in
> this field." Closures, bound methods, and inline lambdas are deliberately
> deferred. (`this.field = …` writes through the object and honors PBI policies —
> see the next section.)

## Objects: Policy-Based Inheritance

gBASIC objects are **prototypal**: a record is a prototype, and `new <prototype>`
derives an instance. An optional `with { … }` block customizes it.

```basic
account = { owner: "unnamed", balance: 0 }
a = new account with { owner: "Ada", balance: 100 }
print(a.owner)     ' "Ada"
```

What makes inheritance interesting in gBASIC is that each field can declare a
**policy** — written in parentheses before the `:` — that controls how it behaves
on derivation:

| Policy | Meaning |
| --- | --- |
| `copy` (default) | Instance gets an independent value; writes never affect the prototype or siblings. (Copy-on-write under the hood.) |
| `link` | Instance shares one storage cell with the prototype; a write through any alias is visible to all. |
| `reset <expr>` | `<expr>` is re-evaluated at each `new`, so every instance gets a fresh value. |
| `exclude` | Field stays on the prototype but is omitted from instances. |

```basic
function next_id()
    return secure_token(6)
end function

widget = {
    name   (copy):  "unnamed",   ' private per instance
    pool   (link):  "main",      ' shared across instances
    id     (reset next_id()): "",' fresh per instance
    scratch (exclude): "tmp"     ' not present on instances
}

a = new widget with { name: "A" }
b = new widget with { name: "B" }
print(a.id != b.id)          ' true  — reset fired twice
print(has(a, "scratch"))     ' false — excluded
```

A field named `constructor` is special: `new` calls it automatically after
derivation, with `this` set to the new instance. Inputs arrive via `with { … }`
and are read off `this`:

```basic
function constructor()
    this.balance = this.opening
    this.label = "acct:" + this.name
end function

Account = { name: "", opening: 0, balance: 0, label: "", constructor: constructor }
a = new Account with { name: "alice", opening: 100 }
print(a.balance)   ' 100
print(a.label)     ' "acct:alice"
```

> **Theory — inheritance as a per-field policy.** Classical OO bundles one
> inheritance rule for a whole class (and you fight it with overrides, mixins,
> `static`, deep-copy helpers). PBI turns the inheritance *rule itself* into data
> attached to each field. Want shared state? `link`. Want a fresh id, clock, or
> RNG seed per instance? `reset`. Want private-by-default value semantics? `copy`
> (the default). Derivation is recursive — a `copy` field that holds an instance
> is re-derived, so nested `reset`s re-fire — and instances keep their policies,
> so an instance can serve as a prototype for further derivation. Because
> policies are per field, you compose behavior without a class tree. See
> [pbi_design.md](pbi_design.md) for the full rationale.

## Watchers

A **watcher** is a reactive block over one or more stored paths. It runs once
when registered, then again — synchronously — after any later change to a
matching path.

```basic
a = 10
b = 20

watch(a, b)
    c = a + b
end watch

print(c)     ' 30
a = 15
print(c)     ' 35  — the watcher re-ran when `a` changed
```

Equal-value writes do not trigger watchers, so there are no redundant runs:

```basic
count = 0
watch(count)
    print(count)
end watch
count = 0    ' no run (unchanged)
count = 1    ' runs
```

Suppress triggering for a region with `without watchers`:

```basic
without watchers
    a = 100
end without
```

Give a watcher a **name** and it becomes a first-class value you can turn
off, store, and find again:

<!--needs-context-->
```basic
watch recalc(a, b)
    c = a + b
end watch

unwatch recalc           ' off — assignments to a and b no longer re-run it
print(recalc.name)       ' recalc
print(recalc.targets)    ' ["a","b"]
```

Two properties are worth leaning on. Re-declaring `watch recalc(...)` while
`recalc` holds a live watcher **replaces** it rather than stacking a second
one, so setup code is safe to re-run. And `watchers()` returns every live
handle, so a watcher whose variable you lost is still reachable — nothing
can fire with its off-switch out of reach.

> **Theory — reactivity built into storage.** A watcher is not an event callback
> you wire up and tear down; it is a standing relationship over *storage paths*.
> Triggering is **immediate and synchronous**: a mutation runs its matching
> watchers before execution continues past the mutating statement, so dependent
> values are consistent the moment you read them. Matching is symmetric at dot
> boundaries — `watch(state)` sees `state.value` change, and `watch(state.value)`
> sees `state` replaced wholesale — and array element changes register at the
> containing array path. Within one trigger cascade a pending watcher runs at
> most once (and sees the latest state), and a runaway cascade is capped with a
> structured error (`error.code = 1005`, `error.source = "watcher"`). This same
> model powers WebServer: you `watch` a request queue rather than registering
> handlers.

## Actors and concurrency

gBASIC runs concurrent work as **actors**: isolated OS processes that share no
memory and communicate only by **copying messages**. Five primitives carry the
whole model.

```basic
function worker(name, parent)
    while true
    consider receive()
    if "ping" then
        send(parent, "pong from " + name)
    if "stop" then
        return
    end consider
    end while
end function

program main(args)
    me = self()
    a = spawn worker("a", me)
    send(a, "ping")
    print(receive())          ' "pong from a"
    send(a, "stop")
end program
```

- `spawn worker(args…)` starts a new actor and returns a **handle**. `worker`
  must be a `function` in the program, and the program must run from a file (the
  child re-execs it). The args are copied to the child; a handle among them
  (including `self()`) is passed through so the child can message back.
- `send(handle, value)` copies `value` into the target's mailbox (non-blocking;
  per-sender FIFO).
- `receive()` blocks for the next message.
- `receive(tag)` is **selective**: it returns the next message whose tag matches
  (the string itself, or an array's first element), leaving others queued.
- `receive(<duration>)` is a **timeout**: returns the message, or `nothing` if
  none arrives in time (e.g. `receive(5 seconds)`).
- `self()` is this actor's own handle.

<!--needs-context-->
```basic
send(me, ["data", 42])
msg = receive("data")          ' selective by tag
print(msg[1])                  ' 42
t = receive(1 seconds)         ' timeout
print(is_nothing(t))           ' true
```

You can also `monitor(handle)` to be told when another actor dies — the death
arrives as an ordinary tagged message `["down", handle, reason]` — and
`demonitor(handle)` to stop.

> **Theory — watcher boundaries are concurrency boundaries.** Actors share
> nothing: every message is a deep, typed snapshot (built on `serialize`), so a
> received value is fully independent of the sender's. Mutating it cannot fire
> the sender's watchers, and a record's `link` fields arrive as plain copies —
> the reactive graph stops exactly at the process boundary. That is the whole
> safety story: no shared mutable state means no locks, no data races, no
> "spooky action." Messages can themselves carry **actor handles**, so actors can
> introduce one another and form arbitrary topologies (supervisors, pipelines,
> rings). The trade-off is that live, unsendable things — database connections,
> GUI widgets — cannot cross a boundary; you keep those inside one actor. See
> [multiprocessing_design.md](multiprocessing_design.md).

## Errors

The default is **propagate**: a runtime error unwinds outward, and if nothing
handles it the program stops with a nonzero exit status. Handling is
**frame-scoped** — `on error` governs the function that executed it and nothing
else, so nothing is caught unless you can see the `on error` line in the same
function.

`on error goto next` says "let raises here fall through, I will check":

```basic
on error goto next
text = read(config_path)
if error then
    print to error "config unreadable: " + error.message
    text = "{}"
end if
```

The raising statement is abandoned, so its target keeps its previous value (or
stays unbound) — assign the fallback **inside** the check block, as above.
Inside a loop, fall-through goes to the next statement of the loop body, so a
per-item failure is handled per item and the loop carries on.

Because the handler belongs to one frame, a function can absorb a failure and
hand its caller a clean answer:

```basic
function safe_div(a, b)
    on error goto next
    q = a / b
    if error then
        return -1
    end if
    return q
end function
```

The caller of `safe_div` never learns anything went wrong — no mode leaks out,
and a function you call is never covered by *your* handler unless it arms its
own.

### Checking is claiming

Bare `error` asks *"is there an unacknowledged error?"* **and claims it**. It is
true exactly once per raise, so a second `if error then` is false rather than a
stale trap, and `e = error` acknowledges and snapshots in one move. Reading a
field — `error.message`, `error.source`, `error.code`, `error.line` — does *not*
claim, which is exactly why the block body above can still describe what it
caught.

That distinction has teeth, because of two rules that keep deferred checking
honest:

1. **One pending error at a time.** If a second raise arrives while one is still
   unacknowledged, it is *not* absorbed — it escapes the frame as though you had
   no handler. So reading only `error.message` and moving on is a mistake the
   language will tell you about.
2. **A pending error never dies quietly.** Return from a function — or end the
   program — with one unacknowledged, and it re-raises at the call site.

Together they mean **no raise can vanish**. Forgetting a check produces noise,
never silence. That is the deliberate difference from the "resume next" style
of older BASICs, where a forgotten check swallowed the error whole.

### Jumping instead

`on error goto <label>` jumps rather than falling through. Firing **disarms** the
frame, so a raise inside the handler propagates instead of looping; re-arm by
executing `on error goto` again. The jump is itself the acknowledgment, so inside
the handler bare `error` is false while `error.message` still reads:

```basic
function risky(n)
    on error goto failed
    return "ok " + string(1 / n)
failed:
    print to error "recovering: " + error.message
    return "fallback"
end function
```

`on error stop` restores the default for the rest of the frame.

### Raising

`error "message"` raises explicitly, and a record raises **structurally**:

<!--needs-context-->
```basic
error { message: "insufficient funds", balance: b, needed: amt }
```

`message` is required; anything else you attach arrives on `error.details`, so a
library can hand callers error *data* instead of a string to pattern-match. Since
a snapshot carries its own `message`, **re-raising is just `error e`** — and it
keeps the original location and `error.trace`, an array of `{name, path, line,
column}` innermost first. Module errors also carry a `source` (`"watcher"`,
`"sqlite"`, `"postgres"`, `"actor"`, …) and a numeric `code`, so you can branch
on where a failure came from:

<!--needs-context-->
```basic
on error goto next
r = charge(card)              ' any raising call
if error then
    consider error.source
    if "postgres" then
        retry_later()
    else
        error error           ' not ours -- pass it on
    end consider
end if
```

### Warnings

Some things are not failures but are worth saying. A warning fires from a
statement that **completed**, and the channel exists so you can suppress advice
where you meant it and escalate it where it must not be ignored:

```basic
on warning stop        ' every warning becomes a raise -- put this in CI
on warning ignore      ' ...or silence one you meant, in this function only
```

The default is `on warning print`: stderr, keep going. `on warning goto next`
records it instead, and you check it exactly like an error, with the same
claiming rule — bare `warning` claims, `warning.field` reads:

<!--needs-context-->
```basic
on warning goto next
returns_a_value()          ' result discarded -- warns
if warning then
    print to error warning.message
end if
```

Mode lookup runs *outward*: your `on warning ignore` also silences warnings
raised inside functions you call. That is deliberate and the opposite of error
handling — a failure is the callee's business, but the noise budget is yours.

`warning` is not a keyword. A variable of that name shadows it, and
`r.warning` is an ordinary field. Raise one with `warning("message")`.

### Values instead of raises

Handling a raise is cheap now, but an API that reports failure **as a value** is
still often the better tool — when failure is an expected outcome rather than an
exceptional one, or when you want detail a raise would only summarize. The
flagship is `try_decode`, the non-raising twin of `decode` for JSON you did not
produce yourself:

<!--needs-context-->
```basic
r = try_decode(text_from_elsewhere)
if r.ok then
    handle(r.value)
else
    print to error "bad JSON: " + r.message + " at line " + string(r.line)
end if
```

It shares `decode`'s parser exactly — both accept the same dialect and
diagnose an input identically — so checking first costs nothing and never
disagrees with the real parse. It tells you *where* the JSON is malformed, which
a caught raise would only describe.

## Money, dates, times, and durations

Money, dates, times, and durations are **first-class value types**, not just
formatted numbers and strings.

Datetime components come out as numbers with dot access — `d.year`,
`d.month`, `d.day`, `d.hour`, `d.minute`, `d.second`, plus `d.weekday`
(ISO: Monday=1 … Sunday=7), `d.dayname`, `d.day_of_year`, `d.precision`, and
`d.time` (the time of day, as an exact duration since midnight). A field finer
than the value's precision reads as `unknown`. Durations answer
`dur.total_seconds` (refused for month-bearing durations, which have no fixed
length) and their stored components.

`USD` creates money, stored internally as integer cents:

```basic
price{USD}= 19.95
tax = price * 0.08          ' money × number
total = price + tax         ' money + money
if total > price then print("greater")
```

Dates and times come from the `{date}=` / `{time}=` modifiers; precision is
inferred from the string (a date-only string is day-precise, a full timestamp is
second-precise):

```basic
d{date}= "2026-05-15"
t{date}= "2026-05-15 12:05:03"
```

Durations are first-class and compose with date arithmetic:

```basic
start{date}= "2026-05-15 13:10:00"
print(start + 1 hour 20 minutes)    ' 2026-05-15 14:30:00
print(start + 2 days)
```

Units: `years months weeks days hours minutes seconds` (singular spellings work
too). Pull or truncate parts with **lenses** — `year month day hour minute
second` — as assignment modifiers or comparison lenses:

<!--needs-context-->
```basic
y{year}= t                 ' 2026
if d {day}= t then print("same day")     ' compare at day precision
```

Bare date/time `=`/`!=` is *exact* (values match only if their fields **and**
precision match); use a `{…}` lens when you want precision-tolerant comparison.

The `now()` builtin returns the current local time as a second-precision
`datetime` — the primitive for deadlines and expiry:

```basic
deadline = now() + 8 hours
expired = now() > deadline           ' false until the deadline passes
today{day}= now()                    ' truncate to a date via the day lens
```

> **Theory — domain types, not stringly-typed data.** Money as cents, dates with
> explicit precision, and durations as values mean the language enforces what
> would otherwise be convention: you can't accidentally add two timestamps as
> floats, lose cents to floating point, or compare `"2026-05-15"` and
> `"2026-05-15 00:00:00"` as if they were the same fact. The modifier/lens system
> is what makes these ergonomic — the type is chosen at the assignment, and parts
> are read through lenses rather than string surgery. (There is intentionally no
> `today()` builtin — derive a date from `now()` via the `{day}=` lens. To build a
> timestamp from a string, `{datetime}=` always yields a full second-precision
> value, while `{date}=` infers precision from the string.)

### Calendars, date expressions, and schedules

Business-calendar work is a first-class concern. A calendar is **data** you
build and pass, not global configuration:

<!--needs-context-->
```basic
load dates
cal = dates.calendar({ holidays: [xmas], hours: { open: "9:00", close: "17:00" } })

dates.is_business_day(d, cal)
dates.add_business_days(d, 5, cal)
dates.next_business_day(d, cal)
```

Date *expressions* — "third Thursday", "first Tuesday after the 15th", "first
business day before the deadline" — are spec records shared by three verbs:

<!--needs-context-->
```basic
dates.select({ nth: 3, weekday: "thursday", within: "month" }, d, cal)
dates.select({ nth: 1, kind: "business", before: deadline }, d, cal)
dates.matches(d, rule, cal)
board = { every: "month", when: { nth: 3, weekday: "thursday" }, at: "14:00" }
meetings = dates.series(board, { from: jan1, through: dec31 }, cal)
```

Strictness lives in the anchor names (`after` excludes, `on_or_after`
includes); a spec no day satisfies yields `unknown`, while a malformed spec
raises. `dates.merge([a, b])` combines calendars as a union of constraints, so
"a day that works for everyone" is just `next_business_day` over the merge.
`schedule.slots` and `schedule.layout` (in `load schedule`) pack appointments
and sessions into the working day.

### Timezones at the edges

Inside a program, work in one timeline (UTC is the good default). Zones enter
only at the **edges** — where a human's wall-clock time comes in, or goes out —
because a server routinely serves several zones at once:

```basic
meeting{date}= "2026-11-03 09:00:00"            ' what the Chicago calendar says
utc = from_zone(meeting, "America/Chicago")     ' -> the instant, in UTC
print(to_zone(utc, "Europe/Berlin"))            ' the same instant, Berlin wall clock
print(zone_offset(utc, "America/Chicago"))      ' the offset in force, as a duration
```

Daylight-saving edges are handled the way you'd hope: a wall-clock time that
occurs **twice** resolves to the earlier instant, and one that never occurs
(the spring-forward gap) shifts forward — and `zone_resolve(d, zone)` hands
back the whole story (`{kind, utc, earlier, later}`) when you need to detect
the edge rather than accept the default. An unknown zone name is **refused**
(never silently treated as UTC), and an all-day value is refused too — a
date without a time names no instant to convert.

Every construct above is a runnable recipe in
[`docs/datetime_cookbook.md`](datetime_cookbook.md), whose examples the test
suite executes — start there.

## Files and locks

A file reference is a typed path, created with the `{file}=` modifier:

```basic
f{file}= "notes.txt"

write(f, "line one\nline two\n")
print(exists(f))            ' true
print(file_size(f))         ' byte length
print(line_count(f))        ' line count
print(read(f))              ' whole file as a string
append(f, "line three\n")

for each line in read_lines(f)
    print(line)
end for
```

`files(dir)` returns the files in a directory, each a record whose `.path` is
the file; `make_dir`, `join_path`,
`file_name`, `directory_name`, and `extension` handle paths. Advisory locking
uses a block:

<!--needs-context-->
```basic
with lock(f)
    write(f, "locked write\n")
    append(f, "still locked\n")
end with
```

The lock releases when the block ends.

## Serialization

gBASIC has three ways to turn values into text/bytes and back, and the difference
between the first two is the one that bites:

- **`json_encode(value)`** — strict [RFC 8259](https://www.rfc-editor.org/rfc/rfc8259)
  JSON. **This is the one for anything leaving gBASIC** — an HTTP body, a file
  another program reads, a message queue. It writes `null` for `nothing`, and it
  *refuses* what JSON cannot express (`unknown`, NaN, infinity, dates, money,
  live handles) rather than inventing a token for it. `json_encodable(value)`
  asks the same question without raising, so you can check before you commit.

  ```basic
  body = json_encode({ name = "launch", active = true })
  ```

- **`encode(value)` / `decode(text)`** — a gBASIC **dialect** of JSON, for
  gBASIC-to-gBASIC round trips: config you wrote, a cache you will read back.
  It writes gBASIC's own spellings for values JSON has no syntax for —
  `nothing`, `unknown`, `inf`, `nan` — so a value survives the trip intact, and
  `decode` accepts them. No other JSON parser does, so **do not put `encode`
  output on the wire.** It is also lossy for typed values (a date or money comes
  back as a string or number); use `serialize` when that matters.

  ```basic
  project = { title = "The Lantern Room", items = ["lamp", "key"] }
  text = encode(project)
  copy = decode(text)
  print(copy.title)
  ```

- **`serialize(value)` / `deserialize(bytes)`** — an exact, binary-safe
  round-trip that preserves type and content (including interior NUL bytes)
  across numbers, strings, booleans, `nothing`, `unknown`, arrays, nested
  records, dates/times, durations, money, and file references:

  ```basic
  cost{USD}= 9.99
  exact = deserialize(serialize({ when: now(), cost: cost }))   ' money + datetime, types intact
  ```

`serialize` is the foundation actor messages are built on. (PBI policies are not
preserved — a deserialized value is plain `copy` — which is the same degradation
a value undergoes when sent to another actor.) Two more helpers: `string(value)`
gives canonical display text, and `quote(value)` produces a gBASIC source literal
with escaping (handy for code generation).

In one line: **leaving gBASIC → `json_encode`; coming back to gBASIC →
`encode`/`decode`; keeping the types → `serialize`.** Choosing `encode` for the
first job is the mistake this section exists to prevent: it produces something
that looks like JSON, and the receiving parser is the one that finds out.

## Core builtin functions

These are always available — no `load` required — and stay strictly typed with
clear error messages. A working selection (see [`reference.md`](reference.md) for
the full catalog):

- **Types:** `type`, `is_string`, `is_number`, `is_boolean`, `is_array`,
  `is_record`, `is_nothing`, `is_unknown`
- **Convert:** `string`, `number`, `boolean`, `array`, `record`
- **Strings:** `replace`, `starts_with`, `ends_with`, `repeat`, `lower`, `upper`,
  `trim`, `split`, `join`, `left`, `right`, `mid`, `find`, `reverse`; Unicode/byte
  ops `chr`, `code`, `byte_count`, `byte_at`, `from_bytes`
- **Records:** `keys`, `values`, `has`, `remove_key`
- **Arrays:** `append`, `prepend`, `insert`, `remove`, `contains`,
  `remove_value`, `find_by`, `first`, `rest`, `take_first`, `take_last`,
  `reverse`, `unique`, `sort`; aggregates `count`, `len`, `sum`, `mean`,
  `median`, `mode`, `min`, `max`
- **Bitwise (32-bit unsigned):** `band`, `bor`, `bxor`, `bnot`, `shl`, `shr`,
  `rotl`, `rotr`
- **Misc:** `count`, `env`, `now`, `round`, `input`, `compare`

```basic
person = {name: "Alice", age: 30}
if has(person, "email") then print(person.email)
print(count([1, 2, 3]))       ' 3
print(replace("hello", "l", "x"))   ' "hexxo"
```

## Libraries and load

A library collects functions and exported modifiers. **A function from a
library is called with the library's name in front of it** — `text.add(2, 3)`.
Modifiers are the exception: they are used by name, and must be marked
`export modifier` to leave the library at all.

```basic
library text
    function add(a, b)
        return a + b
    end function

    function add_thrice(a)
        return add(a, add(a, a))   ' its OWN function: no prefix needed
    end function

    export modifier shout for assign
        return upper(value)
    end modifier
end library

program demo(args)
    load text
    print(text.add(2, 3))       ' 5
    print(text.add_thrice(2))   ' 6
    msg{shout}= "hello"
    print(msg)                  ' "HELLO"
end program
```

**Inside a library, its own functions need no prefix** — `add_thrice` calls
`add` directly, and gets *this* library's `add` even if another loaded library
defines one too. Outside it, the prefix is required: writing `add(2, 3)` in the
program above is an error, and the error names the library and spells the call
for you.

That rule replaced one where an unqualified name searched every loaded library,
newest first. It was convenient and it decided which library a call meant by
**load order** — so adding a `load` at the top of a file could silently change
what a call in the middle of it did.

Load from another file with `load NAME from "path"`:

<!--needs-context-->
```basic
load tools from "libs/tools.gbas"
```

Unqualified `load NAME` searches same-file libraries, then `NAME.gbas` (then
`NAME.bas`) in the
current directory and subdirectories, then `GBASIC_PATH` (colon-separated), and
finally any `.bas` containing `library NAME`. (`use` is a deprecated alias for
`load`.)

If the prefix is a mouthful, or if two libraries you need happen to have picked
the same name, add `as` and choose your own:

<!--needs-context-->
```basic
load toolkit from "vendor/a/toolkit.gbas" as tools_a
load toolkit from "vendor/b/toolkit.gbas" as tools_b
```

The alias is what the library is called *in this file* — `tools_a.describe()`.
It replaces the library's own name rather than adding to it, so there is still
exactly one way to say which one you mean. Loading two libraries under one name
is refused, and so is aliasing a built-in module like `sqlite`.

## Databases: SQLite and PostgreSQL

Both modules are optional at build time and load on demand. Parameters are bound
separately (no string interpolation into SQL), results are arrays of records, and
SQL `NULL` maps to `nothing`.

**SQLite:**

```basic
load sqlite

db = sqlite.connect("app.db")
db.exec("create table if not exists users (id integer primary key, name text, active integer)")
db.exec("insert into users (name, active) values (?, ?)", ["Ada", true])
rows = db.query("select id, name from users where active = ?", [true])
for each row in rows
    print(row.name)
end for
db.close()
```

Also: `sqlite.begin/commit/rollback`, `sqlite.last_insert_rowid`. Placeholders are
positional `?`. Errors carry `error.source = "sqlite"`.

**PostgreSQL** uses a connection record and `$1`-style placeholders:

<!--needs-context-->
```basic
load pg

db = pg.connect({ host:"localhost", database:"app", user:"app", password:"secret" })
rows = db.query("select id, name from users where active = $1", [true])
result = db.exec("update users set active = false where id = $1", [10])
db.close()
```

Also: `pg.begin/commit/rollback`. `bigint`/`numeric` come back as strings to
avoid precision loss; JSON results decode to gBASIC values. Errors carry
`error.source = "postgres"` (with SQLSTATE when available).

## Calling web APIs (WebClient)

With libcurl available, `load webclient` for synchronous outgoing HTTP/HTTPS.

<!--needs-network-->
```basic
load webclient

response = webclient.get("https://example.com")
print(response.status)      ' number
print(response.reason)      ' string
print(response.body)        ' string
```

The response record always has numeric `status`, string `reason`, record
`headers`, and string `body`. HTTP 404/500 are *responses*, not errors.
`webclient.post(url, body)` takes a string body — `encode(...)` records for JSON.
For full control use `webclient.request({method, url, headers, body, timeout})`.
When a body is valid JSON, WebClient adds a decoded `json` field:

<!--needs-context-->
```basic
response = webclient.get("https://api.example.com/users/1")
if not is_unknown(response["json"]) then
    print(response.json.name)
else
    print(response.body)
end if
```

Network, DNS, TLS, and timeout failures are runtime errors.

## Serving HTTP requests (WebServer)

WebServer follows the **watcher** model rather than callbacks: start a server,
watch its request queue, and append replies to its response queue.

<!--needs-context-->
```basic
load webserver

server = webserver.listen(8080)        ' port 0 lets the OS choose

watch(server.requests)
    while count(server.requests) > 0
        req = take_first(server.requests)
        append(server.responses, {
            id: req.id,
            body: "Hello World"
        })
    end while
end watch
```

Request records expose `method`, `path`, `query` (a record of decoded strings),
`headers` (lowercase names), `body`, `remote_ip`, `remote_port`, `timestamp`, and
a decoded `json` field when the body is JSON. In a response, only `id` is
required; `status` defaults to 200, `headers` to `{}`, `body` to `""`. Build JSON
replies with `encode(...)` and a content-type header. Stop with
`webserver.close(server)` (or set `server.running = false`). It handles one
HTTP/1.1 request per connection.

`listen` binds `127.0.0.1` unless an options record says otherwise, so a server
you write is private to your machine until you publish it deliberately:

<!--needs-context-->
```basic
server = webserver.listen(8080, { address: "0.0.0.0" })   ' every interface
```

`address` takes a numeric IPv4 or IPv6 address — a hostname is refused rather
than resolved. `server.address` reports what the socket actually bound, the way
`server.port` already reports the port the OS assigned.

For anything with more than a handful of URLs, `load web` turns the routing
into data — `{ method, path, handler }` records checked when the table is
built, `{id}` captures arriving as `req.params`, and one call answering the
request:

<!--needs-context-->
```basic
append(server.responses, web.dispatch(routes, req))
```

See [`web_routing.md`](web_routing.md).

> **Theory — the same reactivity, end to end.** Notice WebServer reuses watchers
> rather than introducing a new callback mechanism. A request queue is just
> watched storage; `take_first`/`append` notify watchers once after the mutation
> completes. One reactive model serves local state and network I/O alike.

## Working with models: the AI stack

Eight libraries cover the work that surrounds a model, and they are separate
libraries for one reason: **only the first of them talks to a provider.**

| library | what it is |
|---|---|
| [`llm`](llm_design.md) | the model call — one transcript, each provider's wire shape |
| [`chunk`](chunk_design.md) | a document cut into chunks, each provable against its source |
| `retrieval` | nearest-neighbour search with the permission filter *inside* the ranking |
| `tools` | one declaration of what a model may call — schema, validation, dispatch |
| `agent` | a conversation as a value, and a pure step over it |
| [`evals`](evals_design.md) | a dataset, a run, a score, and two versions compared |
| [`trace`](trace_design.md) | where the time, the tokens and the money went |
| `mcp` | publishing a toolset over the Model Context Protocol, or consuming one |

> **Theory — the transport seam.** `llm` reaches a provider through a
> *transport*: a function of `(handle, request)` answering a response. Swap it
> with `llm.with_transport` and the model is yours — which is why every example
> below runs with no key, no network and no model, and why the test suites for
> this whole stack do too. It is not a testing trick bolted on afterwards; it
> is the same seam `llm.anthropic` and `llm.openai` arrive through, so a
> program written against a stand-in becomes a program against a live provider
> by changing one line and nothing else.

### A model call

```basic
load llm

' A stand-in for the provider: the seam a real one arrives through.
function speaker(m, req)
    body = { model: m.model, stop_reason: "end_turn",
             usage: { input_tokens: 12, output_tokens: 3 },
             content: [ { type: "text", text: "Paris." } ] }
    return { status: 200, headers: {}, body: json_encode(body) }
end function

m = llm.with_transport(llm.anthropic("claude-opus-5", "stand-in"), speaker)
r = llm.chat(m, "Answer in one word.", [ { role: "user", content: "Capital of France?" } ])
print r.text
print encode(r.usage)
print r.stop_reason
```

```text
Paris.
{"input":12,"output":3,"cache_read":0,"cache_write":0}
end_turn
```

Live, that first line is `m = llm.anthropic("claude-opus-5", env("ANTHROPIC_API_KEY"))`
— or `llm.openai(...)`, which sends a different wire shape and comes back
through the same `r`. The answer is **gBASIC's transcript, not the provider's
JSON**: `r.text` is the text parts joined, `r.tool_calls` the calls the model
asked for, `r.raw` the provider's own body if you need it, and `r.usage` is
counted in `llm`'s own four names (`input`, `output`, `cache_read`,
`cache_write`) rather than whichever two a given provider chose.
`llm.cost(usage, price)` prices it in `money`, from prices given per million
tokens of each kind — summed once and rounded once, which is why a run is
priced from `llm.add_usage` rather than by adding up its calls' costs.

### Chunking a document, with provenance you can check

```basic
load chunk

doc = join([ "# Expenses",
             "",
             "## Travel",
             "",
             "Trips over 500 dollars are approved by the department head.",
             "Mileage is reimbursed at the published rate.",
             "",
             "## Meals",
             "",
             "A meal with a client is reimbursed in full." ], chr(10))

for each c in chunk.text(doc, { file: "policy.md" })
    print chunk.describe(c) + "  [" + c.kind + "] " + join(c.headings, " / ")
end for

c = chunk.text(doc, { file: "policy.md" })[1]
print "the slice is the text: " + string(byte_slice(doc, c.source.byte_offset, c.source.byte_length) = c.text)
print count(chunk.text(doc, { file: "policy.md", size: 60, overlap: 15 })) + " chunks at size 60 with 15 of overlap"
```

```text
policy.md, line 1, bytes 0-127  [paragraph] Expenses / Travel
policy.md, line 8, bytes 129-182  [paragraph] Expenses / Meals
the slice is the text: true
4 chunks at size 60 with 15 of overlap
```

Every chunk carries `{ text, kind, headings, source: { file, page, line,
byte_offset, byte_length } }`, and the **load-bearing property is that last
pair**: `byte_slice(source, byte_offset, byte_length)` *is* the chunk's text,
always, for every option. Nothing is normalised, re-flowed or cleaned. So a
citation built from `chunk.describe` can be **checked against the file it
names** — which is the whole difference between a citation and a claim.

Cutting is by structure first (headings, paragraphs, lists, tables, fenced
code — a table or a code block is never split) and by size second, with
overlap. A size in **tokens** is a ratio you measure on your own corpus with
`chunk.calibrate`, never a constant: the ratio differs by language and by
document.

### An agent: the run is data, the step is pure

```basic
load agent
load tools
load llm

function search_docs(a)
    return "policy.md line 1: trips over 500 dollars are approved by the department head"
end function

function file_ticket(a)
    return "ticket " + a.title + " filed"
end function

function kinds(actions)
    out = []
    for each a in actions
        append(out, a.kind)
    end for
    return join(out, ", ")
end function

ts = tools.define("helpdesk", [
    { name: "search_docs", describe: "search the documents",
      params: [ { name: "q", type: "string", describe: "the question", required: true } ],
      reads: ["docs"], mutates: [], fn: search_docs },
    { name: "file_ticket", describe: "file a ticket",
      params: [ { name: "title", type: "string", describe: "its title", required: true } ],
      reads: [], mutates: ["tickets"], fn: file_ticket } ])

run = agent.begin({ user: "alice" }, "You are a helpdesk assistant.", ts)
s = agent.apply(run, agent.user_event("Who approves my 800 dollar trip? File a ticket for it."))
print "the user asks -> " + kinds(s.actions) + "; stage " + s.run.stage

reply = llm.message("assistant", [ llm.tool_call("c1", "file_ticket", { title: "Trip approval" }) ])
s = agent.apply(s.run, agent.model_event(reply, { input: 200, output: 20 }))
print "the model wants to WRITE -> " + kinds(s.actions) + "; stage " + s.run.stage

kept = encode(s.run)
later = agent.apply(decode(kept), agent.approval_event("c1", true))
print "a person says yes, on a run revived from text -> " + kinds(later.actions)
```

```text
the user asks -> start_model; stage calling_model
the model wants to WRITE -> ask_approval; stage awaiting_approval
a person says yes, on a run revived from text -> dispatch_tool
```

`agent.apply(run, event)` is a **pure function**: it answers the new run and
the *actions* its caller must perform — start the model, dispatch a tool, ask a
person — and performs none of them itself. The agent never calls the model; you
do, which is why the example above needs no provider to show the whole
sequence.

Two consequences worth the trouble. A tool that only `reads` is dispatched at
once, while one that `mutates` produces `ask_approval` **and nothing else**
until the approval arrives — the gate is declared in `tools.define`, not
remembered at each call site. And between events the run is a plain value that
`encode`s, so the approval may arrive on a later HTTP request, in another
process, after a restart: `decode` the run and apply the event to it.

### Tracing: where the time and the tokens went

```basic
load trace

root = trace.begin("answer", { attributes: { operation: "ask" } })
spans = []

s = trace.open(root, "retrieve", { kind: "internal", attributes: { collection: "policies" } })
append(spans, trace.close(s, { metrics: { chunks: 8 } }))

s = trace.open(root, "llm.chat", { kind: "client", attributes: { model: "claude-opus-5" } })
append(spans, trace.close(s, { metrics: { input_tokens: 120, output_tokens: 30 } }))

append(spans, trace.close(root, { status: "ok" }))

rep = trace.report(spans)
for each r in rep.spans
    print r.name + ": " + count(r.children) + " children, totals " + encode(r.metrics_total)
end for
```

```text
retrieve: 0 children, totals {"chunks":8}
llm.chat: 0 children, totals {"input_tokens":120,"output_tokens":30}
answer: 2 children, totals {"chunks":8,"input_tokens":120,"output_tokens":30}
```

**There is no trace object, and that is a measurement rather than a taste.** A
trace record threaded through `open` and `close` with its spans in an array is
quadratic here: during the call the caller's variable and the parameter both
hold the array, so the first write copies all of it (10,000 spans took 1.2 s,
30,000 took 15 s). A span is a self-contained **value** carrying its trace id,
the parent is the span the caller holds, and the caller keeps the list — which
measured flat to 100,000. The same rule applies to any library you write:
never thread a growing collection through a function that modifies and returns
it.

Two details the library enforces rather than suggests. `self` time is a span's
duration less the **union** of its children's intervals, each clipped to the
parent's — a sum would go negative with concurrent children. And `attributes`
are an admitted set of keys with short scalar values, so a prompt cannot reach
a trace by accident; a value you mean to keep goes in `payload`, explicitly,
and the report marks the span.

`llm` takes a parent span and does the rest:

```basic
load llm
load trace

function speaker(m, req)
    body = { model: m.model, stop_reason: "end_turn",
             usage: { input_tokens: 12, output_tokens: 3 },
             content: [ { type: "text", text: "Paris." } ] }
    return { status: 200, headers: {}, body: json_encode(body) }
end function

root = trace.begin("answer")
m = llm.with_trace(llm.with_transport(llm.anthropic("claude-opus-5", "stand-in"), speaker), root)
r = llm.chat(m, "Answer in one word.", [ { role: "user", content: "Capital of France?" } ])
print r.text + "  span " + r.span.name + " " + encode(r.span.metrics)
print "attributes: " + encode(r.span.attributes)
```

```text
Paris.  span llm.chat {"input_tokens":12,"output_tokens":3,"cache_read":0,"cache_write":0}
attributes: {"model":"claude-opus-5","provider":"anthropic"}
```

A handle with no trace takes the path it always took, so nothing is paid when
nothing is traced. On a failure the span rides on the raised record as
`error.details.span`, already abandoned — a raise is the one path that cannot
answer `r.span`.

> **Trap — every verb answers a new span.** `trace.close(s)` does not change
> `s`; write `s = trace.close(s)`. Keeping the old value leaves a span open
> with no error at all, and a bare `trace.close(s)` statement earns only
> warning 2101 (a result discarded).

### Evaluating the answers

```basic
load evals

function v1(c)
    return lower(c.input)
end function

function v2(c)
    if c.id = "c" then
        error "the pipeline fell over on " + string(c.input)
    end if
    return trim(lower(c.input))
end function

cases = evals.cases([ { id: "a", input: "Paris", expected: "paris" },
                      { id: "b", input: " Rome ", expected: "rome" },
                      { id: "c", input: "Oslo", expected: "oslo" } ])

a = evals.score(evals.run(cases, v1, { name: "v1" }), "exact")
b = evals.score(evals.run(cases, v2, { name: "v2" }), "exact")
print "v1 mean " + string(a.summary.mean) + ", v2 mean " + string(b.summary.mean)
for each c in b.cases
    print "  " + c.id + ": score " + string(c.score) + " " + encode(c.reason)
end for

d = evals.compare(a, b)
print "improved " + d.improved + ", regressed " + d.regressed + ", p " + string(d.sign_test.p_value)
```

```text
v1 mean 0.6666666666666666, v2 mean 0.6666666666666666
  a: score 1 "the output is the expected value"
  b: score 1 "the output is the expected value"
  c: score 0 "the pipeline raised: the pipeline fell over on Oslo"
improved 1, regressed 1, p 1
```

Read those two means and you would ship `v2`: it scores exactly what `v1`
scored. `compare` says what the mean cannot, because it pairs **by id** —
one case was fixed and a different one broken, and a summary statistic is
blind to that by construction.

The other things this example shows are deliberate. A pipeline that **raises**
does not lose its case: the message is kept as that case's `error` and the case
scores 0, so one bad case never costs you the other four. A scorer is
`"exact"` (gBASIC's deep equality), a function of the case answering 0 to 1, or
a **judge** — a model scoring on a declared rubric, which `evals.agreement`
then holds to human labels by Cohen's kappa, naming every disagreement. A
judge that answers off its own scale leaves the case **unscored** rather than
wrong, because there the judge failed and not the pipeline.

### Where to go next

Four cookbooks, whose every recipe the test suite runs and whose every printed
line is a committed golden — and none of which calls a model:

- [`ai_cookbook.md`](ai_cookbook.md) — the stack fitting together: chunk,
  embed, store in a G-SQL vector column, search with the permission filter in
  the ranking, an agent with tools, the toolset over MCP, the run traced, the
  answers evaluated.
- [`chunk_cookbook.md`](chunk_cookbook.md), [`evals_cookbook.md`](evals_cookbook.md),
  [`trace_cookbook.md`](trace_cookbook.md) — one library at a time.

And the design pages for why each has the shape it has:
[`llm_design.md`](llm_design.md), [`chunk_design.md`](chunk_design.md),
[`evals_design.md`](evals_design.md), [`trace_design.md`](trace_design.md),
[`agent_design.md`](agent_design.md).

## Windows (Qt)

A window is **declared**, not assembled. The declaration says what is on screen
and what to call when something happens; nothing in it is a coordinate.

```basic
window greeter( title: "Greeter", width: 360, height: 160 )
    column( margin: 10, spacing: 8 )
        field who( label: "Your name" )
        row
            stretch()
            button hello( text: "Say hello" )
        end row
        text said( label: "" )
    end column

    on hello.pressed
        greeter.write("said", "Hello, " + greeter.read("who") + "!")
    end on
end window
```

That block **binds a name to a record** and does nothing else — it costs no
display and no Qt, which is why the whole declaration can be checked on a
text-only machine. `ui.check(greeter)` applies its rules and answers `true` or
refuses with the first problem; `ui.open` runs the same check before it builds
anything.

To put it on screen, open it and hand Qt the thread:

<!--needs-context-->
```basic
program main(args)
    if not ui.can_display() then
        print "No display, so there is no window to open."
        return
    end if
    ui.open(greeter)
    ui.run()
end program
```

**`ui.can_display()` answers rather than raising**, including on a build with no
Qt at all — so a program degrades instead of dying, and that guard is the
idiom rather than a nicety. With no display, Qt itself would abort
uncatchably.

`ui.run()` hands the thread to Qt and returns when `ui.stop()` is called.
gBASIC's own work is still serviced while it holds it: a `timer`, a webserver
and an actor mailbox all keep running.

### Reading and writing, and the parts you address

Every named part is reachable by name: `win.read("who")` gives what it
shows, `win.write("who", value)` puts a value in it (rendered exactly as
`print` would), and `win.read("who", "read_only")` reads a **property word**
of that part in its own kind, so `read_only` answers a boolean. The words are
the same on every backend (see the reference's *Words*), and one the part does
not carry is refused **by name**, rather than answered with something that
looks like a value.

### A form is bound to a record

Most business screens are a record on screen. Say so, and nothing populates a
widget by hand:

```basic
window customer( title: "Customer", width: 420, height: 220 )
    form to edit cust
        field name( label: "Name" )
        field limit( label: "Credit limit", type: {USD} )
        check hold( label: "On hold" )
    end form
    on hold.changed
        customer.set("limit", "enabled", not customer.read("hold"))
    end on
end window
```

`form to edit cust` takes `cust` from the frame that opens the window and fills
every part from the matching field. `customer.subject("cust")` reads the
widgets **at the moment you ask** and folds them back into that record, keeping
each field's kind — `limit` comes back as money because the field declared it.
`form to show cust` is the same thing one way: the parts are read-only and the
record never follows.

### Where a handler keeps state

gBASIC has no closures, and a handler fires beneath `ui.run()`. It **can read**
a variable in `main`, and it **cannot rebind** one — assigning to a plain
variable there silently makes a handler-local instead, and warning 2104 says so
and names the remedy. So a stateful window keeps its state in **one record**
and handlers mutate its fields:

```basic
window counter( title: "Counter", width: 240, height: 120 )
    column( margin: 10 )
        text shown( label: "0" )
        button bump( text: "Add one" )
    end column
    on bump.pressed
        g.count = g.count + 1
        counter.write("shown", g.count)
    end on
end window
```

<!--needs-context-->
```basic
program main(args)
    g = { count: 0 }
    if not ui.can_display() then
        print "No display."
        return
    end if
    ui.open(counter)
    ui.run()
    print "clicked " + string(g.count) + " times"
end program
```

`g.count = ...` reaches `main`'s record because a field write resolves through
the frame chain. A bare `count = count + 1` would not, and would warn.

### Trying it without a screen

Every example in `examples/ui/` takes a `check` argument: it opens the window,
prints what the program can observe about it, and exits — which is how to
verify a Qt install without looking at anything, and how the suites gate the
whole surface. The same trick works for your own programs, and it is worth
writing as you go rather than afterwards.

```sh
QT_QPA_PLATFORM=offscreen ./gbasic mywindow.gbas check
```

That platform is not a test-only arrangement: it is how a gBASIC GUI program
renders on a headless server.

### Where to go next

`examples/ui/` has eleven programs, the first seven taking one aspect each —
layout, tabs, properties, theming, a timer on the loop, menus, and a code
editor — and the last four combining them into a bound form, a table feeding a
form, a menu-driven screen and a window built from data. `docs/reference.md`'s
Qt section is the surface; `docs/qt_gui_design.md` is why it has the shape it
has. A `table`, a `tabs`, a `cells` grid, a `choice` dropdown, menus, theming
and a `source` code editor are all part of the same vocabulary.

## Security helpers: passwords and tokens

Two builtins cover the common application-security primitives:

```basic
hash = password_hash("correct horse battery staple")   ' store this
if password_verify("candidate", hash) then
    print("ok")
end if

session_id = secure_token(43)   ' cryptographically random, URL-safe
csrf_token = secure_token(43)
```

`password_hash` uses the platform's preferred libxcrypt method and embeds the
algorithm, parameters, and salt in the returned string, so it stores directly in
a user table. `secure_token(length)` returns a random URL-safe string suitable
for session ids, CSRF tokens, and invite codes.

## Larger example and where to go next

See `examples/adventure/adventure.bas` for an Infocom-style text adventure that
ties together `input`, `print`, modifiers (`trimmed`, `lowered`, `split`),
arrays, functions, `if`/`else`, `while`, and `consider`. Its companion
`examples/adventure/NOTES.md` records design-friction notes from writing it.

Further reading:

- [`reference.md`](reference.md) — the complete language reference (every
  statement, expression, builtin, and module).
- The **cookbooks** — twenty-two of them, listed in
  [`docs/README.md`](README.md), and every recipe on every one is executed by
  a test suite against a committed golden, so a page cannot quietly stop being
  true. [`xlsx_cookbook.md`](xlsx_cookbook.md) (read, edit, recalculate and
  query real spreadsheets), [`datetime_cookbook.md`](datetime_cookbook.md)
  (calendars, recurrence, SLA clocks, timezones) and
  [`ai_cookbook.md`](ai_cookbook.md) (the AI stack end to end) are good places
  to start.
- `examples/` — runnable programs for each feature, including
  `first_class_function_test.bas`, `method_test.bas`, `constructor_test.bas`,
  the `spawn_*` actor tests, and the SQLite/PostgreSQL/WebClient/WebServer demos.
- The design docs for the deepest topics:
  [pbi_design.md](pbi_design.md),
  [multiprocessing_design.md](multiprocessing_design.md),
  [first_class_functions_design.md](first_class_functions_design.md),
  [unicode_design.md](unicode_design.md).
