' a while loop with a comparison and two assignments
function run(n)
    i = 0
    k = 0
    while i < n
        if mod(i, 3) = 0 then
            k = k + 1
        end if
        i = i + 1
    end while
    return k
end function
print run(5000000)
