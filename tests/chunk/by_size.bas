' chunk.by_size by hand: a 47-character text, windows of 20 with an overlap
' of 5. Worked out before it was run (tests/chunk/by_size.out):
'   "One two three." (the sentence end past the half), then the overlap
'   cannot start inside "three." so the next chunk starts clean;
'   "Four five six." then the overlap lands on "six.";
'   "six. Seven eight" (no sentence end past the half, so the last word end),
'   the overlap on "eight"; "eight nine." the rest.
program main()
    load chunk
    t = "One two three. Four five six. Seven eight nine."
    for each c in chunk.by_size(t, { size: 20, overlap: 5 })
        s = c.source
        print (s.line + " " + s.byte_offset + " " + s.byte_length + " [" + chunk.describe(c) + "] " + encode(c.text)
               + " " + (byte_slice(t, s.byte_offset, s.byte_length) = c.text))
    end for
    ' no overlap: the same cuts, each chunk starting where the last ended
    for each c in chunk.by_size(t, { size: 20 })
        print encode(c.text)
    end for
    ' lines and a paragraph gap: the gap is the first choice, then the line
    t2 = "alpha beta" + chr(10) + "gamma delta" + chr(10) + chr(10) + "epsilon zeta" + chr(10) + "eta theta"
    for each c in chunk.by_size(t2, { size: 30, file: "t2" })
        print chunk.describe(c) + " " + encode(c.text)
    end for
    ' a word longer than the size is cut inside, the only cut there is
    for each c in chunk.by_size("abcdefghij", { size: 4 })
        print encode(c.text) + " " + c.source.byte_offset
    end for
    ' bytes and codepoints differ: the size counts codepoints, the range bytes
    for each c in chunk.by_size("ééé ççç", { size: 4 })
        print encode(c.text) + " " + c.source.byte_offset + " " + c.source.byte_length
    end for
    print "kind " + chunk.by_size("x", { size: 4 })[0].kind
    print count(chunk.by_size("", { size: 4 }))
    print count(chunk.by_size("   ", { size: 4 }))
end program
