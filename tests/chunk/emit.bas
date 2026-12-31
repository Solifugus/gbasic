' Prints what `chunk` answers for a file, one line a unit or chunk, in a
' form a golden holds and a person can check against the file by hand:
'   emit.bas units FILE            kind level line byte_offset byte_length headings title text
'   emit.bas text FILE [OPTIONS]   kind line byte_offset byte_length headings describe text
'   emit.bas json FILE             chunk.units as JSON, for the generated tier
' OPTIONS is a JSON record (`{"size":60}`), decoded and passed as given.
program main(args)
    load chunk
    mode = args[0]
    src = read({file}args[1])
    if mode = "units" then
        for each u in chunk.units(src)
            print (u.kind + " " + u.level + " " + u.line + " " + u.byte_offset + " " + u.byte_length
                   + " " + encode(u.headings) + " " + encode(u.title) + " " + encode(u.text))
        end for
    else if mode = "text" then
        o = nothing
        if count(args) > 2 then
            o = decode(args[2])
        end if
        for each c in chunk.text(src, o)
            s = c.source
            print (c.kind + " " + s.line + " " + s.byte_offset + " " + s.byte_length + " "
                   + encode(c.headings) + " [" + chunk.describe(c) + "] " + encode(c.text))
        end for
    else if mode = "json" then
        print encode(chunk.units(src))
    else
        error "emit.bas: unknown mode " + mode
    end if
end program
