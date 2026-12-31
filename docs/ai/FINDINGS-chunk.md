# `chunk`: the registry rows the integrating session applies

Status: **hand-off, 2026-12-30.** The `chunk` library (stdlib/chunk.bas,
tests/run_chunk.sh, tests/chunk/) was built on branch `ai/chunk` under a brief
that forbade touching the shared registry files another session edits. The
rows those files need are written here, in the form each file takes, so the
integrating session can apply them and then **delete this file** (or index it
in docs/README.md, which `run_docs_gate` requires of every docs/ai/*.md).

Until they are applied, two whole-tree suites report the library by design:
`run_docs_gate` (the stdlib roster in docs/project_state.md and README.md, the
library and suite counts README.md, LICENSING.md and the site state, the
LICENSING list, and this file not being indexed -- 13 FAIL lines, each a row
below; measured 2026-12-30, every other suite `--changed` selected passed) and
`run_stdlib_docs` (every public function named in some doc: the entries below
name all eight, so once this file exists that tier is green; it is the roster
rows that are missing). Measured on the branch with `./tests/run_all.sh
--changed` in both lanes; the report of the run is in the commit message.

## What the library is, in one paragraph (for any page that wants it)

`chunk` cuts a document into pieces for retrieval, each carrying where it came
from: text by structure (headings, paragraphs, lists, pipe tables,
column-aligned tables and fenced code, a table or a code block never split) and
by size with an overlap, every chunk `{ text, kind, headings, source: { file,
page, line, byte_offset, byte_length } }`, with the invariant that
`byte_slice(source, byte_offset, byte_length)` IS the chunk's text, so a
citation can be checked against the file it names -- the way `finio` carries a
value's source. Sizes are codepoints; a size in tokens is converted by a ratio
the program measured (`chunk.calibrate`), never a constant (Matthew,
2026-11-28). The heading trail carries across the pages of one document
(`chunk.pages`), and a chunk never crosses a page. Pure gBASIC over the core;
no `load` of its own, so it works on every build. Closes
docs/ai_engineering_gaps.md §2.7.

## README.md

In the opening paragraph (line 11) and the standard-library section (line
267), **seventy-six** becomes **seventy-seven**. The suite count stated at
lines 17 and 678 (`293 test suites`) becomes **294** (tests/run_chunk.sh is
discovered by glob; `run_docs_gate`'s suite-count tier holds the README to
`ls tests/run_*.sh`).

A bullet in the standard-library section (beside `retrieval`'s AI bullets, or
wherever the AI stack is listed):

```markdown
- **chunking with provenance** (`chunk`) — a document cut into pieces for
  retrieval by structure (headings, paragraphs, lists, tables and code kept
  whole) and by size with overlap, every chunk carrying its file, page, line
  and byte range, and its text exactly the bytes at that range, so a citation
  can be checked against its source. A size in tokens is a ratio the program
  measured, never a built-in constant. Pure gBASIC; `tests/run_chunk.sh`.
```

## examples/gbasic_site/site.bas

The site states the suite count too, and `run_docs_gate` holds it to `tests/`
as it holds the README: `293` becomes **294** where the site says how many
suites gate a push.

## LICENSING.md

Line 20: `all 76 standard libraries` becomes `all 77`. Line 36: `All 76
standard libraries` becomes `All 77`, and `` `chunk` `` joins the list in
alphabetical order (after `` `chart` ``, before `` `consolidate` ``). The
library carries the standard header (`SPDX-License-Identifier: Apache-2.0`,
Copyright 2026 Matthew C. Tedder).

## docs/project_state.md

The stdlib roster (the bullet list `run_docs_gate` reads, around line 550,
where `retrieval`, `agent`, `tools`, `mcp` and `llm` are named). One bullet:

```markdown
- **chunking with provenance** — `chunk`, a document cut into pieces for
  retrieval: by structure (headings, paragraphs, lists, pipe and
  column-aligned tables, fenced code; tables and code never split) and by size
  with overlap, every chunk carrying `{ file, page, line, byte_offset,
  byte_length }` with its text exactly the bytes at that range. Closes
  docs/ai_engineering_gaps.md §2.7 (2026-12-30).
```

## docs/reference.md

A catalog entry in **Standard Library** (the bullet list that holds `persist`,
`intake`, `chart`, around line 13569). No row in the `<!--LIBNEEDS:loads-->`
table: the library has no `load` of its own and needs nothing from the build,
and `run_library_tiers` derives that from the source. The entry:

```markdown
- `chunk` — a document cut into pieces for retrieval, each carrying where it
  came from (`docs/ai_engineering_gaps.md` §2.7; `tests/run_chunk.sh`).
  `chunk.text(text [, options])` cuts text by structure and size: with no
  `size`, one chunk per paragraph, list, table or code block, each with the
  headings written right above it; with `size` (codepoints) consecutive units
  pack up to it, a heading always starts a chunk, a paragraph or list too long
  is cut with `overlap`, and a table or code block is kept whole however long.
  Every chunk is `{ text, kind, headings, source: { file, page, line,
  byte_offset, byte_length } }`, and **`byte_slice(source, byte_offset,
  byte_length)` is the chunk's text**, always: nothing is normalised or
  re-flowed, so a citation can be checked against the file it names. `kind`
  is `paragraph`, `list`, `table`, `code`, `heading` (a heading alone at the
  end) or `mixed` (several kinds packed); `headings` the trail of titles in
  force. `chunk.units(text)` is the parse itself, one record per structural
  unit (`kind, text, title, level, line, byte_offset, byte_length,
  headings`); `chunk.by_size(text, options)` cuts by size alone (a paragraph
  gap, a line, a sentence end, then a word, each taken only past the window's
  half), the next chunk starting up to `overlap` codepoints back on a word;
  `chunk.pages(pages [, options])` takes a document as pages (`{ n, text }`
  or texts numbered from 1), each chunk's range within its own page and the
  heading trail carried from page to page -- feed it `pdf.text(path, n)` for
  a PDF; `chunk.calibrate(samples)` answers characters a token from `{ text,
  tokens }` samples of a provider's own usage, the ratio `tokens: n,
  chars_per_token: r` needs (there is no default ratio: a size in tokens is
  the program's measurement, Matthew 2026-11-28; with `tokens`, `overlap` is
  in tokens too); `chunk.context(c)` is what to embed -- the heading trail,
  a blank line, the text -- built from the chunk and never written into it;
  `chunk.describe(c)` one line for a citation (`FILE, page N, line L, bytes
  A-B`). Options are refused by name; `overlap` must be smaller than `size`.
  A content hash is not here: `retrieval.store` keys on one, so compute
  `sha256(c.text)` where the store is. Markdown's rules are the ones read: ATX
  and underlined headings, `-`/`*`/`+`/`1.` lists with their continuation
  lines, pipe tables (a delimiter row holding `|`), fenced code (an unclosed
  fence runs to the last line with text), a thematic break as a separator;
  and a column-aligned table is two or more lines with the same count (two or
  more) of wide gaps between their words, which prose with two spaces after
  each full stop does not keep from line to line.
```

## docs/ai_engineering_gaps.md

§2.7's paragraph gains a status line, matching §2.1's form:

```markdown
*Built 2026-12-30: `stdlib/chunk.bas`, run_chunk. Structure (headings,
paragraphs, lists, tables and code kept whole), size with overlap, each
chunk's `{ file, page, line, byte_offset, byte_length }` with its text the
bytes at that range; a size in tokens by the program's measured ratio
(`chunk.calibrate`), as question 4 ruled. The content hash stays in
retrieval.store.*
```

And in §4's order, item 7: `Chunking (2.7)` is built.

## docs/ai/COOKBOOK.md

Under **Modules** (or beside the AI-stack idioms, `llm`/`retrieval`):

```markdown
- **Cutting a document into chunks with provenance** — `load chunk`;
  `chunk.text(text, { size: 1200, overlap: 100, file: path })` cuts by
  structure (a heading starts a chunk, a table or code block is never split)
  and size; every chunk's `source` has `file`, `page`, `line`, `byte_offset`,
  `byte_length`, and `byte_slice(text, byte_offset, byte_length)` IS
  `c.text` -- embed `chunk.context(c)` (the heading trail on top), cite
  `chunk.describe(c)`. A PDF goes in as pages: `chunk.pages(pages, options)`
  with `{ n, text: pdf.text(path, n) }` per page. A size in tokens needs the
  ratio YOU measured: `chunk.calibrate([{ text, tokens }, ...])` from a
  provider's reported usage, then `{ tokens: 500, chars_per_token: r }`.
  → `tests/chunk/pdf_pages.bas`, `tests/chunk/misc.bas`
```

## docs/README.md (the documentation index)

Only if this file is kept rather than deleted after the rows are applied:

```markdown
| [ai/FINDINGS-chunk.md](ai/FINDINGS-chunk.md) | Record | The registry rows the `chunk` library needed, written by the session that could not edit the registry files; applied on YYYY-MM-DD. |
```

## CLAUDE.md (the suite list)

```text
./tests/run_chunk.sh         # stdlib/chunk.bas (docs/ai_engineering_gaps.md §2.7, 2026-12-30): a document cut into chunks by structure (headings, paragraphs, lists, pipe and column-aligned tables, fenced code; a table or code block never split) and by size with overlap, each chunk `{ text, kind, headings, source: { file, page, line, byte_offset, byte_length } }`. THE LOAD-BEARING PROPERTY IS THE SLICE: byte_slice(source, byte_offset, byte_length) IS the chunk's text, always. Tiers: golden (units, chunks, a size, by_size, pages, misc, refusals, each worked by hand BEFORE it was run -- three of my hand sums were off by one and the program was right), invariant (tests/chunk/invariant.bas: nine properties over any text read from the source bytes and the chunks alone -- slice, trimmed, line, order, overlap bound, size bound, tables and code whole, nothing dropped between chunks, shape; it found by_size restarting a window on blanks so a chunk began where the trimmed one before it had), generated (300 documents tests/chunk/generate.py puts together from pieces whose units Python knows, every field compared, then the invariant with random sizes, all in ONE process -- compiled, each launch pays LLVM's start, and 600 launches were 366 s in the gate's second lane against 42 s in the first, 19 s now; a census floor per kind), controls (six defects planted in a copy of the library, each caught by the tier that names it; a list UNIT never made is NOT a drop the invariant can see, since its bytes sit inside the neighbouring chunk's contiguous span -- measured, 826 checks clean -- so that one is the golden's), pdf (a PDF made by gpdf, pages through pdf.text into chunk.pages, each chunk a slice of a FRESH read of its page; skips without poppler), shape (4x the text under 8x the time, ~3.7x measured; skips under GATE_TIME_SCALE), valgrind. Trap: `\s` in a gBASIC string literal is kept as both characters and warns (the regex works; `\\s` is the silent spelling). `split` is a builtin, so the size verb is `by_size`.
```

## Nothing for DOGFOOD.md or tests/run_limitations.sh

No language or runtime defect was met. Two facts met on the way, neither a
defect: an unknown escape in a string literal (`"\s"`) is kept as both
characters and WARNS, so the regex still works and `"\\s"` is only the silent
spelling (gbasic-21 measured both forms equal, 2026-12-30, and added it to
UNLEARN's Strings section, which had nothing on escapes); and a library
defining a function named after a builtin (`split`) would shadow it inside the
library by the own-first rule, which is why the size verb is `chunk.by_size`.
