' for each over a large array of numbers
function run(xs)
    s = 0
    for each x in xs
        s = s + x
    end for
    return s
end function
xs = []
for i = 1 to 1000000
    append(xs, i)
next
print run(xs) + run(xs)
