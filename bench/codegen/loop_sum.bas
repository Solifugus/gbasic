' a counted loop adding numbers: the compiler's best case
function run(n)
    s = 0
    for i = 1 to n
        s = s + i * 2 - 1
    next
    return s
end function
print run(20000000)
