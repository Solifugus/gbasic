' A million rows filtered PASSES times: as a frame of columns, or as an array of
' records. Prints the rows kept, which both must agree on.
' usage: gbasic frame_speed.bas frame|rows N PASSES
program main(args)
    n = number(args[1])
    names = ["West", "East", "North", "South"]
    region = []
    qty = []
    for i = 1 to n
        append(region, names[mod(i, 4)])
        append(qty, mod(i * 7, 20) + 1)
    next
    kept = 0
    if args[0] = "frame" then
        t = { region: column(region), qty: column(qty) }
        for r = 1 to number(args[2])
            kept = len(t[.region = "West", .qty >= 10].qty)
        next
    else if args[0] = "rows" then
        rows = []
        for each g, i in region
            append(rows, { region: g, qty: qty[i] })
        next
        for r = 1 to number(args[2])
            kept = len(rows[.region = "West", .qty >= 10])
        next
    end if
    print kept
end program
