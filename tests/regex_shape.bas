' match_all over one block of fixed-width lines (tests/run_regex.sh, tier
' shape): Studio's pattern, an alternation of nested optional groups in
' multiline mode. args[0] is how many lines. Its cost must grow with the
' block, not with the block squared (PCRE2's interpreter did; its JIT does
' not).
program main( args )
    n = number(args[0])
    lines = []
    for i = 1 to n
        if mod(i, 2) = 0 then
            lines = append(lines, "D" + repeat("a", 10) + " " + repeat("b", 25) + repeat("c", 12) + " " + repeat("d", 8) + " " + repeat("e", 21))
        else
            lines = append(lines, "E" + repeat("f", 12) + repeat("g", 8) + repeat("h", 10) + "  " + repeat("i", 34))
        end if
    end for
    block = join(lines, "\n")
    re = regex("^(?:\\QD\\E.{10} {1}.{25}.{12} {1}.{8} {1}.{21}|\\QE\\E(?:.{12}(?:.{8}(?:.{10}(?: {2}.{34})?)?)?)?)\\r?$", "m")
    print count(match_all(block, re))
    print len(replace(block, re, ""))
end program
