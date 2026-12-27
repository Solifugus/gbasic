# tedderland.com dogfood notes

Friction, gaps, and language/library improvement ideas discovered while building
**tedderland.com** (a separate project at `~/development/tedderland`) in gBASIC.

This file is **append-only**; add dated entries. The tedderland build sessions
record here; the gBASIC sessions triage. Each entry: what we were doing, what was
awkward, and a concrete suggestion. See the sibling
`docs/gbasic_dogfood_notes.md` for friction found building `examples/gbasic_site`.

---

## 2026-06-27 — Initial static-site generator (`build.bas`)

Built a self-contained static-site generator: parses `key: value` front-matter +
HTML-body content files, fills `{{TOKEN}}` HTML templates, walks a content
directory, and writes per-subdomain `dist/<sub>/index.html`. Everything below was
hit while getting that ~230-line program to run.

### High-impact

1. **`list_files` returns `file` VALUES, not strings — and only files, not
   subdirectories.** This was the single biggest stumble. A path that comes back
   from `list_files` is a `file` value (confirmed via `type(x)` → `"file"`), so
   feeding it straight back into the `(file)=` modifier fails with *"file modifier
   expects a path string"*. Helpers that read a path therefore have to branch on
   `type(path) = "file"`. Two asks:
   - Make `(file)=` (and `read`/`write`/`copy`) accept **either** a string path
     **or** an existing `file` value, uniformly. The round-trip
     `list_files` → `read` should "just work".
   - Provide a way to list **subdirectories** (or a `list_dirs`, or have
     `list_files` optionally include them). Needed for directory-existence checks
     (see #2).

2. **No file/dir existence test, and `make_dir` errors if the dir already
   exists.** With no `path_exists()`/`is_dir()` builtin and `list_files` not
   returning subdirectories, there's no clean way to check before creating. Had
   to make `make_dir` idempotent by wrapping it:
   ```
   function ensure_dir(path)
       on error resume next
       make_dir(path)
       on error stop
   end function
   ```
   Asks: a `path_exists(p)` builtin, **or** a `make_dir` that no-ops on an
   existing directory (or a `make_dir(p, true)` "parents/idempotent" flag, like
   `mkdir -p`). `make_dir` also appears to be single-level (no parent creation),
   which compounds this.

3. **`find(s, sub)` returns `nothing` when the substring is absent** (not `-1`,
   not `false`). So every substring test is `is_number(find(...))` /
   `is_nothing(find(...))`. Easy to get subtly wrong (a naive `find(...) >= 0`
   would compare `nothing >= 0`). Consider either returning `-1`, or — better —
   add a dedicated boolean (see #4).

4. **`contains` is array-only; there is no string-substring predicate.**
   `contains(str, sub)` errors with *"contains expects an array"*. Building HTML
   means lots of "does this string contain X" checks, all of which currently go
   through the `find` + `is_number` dance. Ask: let `contains` accept a string
   haystack (substring test), or add `includes(str, sub)` returning a boolean.

### Medium

5. **No string interpolation — `+` concatenation only.** Generating HTML is a
   wall of `"<a class=\"card\" href=\"https://" + sub + "." + domain + "/\">..."`.
   With escaped quotes inside HTML attributes this gets hard to read and
   error-prone. This is already on the dogfood list from `gbasic_site`; building a
   whole templating layer here reinforces it strongly. An f-string / `"${x}"`
   interpolation (or a `format()` builtin) would massively cut the noise.

6. **`copy` has asymmetric argument types.** The **source** must be a `file`
   value/reference (a string source errors: *"copy expects a file reference and
   file reference or string target"*), but the **target** may be a string. Since
   `list_files` yields file values this happens to work for copying listed files,
   but it's surprising. Ask: accept a string source too (symmetry with the
   target), or document the asymmetry prominently.

7. **`library` / `export` semantics aren't obvious enough to adopt confidently.**
   Wanted to split helpers into `lib/template.bas` + `lib/content.bas` and
   `load ... from "..."`. The stdlib uses `library NAME` + `export modifier ...`,
   but it's unclear how plain `function`s are exported/namespaced (flat? prefixed?
   underscore = private?). Kept everything inlined in one `build.bas` rather than
   risk it. Ask: a short "writing a library" doc with a plain-function export
   example, and clarity on the call convention (flat vs `lib.fn`).

### Minor / papercuts

8. **Missing `end program` gives a far-away parse error.** Omitting `end program`
   reports *"syntax error, unexpected end of file"* at the last line, not at the
   `program` that was left open. A "started here, never closed" hint would save a
   beat. (Same likely applies to unclosed `function`/`for`/`while`.)

9. **Confirmed-good, for the record (so we don't re-test):** `replace` replaces
   **all** occurrences; `mid/left/right/split` are 0-indexed and `mid` clamps an
   over-long length; `find` is a 0-based index on hit; record dynamic-key add via
   `rec[k] = v` on a `{}` literal works; `not (a = b)` for inequality;
   `on error resume next` / `on error stop` work as classic BASIC; `number("7")`
   converts; `file_name`/`extension`/`directory_name` accept `file` values and
   `extension` strips the dot.

## 2026-06-27 — no recursive directory removal / no file-type test
While building the project-sync tool for tedderland I wanted `build.bas` to wipe
`dist/` before regenerating, so a removed project's stale page disappears on
rebuild. This isn't expressible in pure gBASIC today:
- `remove_dir(path)` maps to C `rmdir()`, which only removes an *empty*
  directory — there's no recursive delete to clear an output tree.
- There's no `is_dir`/`is_file`/`file_exists` builtin (CLAUDE.md already notes
  the missing file-exists), so I can't even walk `list_files()` and recurse to
  delete a tree manually — I can't tell a file from a subdirectory.
- No shell-exec builtin to fall back on `rm -rf` either.
Result: I had to do the `dist/` clean in a shell wrapper (`sync.sh`) instead of
in `build.bas`, so a standalone `gbasic build.bas` run still leaves orphaned
output for deleted projects.
Suggestion: add a recursive `remove_tree(path)` (or make `remove_dir` recursive
with an opt-in flag), and/or an `is_dir(path)`/`file_exists(path)` predicate so
output-tree cleanup is writable in gBASIC.

## 2026-08-16 — writing gBASIC *samples* is where the surprises land
While rewriting the gBASIC project page I wrote five short samples and ran every
one before publishing it. Four of the five failed on the first attempt, and none
of the failures was a language defect — all four were me writing the obvious
thing rather than the real thing. That is worth recording precisely because the
page is aimed at newcomers, who will guess the same way:

- **`watch(a, b)` requires the watched variables to already exist.** Writing the
  watcher first (the natural order, since it reads like a declaration) gives
  `undefined variable: subtotal` and then prints `nothing` twice — so it fails
  *late and quietly* rather than at the watch statement.
- **Money is a modifier, not a literal.** `price = $19.99` is a lexer error;
  it is `price(USD)= 19.95`. Nothing in the error text points at the modifier
  form.
- **The string modifiers are `uppered`/`lowered`/`trimmed`, not
  `upper`/`lower`/`trim`.** The builtins are `upper`/`lower`; the modifiers take
  the past participle. `name (upper)= "x"` gives `assign modifier not found:
  upper`, which is a good message but the near-miss is easy to hit.
- **There is no `today()`.** `now()` exists, so `today()` is the natural guess
  for a date-only value; it fails as `invalid function call: today`.
- **`spawn f` needs the call form** — `spawn worker` is a parse error
  (`expecting LPAREN`); it must be `spawn worker(args...)` even when the child
  takes only the parent handle.

None of these needs a language change and most are documented somewhere. The
observation is about *shape*: every one is a case where the obvious guess is
close enough to look right and fails on a detail. That is exactly the population
`docs/ai/UNLEARN.md` exists for, and four of these five are not in it.
Suggestion: a short "first twenty minutes" section in the tutorial covering the
modifier-vs-builtin naming split (`upper` vs `uppered`), the money/date modifier
forms, and the ordering requirement for `watch`.

## 2026-08-25 — replacing devserver.py with a gBASIC server (PLAT-WEB dogfood)

Rewrote tedderland's local preview server in gBASIC (`devserver.bas`), retiring
the 41-line Python one. The site exists to dogfood gBASIC and previewing it was
the one step that still needed something else. Two friction points, one of them
a real trap.

### `load` at top level is SILENTLY SKIPPED when a `program` block exists

Written the obvious way:

```basic
load web
load webserver

program main(args)
    sv = webserver.listen(port, { address: "127.0.0.1" })   ' line 48
```

the `load`s never run, because a `program` block runs *instead of* the
top-level statements. Nothing complains at the `load` lines. The failure
surfaces 40 lines later as

    runtime error at devserver.bas:48:5: library not loaded: webserver

which points at the first *use*, not at the mistake, and reads like the library
is missing from `GBASIC_PATH` — the wrong thing to go and check. I lost a cycle
confirming the path was right before suspecting the block.

Both workarounds work: `load` inside the program block (verified: the library
is then visible from ordinary functions declared at top level too), or no
`program` block at all — which is what `examples/gbasic_site/site.bas` does, so
the shipped example never exercises the combination.

Suggestion: this is a **warning**, and PLAT-WARN now exists to carry it. A
top-level statement that cannot run because a `program` block is present is
almost never intentional, and `load` is the case where the consequence is
furthest from the cause. Failing that, the runtime error text could say "no
`load` for 'webserver' has run — note that top-level statements do not run when
a `program` block is present", which turns a wrong-path hunt into a fix.

### The `server` block cannot express a COMPUTED host set

The declarative block was the obvious tool and is the wrong one here. Its sites
take **literal** hosts (`web name( host: "..." )`), checked at load time — which
is exactly what makes the route table statically decidable, and exactly what
this site cannot provide: there is one subdomain per file in
`content/projects/`, and `sync.sh` adds more from the GitHub API. There is no
literal list to write, and generating one into source before each run would be
worse than the loop it replaces.

So the preview dispatches on `req.headers["host"]` at request time and hands the
path to `web.static`, i.e. the library underneath the block. That is a *fine*
outcome and the layering deserves credit — dropping down cost about fifteen
lines and lost nothing, because `web.static` is the same canonicalize-then-check
serving the block's own `root` uses.

Recorded not as a defect but as a boundary worth knowing: **the block serves a
known set of sites; a site whose host set is data does not fit it.** Multi-tenant
and subdomain-per-record applications are the general shape of this. If the
block ever wants them, the primitive is a site whose host is a *pattern* or a
handler that maps host to root — but the current split (block for the static
case, library for the computed one) is a defensible place to stop, and it should
be stated in the reference so the next person does not discover it by writing
the block first.

### Small, no action needed

- `webserver.on_request`'s handler must return a record carrying `id: req.id`,
  and omitting it gives `webserver response requires an id field` — clear, but
  worth noting the block path fills `id` in for you while the native path does
  not, so code moved from one to the other needs the line added.
- `web.static` answers **403** on a traversal that resolves to a real file
  outside the root, where the old Python server happened to answer 404 (its
  `normpath` collapsed the `..` before the join). gBASIC's is the better answer
  and it is documented; noting it only because a byte-comparison of the two
  servers shows a difference that is not a bug.

---

## 2026-09-20 — the download page

Written while giving the gBASIC project page a real download: a top-of-page
button, per-file platform/size, and a surfaced checksum. Four things cost a
parse error or a wrong answer; none is a bug, and three are documented
behaviour I had to be reminded of by the error rather than by the docs.

### A type modifier does not apply to an expression

`read({file}path)` and `file_size({file}path)` are both parse errors
(`unexpected RBRACE, expecting OP_EQ or COLON`). The modifier belongs on the
**left of an assignment** — `src{file} = path` — so reaching a typed value
inside a call needs a temporary, and a one-line expression becomes two lines
plus a name nobody wanted.

`build.bas` already had a `read_text(path)` helper doing exactly this dance,
with a comment explaining it, and I still wrote the inline form twice. That is
the signal: the wrapper is the idiom, and needing one for so ordinary a thing
is friction even though the rule is consistent.

**Not a request to change the modifier.** The lexer claims the brace position
and `{date}=` reads well. But `file_size(path)` on a path *string* raising
rather than coercing is the sharp edge — `list_files` happens to return file
values, so the inline form was unnecessary in the first place and nothing said
so until it failed.

### A trailing operator does not continue a line

```gbasic
items = items + "<li>" + x +
        "<span>" + y + "</span>"        ' parse error: unexpected NEWLINE
```

PLAT-CONT continues a line inside an unclosed `(`, `[` or `{`, which is a good
rule and needs no trailing marker — but a long string concatenation is exactly
where a continuation is wanted, and `+` at end of line is what every author
reaches for first. The fix is to wrap the whole expression in parentheses, which
works and reads fine once known.

Worth a line in the reference beside the continuation rule: *a trailing operator
does not continue a line; parenthesise the expression instead.* The error says
`unexpected NEWLINE`, which is true and does not suggest the remedy.

### `exists()` takes a typed value too

`exists({dir}path)` — same modifier problem. `file_type(path) = "folder"` is the
answer and `build.bas` already had a helper for it (`dir_has`) whose comment
records the same discovery. Two helpers in one file, each written because a
typed value could not be reached inline, is a pattern rather than an accident.

### What went right, and is worth recording

`list_files` returning **file values** rather than strings is what made the
copy/read/size loop work at all once I stopped fighting it — the values carry
their type and the builtins take them directly. The friction was entirely my
assumption that a path is a string.

And `round(n / 1024)` for a human-readable size needed no second argument,
because `round(x)` now takes one — DOGFOOD 16, fixed the day before this was
written. It would have been a two-argument call with a `0` nobody reads.

---

## 2026-12-18 — the pre-1.0 `list_files` → `files(d)` rename broke the site build

**Doing:** checking tedderland.com before the 1.0 release. `build.gbas` refused
at its first `list_files` call against gBASIC HEAD (`0.12.0+b2b8c7bd`), so
`deploy.sh` could not have published the 1.0 page at all.

**What was awkward:** `docs/compatibility_1_0.md` item 13 justifies the rename by
counting callers, and lists Studio and scifi-writer, not tedderland. This site
had six `list_files` calls. The refusal message and `gbasic --check` were both
excellent: one pass named all six sites with the exact replacement, and the fix
(`for each entry in files(d)` / `path = entry.path`) took a minute.

**Suggestion:** add tedderland (`../tedderland/build.gbas`, `devserver.gbas`) to
whatever corpus the 1.0 rename audit counts callers in. Better still, make running
`gbasic --check` over the known downstream repos a step in RELEASING.md before a
tag, so this site isn't the first to find out after the release ships.

---

## 2026-12-26 — site v2: three small gaps met while building it on 1.0.0

**1. No builtin names the running interpreter's version.**
*Doing:* the gBASIC page now shows example output *recorded* at build time, and
says which interpreter produced it, because a recorded run and an illustration
must not look alike. *Awkward:* nothing answers "what version am I?".
`has_builtin` is false for `version`, `gbasic_version`, `interpreter_version`
and `runtime_version`, and `process.self()` has `interpreter` (a path) but no
version. The build has to spawn `process.run({ command: process.self().interpreter,
args: ["--version"] })` and trim the output. *Suggestion:* add `version` (or
`process.self().version`) giving the same string `--version` prints, plus
perhaps a structured `{major, minor, patch, revision}`.

**2. No public HTML escape.**
*Doing:* every generated page escapes front-matter text. *Awkward:* `web._html`
exists (web.bas:928) but is private, and `has_builtin("html_escape")` is false.
Every app writes its own: this site, `examples/gbasic_site/site_postgres.bas`,
and presumably Studio. Five lines each, but five lines that get `'` or `"` wrong
in one of them is an XSS. *Suggestion:* export `web.html_escape(text)` (or
`html.escape`), escaping `& < > " '`, and say in the reference which contexts it
is safe for (text and quoted attributes, not URLs or script).

**3. A body-level "replace this occurrence only" is longhand.**
*Doing:* giving each `<h2>` in a page body a unique id. `match_all` gives
`{text, start, length}` per match, which is the right shape. *Awkward:*
`replace` replaces all occurrences, so rewriting one match means
`left(s, at) + new + mid(s, at + len(m.text), len(s))`. That's fine once, but
offsets go stale after the first edit, so the loop re-`find`s each match's text
instead of using `m.start`. *Suggestion:* `replace(text, pattern, fn)`, where a
function receives each match record and returns its replacement. That removes
the offset bookkeeping entirely, and it's how most regex libraries spell it.

**Noticed, not friction:** `delete_tree` now exists (since 0.11.0), so the
2026-06-27 note that forced the `dist/` clean into `sync.sh` and `dev.sh` can be
closed. Moving the clean into `build.gbas` is on the site's own list.
