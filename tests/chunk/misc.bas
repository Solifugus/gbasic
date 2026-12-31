' calibrate, tokens as a size, context, describe, and the edges of the
' structure cut: a heading alone, a table or code block longer than the
' size kept whole, an unclosed fence, trailing white space, CRLF lines.
program main()
    load chunk
    print chunk.calibrate([{ text: "abcd", tokens: 1 }, { text: "abcdefgh", tokens: 2 }])
    for each c in chunk.by_size("aaaa bbbb cccc", { tokens: 2, chars_per_token: 4 })
        print encode(c.text)
    end for
    ' tokens: overlap is in tokens too (1 token = 4 characters here)
    for each c in chunk.by_size("aaaa bbbb cccc", { tokens: 2, chars_per_token: 4, overlap: 1 })
        print encode(c.text)
    end for
    cs = chunk.text("# A" + chr(10) + "## B" + chr(10) + chr(10) + "body text")
    print count(cs) + " " + cs[0].kind + " " + encode(chunk.context(cs[0]))
    print encode(chunk.context(chunk.text("plain")[0]))
    print chunk.describe(chunk.text("plain")[0])
    print chunk.describe(chunk.text("plain", { file: "f.txt", page: 2 })[0])
    only = chunk.text("# Only")
    print count(only) + " " + only[0].kind + " " + encode(only[0].text) + " " + encode(only[0].headings)
    tbl = "| a | b |" + chr(10) + "|---|---|" + chr(10) + "| 1 | 2 |" + chr(10) + "| 3 | 4 |"
    for each c in chunk.text(tbl, { size: 10 })
        print c.kind + " " + len(c.text) + " " + encode(c.text)
    end for
    code = "```" + chr(10) + "# not a heading" + chr(10) + "- not a list"
    for each c in chunk.text(code, { size: 10 })
        print c.kind + " " + len(c.text) + " " + encode(c.text) + " " + encode(c.headings)
    end for
    for each c in chunk.text("para one   " + chr(10) + chr(10))
        print c.source.byte_offset + " " + c.source.byte_length + " " + encode(c.text)
    end for
    for each c in chunk.text("a" + chr(13) + chr(10) + "b" + chr(13) + chr(10) + chr(13) + chr(10) + "c")
        print c.source.line + " " + c.source.byte_offset + " " + c.source.byte_length + " " + encode(c.text)
    end for
    ' a heading whose body is longer than the size: windows, the heading in the first
    long = "# Head" + chr(10) + chr(10) + "one two three four five six seven eight nine ten"
    for each c in chunk.text(long, { size: 24 })
        print c.kind + " " + c.source.line + " " + encode(c.headings) + " " + encode(c.text)
    end for
    ' two paragraphs that pack, then one that does not
    three = "aa bb" + chr(10) + chr(10) + "cc dd" + chr(10) + chr(10) + "ee ff"
    for each c in chunk.text(three, { size: 12 })
        print c.kind + " " + encode(c.text)
    end for
    ' prose with two spaces after each full stop is not a table: the gap
    ' counts differ line to line
    prose = "First.  Second.  Third." + chr(10) + "Fourth.  Fifth."
    print chunk.units(prose)[0].kind
    ' a nothing option is as good as none
    print count(chunk.text("x", { size: nothing, file: nothing }))
end program
