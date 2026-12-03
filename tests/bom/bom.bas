' run_bom.sh: a UTF-8 byte-order mark at the start of text read as text is
' skipped and said once a site (2132), by every reader; a whole-file `read`
' keeps it, and a mark anywhere but the start is content. The runner writes
' the files (args[0] is their directory).
program main(args)
    d = args[0]
    j = read({file}(d + "/bom.json"))
    print "json_decode: " + string(json_decode(j).a)
    print "decode: " + string(decode(j).a)
    print "try_decode ok: " + string(try_decode(j).ok)
    ' the offset counts the mark: it is a byte of the text given
    print "try_decode offset: " + string(try_decode(j + "x").offset)
    ls = read_lines({file}(d + "/bom.txt"))
    print "read_lines[0] is the header: " + string(ls[0] = "id,name")
    for each line, n in {file}(d + "/bom.txt")
        print "for each " + string(n) + ": " + line
    end for
    for i = 1 to 3
        again = read_lines({file}(d + "/bom.txt"))
    end for
    print "read keeps it: " + string(byte_at(read({file}(d + "/bom.txt")), 0) = 239)
    print "only a mark: " + string(len(read_lines({file}(d + "/onlybom.txt")))) + " lines"
    for each line in {file}(d + "/onlybom.txt")
        print "never"
    end for
    ' controls: no mark, nothing said; a mark after the start is content
    print "plain: " + string(json_decode("{\"a\": 2}").a)
    mid = read_lines({file}(d + "/mid.txt"))
    print "a mark on line 1 kept: " + string(byte_count(mid[1]))
    r = try json_decode(" " + j)
    print "a mark after a space: " + string(is_nothing(r))
end program
