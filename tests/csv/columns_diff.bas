' csv.columns against csv.records gathered by column, over the files
' gen_csv_diff.py wrote (quotes, CRLF, line breaks in fields, every
' delimiter): each file whose records are all one width is read both ways
' and must agree cell for cell. Prints a count of files compared, and every
' difference.
program main(args)
    delims = { comma: ",", tab: chr(9), pipe: "|", semi: ";" }
    quotes = { dq: "\"", sq: "'", none: "" }
    manifest{file}= args[0]
    compared = 0
    differ = 0
    for each entry in manifest
        part = split(entry, chr(9))
        source{file}= part[1]
        opts = { header: false, delimiter: delims[part[2]], quote: quotes[part[3]] }
        rows = []
        width = -1
        same_width = true
        for each r in csv.records(source, opts)
            if width < 0 then
                width = len(r)
            else if len(r) != width then
                same_width = false
            end if
            append(rows, r)
        end for
        if not same_width or width < 1 then
            continue
        end if
        names = []
        for k = 0 to width - 1
            append(names, "c" + string(k))
        next
        opts.names = names
        cols = csv.columns(source, opts)
        compared += 1
        for k = 0 to width - 1
            want = []
            for each r in rows
                append(want, r[k])
            next
            if array(cols["c" + string(k)]) != want then
                differ += 1
                print "DIFF " + part[0] + " column " + string(k)
            end if
        next
        if keys(cols) != names then
            differ += 1
            print "DIFF " + part[0] + " names " + string(keys(cols))
        end if
    end for
    print "compared " + string(compared) + " files, " + string(differ) + " differences"
end program
