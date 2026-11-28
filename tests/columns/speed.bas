' A million numbers multiplied and summed, ten times: as a loop over arrays, or
' as columns. Prints the total, which both must agree on.
program main(args)
    n = number(args[1])
    q = []
    p = []
    for i = 1 to n
        append(q, mod(i, 20) + 1)
        append(p, 0.01 * mod(i, 50000) + 1)
    next
    total = 0
    if args[0] = "loop" then
        for r = 1 to 10
            total = 0
            for each x, i in q
                total += x * p[i]
            next
        next
    else if args[0] = "column" then
        qc = column(q)
        pc = column(p)
        for r = 1 to 10
            total = sum(qc * pc)
        next
    end if
    print total
end program
