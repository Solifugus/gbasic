# The chunk library: a document cut into pieces that know where they came from

Status: **Shipped** (2026-12-30; `stdlib/chunk.bas`, `tests/run_chunk.sh`,
`docs/chunk_cookbook.md`). [ai_engineering_gaps.md](ai_engineering_gaps.md)
§2.7 named the gap: the readers existed (pdf, xlsx, csv, xml, mail), and the
step after them — chunking by structure and by size, with each chunk's
provenance carried the way `finio` carries a value's source — did not. This
page records the decisions. Per-function reference:
[reference.md](reference.md#standard-library) under `chunk`.

## 1. The invariant

A chunk's `text` **is** the bytes at its range: `byte_slice(source,
c.source.byte_offset, c.source.byte_length) = c.text`, for every chunk,
whatever the options. Nothing is normalised, re-flowed or cleaned. A chunk
that has been cleaned points at bytes that no longer read as it does, and a
citation that cannot be checked against its source is a claim. What a program
wants to embed may be more than the slice — the heading trail above it — and
that is `chunk.context(c)`, built from the chunk and never written into it.

The invariant is what the suite is built around: a self-checking fixture
holds nine properties over any text from the source bytes and the chunks alone
(the slice, trimmed, the line, order, the overlap bound, the size bound,
tables and code whole, nothing dropped between chunks, the shape), and a
generator writes 300 random documents from pieces whose units it knows.

## 2. What a unit is

`chunk.units(text)` reads Markdown's structure and nothing more ambitious: ATX
and underlined headings (a heading closes every heading at its level or
deeper, which is the trail), paragraphs, `-`/`*`/`+`/`1.` lists with their
continuation lines, pipe tables (a delimiter row that holds a `|`; `---`
alone is an underline or a rule), fenced code (an unclosed fence runs to the
last line with text), a thematic break as a separator. One heuristic beyond
Markdown, for the text `pdf.text` lays out: a **column-aligned table** is two
or more consecutive lines with the same count, two or more, of wide gaps
between their words — which prose with two spaces after each full stop does
not keep from line to line.

## 3. How the cut is made

With no size, one chunk per paragraph, list, table or code block, with the
headings written right above it: a heading never stands alone, and a chunk
never begins under a heading it does not show. With a size (codepoints, as
`len` counts), consecutive units pack up to it, a heading always starts a
chunk, and a paragraph or list too long is cut where it breaks best — a
paragraph gap, a line end, a sentence end, then a word, each taken only past
the window's half so a chunk is never a fragment when a coarser break was
available — with the next chunk starting up to `overlap` codepoints back, on a
word. A table or a code block is never split, whatever the size: half a table
is not a table.

A window begins on text, never on blanks. The first version restarted a window
on the blanks an overlap had stepped back onto, and produced a chunk that
began where the trimmed one before it had — found by the invariant's "each
start past the last" property before any golden was written.

## 4. Pages

`chunk.pages` takes a document as pages (`{ n, text }`, or texts numbered
from 1), because that is how `pdf.text` hands a PDF over and a page is where a
citation points. A chunk never crosses a page; the heading trail does, so a
section that runs on to the next page is still under its heading there.
There is no `chunk.pdf`: `pdf` loads `xml`, and an adapter inside `chunk`
would have made chunking a string need libxml2.

## 5. Tokens

There is no default characters-per-token figure. Matthew's ruling
(2026-11-28): a size in tokens is an estimate calibrated from the program's
own reported usage, never a constant. `chunk.calibrate` takes `{ text, tokens
}` samples and answers the ratio; `tokens:` needs `chars_per_token:` spelled
out, and with `tokens`, `overlap` is in tokens too. Asking for tokens without
a ratio is refused.

## 6. What is not here

A content hash: `retrieval.store` keys on one, and `sha256` is a libcrypto
builtin, so a field that exists only on some builds would be a trap; compute
it where the store is. Embeddings: `llm.embed`. The readers themselves.

## 7. What building it found

The controls are the record. A planted "list unit never made" was **not**
caught by the coverage check — the list's bytes sit inside the neighbouring
chunk's contiguous span, so nothing was dropped from the text, only from the
units — which is why the units golden and the generated tier exist beside the
invariant, and why the coverage control plants a chunk thrown away instead.
Three of the hand-worked byte ranges in the first goldens were off by one (a
line's end against its end plus the newline); the program was right each
time.
