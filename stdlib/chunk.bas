' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' `chunk` -- a document cut into pieces for retrieval, each piece carrying
' where it came from (docs/ai_engineering_gaps.md §2.7).
'
' THE READERS EXIST (pdf, xlsx, csv, xml, mail.parse); this is the step after.
' Text is cut BY STRUCTURE -- headings, paragraphs, lists, pipe tables,
' column-aligned tables and fenced code, a table or a code block never split
' -- and BY SIZE with an overlap, and every chunk says where it came from:
' the file, the page, the line, and the BYTE RANGE of the source it is, the
' way `finio` carries a value's source (finio.location's fixed_width kind has
' the same two fields, byte_offset and byte_length).
'
' THE INVARIANT THAT MAKES THE PROVENANCE REAL: a chunk's `text` IS the bytes
' at its range -- `byte_slice(source, c.source.byte_offset,
' c.source.byte_length) = c.text`, for every chunk, always. Nothing is
' normalised, re-flowed or cleaned, because a chunk that has been cleaned
' points at bytes that no longer read as it does, and a citation that cannot
' be checked against its source is a claim. What a program wants to EMBED may
' be more than the slice (the heading trail above it, say): that is
' `chunk.context(c)`, built from the chunk, never written into it.
'
' SIZES ARE CODEPOINTS, as `len` counts, and a byte range is bytes, as
' `byte_slice` reads. A size in TOKENS is a size in characters divided by a
' ratio the PROGRAM measured (`tokens: n, chars_per_token: r`;
' `chunk.calibrate` works the ratio out from the usage a provider reported),
' never a fixed figure of ours (Matthew, 2026-11-28: an estimate calibrated
' from the program's own reported usage, in place of a constant).
'
' A heading always starts a chunk and is the chunk's first line, so a chunk
' never begins under a heading it does not show; the trail of headings in
' force (`headings`) is on every chunk, and carries across the pages of one
' document (`chunk.pages`). A chunk never crosses a page, since a page is
' where a citation points.
'
' WHAT IS NOT HERE, on purpose: a content hash (retrieval.store keys on one;
' compute `sha256(c.text)` where the store is, since whether sha256 exists is
' a fact about the build, and a field that is sometimes missing is a trap);
' embeddings (llm.embed); and the readers. `pdf` loads `xml`, so an adapter
' here would make chunking a string need libxml2: feed `chunk.pages` the
' pages `pdf.text` gives, as tests/chunk/pdf_pages.bas does.
library chunk

    ' ---------------------------------------------------------------- options

    ' The options a verb takes, checked by name, with the size worked out: an
    ' option this library does not know is refused rather than ignored, since
    ' a misspelt `overlap` that did nothing would look exactly like an overlap
    ' of zero. `size` is codepoints; with `tokens`, `size` and `overlap` are
    ' both in tokens and converted by `chars_per_token`, the program's own
    ' measurement -- there is no default ratio here.
    function _options(given, verb)
        o = { size: nothing, overlap: 0, file: nothing, page: nothing }
        if is_nothing(given) then
            return o
        end if
        if type(given) != "record" then
            error "chunk." + verb + ": options must be a record, got " + type(given)
        end if
        known = ["size", "overlap", "tokens", "chars_per_token", "file", "page"]
        for each k in keys(given)
            if not contains(known, k) then
                error ("chunk." + verb + ": unknown option '" + k + "'; the options are "
                       + join(known, ", "))
            end if
        end for
        if has(given, "file") then
            o.file = given.file
        end if
        if has(given, "page") then
            o.page = given.page
        end if
        size = nothing
        overlap = 0
        if has(given, "size") and not is_nothing(given.size) then
            size = given.size
            if type(size) != "number" or size < 1 or size != floor(size) then
                error "chunk." + verb + ": size must be a whole number of at least 1, got " + string(size)
            end if
        end if
        if has(given, "overlap") and not is_nothing(given.overlap) then
            overlap = given.overlap
            if type(overlap) != "number" or overlap < 0 or overlap != floor(overlap) then
                error "chunk." + verb + ": overlap must be a whole number of at least 0, got " + string(overlap)
            end if
        end if
        if has(given, "tokens") and not is_nothing(given.tokens) then
            if not is_nothing(size) then
                error "chunk." + verb + ": give size (characters) or tokens, not both"
            end if
            t = given.tokens
            if type(t) != "number" or t < 1 then
                error "chunk." + verb + ": tokens must be a number of at least 1, got " + string(t)
            end if
            if not has(given, "chars_per_token") or is_nothing(given.chars_per_token) then
                error ("chunk." + verb + ": tokens needs chars_per_token, the ratio this program "
                       + "measured (chunk.calibrate); there is no default ratio")
            end if
            r = given.chars_per_token
            if type(r) != "number" or r <= 0 then
                error "chunk." + verb + ": chars_per_token must be a number above 0, got " + string(r)
            end if
            size = floor(t * r)
            overlap = floor(overlap * r)
            if size < 1 then
                error ("chunk." + verb + ": " + string(t) + " tokens at " + string(r)
                       + " characters a token is no room for a chunk")
            end if
        else if has(given, "chars_per_token") and not is_nothing(given.chars_per_token) then
            error "chunk." + verb + ": chars_per_token goes with tokens; size is already in characters"
        end if
        if not is_nothing(size) and overlap >= size then
            error ("chunk." + verb + ": overlap " + string(overlap) + " must be smaller than size "
                   + string(size) + ", or no chunk would move past the one before")
        end if
        if is_nothing(size) and overlap > 0 then
            error "chunk." + verb + ": overlap needs a size; chunks cut by structure alone do not overlap"
        end if
        o.size = size
        o.overlap = overlap
        return o
    end function

    function _text_arg(source, verb)
        if type(source) != "string" then
            error "chunk." + verb + ": expected text, got " + type(source)
        end if
        return source
    end function

    ' -------------------------------------------------------------- the lines

    ' Each line with where it starts: codepoint offset, byte offset, number.
    ' Computed once, incrementally, so a document's cost is its length.
    function _lines(source)
        raw = split(source, chr(10))
        out = []
        cp = 0
        bo = 0
        for each l, i in raw
            append(out, { text: l, cp: cp, bo: bo, n: i + 1, blank: trim(l) = "" })
            cp = cp + len(l) + 1
            bo = bo + byte_count(l) + 1
        end for
        return out
    end function

    ' ----------------------------------------------------- recognising a line

    function _fence(l)
        m = match(l, "^ {0,3}(`{3,}|~{3,})")
        if is_unknown(m) then
            return ""
        end if
        return m.groups[0]
    end function

    ' An ATX heading: 1 to 6 `#`, a space or the end, the title after it with
    ' a closing run of `#` dropped, as CommonMark reads it.
    function _atx(l)
        m = match(l, "^ {0,3}(#{1,6})( +|$)")
        if is_unknown(m) then
            return nothing
        end if
        title = trim(mid(l, m.length))
        closing = match(title, " +#+$|^#+$")
        if not is_unknown(closing) then
            title = trim(mid(title, 0, closing.start))
        end if
        return { level: len(m.groups[0]), title: title }
    end function

    function _setext_level(l)
        if not is_unknown(match(l, "^ {0,3}=+ *$")) then
            return 1
        end if
        if not is_unknown(match(l, "^ {0,3}-+ *$")) then
            return 2
        end if
        return 0
    end function

    function _thematic(l)
        return not is_unknown(match(l, "^ {0,3}([-*_])( *\\1){2,} *$"))
    end function

    function _list_start(l)
        return not is_unknown(match(l, "^ {0,3}([-*+]|[0-9]{1,9}[.)])( +|$)"))
    end function

    ' A pipe table's delimiter row, which must hold a `|`: `---` alone is a
    ' setext underline or a thematic break, never a table.
    function _pipe_delimiter(l)
        if is_nothing(find(l, "|")) then
            return false
        end if
        return not is_unknown(match(l, "^ *\\|? *:?-+:? *(\\| *:?-+:? *)*\\|? *$"))
    end function

    function _pipe_row(l)
        return not is_nothing(find(l, "|"))
    end function

    ' How many gaps of two or more spaces, or a tab, a line has BETWEEN its
    ' words: a column-aligned table's rows have the same count, which prose
    ' with two spaces after each full stop does not keep from line to line.
    function _gaps(l)
        t = trim(l)
        if t = "" then
            return 0
        end if
        return count(match_all(t, "\\t+| {2,}"))
    end function

    ' ------------------------------------------------------------- the units

    ' The headings in force after one of level `lv` and title `t`: every
    ' heading at that level or deeper is closed, and this one opens.
    function _push_heading(trail, lv, t)
        kept = []
        for each h in trail
            if h.level < lv then
                append(kept, h)
            end if
        end for
        append(kept, { level: lv, title: t })
        return kept
    end function

    function _titles(trail)
        out = []
        for each h in trail
            append(out, h.title)
        end for
        return out
    end function

    ' A unit over lines `a` to `b` inclusive: the exact slice of the source
    ' from the first line's start to the last line's end.
    function _unit(lines, a, b, kind, trail)
        first = lines[a]
        last = lines[b]
        parts = []
        i = a
        while i <= b
            append(parts, lines[i].text)
            i = i + 1
        end while
        return { kind: kind, text: join(parts, chr(10)),
                 title: "", level: 0, line: first.n,
                 byte_offset: first.bo, byte_length: last.bo + byte_count(last.text) - first.bo,
                 headings: _titles(trail) }
    end function

    ' Does line i begin a block that ends the one being read?
    function _starts_block(lines, i)
        l = lines[i].text
        if _fence(l) != "" then
            return true
        end if
        if not is_nothing(_atx(l)) then
            return true
        end if
        if _list_start(l) then
            return true
        end if
        if i + 1 < count(lines) and _pipe_row(l) and _pipe_delimiter(lines[i + 1].text) then
            return true
        end if
        return false
    end function

    ' `chunk.units(text)` -> the text's structural units in order, each
    ' `{ kind, text, title, level, line, byte_offset, byte_length, headings }`.
    ' `kind` is heading, paragraph, list, table or code; `title` and `level`
    ' are the heading's (empty and 0 elsewhere); `line` counts from 1;
    ' `headings` is the trail of titles in force, the heading's own included.
    ' `text` is the exact slice of the source, so `byte_slice(text,
    ' byte_offset, byte_length)` gives it back. A thematic break (`---`
    ' between blank lines) is a separator and no unit; a blank line is none.
    function units(source)
        r = _units(_text_arg(source, "units"), [])
        return r.units
    end function

    ' The parse, with the heading trail in and out, so pages carry it on.
    function _units(source, trail)
        lines = _lines(source)
        n = count(lines)
        out = []
        i = 0
        while i < n
            l = lines[i]
            if l.blank then
                i = i + 1
                continue
            end if
            s = l.text
            ' fenced code, to its closing fence or the end of the text
            f = _fence(s)
            if f != "" then
                j = i + 1
                while j < n
                    g = _fence(lines[j].text)
                    if g != "" and mid(g, 0, 1) = mid(f, 0, 1) and len(g) >= len(f) then
                        break
                    end if
                    j = j + 1
                end while
                if j >= n then
                    ' unclosed: to the last line with text, since a trailing
                    ' newline is not a line
                    j = n - 1
                    while j > i and lines[j].blank
                        j = j - 1
                    end while
                end if
                append(out, _unit(lines, i, j, "code", trail))
                i = j + 1
                continue
            end if
            ' a heading, # style
            h = _atx(s)
            if not is_nothing(h) then
                trail = _push_heading(trail, h.level, h.title)
                u = _unit(lines, i, i, "heading", trail)
                u.title = h.title
                u.level = h.level
                append(out, u)
                i = i + 1
                continue
            end if
            ' a heading, underlined: one line of text with === or --- under it
            if i + 1 < n and not _list_start(s) and not _pipe_row(s) then
                lv = _setext_level(lines[i + 1].text)
                if lv > 0 then
                    trail = _push_heading(trail, lv, trim(s))
                    u = _unit(lines, i, i + 1, "heading", trail)
                    u.title = trim(s)
                    u.level = lv
                    append(out, u)
                    i = i + 2
                    continue
                end if
            end if
            ' a rule between blocks: a separator, not a unit
            if _thematic(s) then
                i = i + 1
                continue
            end if
            ' a pipe table: a row, its delimiter row, then every row with a |
            if i + 1 < n and _pipe_row(s) and _pipe_delimiter(lines[i + 1].text) then
                j = i + 1
                while j + 1 < n and not lines[j + 1].blank and _pipe_row(lines[j + 1].text)
                    j = j + 1
                end while
                append(out, _unit(lines, i, j, "table", trail))
                i = j + 1
                continue
            end if
            ' a list: items and their continuation lines, to a blank line
            if _list_start(s) then
                j = i
                while j + 1 < n and not lines[j + 1].blank
                    nx = lines[j + 1].text
                    if _fence(nx) != "" or not is_nothing(_atx(nx)) then
                        break
                    end if
                    if j + 2 < n and _pipe_row(nx) and _pipe_delimiter(lines[j + 2].text) then
                        break
                    end if
                    j = j + 1
                end while
                append(out, _unit(lines, i, j, "list", trail))
                i = j + 1
                continue
            end if
            ' a column-aligned table: two or more lines with the same number
            ' (two or more) of wide gaps between their words
            g = _gaps(s)
            if g >= 2 and i + 1 < n and not lines[i + 1].blank and
               _gaps(lines[i + 1].text) = g and not _starts_block(lines, i + 1) then
                j = i + 1
                while j + 1 < n and not lines[j + 1].blank and
                      _gaps(lines[j + 1].text) = g and not _starts_block(lines, j + 1)
                    j = j + 1
                end while
                append(out, _unit(lines, i, j, "table", trail))
                i = j + 1
                continue
            end if
            ' a paragraph: lines to a blank line or the start of another block
            j = i
            while j + 1 < n and not lines[j + 1].blank and not _starts_block(lines, j + 1) and
                  _setext_level(lines[j + 1].text) = 0
                j = j + 1
            end while
            append(out, _unit(lines, i, j, "paragraph", trail))
            i = j + 1
        end while
        return { units: out, trail: trail }
    end function

    ' ----------------------------------------------------------- the chunks

    ' A chunk over the source's codepoints `a` (inclusive) to `b` (exclusive)
    ' of `source`, whose byte offset at `a` is `bo_a` and line `line_a`,
    ' trimmed of the white space at either end with the range moved to
    ' match, so the invariant holds for the trimmed text too. Nothing for
    ' white space alone.
    function _make(source, a, b, bo_a, line_a, kind, headings, o)
        piece = mid(source, a, b - a)
        lead = match(piece, "^\\s+")
        if not is_unknown(lead) then
            if lead.length = len(piece) then
                return nothing
            end if
            skipped = mid(piece, 0, lead.length)
            bo_a = bo_a + byte_count(skipped)
            line_a = line_a + count(split(skipped, chr(10))) - 1
            piece = mid(piece, lead.length)
        end if
        tail = match(piece, "\\s+$")
        if not is_unknown(tail) then
            piece = mid(piece, 0, tail.start)
        end if
        return { text: piece, kind: kind, headings: headings,
                 source: { file: o.file, page: o.page, line: line_a,
                           byte_offset: bo_a, byte_length: byte_count(piece) } }
    end function

    ' The best place to end a window `w` (the text from the start of the
    ' chunk, exactly `size` long): before the last paragraph gap, else the
    ' last line end, else after the last sentence end, else at the last word
    ' end -- each accepted only in the second half of the window, so a chunk
    ' is never a fragment when a coarser break was available -- else the
    ' whole window. Answers `keep`, the codepoints the chunk keeps, and
    ' `next`, where the text after the break starts.
    function _break(w, size)
        half = floor(size / 2)
        pats = ["\\n[ \\t\\r]*\\n", "\\n", "[.!?]['\"\\)\\]]*[ \\t\\r\\n]", "[ \\t\\r\\n]+"]
        for each pat, k in pats
            best = nothing
            for each m in match_all(w, pat)
                at = m.start
                if k = 2 then
                    ' keep the sentence's closing punctuation, not the space
                    at = m.start + m.length - 1
                end if
                if at >= half then
                    best = { keep: at, next: m.start + m.length }
                end if
            end for
            if not is_nothing(best) then
                return best
            end if
        end for
        return { keep: size, next: size }
    end function

    ' The start, within a window, of the chunk after one that kept `keep`
    ' codepoints and whose successor would otherwise start at `nxt`: up to
    ' `overlap` codepoints back from the end of the kept text, on a word
    ' start -- never inside a word, and never at 0, so every chunk moves on.
    function _next_start(w, keep, nxt, overlap)
        if overlap = 0 then
            return nxt
        end if
        s = keep - overlap
        if s < 1 then
            s = 1
        end if
        if s >= nxt then
            return nxt
        end if
        ' inside a word: move to the word after it
        if is_unknown(match(mid(w, s - 1, 1), "[ \\t\\r\\n]")) then
            m = match(mid(w, s, keep - s), "[ \\t\\r\\n]+")
            if is_unknown(m) then
                return nxt
            end if
            s = s + m.start + m.length
        end if
        return s
    end function

    ' `chunk.by_size(text [, options])` -> chunks of at most `size`
    ' codepoints each, cut where the text breaks best (a paragraph gap, a
    ' line, a sentence, a word), the next starting up to `overlap` codepoints
    ' before the end of the one before it, on a word. Structure is not read:
    ' this is what `chunk.text` does to a paragraph too long for its size.
    ' Options: `size` (required, or `tokens` with `chars_per_token`),
    ' `overlap` (0), `file`, `page` (both nothing), each carried into every
    ' chunk's `source`.
    function by_size(source, options = nothing)
        t = _text_arg(source, "by_size")
        o = _options(options, "by_size")
        if is_nothing(o.size) then
            error "chunk.by_size: size (or tokens with chars_per_token) is required"
        end if
        return _windows(t, 0, len(t), 0, 1, "text", [], o)
    end function

    ' Windows of at most `o.size` over codepoints `a` to `b` of `source`,
    ' starting at byte `bo_a` and line `line_a`. Every chunk's text starts
    ' past the one before's, so the loop ends, and its byte offset and line
    ' are kept up by the segment walked, never recounted from the start.
    function _windows(source, a, b, bo_a, line_a, kind, headings, o)
        out = []
        start = a
        bo = bo_a
        line = line_a
        while start < b
            w = mid(source, start, o.size)
            ' white space at the window's start is nobody's: step over it,
            ' so the window is all text and the chunk's text starts where
            ' the window does -- which is what makes each start strictly
            ' past the last one's (a window that began on blanks once made
            ' a chunk that began where the trimmed one before it had)
            lead = match(w, "^\\s+")
            if not is_unknown(lead) then
                seg = mid(source, start, lead.length)
                bo = bo + byte_count(seg)
                line = line + count(split(seg, chr(10))) - 1
                start = start + lead.length
                continue
            end if
            if b - start <= o.size then
                c = _make(source, start, b, bo, line, kind, headings, o)
                if not is_nothing(c) then
                    append(out, c)
                end if
                break
            end if
            br = _break(w, o.size)
            c = _make(source, start, start + br.keep, bo, line, kind, headings, o)
            if not is_nothing(c) then
                append(out, c)
            end if
            adv = _next_start(w, br.keep, br.next, o.overlap)
            if adv < 1 then
                adv = 1
            end if
            seg = mid(source, start, adv)
            bo = bo + byte_count(seg)
            line = line + count(split(seg, chr(10))) - 1
            start = start + adv
        end while
        return out
    end function

    function _kind_of(us)
        k = ""
        for each u in us
            if u.kind = "heading" then
                continue
            end if
            if k = "" then
                k = u.kind
            else if k != u.kind then
                return "mixed"
            end if
        end for
        if k = "" then
            return "heading"
        end if
        return k
    end function

    ' The chunks a run of units `us` (consecutive, from one parse of
    ' `source`) makes: one chunk when it fits or there is no size, else
    ' windows. A table or a code block is never split, whatever the size.
    function _emit(source, us, o)
        first = us[0]
        last = us[count(us) - 1]
        a = first.cp
        b = last.cp_end
        kind = _kind_of(us)
        hd = last.headings
        if is_nothing(o.size) or b - a <= o.size or kind = "table" or kind = "code" then
            c = _make(source, a, b, first.byte_offset, first.line, kind, hd, o)
            if is_nothing(c) then
                return []
            end if
            return [c]
        end if
        return _windows(source, a, b, first.byte_offset, first.line, kind, hd, o)
    end function

    ' The chunks of a parsed page or text: units packed to the size.
    function _chunks(source, us, o)
        out = []
        run = []
        run_a = 0
        for each u in us
            if u.kind = "heading" then
                ' a heading starts a chunk: close the run, unless the run is
                ' headings alone, which this one joins
                if count(run) > 0 and _kind_of(run) != "heading" then
                    for each c in _emit(source, run, o)
                        append(out, c)
                    end for
                    run = []
                end if
                if count(run) = 0 then
                    run_a = u.cp
                end if
                append(run, u)
                continue
            end if
            if count(run) = 0 then
                run = [u]
                run_a = u.cp
                continue
            end if
            if is_nothing(o.size) then
                ' by structure alone: one content unit a chunk, with the
                ' headings right above it
                if _kind_of(run) = "heading" then
                    append(run, u)
                else
                    for each c in _emit(source, run, o)
                        append(out, c)
                    end for
                    run = [u]
                    run_a = u.cp
                end if
                continue
            end if
            if u.cp_end - run_a <= o.size then
                append(run, u)
            else if _kind_of(run) = "heading" then
                ' the headings alone fit and this unit does not: it goes
                ' with them anyway, to be windowed or kept whole
                append(run, u)
                for each c in _emit(source, run, o)
                    append(out, c)
                end for
                run = []
            else
                for each c in _emit(source, run, o)
                    append(out, c)
                end for
                run = [u]
                run_a = u.cp
            end if
        end for
        if count(run) > 0 then
            for each c in _emit(source, run, o)
                append(out, c)
            end for
        end if
        return out
    end function

    ' Units with their codepoint spans added, for the cutting. Units carry
    ' bytes (the provenance); the cutting works in codepoints (the size).
    ' Each gap between units is walked once, so the cost is the text's.
    function _with_cp(source, us)
        out = []
        cp = 0
        bo = 0
        for each u in us
            if u.byte_offset > bo then
                cp = cp + len(byte_slice(source, bo, u.byte_offset - bo))
                bo = u.byte_offset
            end if
            u.cp = cp
            u.cp_end = cp + len(u.text)
            append(out, u)
        end for
        return out
    end function

    ' `chunk.text(text [, options])` -> the text's chunks, by structure and
    ' size. With no `size`, one chunk per paragraph, list, table or code
    ' block, each with the headings written right above it; with a `size`
    ' (codepoints, or `tokens` with `chars_per_token`), consecutive units are
    ' packed up to it, a heading always starts a chunk, a paragraph or list
    ' too long is cut as `chunk.by_size` cuts with `overlap`, and a table or
    ' code block is kept whole however long. Each chunk is `{ text, kind,
    ' headings, source: { file, page, line, byte_offset, byte_length } }`:
    ' `text` the exact bytes at that range of the source, `kind` the unit's
    ' (`mixed` for several kinds packed), `file` and `page` the options'.
    function text(source, options = nothing)
        t = _text_arg(source, "text")
        o = _options(options, "text")
        r = _units(t, [])
        return _chunks(t, _with_cp(t, r.units), o)
    end function

    ' `chunk.pages(pages [, options])` -> the chunks of a document given as
    ' pages, in order: each page `{ n, text }` (or a text, numbered from 1),
    ' chunked as `chunk.text` chunks it, with `page: n` in every chunk's
    ' source and its byte range within THAT PAGE's text. A chunk never
    ' crosses a page; the heading trail does, so a section that runs on to
    ' the next page is still under its heading there. `pdf.text(path, n)`
    ' gives a PDF's pages (tests/chunk/pdf_pages.bas).
    function pages(given, options = nothing)
        if type(given) != "array" then
            error "chunk.pages: expected an array of pages, got " + type(given)
        end if
        o = _options(options, "pages")
        if not is_nothing(o.page) then
            error "chunk.pages: page is each page's own; it is not an option here"
        end if
        trail = []
        out = []
        for each p, i in given
            n = i + 1
            if type(p) = "string" then
                t = p
            else if type(p) = "record" then
                if not has(p, "text") or type(p.text) != "string" then
                    error "chunk.pages: page " + string(n) + " has no text"
                end if
                t = p.text
                if has(p, "n") then
                    n = p.n
                end if
            else
                error "chunk.pages: page " + string(n) + " is " + type(p) + ", not text or { n, text }"
            end if
            r = _units(t, trail)
            trail = r.trail
            po = { size: o.size, overlap: o.overlap, file: o.file, page: n }
            for each c in _chunks(t, _with_cp(t, r.units), po)
                append(out, c)
            end for
        end for
        return out
    end function

    ' ------------------------------------------------------------ the rest

    ' `chunk.calibrate(samples)` -> characters a token, from what a provider
    ' reported: `samples` is an array of `{ text, tokens }` (the text sent and
    ' the input tokens its usage said), and the answer is all the characters
    ' over all the tokens -- the ratio `tokens:` needs as `chars_per_token`.
    ' No samples, or no tokens, is refused: a ratio from nothing is a guess.
    function calibrate(samples)
        if type(samples) != "array" or count(samples) = 0 then
            error "chunk.calibrate: expected a non-empty array of { text, tokens }"
        end if
        chars = 0
        toks = 0
        for each s, i in samples
            if type(s) != "record" or not has(s, "text") or not has(s, "tokens") then
                error "chunk.calibrate: sample " + string(i) + " is not { text, tokens }"
            end if
            if type(s.text) != "string" or type(s.tokens) != "number" or s.tokens < 0 then
                error "chunk.calibrate: sample " + string(i) + " needs text and a token count"
            end if
            chars = chars + len(s.text)
            toks = toks + s.tokens
        end for
        if toks = 0 then
            error "chunk.calibrate: the samples report no tokens, so there is no ratio"
        end if
        return chars / toks
    end function

    ' `chunk.context(c)` -> what to embed: the chunk's heading trail, joined
    ' by ` > `, a blank line, then its text; the text alone with no headings.
    ' Built from the chunk, never written into `text`, which stays the bytes
    ' its source range names.
    function context(c)
        if type(c) != "record" or not has(c, "text") or not has(c, "headings") then
            error "chunk.context: expected a chunk"
        end if
        if count(c.headings) = 0 then
            return c.text
        end if
        return join(c.headings, " > ") + chr(10) + chr(10) + c.text
    end function

    ' `chunk.describe(c)` -> one line naming where a chunk came from, for a
    ' citation: `FILE, page N, line L, bytes A-B` with the parts it has (`B`
    ' is the byte after the last, so `B - A` is the length).
    function describe(c)
        if type(c) != "record" or not has(c, "source") then
            error "chunk.describe: expected a chunk"
        end if
        s = c.source
        parts = []
        if not is_nothing(s.file) then
            append(parts, string(s.file))
        end if
        if not is_nothing(s.page) then
            append(parts, "page " + string(s.page))
        end if
        append(parts, "line " + string(s.line))
        append(parts, "bytes " + string(s.byte_offset) + "-" + string(s.byte_offset + s.byte_length))
        return join(parts, ", ")
    end function

end library
