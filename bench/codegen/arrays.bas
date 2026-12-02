' arrays indexed and written in place
function run(n)
    xs = []
    for i = 1 to n
        append(xs, 0)
    next
    for k = 1 to 3
        for i = 0 to n - 1
            xs[i] = xs[i] + i * k
        next
    next
    return xs[n - 1]
end function
print run(1000000)
