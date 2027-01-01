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
