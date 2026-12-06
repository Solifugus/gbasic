' Calls whose target is chosen while the program runs, built ahead of time
' (tests/run_aot.sh): each target reached must be compiled.
function add_one(x)
    return x + 1
end function

function times_ten(x)
    return x * 10
end function

function pick(name)
    if name = "add" then
        return add_one
    end if
    return times_ten
end function

function price(qty, c)
    return c.cost * qty
end function

program main(args)
    out = ""
    for i = 1 to 4
        f = add_one if mod(i, 2) = 0 else times_ten
        out = out + string(f(i)) + " "
    next
    print "conditional: " + out

    table = [add_one, times_ten, add_one]
    out = ""
    for each g, i in table
        out = out + string(g(i)) + " "
    next
    print "from a list: " + out

    a = pick("add")
    m = pick("mul")
    print "returned: " + string(a(5)) + " " + string(m(5))

    r = { n: 3 }
    function r.step(by)
        return this.n + by
    end function
    print "method: " + string(r.step(4))

    cheap = bound(price, { cost: 2 })
    print "bound: " + string(cheap(21))

    ops = { inc: add_one, ten: times_ten }
    print "from a record: " + string(ops.inc(1)) + " " + string(ops.ten(1))
end program
