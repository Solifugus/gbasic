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
