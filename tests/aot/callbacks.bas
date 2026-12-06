' Callbacks across libraries, built ahead of time (tests/run_aot.sh): every
' body must be compiled, and each function value must reach its own owner.
load cblib from "cblib.bas"
load cbtwo from "cbtwo.bas"

function twice(x)
    return x * 2
end function

function inc(x)
    return x + 1
end function

program main(args)
    print "root into library: " + string(cblib.apply(twice, 21))
    print "root each: " + cblib.apply_each(inc, [1, 2, 3])
    print "library's own twice: " + string(cblib.twice(2))
    sq = cblib.square_fn()
    print "a library's value from another: " + string(sq(9))
    print "library into library: " + string(cblib.through_two(10))
    print "qualified value: " + string(cblib.apply(cbtwo.square, 7))
end program
