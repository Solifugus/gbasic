' chunk.pages: a document as pages, the heading trail carried from page to
' page, each chunk's range within its own page, a page's own number kept.
program main()
    load chunk
    pages = [ "# Title" + chr(10) + chr(10) + "Intro.",
              "More under title." + chr(10) + chr(10) + "## Sub" + chr(10) + chr(10) + "Sub text.",
              { n: 7, text: "Still sub." } ]
    for each c in chunk.pages(pages, { file: "doc.pdf" })
        s = c.source
        print (c.kind + " " + s.page + " " + s.line + " " + s.byte_offset + " " + s.byte_length + " "
               + encode(c.headings) + " [" + chunk.describe(c) + "] " + encode(c.text))
    end for
    ' a size: the same pages, the second page's two units do not pack (36 > 30)
    for each c in chunk.pages(pages, { size: 30 })
        print chunk.describe(c) + " " + encode(c.text)
    end for
    print count(chunk.pages([]))
    print count(chunk.pages(["", "   "]))
end program
