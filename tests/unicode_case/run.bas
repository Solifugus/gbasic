' Reads tests/unicode_case/cases.py's CASES: each line a string, a tab, its
' casefold by Python. Prints upper and lower of the string with a tab between,
' and on stderr every line whose `{caseless}` comparison with its casefold was
' not true, or with a changed neighbour was not false (the control).
program main(args)
    f{file} = args[0]
    n = 0
    for each line in f
        n = n + 1
        parts = split(line, "\t")
        s = parts[0]
        folded = parts[1]
        print upper(s) + "\t" + lower(s)
        if not (s {caseless}= folded) then
            print to error "caseless false: line " + string(n)
        end if
        if s {caseless}= folded + "x" then
            print to error "caseless true against a different text: line " + string(n)
        end if
    next
end program
