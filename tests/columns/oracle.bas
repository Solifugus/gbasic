' The column's arithmetic and sum against the operator itself: random arrays
' of exact integers, exact decimals at many scales, doubles, unknowns and
' integers near the edge of 64 bits, and every + - * / as column with column,
' column with one value and one value with column. A column's answer must be
' the array the operator gives element by element, compared as serialize's
' bytes, which tell 3 from 3.0 from 3e0. Prints a count and every difference.
' usage: gbasic oracle.bas SEED ROUNDS
' The generator's state is a value carried through every draw: a record
' passed to a function is a copy, so a draw that only wrote `st.s` would hand
' the caller the same number every time (it did: every array was unknowns).
function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

' { v, s }: a number of one of the kinds the column holds, and the next state
function a_number(s)
    s = next_state(s)
    k = mod(s, 12)
    s = next_state(s)
    r = mod(s, 1000000)
    v = r + 1
    if k = 0 then
        v = unknown
    else if k = 1 then
        v = mod(r, 2000) - 1000
    else if k = 2 then
        v = (mod(r, 2000) - 1000) / 7
    else if k = 3 then
        v = number(string(mod(r, 100000) - 50000) + "." + string(mod(r, 99) + 1))
    else if k = 4 then
        v = number(string(mod(r, 1000)) + "." + string(mod(r, 9)) + "5")
    else if k = 5 then
        v = 4611686018427387904 + mod(r, 1000)
    else if k = 6 then
        v = 0
    else if k = 7 then
        v = number("0." + string(mod(r, 999999) + 1))
    else if k = 8 then
        v = 1e300 * (mod(r, 3) + 1)
    else if k = 9 then
        v = number(string(mod(r, 9) + 1) + ".0")
    else if k = 10 then
        v = mod(r, 50) + 1
    end if
    return { v: v, s: s }
end function

' { xs, s }
function an_array(s, n)
    out = []
    for i = 1 to n
        d = a_number(s)
        s = d.s
        append(out, d.v)
    next
    return { xs: out, s: s }
end function

' the operator's answer, element by element; an element the operator
' refuses is the text of its refusal, and the column must refuse at that element
function by_operator(xs, ys, op)
    out = []
    for each x, i in xs
        y = ys[i]
        r = op_of(x, y, op)
        append(out, r)
    next
    return out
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

function by_column(xs, ys, op, mode)
    on error goto next
    a = column(xs)
    b = column(ys)
    r = nothing
    if mode = "scalar_right" then
        b = ys[0]
    else if mode = "scalar_left" then
        a = xs[0]
    end if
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
    return array(r)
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

program main(args)
    on warning ignore
    s = number(args[0])
    rounds = number(args[1])
    kinds = { unknown: 0, exact: 0, decimal: 0, double: 0 }
    checks = 0
    bad = 0
    fast_ops = 0
    for r = 1 to rounds
        s = next_state(s)
        n = mod(s, 30) + 1
        g = an_array(s, n)
        xs = g.xs
        g = an_array(g.s, n)
        ys = g.xs
        s = g.s
        ' what the arrays held, so a generator stuck on one kind is seen
        for each x in xs
            if is_unknown(x) then
                kinds.unknown += 1
            else if serialize(x) = serialize(x * 1e0) then
                kinds.double += 1
            else if string(x) = string(round(x)) and not contains(string(x), ".") then
                kinds.exact += 1
            else
                kinds.decimal += 1
            end if
        next
        for each op in ["+", "-", "*", "/"]
            for each mode in ["columns", "scalar_right", "scalar_left"]
                lefts = xs
                rights = ys
                if mode = "scalar_right" then
                    rights = []
                    for i = 1 to n
                        append(rights, ys[0])
                    next
                else if mode = "scalar_left" then
                    lefts = []
                    for i = 1 to n
                        append(lefts, xs[0])
                    next
                end if
                want = by_operator(lefts, rights, op)
                got = by_column(xs, ys, op, mode)
                checks += 1
                if contains(want, "REFUSED") then
                    ' the column refuses as a whole where the operator refused one
                    if got != "REFUSED" then
                        bad += 1
                        print "DIFF round " + string(r) + " " + op + " " + mode + ": the operator refused an element and the column answered"
                    end if
                else if got = "REFUSED" then
                    bad += 1
                    print "DIFF round " + string(r) + " " + op + " " + mode + ": the column refused, the operator answered " + string(want)
                else if not same_bytes(got, want) then
                    bad += 1
                    print "DIFF round " + string(r) + " " + op + " " + mode + ": " + string(got) + " against " + string(want)
                else
                    fast_ops += 1
                end if
            next
        next
        ' sum: the fold of +
        clean = []
        for each x in xs
            if not is_unknown(x) then
                append(clean, x)
            end if
        next
        if len(clean) > 0 then
            checks += 1
            if serialize(sum(column(clean))) != serialize(sum(clean)) then
                bad += 1
                print "DIFF round " + string(r) + " sum: " + string(sum(column(clean))) + " against " + string(sum(clean))
            end if
        end if
    next
    print "kinds " + string(kinds)
    print "checks " + string(checks) + ", answered alike " + string(fast_ops) + ", " + string(bad) + " differences"
end program
