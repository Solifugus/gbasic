# The gBASIC chunk cookbook

Eight recipes for `stdlib/chunk.bas` — a document cut into pieces for
retrieval, **each piece carrying where it came from**. Every code block below
is a real program in `examples/chunk_cookbook/`, and every output block is its
committed golden; `tests/run_chunk_cookbook.sh` fails while this page
disagrees with either. The page cannot lie.

The one property everything here rests on: a chunk's `text` **is** the bytes
at its range. `byte_slice(source, c.source.byte_offset, c.source.byte_length)`
gives back `c.text`, for every chunk, whatever the options. Nothing is
normalised, re-flowed or cleaned, because a chunk that has been cleaned points
at bytes that no longer read as it does, and a citation that cannot be checked
against its source is a claim. Recipe 4 runs that check.

Sizes are codepoints, as `len` counts; byte ranges are bytes, as `byte_slice`
reads. A size in tokens is a ratio the program measured, never a constant
(recipe 6). Per-function reference: [reference.md](reference.md#standard-library)
under `chunk`.

Run any recipe yourself:

```
./gbasic examples/chunk_cookbook/01_units.bas
```

## 1. The parse

`chunk.units` answers one record per structural unit — heading, paragraph,
list, table (pipe or column-aligned), fenced code — with the exact bytes it
is, its line and byte offset, and the trail of headings in force above it.
Nothing is cut yet. The document every recipe reads is
`examples/chunk_cookbook/report.md`: a title, two sections, a pipe table, a
list.

<!--CODE:01_units-->

```basic
' Recipe 1 -- The parse: what the library sees in a text before it cuts.
'
' chunk.units answers one record per structural unit -- heading, paragraph,
' list, table, code -- each with the exact bytes it is, where it starts (the
' line, the byte offset) and the trail of headings in force above it. Nothing
' is cut yet; this is the view the cutting works from.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each u in chunk.units(text)
        print (u.kind + "  line " + u.line + "  bytes " + u.byte_offset + "-" + (u.byte_offset + u.byte_length)
               + "  under " + encode(u.headings))
    end for
end program
```

<!--OUT:01_units-->

```
heading  line 1  bytes 0-18  under ["Quarterly Report"]
paragraph  line 3  bytes 20-127  under ["Quarterly Report"]
heading  line 6  bytes 129-137  under ["Quarterly Report","Costs"]
table  line 8  bytes 139-258  under ["Quarterly Report","Costs"]
list  line 13  bytes 260-330  under ["Quarterly Report","Costs"]
heading  line 16  bytes 332-342  under ["Quarterly Report","Outlook"]
paragraph  line 18  bytes 344-445  under ["Quarterly Report","Outlook"]
```

## 2. Chunks by structure

With no `size`, `chunk.text` makes one chunk per paragraph, list, table or
code block, and a heading opens the chunk of the unit below it — so a chunk
never begins under a heading it does not show. The text is the exact bytes of
the source from the chunk's first unit to its last, blank lines included.
`chunk.describe` is the one-line citation.

<!--CODE:02_by_structure-->

```basic
' Recipe 2 -- Chunks by structure alone: one per paragraph, list, table or
' code block, each with the headings written right above it.
'
' With no size given, a heading is never a chunk on its own: it opens the
' chunk of the unit below it, so a chunk never begins under a heading it
' does not show. The chunk's text is the exact bytes of the source between
' its first and last unit -- blank lines between them included.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each c in chunk.text(text, { file: "report.md" })
        print "-- " + c.kind + " [" + chunk.describe(c) + "] under " + encode(c.headings)
        print c.text
    end for
end program
```

<!--OUT:02_by_structure-->

```
-- paragraph [report.md, line 1, bytes 0-127] under ["Quarterly Report"]
# Quarterly Report

Revenue grew nine percent on the quarter, led by the services line.
Margins held despite the lease renewal.
-- table [report.md, line 6, bytes 129-258] under ["Quarterly Report","Costs"]
## Costs

| Item      | Q3    | Q4    |
|-----------|-------|-------|
| Lease     | 12000 | 14000 |
| Salaries  | 80000 | 82000 |
-- list [report.md, line 13, bytes 260-330] under ["Quarterly Report","Costs"]
- Lease renewed at the new rate from October.
- Two hires in services.
-- paragraph [report.md, line 16, bytes 332-445] under ["Quarterly Report","Outlook"]
## Outlook

We expect the services line to carry the next quarter. The board meets in
February to set the budget.
```

## 3. A size, an overlap, a table kept whole

`size` is codepoints. Consecutive units pack up to it, a heading always starts
a chunk, and a paragraph too long is cut where it breaks best — a paragraph
gap, a line end, a sentence end, then a word — each taken only past the
window's half, with the next chunk starting up to `overlap` codepoints back,
on a word. A table or a code block is **never split**, whatever the size:
half a table is not a table. Notice the second chunk below begins where the
first one's last words were, and the table is 129 codepoints against a size
of 90.

<!--CODE:03_with_a_size-->

```basic
' Recipe 3 -- A size, an overlap, and a table kept whole.
'
' `size` is in codepoints (what `len` counts). Consecutive units pack up to
' it; a heading always starts a chunk; a paragraph too long is cut where it
' breaks best (a paragraph gap, a line, a sentence, a word) with the next
' chunk starting `overlap` codepoints back, on a word; and a table or a code
' block is kept whole however long, because half a table is not a table.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each c in chunk.text(text, { size: 90, overlap: 20 })
        print "-- " + c.kind + ", " + len(c.text) + " codepoints [" + chunk.describe(c) + "]"
        print c.text
    end for
end program
```

<!--OUT:03_with_a_size-->

```
-- paragraph, 87 codepoints [line 1, bytes 0-87]
# Quarterly Report

Revenue grew nine percent on the quarter, led by the services line.
-- paragraph, 58 codepoints [line 3, bytes 69-127]
the services line.
Margins held despite the lease renewal.
-- table, 129 codepoints [line 6, bytes 129-258]
## Costs

| Item      | Q3    | Q4    |
|-----------|-------|-------|
| Lease     | 12000 | 14000 |
| Salaries  | 80000 | 82000 |
-- list, 70 codepoints [line 13, bytes 260-330]
- Lease renewed at the new rate from October.
- Two hires in services.
-- paragraph, 85 codepoints [line 16, bytes 332-417]
## Outlook

We expect the services line to carry the next quarter. The board meets in
-- paragraph, 46 codepoints [line 18, bytes 399-445]
The board meets in
February to set the budget.
```

## 4. The slice invariant

This is the check to keep in your own code: every chunk's range names its own
bytes. It holds with no size, with a size, and with an overlap, because the
library never writes a chunk's text from anything but the source.

<!--CODE:04_the_slice_invariant-->

```basic
' Recipe 4 -- The property that makes provenance real: a chunk's text IS the
' bytes at its range.
'
' Nothing is normalised, re-flowed or cleaned, so byte_slice(source, offset,
' length) gives back exactly c.text -- for every chunk, whatever the options.
' A citation built from chunk.describe can therefore be CHECKED against the
' file it names, which is the difference between a citation and a claim.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    for each o in [ {}, { size: 60 }, { size: 40, overlap: 10 } ]
        chunks = chunk.text(text, o)
        held = 0
        for each c in chunks
            s = c.source
            if byte_slice(text, s.byte_offset, s.byte_length) = c.text then
                held = held + 1
            end if
        end for
        print encode(o) + ": " + held + " of " + count(chunks) + " chunks are the bytes their range names"
    end for
    c = chunk.text(text, { file: "report.md", size: 60 })[2]
    print "cite: " + chunk.describe(c) + " -> " + encode(c.text)
end program
```

<!--OUT:04_the_slice_invariant-->

```
{}: 4 of 4 chunks are the bytes their range names
{"size":60}: 8 of 8 chunks are the bytes their range names
{"size":40,"overlap":10}: 13 of 13 chunks are the bytes their range names
cite: report.md, line 4, bytes 88-127 -> "Margins held despite the lease renewal."
```

## 5. A document as pages

A PDF comes out of `pdf.text(path, n)` a page at a time. `chunk.pages` takes
the pages — `{ n, text }` records, or plain texts numbered from 1 — and every
chunk's range is within **its** page, with `page` in its source, because a
page is where a citation points. The heading trail crosses pages; the chunks
do not. The third page here carries its own number, 7, which a scanned
document with front matter might.

<!--CODE:05_pages-->

```basic
' Recipe 5 -- A document as pages: the trail of headings crosses pages, a
' chunk never does.
'
' A PDF comes out of pdf.text a page at a time; chunk.pages takes the pages
' ({ n, text }, or texts numbered from 1). Each chunk's byte range is within
' ITS page, and `page` is in its source, because a page is where a citation
' points. A section that runs on to the next page is still under its heading
' there: the heading trail is carried, the chunks are not.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    pages = [ "# Annual Report" + chr(10) + chr(10) + "## Revenue" + chr(10) + chr(10)
              + "Revenue grew nine percent.",
              "The services line led. Margins held." + chr(10) + chr(10)
              + "## Costs" + chr(10) + chr(10) + "Costs rose with two hires.",
              { n: 7, text: "The board meets in February." } ]
    for each c in chunk.pages(pages, { file: "annual.pdf" })
        print "[" + chunk.describe(c) + "] under " + encode(c.headings) + ": " + encode(c.text)
    end for
end program
```

<!--OUT:05_pages-->

```
[annual.pdf, page 1, line 1, bytes 0-55] under ["Annual Report","Revenue"]: "# Annual Report\n\n## Revenue\n\nRevenue grew nine percent."
[annual.pdf, page 2, line 1, bytes 0-36] under ["Annual Report","Revenue"]: "The services line led. Margins held."
[annual.pdf, page 2, line 3, bytes 38-74] under ["Annual Report","Costs"]: "## Costs\n\nCosts rose with two hires."
[annual.pdf, page 7, line 1, bytes 0-28] under ["Annual Report","Costs"]: "The board meets in February."
```

## 6. A size in tokens

There is no built-in characters-per-token figure. The ruling (2026-11-28) is
to calibrate from the usage a provider reported for this program's own texts:
`chunk.calibrate` takes `{ text, tokens }` samples and answers the ratio, and
`tokens:` needs `chars_per_token:` spelled out — with it, `overlap` is in
tokens too. Asking for tokens without a ratio is refused, in so many words.

<!--CODE:06_tokens-->

```basic
' Recipe 6 -- A size in tokens, by a ratio YOU measured.
'
' There is no default characters-per-token here: a constant is a guess, and
' the ruling (2026-11-28) is to calibrate from the usage a provider reported
' for this program's own texts. chunk.calibrate takes { text, tokens } samples
' -- the text you sent and the input tokens its usage said -- and answers the
' ratio; `tokens:` then needs `chars_per_token:` spelled out, and `overlap`
' is in tokens too.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    ' what three earlier calls reported (usage.input, per call)
    samples = [ { text: "Revenue grew nine percent on the quarter.", tokens: 9 },
                { text: "Margins held despite the lease renewal.", tokens: 8 },
                { text: "The board meets in February to set the budget.", tokens: 11 } ]
    ratio = chunk.calibrate(samples)
    print "characters a token: " + round(ratio, 2)

    text = read({file}"examples/chunk_cookbook/report.md")
    for each c in chunk.text(text, { tokens: 20, chars_per_token: ratio, overlap: 4 })
        print len(c.text) + " codepoints, about " + round(len(c.text) / ratio) + " tokens: " + encode(left(c.text, 40)) + "..."
    end for

    ' and what the library refuses: a token size with no measured ratio
    on error goto next
    x = chunk.text(text, { tokens: 20 })
    if error then
        print "refused: " + error.message
    end if
end program
```

<!--OUT:06_tokens-->

```
characters a token: 4.5
87 codepoints, about 19 tokens: "# Quarterly Report\n\nRevenue grew nine pe"...
58 codepoints, about 13 tokens: "the services line.\nMargins held despite "...
129 codepoints, about 29 tokens: "## Costs\n\n| Item      | Q3    | Q4    |\n"...
70 codepoints, about 16 tokens: "- Lease renewed at the new rate from Oct"...
85 codepoints, about 19 tokens: "## Outlook\n\nWe expect the services line "...
46 codepoints, about 10 tokens: "The board meets in\nFebruary to set the b"...
refused: chunk.text: tokens needs chars_per_token, the ratio this program measured (chunk.calibrate); there is no default ratio
```

## 7. What to embed, what to cite, what to store

`c.text` is the bytes to cite. What you embed may carry more: `chunk.context`
prepends the heading trail, built from the chunk and never written into it.
What you store is the chunk plus whatever the store keys on; `retrieval.store`
keys on a content hash, and `sha256` is a libcrypto builtin, so the hash
belongs where the store is rather than in the chunk — a field that exists
only on some builds is a trap.

<!--CODE:07_context_and_citation-->

```basic
' Recipe 7 -- What to embed, what to cite, what to store.
'
' c.text is the bytes to CITE (the slice). What you EMBED may carry more: the
' heading trail above it, which chunk.context prepends -- built from the
' chunk, never written into it, so the invariant holds. What you STORE is the
' chunk plus whatever the store keys on; retrieval.store keys on a content
' hash, which belongs where the store is (sha256 is a libcrypto builtin), not
' in the chunk.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    text = read({file}"examples/chunk_cookbook/report.md")
    chunks = chunk.text(text, { file: "report.md", size: 120 })
    c = chunks[2]
    print "to embed:"
    print chunk.context(c)
    print ""
    print "to cite: " + chunk.describe(c)
    print ""
    row = { id: c.source.file + ":" + c.source.byte_offset, source: chunk.describe(c),
            text: c.text, headings: c.headings }
    print "to store: " + encode(row)
end program
```

<!--OUT:07_context_and_citation-->

```
to embed:
Quarterly Report > Costs

## Costs

| Item      | Q3    | Q4    |
|-----------|-------|-------|
| Lease     | 12000 | 14000 |
| Salaries  | 80000 | 82000 |

to cite: report.md, line 6, bytes 129-258

to store: {"id":"report.md:129","source":"report.md, line 6, bytes 129-258","text":"## Costs\n\n| Item      | Q3    | Q4    |\n|-----------|-------|-------|\n| Lease     | 12000 | 14000 |\n| Salaries  | 80000 | 82000 |","headings":["Quarterly Report","Costs"]}
```

## 8. A folder of documents

`file:` is whatever a citation should name — a path, a document id, a URL.
Reading a folder and chunking each file is the shape of an ingestion step
before embedding; each chunk knows its file, and the first chunk's citation
shows it.

<!--CODE:08_a_file_on_disk-->

```basic
' Recipe 8 -- A folder of documents, each chunk naming its file.
'
' `file:` is whatever the program wants a citation to name: a path, a
' document id, a URL. Here each file under the folder is read and chunked,
' and a count per file says how much each contributed -- the shape of an
' ingestion step, before embedding.
program main(args)
    load chunk from "../../stdlib/chunk.bas"

    folder = "examples/chunk_cookbook"
    total = 0
    for each f in files(folder, "*.md")
        chunks = chunk.text(read({file}f.path), { file: f.name, size: 200, overlap: 30 })
        total = total + count(chunks)
        print f.name + ": " + count(chunks) + " chunks; first at " + chunk.describe(chunks[0])
    end for
    print total + " chunks in all"
end program
```

<!--OUT:08_a_file_on_disk-->

```
report.md: 4 chunks; first at report.md, line 1, bytes 0-127
4 chunks in all
```

