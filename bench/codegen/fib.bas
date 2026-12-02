' recursion: a plain call's cost
function fib(n)
    if n < 2 then
        return n
    end if
    return fib(n - 1) + fib(n - 2)
end function
print fib(30)
