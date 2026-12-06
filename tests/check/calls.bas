' --check resolves every call (docs/compatibility_1_0.md §5.2 question 37):
' each line marked REPORT is reported, at that line, and nothing else in the
' file is -- every other form here is one --check must leave alone.
load stats
load callslib

shape item
    price:money(USD)
end shape

modifier rounded(n) for compare
    return round(n)
end modifier

function twice(x)
    return x * 2
end function

window w( title: "x" )
    column
        stretch()
        button ok( text: "OK" )
    end column
    on ok.pressed
        print len("x")
    end on
end window

program main()
    a = int(3.7)                       ' REPORT: not a builtin
    b = hex(255)                       ' REPORT
    c = twice(2)
    c = twicee(2)                      ' REPORT: did you mean twice
    d = stats.mean([1, 2])             ' REPORT: mean is a builtin, not stats'
    d = stats.zscore(1, 0, 1)
    e = callslib.double_it(2)
    e = callslib.doubleit(2)           ' REPORT: did you mean double_it
    e = double_it(2)                   ' REPORT: another library's, qualify it
    f = twice
    g = f(3)
    h = sqlite.anything(1)
    r = { go: twice }
    i = r.go(4)
    j = later(1)
    k = epoch()                        ' REPORT: renamed, as the run says
    total:money(USD) = 5
end program

function later(x)
    return x
end function
