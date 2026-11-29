' csv.columns packed (cells straight into columns, the number shortcut)
' against packed: false (every cell through its field's lock, the arrays as
' they were): a file of number cells in every spelling a shortcut could
' misread, text, booleans and dates, read both ways, every column's elements
' compared as serialize's bytes, and a cell that does not convert refused in
' the same words. usage: columns_fast.bas DIR SEED ROWS
shape mixed
    n:number
    t:text
    b:boolean
    d:date
    u = ""
end shape

shape justn
    n:number
end shape

function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

function plain_of(x)
    return array(x) if type(x) = "column" else x
end function

function refusal(f, sh, packed)
    on error goto next
    c = csv.columns(f, sh, { packed: packed })
    if error then
        return error.message
    end if
    return "no refusal"
end function

program main(args)
    dir = args[0]
    s = number(args[1])
    rows = number(args[2])
    cells = ["0", "7", "-3", "+4", "007", "-0", "0.0", "-0.0", "1.50", "2.500", "12.25",
             " 5", "6 ", "  8  ", "1e3", "2E-2", "0x10", ".5", "5.", "-.25",
             "99999999999999999999", "9223372036854775807", "9223372036854775808",
             "9007199254740993", "123456789012345678.5", "0.000000000000000000001",
             "", "3.14159265358979323846", "1_000"]
    lines = ["n,t,b,d,u"]
    texts = ["West", "East", "", "a,b", "Zürich"]
    for i = 1 to rows
        s = next_state(s)
        n = cells[mod(s, len(cells))]
        if n = "1_000" then
            n = "42"      ' kept for the refusal file only
        end if
        s = next_state(s)
        t = texts[mod(s, len(texts))]
        tq = "\"" + t + "\"" if contains(t, ",") else t
        s = next_state(s)
        b = ["true", "false", ""][mod(s, 3)]
        s = next_state(s)
        d = ["2026-11-28", "", "2025-01-31"][mod(s, 3)]
        append(lines, "\"" + n + "\"," + tq + "," + b + "," + d + ",x" + string(i))
    next
    f{file}= join_path(dir, "fast.csv")
    write(f, join(lines, "\n") + "\n")
    a = csv.columns(f, mixed)
    z = csv.columns(f, mixed, { packed: false })
    checks = 0
    bad = 0
    kinds = []
    for each k in keys(z)
        append(kinds, k + ":" + type(a[k]))
        checks += 1
        if serialize(plain_of(a[k])) != serialize(z[k]) then
            bad += 1
            print "DIFF column " + k
            for each x, i in z[k]
                if serialize(plain_of(a[k])[i]) != serialize(x) then
                    print "  row " + string(i) + ": packed " + string(plain_of(a[k])[i]) + ", unpacked " + string(x)
                    break
                end if
            next
        end if
    next
    print "kinds " + join(kinds, " ")
    ' every refusal in the same words
    for each bad_cell in ["abc", "1_000", "1.2.3", "--1", " ", "1e999"]
        g{file}= join_path(dir, "bad.csv")
        write(g, "n\n1\n2.5\n\"" + bad_cell + "\"\n")
        p = refusal(g, justn, true)
        q = refusal(g, justn, false)
        checks += 1
        if p != q then
            bad += 1
            print "DIFF refusal of [" + bad_cell + "]: " + p + " | " + q
        end if
    next
    print "checks " + string(checks) + ", " + string(bad) + " differences"
end program
