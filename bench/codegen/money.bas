' money arithmetic in a loop
function run(n)
    total = {USD}0
    for i = 1 to n
        total = total + {USD}"1.25" * mod(i, 4)
    next
    return total
end function
print run(1000000)
