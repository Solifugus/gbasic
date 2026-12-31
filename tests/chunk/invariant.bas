' The properties every chunking must have, checked over any text, with
' nothing read from the library's own answers but the chunks themselves:
'   slice     byte_slice(source, byte_offset, byte_length) is the chunk's text
'   trimmed   a chunk's text is not empty and has no white space at either end
'   line      the chunk's line is 1 + the newlines before its byte offset
'   order     chunks come in order of their start, each starting past the last
'   overlap   where a chunk starts before the last one ended, the shared
'             codepoints are at most the overlap asked for (0: none shared)
'   size      a chunk is at most the size, unless it is a table or code
'   whole     every table and code unit lies inside one chunk
'   covered   what lies between chunks is white space or a rule (---, ***)
'   shape     kind is one of the kinds; headings is an array of text
' Run: invariant.bas FILE OPTIONS_JSON (an array of option records; `null`
' size means by structure alone). Prints each MISMATCH, then
' `checks: N` and `mismatches: M`.
' Or: invariant.bas batch DIR -- every DIR/*.md with its sibling .opts.json,
' in one process (a compiled run pays LLVM's start once, not once a file):
' for each, `DOC path`, `UNITS <json>` (chunk.units, for the generated tier
' to compare), the MISMATCH lines, `CHECKS n`, `MISMATCHES m`.
program main(args)
    load chunk
    g = { checks: 0, bad: 0 }

    function note(g, ok, what)
        g.checks = g.checks + 1
        if not ok then
            g.bad = g.bad + 1
            print "MISMATCH " + what
        end if
        return g
    end function

    function is_rule(l)
        return not is_unknown(match(l, "^ {0,3}([-*_])( *\\1){2,} *$"))
    end function

    function gap_ok(gap)
        for each l in split(gap, chr(10))
            if trim(l) != "" and not is_rule(l) then
                return false
            end if
        end for
        return true
    end function

    function check(g, src, chunks, o, units, label)
        kinds = ["heading", "paragraph", "list", "table", "code", "mixed", "text"]
        prev_end = 0
        prev_start = -1
        for each c, i in chunks
            s = c.source
            where = label + " chunk " + i + " at " + s.byte_offset
            g = note(g, byte_slice(src, s.byte_offset, s.byte_length) = c.text, where + ": slice is not the text")
            g = note(g, c.text != "" and trim(c.text) = c.text, where + ": not trimmed, or empty")
            before = byte_slice(src, 0, s.byte_offset)
            g = note(g, s.line = count(split(before, chr(10))), where + ": line " + s.line)
            g = note(g, s.byte_offset > prev_start, where + ": does not start past the chunk before")
            if s.byte_offset < prev_end then
                shared = len(byte_slice(src, s.byte_offset, prev_end - s.byte_offset))
                g = note(g, shared <= o.overlap, where + ": shares " + shared + " codepoints, overlap " + o.overlap)
            else
                g = note(g, gap_ok(byte_slice(src, prev_end, s.byte_offset - prev_end)), where + ": something dropped before it")
            end if
            if not is_nothing(o.size) and c.kind != "table" and c.kind != "code" then
                g = note(g, len(c.text) <= o.size, where + ": " + len(c.text) + " codepoints over size " + o.size)
            end if
            g = note(g, contains(kinds, c.kind), where + ": kind " + c.kind)
            hs_ok = type(c.headings) = "array"
            if hs_ok then
                for each h in c.headings
                    if type(h) != "string" then
                        hs_ok = false
                    end if
                end for
            end if
            g = note(g, hs_ok, where + ": headings " + encode(c.headings))
            g = note(g, s.file = o.file and s.page = o.page, where + ": file or page not the option's")
            prev_end = s.byte_offset + s.byte_length
            prev_start = s.byte_offset
        end for
        g = note(g, gap_ok(byte_slice(src, prev_end)), label + ": something dropped after the last chunk")
        ' whole: a table or code unit inside one chunk -- its text, that is,
        ' since a chunk is trimmed and a unit may begin with indentation
        for each u in units
            if u.kind = "table" or u.kind = "code" then
                lead = match(u.text, "^\\s+")
                ua = u.byte_offset
                if not is_unknown(lead) then
                    ua = ua + byte_count(mid(u.text, 0, lead.length))
                end if
                ub = u.byte_offset + byte_count(trim(u.text)) + (ua - u.byte_offset)
                inside = false
                for each c in chunks
                    s = c.source
                    if s.byte_offset <= ua and s.byte_offset + s.byte_length >= ub then
                        inside = true
                    end if
                end for
                g = note(g, inside, label + ": " + u.kind + " at " + u.byte_offset + " is split")
            end if
        end for
        return g
    end function

    function run_one(g, src, sets)
        units = chunk.units(src)
        ' the units themselves: slices, in order, never overlapping
        prev = 0
        for each u, i in units
            g = note(g, byte_slice(src, u.byte_offset, u.byte_length) = u.text, "unit " + i + ": slice is not the text")
            g = note(g, u.byte_offset >= prev, "unit " + i + ": overlaps the one before")
            g = note(g, u.line = count(split(byte_slice(src, 0, u.byte_offset), chr(10))), "unit " + i + ": line")
            g = note(g, (u.kind = "heading") = (u.level > 0), "unit " + i + ": level " + u.level + " on a " + u.kind)
            prev = u.byte_offset + u.byte_length
        end for
        for each o in sets
            oo = { size: nothing, overlap: 0, file: nothing, page: nothing }
            for each k in keys(o)
                oo[k] = o[k]
            end for
            label = "text " + encode(o)
            g = check(g, src, chunk.text(src, o), oo, units, label)
            if not is_nothing(oo.size) then
                g = check(g, src, chunk.by_size(src, o), oo, [], "by_size " + encode(o))
            end if
        end for
        return g
    end function

    if args[0] = "batch" then
        for each f in sort(files(args[1], "*.md"), { by: "path" })
            src = read({file}f.path)
            sets = decode(read({file}(mid(f.path, 0, len(f.path) - 3) + ".opts.json")))
            print "DOC " + f.path
            print "UNITS " + encode(chunk.units(src))
            g = run_one({ checks: 0, bad: 0 }, src, sets)
            print "CHECKS " + g.checks
            print "MISMATCHES " + g.bad
        end for
    else
        src = read({file}args[0])
        sets = decode(args[1])
        g = run_one(g, src, sets)
        print "checks: " + g.checks
        print "mismatches: " + g.bad
    end if
end program
