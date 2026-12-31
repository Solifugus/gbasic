' A PDF's pages into chunks, the way the library's comment says to do it:
' pdf.text a page at a time into chunk.pages. The PDF is written here by
' gpdf, so every word the checks look for is one this program put on a
' known page. Self-checking: MISMATCH lines, then checks and mismatches.
' Run: pdf_pages.bas DIR
program main(args)
    load chunk
    load gpdf
    load pdf
    path = join_path(args[0], "report.pdf")
    d = gpdf.document({ title: "report" })
    d = gpdf.add_page(d)
    d = gpdf.set_font(d, "Helvetica", 12)
    d = gpdf.text_at(d, 72, 700, "Quarterly Report")
    d = gpdf.text_at(d, 72, 670, "Revenue grew in the quarter, and the margin held.")
    d = gpdf.text_at(d, 72, 650, "Twelve cartons of printer paper were delivered.")
    d = gpdf.add_page(d)
    d = gpdf.text_at(d, 72, 700, "Costs")
    d = gpdf.text_at(d, 72, 670, "Costs fell as the lease ended.")
    d = gpdf.add_page(d)
    gpdf.save(d, path)

    g = { checks: 0, bad: 0 }
    function note(g, ok, what)
        g.checks = g.checks + 1
        if not ok then
            g.bad = g.bad + 1
            print "MISMATCH " + what
        end if
        return g
    end function

    info = pdf.info(path)
    g = note(g, info.ok and info.pages = 3, "the PDF has 3 pages")
    pages = []
    for n = 1 to info.pages
        append(pages, { n: n, text: pdf.text(path, n) })
    next
    chunks = chunk.pages(pages, { file: path, size: 80 })
    g = note(g, count(chunks) >= 2, "at least two chunks, got " + count(chunks))
    seen1 = false
    seen2 = false
    for each c, i in chunks
        s = c.source
        g = note(g, s.file = path, "chunk " + i + " names the file")
        g = note(g, s.page = 1 or s.page = 2, "chunk " + i + " is on page 1 or 2, not " + s.page)
        ' the slice checked against a FRESH read of that page, not the text handed in
        again = pdf.text(path, s.page)
        g = note(g, byte_slice(again, s.byte_offset, s.byte_length) = c.text, "chunk " + i + ": slice of page " + s.page)
        g = note(g, len(c.text) <= 80, "chunk " + i + ": " + len(c.text) + " codepoints over 80")
        if contains(c.text, "Revenue grew") then
            seen1 = s.page = 1
        end if
        if contains(c.text, "Costs fell") then
            seen2 = s.page = 2
        end if
    end for
    g = note(g, seen1, "'Revenue grew' is in a chunk of page 1")
    g = note(g, seen2, "'Costs fell' is in a chunk of page 2")
    g = note(g, trim(pages[2].text) = "", "page 3 is blank")
    print "checks: " + g.checks
    print "mismatches: " + g.bad
end program
