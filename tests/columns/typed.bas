' Money and datetime columns (columnar §8.5, increment 4) against arrays:
' random money in dollars (cents, sub-cent amounts from a division, negatives,
' amounts near the edge of what money holds, absences) and datetimes of every
' precision (a year, a month, a date, a date and time, a time of day), and
' for each: the column read back, every operator a column takes as column with
' column, with one value and one value with column, sum, min and max, and a
' frame's conditions on both, each answer held to the array's as serialize's
' bytes. Prints a census, a count and every difference.
' usage: gbasic typed.bas SEED ROUNDS
function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

' { v, s }: money of one of the kinds generated
function a_money(s, cur)
    s = next_state(s)
    k = mod(s, 10)
    s = next_state(s)
    r = mod(s, 1000000)
    v = in_currency(r / 100, cur)
    if k = 0 then
        v = unknown
    else if k = 1 then
        v = in_currency(mod(r, 2000) - 1000, cur)
    else if k = 2 then
        v = in_currency(r / 100, cur) / 3
    else if k = 3 then
        v = in_currency(900000000000 + mod(r, 1000), cur)
    else if k = 4 then
        v = in_currency(0, cur)
    else if k = 5 then
        v = nothing
    else if k = 6 then
        v = in_currency(0 - r / 100, cur)
    end if
    return { v: v, s: s }
end function

' money in one of three currencies whose minor units differ: dollars (2),
' yen (0), Bahraini dinars (3)
function in_currency(x, cur)
    if cur = "JPY" then
        return {JPY}x
    else if cur = "BHD" then
        return {BHD}x
    end if
    return {USD}x
end function

' { v, s }: a datetime of one precision; `p` picks which (0 any)
function a_datetime(s, p)
    s = next_state(s)
    k = mod(s, 8)
    if p > 0 then
        k = p
    end if
    s = next_state(s)
    r = mod(s, 100000000)
    y = string(1900 + mod(r, 200))
    mo = string(100 + mod(r, 12) + 1)
    d = string(100 + mod(floor(r / 12), 28) + 1)
    hh = string(100 + mod(r, 24))
    mm = string(100 + mod(floor(r / 24), 60))
    ss = string(100 + mod(floor(r / 1440), 60))
    day = y + "-" + right(mo, 2) + "-" + right(d, 2)
    clock = right(hh, 2) + ":" + right(mm, 2) + ":" + right(ss, 2)
    v = {date}day
    if k = 0 then
        v = unknown
    else if k = 1 then
        v = {datetime}(day + " " + clock)
    else if k = 2 then
        v = {date}y
    else if k = 3 then
        v = {date}(y + "-" + right(mo, 2))
    else if k = 4 then
        v = {datetime}(day + " " + clock)
    else if k = 5 then
        v = nothing
    else if k = 6 then
        v = {time}clock
    end if
    return { v: v, s: s }
end function

function moneys(s, n, cur)
    out = []
    for i = 1 to n
        g = a_money(s, cur)
        s = g.s
        append(out, g.v)
    next
    return { xs: out, s: s }
end function

function datetimes(s, n, p)
    out = []
    for i = 1 to n
        g = a_datetime(s, p)
        s = g.s
        append(out, g.v)
    next
    return { xs: out, s: s }
end function

function numbers(s, n)
    out = []
    for i = 1 to n
        s = next_state(s)
        k = mod(s, 5)
        v = mod(s, 9) + 1
        if k = 0 then
            v = unknown
        else if k = 1 then
            v = 0
        else if k = 2 then
            v = number("1." + string(mod(s, 99) + 1))
        else if k = 3 then
            v = (mod(s, 7) + 1) / 3
        end if
        append(out, v)
    next
    return { xs: out, s: s }
end function

function op_of(x, y, op)
    on error goto next
    r = nothing
    if op = "+" then
        r = x + y
    else if op = "-" then
        r = x - y
    else if op = "*" then
        r = x * y
    else
        r = x / y
    end if
    if error then
        return "REFUSED"
    end if
    return r
end function

function by_operator(xs, ys, op)
    out = []
    for each x, i in xs
        append(out, op_of(x, ys[i], op))
    next
    return out
end function

' a column's answer, as the array it reads as; a column whose answers were
' not one type (durations) answers an array
function by_column(a, b, op)
    on error goto next
    r = nothing
    if op = "+" then
        r = a + b
    else if op = "-" then
        r = a - b
    else if op = "*" then
        r = a * b
    else
        r = a / b
    end if
    if error then
        return "REFUSED"
    end if
    if type(r) = "column" then
        return array(r)
    end if
    return r
end function

function same_bytes(got, want)
    if len(got) != len(want) then
        return false
    end if
    for each g, i in got
        if serialize(g) != serialize(want[i]) then
            return false
        end if
    end for
    return true
end function

function repeated(v, n)
    out = []
    for i = 1 to n
        append(out, v)
    next
    return out
end function

function present_of(xs)
    out = []
    for each x in xs
        if not is_unknown(x) and not is_nothing(x) then
            append(out, x)
        end if
    next
    return out
end function

function agg_of(xs, which)
    on error goto next
    r = nothing
    if which = "sum" then
        r = sum(xs)
    else if which = "min" then
        r = min(xs)
    else
        r = max(xs)
    end if
    if error then
        return "REFUSED"
    end if
    return r
end function

' the rows of `rows` a condition keeps, by number, the frame's way and the
' records' way
function frame_kept(t, which, m, d)
    on error goto next
    k = nothing
    if which = 0 then
        k = t[.m > m]
    else if which = 1 then
        k = t[.m <= m, .n > 1]
    else if which = 2 then
        k = t[.d < d]
    else if which = 3 then
        k = t[.d = d or .m = m]
    else
        k = t[not (.d >= d)]
    end if
    if error then
        return "REFUSED"
    end if
    return [array(k.i), array(k.m), array(k.n), array(k.d)]
end function

function rows_kept(rows, which, m, d)
    on error goto next
    k = nothing
    if which = 0 then
        k = rows[.m > m]
    else if which = 1 then
        k = rows[.m <= m, .n > 1]
    else if which = 2 then
        k = rows[.d < d]
    else if which = 3 then
        k = rows[.d = d or .m = m]
    else
        k = rows[not (.d >= d)]
    end if
    if error then
        return "REFUSED"
    end if
    out = [[], [], [], []]
    for each r in k
        append(out[0], r.i)
        append(out[1], r.m)
        append(out[2], r.n)
        append(out[3], r.d)
    next
    return out
end function

program main(args)
    on warning ignore
    s = number(args[0])
    rounds = number(args[1])
    census = { money: 0, datetime: 0, absent: 0, packed: 0, durations: 0, refused: 0, answered: 0 }
    checks = 0
    bad = 0
    for r = 1 to rounds
        s = next_state(s)
        n = mod(s, 25) + 1
        cur = ["USD", "JPY", "BHD"][mod(r, 3)]
        g = moneys(s, n, cur)
        xs = g.xs
        g = moneys(g.s, n, cur)
        ys = g.xs
        g = numbers(g.s, n)
        ns = g.xs
        ' one precision for a round's dates now and then, so that same-precision
        ' comparisons are not all refused
        p = [0, 4, 6, 0][mod(r, 4)]
        g = datetimes(g.s, n, p)
        ds = g.xs
        g = datetimes(g.s, n, p)
        es = g.xs
        s = g.s
        for each both in [xs, ds]
            for each x in both
                if is_unknown(x) or is_nothing(x) then
                    census.absent += 1
                else if type(x) = "money" then
                    census.money += 1
                else
                    census.datetime += 1
                end if
            next
        next

        ' read back exactly
        for each xs_ in [xs, ys, ds, es]
            c = column(xs_)
            checks += 1
            if type(c) = "column" then
                census.packed += 1
            end if
            if not same_bytes(array(c), xs_) then
                bad += 1
                print "DIFF round " + string(r) + " read back: " + string(array(c)) + " against " + string(xs_)
            end if
        next

        ' the operators: [left values, right values, op]
        cases = []
        for each op in ["+", "-", "*", "/"]
            append(cases, { l: xs, r: ys, op: op })
            append(cases, { l: xs, r: ns, op: op })
            append(cases, { l: ns, r: xs, op: op })
            append(cases, { l: ds, r: es, op: op })
        next
        append(cases, { l: ds, r: repeated({duration}"3 days", n), op: "+" })
        append(cases, { l: ds, r: repeated({duration}"1 month", n), op: "-" })
        for each cs in cases
            for each mode in ["columns", "scalar_right", "scalar_left"]
                lefts = cs.l
                rights = cs.r
                ' a duration is no column's, so its cases are a column and one value
                a = try column(cs.l)
                b = try column(cs.r)
                if mode = "scalar_right" then
                    rights = repeated(cs.r[0], n)
                    b = cs.r[0]
                else if mode = "scalar_left" then
                    lefts = repeated(cs.l[0], n)
                    a = cs.l[0]
                end if
                if is_nothing(a) or is_nothing(b) then
                    continue
                end if
                want = by_operator(lefts, rights, cs.op)
                got = by_column(a, b, cs.op)
                checks += 1
                if contains(want, "REFUSED") then
                    census.refused += 1
                    if got != "REFUSED" then
                        bad += 1
                        print "DIFF round " + string(r) + " " + cs.op + " " + mode + ": the operator refused an element and the column answered " + string(got)
                    end if
                else if got = "REFUSED" then
                    bad += 1
                    print "DIFF round " + string(r) + " " + cs.op + " " + mode + ": the column refused, the operator answered " + string(want)
                else
                    census.answered += 1
                    if len(present_of(want)) > 0 and type(present_of(want)[0]) = "duration" then
                        census.durations += 1
                    end if
                    if not same_bytes(got, want) then
                        bad += 1
                        print "DIFF round " + string(r) + " " + cs.op + " " + mode + ": " + string(got) + " against " + string(want)
                    end if
                end if
            next
        next

        ' the aggregates, over every element and over the present ones
        for each xs_ in [xs, ds, present_of(xs), present_of(ds)]
            for each which in ["sum", "min", "max"]
                checks += 1
                want = agg_of(xs_, which)
                got = agg_of(column(xs_), which)
                if serialize(got) != serialize(want) then
                    bad += 1
                    print "DIFF round " + string(r) + " " + which + ": " + string(got) + " against " + string(want)
                end if
            next
        next

        ' a frame's conditions against the rows'
        idx = []
        for i = 0 to n - 1
            append(idx, i)
        next
        t = { i: column(idx), m: column(xs), n: column(ns), d: column(ds) }
        rows = []
        for i = 0 to n - 1
            append(rows, { i: i, m: xs[i], n: ns[i], d: ds[i] })
        next
        for which = 0 to 4
            checks += 1
            want = rows_kept(rows, which, ys[0], es[0])
            got = frame_kept(t, which, ys[0], es[0])
            if serialize(got) != serialize(want) then
                bad += 1
                print "DIFF round " + string(r) + " condition " + string(which) + ": " + string(got) + " against " + string(want)
            end if
        next
    next
    print "census " + string(census)
    print "checks " + string(checks) + ", " + string(bad) + " differences"
end program
