' a call through a function value, and a library's
function add1(x)
    return x + 1
end function
function run(n)
    f = add1
    s = 0
    for i = 1 to n
        s = f(s)
    next
    return s
end function
print run(3000000)
